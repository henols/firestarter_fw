/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * A 5 V embedded-algorithm NOR flash (protocol 0x06): the AMD Am29F0xx family
 * and the SST SST39SF0x0A family. The behavior comes from these datasheets in
 * firestarter_app/datasheets/:
 *
 *   AM29F040B.pdf  AMD Am29F040B, Publication 21445 Rev. B+2, April 1998
 *     p. 12 Table 4 "Command Definitions" and its notes 4 and 6
 *     p. 13 "DQ7: Data# Polling" and Figure 3 "Data# Polling Algorithm"
 *     p. 9  "Reset Command" (ignored while an embedded algorithm runs)
 *     p. 14-15 "DQ5: Exceeded Timing Limits"
 *     p. 25 "Erase and Programming Performance"
 *   AM29F002B.pdf  AMD Am29F002B, Publication 21527 Rev. D, November 2000
 *     p. 10 Table 2 "Top Boot Block Sector Address Table"
 *     p. 17 Table 5 "Command Definitions", note 4 (A17-A11 are don't care)
 *     p. 35 "Erase and Programming Performance"
 *   HY29F040A.pdf  Hyundai HY29F040A, Rev. 03, August 1997
 *     p. 7 Table 4 "Command Definitions", note 2; p. 36 performance table
 *   SST39SF0x0A.pdf  Microchip SST39SF010A/020A/040, DS20005022D
 *     p. 8 Table 4-2 "Software Command Sequence" and note 1 (A14-A0)
 *     p. 6 3.6 "Data# Polling (DQ7)", 3.10 "Software Data Protection"
 *     p. 7 3.12 (the reset is ignored during Program or Erase)
 *     p. 11 Table 7-2 "Program/Erase Cycle Timing Parameters"
 *
 * Model rules:
 *   - A command cycle compares only the address bits the part decodes
 *     (cmd_mask). A wrong cycle aborts the sequence to read mode.
 *   - While an embedded algorithm runs, a read returns status: DQ7 is the
 *     complement of the programmed datum (0 during an erase), DQ6 toggles,
 *     and DQ5 goes to 1 when the part exceeds its timing limit (AMD only).
 *     A status read at an address that is not a valid address (VA) breaks
 *     Figure 3 note 1 and is recorded.
 *   - Writes are ignored while the algorithm runs, the reset included,
 *     unless DQ5 = 1: then F0 returns the part to read mode.
 *   - A program can change a bit from 1 to 0 only.
 *   - A program in a protected sector ends after about 2 us, an erase of
 *     protected sectors only after about 100 us, with no change (AMD p. 13).
 */

#pragma once

#include <string.h>

#include <set>
#include <vector>

#include "../ds_socket.h"

namespace ds {

struct NorSpec {
    const char* part;
    const char* cite_cmd;     /* the command table */
    const char* cite_status;  /* the Data# Polling section */
    uint32_t size;
    uint32_t cmd_mask;        /* address bits decoded in unlock and command cycles */
    uint32_t unlock1;         /* already masked, e.g. 0x555 or 0x5555 */
    uint32_t unlock2;
    const uint32_t* sector_starts;
    int sector_count;
    uint8_t manufacturer_id;
    uint8_t device_id;
    bool has_dq5;
    uint64_t program_us;
    uint64_t program_max_us;
    uint64_t sector_erase_us;
    uint64_t chip_erase_us;
    uint64_t erase_window_us;    /* AMD: 50 us sector erase timeout before the erase starts */
    uint64_t outputs_settle_us;  /* SST: DQ0-DQ6 valid 1 us after DQ7 */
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
    bool busy() const { return op != OP_NONE; }
    bool in_read_mode() const { return op == OP_NONE && !autoselect && cycle == 0; }

    void strobe(uint32_t address, uint8_t data, bool we_low, uint64_t start_us, uint64_t end_us) override {
        (void)start_us;
        if (!we_low) {
            return; /* /CE pulse with /WE high: no write */
        }
        address %= s.size;
        update(end_us);
        if (busy()) {
            if (failed && data == 0xF0) {
                /* AM29F040B.pdf p. 9 and Table 4 note 6: the reset returns the
                 * part to read mode after DQ5 went high. */
                end_op();
                reset_mode();
            }
            return; /* p. 9: the part ignores commands until the operation ends */
        }
        const uint32_t a = address & s.cmd_mask;
        if (cycle == 3 && program_next) {
            begin_program(address, data, end_us);
            cycle = 0;
            program_next = false;
            return;
        }
        if (data == 0xF0 && cycle != 1 && cycle != 4) {
            reset_mode(); /* reset, alone or as the third cycle (AA/55/F0) */
            return;
        }
        switch (cycle) {
        case 0:
            if (a == s.unlock1 && data == 0xAA) {
                cycle = 1;
            }
            return;
        case 1:
            if (a == s.unlock2 && data == 0x55) {
                cycle = 2;
            } else {
                abort_sequence();
            }
            return;
        case 2:
            if (a != s.unlock1) {
                abort_sequence();
                return;
            }
            if (data == 0x90) {
                autoselect = true;
                cycle = 0;
            } else if (data == 0xA0) {
                cycle = 3;
                program_next = true;
            } else if (data == 0x80) {
                cycle = 3;
            } else {
                abort_sequence();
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
            if (a == s.unlock1 && data == 0x10) {
                begin_erase(true, address, end_us);
            } else if (data == 0x30) {
                begin_erase(false, address, end_us);
            }
            return;
        }
    }

    uint8_t read(uint32_t address, uint64_t t_us) override {
        address %= s.size;
        update(t_us);
        if (busy()) {
            return status(address, t_us);
        }
        if (autoselect) {
            switch (address & 0x03) {
            case 0:
                return s.manufacturer_id;
            case 1:
                return s.device_id;
            case 2:
                return protected_sectors.count(sector_of(address)) ? 0x01 : 0x00;
            default:
                return 0x00;
            }
        }
        uint8_t v = mem[address];
        if (t_us < done_us + s.outputs_settle_us && address == last_op_address) {
            /* SST39SF0x0A.pdf p. 6 3.6: after DQ7 shows true data, DQ0-DQ6
             * can stay invalid for 1 us. */
            return (uint8_t)((v & 0x80) | (~v & 0x7F));
        }
        return v;
    }

private:
    enum Op { OP_NONE, OP_PROGRAM, OP_ERASE };

    const NorSpec& s;
    int cycle = 0;
    bool program_next = false;
    bool autoselect = false;

    Op op = OP_NONE;
    uint64_t op_start = 0;
    uint64_t op_end = 0;   /* UINT64_MAX: never ends */
    uint32_t op_address = 0;
    uint8_t op_data = 0;
    bool op_noop = false;  /* protected: no change */
    bool failed = false;   /* DQ5 = 1 */
    bool chip_erase = false;
    std::vector<int> erase_sectors;
    bool toggle = false;
    uint64_t done_us = 0;
    uint32_t last_op_address = 0xFFFFFFFF;

    void reset_mode() {
        cycle = 0;
        program_next = false;
        autoselect = false;
    }
    void abort_sequence() {
        cycle = 0;
        program_next = false;
    }

    void begin_program(uint32_t address, uint8_t data, uint64_t t) {
        programs_started++;
        op = OP_PROGRAM;
        op_start = t;
        op_address = address;
        op_data = data;
        failed = false;
        op_noop = protected_sectors.count(sector_of(address)) != 0;
        if (op_noop) {
            op_end = t + 2; /* AM29F040B.pdf p. 13: about 2 us, then read mode */
        } else if (failing_addresses.count(address) || (mem[address] & data) != data) {
            /* A failing byte, or a 0 to 1 change (AM29F040B.pdf p. 9): the
             * part runs to its limit and sets DQ5. A part without DQ5 stays
             * busy. */
            op_end = UINT64_MAX;
        } else {
            op_end = t + s.program_us;
        }
    }

    void begin_erase(bool chip, uint32_t address, uint64_t t) {
        op = OP_ERASE;
        op_start = t;
        op_address = address;
        chip_erase = chip;
        failed = false;
        erase_sectors.clear();
        if (chip) {
            chip_erases++;
            for (int i = 0; i < s.sector_count; i++) {
                if (!protected_sectors.count(i)) {
                    erase_sectors.push_back(i);
                }
            }
        } else {
            sector_erases++;
            int sec = sector_of(address);
            if (!protected_sectors.count(sec)) {
                erase_sectors.push_back(sec);
            }
        }
        op_noop = erase_sectors.empty();
        op_end = t + (op_noop ? 100 : s.erase_window_us + (chip ? s.chip_erase_us : s.sector_erase_us));
    }

    void end_op() {
        op = OP_NONE;
        failed = false;
    }

    void update(uint64_t t) {
        if (op == OP_NONE) {
            return;
        }
        if (op_end == UINT64_MAX) {
            if (s.has_dq5 && t >= op_start + s.program_max_us) {
                failed = true; /* AM29F040B.pdf p. 14: DQ5 = 1 past the limit */
            }
            return;
        }
        if (t < op_end) {
            return;
        }
        if (!op_noop) {
            if (op == OP_PROGRAM) {
                mem[op_address] &= op_data;
            } else {
                for (int sec : erase_sectors) {
                    memset(&mem[s.sector_starts[sec]], 0xFF, sector_end(sec) - s.sector_starts[sec]);
                }
            }
        }
        done_us = op_end;
        last_op_address = op_address;
        op = OP_NONE;
    }

    bool valid_status_address(uint32_t address) const {
        if (op == OP_PROGRAM) {
            return address == op_address;
        }
        int sec = sector_of(address);
        for (int e : erase_sectors) {
            if (e == sec) {
                return true;
            }
        }
        return erase_sectors.empty();
    }

    uint8_t status(uint32_t address, uint64_t t) {
        if (!valid_status_address(address)) {
            violate(t, "%s: status read at 0x%05X is not a valid address (VA) of the running %s [%s]", s.part,
                    (unsigned)address, op == OP_PROGRAM ? "program" : "erase", s.cite_status);
        }
        toggle = !toggle;
        uint8_t v = 0;
        if (op == OP_PROGRAM) {
            v |= (uint8_t)(~op_data & 0x80);
        }
        if (toggle) {
            v |= 0x40;
        }
        if (failed) {
            v |= 0x20;
            dq5_status_reads++;
        }
        if (op == OP_ERASE && t >= op_start + s.erase_window_us) {
            v |= 0x08; /* DQ3: the sector erase timer has expired */
        }
        return v;
    }
};

}  // namespace ds
