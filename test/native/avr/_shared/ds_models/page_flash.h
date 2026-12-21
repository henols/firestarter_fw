/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * A page-write flash with no VPP (protocol 0x05). The specs of the parts
 * (the Atmel AT29C and AT29LV parts, the Winbond W29C and W29EE parts and the
 * SST29EE010), their pages and the feature matrix are in page_flash_parts.h.
 *
 * Model rules (each key has a negative self-test in
 * test_ds_models/page_flash.cpp):
 *   - A write cycle is /CE and /WE low with /OE high (the socket gives it
 *     with Chip::strobe). The first byte opens a page load. The next byte
 *     must fall within t_BLC of the rise of the byte before. When
 *     t_load_end passes after the last rise with no byte, the load ends and
 *     the internal write cycle runs for t_WC.
 *     t_wc_write       a byte during the internal write, erase or busy cycle:
 *                      the part does not take it
 *     t_blc            (SST29EE010) the next byte falls after T_BLC max but
 *                      before T_BLCO, where the datasheet does not say if the
 *                      load continues
 *     page_leave       (parts with a fixed page address) a byte of a load is
 *                      in another page. The SST29EE010 writes all bytes to the
 *                      page of the last byte.
 *     sector_not_full  (AT29C010A) a stored sector was not fully loaded: the
 *                      bytes not loaded are indeterminate. The 3-byte enable
 *                      code and the 6-byte disable code each need the 128
 *                      bytes of a sector after them.
 *   - DATA polling: during the cycle (and during the load, on the
 *     SST29EE010), a read of the last byte loaded gives the complement of
 *     its bit 7. On the other parts a read during the load gives the array. Toggle bit: each new output
 *     enable (a fall of /OE or /CE) toggles I/O6. During the chip erase only
 *     the toggle bit is valid. The model reads the other bits as 1.
 *   - SDP: the command bytes at 5555/2AAA (A14-A0) are not data.
 *       AA/55/A0 then the data of one page: the data is written and SDP is on
 *       at the end of the cycle.
 *       AA/55/80/AA/55/20: SDP is off at the end of the cycle. On the
 *       AT29C010A, the data of one sector follows the code and is written.
 *     disable_data     (W29C020C, SST29EE010) a data byte after the disable
 *                      code in the same load: the disable flow has no data
 *       With SDP on, a load without AA/55/A0 stores nothing. The AT29C010A
 *       runs its timers for t_WC, the SST29EE010 is busy for about 300 us,
 *       the W29C020C does not start a write.
 *       With SDP off, an unfinished prefix is a normal write.
 *       The AT29LV256 has no disable code: SDP is always on.
 *   - Software chip erase AA/55/80/AA/55/10 (parts that document it, the
 *     AT29 parts through the Atmel "Software Chip Erase" note): every byte
 *     goes to FFh. SDP does not change. A locked boot block disables the chip
 *     erase.
 *   - Chip erase with /OE at VH (AT29C256): /CE and /WE low with /OE at VH
 *     erases every byte. The datasheet gives no time, so the model has no
 *     time rule for it.
 *     vh_level         /OE at a high voltage outside VH for the erase
 *     hv_abs           /OE above its absolute maximum
 *   - Boot block lockout AA/55/80/AA/55/40, then 00 to 00000H (the lower
 *     block) or FF to the last address (the upper block), then a pause. A
 *     block is 8 KB or 16 KB (boot_block_size). A page in a locked block does
 *     not change.
 *   - Software product ID: AA/55/90 (or AA/55/80/AA/55/60 where the part has
 *     it) enters the mode, AA/55/F0 exits it. Manufacturer code at A0 = 0,
 *     device code at A0 = 1. With boot blocks, 00002 and the address 14 below
 *     the top give FE (block can be programmed) or FF (locked).
 *     id_entry_short   (W29C010M, W29EE011) AA/55/90: the datasheet gives
 *                      only the 6-byte entry. The bytes are data.
 *     id_pause         an access before the pause after the entry or the
 *                      exit is over
 *     lockout_pause    an access before the pause after the lockout command
 *                      is over
 *     id_address       a read in product ID mode at an address that the
 *                      datasheet does not define
 *     id_mode_data     a data byte in product ID mode: the datasheet gives
 *                      only the exit
 *   - Hardware product ID (parts with VH): /CE and /OE low, /WE high, A9 at
 *     VH, the other address bits low except A0.
 *     vh_level         A9 at a high voltage outside VH for an ID read
 *     hw_id_address    A9 at VH and an address bit other than A0 and A9 high
 *     hv_abs           A9 above its absolute maximum
 *   - Supply and levels, checked at each read and each write cycle:
 *     vcc_range        (HARDWARE) VCC outside the operating range
 *     io_level         (HARDWARE, AT29LV256) a 1 on D0..D7 above the I/O
 *                      limit. bus_high_mv is the level of a 1 (the shield
 *                      drives 5 V).
 *   The socket records stray_hv for a high voltage on a pin that has no
 *   high-voltage function (/OE on the parts with no chip erase at VH, A9 on
 *   the SST29EE010).
 */

#pragma once

#include <string.h>

#include <set>
#include <vector>

#include "../ds_socket.h"

namespace ds {

struct PageFlashSpec {
    const char* part;
    const char* cite_page;     /* the page write section */
    const char* cite_sdp;      /* the SDP algorithms */
    const char* cite_id;       /* the software product ID entry and exit */
    const char* cite_erase;    /* the software chip erase */
    const char* cite_lockout;  /* the boot block lockout enable */
    const char* cite_hw_id;    /* the hardware product ID (A9 at VH) */
    const char* cite_abs;      /* the absolute maximum ratings */
    uint32_t size;
    uint32_t page_size;
    uint64_t t_wc_us;          /* write cycle, datasheet maximum */
    uint64_t t_blc_us;         /* byte load cycle max: a rise to the next fall */
    uint64_t t_load_end_us;    /* the load ends this long after the last rise */
    bool page_from_last_byte;  /* the page is the page of the last byte loaded */
    bool polls_during_load;    /* a read during the load is a polling read (else: the array) */
    bool full_sector_required; /* bytes not loaded are indeterminate; a code needs a full sector */
    bool shipped_with_sdp;     /* SDP is on when the part is new */
    uint64_t t_protected_us;   /* SDP on, a load without the code: busy time (0: no cycle) */
    bool disable_takes_data;   /* a sector of data follows the disable code */
    uint64_t t_ida_us;         /* the pause after the product ID entry and exit */
    bool alt_id_entry;         /* AA/55/80/AA/55/60 enters product ID mode */
    uint32_t id_mask;          /* product ID mode: these address bits must be low */
    uint8_t manufacturer_id;
    uint8_t device_id;
    uint64_t t_erase_us;       /* software chip erase (0: not in the datasheet) */
    bool has_boot_blocks;      /* two 8 KB lockout blocks at the bottom and the top */
    uint64_t t_lockout_us;     /* the pause after the lockout command */
    Band vh;                   /* VH on A9 for the hardware product ID (none: no such mode) */
    uint16_t a9_abs_max_mv;    /* A9 absolute maximum */
    const char* cite_vcc;      /* the VCC operating range */
    Band vcc;                  /* VCC for a read or a write cycle (none: not checked) */
    const char* cite_io;       /* the I/O input level limit */
    uint16_t io_max_mv;        /* a 1 on D0..D7 must not be above this level (0: no limit) */
    uint32_t boot_block_size;  /* each lockout block, at the bottom and at the top */
    uint32_t upper_lock_alt;   /* a second address that the datasheet gives for the upper lockout byte (0: none) */
    bool no_short_id_entry;    /* only AA/55/80/AA/55/60 enters product ID mode */
    bool no_sdp_disable;       /* SDP is always on: the part has no disable code */
    const char* cite_hv_erase; /* the chip erase with /OE at VH */
    /* The power-up times: no read before t_pur_us and no write before
     * t_puw_us after VCC rises (0: none). The part ignores a write before
     * t_puw_us. */
    uint64_t t_pur_us;
    uint64_t t_puw_us;
    const char* cite_pu;
    bool hv_erase;             /* /CE and /WE low with /OE at VH erase the part */
    uint16_t oe_abs_max_mv;    /* /OE absolute maximum (parts with hv_erase) */
};

class PageFlash : public Chip {
public:
    explicit PageFlash(const PageFlashSpec& spec) : mem(spec.size, 0xFF), sdp_enabled(spec.shipped_with_sdp), s(spec) {}

    std::vector<uint8_t> mem;
    bool sdp_enabled;
    bool lower_boot_block_locked = false;
    bool upper_boot_block_locked = false;
    uint32_t write_cycles = 0;     /* internal write cycles (not the chip erase) */
    uint32_t pages_stored = 0;
    uint32_t chip_erases = 0;      /* software and /OE at VH */
    uint32_t hv_erases = 0;        /* chip erases with /OE at VH */
    bool cycle_never_ends = false; /* fault: the internal write cycle does not end */
    /* The level of a 1 on D0..D7. The shield drives 5 V. A self-test sets a
     * lower level to drive the part as a 3.3 V system does. */
    uint16_t bus_high_mv = kLogicHighMv;

    bool idle(uint64_t t) {
        settle(t);
        return phase == IDLE && !id_mode;
    }
    bool in_id_mode() const { return id_mode; }

    uint8_t high_voltage_pins() const override {
        return (uint8_t)((s.vh.has() ? HV_A9 : 0) | (s.hv_erase ? HV_OE : 0));
    }

    void pins(const Pins& p, uint64_t t) override {
        if (s.a9_abs_max_mv && p.a9_mv > s.a9_abs_max_mv) {
            rule(t, FIRMWARE, "hv_abs", "%s: A9 at %u mV; the absolute maximum is %u mV [%s]", s.part, p.a9_mv,
                 s.a9_abs_max_mv, s.cite_abs);
        }
        if (s.oe_abs_max_mv && p.oe_mv > s.oe_abs_max_mv) {
            rule(t, FIRMWARE, "hv_abs", "%s: /OE at %u mV; the absolute maximum is %u mV [%s]", s.part, p.oe_mv,
                 s.oe_abs_max_mv, s.cite_abs);
        }
        cur_a9_mv = p.a9_mv;
        cur_oe_mv = p.oe_mv;
        cur_vcc_mv = p.vcc_mv;
        /* The toggle bit: a fall of /OE or /CE into a read. */
        const bool en = outputs_enabled(p);
        if (en && !was_enabled) {
            toggle = !toggle;
        }
        was_enabled = en;
    }

    void strobe(uint32_t address, uint8_t data, bool we_low, uint64_t start_us, uint64_t end_us) override {
        if (!we_low) {
            return;
        }
        address %= s.size;
        settle(start_us);
        check_levels(start_us, "write");
        if (before_power_up(start_us, s.t_puw_us, "tPUW", "a write", s.part, s.cite_pu)) {
            return; /* the write is inhibited */
        }
        if (s.io_max_mv && data != 0 && bus_high_mv > s.io_max_mv) {
            rule(start_us, HARDWARE, "io_level", "%s: data 0x%02X at %u mV on D0..D7; the I/O limit is %u mV [%s]",
                 s.part, data, bus_high_mv, s.io_max_mv, s.cite_io);
        }
        check_pause(start_us, "write");
        if (s.hv_erase && cur_oe_mv > kHighVoltageMv) {
            hv_chip_erase(start_us);
            return;
        }
        if (phase == CYCLE || phase == ERASE) {
            rule(start_us, FIRMWARE, "t_wc_write",
                 "%s: write to 0x%05X during the internal cycle; the part does not take it [%s]", s.part,
                 (unsigned)address, phase == ERASE ? s.cite_erase : s.cite_page);
            return;
        }
        if (phase == LOAD && start_us > last_strobe_end + s.t_blc_us) {
            rule(start_us, FIRMWARE, "t_blc",
                 "%s: byte at 0x%05X falls %llu us after the previous rise; T_BLC max is %llu us [%s]", s.part,
                 (unsigned)address, ull(start_us - last_strobe_end), ull(s.t_blc_us), s.cite_page);
        }
        if (phase == IDLE) {
            phase = LOAD;
            buffer.clear();
            seq.clear();
            unlocked = false;
            commands = true;
        }
        last_strobe_end = end_us;
        last_loaded_address = address;
        last_loaded_data = data;

        const Cycle c{address, data};
        if (!commands) {
            load_data(c, end_us);
            return;
        }
        seq.push_back(c);
        int decoded = decode_sequence();
        if (decoded == SEQ_SHORT_ID) {
            rule(start_us, FIRMWARE, "id_entry_short",
                 "%s: AA/55/90 is not a command; the product ID entry is AA/55/80/AA/55/60 [%s]", s.part, s.cite_id);
            decoded = SEQ_NONE;
        }
        switch (decoded) {
            case SEQ_PREFIX:
                return; /* a valid partial command: not data */
            case SEQ_WRITE_PREFIX:
                pending_enable = true;
                break;
            case SEQ_DISABLE:
                pending_disable = true;
                break;
            case SEQ_ERASE:
                start_erase(end_us);
                return;
            case SEQ_ID_ENTRY:
            case SEQ_ID_EXIT:
                end_load();
                id_mode = decoded == SEQ_ID_ENTRY;
                start_pause(end_us, s.t_ida_us, "id_pause", id_mode ? "the product ID entry" : "the product ID exit",
                            s.cite_id);
                return;
            case SEQ_LOCK_LOWER:
            case SEQ_LOCK_UPPER:
                end_load();
                if (decoded == SEQ_LOCK_LOWER) {
                    lower_boot_block_locked = true;
                } else {
                    upper_boot_block_locked = true;
                }
                start_pause(end_us, s.t_lockout_us, "lockout_pause", "the boot block lockout", s.cite_lockout);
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
        /* After AA/55/A0 or the disable code, the next bytes of the load are
         * data. */
        unlocked = true;
        commands = false;
        seq.clear();
    }

    uint8_t read(uint32_t address, uint64_t t_us) override {
        address %= s.size;
        settle(t_us);
        check_levels(t_us, "read");
        check_pause(t_us, "read");
        before_power_up(t_us, s.t_pur_us, "tPUR", "a read", s.part, s.cite_pu);
        if (s.vh.has() && cur_a9_mv > kHighVoltageMv) {
            return hardware_id(address, t_us);
        }
        if (phase == ERASE) {
            return (uint8_t)(0xBF | (toggle ? 0x40 : 0x00));
        }
        if (polling()) {
            uint8_t v = mem[address];
            if (address == last_loaded_address) {
                v = (uint8_t)((v & 0x7F) | (~last_loaded_data & 0x80));
            }
            return (uint8_t)((v & ~0x40) | (toggle ? 0x40 : 0x00));
        }
        if (id_mode) {
            return software_id(address, t_us);
        }
        return mem[address];
    }

private:
    struct Cycle {
        uint32_t address;
        uint8_t data;
    };
    enum Phase { IDLE, LOAD, CYCLE, ERASE };
    enum {
        SEQ_NONE,
        SEQ_PREFIX,
        SEQ_WRITE_PREFIX,
        SEQ_DISABLE,
        SEQ_ERASE,
        SEQ_ID_ENTRY,
        SEQ_SHORT_ID,
        SEQ_ID_EXIT,
        SEQ_LOCK_LOWER,
        SEQ_LOCK_UPPER
    };

    const PageFlashSpec& s;
    Phase phase = IDLE;
    bool id_mode = false;
    uint64_t last_strobe_end = 0;
    uint64_t cycle_end = 0;
    uint32_t load_page = 0;
    uint32_t last_loaded_address = 0xFFFFFFFF;
    uint8_t last_loaded_data = 0;
    bool toggle = false;
    bool was_enabled = false;
    uint16_t cur_a9_mv = 0;
    uint16_t cur_oe_mv = 0;
    uint16_t cur_vcc_mv = kVccMv;
    std::vector<Cycle> buffer;
    std::vector<Cycle> seq;
    bool unlocked = false;  /* the load follows AA/55/A0 or the disable code */
    bool commands = true;   /* the bytes of the load can still be a command */
    bool pending_enable = false;
    bool pending_disable = false;

    /* A pause that the datasheet flow requires after a command. */
    uint64_t pause_start = 0;
    uint64_t pause_until = 0;
    const char* pause_key = "";
    const char* pause_what = "";
    const char* pause_cite = "";

    static unsigned long long ull(uint64_t v) { return (unsigned long long)v; }

    void start_pause(uint64_t t, uint64_t length, const char* key, const char* what, const char* cite) {
        pause_start = t;
        pause_until = t + length;
        pause_key = key;
        pause_what = what;
        pause_cite = cite;
    }

    void check_pause(uint64_t t, const char* access) {
        if (pause_until == 0 || t >= pause_until) {
            return;
        }
        rule(t, FIRMWARE, pause_key, "%s: %s %llu us after %s; the flow needs a pause of %llu us [%s]", s.part, access,
             ull(t - pause_start), pause_what, ull(pause_until - pause_start), pause_cite);
        pause_until = 0; /* one record per pause */
    }

    /* VCC must be in the operating range for each access. */
    void check_levels(uint64_t t, const char* access) {
        if (s.vcc.has() && !s.vcc.contains(cur_vcc_mv)) {
            rule(t, HARDWARE, "vcc_range", "%s: %s at VCC %u mV; VCC is %u-%u mV [%s]", s.part, access, cur_vcc_mv,
                 s.vcc.min_mv, s.vcc.max_mv, s.cite_vcc);
        }
    }

    /* /CE and /WE low with /OE at VH: the chip erase of the mode table. */
    void hv_chip_erase(uint64_t t) {
        if (!s.vh.contains(cur_oe_mv)) {
            rule(t, FIRMWARE, "vh_level", "%s: /OE at %u mV for the chip erase; VH is %u-%u mV [%s]", s.part,
                 cur_oe_mv, s.vh.min_mv, s.vh.max_mv, s.cite_hv_erase);
        }
        end_load();
        if (lower_boot_block_locked || upper_boot_block_locked) {
            return;
        }
        chip_erases++;
        hv_erases++;
        memset(mem.data(), 0xFF, mem.size());
    }

    /* A read is a polling read: the cycle of a write, and the load on a part
     * that polls during the load. */
    bool polling() const {
        return phase == CYCLE || (phase == LOAD && s.polls_during_load);
    }

    uint8_t software_id(uint32_t address, uint64_t t) {
        if (s.has_boot_blocks && address == 0x00002) {
            return lower_boot_block_locked ? 0xFF : 0xFE;
        }
        if (s.has_boot_blocks && address == s.size - 14) {
            return upper_boot_block_locked ? 0xFF : 0xFE;
        }
        if ((address & s.id_mask) != 0) {
            rule(t, FIRMWARE, "id_address", "%s: product ID read at 0x%05X; address bits 0x%05X must be low [%s]",
                 s.part, (unsigned)address, (unsigned)s.id_mask, s.cite_id);
            return 0xFF;
        }
        return (address & 1) ? s.device_id : s.manufacturer_id;
    }

    uint8_t hardware_id(uint32_t address, uint64_t t) {
        if (!s.vh.contains(cur_a9_mv)) {
            rule(t, FIRMWARE, "vh_level", "%s: A9 at %u mV for the product ID; VH is %u-%u mV [%s]", s.part,
                 cur_a9_mv, s.vh.min_mv, s.vh.max_mv, s.cite_hw_id);
        }
        const uint32_t others = address & ~(uint32_t)0x201;
        if (others != 0) {
            rule(t, FIRMWARE, "hw_id_address",
                 "%s: A9 at VH with address 0x%05X; the address bits other than A0 must be low [%s]", s.part,
                 (unsigned)address, s.cite_hw_id);
            return 0xFF;
        }
        return (address & 1) ? s.device_id : s.manufacturer_id;
    }

    /* The command sequences, decoded on A14-A0 (each part's command table).
     * The seventh byte of the boot block lockout is a full address. */
    int decode_sequence() const {
        const size_t n = seq.size();
        auto at = [&](size_t i, uint32_t a, uint8_t d) {
            return (seq[i].address & 0x7FFF) == a && seq[i].data == d;
        };
        if (!at(0, 0x5555, 0xAA)) {
            return SEQ_NONE;
        }
        if (n >= 2 && !at(1, 0x2AAA, 0x55)) {
            return SEQ_NONE;
        }
        if (n < 3) {
            return SEQ_PREFIX;
        }
        if (at(2, 0x5555, 0xA0)) {
            return SEQ_WRITE_PREFIX;
        }
        if (at(2, 0x5555, 0x90)) {
            return s.no_short_id_entry ? SEQ_SHORT_ID : SEQ_ID_ENTRY;
        }
        if (at(2, 0x5555, 0xF0)) {
            return SEQ_ID_EXIT;
        }
        if (!at(2, 0x5555, 0x80)) {
            return SEQ_NONE;
        }
        if (n >= 4 && !at(3, 0x5555, 0xAA)) {
            return SEQ_NONE;
        }
        if (n >= 5 && !at(4, 0x2AAA, 0x55)) {
            return SEQ_NONE;
        }
        if (n < 6) {
            return SEQ_PREFIX;
        }
        if (at(5, 0x5555, 0x20)) {
            return s.no_sdp_disable ? SEQ_NONE : SEQ_DISABLE;
        }
        if (at(5, 0x5555, 0x10)) {
            return s.t_erase_us > 0 ? SEQ_ERASE : SEQ_NONE;
        }
        if (at(5, 0x5555, 0x60)) {
            return s.alt_id_entry ? SEQ_ID_ENTRY : SEQ_NONE;
        }
        if (!s.has_boot_blocks || !at(5, 0x5555, 0x40)) {
            return SEQ_NONE;
        }
        if (n < 7) {
            return SEQ_PREFIX;
        }
        if (seq[6].address == 0 && seq[6].data == 0x00) {
            return SEQ_LOCK_LOWER;
        }
        if ((seq[6].address == s.size - 1 || (s.upper_lock_alt && seq[6].address == s.upper_lock_alt)) &&
            seq[6].data == 0xFF) {
            return SEQ_LOCK_UPPER;
        }
        return SEQ_NONE;
    }

    /* A data byte of the page load. */
    void load_data(const Cycle& c, uint64_t t) {
        if (id_mode) {
            rule(t, FIRMWARE, "id_mode_data",
                 "%s: data byte 0x%02X to 0x%05X in product ID mode; the flow gives only the exit [%s]", s.part,
                 c.data, (unsigned)c.address, s.cite_id);
            return;
        }
        if (pending_disable && !s.disable_takes_data) {
            rule(t, FIRMWARE, "disable_data",
                 "%s: data byte 0x%02X to 0x%05X after the SDP disable code; the disable flow has no data [%s]",
                 s.part, c.data, (unsigned)c.address, s.cite_sdp);
            return;
        }
        const uint32_t page = c.address / s.page_size;
        if (buffer.empty()) {
            load_page = page;
        } else if (!s.page_from_last_byte && page != load_page) {
            rule(t, FIRMWARE, "page_leave", "%s: byte at 0x%05X leaves page 0x%05X during a page load [%s]", s.part,
                 (unsigned)c.address, (unsigned)(load_page * s.page_size), s.cite_page);
        }
        buffer.push_back(c);
    }

    bool locked(uint32_t page_start) const {
        if (lower_boot_block_locked && page_start < s.boot_block_size) {
            return true;
        }
        return upper_boot_block_locked && page_start >= s.size - s.boot_block_size;
    }

    /* The load ends with no write (a command that is not a write). */
    void end_load() {
        phase = IDLE;
        seq.clear();
        buffer.clear();
        unlocked = pending_enable = pending_disable = false;
    }

    void start_erase(uint64_t t) {
        end_load();
        if (lower_boot_block_locked || upper_boot_block_locked) {
            return; /* the chip erase is disabled */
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
        if ((phase == CYCLE || phase == ERASE) && !cycle_never_ends && t >= cycle_end) {
            phase = IDLE;
        }
    }

    void begin_cycle(uint64_t t) {
        /* An unfinished command prefix is data. */
        for (const Cycle& c : seq) {
            load_data(c, t);
        }
        seq.clear();
        if (buffer.empty() && !unlocked) {
            end_load(); /* no byte was taken */
            return;
        }
        uint64_t length = s.t_wc_us;
        if (sdp_enabled && !unlocked) {
            length = s.t_protected_us; /* no code: nothing is written */
        } else {
            store_page(t);
        }
        if (pending_disable) {
            sdp_enabled = false;
        }
        if (pending_enable) {
            sdp_enabled = true; /* at the end of the cycle; the model sets it now */
        }
        end_load();
        if (length == 0) {
            return;
        }
        phase = CYCLE;
        write_cycles++;
        cycle_end = t + length;
    }

    void store_page(uint64_t t) {
        uint32_t page = load_page;
        if (s.page_from_last_byte && !buffer.empty()) {
            page = buffer.back().address / s.page_size;
        }
        const uint32_t base = page * s.page_size;
        std::vector<bool> loaded(s.page_size, false);
        for (const Cycle& c : buffer) {
            const uint32_t a = s.page_from_last_byte ? base + c.address % s.page_size : c.address;
            if (a / s.page_size == page) {
                loaded[a - base] = true;
            }
        }
        uint32_t count = 0;
        for (uint32_t i = 0; i < s.page_size; i++) {
            count += loaded[i] ? 1 : 0;
        }
        if (s.full_sector_required && count < s.page_size) {
            rule(t, FIRMWARE, "sector_not_full",
                 "%s: %u of the %u bytes of sector 0x%05X loaded; the others are indeterminate [%s]", s.part,
                 (unsigned)count, (unsigned)s.page_size, (unsigned)base, unlocked ? s.cite_sdp : s.cite_page);
        }
        if (buffer.empty() || locked(base)) {
            return;
        }
        for (const Cycle& c : buffer) {
            const uint32_t a = s.page_from_last_byte ? base + c.address % s.page_size : c.address;
            if (a / s.page_size == page) {
                mem[a] = c.data;
            }
        }
        for (uint32_t i = 0; i < s.page_size; i++) {
            if (!loaded[i]) {
                /* FFh, or indeterminate: the model inverts the old byte. */
                mem[base + i] = s.full_sector_required ? (uint8_t)~mem[base + i] : 0xFF;
            }
        }
        pages_stored++;
    }
};

}  // namespace ds
