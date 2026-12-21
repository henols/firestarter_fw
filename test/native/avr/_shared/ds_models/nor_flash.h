/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * A 5 V embedded-algorithm NOR flash (protocol 0x06): the AMD Am29F040B and
 * Am29F002BT, the Hyundai HY29F040A and the SST SST39SF040. The specs of the
 * parts, their pages and the feature matrix are in nor_flash_parts.h.
 *
 * Model rules (each key has a negative self-test in
 * test_ds_models/nor_flash.cpp):
 *   - Command cycles compare only the address bits the part decodes
 *     (cmd_mask). A wrong cycle aborts the sequence to read mode. F0 resets
 *     the sequence and ends autoselect.
 *   - Program AA/55/A0/PA-PD runs for program_us. A bit cannot go from 0 to
 *     1: on the AMD and Hyundai parts the program then does not end, and DQ5
 *     goes to 1 at program_max_us. A program in a protected sector ends after
 *     about 2 us with no change.
 *     program_not_erased  (SST39SF040) the byte to program is not erased.
 *                         The datasheet does not say what the part does then.
 *                         The model ends the program after TBP and changes
 *                         only 1 bits to 0.
 *   - Chip erase AA/55/80/AA/55/10 erases every sector that is not protected.
 *     Sector erase AA/55/80/AA/55/SA-30: on the parts with a time-out window,
 *     each further SA/30 inside the window adds a sector and starts the window
 *     again. Any other command in the window ends the erase before it starts.
 *     When every selected sector is protected, the part is busy about 100 us
 *     with no change.
 *   - While a program or erase runs, a read gives status: DQ7 is the
 *     complement of bit 7 of the datum (program) or 0 (erase), DQ6 toggles on
 *     each new output enable (/OE or /CE), DQ5 is 1 after the timing limit
 *     (AMD, Hyundai), DQ3 is 1 when the erase has started (after the window),
 *     DQ2 toggles at the addresses of the sectors selected for erase (AMD).
 *     DQ7 and DQ2 are valid only at a valid address (VA, AMD and Hyundai):
 *     elsewhere the model gives DQ7 the "done" value and DQ2 does not toggle.
 *     DQ6 is valid at any address (AM29F040B.pdf p.23 Figure 12).
 *   - Writes during a program or a running erase are ignored, the reset
 *     included, but F0 after DQ5 = 1 returns the part to read mode.
 *     command_during_erase (HY29F040A) a command other than Erase Suspend or
 *                         Erase Resume while the sector erase runs: p.9 and
 *                         p.10 say it resets the part and leaves the data of
 *                         the sectors undefined (p.12 says it is ignored)
 *   - Erase Suspend B0 (parts that have it), during a sector erase or its
 *     window: the part stops the erase within suspend_us. Then a read in an
 *     erase-suspended sector gives status (DQ7 1, DQ6 does not toggle, DQ2
 *     toggles on AMD), a read in another sector gives data, a program in
 *     another sector runs, autoselect works. Erase Resume 30 continues the
 *     erase. B0 during a chip erase or a program is ignored.
 *     suspended_sector_program a program in an erase-suspended sector: the
 *                         datasheet allows a program only in the other
 *                         sectors
 *   - Autoselect (software): AA/55/90, reads at XX00 (manufacturer), XX01
 *     (device), SA X02 (sector protect: 01 protected, 00 not). SST: AA/55/90,
 *     reads at 0 and 1, exit F0 or AA/55/F0.
 *     id_address          a read in autoselect or ID mode at an address that
 *                         the datasheet does not define
 *   - Autoselect (hardware, AMD and Hyundai): A9 at VID, /CE and /OE low, A6
 *     low, A1 and A0 select the code.
 *     vh_level            A9 (or /OE for the protect pulse) at a high voltage
 *                         outside VID
 *     hw_id_address       A9 at VID with A6 high, or A1 and A0 both high
 *     hv_abs              A9 or /OE above the absolute maximum
 *   - Sector protect (HY29F040A p.6, Fig 13): A9 and /OE at VID, /CE low, a
 *     /WE pulse of at least tWPP1 protects the sector at A18-A16.
 *   The socket records stray_hv for a high voltage on a pin that has no
 *   high-voltage function.
 */

#pragma once

#include <string.h>

#include <set>
#include <vector>

#include "../ds_socket.h"

namespace ds {

struct NorSpec {
    const char* part;
    const char* cite_cmd;       /* the command definitions table */
    const char* cite_status;    /* the Data# Polling section */
    const char* cite_erase;     /* the sector erase and the erase suspend */
    const char* cite_program;   /* the program section */
    const char* cite_id;        /* the autoselect or product ID */
    const char* cite_abs;       /* the absolute maximum ratings */
    uint32_t size;
    uint32_t cmd_mask;          /* address bits decoded in unlock and command cycles */
    uint32_t unlock1;           /* already masked, e.g. 0x555 or 0x5555 */
    uint32_t unlock2;
    const uint32_t* sector_starts;
    int sector_count;
    uint8_t manufacturer_id;
    uint8_t device_id;
    bool has_dq5;               /* DQ5 exceeded timing limits */
    bool has_dq3;               /* DQ3 sector erase timer */
    bool has_dq2;               /* DQ2 toggles in the sectors selected for erase */
    bool va_status;             /* DQ7 and DQ2 are valid only at a valid address */
    bool sst_id;                /* SST software ID: reads at 0 and 1 only; F0 exits */
    bool must_be_erased;        /* a program needs an erased byte (SST) */
    bool command_during_erase_rule; /* HY29F040A p.9-10 */
    uint64_t program_us;        /* this model's program time: the datasheet maximum */
    uint64_t program_max_us;    /* DQ5 goes to 1 after this */
    uint64_t sector_erase_us;   /* the datasheet maximum */
    uint64_t chip_erase_us;     /* the typical value: the maximum has its own test (#265) */
    uint64_t erase_window_us;   /* sector erase time-out (0: no window) */
    uint64_t suspend_us;        /* erase suspend latency max (0: no erase suspend) */
    uint64_t protected_program_us;
    uint64_t protected_erase_us;
    uint64_t outputs_settle_us; /* SST: DQ0-DQ6 valid 1 us after DQ7 */
    Band vid;                   /* A9 for the hardware autoselect (none: no such mode) */
    uint16_t a9_abs_max_mv;
    uint16_t oe_abs_max_mv;     /* 0: no high voltage on /OE */
    uint64_t protect_pulse_us;  /* the sector protect /WE pulse (0: not in the datasheet) */
};

class NorFlash : public Chip {
public:
    explicit NorFlash(const NorSpec& spec) : s(spec), mem(spec.size, 0xFF) {}

    /* Fault injection. */
    std::set<int> protected_sectors;
    std::set<uint32_t> failing_addresses; /* a program here never completes */

    /* Status reads that returned DQ5 = 1. */
    uint32_t dq5_status_reads = 0;
    /* Commands the part accepted, for a test that needs them. */
    uint32_t programs_started = 0;
    uint32_t chip_erases = 0;
    uint32_t sector_erases = 0;

    std::vector<uint8_t> mem;

    int sector_of(uint32_t address) const {
        int sector = 0;
        for (int i = 0; i < s.sector_count; i++) {
            if (address >= s.sector_starts[i]) {
                sector = i;
            }
        }
        return sector;
    }
    uint32_t sector_end(int sector) const {
        return sector + 1 < s.sector_count ? s.sector_starts[sector + 1] : s.size;
    }
    bool busy() const { return prog_active || (erase_active && !suspended); }
    bool erase_suspended() const { return erase_active && suspended; }
    bool in_read_mode() const { return !busy() && !erase_active && !autoselect && cycle == 0; }
    /* The sectors that the running or suspended erase selected. */
    const std::set<int>& erase_sectors() const { return erase_set; }

    /* Moves the model to time t (a test can call it between accesses). */
    void advance(uint64_t t) { update(t); }

    uint8_t high_voltage_pins() const override {
        return (uint8_t)((s.vid.has() ? HV_A9 : 0) | (s.oe_abs_max_mv ? HV_OE : 0));
    }

    /* Read: /CE and /OE low and /WE high. /OE at a high voltage is not low. */
    bool outputs_enabled(const Pins& p) const override {
        return p.ce_low && p.oe_low && p.oe_mv <= kLogicLowMaxMv && !p.we_low;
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
        const bool en = outputs_enabled(p);
        if (en && !was_enabled) {
            toggle = !toggle;
        }
        was_enabled = en;

        const bool a9_hv = p.a9_mv > kHighVoltageMv;
        const bool oe_hv = p.oe_mv > kHighVoltageMv;
        const bool w = p.ce_low && p.we_low && !p.oe_low;
        if (w && !was_writing) {
            write_hv = a9_hv || oe_hv; /* not a command write */
        }
        was_writing = w;
        if (s.protect_pulse_us) {
            protect_pins(p, a9_hv && oe_hv, t);
        }
    }

    void strobe(uint32_t address, uint8_t data, bool we_low, uint64_t start_us, uint64_t end_us) override {
        (void)start_us;
        if (!we_low || write_hv) {
            return; /* a /CE pulse with /WE high, or the protect pulse */
        }
        address %= s.size;
        update(end_us);

        if (prog_active) {
            if (failed && data == 0xF0) {
                /* DQ5 = 1: the reset returns the part to read mode (also in
                 * erase suspend). */
                prog_active = false;
                failed = false;
                reset_mode();
            }
            return; /* the part ignores commands during the program */
        }
        if (erase_active && !suspended && window_end == 0) {
            running_erase_write(data, end_us);
            return;
        }
        if (erase_active && window_end != 0) {
            window_write(address, data, end_us);
            return;
        }
        if (erase_active && suspended && data == 0x30 && cycle == 0 && !autoselect) {
            suspended = false; /* Erase Resume */
            erase_end = end_us + remaining_us;
            return;
        }
        if (erase_active && suspended && data == 0xB0 && cycle == 0) {
            return; /* already suspended */
        }
        command_write(address, data, end_us);
    }

    uint8_t read(uint32_t address, uint64_t t_us) override {
        address %= s.size;
        update(t_us);
        if (s.vid.has() && cur_a9_mv > kHighVoltageMv) {
            return hardware_autoselect(address, t_us);
        }
        if (prog_active) {
            return program_status(address);
        }
        if (erase_active && !suspended) {
            return erase_status(address);
        }
        if (erase_active && suspended && !autoselect && erase_set.count(sector_of(address))) {
            /* An erase-suspended sector: DQ7 = 1, DQ6 does not toggle, DQ2
             * toggles (AMD). */
            uint8_t v = (uint8_t)(0x80 | (frozen_dq6 ? 0x40 : 0x00));
            if (s.has_dq2 && toggle) {
                v |= 0x04;
            }
            return v;
        }
        if (autoselect) {
            return software_autoselect(address, t_us);
        }
        uint8_t v = mem[address];
        if (t_us < done_us + s.outputs_settle_us && address == last_op_address) {
            /* SST39SF0x0A.pdf p.6 3.6: after DQ7 shows true data, DQ0-DQ6
             * can stay invalid for 1 us. */
            return (uint8_t)((v & 0x80) | (~v & 0x7F));
        }
        return v;
    }

private:
    /* A level at or below this is a logic low on /OE. */
    static const uint16_t kLogicLowMaxMv = 800;

    const NorSpec& s;
    int cycle = 0;
    bool program_next = false;
    bool autoselect = false;
    uint16_t cur_a9_mv = 0;
    bool toggle = false;
    bool frozen_dq6 = false;
    bool was_enabled = false;
    bool was_writing = false;
    bool write_hv = false;

    /* Program. */
    bool prog_active = false;
    uint32_t prog_address = 0;
    uint8_t prog_data = 0;
    uint64_t prog_start = 0;
    uint64_t prog_end = 0;  /* UINT64_MAX: does not end */
    bool prog_noop = false;
    bool failed = false;    /* DQ5 = 1 */

    /* Erase. */
    bool erase_active = false;
    bool chip = false;
    std::set<int> erase_set;      /* the selected sectors that are not protected */
    bool erase_noop = false;      /* every selected sector is protected */
    uint64_t window_end = 0;      /* the sector erase starts here (0: started) */
    uint64_t erase_end = 0;
    bool suspend_requested = false;
    uint64_t suspend_at = 0;
    bool suspended = false;
    uint64_t remaining_us = 0;

    uint64_t done_us = 0;
    uint32_t last_op_address = 0xFFFFFFFF;

    /* The sector protect pulse (HY29F040A). */
    bool in_protect_pulse = false;
    uint64_t protect_start = 0;
    uint32_t protect_address = 0;

    static unsigned long long ull(uint64_t v) { return (unsigned long long)v; }

    void reset_mode() {
        cycle = 0;
        program_next = false;
        autoselect = false;
    }

    void command_write(uint32_t address, uint8_t data, uint64_t t) {
        const uint32_t a = address & s.cmd_mask;
        if (cycle == 3 && program_next) {
            cycle = 0;
            program_next = false;
            begin_program(address, data, t);
            return;
        }
        if (data == 0xF0) {
            reset_mode(); /* the reset, alone or as the third cycle (AA/55/F0) */
            return;
        }
        switch (cycle) {
        case 0:
            if (a == s.unlock1 && data == 0xAA) {
                cycle = 1;
            }
            return;
        case 1:
            cycle = (a == s.unlock2 && data == 0x55) ? 2 : 0;
            return;
        case 2:
            cycle = 0;
            if (a != s.unlock1) {
                return;
            }
            if (data == 0x90) {
                autoselect = true;
            } else if (data == 0xA0) {
                cycle = 3;
                program_next = true;
            } else if (data == 0x80) {
                cycle = 3;
            }
            return;
        case 3:
            cycle = (a == s.unlock1 && data == 0xAA) ? 4 : 0;
            return;
        case 4:
            cycle = (a == s.unlock2 && data == 0x55) ? 5 : 0;
            return;
        case 5:
            cycle = 0;
            if (erase_active) {
                return; /* an erase command in erase suspend: not in the datasheet */
            }
            if (a == s.unlock1 && data == 0x10) {
                begin_erase(true, address, t);
            } else if (data == 0x30) {
                begin_erase(false, address, t);
            }
            return;
        }
    }

    /* A write while the erase runs (after the window). */
    void running_erase_write(uint8_t data, uint64_t t) {
        if (failed && data == 0xF0) {
            erase_active = false;
            failed = false;
            reset_mode();
            return;
        }
        if (data == 0xB0 && !chip && s.suspend_us) {
            if (!suspend_requested) {
                suspend_requested = true;
                suspend_at = t + s.suspend_us;
            }
            return;
        }
        if (data == 0x30 && !chip && s.suspend_us) {
            return; /* Erase Resume while not suspended: ignored */
        }
        if (s.command_during_erase_rule && !chip) {
            rule(t, FIRMWARE, "command_during_erase",
                 "%s: command 0x%02X while the sector erase runs; it resets the part and the data of the sectors "
                 "is undefined [%s]",
                 s.part, data, s.cite_erase);
        }
        /* Ignored (AMD p.10: "All other commands are ignored"). */
    }

    /* A write in the sector erase time-out window. */
    void window_write(uint32_t address, uint8_t data, uint64_t t) {
        if (data == 0xB0 && s.suspend_us) {
            /* The window ends at once and the erase is suspended. */
            window_end = 0;
            suspended = true;
            frozen_dq6 = toggle;
            remaining_us = s.sector_erase_us;
            return;
        }
        if (data == 0x30) {
            /* One more sector: SA/30 (HY29F040A.pdf p.9, Fig 2). */
            const int sec = sector_of(address);
            if (!protected_sectors.count(sec)) {
                erase_set.insert(sec);
            }
            erase_noop = erase_set.empty();
            window_end = t + s.erase_window_us;
            return;
        }
        /* Any other command resets the part to read mode before the erase
         * starts. The command is not taken. */
        erase_active = false;
        window_end = 0;
        erase_set.clear();
        reset_mode();
    }

    void begin_program(uint32_t address, uint8_t data, uint64_t t) {
        if (erase_active && suspended && erase_set.count(sector_of(address))) {
            rule(t, FIRMWARE, "suspended_sector_program",
                 "%s: program at 0x%05X in a sector whose erase is suspended; only the other sectors can be "
                 "programmed [%s]",
                 s.part, (unsigned)address, s.cite_erase);
            return;
        }
        programs_started++;
        prog_active = true;
        prog_start = t;
        prog_address = address;
        prog_data = data;
        failed = false;
        prog_noop = protected_sectors.count(sector_of(address)) != 0;
        if (prog_noop) {
            prog_end = t + s.protected_program_us;
            return;
        }
        if (s.must_be_erased && mem[address] != 0xFF) {
            rule(t, FIRMWARE, "program_not_erased",
                 "%s: program of 0x%02X at 0x%05X, which holds 0x%02X; the byte must be erased first [%s]", s.part,
                 data, (unsigned)address, mem[address], s.cite_program);
        }
        if (failing_addresses.count(address) || (!s.must_be_erased && (mem[address] & data) != data)) {
            /* A failing byte, or a 0 to 1 change on an AMD or Hyundai part:
             * the part runs to its limit and sets DQ5. A part without DQ5
             * stays busy. */
            prog_end = UINT64_MAX;
        } else {
            prog_end = t + s.program_us;
        }
    }

    void begin_erase(bool is_chip, uint32_t address, uint64_t t) {
        erase_active = true;
        chip = is_chip;
        failed = false;
        suspend_requested = false;
        suspended = false;
        erase_set.clear();
        if (is_chip) {
            chip_erases++;
            for (int i = 0; i < s.sector_count; i++) {
                if (!protected_sectors.count(i)) {
                    erase_set.insert(i);
                }
            }
        } else {
            sector_erases++;
            const int sec = sector_of(address);
            if (!protected_sectors.count(sec)) {
                erase_set.insert(sec);
            }
        }
        erase_noop = erase_set.empty();
        last_op_address = address;
        if (!is_chip && s.erase_window_us) {
            window_end = t + s.erase_window_us;
            return;
        }
        window_end = 0;
        erase_end = t + erase_length();
    }

    uint64_t erase_length() const {
        if (erase_noop) {
            return s.protected_erase_us;
        }
        return chip ? s.chip_erase_us : s.sector_erase_us;
    }

    void update(uint64_t t) {
        if (prog_active) {
            if (prog_end == UINT64_MAX) {
                if (s.has_dq5 && t >= prog_start + s.program_max_us) {
                    failed = true; /* DQ5 = 1 past the limit */
                }
            } else if (t >= prog_end) {
                if (!prog_noop) {
                    mem[prog_address] &= prog_data;
                }
                prog_active = false;
                done_us = prog_end;
                last_op_address = prog_address;
            }
        }
        if (!erase_active || suspended) {
            return;
        }
        if (window_end != 0) {
            if (t < window_end) {
                return;
            }
            erase_end = window_end + erase_length();
            window_end = 0;
        }
        if (suspend_requested && suspend_at < erase_end && t >= suspend_at) {
            suspend_requested = false;
            suspended = true;
            frozen_dq6 = toggle;
            remaining_us = erase_end - suspend_at;
            return;
        }
        if (t >= erase_end) {
            if (!erase_noop) {
                for (int sec : erase_set) {
                    memset(&mem[s.sector_starts[sec]], 0xFF, sector_end(sec) - s.sector_starts[sec]);
                }
            }
            erase_active = false;
            suspend_requested = false;
            erase_set.clear();
            done_us = erase_end;
        }
    }

    bool valid_erase_address(uint32_t address) const {
        return erase_noop || erase_set.count(sector_of(address)) != 0;
    }

    uint8_t program_status(uint32_t address) {
        /* Not the program address: DQ7 is not valid, and the model shows the
         * true bit 7, as if the program were done. */
        const bool va = !s.va_status || address == prog_address;
        uint8_t v = (uint8_t)((va ? ~prog_data : prog_data) & 0x80);
        if (toggle) {
            v |= 0x40;
        }
        if (failed) {
            v |= 0x20;
            dq5_status_reads++;
        }
        return v;
    }

    uint8_t erase_status(uint32_t address) {
        /* Not in a sector being erased: DQ7 is not valid, and the model shows
         * 1, as if the erase were done. */
        const bool va = !s.va_status || valid_erase_address(address);
        uint8_t v = (uint8_t)((va ? 0x00 : 0x80) | (toggle ? 0x40 : 0x00));
        if (failed) {
            v |= 0x20;
            dq5_status_reads++;
        }
        if (s.has_dq3 && window_end == 0) {
            v |= 0x08; /* the erase has started */
        }
        if (s.has_dq2 && va && toggle && erase_set.count(sector_of(address))) {
            v |= 0x04;
        }
        return v;
    }

    uint8_t software_autoselect(uint32_t address, uint64_t t) {
        if (s.sst_id) {
            if (address > 1) {
                rule(t, FIRMWARE, "id_address", "%s: product ID read at 0x%05X; AMS-A1 must be 0 [%s]", s.part,
                     (unsigned)address, s.cite_id);
                return 0xFF;
            }
            return address ? s.device_id : s.manufacturer_id;
        }
        switch (address & 0xFF) {
        case 0x00:
            return s.manufacturer_id;
        case 0x01:
            return s.device_id;
        case 0x02:
            return protected_sectors.count(sector_of(address)) ? 0x01 : 0x00;
        default:
            rule(t, FIRMWARE, "id_address",
                 "%s: autoselect read at 0x%05X; the codes are at XX00, XX01 and SA X02 [%s]", s.part,
                 (unsigned)address, s.cite_id);
            return 0xFF;
        }
    }

    uint8_t hardware_autoselect(uint32_t address, uint64_t t) {
        if (!s.vid.contains(cur_a9_mv)) {
            rule(t, FIRMWARE, "vh_level", "%s: A9 at %u mV for the autoselect; VID is %u-%u mV [%s]", s.part,
                 cur_a9_mv, s.vid.min_mv, s.vid.max_mv, s.cite_id);
        }
        const uint32_t a10 = address & 0x43; /* A6, A1, A0 */
        if ((a10 & 0x40) || (a10 & 0x03) == 0x03) {
            rule(t, FIRMWARE, "hw_id_address",
                 "%s: A9 at VID with address 0x%05X; A6 must be low and A1-A0 must be 00, 01 or 10 [%s]", s.part,
                 (unsigned)address, s.cite_id);
            return 0xFF;
        }
        if ((a10 & 0x03) == 0x02) {
            return protected_sectors.count(sector_of(address)) ? 0x01 : 0x00;
        }
        return (a10 & 0x01) ? s.device_id : s.manufacturer_id;
    }

    /* HY29F040A.pdf p.6 and Fig 13: A9 and /OE at VID, /CE low, a /WE pulse
     * protects the sector at A18-A16. */
    void protect_pins(const Pins& p, bool both_hv, uint64_t t) {
        const bool pulse = both_hv && p.ce_low && p.we_low;
        if (pulse && !in_protect_pulse) {
            in_protect_pulse = true;
            protect_start = t;
            protect_address = p.address % s.size;
            if (!s.vid.contains(p.a9_mv) || !s.vid.contains(p.oe_mv)) {
                rule(t, FIRMWARE, "vh_level", "%s: A9 at %u mV, /OE at %u mV for the sector protect; VID is %u-%u mV [%s]",
                     s.part, p.a9_mv, p.oe_mv, s.vid.min_mv, s.vid.max_mv, s.cite_id);
            }
        } else if (!pulse && in_protect_pulse) {
            in_protect_pulse = false;
            if (t - protect_start >= s.protect_pulse_us) {
                protected_sectors.insert(sector_of(protect_address));
            }
        }
    }
};

}  // namespace ds
