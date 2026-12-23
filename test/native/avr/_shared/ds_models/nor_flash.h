/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * A 5 V embedded-algorithm NOR flash (protocol 0x06): the AMD, Hyundai, SST,
 * Atmel AT49F, Winbond, Macronix, Fujitsu, ST, AMIC, Eon, PMC, SyncMOS and
 * Mosel parts of nor_flash_parts.h. That file has the specs of the parts,
 * their pages and the feature matrix.
 *
 * Model rules (each key has a negative self-test in
 * test_ds_models/nor_flash.cpp):
 *   - Command cycles compare only the address bits the part decodes
 *     (cmd_mask). A wrong cycle aborts the sequence to read mode. F0 resets
 *     the sequence and ends autoselect.
 *     cycle_gap           (parts with max_cycle_gap_us) a command cycle that
 *                         comes later than the maximum after the cycle
 *                         before it
 *   - Program AA/55/A0/PA-PD runs for program_us. A bit cannot go from 0 to
 *     1: on a part with DQ5 the program then does not end, and DQ5 goes to 1
 *     at program_max_us. A part without DQ5 ends the program and changes only
 *     the 1 bits to 0. A program in a protected sector or a locked boot block
 *     ends after protected_program_us with no change.
 *     program_not_erased  (must_be_erased) the byte to program is not erased.
 *                         The datasheet does not say what the part does then.
 *                         The model ends the program after TBP and changes
 *                         only 1 bits to 0.
 *   - Unlock Bypass (unlock_bypass): AA/55/20, then each program is two
 *     cycles A0, PA-PD. 90 then 00 ends the bypass.
 *   - Chip erase AA/55/80/AA/55/10 erases every sector that is not protected.
 *     Sector erase AA/55/80/AA/55/SA-code (30, 20 or 50, sector_erase_cmd):
 *     on the parts with a time-out window, each further SA/code inside the
 *     window adds a sector and starts the window again. Any other command in
 *     the window ends the erase before it starts. When every selected sector
 *     is protected, the part is busy protected_erase_us with no change. A
 *     part with erase_groups erases the group of the sector (none: the part
 *     does nothing). A part with a block erase (block_erase_cmd) erases the
 *     block_size block of BA.
 *     no_sector_erase     (parts without a sector erase) AA/55/80/AA/55/SA-30:
 *                         the datasheet has no such command
 *   - While a program or erase runs, a read gives status: DQ7 is the
 *     complement of bit 7 of the datum (program) or 0 (erase), DQ6 toggles on
 *     each new output enable (/OE or /CE), DQ5 is 1 after the timing limit
 *     (has_dq5), DQ3 is 1 when the erase has started (after the window),
 *     DQ2 toggles at the addresses of the sectors selected for erase
 *     (has_dq2) or reads 1 during a program (dq2_one_in_program). DQ7 and DQ2 are valid only at a valid address (va_status):
 *     elsewhere the model gives DQ7 the "done" value and DQ2 does not toggle.
 *     DQ6 is valid at any address (AM29F040B.pdf p.23 Figure 12).
 *   - Writes during a program or a running erase are ignored, the reset
 *     included, but F0 after DQ5 = 1 returns the part to read mode. On a part
 *     with reset_abort_us, F0 also ends a running erase.
 *     reset_wait          (reset_abort_us) a read sooner than reset_abort_us
 *                         after the reset that ended an erase or an error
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
 *   - Autoselect (software): AA/55/90, then the ID codes (ids, or XX00 the
 *     manufacturer and XX01 the device) and the lock query (lock_query: SA
 *     X02 for each sector, X02 for the chip, or one boot block address with
 *     lock_bits the defined bits). SST form (sst_id): reads at 0 and 1 only.
 *     Exit F0 or AA/55/F0.
 *     id_address          a read in autoselect or ID mode at an address that
 *                         the datasheet does not define
 *     id_pause            (id_pause_us) an access before the pause after the
 *                         ID entry or the ID exit is over
 *   - Autoselect (hardware): A9 at VID, /CE and /OE low, the hw_id_low_mask
 *     bits low (A6 on AMD), A1 and A0 (and hw_id_select) select the code.
 *     The lock query has its own low bits on a part with hw_lock_low_mask.
 *     vh_level            A9 (or /OE for the protect pulse) at a high voltage
 *                         outside VID
 *     hw_id_address       A9 at VID with a hw_id_low_mask bit high, or an
 *                         address that selects no code
 *   - Protect (protect_pulse_us): A9 and /OE at VID, /CE low, a /WE pulse of
 *     at least protect_pulse_us protects the sector at the address, the boot
 *     block or the chip (protect_unit). On a part with unprotect_pulse_us, A6
 *     high makes the pulse an unprotect of at least unprotect_pulse_us.
 *     Without 12 V (protect_command): AA/55/80/AA/55/20, then a write with A9
 *     high protects (A6 low) or unprotects (A6 high) the chip.
 *   - Boot block lockout (lockout): AA/55/80/AA/55/40, or AA/55/80/AA/55/70
 *     and a write in the boot block (or in the second block, boot2_start).
 *     The block then cannot be programmed or erased, and a chip erase skips
 *     it. The datasheets give no command that undoes it. On a part with
 *     lockout_enters_id the 40h command also starts the autoselect mode.
 *     lockout_pause       (lockout_us) an access before the pause after the
 *                         lockout command is over
 *   - Read: /CE and /OE low, /WE high. On a part with read_we_low (a note of
 *     its mode table) /WE can also be low: /OE high then starts the write.
 *   - /RESET (reset_line, the bus line of the /RESET pin): low halts the part,
 *     sets its outputs to high impedance and makes it ignore all reads and
 *     writes until /RESET is high again.
 *   The socket records stray_hv for a high voltage on a pin that has no
 *   high-voltage function.
 */

#pragma once

#include <string.h>

#include <algorithm>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "../ds_socket.h"
#include "pinout.h"
#include "truth_table.h"

namespace ds {

/* lock_query: where the autoselect gives the protect or lockout status. */
enum NorLockQuery : uint8_t {
    NOR_LQ_SECTOR = 0, /* SA X02: 01 the sector is protected, 00 it is not */
    NOR_LQ_CHIP,       /* X02: 01 the chip is protected, 00 it is not */
    NOR_LQ_BOOT,       /* lock_address: DQ0 1 the boot block is locked */
    NOR_LQ_NONE,       /* no status read */
};

/* protect_unit: what a protect pulse or command protects. */
enum NorProtectUnit : uint8_t { NOR_PROTECT_SECTOR = 0, NOR_PROTECT_BOOT, NOR_PROTECT_CHIP };

/* lockout: the boot block lockout command. */
enum NorLockout : uint8_t {
    NOR_LOCKOUT_NONE = 0,
    NOR_LOCKOUT_40, /* AA/55/80/AA/55, then 40 at the unlock1 address */
    NOR_LOCKOUT_70, /* AA/55/80/AA/55, then 70 at unlock1, then a write in the boot block */
};

/* One ID code of the autoselect: the value at the address. */
struct NorId {
    uint32_t address;
    uint8_t value;
};

/* An address of a truth-table row that sets address pins besides A0 and A9
 * (A1, A6, A8, the sector address). */
struct NorTruthAddress {
    const char* row; /* the TruthRow name */
    uint32_t address;
};

/* A truth-table row that the datasheet gives after a command sequence (the
 * software ID, the verify after the protect without 12 V): the bus writes
 * (address, data) before the row, then a wait in us. */
struct NorTruthSetup {
    const char* row; /* the TruthRow name */
    std::vector<std::pair<uint32_t, uint8_t>> writes;
    uint64_t wait_us;
};

/* hw_id_low_mask: no address bit must be low (only A1 and A0 select). */
static const uint32_t kNorNoLowBits = 0x80000000UL;

struct NorSpec {
    const char* part;
    const char* cite_cmd;       /* the command definitions table */
    const char* cite_status;    /* the Data# Polling section */
    const char* cite_erase;     /* the sector erase and the erase suspend */
    const char* cite_program;   /* the program section */
    const char* cite_id;        /* the autoselect or product ID */
    const char* cite_reset;     /* the /RESET pin */
    const char* cite_lockout;   /* the boot block lockout */
    const char* cite_cycle;     /* the time between command cycles */
    /* The power-up times: no read before t_pur_us and no write before
     * t_puw_us after VCC rises (0: none). The part ignores a write before
     * t_puw_us. */
    uint64_t t_pur_us;
    uint64_t t_puw_us;
    const char* cite_pu;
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
    bool dq2_one_in_program;    /* DQ2 reads 1 during a program */
    bool va_status;             /* DQ7 and DQ2 are valid only at a valid address */
    bool sst_id;                /* SST software ID: reads at 0 and 1 only; F0 exits */
    bool must_be_erased;        /* a program needs an erased byte */
    bool command_during_erase_rule; /* HY29F040A p.9-10 */
    bool unlock_bypass;         /* AA/55/20, then A0/PA-PD; 90/00 ends it */
    uint8_t sector_erase_cmd;   /* the 6th cycle of the sector erase (0: 30h) */
    bool no_sector_erase;       /* the part has no sector erase */
    uint8_t block_erase_cmd;    /* the 6th cycle of a block erase (0: none) */
    uint32_t block_size;
    const uint32_t* erase_groups; /* per sector: the sectors (bit mask) a sector erase erases */
    uint64_t program_us;        /* this model's program time: the datasheet maximum */
    uint64_t program_max_us;    /* DQ5 goes to 1 after this */
    uint64_t sector_erase_us;   /* the datasheet maximum */
    uint64_t block_erase_us;
    uint64_t chip_erase_us;     /* the typical value: the maximum has its own test */
    uint64_t erase_window_us;   /* sector erase time-out (0: no window) */
    uint64_t suspend_us;        /* erase suspend latency max (0: no erase suspend) */
    uint64_t protected_program_us;
    uint64_t protected_erase_us;
    uint64_t outputs_settle_us; /* SST: DQ0-DQ6 valid 1 us after DQ7 */
    uint64_t reset_abort_us;    /* F0 ends a running erase in this time (0: F0 is ignored) */
    uint64_t max_cycle_gap_us;  /* the most time between two command cycles (0: no limit) */
    uint64_t id_pause_us;       /* the pause after the ID entry and the ID exit */
    const NorId* ids;           /* the ID codes (nullptr: XX00 and XX01) */
    int id_count;
    uint32_t id_mask;           /* address bits that an ID read compares (0: A7-A0) */
    uint32_t hw_id_select;      /* address bits besides A1-A0 that select a hardware ID code */
    uint32_t hw_id_low_mask;    /* address bits that must be low in the hardware ID (0: A6) */
    uint8_t lock_query;         /* NorLockQuery */
    uint32_t lock_address;      /* NOR_LQ_BOOT: the address of the status */
    uint32_t lock_dont_care;    /* NOR_LQ_BOOT: the bits of lock_address that are don't care */
    uint32_t boot_start;        /* the boot block (lockout, NOR_PROTECT_BOOT) */
    uint32_t boot_size;
    uint32_t boot2_start;       /* a second lockable block of boot_size (0: none) */
    uint32_t lock_address2;     /* NOR_LQ_BOOT: the status of the second block */
    uint8_t lock_bits;          /* NOR_LQ_BOOT: the defined status bits (0: the byte, 01 or 00) */
    bool lockout_enters_id;     /* after the lockout command the part is in ID mode */
    uint8_t lockout;            /* NorLockout */
    uint64_t lockout_us;        /* the pause after the lockout command (0: none) */
    uint8_t reset_line;         /* the bus line of the /RESET pin (0: no /RESET) */
    bool has_vid;               /* A9 at VID (VPE): the hardware autoselect */
    bool oe_vid;                /* /OE at VID (VPE): the sector protect; false: no high voltage on /OE */
    uint8_t protect_unit;       /* NorProtectUnit */
    uint64_t protect_pulse_us;  /* the protect /WE pulse (0: not in the datasheet) */
    uint64_t unprotect_pulse_us; /* A6 high: the unprotect /WE pulse (0: none) */
    bool protect_command;       /* AA/55/80/AA/55/20, then the protect write (no 12 V) */
    uint32_t hw_lock_low_mask;  /* address bits that must be low in the hardware lock query (0: hw_id_low_mask) */
    bool hw_lock_a1_only;       /* the hardware lock query decodes A1 only (A0 don't care) */
    bool read_we_low;           /* a read with /OE low can have /WE low (a note of the mode table) */
    /* The truth table of the datasheet (truth_table.h). */
    TruthTable truth;
    /* The DIP pinout of the datasheet (pinout.h; cite nullptr: no DIP package). */
    Pinout pinout;
    /* The rows of the truth table that set address pins besides A0 and A9:
     * each runs at every address listed. The other rows run at address 0. */
    std::vector<NorTruthAddress> truth_address;
    /* The codes of the identifier rows of the truth table, as the datasheet
     * table prints them, at each address that the rows run at. */
    std::vector<NorId> truth_ids;
    /* The rows of the truth table that come after a command sequence. */
    std::vector<NorTruthSetup> truth_setup;
};

/* Uniform sectors of `unit` bytes in a part of `size` bytes. */
inline const uint32_t* nor_uniform_sectors(uint32_t size, uint32_t unit) {
    static std::map<std::pair<uint32_t, uint32_t>, std::vector<uint32_t>> cache;
    std::vector<uint32_t>& v = cache[std::make_pair(size, unit)];
    if (v.empty()) {
        for (uint32_t a = 0; a < size; a += unit) {
            v.push_back(a);
        }
    }
    return v.data();
}

class NorFlash : public Chip {
public:
    explicit NorFlash(const NorSpec& spec) : s(spec), mem(spec.size, 0xFF) {}

    /* The spec of the part. */
    const NorSpec& spec() const { return s; }

    /* Fault injection. */
    std::set<int> protected_sectors;
    std::set<uint32_t> failing_addresses; /* a program here never completes */
    bool chip_protected = false;          /* NOR_PROTECT_CHIP */
    bool boot_locked = false;             /* the boot block lockout or lock */
    bool boot2_locked = false;            /* the second lockable block */

    /* Status reads that returned DQ5 = 1. */
    uint32_t dq5_status_reads = 0;
    /* Commands the part accepted, for a test that needs them. */
    uint32_t programs_started = 0;
    uint32_t chip_erases = 0;
    uint32_t sector_erases = 0;
    /* Write cycles that reached the command interface, and protect or
     * unprotect operations: what a truth-table Write or protect row does. */
    uint32_t bus_writes = 0;
    uint32_t protect_ops = 0;

    std::vector<uint8_t> mem;

    int sector_of(uint32_t address) const {
        const uint32_t* end = s.sector_starts + s.sector_count;
        return (int)(std::upper_bound(s.sector_starts, end, address) - s.sector_starts) - 1;
    }
    uint32_t sector_end(int sector) const {
        return sector + 1 < s.sector_count ? s.sector_starts[sector + 1] : s.size;
    }
    bool in_boot_block(uint32_t address) const {
        return s.boot_size && address >= s.boot_start && address < s.boot_start + s.boot_size;
    }
    bool in_boot2_block(uint32_t address) const {
        return s.boot2_start && address >= s.boot2_start && address < s.boot2_start + s.boot_size;
    }
    bool is_protected(int sector) const {
        const uint32_t a = s.sector_starts[sector];
        return protected_sectors.count(sector) || chip_protected || (boot_locked && in_boot_block(a)) ||
               (boot2_locked && in_boot2_block(a));
    }
    bool busy() const { return prog_active || (erase_active && !suspended); }
    bool erase_suspended() const { return erase_active && suspended; }
    bool in_read_mode() const {
        return !busy() && !erase_active && !autoselect && !bypass && cycle == 0 && !protect_verify;
    }
    bool in_bypass() const { return bypass; }
    /* The sectors that the running or suspended erase selected. */
    const std::set<int>& erase_sectors() const { return erase_set; }

    /* Moves the model to time t (a test can call it between accesses). */
    void advance(uint64_t t) { update(t); }

    uint8_t high_voltage_pins() const override {
        return (uint8_t)((s.has_vid ? HV_A9 : 0) | (s.oe_vid ? HV_OE : 0));
    }

    const std::vector<uint8_t>* memory() const override { return &mem; }

    /* Read: /CE and /OE low, /WE high (or low on a part with read_we_low)
     * and /RESET high. /OE at a high voltage is not low. */
    bool outputs_enabled(const Pins& p) const override {
        return p.ce_low && p.oe_low && p.oe == LOGIC_LOW && (!p.we_low || s.read_we_low) && !reset_is_low(p);
    }

    void pins(const Pins& p, uint64_t t) override {
        reset_pin(p, t);
        cur_a9 = p.a9;
        const bool en = outputs_enabled(p);
        if (en && !was_enabled) {
            toggle = !toggle;
        }
        was_enabled = en;

        const bool a9_hv = is_hv(p.a9);
        const bool oe_hv = is_hv(p.oe);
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
        if (!we_low || write_hv || reset_held) {
            return; /* a /CE pulse with /WE high, the protect pulse, or /RESET low */
        }
        if (before_power_up(start_us, s.t_puw_us, "tPUW", "a write", s.part, s.cite_pu)) {
            return; /* the write is inhibited */
        }
        bus_writes++;
        address %= s.size;
        update(end_us);
        pause_check(end_us, "write");
        cycle_gap_check(end_us);

        if (prog_active) {
            if (failed && data == 0xF0) {
                /* DQ5 = 1: the reset returns the part to read mode (also in
                 * erase suspend). */
                prog_active = false;
                failed = false;
                reset_mode();
                start_reset_wait(end_us);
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
        protect_verify = false;
        if (lockout70_pending) {
            lockout70_pending = false;
            if (in_boot_block(address)) {
                boot_locked = true;
            } else if (in_boot2_block(address)) {
                boot2_locked = true;
            }
            start_pause(end_us, s.lockout_us, "lockout_pause", "the boot block lockout", s.cite_lockout);
            return;
        }
        if (protect_armed) {
            protect_armed = false;
            protect_write(address, end_us);
            return;
        }
        if (bypass) {
            bypass_write(address, data, end_us);
            return;
        }
        command_write(address, data, end_us);
    }

    uint8_t read(uint32_t address, uint64_t t_us) override {
        const uint32_t raw = address;
        address %= s.size;
        update(t_us);
        pause_check(t_us, "read");
        before_power_up(t_us, s.t_pur_us, "tPUR", "a read", s.part, s.cite_pu);
        if (reset_wait_end && t_us < reset_wait_end) {
            rule(t_us, FIRMWARE, "reset_wait", "%s: read %llu us after the reset that ended the erase; wait %llu us [%s]",
                 s.part, ull(t_us - (reset_wait_end - s.reset_abort_us)), ull(s.reset_abort_us), s.cite_erase);
        }
        if (s.has_vid && is_hv(cur_a9)) {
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
        if (protect_verify && (raw & 0x202) == 0x202) {
            /* The verify of the protect without 12 V: A1 and A9 high, 01H
             * when the sector at the address is protected (MX29F002-002N.pdf
             * p.38: "Read from Sector Addr=SA, A1=1", "Data=01H?"). */
            return is_protected(sector_of(address)) ? 0x01 : 0x00;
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
    const NorSpec& s;
    int cycle = 0;
    bool program_next = false;
    bool autoselect = false;
    bool bypass = false;
    bool bypass_exit_next = false;
    Level cur_a9 = LOGIC_LOW;
    bool toggle = false;
    bool frozen_dq6 = false;
    bool was_enabled = false;
    bool was_writing = false;
    bool write_hv = false;
    bool reset_held = false;
    uint64_t last_cycle_us = 0;

    /* Pauses: the ID entry or exit, the lockout. */
    uint64_t pause_end = 0;
    uint64_t pause_len = 0;
    const char* pause_key = "";
    const char* pause_what = "";
    const char* pause_cite = "";
    uint64_t reset_wait_end = 0;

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
    bool block = false;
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

    /* The protect pulse, the protect command and the lockout. */
    bool in_protect_pulse = false;
    uint64_t protect_start = 0;
    uint32_t protect_address = 0;
    bool protect_armed = false;
    bool protect_verify = false;
    bool lockout70_pending = false;

    static unsigned long long ull(uint64_t v) { return (unsigned long long)v; }

    uint8_t sector_cmd() const { return s.sector_erase_cmd ? s.sector_erase_cmd : 0x30; }

    bool reset_is_low(const Pins& p) const {
        return s.reset_line && ((p.lines >> s.reset_line) & 1u) == 0;
    }

    /* /RESET low: the part stops, the operation is lost, the outputs are off
     * and the part ignores all reads and writes (the cite_reset page). */
    void reset_pin(const Pins& p, uint64_t t) {
        (void)t;
        const bool low = reset_is_low(p);
        if (low && !reset_held) {
            prog_active = false;
            failed = false;
            erase_active = false;
            erase_set.clear();
            window_end = 0;
            suspended = false;
            suspend_requested = false;
            protect_armed = false;
            protect_verify = false;
            lockout70_pending = false;
            bypass = false;
            autoselect = false; /* no ID exit pause */
            reset_mode();
        }
        reset_held = low;
    }

    void reset_mode() {
        cycle = 0;
        program_next = false;
        if (autoselect) {
            start_pause(last_cycle_us, s.id_pause_us, "id_pause", "the ID exit", s.cite_id);
        }
        autoselect = false;
    }

    void start_pause(uint64_t t, uint64_t us, const char* key, const char* what, const char* cite) {
        if (!us) {
            return;
        }
        pause_end = t + us;
        pause_len = us;
        pause_key = key;
        pause_what = what;
        pause_cite = cite;
    }

    void pause_check(uint64_t t, const char* access) {
        if (t < pause_end) {
            rule(t, FIRMWARE, pause_key, "%s: %s %llu us after %s; the pause is %llu us [%s]", s.part, access,
                 ull(t - (pause_end - pause_len)), pause_what, ull(pause_len), pause_cite);
        }
    }

    void start_reset_wait(uint64_t t) {
        if (s.reset_abort_us) {
            reset_wait_end = t + s.reset_abort_us;
        }
    }

    void cycle_gap_check(uint64_t t) {
        if (s.max_cycle_gap_us && cycle != 0 && t - last_cycle_us > s.max_cycle_gap_us) {
            rule(t, FIRMWARE, "cycle_gap", "%s: command cycle %d came %llu us after the one before; the most is %llu us [%s]",
                 s.part, cycle + 1, ull(t - last_cycle_us), ull(s.max_cycle_gap_us), s.cite_cycle);
        }
        last_cycle_us = t;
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
                start_pause(t, s.id_pause_us, "id_pause", "the ID entry", s.cite_id);
            } else if (data == 0xA0) {
                cycle = 3;
                program_next = true;
            } else if (data == 0x80) {
                cycle = 3;
            } else if (data == 0x20 && s.unlock_bypass) {
                bypass = true;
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
            sixth_cycle(address, a, data, t);
            return;
        }
    }

    void sixth_cycle(uint32_t address, uint32_t a, uint8_t data, uint64_t t) {
        if (erase_active) {
            return; /* an erase command in erase suspend: not in the datasheet */
        }
        if (a == s.unlock1 && data == 0x10) {
            begin_erase(true, false, address, t);
        } else if (a == s.unlock1 && data == 0x40 && s.lockout == NOR_LOCKOUT_40) {
            boot_locked = true;
            autoselect = s.lockout_enters_id;
            start_pause(t, s.lockout_us, "lockout_pause", "the boot block lockout", s.cite_lockout);
        } else if (a == s.unlock1 && data == 0x70 && s.lockout == NOR_LOCKOUT_70) {
            lockout70_pending = true;
        } else if (a == s.unlock1 && data == 0x20 && s.protect_command) {
            protect_armed = true;
        } else if (s.block_erase_cmd && data == s.block_erase_cmd) {
            begin_erase(false, true, address, t);
        } else if (data == 0x30 && s.no_sector_erase) {
            rule(t, FIRMWARE, "no_sector_erase", "%s: sector erase SA/30 at 0x%05X; the part has no sector erase [%s]",
                 s.part, (unsigned)address, s.cite_cmd);
        } else if (data == sector_cmd() && !s.no_sector_erase) {
            begin_erase(false, false, address, t);
        }
        /* Any other 6th cycle aborts to read mode. */
    }

    /* Unlock Bypass: A0 then PA/PD programs, 90 then 00 ends the bypass. */
    void bypass_write(uint32_t address, uint8_t data, uint64_t t) {
        if (program_next) {
            program_next = false;
            begin_program(address, data, t);
            return;
        }
        if (bypass_exit_next) {
            bypass_exit_next = false;
            if (data == 0x00) {
                bypass = false;
            }
            return;
        }
        if (data == 0xA0) {
            program_next = true;
        } else if (data == 0x90) {
            bypass_exit_next = true;
        }
    }

    /* The write after the protect command (no 12 V): A9 high, A6 selects. */
    void protect_write(uint32_t address, uint64_t t) {
        if (!(address & 0x200)) {
            return; /* A9 low: not the protect write */
        }
        const bool unprotect = (address & 0x40) != 0;
        apply_protect(address, unprotect);
        prog_active = true;
        prog_noop = true;
        prog_start = t;
        prog_address = address;
        prog_data = 0xFF;
        failed = false;
        prog_end = t + (unprotect ? s.unprotect_pulse_us : s.protect_pulse_us);
        protect_verify = true;
    }

    /* A write while the erase runs (after the window). */
    void running_erase_write(uint8_t data, uint64_t t) {
        if ((failed || s.reset_abort_us) && data == 0xF0) {
            erase_active = false;
            failed = false;
            erase_set.clear();
            reset_mode();
            start_reset_wait(t);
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
        if (data == sector_cmd()) {
            /* One more sector: SA/30 (HY29F040A.pdf p.9, Fig 2). */
            add_sector(sector_of(address));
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
        prog_noop = is_protected(sector_of(address));
        if (prog_noop) {
            prog_end = t + s.protected_program_us;
            return;
        }
        if (s.must_be_erased && mem[address] != 0xFF) {
            rule(t, FIRMWARE, "program_not_erased",
                 "%s: program of 0x%02X at 0x%05X, which holds 0x%02X; the byte must be erased first [%s]", s.part,
                 data, (unsigned)address, mem[address], s.cite_program);
        }
        if (failing_addresses.count(address) || (s.has_dq5 && (mem[address] & data) != data)) {
            /* A failing byte, or a 0 to 1 change on a part with DQ5: the
             * part runs to its limit and sets DQ5. A part without DQ5 stays
             * busy. */
            prog_end = UINT64_MAX;
        } else {
            prog_end = t + s.program_us;
        }
    }

    void add_sector(int sec) {
        if (s.erase_groups) {
            const uint32_t group = s.erase_groups[sec];
            for (int i = 0; i < s.sector_count; i++) {
                if ((group >> i) & 1u && !is_protected(i)) {
                    erase_set.insert(i);
                }
            }
            return;
        }
        if (!is_protected(sec)) {
            erase_set.insert(sec);
        }
    }

    void begin_erase(bool is_chip, bool is_block, uint32_t address, uint64_t t) {
        erase_active = true;
        chip = is_chip;
        block = is_block;
        failed = false;
        suspend_requested = false;
        suspended = false;
        erase_set.clear();
        if (is_chip) {
            chip_erases++;
            for (int i = 0; i < s.sector_count; i++) {
                if (!is_protected(i)) {
                    erase_set.insert(i);
                }
            }
        } else if (is_block) {
            sector_erases++;
            const uint32_t base = address - address % s.block_size;
            for (int i = sector_of(base); i < s.sector_count && s.sector_starts[i] < base + s.block_size; i++) {
                if (!is_protected(i)) {
                    erase_set.insert(i);
                }
            }
        } else {
            sector_erases++;
            add_sector(sector_of(address));
        }
        erase_noop = erase_set.empty();
        last_op_address = address;
        if (!is_chip && !is_block && s.erase_window_us) {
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
        if (block) {
            return s.block_erase_us;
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
        if (s.dq2_one_in_program) {
            v |= 0x04;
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

    /* The lock query at this address, or -1 when the address is not one. */
    int lock_status(uint32_t address, bool hardware) const {
        switch (s.lock_query) {
        case NOR_LQ_SECTOR:
        case NOR_LQ_CHIP: {
            const bool query = hardware ? (s.hw_lock_a1_only ? (address & 0x2) != 0 : (address & 0x3) == 0x2)
                                        : (address & 0xFF) == 0x02;
            if (!query) {
                return -1;
            }
            if (s.lock_query == NOR_LQ_CHIP) {
                return chip_protected ? 0x01 : 0x00;
            }
            return is_protected(sector_of(address)) ? 0x01 : 0x00;
        }
        case NOR_LQ_BOOT: {
            const uint32_t care = ~s.lock_dont_care & (s.size - 1);
            bool locked;
            if (((address ^ s.lock_address) & care) == 0) {
                locked = boot_locked;
            } else if (s.boot2_start && ((address ^ s.lock_address2) & care) == 0) {
                locked = boot2_locked;
            } else {
                return -1;
            }
            if (s.lock_bits) {
                /* Only lock_bits are defined: the model sets the other bits
                 * to 1. */
                return locked ? 0xFF : (uint8_t)~s.lock_bits;
            }
            return locked ? 0x01 : 0x00;
        }
        default:
            return -1;
        }
    }

    /* The ID code at `key`, or -1. */
    int id_code(uint32_t key, uint32_t compare) const {
        if (!s.ids) {
            return key == 0 ? s.manufacturer_id : key == 1 ? s.device_id : -1;
        }
        for (int i = 0; i < s.id_count; i++) {
            if ((s.ids[i].address & compare) == key) {
                return s.ids[i].value;
            }
        }
        return -1;
    }

    uint8_t software_autoselect(uint32_t address, uint64_t t) {
        const int lock = lock_status(address, false);
        if (lock >= 0) {
            return (uint8_t)lock;
        }
        const uint32_t compare = s.sst_id ? s.size - 1 : s.id_mask ? s.id_mask : 0xFF;
        const int code = id_code(address & compare, compare);
        if (code >= 0) {
            return (uint8_t)code;
        }
        rule(t, FIRMWARE, "id_address", "%s: autoselect read at 0x%05X; the datasheet defines no code there [%s]",
             s.part, (unsigned)address, s.cite_id);
        return 0xFF;
    }

    uint8_t hardware_autoselect(uint32_t address, uint64_t t) {
        if (cur_a9 != VPE) {
            rule(t, FIRMWARE, "vh_level", "%s: A9 at %s for the autoselect; VID is VPE [%s]", s.part,
                 level_name(cur_a9), s.cite_id);
        }
        const uint32_t low = s.hw_id_low_mask == kNorNoLowBits ? 0 : s.hw_id_low_mask ? s.hw_id_low_mask : 0x40;
        const uint32_t lock_low = !s.hw_lock_low_mask ? low : s.hw_lock_low_mask == kNorNoLowBits ? 0 : s.hw_lock_low_mask;
        const int lock = lock_status(address, true);
        if (!(address & lock_low) && lock >= 0) {
            return (uint8_t)lock;
        }
        const uint32_t compare = 0x3 | s.hw_id_select;
        const int code = (address & low) ? -1 : id_code(address & compare, compare);
        if (code < 0) {
            rule(t, FIRMWARE, "hw_id_address",
                 "%s: A9 at VID with address 0x%05X; the address bits 0x%05X must be low and A1-A0 must select a "
                 "code [%s]",
                 s.part, (unsigned)address, (unsigned)low, s.cite_id);
            return 0xFF;
        }
        return (uint8_t)code;
    }

    /* A9 and /OE at VID, /CE low: a /WE pulse protects (A6 low) or
     * unprotects (A6 high, parts with unprotect_pulse_us). */
    void protect_pins(const Pins& p, bool both_hv, uint64_t t) {
        const bool pulse = both_hv && p.ce_low && p.we_low;
        if (pulse && !in_protect_pulse) {
            in_protect_pulse = true;
            protect_start = t;
            protect_address = p.address % s.size;
            if (p.a9 != VPE || p.oe != VPE) {
                rule(t, FIRMWARE, "vh_level", "%s: A9 at %s, /OE at %s for the sector protect; VID is VPE [%s]",
                     s.part, level_name(p.a9), level_name(p.oe), s.cite_id);
            }
        } else if (!pulse && in_protect_pulse) {
            in_protect_pulse = false;
            const bool unprotect = s.unprotect_pulse_us && (protect_address & 0x40);
            if (t - protect_start < (unprotect ? s.unprotect_pulse_us : s.protect_pulse_us)) {
                return;
            }
            apply_protect(protect_address, unprotect);
        }
    }

    /* A protect of the sector at the address, the boot block or the chip;
     * an unprotect is for the whole chip. */
    void apply_protect(uint32_t address, bool unprotect) {
        protect_ops++;
        switch (s.protect_unit) {
        case NOR_PROTECT_CHIP:
            chip_protected = !unprotect;
            break;
        case NOR_PROTECT_BOOT:
            boot_locked = !unprotect;
            break;
        default:
            if (unprotect) {
                protected_sectors.clear();
            } else {
                protected_sectors.insert(sector_of(address));
            }
        }
    }
};

}  // namespace ds
