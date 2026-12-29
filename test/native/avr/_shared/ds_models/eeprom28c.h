/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * A 5 V parallel byte-write or page-write EEPROM (protocol 0x0D). The specs
 * of the parts, their pages and the feature matrix are in eeprom28c_parts.h.
 *
 * Model rules (each key has a negative self-test in
 * test_ds_models/eeprom28c.cpp):
 *   - A write cycle is /CE and /WE low with /OE high (the socket gives it
 *     with Chip::strobe). The first byte opens a page load. Each next byte
 *     must come within t_BLC max. When t_BLC passes with no byte, the
 *     internal write cycle runs for t_WC. t_BLC starts at the end of a byte
 *     (the rise of /WE); on the X2864A it starts at the fall of /WE. On the
 *     AT28HC64 and AT28PC64 (blc_from_first) each byte is loaded within
 *     150 us of the first byte, and the cycle starts when that window ends.
 *     t_wc_write    a byte during the internal write or erase cycle: the part
 *                   does not take it. On a part whose datasheet does not say
 *                   so (wc_write_unstated), the rule gives the time left of
 *                   tWC instead; the model drops the byte all the same.
 *     t_blc_min     (X2864A) the next byte starts before t_BLC min
 *     t_wph         (UPD28C256) /WE high between two bytes of a load for
 *                   less than tWPH min
 *     t_plw         (X2864A) the page load is longer than tPLW
 *     page_leave    (parts with a fixed page address) a byte of a load is in
 *                   another page. The CAT28C64B latches the page address at
 *                   the last /WE fall: all bytes go to that page.
 *   - Byte write (parts with no page load, byte_write): the internal cycle
 *     starts at the end of each write, or at its start on the parts whose
 *     waveforms measure tWC from the fall of /WE or /CE (wc_from_fall).
 *     t_wp_max      (AT28C16, AT28C17, AT28C64) the write pulse is longer
 *                   than tWP max
 *     t_dv          the byte on D0-D7 changes later than tDV max after the
 *                   start of the write (the later fall of /WE or /CE)
 *     t_wph2        (X28C256) the first data byte starts less than tWPH2
 *                   after the A0 byte of AA/55/A0
 *     t_dw          (X28C256) a write starts less than tDW after the read
 *                   that found the end of the cycle
 *   - RDY/BUSY (AT28C17, AT28C64): an open-drain output on pin 1, low during
 *     the internal cycle.
 *     open_drain_driven  the part pulls the pin low while the shield drives
 *                   its bus line high: the pin needs a pull-up resistor
 *   - Parts with no status (X2816A): D0-D7 are high impedance during the
 *     internal cycle, so a read gives the floating bus (FFh).
 *   - DATA polling: during the load and the cycle, a read of the last byte
 *     written gives the complement of its bit 7. Toggle bit (parts that have
 *     it): each new output enable (a fall of /OE or /CE) toggles I/O6.
 *   - SDP (parts that have it): the command bytes at 5555/2AAA (on the
 *     address bits of the part) are not data.
 *       AA/55/A0 then 1 to 64 data bytes: the data is written and SDP is on
 *       at the end of the cycle.
 *       AA/55/80/AA/55/20 then 1 to 64 data bytes: SDP is off and the data is
 *       written (AT28C256.pdf p.17 note 4).
 *       With SDP on, a load without AA/55/A0 starts t_WC and stores nothing
 *       (X28C256: no cycle, "DATA Polling will not operate").
 *       With SDP off, an unfinished prefix is a normal write.
 *       Parts with SDP blocks (sdp_block_size): each block has its own SDP
 *       state. The command bytes are compared on sdp_address_mask (else on
 *       the address bits of the block), and the upper address lines select
 *       the block. All bytes of a command must be in one block. The command
 *       changes the SDP state of that block only, and unlocks the data bytes
 *       of that block only. The model runs one internal cycle at a time.
 *       AA/55/80/AA/55/10 (parts with the software chip erase): every byte
 *       goes to FFh in t_EC. SDP does not change. On the UPD28C256
 *       (t_ewp_us) the code is followed, within t_BLC, by a /WE pulse of
 *       tEWP min: the part erases on that pulse and is ready t_EC after it.
 *     erase_pulse   the erase code with no /WE pulse of tEWP after it: the
 *                   part does not erase and stores nothing
 *   - Device identification: with A9 at VH the id_bytes bytes (32, 64 or
 *     128) at the top of the address range are an extra array. They are read
 *     and written as the main array.
 *     id_address    A9 at VH and an address outside the identification bytes
 *   - Chip erase with /OE at VH (parts with hv_erase_tw_us): /CE low, /OE at VH,
 *     then /WE low for tW: every byte goes to FFh.
 *     erase_ts      /WE fell less than tS after /OE reached VH
 *     erase_tw      /WE was low less than tW (no erase)
 *     erase_th      /OE left VH less than tH after /WE rose, or (parts with
 *                   hv_erase_oe_low_us) /OE was not low for that time
 *                   before /WE rose
 *   - Status bits (parts with has_plts, has_pwa_sdp_bits): I/O5 is low
 *     during the page load and high during the internal cycle. I/O1 is high
 *     in a load that left its page. I/O0 is the SDP state during the cycle.
 *     status_float_mask: these bits are high impedance in a status read.
 *     AA/55/20 (has_sdp_status_read): the next reads give the SDP state on
 *     I/O0 until the next write.
 *   - page_leave_aborts: a load that leaves its page starts no cycle and
 *     stores nothing.
 *   - High voltages:
 *     vh_level      A9 or /OE at a high voltage outside VH when the part uses
 *                   it (an identification access, a chip erase)
 *   The socket records stray_hv for a high voltage on a part that allows
 *   none (CAT28C64B, CAT28C256, X2864A, X2816A, X28C256).
 */

#pragma once

#include <string.h>

#include <set>
#include <vector>

#include "../ds_socket.h"
#include "pinout.h"
#include "truth_table.h"

namespace ds {

struct Eeprom28Spec {
    const char* part;
    const char* cite;          /* the page write section */
    const char* cite_poll;     /* DATA polling and the toggle bit */
    const char* cite_sdp;      /* the SDP algorithms */
    uint32_t size;
    uint32_t page_size;
    uint64_t t_wc_us;          /* this model's write cycle: the datasheet maximum */
    uint64_t t_blc_us;         /* byte load cycle max */
    uint64_t t_blc_min_us;     /* byte load cycle min, /WE fall to fall (0: none in us) */
    bool blc_from_fall;        /* t_BLC counts from the previous /WE fall, not the rise */
    bool blc_from_first;       /* t_BLC counts from the first byte of the load */
    uint64_t t_plw_us;         /* page load width max (0: none) */
    bool page_from_last_byte;  /* the page address is latched at the last /WE fall */
    bool has_toggle_bit;
    bool has_sdp;              /* the AA/55 command decoder exists */
    bool has_software_erase;   /* the 6-byte chip erase exists */
    uint64_t t_ec_us;          /* software chip erase time */
    const char* cite_erase;    /* the software chip erase */
    uint32_t id_base;          /* the first of the 64 identification bytes (0: none) */
    const char* cite_id;
    uint64_t hv_erase_ts_us;   /* chip erase with /OE at VH: tS, tH and tW min (tW 0: none) */
    uint64_t hv_erase_th_us;
    uint64_t hv_erase_tw_us;
    /* The chip erase ends with /OE low this long before /WE rises, not
     * with /OE at VH until tH after the rise (0: tH applies). */
    uint64_t hv_erase_oe_low_us;
    const char* cite_hv_erase;
    uint32_t id_bytes;         /* the identification bytes (0: 64) */
    bool byte_write;           /* no page load: each write starts the internal cycle */
    bool wc_from_fall;         /* byte write: tWC counts from the fall of /WE or /CE */
    bool wc_write_unstated;    /* the datasheet does not say that a write during tWC is ignored */
    uint32_t t_wp_max_ns;      /* tWP max (0: none) */
    uint32_t t_dv_ns;          /* tDV max: data valid after the fall of /WE or /CE (0: none) */
    const char* cite_wp;       /* tWP max and tDV */
    bool has_rdy_busy;         /* an open-drain RDY/BUSY output */
    uint8_t rdy_busy_line;     /* its bus line (pin 1 of a 28-pin part: line 15) */
    const char* cite_rdy;
    bool no_status;            /* D0-D7 high impedance during the internal cycle */
    bool protected_write_no_cycle; /* SDP on, a load with no prefix: no busy time */
    uint64_t t_wph2_us;        /* /WE high after the A0 byte, before the first data byte */
    uint64_t t_dw_us;          /* the read that found the end of the cycle to the next write */
    const char* cite_ac;       /* tWPH2 and tDW */
    uint64_t t_wph_us;         /* /WE high between two bytes of a load, min (0: none in us) */
    /* The software chip erase ends with a /WE pulse of this width after the
     * code, within t_BLC (0: the code alone starts the erase). */
    uint64_t t_ewp_us;
    /* The page load timer status: I/O5 low during the page load, high
     * during the internal cycle. */
    bool has_plts;
    /* A load that leaves its page starts no cycle and stores nothing. */
    bool page_leave_aborts;
    /* I/O1 (page write abort) and I/O0 (SDP state): I/O1 reads high for
     * the rest of a load that left its page, I/O0 gives the SDP state
     * during the internal cycle. */
    bool has_pwa_sdp_bits;
    /* The I/O bits that are high impedance in a status read (read as 1). */
    uint8_t status_float_mask;
    /* AA/55/20: the next read gives the SDP state on I/O0, until the next
     * write, which the part does not store. */
    bool has_sdp_status_read;
    const char* cite_status;   /* the status bits */
    /* The power-up times: no read before t_pur_us and no write before
     * t_puw_us after VCC rises (0: none). The part ignores a write before
     * t_puw_us. */
    uint64_t t_pur_us;
    uint64_t t_puw_us;
    const char* cite_pu;
    /* The SDP block size (0: one block, the whole part), and the address
     * bits on which the command bytes are compared (0: all the address bits
     * of the block). */
    uint32_t sdp_block_size;
    uint32_t sdp_address_mask;
    const char* cite_sdp_blocks;
    /* The mode table of the datasheet (truth_table.h). */
    TruthTable truth;
    /* The DIP pinout of the datasheet (pinout.h). */
    Pinout pinout;
};

/* The SDP state of each SDP block. As a bool it is true when SDP is on in
 * every block (all()); any() is true when SDP is on in one block or more.
 * Assigning a bool sets every block. */
class SdpBlocks {
public:
    explicit SdpBlocks(size_t blocks) : on(blocks, false) {}
    SdpBlocks& operator=(bool v) {
        on.assign(on.size(), v);
        return *this;
    }
    explicit operator bool() const { return all(); }
    bool all() const {
        for (bool b : on) {
            if (!b) {
                return false;
            }
        }
        return true;
    }
    bool any() const {
        for (bool b : on) {
            if (b) {
                return true;
            }
        }
        return false;
    }
    bool at(size_t block) const { return on[block]; }
    void set(size_t block, bool v) { on[block] = v; }
    size_t size() const { return on.size(); }

private:
    std::vector<bool> on;
};

class Eeprom28 : public Chip {
public:
    explicit Eeprom28(const Eeprom28Spec& spec)
        : mem(spec.size, 0xFF),
          id_mem(spec.id_bytes ? spec.id_bytes : 64, 0xFF),
          sdp_enabled(spec.sdp_block_size ? spec.size / spec.sdp_block_size : 1),
          s(spec) {}

    std::vector<uint8_t> mem;
    const std::vector<uint8_t>* memory() const override { return &mem; }
    std::vector<uint8_t> id_mem;         /* the identification bytes (A9 at VH) */
    SdpBlocks sdp_enabled;
    uint32_t write_cycles = 0;           /* internal write and erase cycles */
    uint32_t chip_erases = 0;            /* software chip erases */
    uint32_t hv_erases = 0;              /* chip erases with /OE at VH */
    std::set<uint32_t> stuck_addresses;  /* fault: these bytes keep their old value */
    bool cycle_never_ends = false;       /* fault: the internal write cycle does not end */

    bool idle(uint64_t t) {
        settle(t);
        return phase == IDLE;
    }

    /* RDY/BUSY: low (busy) during the internal cycle. */
    bool busy(uint64_t t) {
        settle(t);
        return phase == CYCLE;
    }

    /* Read: /CE and /OE low and /WE high. /OE at a high voltage is not low. */
    bool outputs_enabled(const Pins& p) const override {
        return p.ce_low && p.oe_low && p.oe == LOGIC_LOW && !p.we_low;
    }

    uint8_t high_voltage_pins() const override {
        return (uint8_t)((s.id_base ? HV_A9 : 0) | (s.hv_erase_tw_us ? HV_OE : 0));
    }

    void pins(const Pins& p, uint64_t t) override {
        const bool a9_hv = is_hv(p.a9);
        const bool oe_hv = is_hv(p.oe);
        cur_a9 = p.a9;

        /* The toggle bit: a fall of /OE or /CE into a read. */
        const bool en = outputs_enabled(p);
        if (en && !was_enabled) {
            toggle = !toggle;
        }
        was_enabled = en;

        if (oe_hv && !was_oe_hv) {
            t_oe_vh = t;
        }
        /* The levels at the start of a write cycle (as the socket finds it). */
        const bool w = p.ce_low && p.we_low && !p.oe_low;
        if (w && !was_writing) {
            write_a9_hv = a9_hv;
            write_oe_hv = oe_hv;
            write_fall = t;
        } else if (w && s.t_dv_ns && (p.data != cur_data || p.data_driven != cur_data_driven) &&
                   (t - write_fall) * 1000 > s.t_dv_ns) {
            rule(t, FIRMWARE, "t_dv", "%s: D0-D7 change %llu us after the start of the write; tDV max is %u ns [%s]",
                 s.part, ull(t - write_fall), s.t_dv_ns, s.cite_wp);
        }
        was_writing = w;
        cur_data = p.data;
        cur_data_driven = p.data_driven;
        cur_lines = p.lines;
        if (s.has_rdy_busy) {
            check_rdy_busy(t);
        }

        if (s.hv_erase_tw_us) {
            hv_erase_pins(p, oe_hv, t);
        }
        was_oe_hv = oe_hv;
    }

    void strobe(uint32_t address, uint8_t data, bool we_low, uint64_t start_us, uint64_t end_us) override {
        if (!we_low) {
            return;
        }
        if (write_oe_hv) {
            return; /* the chip erase with /OE at VH (pins) */
        }
        if (before_power_up(start_us, s.t_puw_us, "tPUW", "a write", s.part, s.cite_pu)) {
            return; /* the write is inhibited */
        }
        address %= s.size;
        if (s.t_wp_max_ns && (end_us - start_us) * 1000 > s.t_wp_max_ns) {
            rule(end_us, FIRMWARE, "t_wp_max", "%s: write pulse of %llu us at 0x%04X; tWP max is %u ns [%s]", s.part,
                 ull(end_us - start_us), (unsigned)address, s.t_wp_max_ns, s.cite_wp);
        }
        bool id = false;
        if (write_a9_hv && s.id_base) {
            address |= 1u << 9; /* A9 at VH is a logic high */
            id = check_id_access(address, end_us);
            if (!id) {
                return;
            }
        }
        if (await_erase_pulse) {
            settle(start_us); /* the pulse must start within t_BLC: else settle() drops the code */
        }
        if (await_erase_pulse) { /* the pulse started within t_BLC */
            await_erase_pulse = false;
            seq.clear();
            if (end_us - start_us >= s.t_ewp_us) {
                pending_erase = true;
                begin_cycle(end_us);
            } else {
                rule(end_us, FIRMWARE, "erase_pulse",
                     "%s: /WE pulse of %llu us after the chip erase code; tEWP min is %llu us: no erase [%s]", s.part,
                     ull(end_us - start_us), ull(s.t_ewp_us), s.cite_erase);
                phase = IDLE;
                buffer.clear();
            }
            return;
        }
        settle(end_us);
        if (phase == CYCLE) {
            if (s.wc_write_unstated && !erase_cycle) {
                /* The model still drops the byte: the datasheet gives no
                 * write before the cycle ends. */
                rule(end_us, FIRMWARE, "t_wc_write",
                     "%s: write to 0x%04X %llu us before the end of the internal write cycle (tWC %llu us); the "
                     "datasheet does not say what the part does with it [%s]",
                     s.part, (unsigned)address, ull(cycle_end - end_us), ull(s.t_wc_us), s.cite);
            } else {
                rule(end_us, FIRMWARE, "t_wc_write",
                     "%s: write to 0x%04X during the internal write or erase cycle; the part does not take it [%s]",
                     s.part, (unsigned)address, erase_cycle ? s.cite_erase : s.cite);
            }
            return;
        }
        if (status_mode) {
            status_mode = false; /* the write that ends the SDP status read */
            return;
        }
        if (phase == LOAD && s.t_wph_us > 0 && start_us < last_strobe_end + s.t_wph_us) {
            rule(start_us, FIRMWARE, "t_wph",
                 "%s: byte at 0x%04X starts %llu us after the rise of the previous byte; tWPH min is %llu us [%s]",
                 s.part, (unsigned)address, ull(start_us - last_strobe_end), ull(s.t_wph_us), s.cite);
        }
        if (phase == LOAD && s.t_blc_min_us > 0 && start_us < last_strobe_start + s.t_blc_min_us) {
            rule(start_us, FIRMWARE, "t_blc_min",
                 "%s: byte at 0x%04X starts %llu us after the previous byte; t_BLC min is %llu us [%s]", s.part,
                 (unsigned)address, ull(start_us - last_strobe_start), ull(s.t_blc_min_us), s.cite);
        }
        if (s.t_dw_us && phase == IDLE && end_seen && start_us < end_seen_t + s.t_dw_us) {
            rule(start_us, FIRMWARE, "t_dw",
                 "%s: write %llu us after the read that found the end of the cycle; tDW min is %llu us [%s]", s.part,
                 ull(start_us - end_seen_t), ull(s.t_dw_us), s.cite_ac);
        }
        if (s.t_wph2_us && after_prefix && start_us < prefix_end + s.t_wph2_us) {
            rule(start_us, FIRMWARE, "t_wph2",
                 "%s: first data byte %llu us after the A0 byte of AA/55/A0; tWPH2 min is %llu us [%s]", s.part,
                 ull(start_us - prefix_end), ull(s.t_wph2_us), s.cite_ac);
        }
        after_prefix = false;
        if (phase == IDLE) {
            phase = LOAD;
            buffer.clear();
            seq.clear();
            unlocked = false;
            commands = s.has_sdp;
            pwa = false;
            load_start = start_us;
        }
        if (s.t_plw_us && end_us > load_start + s.t_plw_us) {
            rule(end_us, FIRMWARE, "t_plw", "%s: the page load is %llu us long; tPLW max is %llu us [%s]", s.part,
                 ull(end_us - load_start), ull(s.t_plw_us), s.cite);
        }
        last_strobe_end = end_us;
        last_strobe_start = start_us;
        last_address = address;
        last_id = id;
        last_data = data;

        const Cycle c{address, data, id};
        if (!commands) {
            load_data(c, end_us);
            if (s.byte_write) {
                begin_cycle(s.wc_from_fall ? start_us : end_us);
            }
            return;
        }
        seq.push_back(c);
        switch (decode_sequence()) {
            case SEQ_PREFIX:
                return; /* a valid partial command: not data */
            case SEQ_WRITE_PREFIX:
                pending_enable = true;
                after_prefix = true;
                prefix_end = end_us;
                break;
            case SEQ_DISABLE:
                pending_disable = true;
                break;
            case SEQ_STATUS:
                status_mode = true;
                status_block = block_of(seq[0].address);
                phase = IDLE;
                seq.clear();
                buffer.clear();
                return;
            case SEQ_ERASE:
                seq.clear();
                if (s.t_ewp_us) {
                    await_erase_pulse = true; /* the erase pulse follows within t_BLC */
                    return;
                }
                pending_erase = true;
                begin_cycle(end_us);
                return;
            default:
                /* Not a command: the bytes in seq are data. */
                commands = false;
                for (const Cycle& b : seq) {
                    load_data(b, end_us);
                }
                seq.clear();
                return;
        }
        /* After AA/55/A0 or the disable code, the next bytes are data that
         * the part writes (p.16 and p.17 note 4). */
        cmd_block = block_of(seq[0].address);
        unlocked = true;
        commands = false;
        seq.clear();
    }

    uint8_t read(uint32_t address, uint64_t t_us) override {
        address %= s.size;
        settle(t_us);
        before_power_up(t_us, s.t_pur_us, "tPUR", "a read", s.part, s.cite_pu);
        if (phase == IDLE && cycle_over && !end_seen) {
            end_seen = true; /* the status read that finds the end of the cycle */
            end_seen_t = t_us;
        }
        if (s.no_status && phase == CYCLE) {
            return 0xFF; /* D0-D7 high impedance: the bus floats */
        }
        bool id = false;
        if (is_hv(cur_a9) && s.id_base) {
            address |= 1u << 9;
            id = check_id_access(address, t_us);
        }
        uint8_t v = id ? id_mem[address - s.id_base] : mem[address];
        if (status_mode) {
            return (uint8_t)((v & 0xFE) | (sdp_enabled.at(status_block) ? 0x01 : 0x00));
        }
        if (s.has_plts && (phase == LOAD || phase == CYCLE)) {
            v = (uint8_t)((v & ~0x20) | (phase == CYCLE ? 0x20 : 0x00));
        }
        if (s.has_pwa_sdp_bits && phase == LOAD) {
            v = (uint8_t)((v & ~0x02) | (pwa ? 0x02 : 0x00));
        }
        if (s.has_pwa_sdp_bits && phase == CYCLE) {
            v = (uint8_t)((v & ~0x03) | (sdp_enabled.at(block_of(address)) ? 0x01 : 0x00));
        }
        if (phase == LOAD || phase == CYCLE) {
            /* A polling read: I/O7 of the last byte written is complemented,
             * I/O6 toggles (parts with the toggle bit). */
            if (address == last_address && id == last_id) {
                v = (uint8_t)((v & 0x7F) | (~last_data & 0x80));
            }
            if (s.has_toggle_bit) {
                v = (uint8_t)((v & ~0x40) | (toggle ? 0x40 : 0x00));
            }
            v |= s.status_float_mask;
        }
        return v;
    }

private:
    struct Cycle {
        uint32_t address;
        uint8_t data;
        bool id;
    };
    enum Phase { IDLE, LOAD, CYCLE };
    enum { SEQ_NONE, SEQ_PREFIX, SEQ_WRITE_PREFIX, SEQ_DISABLE, SEQ_ERASE, SEQ_STATUS };

    const Eeprom28Spec& s;
    Phase phase = IDLE;
    uint32_t load_page = 0;
    uint64_t load_start = 0;
    uint64_t last_strobe_end = 0;
    uint64_t last_strobe_start = 0;
    uint64_t cycle_end = 0;
    bool erase_cycle = false;  /* the cycle is a software chip erase */
    uint32_t last_address = 0xFFFFFFFF;
    bool last_id = false;
    uint8_t last_data = 0;
    bool toggle = false;
    bool was_enabled = false;
    std::vector<Cycle> buffer;
    std::vector<Cycle> seq;
    bool unlocked = false;  /* the load follows AA/55/A0 or the disable code */
    size_t cmd_block = 0;   /* the SDP block of that command */
    bool commands = true;   /* the bytes of the load can still be a command */
    bool pending_enable = false;
    bool pending_disable = false;
    bool pending_erase = false;
    bool await_erase_pulse = false; /* the erase code is in, the tEWP pulse is not */
    bool pwa = false;          /* the load left its page */
    bool status_mode = false;  /* AA/55/20 was written */
    size_t status_block = 0;

    Level cur_a9 = LOGIC_LOW;
    bool was_writing = false;
    bool write_a9_hv = false;
    bool write_oe_hv = false;
    bool was_oe_hv = false;
    uint64_t t_oe_vh = 0;
    bool in_hv_pulse = false;
    uint64_t hv_pulse_start = 0;
    uint64_t hv_pulse_end = 0;
    bool wait_th = false;
    uint64_t t_oe_low = 0;        /* /OE left VH during the chip erase pulse */
    uint64_t write_fall = 0;      /* the start of the current write */
    uint8_t cur_data = 0;
    bool cur_data_driven = false;
    uint32_t cur_lines = 0;
    bool after_prefix = false;    /* the last byte was the A0 byte of AA/55/A0 */
    uint64_t prefix_end = 0;
    bool cycle_over = false;      /* a cycle ran since the last write */
    bool end_seen = false;        /* a read found the end of that cycle */
    uint64_t end_seen_t = 0;

    /* RDY/BUSY pulls low while the shield drives its bus line high. */
    void check_rdy_busy(uint64_t t) {
        if (busy(t) && ((cur_lines >> s.rdy_busy_line) & 1)) {
            rule(t, FIRMWARE, "open_drain_driven",
                 "%s: the open-drain RDY/BUSY output pulls low while the shield drives bus line %u high; the pin "
                 "needs a pull-up resistor [%s]",
                 s.part, (unsigned)s.rdy_busy_line, s.cite_rdy);
        }
    }

    static unsigned long long ull(uint64_t v) { return (unsigned long long)v; }

    uint32_t block_size() const { return s.sdp_block_size ? s.sdp_block_size : s.size; }
    size_t block_of(uint32_t address) const { return address / block_size(); }

    /* SDP lets the part store this byte. */
    bool may_store(const Cycle& c) const {
        if (!s.has_sdp || !sdp_enabled.at(block_of(c.address))) {
            return true;
        }
        return unlocked && block_of(c.address) == cmd_block;
    }

    /* A9 at VH: the address must be one of the identification bytes, and A9
     * must be at VH. */
    bool check_id_access(uint32_t address, uint64_t t) {
        if (cur_a9 != VPE) {
            rule(t, FIRMWARE, "vh_level", "%s: A9 at %s; the identification bytes need VH (VPE) [%s]", s.part,
                 level_name(cur_a9), s.cite_id);
        }
        if (address < s.id_base || address >= s.id_base + id_mem.size()) {
            rule(t, FIRMWARE, "id_address",
                 "%s: A9 at VH with address 0x%04X; the identification bytes are 0x%04X-0x%04X [%s]", s.part,
                 (unsigned)address, (unsigned)s.id_base, (unsigned)(s.id_base + id_mem.size() - 1), s.cite_id);
            return false;
        }
        return true;
    }

    /* The chip erase with /OE at VH: /CE low and /OE at VH, then /WE low for
     * tW. */
    void hv_erase_pins(const Pins& p, bool oe_hv, uint64_t t) {
        if (wait_th && !oe_hv) {
            wait_th = false;
            if (t < hv_pulse_end + s.hv_erase_th_us) {
                rule(t, FIRMWARE, "erase_th", "%s: /OE left VH %llu us after /WE rose; tH min is %llu us [%s]", s.part,
                     ull(t - hv_pulse_end), ull(s.hv_erase_th_us), s.cite_hv_erase);
            }
        }
        const bool oe_low_first = s.hv_erase_oe_low_us && in_hv_pulse;
        if (oe_low_first && !oe_hv && was_oe_hv) {
            t_oe_low = t;
        }
        const bool pulse = (oe_hv || oe_low_first) && p.ce_low && p.we_low;
        if (pulse && !in_hv_pulse) {
            in_hv_pulse = true;
            hv_pulse_start = t;
            write_oe_hv = true; /* the socket's write cycle of this pulse is not a byte write */
            if (p.oe != VPE) {
                rule(t, FIRMWARE, "vh_level", "%s: /OE at %s for the chip erase; VH is VPE [%s]", s.part,
                     level_name(p.oe), s.cite_hv_erase);
            }
            if (t < t_oe_vh + s.hv_erase_ts_us) {
                rule(t, FIRMWARE, "erase_ts", "%s: /WE fell %llu us after /OE reached VH; tS min is %llu us [%s]",
                     s.part, ull(t - t_oe_vh), ull(s.hv_erase_ts_us), s.cite_hv_erase);
            }
        } else if (!pulse && in_hv_pulse) {
            in_hv_pulse = false;
            hv_pulse_end = t;
            if (t - hv_pulse_start < s.hv_erase_tw_us) {
                rule(t, FIRMWARE, "erase_tw", "%s: /WE low for %llu us with /OE at VH; tW min is %llu us [%s]", s.part,
                     ull(t - hv_pulse_start), ull(s.hv_erase_tw_us), s.cite_hv_erase);
            } else {
                hv_erases++;
                memset(mem.data(), 0xFF, mem.size());
            }
            if (s.hv_erase_oe_low_us) {
                if (oe_hv || t < t_oe_low + s.hv_erase_oe_low_us) {
                    rule(t, FIRMWARE, "erase_th", "%s: /OE was not low %llu us before /WE rose [%s]", s.part,
                         ull(s.hv_erase_oe_low_us), s.cite_hv_erase);
                }
            } else if (!oe_hv) {
                rule(t, FIRMWARE, "erase_th", "%s: /OE left VH before /WE rose; tH min is %llu us [%s]", s.part,
                     ull(s.hv_erase_th_us), s.cite_hv_erase);
            } else {
                wait_th = true;
            }
        }
    }

    /* The sequences of the SDP algorithms and the software chip erase,
     * compared on the address bits the part has. */
    int decode_sequence() const {
        static const Cycle disable[6] = {{0x5555, 0xAA, false}, {0x2AAA, 0x55, false}, {0x5555, 0x80, false},
                                         {0x5555, 0xAA, false}, {0x2AAA, 0x55, false}, {0x5555, 0x20, false}};
        static const Cycle erase[6] = {{0x5555, 0xAA, false}, {0x2AAA, 0x55, false}, {0x5555, 0x80, false},
                                       {0x5555, 0xAA, false}, {0x2AAA, 0x55, false}, {0x5555, 0x10, false}};
        const uint32_t mask = s.sdp_address_mask ? s.sdp_address_mask : block_size() - 1;
        size_t n = seq.size();
        for (size_t i = 1; i < n; i++) {
            if (block_of(seq[i].address) != block_of(seq[0].address)) {
                return SEQ_NONE; /* the bytes of a command are in one block */
            }
        }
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
        if (n == 3 && s.has_sdp_status_read && seq[2].data == 0x20 && (seq[2].address & mask) == (0x5555 & mask) &&
            match_first(disable, 2)) {
            return SEQ_STATUS;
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

    /* A data byte of the page load. */
    void load_data(const Cycle& c, uint64_t t) {
        const uint32_t page = c.address / s.page_size;
        if (buffer.empty()) {
            load_page = page;
        } else if (!s.page_from_last_byte && page != load_page) {
            rule(t, FIRMWARE, "page_leave", "%s: byte at 0x%04X leaves page 0x%04X during a page load [%s]", s.part,
                 (unsigned)c.address, (unsigned)(load_page * s.page_size), s.cite);
            pwa = true;
        }
        buffer.push_back(c);
    }

    void settle(uint64_t t) {
        if (phase == LOAD) {
            const uint64_t ref =
                s.blc_from_first ? load_start : (s.blc_from_fall ? last_strobe_start : last_strobe_end);
            if (t >= ref + s.t_blc_us && await_erase_pulse) {
                await_erase_pulse = false;
                rule(ref + s.t_blc_us, FIRMWARE, "erase_pulse",
                     "%s: no /WE pulse within t_BLC after the chip erase code; the part erases only on a pulse of "
                     "tEWP %llu us: no erase [%s]",
                     s.part, ull(s.t_ewp_us), s.cite_erase);
                phase = IDLE;
                seq.clear();
                buffer.clear();
            } else if (t >= ref + s.t_blc_us) {
                begin_cycle(ref + s.t_blc_us);
            }
        }
        if (phase == CYCLE && !cycle_never_ends && t >= cycle_end) {
            phase = IDLE;
        }
    }

    void begin_cycle(uint64_t t) {
        const Cycle* first = !buffer.empty() ? &buffer.front() : (!seq.empty() ? &seq.front() : nullptr);
        const bool refused = first ? !may_store(*first) : s.has_sdp && sdp_enabled.any() && !unlocked;
        if (s.page_leave_aborts && pwa) {
            /* The page write abort: the part starts no cycle. */
            phase = IDLE;
            pending_enable = pending_disable = pending_erase = false;
            seq.clear();
            buffer.clear();
            return;
        }
        if (s.protected_write_no_cycle && refused && !pending_enable && !pending_disable && !pending_erase) {
            /* Memory_Datasheets/06/X28C256.pdf p.3: a refused write with
             * SDP on gives no DATA polling. The datasheet gives no busy
             * time, so the model gives none and stores nothing. */
            phase = IDLE;
            seq.clear();
            buffer.clear();
            return;
        }
        phase = CYCLE;
        write_cycles++;
        cycle_over = true;
        end_seen = false;
        uint64_t length = s.t_wc_us;
        erase_cycle = pending_erase;
        if (pending_erase) {
            chip_erases++;
            memset(mem.data(), 0xFF, mem.size());
            length = s.t_ec_us;
        } else {
            /* An unfinished command prefix is a normal write (AT28C256.pdf
             * p.10: the addresses of a sequence can be written with data). */
            for (const Cycle& c : seq) {
                load_data(c, t);
            }
            if (!buffer.empty()) {
                /* CAT28C64B: the page of the last byte. */
                const uint32_t last_page = buffer.back().address / s.page_size;
                for (const Cycle& c : buffer) {
                    if (!may_store(c)) {
                        continue;
                    }
                    uint32_t a = c.address;
                    if (s.page_from_last_byte) {
                        a = last_page * s.page_size + c.address % s.page_size;
                    }
                    if (c.id) {
                        id_mem[a - s.id_base] = c.data;
                    } else if (stuck_addresses.count(a) == 0) {
                        mem[a] = c.data;
                    }
                }
            }
            if (pending_disable) {
                sdp_enabled.set(cmd_block, false);
            }
            if (pending_enable) {
                sdp_enabled.set(cmd_block, true); /* p. 10: active at the end of t_WC */
            }
        }
        pending_enable = pending_disable = pending_erase = false;
        seq.clear();
        buffer.clear();
        cycle_end = t + length;
        if (s.has_rdy_busy) {
            check_rdy_busy(t);
        }
    }
};

}  // namespace ds
