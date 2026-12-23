/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * 12 V flash with a command register and an internal ("embedded" or
 * "auto") program and erase algorithm, for the parts in Memory_Datasheets/
 * that the database gives protocol 0x10. The part times, verifies and
 * counts the pulses itself. The host polls DQ7 and DQ6. The page of each
 * value is in the spec of the part (intel28f_parts.h, the cite_* fields).
 *
 *   AMD (Memory_Datasheets/34/AM28F010A.pdf and
 *   Memory_Datasheets/34/AM28F020A.pdf)
 *     p. 11 Table 3: 00H or FFH read and reset, 80H or 90H auto select,
 *           30H + 30H embedded erase, 10H or 50H + PA/PD embedded program;
 *           the command register works only with VPP at VPPH
 *     p. 12 the erase programs and verifies 00H itself
 *     p. 14 DQ7: the complement of the data (program) or 0 (erase) until the
 *           end; p. 16 DQ6 toggles; p. 17 DQ5 = 1: the time limit is
 *           exceeded, and Data# Polling is the only function that is left
 *     p. 17 one Reset (00H or FFH) aborts an operation. After 10H or 50H the
 *           first Reset is program data (FFH programs nothing), the second
 *           one aborts
 *     p. 10 A9 at VID with VPP at most VCC + 2 V (a logic level)
 *     p. 25 tWHWH3 14 us, tWHWH4 5 s (typical); p. 31 96 ms per byte
 *   Macronix (Memory_Datasheets/37/MX28F1000P.pdf,
 *   Memory_Datasheets/37/MX28F2000P.pdf and
 *   Memory_Datasheets/37/MX28F2000T.pdf)
 *     p. 6 Table 1: 00H read, 90H identifier, 30H + 30H auto chip erase,
 *           20H + D0H auto block erase, 40H + PA/PD auto program, 20H + 20H
 *           chip erase, 60H + 60H block erase, A0H erase verify, FFH + FFH
 *           reset
 *     p. 9 the block addresses: a load must start within tBALC of the end
 *           of the one before it, or the erase starts
 *     p. 10 DQ7 and DQ6 as on the AMD parts, valid after the second write;
 *           p. 16 Q0-Q5 are high impedance
 *     p. 14 tBALC, tBAL, tCESV 6 us, tAVT; p. 13 note 4 and p. 14 note 1:
 *           /CE and /OE high while VPP switches
 *     p. 21 the auto block erase: wait 200 us after the last block address
 *     p. 23-24 the block erase (60H): every byte 00H first, wait 10 ms, A0H
 *           and wait 6 us for each byte, at most N = 1024
 *     p. 7 A9 at VID with VPP at VPPL, at most VCC + 2 V (a logic level)
 *
 * Not in the datasheets, so not a rule (the model choice in brackets): a
 * code that is not in the command table (ignored), a write during an
 * operation other than the AMD Reset (ignored), the second write of a
 * command that is not in the table (read mode), the bits that the status
 * read does not define (AMD DQ0-DQ4: 0), what a VPP fall does to a running
 * operation (it ends), the erase time limit of DQ5 (only the program limit
 * is modelled), the Macronix tET (the 20H 20H erase ends at the next write),
 * the data of the block address loads (any value), the duration of the 60H
 * erase (it ends with the load window).
 *
 * The levels are the four of the socket (ds_socket.h, Level): VPPH is VPP,
 * VID is VPE.
 *
 * Not modelled: the ns timings and the VPP rise and fall times.
 */

#pragma once

#include <string.h>

#include <vector>

#include "intel28f.h"

namespace ds {

struct Auto28FSpec {
    const char* part;
    uint32_t size;
    uint8_t manufacturer_id;
    uint8_t device_id;
    /* true: the AMD command set and DQ5. false: the Macronix command set. */
    bool amd;
    /* Macronix: the first address of each auto erase block, in order. */
    const uint32_t* blocks;
    uint8_t nblocks;
    uint32_t compat_block;      /* the unit of the 60H block erase (A14 and up) */
    uint64_t t_balc_max_us;     /* block address load cycle, maximum */
    uint64_t t_bal_us;          /* after the last block address, before a poll */
    uint64_t compat_wait_us;    /* 60H block erase: before the erase verify */
    uint16_t max_compat_erases; /* 60H erases before the flowchart fails */
    uint64_t t_cesv_us;         /* A0H to the verify read */
    /* The durations that the model uses. */
    uint64_t program_us;
    uint64_t chip_erase_us;
    uint64_t block_erase_us;
    uint64_t dq5_program_us; /* AMD: DQ5 = 1 when a byte takes longer */
    IdVpp id_vpp; /* VPP for the identifier with A9 at VID */
    bool id_others_low; /* the identifier needs the other addresses low */
    uint8_t vpp_switch_high; /* VPP_SWITCH_*; 0: no rule */
    const char* cite_cmd;
    const char* cite_program;
    const char* cite_erase;
    const char* cite_status;
    const char* cite_block;   /* Macronix auto block erase */
    const char* cite_compat;  /* Macronix 60H block erase flowchart */
    const char* cite_verify;  /* Macronix erase verify */
    const char* cite_dc;
    const char* cite_id;
    const char* cite_id_vpp;
    const char* cite_vpp_switch;
    const char* cite_vpp_level; /* the bus operations table: a write needs VPP at VPPH */
    /* The bus operations table gives WE# as X in the Read row with VPP at
     * VPPL: the part drives D0..D7 with CE# and OE# low (AMD Table 1). */
    bool read_we_x_at_vppl;
    /* The truth table of the datasheet (truth_table.h). */
    TruthTable truth;
    /* The DIP pinout of the datasheet (pinout.h); cite nullptr: no DIP drawing. */
    Pinout pinout;
};

class Auto28F : public Chip {
public:
    explicit Auto28F(const Auto28FSpec& spec) : s(spec), mem(spec.size, 0xFF) {}

    std::vector<uint8_t> mem;
    const std::vector<uint8_t>* memory() const override { return &mem; }

    /* AMD self-test: the next program does not verify, so DQ5 goes to 1
     * after dq5_program_us. */
    bool fail_next_program = false;

    uint32_t chip_erases = 0;
    uint32_t block_erases = 0;
    uint32_t programs = 0;
    uint32_t command_writes = 0; /* the bus writes that the command register took */

    uint8_t high_voltage_pins() const override { return HV_A9; }

    /* The bus operations table: CE# and OE# low, WE# high. With
     * read_we_x_at_vppl, WE# is X while VPP is at VPPL (a logic level). */
    bool outputs_enabled(const Pins& p) const override {
        return p.ce_low && p.oe_low && (!p.we_low || (s.read_we_x_at_vppl && !is_hv(p.vpp)));
    }

    /* VPP is pin 1 of the 32-pin package. */
    uint8_t vpp_pin(uint8_t pins) const override {
        (void)pins;
        return 1;
    }

    bool in_read_mode() const { return mode == READ && !busy; }

    void pins(const Pins& p, uint64_t t) override {
        settle(t);
        cur_a9 = p.a9;
        cur_vpp = p.vpp;
        const bool high = p.vpp == VPP;
        if (high != vpp_high && s.vpp_switch_high) {
            const uint8_t low = (p.ce_low ? VPP_SWITCH_CE : 0) | (p.oe_low ? VPP_SWITCH_OE : 0) |
                                (p.we_low ? VPP_SWITCH_WE : 0);
            if (low & s.vpp_switch_high) {
                rule(t, FIRMWARE, "vpp_switch", "%s: VPP switched to %s with%s%s%s low; it must switch with them high [%s]",
                     s.part, level_name(p.vpp), (low & VPP_SWITCH_CE) ? " /CE" : "", (low & VPP_SWITCH_OE) ? " /OE" : "",
                     (low & VPP_SWITCH_WE) ? " /WE" : "", s.cite_vpp_switch);
            }
        }
        if (vpp_high && !high && !busy) {
            mode = READ; /* the command register is 00H with VPP low */
        }
        vpp_high = high;
    }

    void strobe(uint32_t address, uint8_t data, bool we_low, uint64_t start_us, uint64_t end_us) override {
        if (!we_low) {
            return;
        }
        address %= s.size;
        settle(start_us);
        if (!vpp_high) {
            if (is_hv(cur_vpp)) {
                rule(end_us, FIRMWARE, "vpp_level", "%s: %02Xh written with VPP at %s; a write needs VPPH (VPP) [%s]",
                     s.part, data, level_name(cur_vpp), s.cite_vpp_level);
            }
            return; /* the command register is active only at VPPH */
        }
        command_writes++;
        if (mode == LOADING) {
            select(address, end_us);
            return;
        }
        if (busy) {
            if (s.amd && (data == 0x00 || data == 0xFF) && !failed) {
                busy = false; /* AMD p.17: Reset aborts the operation */
                mode = READ;
            }
            return;
        }
        switch (mode) {
            case PROGRAM_SETUP:
                if (!s.amd && data == 0xFF) {
                    mode = RESET_FIRST; /* FFH, FFH after a setup aborts it */
                    return;
                }
                start(PROGRAM, end_us, s.program_us);
                op_address = address;
                op_data = data;
                programs++;
                compat_erases = 0;
                return;
            case CHIP_SETUP:
                if (data == 0x30) {
                    start(CHIP_ERASE, end_us, s.chip_erase_us);
                    chip_erases++;
                    return;
                }
                mode = (!s.amd && data == 0xFF) ? RESET_FIRST : READ;
                return;
            case SETUP_20:
                if (data == 0xD0) {
                    begin_loading(false, address, end_us);
                } else if (data == 0x20) {
                    mode = COMPAT_CHIP_ERASE; /* it runs until the next write */
                } else {
                    mode = data == 0xFF ? RESET_FIRST : READ;
                }
                return;
            case SETUP_60:
                if (data == 0x60) {
                    begin_loading(true, address, end_us);
                } else {
                    mode = data == 0xFF ? RESET_FIRST : READ;
                }
                return;
            case COMPAT_CHIP_ERASE:
                memset(mem.data(), 0xFF, mem.size());
                chip_erases++;
                mode = READ;
                break;
            default:
                break;
        }
        command(address, data, end_us);
    }

    uint8_t read(uint32_t address, uint64_t t) override {
        address %= s.size;
        if (is_hv(cur_a9)) {
            return hardware_identifier(address, t);
        }
        settle(t);
        if (mode == LOADING) {
            if (!compat && t < last_load_us + s.t_bal_us) {
                rule(t, FIRMWARE, "t_bal", "%s: read %llu us after the block address; wait %llu us before the poll [%s]",
                     s.part, (unsigned long long)(t - last_load_us), (unsigned long long)s.t_bal_us,
                     compat ? s.cite_compat : s.cite_block);
            }
            return status(false, t);
        }
        if (busy) {
            return status(op == PROGRAM, t);
        }
        switch (mode) {
            case IDENTIFIER:
                return (address & 1) ? s.device_id : s.manufacturer_id;
            case VERIFY:
                if (t < verify_us + s.t_cesv_us) {
                    rule(t, FIRMWARE, "t_cesv", "%s: verify read %llu us after A0H; tCESV is %llu us [%s]", s.part,
                         (unsigned long long)(t - verify_us), (unsigned long long)s.t_cesv_us, s.cite_verify);
                }
                return mem[verify_address];
            default:
                return mem[address];
        }
    }

private:
    enum Mode { READ, IDENTIFIER, PROGRAM_SETUP, CHIP_SETUP, SETUP_20, SETUP_60, LOADING, COMPAT_CHIP_ERASE, VERIFY, RESET_FIRST };
    enum Op { PROGRAM, CHIP_ERASE, BLOCK_ERASE };

    const Auto28FSpec& s;
    Mode mode = READ;
    bool vpp_high = false;
    Level cur_a9 = LOGIC_LOW;
    Level cur_vpp = LOGIC_LOW;
    bool busy = false;
    bool failed = false;
    Op op = PROGRAM;
    uint64_t op_start = 0;
    uint64_t op_end = 0;
    uint32_t op_address = 0;
    uint8_t op_data = 0xFF;
    uint8_t toggle = 0;
    bool compat = false;     /* the loads are for a 60H block erase */
    uint32_t selected = 0;   /* blocks (auto) or 16 KB units (60H) */
    uint64_t last_load_us = 0;
    uint64_t compat_end_us = 0;
    bool compat_done = false;
    uint32_t compat_erases = 0;
    uint32_t verify_address = 0;
    uint64_t verify_us = 0;

    void command(uint32_t address, uint8_t data, uint64_t t) {
        if (s.amd) {
            switch (data) {
                case 0x00:
                case 0xFF: mode = READ; break;
                case 0x80:
                case 0x90: mode = IDENTIFIER; break;
                case 0x30: mode = CHIP_SETUP; break;
                case 0x10:
                case 0x50: mode = PROGRAM_SETUP; break;
                default: break; /* not in Table 3: not given, ignored */
            }
            return;
        }
        switch (data) {
            case 0x00: mode = READ; break;
            case 0x90: mode = IDENTIFIER; break;
            case 0x30: mode = CHIP_SETUP; break;
            case 0x20: mode = SETUP_20; break;
            case 0x40: mode = PROGRAM_SETUP; break;
            case 0x60: mode = SETUP_60; break;
            case 0xA0:
                if (compat_done && t < compat_end_us + s.compat_wait_us) {
                    rule(t, FIRMWARE, "compat_erase_wait",
                         "%s: A0H %llu us after the last block address; the flowchart waits %llu us [%s]", s.part,
                         (unsigned long long)(t - compat_end_us), (unsigned long long)s.compat_wait_us, s.cite_compat);
                }
                mode = VERIFY;
                verify_address = address;
                verify_us = t;
                break;
            case 0xFF: mode = mode == RESET_FIRST ? READ : RESET_FIRST; break;
            default: break; /* not in Table 1: not given, ignored */
        }
    }

    void start(Op o, uint64_t t, uint64_t duration) {
        busy = true;
        op = o;
        op_start = t;
        op_end = t + duration;
        failed = o == PROGRAM && fail_next_program;
        fail_next_program = false;
        mode = READ;
    }

    uint32_t block_of(uint32_t address) const {
        uint32_t b = 0;
        for (uint8_t i = 0; i < s.nblocks; i++) {
            if (s.blocks[i] <= address) {
                b = i;
            }
        }
        return b;
    }

    void begin_loading(bool compat_erase, uint32_t address, uint64_t t) {
        mode = LOADING;
        compat = compat_erase;
        selected = 0;
        if (compat) {
            compat_erases++;
            if (compat_erases > s.max_compat_erases) {
                rule(t, FIRMWARE, "erase_pulses", "%s: block erase %u; the flowchart fails after %u [%s]", s.part,
                     (unsigned)compat_erases, (unsigned)s.max_compat_erases, s.cite_compat);
            }
        }
        select(address, t);
    }

    void select(uint32_t address, uint64_t t) {
        if (compat) {
            const uint32_t unit = address / s.compat_block;
            if (!(selected & (1u << unit))) {
                const uint32_t first = unit * s.compat_block;
                for (uint32_t i = first; i < first + s.compat_block; i++) {
                    if (mem[i] != 0x00) {
                        rule(t, FIRMWARE, "erase_not_zeroed",
                             "%s: block erase with 0x%05X = %02Xh; every byte of the block must be 00H first [%s]",
                             s.part, (unsigned)i, mem[i], s.cite_compat);
                        break;
                    }
                }
            }
            selected |= 1u << unit;
        } else {
            selected |= 1u << block_of(address);
        }
        last_load_us = t;
    }

    /* The end of the load window and of the operation, at time t. */
    void settle(uint64_t t) {
        if (mode == LOADING && t > last_load_us + s.t_balc_max_us) {
            const uint64_t at = last_load_us + s.t_balc_max_us;
            if (compat) {
                erase_selected(s.compat_block);
                compat_end_us = last_load_us; /* p.23: the wait follows the last load */
                compat_done = true;
                mode = READ;
            } else {
                start(BLOCK_ERASE, at, s.block_erase_us);
            }
        }
        if (busy && !failed && t >= op_end) {
            busy = false;
            if (op == PROGRAM) {
                mem[op_address] &= op_data;
            } else if (op == CHIP_ERASE) {
                memset(mem.data(), 0xFF, mem.size());
            } else {
                erase_blocks();
                block_erases++;
            }
        }
    }

    void erase_selected(uint32_t unit) {
        for (uint32_t u = 0; u < 32; u++) {
            if (selected & (1u << u)) {
                memset(mem.data() + u * unit, 0xFF, unit);
            }
        }
    }

    void erase_blocks() {
        for (uint8_t i = 0; i < s.nblocks; i++) {
            if (selected & (1u << i)) {
                const uint32_t end = i + 1 < s.nblocks ? s.blocks[i + 1] : s.size;
                memset(mem.data() + s.blocks[i], 0xFF, end - s.blocks[i]);
            }
        }
    }

    /* DQ7: the complement of the data (program) or 0 (erase). DQ6 toggles
     * on each read. AMD: DQ5 = 1 after the time limit. Macronix: Q0-Q5 are
     * high impedance, and the shield reads a floating line as 1. */
    uint8_t status(bool program, uint64_t t) {
        toggle ^= 0x40;
        uint8_t v = (uint8_t)((program ? (~op_data & 0x80) : 0x00) | toggle);
        if (s.amd) {
            if (failed && t >= op_start + s.dq5_program_us) {
                v |= 0x20;
            }
        } else {
            v |= 0x3F;
        }
        return v;
    }

    /* A9 at VID, A0 selects the code. */
    uint8_t hardware_identifier(uint32_t address, uint64_t t) {
        if (cur_a9 != VPE) {
            rule(t, FIRMWARE, "vh_level", "%s: A9 at %s for the identifier; VID is VPE [%s]", s.part,
                 level_name(cur_a9), s.cite_dc);
        }
        check_id_vpp(*this, s.id_vpp, cur_vpp, t, s.part, s.cite_id_vpp);
        if (s.id_others_low && (address & ~(uint32_t)0x201) != 0) {
            rule(t, FIRMWARE, "hw_id_address",
                 "%s: identifier read at 0x%05X; the codes are at 0000H and 0001H, all other addresses low [%s]",
                 s.part, (unsigned)address, s.cite_id);
        }
        return (address & 1) ? s.device_id : s.manufacturer_id;
    }
};

}  // namespace ds
