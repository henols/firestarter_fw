/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * A 5 V parallel page-write EEPROM (protocol 0x0D). The behavior comes from
 * these datasheets in firestarter_app/datasheets/:
 *
 *   AT28C256.pdf  Microchip AT28C256, DS20006386B (2020-2022)
 *     p. 10 "Device Operation": byte and page write, t_BLC, A6-A14 page,
 *           DATA Polling, Toggle Bit, Software Data Protection
 *     p. 11 SDP-protected writes start the write timers and store nothing;
 *           "Optional Chip Erase Mode" (the 6-byte software code)
 *     p. 14 Table 6-4 "Page Mode Characteristics" (t_WC, t_BLC)
 *     p. 16-17 6.11/6.12 SDP enable and disable algorithms
 *   AT28C64B.pdf  Atmel AT28C64B: p. 3 page write (A6-A12), p. 9 t_WC 10 ms,
 *           t_BLC 150 us
 *   CAT28C64B.pdf  Catalyst CAT28C64B, Doc. No. 1011 Rev. F: p. 8 32-byte page
 *           (A5-A12), p. 6 t_WC 5 ms, t_BLC 100 us
 *   X2864A.pdf  Xicor X2864A: p. 6 t_WC 10 ms, t_BLC 20 us, 16-byte page
 *           (A4-A12); p. 7 write protection is noise, VCC sense and write
 *           inhibit only: the part has no software data protection and no
 *           software command decoder
 *
 * Model rules:
 *   - A write is /CE and /WE low with /OE high. The first data byte opens a
 *     page load; each next byte must come within t_BLC, in the same page.
 *     When t_BLC passes with no byte, the internal write cycle runs for t_WC.
 *   - A write during t_WC is not accepted (recorded). The next byte of a load
 *     must not start before t_BLC min (X2864A.pdf p. 6: 3 us).
 *   - The software chip erase cycle t_EC starts at the sixth byte: no byte
 *     load is allowed after it until the erase ends (AT28C_Software_Chip_Erase
 *     .pdf p. 1 note 2).
 *   - A read during the cycle is a polling read: DQ7 is the complement of the
 *     last byte written, DQ6 toggles.
 *   - With SDP, the command sequences at 5555/2AAA are decoded and their data
 *     is not stored. With SDP enabled, data without the AA/55/A0 prefix is
 *     not stored. A part without SDP stores every byte.
 */

#pragma once

#include <string.h>

#include <set>
#include <vector>

#include "../ds_socket.h"

namespace ds {

struct Eeprom28Spec {
    const char* part;
    const char* cite;          /* the page write section */
    uint32_t size;
    uint32_t page_size;
    uint64_t t_wc_us;          /* this model's write cycle: the datasheet maximum */
    uint64_t t_blc_us;         /* datasheet maximum byte load cycle */
    uint64_t t_blc_min_us;     /* datasheet minimum byte load cycle, CE or WE fall to fall (0: none) */
    bool has_sdp;              /* the AA/55 command decoder exists */
    bool has_software_erase;   /* the 6-byte chip erase exists */
    uint64_t t_ec_us;          /* software chip erase time */
};

class Eeprom28 : public Chip {
public:
    explicit Eeprom28(const Eeprom28Spec& spec) : s(spec), mem(spec.size, 0xFF) {}

    std::vector<uint8_t> mem;
    bool sdp_enabled = false;
    uint32_t write_cycles = 0;
    uint32_t chip_erases = 0;
    std::set<uint32_t> stuck_addresses;  /* fault: these bytes keep their old value */
    bool cycle_never_ends = false;       /* fault: the internal write cycle does not end */

    bool idle(uint64_t t) {
        settle(t);
        return phase == IDLE;
    }

    void strobe(uint32_t address, uint8_t data, bool we_low, uint64_t start_us, uint64_t end_us) override {
        if (!we_low) {
            return;
        }
        address %= s.size;
        settle(end_us);
        if (phase == CYCLE) {
            violate(end_us, "%s: write to 0x%04X during the write cycle t_WC; the part does not accept it [%s]",
                    s.part, (unsigned)address, s.cite);
            return;
        }
        if (phase == LOAD && s.t_blc_min_us > 0 && start_us < last_strobe_start + s.t_blc_min_us) {
            violate(start_us, "%s: byte at 0x%04X starts %llu us after the previous byte; t_BLC min is %llu us [%s]",
                    s.part, (unsigned)address, (unsigned long long)(start_us - last_strobe_start),
                    (unsigned long long)s.t_blc_min_us, s.cite);
        }
        if (phase == IDLE) {
            phase = LOAD;
            buffer.clear();
            seq.clear();
            unlocked_for_data = false;
            command_only = true;
        }
        last_strobe_end = end_us;
        last_strobe_start = start_us;
        last_address = address;
        last_data = data;

        if (s.has_sdp && command_only) {
            seq.push_back(Cycle{address, data});
            int decoded = decode_sequence();
            if (decoded == SEQ_PREFIX) {
                return; /* a valid partial command: not data */
            }
            if (decoded == SEQ_WRITE_PREFIX) {
                unlocked_for_data = true;
                command_only = false;
                pending_enable = true;
                return;
            }
            if (decoded == SEQ_DISABLE) {
                pending_disable = true;
                return;
            }
            if (decoded == SEQ_ERASE) {
                pending_erase = true;
                begin_cycle(end_us);
                return;
            }
            /* Not a command: the bytes in seq are data. */
            command_only = false;
            for (const Cycle& c : seq) {
                load_data(c, end_us);
            }
            seq.clear();
            return;
        }
        load_data(Cycle{address, data}, end_us);
    }

    uint8_t read(uint32_t address, uint64_t t_us) override {
        address %= s.size;
        settle(t_us);
        if (phase == LOAD || phase == CYCLE) {
            /* p. 10: once a write is initiated and for t_WC a read is a
             * polling read. */
            toggle = !toggle;
            uint8_t v = mem[address];
            if (address == last_address) {
                v = (uint8_t)((v & 0x7F) | (~last_data & 0x80));
            }
            return (uint8_t)((v & ~0x40) | (toggle ? 0x40 : 0x00));
        }
        return mem[address];
    }

private:
    struct Cycle {
        uint32_t address;
        uint8_t data;
    };
    enum Phase { IDLE, LOAD, CYCLE };
    enum { SEQ_NONE, SEQ_PREFIX, SEQ_WRITE_PREFIX, SEQ_DISABLE, SEQ_ERASE };

    const Eeprom28Spec& s;
    Phase phase = IDLE;
    uint32_t load_page = 0;
    uint64_t last_strobe_end = 0;
    uint64_t last_strobe_start = 0;
    uint64_t cycle_end = 0;
    uint32_t last_address = 0xFFFFFFFF;
    uint8_t last_data = 0;
    bool toggle = false;
    std::vector<Cycle> buffer;
    std::vector<Cycle> seq;
    bool unlocked_for_data = false;
    bool command_only = true;
    bool pending_enable = false;
    bool pending_disable = false;
    bool pending_erase = false;

    /* The sequences of AT28C256.pdf p. 16-17 and the software chip erase,
     * compared on the address bits the part has. */
    int decode_sequence() const {
        static const Cycle disable[6] = {{0x5555, 0xAA}, {0x2AAA, 0x55}, {0x5555, 0x80},
                                         {0x5555, 0xAA}, {0x2AAA, 0x55}, {0x5555, 0x20}};
        static const Cycle erase[6] = {{0x5555, 0xAA}, {0x2AAA, 0x55}, {0x5555, 0x80},
                                       {0x5555, 0xAA}, {0x2AAA, 0x55}, {0x5555, 0x10}};
        const uint32_t mask = s.size - 1;
        size_t n = seq.size();
        /* The first `count` cycles of seq equal the first `count` of ref. */
        auto match_first = [&](const Cycle* ref, size_t count) {
            for (size_t i = 0; i < count; i++) {
                if ((seq[i].address & mask) != (ref[i].address & mask) || seq[i].data != ref[i].data) {
                    return false;
                }
            }
            return true;
        };
        if (n > 6) {
            return SEQ_NONE;
        }
        bool d = match_first(disable, n);
        bool e = s.has_software_erase && match_first(erase, n);
        if (n == 3 && seq[2].data == 0xA0 && (seq[2].address & mask) == (0x5555 & mask) && match_first(disable, 2)) {
            return SEQ_WRITE_PREFIX;
        }
        if (n == 6 && d) {
            return SEQ_DISABLE;
        }
        if (n == 6 && e) {
            return SEQ_ERASE;
        }
        if (d || e) {
            return SEQ_PREFIX;
        }
        return SEQ_NONE;
    }

    /* A data byte of the page load. Command bytes are exempt: their addresses
     * are in different pages by design. */
    void load_data(const Cycle& c, uint64_t t) {
        if (buffer.empty()) {
            load_page = c.address / s.page_size;
        } else if (c.address / s.page_size != load_page) {
            violate(t, "%s: byte at 0x%04X leaves page 0x%04X during a page load [%s]", s.part, (unsigned)c.address,
                    (unsigned)(load_page * s.page_size), s.cite);
        }
        buffer.push_back(c);
    }

    void settle(uint64_t t) {
        if (phase == LOAD && t >= last_strobe_end + s.t_blc_us) {
            begin_cycle(last_strobe_end + s.t_blc_us);
        }
        if (phase == CYCLE && !cycle_never_ends && t >= cycle_end) {
            phase = IDLE;
        }
    }

    void begin_cycle(uint64_t t) {
        phase = CYCLE;
        write_cycles++;
        uint64_t length = s.t_wc_us;
        if (pending_erase) {
            chip_erases++;
            memset(mem.data(), 0xFF, mem.size());
            length = s.t_ec_us;
        } else if (pending_disable) {
            sdp_enabled = false;
        } else {
            bool store = !s.has_sdp || !sdp_enabled || unlocked_for_data;
            if (store) {
                for (const Cycle& c : buffer) {
                    if (stuck_addresses.count(c.address) == 0) {
                        mem[c.address] = c.data;
                    }
                }
            }
            if (pending_enable) {
                sdp_enabled = true; /* p. 10: active at the end of t_WC */
            }
        }
        /* An unfinished command sequence: its bytes are data on a part without
         * SDP, and nothing on a part with SDP. */
        if (!s.has_sdp) {
            for (const Cycle& c : seq) {
                mem[c.address] = c.data;
            }
        }
        pending_enable = pending_disable = pending_erase = false;
        seq.clear();
        buffer.clear();
        cycle_end = t + length;
    }
};

}  // namespace ds
