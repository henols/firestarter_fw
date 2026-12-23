/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * SST SuperFlash 28SF (Memory_Datasheets/36/SST28SF040A.pdf, SST
 * S71077-04-000), a 5 V part that the database gives protocol 0x10. The page
 * of each value is in the spec (intel28f_parts.h, the cite_* fields).
 *
 *   p. 2  10H + PA/PD program, 20H + D0H (SA) 256-byte sector erase, 30H +
 *         30H chip erase, all on an internal timer. FFH after a setup
 *         command aborts it and the memory does not change. A Reset during
 *         an erase ends it, and the sector "may not be fully erased". The
 *         part must be unprotected to execute a write command
 *   p. 3  after power-up the part is protected (SDP). Seven reads at
 *         1823H, 1820H, 1822H, 0418H, 041BH, 0419H, 041AH unprotect it,
 *         040AH as the last address protects it. 90H: BFH at 0000H, 04H at
 *         0001H. DQ7 is the complement of the data until the end, DQ6
 *         toggles, and "The device is then ready for the next operation"
 *   p. 6  Table 4: Reset and Read-ID work while protected; SA is A18-A8
 *   p. 8  VH for the identifier with A9 (VPE, ds_socket.h Level)
 *   p. 11 TBP 40 us, TSE 4 ms, TSCE 20 ms, TRST 4 us (maximum)
 *   p. 15 Figures 10 and 11: only A12-A0 of the seven reads are decoded
 *
 * Not in the datasheet, so not a rule (the model choice in brackets): a
 * code that is not in Table 4 (ignored), the second write of a setup that
 * is not in Table 4 (read mode), a read that breaks the seven reads (the
 * sequence starts again), the bits of a status read other than DQ7 and DQ6
 * (0), the result of a write that SDP refuses (no change).
 *
 * Not modelled: the ns timings.
 */

#pragma once

#include <string.h>

#include <vector>

#include "../ds_socket.h"
#include "pinout.h"
#include "truth_table.h"

namespace ds {

struct Sst28SFSpec {
    const char* part;
    uint32_t size;
    uint8_t manufacturer_id;
    uint8_t device_id;
    uint32_t sector; /* bytes per sector */
    /* The durations that the model uses. */
    uint64_t program_us;
    uint64_t sector_erase_us;
    uint64_t chip_erase_us;
    uint64_t t_rst_us;
    const char* cite_cmd;
    const char* cite_sdp;     /* writes need an unprotected part */
    const char* cite_status;  /* the end of a write operation */
    const char* cite_ac;
    const char* cite_dc;
    const char* cite_id;
    /* The power-up times: no read before t_pur_us and no write before
     * t_puw_us after VCC rises (0: none). The part ignores a write before
     * t_puw_us. */
    uint64_t t_pur_us;
    uint64_t t_puw_us;
    const char* cite_pu;
    /* The truth table of the datasheet (truth_table.h). */
    TruthTable truth;
    /* The DIP pinout of the datasheet (pinout.h); cite nullptr: no DIP drawing. */
    Pinout pinout;
};

class Sst28SF : public Chip {
public:
    explicit Sst28SF(const Sst28SFSpec& spec) : s(spec), mem(spec.size, 0xFF) {}

    std::vector<uint8_t> mem;
    const std::vector<uint8_t>* memory() const override { return &mem; }

    uint32_t programs = 0;
    uint32_t sector_erases = 0;
    uint32_t chip_erases = 0;
    uint32_t command_writes = 0; /* the bus writes that the command register took */

    uint8_t high_voltage_pins() const override { return HV_A9; }

    bool is_protected() const { return protect; }
    bool in_read_mode() const { return mode == READ && !busy; }

    void pins(const Pins& p, uint64_t t) override {
        (void)t;
        cur_a9 = p.a9;
    }

    void strobe(uint32_t address, uint8_t data, bool we_low, uint64_t start_us, uint64_t end_us) override {
        if (!we_low) {
            return;
        }
        address %= s.size;
        settle(start_us);
        if (before_power_up(start_us, s.t_puw_us, "tPUW", "a write", s.part, s.cite_pu)) {
            return; /* the write is inhibited */
        }
        command_writes++;
        sdp_pos = 0;
        check_reset_recovery(start_us);
        if (busy) {
            if (data == 0xFF && op != PROGRAM) {
                busy = false; /* p.2: Reset ends the erase; the model leaves the bytes */
                mode = READ;
                reset_us = end_us;
                return;
            }
            rule(start_us, FIRMWARE, "write_while_busy",
                 "%s: %02Xh written %llu us into the %s; the part is ready for the next operation when DQ7 shows true "
                 "data [%s]",
                 s.part, data, (unsigned long long)(start_us - op_start), op_name(), s.cite_status);
            return;
        }
        switch (mode) {
            case PROGRAM_SETUP:
                if (data == 0xFF) {
                    reset(end_us);
                    return;
                }
                start(PROGRAM, end_us, s.program_us);
                op_address = address;
                op_data = data;
                programs++;
                return;
            case SECTOR_SETUP:
                if (data == 0xD0) {
                    start(SECTOR_ERASE, end_us, s.sector_erase_us);
                    op_address = address & ~(s.sector - 1);
                    sector_erases++;
                } else if (data == 0xFF) {
                    reset(end_us);
                } else {
                    mode = READ;
                }
                return;
            case CHIP_SETUP:
                if (data == 0x30) {
                    start(CHIP_ERASE, end_us, s.chip_erase_us);
                    chip_erases++;
                } else if (data == 0xFF) {
                    reset(end_us);
                } else {
                    mode = READ;
                }
                return;
            default:
                break;
        }
        switch (data) {
            case 0x10: setup(PROGRAM_SETUP, data, end_us); break;
            case 0x20: setup(SECTOR_SETUP, data, end_us); break;
            case 0x30: setup(CHIP_SETUP, data, end_us); break;
            case 0x90: mode = IDENTIFIER; break;
            case 0xFF: reset(end_us); break;
            default: break; /* not in Table 4: not given, ignored */
        }
    }

    uint8_t read(uint32_t address, uint64_t t) override {
        address %= s.size;
        if (is_hv(cur_a9)) {
            return hardware_identifier(address, t);
        }
        settle(t);
        before_power_up(t, s.t_pur_us, "tPUR", "a read", s.part, s.cite_pu);
        check_reset_recovery(t);
        if (busy) {
            sdp_pos = 0;
            toggle ^= 0x40;
            return (uint8_t)((op == PROGRAM ? (~op_data & 0x80) : 0x00) | toggle);
        }
        sdp_read(address);
        if (mode == IDENTIFIER) {
            return (address & 1) ? s.device_id : s.manufacturer_id;
        }
        return mem[address];
    }

private:
    enum Mode { READ, IDENTIFIER, PROGRAM_SETUP, SECTOR_SETUP, CHIP_SETUP };
    enum Op { PROGRAM, SECTOR_ERASE, CHIP_ERASE };

    const Sst28SFSpec& s;
    Mode mode = READ;
    bool protect = true; /* p.3: protected after power-up */
    uint8_t sdp_pos = 0;
    Level cur_a9 = LOGIC_LOW;
    bool busy = false;
    Op op = PROGRAM;
    uint64_t op_start = 0;
    uint64_t op_end = 0;
    uint32_t op_address = 0;
    uint8_t op_data = 0xFF;
    uint8_t toggle = 0;
    uint64_t reset_us = 0;
    bool reset_seen = false;

    const char* op_name() const {
        return op == PROGRAM ? "byte program" : op == SECTOR_ERASE ? "sector erase" : "chip erase";
    }

    void setup(Mode m, uint8_t data, uint64_t t) {
        if (protect) {
            rule(t, FIRMWARE, "sdp_locked", "%s: %02Xh with Software Data Protection on; the part must be unprotected "
                 "to execute a write command [%s]", s.part, data, s.cite_sdp);
            mode = READ;
            return;
        }
        mode = m;
    }

    void reset(uint64_t t) {
        mode = READ;
        reset_us = t;
        reset_seen = true;
    }

    void check_reset_recovery(uint64_t t) {
        if (reset_seen && t < reset_us + s.t_rst_us) {
            rule(t, FIRMWARE, "t_rst", "%s: bus cycle %llu us after Reset; TRST is %llu us [%s]", s.part,
                 (unsigned long long)(t - reset_us), (unsigned long long)s.t_rst_us, s.cite_ac);
        }
    }

    void start(Op o, uint64_t t, uint64_t duration) {
        busy = true;
        op = o;
        op_start = t;
        op_end = t + duration;
        mode = READ;
    }

    void settle(uint64_t t) {
        if (!busy || t < op_end) {
            return;
        }
        busy = false;
        if (op == PROGRAM) {
            mem[op_address] &= op_data;
        } else if (op == SECTOR_ERASE) {
            memset(mem.data() + op_address, 0xFF, s.sector);
        } else {
            memset(mem.data(), 0xFF, mem.size());
        }
    }

    /* p.3, p.15: seven consecutive reads; only A12-A0 are decoded. */
    void sdp_read(uint32_t address) {
        static const uint16_t seq[6] = {0x1823, 0x1820, 0x1822, 0x0418, 0x041B, 0x0419};
        const uint16_t a = (uint16_t)(address & 0x1FFF);
        if (sdp_pos == 6) {
            if (a == 0x041A) {
                protect = false;
            } else if (a == 0x040A) {
                protect = true;
            }
            sdp_pos = 0;
            if (a == 0x041A || a == 0x040A) {
                return;
            }
        }
        if (a == seq[sdp_pos]) {
            sdp_pos++;
        } else {
            sdp_pos = a == seq[0] ? 1 : 0;
        }
    }

    /* A9 at VH (VPE), A0 selects the code, A18-A1 low (p.6 Table 3). */
    uint8_t hardware_identifier(uint32_t address, uint64_t t) {
        if (cur_a9 != VPE) {
            rule(t, FIRMWARE, "vh_level", "%s: A9 at %s for the identifier; VH is VPE [%s]", s.part,
                 level_name(cur_a9), s.cite_dc);
        }
        if ((address & ~(uint32_t)0x201) != 0) {
            rule(t, FIRMWARE, "hw_id_address",
                 "%s: identifier read at 0x%05X; A18-A1 must be low [%s]", s.part, (unsigned)address, s.cite_id);
        }
        return (address & 1) ? s.device_id : s.manufacturer_id;
    }
};

}  // namespace ds
