/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * A 5 V page-write flash (protocol 0x05). The behavior comes from these
 * datasheets in firestarter_app/datasheets/:
 *
 *   AT29C010A.pdf  Atmel AT29C010A, 0394F-FLASH-02/03
 *     p. 2  "Program": 128-byte sectors (A7-A16); a byte not loaded is
 *           indeterminate; the load ends 150 us after the last byte
 *     p. 3  SDP: a write without the 3-byte code starts the timers and stores
 *           nothing; DATA polling of the last byte loaded
 *     p. 4  boot block lockout; lockout detection at 00002 and 1FFF2 in
 *           product ID mode: FE = can be programmed, FF = locked out
 *     p. 9  t_WC 10 ms, t_BLC 150 us; note 3 (bytes not loaded)
 *     p. 10 SDP enable and disable algorithms (A14-A0)
 *     p. 12 product ID entry AA/55/90 and exit AA/55/F0, each followed by
 *           "PAUSE 10 mS"; codes 1F/D5
 *   W29C020C.pdf  Winbond W29C020C, Revision A4 (2002-02-18)
 *     p. 3  128-byte pages (A7-A17); a byte not loaded is erased to FF;
 *           T_BLC 200 us; shipped with SDP enabled
 *     p. 4  boot block lockout disables the chip erase; detection at 00002
 *           and 3FFF2: FF = locked, FE = can be programmed
 *     p. 6  SDP codes; p. 7 chip erase AA/55/80/AA/55/10, "Pause 50 mS"
 *     p. 8  product ID entry, "Pause 10 uS" after entry and after exit,
 *           codes DA/45; note (4)
 *     p. 12 T_WC 10 ms, T_BLC 200 us
 *   SST29EE010.pdf  SST SST29EE010, S71061 304-5 12/00
 *     p. 2  128-byte pages (A7-A16); a byte not loaded is written to FFH;
 *           the load ends T_BLCO (200 us) after the last byte
 *     p. 3  during the chip erase only the Toggle Bit is a valid read
 *     p. 6  Table 4 command codes (A14-A0, A15 and A16 don't care)
 *     p. 11 Table 13: T_WC 10 ms, T_BLC 100 us, T_BLCO 200 us, T_IDA 10 us,
 *           T_SCE 20 ms
 *
 * Model rules:
 *   - Command cycles are decoded on A14-A0. The bytes of a command are not
 *     data.
 *   - Data bytes after AA/55/A0 (or with SDP off) are loaded into one page.
 *     When the load time-out passes with no byte, the write cycle runs for
 *     t_WC. With SDP on and no AA/55/A0, the cycle runs and stores nothing.
 *   - AA/55/A0 turns SDP on at the end of the write cycle; AA/55/80/AA/55/20
 *     turns it off.
 *   - A page in a locked boot block is not changed. Any locked block
 *     disables the chip erase.
 *   - AA/55/90 (or AA/55/80/AA/55/60) enters product ID mode and AA/55/F0
 *     exits it. An access before t_IDA after entry or exit is recorded.
 *   - A read during the write cycle is a polling read: DQ7 of the last byte
 *     loaded is complemented, DQ6 toggles. During the chip erase DQ7 reads 0
 *     and DQ6 toggles.
 */

#pragma once

#include <string.h>

#include <vector>

#include "../ds_socket.h"

namespace ds {

struct PageFlashSpec {
    const char* part;
    const char* cite_page;    /* the page write section */
    const char* cite_id;      /* the product ID entry and exit flow */
    uint32_t size;
    uint32_t page_size;
    uint64_t t_wc_us;         /* write cycle, datasheet maximum */
    uint64_t t_load_end_us;   /* the load ends this long after the last byte */
    uint64_t t_ida_us;        /* product ID entry and exit settle time */
    uint64_t t_erase_us;      /* software chip erase, 0: not modelled */
    bool unloaded_bytes_ff;   /* true: a byte not loaded becomes FF; false: indeterminate */
    uint8_t manufacturer_id;
    uint8_t device_id;
    bool has_boot_blocks;     /* two 8 KB lockout blocks at the bottom and the top */
};

class PageFlash : public Chip {
public:
    explicit PageFlash(const PageFlashSpec& spec) : s(spec), mem(spec.size, 0xFF) {}

    std::vector<uint8_t> mem;
    bool sdp_enabled = false;
    bool lower_boot_block_locked = false;
    bool upper_boot_block_locked = false;
    uint32_t write_cycles = 0;
    uint32_t pages_stored = 0;
    uint32_t chip_erases = 0;

    bool idle(uint64_t t) {
        settle(t);
        return phase == IDLE && !id_mode;
    }

    void strobe(uint32_t address, uint8_t data, bool we_low, uint64_t start_us, uint64_t end_us) override {
        (void)start_us;
        if (!we_low) {
            return;
        }
        address %= s.size;
        settle(end_us);
        check_id_settle(end_us, "write");
        if (phase == CYCLE || phase == ERASE) {
            violate(end_us, "%s: write to 0x%05X during the internal cycle [%s]", s.part, (unsigned)address,
                    s.cite_page);
            return;
        }
        if (phase == IDLE) {
            phase = LOAD;
            buffer.clear();
            seq.clear();
            prefixed = false;
            command_only = true;
        }
        last_strobe_end = end_us;

        if (command_only) {
            seq.push_back(Cycle{address, data});
            int decoded = decode_sequence();
            switch (decoded) {
                case SEQ_PREFIX:
                    return;
                case SEQ_WRITE_PREFIX:
                    prefixed = true;
                    command_only = false;
                    seq.clear();
                    return;
                case SEQ_DISABLE:
                    pending_disable = true;
                    seq.clear();
                    return;
                case SEQ_ERASE:
                    seq.clear();
                    start_erase(end_us);
                    return;
                case SEQ_ID_ENTRY:
                    seq.clear();
                    phase = IDLE;
                    id_mode = true;
                    id_settle_until = end_us + s.t_ida_us;
                    id_settle_what = "entry";
                    return;
                case SEQ_ID_EXIT:
                    seq.clear();
                    phase = IDLE;
                    id_mode = false;
                    id_settle_until = end_us + s.t_ida_us;
                    id_settle_what = "exit";
                    return;
                default:
                    break;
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
        check_id_settle(t_us, "read");
        if (phase == ERASE) {
            toggle = !toggle;
            return toggle ? 0x40 : 0x00;
        }
        if (phase == LOAD || phase == CYCLE) {
            toggle = !toggle;
            uint8_t v = mem[address];
            if (address == last_loaded_address) {
                v = (uint8_t)((v & 0x7F) | (~last_loaded_data & 0x80));
            }
            return (uint8_t)((v & ~0x40) | (toggle ? 0x40 : 0x00));
        }
        if (id_mode) {
            uint32_t a = address & 0x7FFF;
            if (a == 0) {
                return s.manufacturer_id;
            }
            if (a == 1) {
                return s.device_id;
            }
            if (s.has_boot_blocks && address == 0x00002) {
                return lower_boot_block_locked ? 0xFF : 0xFE;
            }
            if (s.has_boot_blocks && address == s.size - 14) {
                return upper_boot_block_locked ? 0xFF : 0xFE;
            }
            return 0xFF;
        }
        return mem[address];
    }

private:
    struct Cycle {
        uint32_t address;
        uint8_t data;
    };
    enum Phase { IDLE, LOAD, CYCLE, ERASE };
    enum { SEQ_NONE, SEQ_PREFIX, SEQ_WRITE_PREFIX, SEQ_DISABLE, SEQ_ERASE, SEQ_ID_ENTRY, SEQ_ID_EXIT };

    const PageFlashSpec& s;
    Phase phase = IDLE;
    bool id_mode = false;
    uint64_t id_settle_until = 0;
    const char* id_settle_what = "";
    uint64_t last_strobe_end = 0;
    uint64_t cycle_end = 0;
    uint32_t load_page = 0;
    uint32_t last_loaded_address = 0xFFFFFFFF;
    uint8_t last_loaded_data = 0;
    bool toggle = false;
    bool prefixed = false;
    bool command_only = true;
    bool pending_disable = false;
    std::vector<Cycle> buffer;
    std::vector<Cycle> seq;

    void check_id_settle(uint64_t t, const char* what) {
        if (id_settle_until != 0 && t < id_settle_until) {
            violate(t, "%s: %s %llu us after product ID %s; the part needs %llu us [%s]", s.part, what,
                    (unsigned long long)(t - (id_settle_until - s.t_ida_us)), id_settle_what,
                    (unsigned long long)s.t_ida_us, s.cite_id);
            id_settle_until = 0; /* one record per settle window */
        }
    }

    /* AT29C010A.pdf p. 10, p. 12; W29C020C.pdf p. 6-9; SST29EE010.pdf p. 6
     * Table 4: all decoded on A14-A0. */
    int decode_sequence() const {
        const size_t n = seq.size();
        auto at = [&](size_t i, uint32_t a, uint8_t d) {
            return (seq[i].address & 0x7FFF) == a && seq[i].data == d;
        };
        if (n >= 1 && !at(0, 0x5555, 0xAA)) {
            return SEQ_NONE;
        }
        if (n >= 2 && !at(1, 0x2AAA, 0x55)) {
            return SEQ_NONE;
        }
        if (n < 3) {
            return SEQ_PREFIX;
        }
        if (n == 3) {
            if (at(2, 0x5555, 0xA0)) {
                return SEQ_WRITE_PREFIX;
            }
            if (at(2, 0x5555, 0x90)) {
                return SEQ_ID_ENTRY;
            }
            if (at(2, 0x5555, 0xF0)) {
                return SEQ_ID_EXIT;
            }
            return at(2, 0x5555, 0x80) ? SEQ_PREFIX : SEQ_NONE;
        }
        if (n == 4) {
            return at(3, 0x5555, 0xAA) ? SEQ_PREFIX : SEQ_NONE;
        }
        if (n == 5) {
            return at(4, 0x2AAA, 0x55) ? SEQ_PREFIX : SEQ_NONE;
        }
        if (at(5, 0x5555, 0x20)) {
            return SEQ_DISABLE;
        }
        if (at(5, 0x5555, 0x10)) {
            return s.t_erase_us > 0 ? SEQ_ERASE : SEQ_NONE;
        }
        if (at(5, 0x5555, 0x60)) {
            return SEQ_ID_ENTRY;
        }
        return SEQ_NONE;
    }

    void load_data(const Cycle& c, uint64_t t) {
        if (buffer.empty()) {
            load_page = c.address / s.page_size;
        } else if (c.address / s.page_size != load_page) {
            violate(t, "%s: byte at 0x%05X leaves page 0x%05X during a page load [%s]", s.part, (unsigned)c.address,
                    (unsigned)(load_page * s.page_size), s.cite_page);
        }
        buffer.push_back(c);
        last_loaded_address = c.address;
        last_loaded_data = c.data;
    }

    bool locked(uint32_t page_start) const {
        if (!s.has_boot_blocks) {
            return false;
        }
        if (lower_boot_block_locked && page_start < 0x2000) {
            return true;
        }
        return upper_boot_block_locked && page_start >= s.size - 0x2000;
    }

    void start_erase(uint64_t t) {
        if (lower_boot_block_locked || upper_boot_block_locked) {
            phase = IDLE; /* W29C020C.pdf p. 4: the chip erase is disabled */
            return;
        }
        chip_erases++;
        memset(mem.data(), 0xFF, mem.size());
        phase = ERASE;
        cycle_end = t + s.t_erase_us;
    }

    void settle(uint64_t t) {
        if (phase == LOAD && t >= last_strobe_end + s.t_load_end_us) {
            begin_cycle(last_strobe_end + s.t_load_end_us);
        }
        if ((phase == CYCLE || phase == ERASE) && t >= cycle_end) {
            phase = IDLE;
        }
    }

    void begin_cycle(uint64_t t) {
        phase = CYCLE;
        write_cycles++;
        bool store = !buffer.empty() && (!sdp_enabled || prefixed);
        if (store && !locked(load_page * s.page_size)) {
            uint32_t base = load_page * s.page_size;
            std::vector<bool> loaded(s.page_size, false);
            for (const Cycle& c : buffer) {
                if (c.address / s.page_size == load_page) {
                    mem[c.address] = c.data;
                    loaded[c.address - base] = true;
                }
            }
            for (uint32_t i = 0; i < s.page_size; i++) {
                if (loaded[i]) {
                    continue;
                }
                if (s.unloaded_bytes_ff) {
                    mem[base + i] = 0xFF;
                } else {
                    violate(t, "%s: byte 0x%05X of the page was not loaded and is now indeterminate [%s]", s.part,
                            (unsigned)(base + i), s.cite_page);
                    break;
                }
            }
            pages_stored++;
        }
        if (prefixed) {
            sdp_enabled = true;
        }
        if (pending_disable) {
            sdp_enabled = false;
        }
        prefixed = pending_disable = false;
        seq.clear();
        buffer.clear();
        cycle_end = t + s.t_wc_us;
    }
};

}  // namespace ds
