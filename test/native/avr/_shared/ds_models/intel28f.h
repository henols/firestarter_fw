/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * 12 V Intel flash (protocol 0x10). Two models with two different
 * algorithms, from these datasheets in firestarter_app/datasheets/. The
 * parts in Memory_Datasheets/ folders 35 and 37 use the same models. Each
 * spec in intel28f_parts.h gives the pages of its own datasheet (the cite_*
 * fields).
 *
 *   28F001BX.pdf  Intel 28F001BX-T/28F001BX-B, Order Number 290406-008
 *     p. 7  RP#: low = deep power-down; OE# at VHH (pulsed) unlocks the
 *           boot block
 *     p. 11 Figure 6 and 7: memory maps (-T: main 00000-1BFFF, parameter
 *           1C000-1CFFF and 1D000-1DFFF, boot 1E000-1FFFF)
 *     p. 12 Table 2: bus operations, the identifier with A9 at VID; note 6:
 *           program and erase only with VPP = VPPH; note 8: the boot block
 *           needs RP# or OE# at VHH
 *     p. 13 the status register is 80H after power-up and deep power-down
 *     p. 14 Table 3 commands: FF, 90, 70, 50, 20+D0 (BA), B0/D0, 40+PD;
 *           note 5: other codes are reserved; FFH is not recognized while
 *           the WSM is busy
 *     p. 15 70H at any time; the status register is latched at the fall of
 *           OE# or CE#, whichever is last; B0H suspends the erase
 *     p. 16 Table 4 status register: SR.7 ready, SR.6 erase suspended, SR.5
 *           erase error, SR.4 program error, SR.3 VPP low; in erase suspend
 *           only FFH, 70H and D0H are valid
 *     p. 17 only 70H is valid during a program; 20H then not D0H sets SR.5
 *           and SR.4; the WSM verify finds only 1s that do not become 0
 *     p. 18 the boot block: OE# at VHH from before the setup until after
 *           the confirm
 *     p. 22 SR.3 must be cleared (50H) before the next program or erase
 *     p. 25-26 VID, VHH, VPPL (a logic level) and VPPH
 *     p. 31 tWHQV1 (program) 15 us; p. 32 10.7: boot and parameter block
 *           erase 14.9 s max, main block 20.9 s max
 *   28F010.pdf  Intel 28F010, Order Number 290207-010
 *     p. 6  the stop timer ends an operation; the part stays inactive until
 *           a verify or reset command
 *     p. 7  Table 2: the identifier with A9 at VID (89H, B4H); with VPP low
 *           the part is read only
 *     p. 8  Table 3 commands: 00 read, 90 identifier, 20+20 erase, A0 erase
 *           verify, 40+PD program, C0 program verify, FF+FF reset
 *     p. 9  the erase runs from the rising edge of the second 20H to the
 *           rising edge of the next write (A0H)
 *     p. 9-10 the program runs from the rising edge of the data write to the
 *           rising edge of the next write (C0H)
 *     p. 10 two FFH writes after a setup command abort it; every byte must
 *           be 00H before an erase
 *     p. 11 Figure 5 Quick Pulse Programming; p. 12 Figure 6 Quick Erase
 *     p. 15 VID and VPPH
 *     p. 23 tWHWH1 10 us, tWHWH2 9.5 ms, tWHGL 6 us (all minimum). The text
 *           layer of the PDF shows "ms" for us; the rendered page shows us.
 *
 * The levels are the four of the socket (ds_socket.h, Level): VPPH is VPP;
 * VID and VHH are VPE; VPPL is a logic level. A boot block operation needs
 * VPP on the VPP pin and VHH (VPE) on OE# at the same time: HARDWARE on the
 * shield, which has one rail (Chip::one_rail).
 *
 * The feature matrix of each part is in intel28f_parts.h.
 */

#pragma once

#include <string.h>

#include <set>
#include <vector>

#include "../ds_socket.h"
#include "pinout.h"
#include "truth_table.h"

namespace ds {

/* ---------------------------------------------------------------- 28F001BX */

struct Wsm28FSpec {
    const char* part;
    uint32_t size;
    bool top_boot;
    uint8_t device_id;
    uint64_t program_us;
    uint64_t boot_erase_us;
    uint64_t parameter_erase_us;
    uint64_t main_erase_us;
    /* The time from B0H to the suspend. Not in the datasheet (p.15: the WSM
     * suspends "at a predetermined point"). The model takes a time above 0,
     * so an algorithm that does not poll SR.7 and SR.6 (p.21 Figure 10)
     * fails. */
    uint64_t suspend_us;
    /* The bus line of RP# (the RP pin of the pinout), or -1: the part has
     * no RP# pin. RP# low is deep power-down. */
    int rp_line;
    uint8_t manufacturer_id;
    bool program_10h;          /* 10H is also Program Setup */
    const char* cite_sequence; /* 20H, then not D0H: SR.5 and SR.4 */
    const char* cite_reserved; /* other codes are reserved; nullptr: not given, the write is ignored */
    const char* cite_busy;     /* the commands while the WSM runs */
    const char* cite_suspend;  /* the commands in erase suspend; nullptr: not given, the write is ignored */
    const char* cite_vpp;      /* VPP between VPPL and VPPH */
    const char* cite_boot;     /* OE# at VHH for the boot block */
    const char* cite_dc;       /* VID */
    const char* cite_id;       /* the identifier addresses */
    /* The truth table of the datasheet (truth_table.h). */
    TruthTable truth;
    /* The DIP pinout of the datasheet (pinout.h); cite nullptr: no DIP drawing. */
    Pinout pinout;
};

class Wsm28F : public Chip {
public:
    explicit Wsm28F(const Wsm28FSpec& spec) : s(spec), mem(spec.size, 0xFF) {}

    std::vector<uint8_t> mem;
    const std::vector<uint8_t>* memory() const override { return &mem; }
    std::set<uint32_t> failing_addresses;  /* fault: the program of these bytes fails (SR.4) */
    bool vpp_pin_open = false;             /* fault: VPP does not reach the part (SR.3) */
    uint32_t programs = 0;
    uint32_t erases = 0;   /* erase confirms (D0H), also the ones that set an error bit */
    uint32_t command_writes = 0; /* the bus writes that the command register took */

    /* p.12 Table 2: A9 at VID for the identifier. p.12 note 8: OE# at VHH
     * for the boot block. */
    uint8_t high_voltage_pins() const override { return HV_A9 | HV_OE; }

    /* VPP is pin 1 of the 32-pin package. */
    uint8_t vpp_pin(uint8_t pins) const override {
        (void)pins;
        return 1;
    }

    bool in_read_array_mode() const { return mode == READ_ARRAY; }
    bool busy() const { return op != NONE && !suspended; }
    bool erase_suspended() const { return op == ERASE && suspended; }
    bool deep_power_down() const { return rp_low; }
    void advance(uint64_t t) { update(t); }

    /* p.12 Table 2: the outputs are on with CE# and OE# low, WE# high and
     * RP# high. OE# at VHH is not low. */
    bool outputs_enabled(const Pins& p) const override {
        return p.ce_low && p.oe_low && !p.we_low && p.oe == LOGIC_LOW && !rp_low_from(p);
    }

    void pins(const Pins& p, uint64_t t) override {
        update(t);
        cur_a9 = p.a9;
        cur_oe = p.oe;
        cur_vpp = vpp_pin_open ? LOGIC_LOW : p.vpp;

        const bool rp = rp_low_from(p);
        if (rp && !rp_low) {
            /* p.13: RP# low aborts a program or erase; the data of the block
             * is not valid. The part is in deep power-down. */
            op = NONE;
            suspended = false;
            suspend_requested = false;
        }
        if (!rp && rp_low) {
            /* p.13: read array mode and status 80H after deep power-down. */
            mode = READ_ARRAY;
            sr = 0;
        }
        rp_low = rp;

        /* p.17: VPP falls to VPPL during the operation: the WSM stops. */
        if (busy() && !is_hv(cur_vpp)) {
            op = NONE;
            suspend_requested = false;
            sr |= 0x08;
        }

        /* p.15: the status register is latched at the fall of OE# or CE#,
         * whichever is last. */
        const bool en = outputs_enabled(p);
        if (en && !was_enabled) {
            latched = status_now();
        }
        was_enabled = en;
    }

    void strobe(uint32_t address, uint8_t data, bool we_low, uint64_t start_us, uint64_t end_us) override {
        (void)start_us;
        if (!we_low || rp_low) {
            return; /* p.11: RP# at VIL disables all functions */
        }
        command_writes++;
        address %= s.size;
        update(end_us);

        if (busy()) {
            busy_write(data, end_us);
            return;
        }
        if (erase_suspended()) {
            suspended_write(data, end_us);
            return;
        }
        if (mode == PROGRAM_SETUP) {
            start_program(address, data, end_us);
            return;
        }
        if (mode == ERASE_SETUP) {
            if (data == 0xD0) {
                start_erase(address, end_us);
            } else {
                rule(end_us, FIRMWARE, "command_sequence",
                     "%s: %02Xh after Erase Setup (20H); the next write must be Erase Confirm (D0H). The part sets "
                     "SR.5 and SR.4 [%s]",
                     s.part, data, s.cite_sequence);
                sr |= 0x30;
                mode = STATUS;
            }
            return;
        }
        switch (data) {
            case 0xFF: mode = READ_ARRAY; break;
            case 0x90: mode = IDENTIFIER; break;
            case 0x70: mode = STATUS; break;
            case 0x50: sr &= (uint8_t)~0x38; break; /* p.15 */
            case 0x20:
                mode = ERASE_SETUP;
                setup_oe = cur_oe;
                break;
            case 0x10:
            case 0x40:
                if (data == 0x10 && !s.program_10h) {
                    reserved(data, end_us);
                    break;
                }
                mode = PROGRAM_SETUP;
                setup_oe = cur_oe;
                break;
            case 0xB0:
            case 0xD0:
                /* Not in the datasheet: Erase Suspend or Erase Resume with
                 * no erase. The model ignores the write. */
                break;
            default:
                reserved(data, end_us);
                break;
        }
    }

    /* A code that is not in the command table. */
    void reserved(uint8_t data, uint64_t t) {
        if (s.cite_reserved) {
            rule(t, FIRMWARE, "reserved_command", "%s: %02Xh is not a command; other codes are reserved [%s]", s.part,
                 data, s.cite_reserved);
        }
    }

    uint8_t read(uint32_t address, uint64_t t_us) override {
        address %= s.size;
        update(t_us);
        if (is_hv(cur_a9)) {
            return hardware_identifier(address, t_us);
        }
        switch (mode) {
            case STATUS:
                return latched;
            case IDENTIFIER:
                return (address & 1) ? s.device_id : s.manufacturer_id;
            case READ_ARRAY:
                /* In erase suspend, a read of the suspended block is not in
                 * the datasheet (p.16 names reads of the other blocks). The
                 * model gives the stored bytes. */
                return mem[address];
            default:
                return 0xFF;
        }
    }

private:
    enum Mode { READ_ARRAY, IDENTIFIER, STATUS, ERASE_SETUP, PROGRAM_SETUP };
    enum Op { NONE, PROGRAM, ERASE };
    const Wsm28FSpec& s;
    Mode mode = READ_ARRAY;
    uint8_t sr = 0;           /* SR.6-SR.3; SR.7 comes from the WSM state */
    uint8_t latched = 0x80;

    Op op = NONE;
    uint64_t op_end = 0;
    bool op_locked = false;   /* a boot block operation with OE# at VIH */
    bool op_fails = false;
    uint32_t prog_address = 0;
    uint8_t prog_data = 0xFF;
    uint32_t erase_first = 0;
    uint32_t erase_last = 0;
    bool suspend_requested = false;
    uint64_t suspend_at = 0;
    bool suspended = false;
    uint64_t remaining_us = 0;

    Level cur_a9 = LOGIC_LOW;
    Level cur_oe = LOGIC_HIGH;
    Level cur_vpp = LOGIC_LOW;
    Level setup_oe = LOGIC_HIGH;
    bool rp_low = false;
    bool was_enabled = false;

    bool rp_low_from(const Pins& p) const { return s.rp_line >= 0 && !((p.lines >> s.rp_line) & 1); }

    bool in_boot_block(uint32_t a) const { return s.top_boot ? a >= 0x1E000 : a < 0x2000; }

    /* p. 11 Figure 6 and 7. */
    void block_of(uint32_t a, uint32_t* first, uint32_t* last, uint64_t* time) const {
        if (s.top_boot) {
            if (a >= 0x1E000) { *first = 0x1E000; *last = 0x1FFFF; *time = s.boot_erase_us; }
            else if (a >= 0x1D000) { *first = 0x1D000; *last = 0x1DFFF; *time = s.parameter_erase_us; }
            else if (a >= 0x1C000) { *first = 0x1C000; *last = 0x1CFFF; *time = s.parameter_erase_us; }
            else { *first = 0x00000; *last = 0x1BFFF; *time = s.main_erase_us; }
        } else {
            if (a < 0x02000) { *first = 0x00000; *last = 0x01FFF; *time = s.boot_erase_us; }
            else if (a < 0x03000) { *first = 0x02000; *last = 0x02FFF; *time = s.parameter_erase_us; }
            else if (a < 0x04000) { *first = 0x03000; *last = 0x03FFF; *time = s.parameter_erase_us; }
            else { *first = 0x04000; *last = 0x1FFFF; *time = s.main_erase_us; }
        }
    }

    uint8_t status_now() const { return (uint8_t)(sr | (busy() ? 0x00 : 0x80)); }

    /* A write while the WSM runs a program or an erase. */
    void busy_write(uint8_t data, uint64_t t) {
        if (data == 0x70) {
            mode = STATUS; /* p.15: at any time */
            return;
        }
        if (op == ERASE && data == 0xB0) {
            if (!suspend_requested) {
                suspend_requested = true;
                suspend_at = t + s.suspend_us;
            }
            mode = STATUS; /* p.15: the part continues to output status */
            return;
        }
        rule(t, FIRMWARE, "command_while_busy",
             "%s: %02Xh while the WSM runs the %s. Only 70H is valid during a program, FFH is not recognized, "
             "and during an erase the datasheet gives an effect only for 70H and B0H [%s]",
             s.part, data, op == PROGRAM ? "program" : "erase", s.cite_busy);
    }

    /* A write in erase suspend. */
    void suspended_write(uint8_t data, uint64_t t) {
        if (data == 0xFF) {
            mode = READ_ARRAY;
            return;
        }
        if (data == 0x70) {
            mode = STATUS;
            return;
        }
        if (data == 0xD0) {
            /* p.16: the WSM goes on with the erase; SR.6 and SR.7 are 0. */
            suspended = false;
            op_end = t + remaining_us;
            sr &= (uint8_t)~0x40;
            mode = STATUS;
            return;
        }
        if (s.cite_suspend) {
            rule(t, FIRMWARE, "command_in_suspend",
                 "%s: %02Xh in erase suspend; the only valid commands are FFH, 70H and D0H [%s]", s.part, data,
                 s.cite_suspend);
        }
    }

    /* p.22: SR.3 set: the WSM sets the status bit of the operation and does
     * nothing. p.12 note 6, p.15, p.17: VPP at VPPL (a logic level) sets
     * SR.3. Above VPPL but not at VPPH (VPE) the result is "spurious" (p.17,
     * p.26 note 3). */
    bool vpp_refuses(uint8_t error_bit, uint64_t t) {
        if (sr & 0x08) {
            sr |= error_bit;
            return true;
        }
        if (!is_hv(cur_vpp)) {
            sr |= 0x08;
            return true;
        }
        if (cur_vpp != VPP) {
            rule(t, FIRMWARE, "vpp_level",
                 "%s: VPP at %s for a program or erase; it must be VPPH (VPP), and between VPPL and VPPH the result "
                 "is not guaranteed [%s]",
                 s.part, level_name(cur_vpp), s.cite_vpp);
        }
        return false;
    }

    /* p.18: OE# at VHH (VPE) from before the setup command until after the
     * confirm. */
    bool boot_unlocked(uint64_t t) {
        if ((is_hv(setup_oe) && setup_oe != VPE) || (is_hv(cur_oe) && cur_oe != VPE)) {
            rule(t, FIRMWARE, "vh_level", "%s: OE# at %s (setup) and %s (confirm) for the boot block; VHH is VPE [%s]",
                 s.part, level_name(setup_oe), level_name(cur_oe), s.cite_boot);
        }
        const bool unlocked = setup_oe == VPE && cur_oe == VPE;
        if (!unlocked && one_rail) {
            /* With VPP on the VPP pin, OE# cannot be at VPE: one rail. */
            rule(t, HARDWARE, "boot_block_rail", "%s: a boot block operation needs VPPH (VPP) on the VPP pin and VHH "
                 "(VPE) on OE# at the same time; the shield has one rail [%s]", s.part, s.cite_boot);
        }
        return unlocked;
    }

    void start_program(uint32_t a, uint8_t d, uint64_t t) {
        mode = STATUS;
        programs++;
        if (vpp_refuses(0x10, t)) {
            return;
        }
        op = PROGRAM;
        op_end = t + s.program_us;
        prog_address = a;
        prog_data = d;
        op_locked = in_boot_block(a) && !boot_unlocked(t);
        op_fails = failing_addresses.count(a) != 0;
    }

    void start_erase(uint32_t a, uint64_t t) {
        mode = STATUS;
        erases++;
        if (vpp_refuses(0x20, t)) {
            return;
        }
        uint64_t time;
        block_of(a, &erase_first, &erase_last, &time);
        op = ERASE;
        op_end = t + time;
        op_locked = in_boot_block(a) && !boot_unlocked(t);
        op_fails = false;
        suspended = false;
        suspend_requested = false;
    }

    void update(uint64_t t) {
        if (op == NONE || suspended) {
            return;
        }
        if (suspend_requested && suspend_at < op_end && t >= suspend_at) {
            suspend_requested = false;
            suspended = true;
            remaining_us = op_end - suspend_at;
            sr |= 0x40; /* p.15: SR.7 and SR.6 are 1 */
            return;
        }
        if (t < op_end) {
            return;
        }
        if (op == PROGRAM) {
            if (op_locked || op_fails) {
                sr |= 0x10; /* p.18: boot block lock; p.16 Table 4 */
            } else {
                /* p.17: the WSM verify finds only 1s that do not become 0.
                 * A 0 that the data asks to be 1 stays 0 and is no error. */
                mem[prog_address] &= prog_data;
            }
        } else {
            if (op_locked) {
                sr |= 0x20;
            } else {
                memset(mem.data() + erase_first, 0xFF, erase_last - erase_first + 1);
            }
        }
        op = NONE;
        suspend_requested = false;
    }

    /* p.12 Table 2, p.13 3.5.1: A9 at VID (VPE), A0 selects the code. */
    uint8_t hardware_identifier(uint32_t address, uint64_t t) {
        if (cur_a9 != VPE) {
            rule(t, FIRMWARE, "vh_level", "%s: A9 at %s for the identifier; VID is VPE [%s]", s.part,
                 level_name(cur_a9), s.cite_dc);
        }
        if ((address & ~(uint32_t)0x201) != 0) {
            rule(t, FIRMWARE, "hw_id_address",
                 "%s: identifier read at 0x%05X; the codes are at 00000H and 00001H, other addresses VIL [%s]",
                 s.part, (unsigned)address, s.cite_id);
        }
        return (address & 1) ? s.device_id : s.manufacturer_id;
    }
};

/* ------------------------------------------------------------------ 28F010 */

/* The VPP pin for the identifier with A9 at VID. */
enum IdVpp : uint8_t {
    ID_VPP_ANY,   /* no rule */
    ID_VPP_LOGIC, /* VPPL: a logic level ("at most VCC + 2 V") */
    ID_VPP_HIGH   /* VPP at VCC (LOGIC_HIGH) */
};

/* The identifier rule of IdVpp: a rule key "id_vpp", HARDWARE when the
 * shield cannot give the VPP pin LOGIC_HIGH while A9 is at VPE. */
inline void check_id_vpp(Chip& c, IdVpp need, Level vpp, uint64_t t, const char* part, const char* cite) {
    if (need == ID_VPP_LOGIC && is_hv(vpp)) {
        c.rule(t, FIRMWARE, "id_vpp", "%s: identifier with A9 at VID and VPP at %s; VPP must be a logic level [%s]",
               part, level_name(vpp), cite);
    }
    if (need == ID_VPP_HIGH && vpp != LOGIC_HIGH) {
        c.rule(t, c.vpp_high_needs_rail_off ? HARDWARE : FIRMWARE, "id_vpp",
               "%s: identifier with A9 at VID and VPP at %s; VPP must be at VCC (LOGIC_HIGH) [%s]", part,
               level_name(vpp), cite);
    }
}

/* The 28F010 kind: a command register, an operation that runs from the
 * rising edge of a write to the rising edge of the next write, and a host
 * algorithm (Quick Pulse Programming, Quick Erase). The fields after the
 * timing describe the parts of other makers (intel28f_parts.h). Each rule
 * cites the field of its source. */
struct QuickPulse28FSpec {
    const char* part;
    uint32_t size;
    uint8_t manufacturer_id;
    uint8_t device_id;
    /* The identifier command, or 0: 90H. Another value makes 90H a reserved
     * command (M28F256 Intel p.6 Table 3: 80H only). */
    uint8_t id_command;
    /* A second identifier command (80H), or 0. alt_device_id is the device
     * code that it gives (0: device_id). */
    uint8_t alt_id_command;
    uint8_t alt_device_id;
    /* One FFH resets to read, except after 40H (Am28F010 p.19). false: FFH,
     * FFH (28F010 p.10). */
    bool ff_resets;
    uint64_t t_whwh1_us;      /* program operation, minimum */
    uint64_t t_whwh2_us;      /* erase operation, minimum */
    uint64_t t_whwh2_max_us;  /* erase operation, maximum; 0: a stop timer ends it */
    uint64_t t_whgl_us;       /* write recovery before read */
    /* The internal timer ends the program and the erase after t_whwh1 and
     * t_whwh2, and the part ignores a write until then (M5M28F101A p.2-3). */
    bool timer_ends_operation;
    uint16_t max_program_pulses;  /* per byte */
    uint16_t max_erase_pulses;    /* per erase; 0: the datasheet gives no limit */
    /* 30H, 30H: an erase with its own 00H pre-program and verify; the
     * duration that the model uses, or 0: no such command. */
    uint64_t auto_erase_us;
    /* 10H or 50H, then the address and the data: a program with its own
     * verify; the duration that the model uses, or 0: no such command. */
    uint64_t auto_program_us;
    /* After power-up the part does not erase until a byte is programmed or
     * an erase verify reads a byte that is not FFH (M5M28F101A p.2). */
    bool erase_needs_arm;
    IdVpp id_vpp;             /* VPP for the identifier with A9 at VID */
    /* The pins that must be high while VPP switches between VPPL and VPPH
     * (VPP_SWITCH_*), and if the rule is only for the rise. */
    uint8_t vpp_switch_high;
    bool vpp_switch_rise_only;
    const char* cite_cmd;      /* the command table */
    const char* cite_ops;      /* the start and the end of an operation */
    const char* cite_program;  /* the program algorithm */
    const char* cite_erase;    /* the erase algorithm */
    const char* cite_dc;       /* VID */
    const char* cite_ac;       /* tWHWH1, tWHWH2, tWHGL */
    const char* cite_id;       /* the identifier codes and addresses */
    const char* cite_auto;     /* the auto commands */
    const char* cite_vpp_switch;
    const char* cite_id_vpp;
    /* MX26C2000B (Memory_Datasheets/25/MX26C2000B.pdf). */
    bool erase_no_preprogram;   /* the erase needs no 00H program first */
    uint64_t t_vpel_us;         /* VPP at VPPH before /CE falls; 0: none */
    uint64_t t_vcs_us;          /* VCC set before /CE falls; 0: none */
    /* The bus operations table: a write needs VPP at VPPH (VPP). A write with
     * VPP at VPE selects no mode ("vpp_level"). */
    const char* cite_vpp_level;
    /* The VPPH limits in mV (the D.C. characteristics), or 0: the spec does
     * not give them. The socket gives the VPP level, not a voltage, so the
     * model does not check them: the suite checks the VPP of the command. */
    uint16_t vpph_min_mv;
    uint16_t vpph_max_mv;
    const char* cite_vpph;
    /* The bus operations table gives WE# as X in the Read row with VPP at
     * VPPL: the part drives D0..D7 with CE# and OE# low (AMD Table 1). */
    bool read_we_x_at_vppl;
    /* The identifier with A9 at VID gives the other address pins as X: no
     * hw_id_address rule (the citation is in the spec of the part). */
    bool id_others_x;
    /* The truth table of the datasheet (truth_table.h). */
    TruthTable truth;
    /* The DIP pinout of the datasheet (pinout.h); cite nullptr: no DIP drawing. */
    Pinout pinout;
};

enum { VPP_SWITCH_CE = 1, VPP_SWITCH_OE = 2, VPP_SWITCH_WE = 4 };

class QuickPulse28F : public Chip {
public:
    explicit QuickPulse28F(const QuickPulse28FSpec& spec) : s(spec), mem(spec.size, 0xFF) {}

    std::vector<uint8_t> mem;
    const std::vector<uint8_t>* memory() const override { return &mem; }
    uint32_t command_writes = 0; /* the bus writes that the command register took */

    /* The intelligent identifier with A9 at VID. */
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

    bool in_read_mode() const { return mode == READ; }

    void pins(const Pins& p, uint64_t t) override {
        cur_a9 = p.a9;
        cur_vpp = p.vpp;
        const bool high = p.vpp == VPP;
        if (high && !vpp_high) {
            t_vpph_up = t;
        }
        if (have && p.vcc != cur_vcc) {
            t_vcc = t;
            vcc_changed = true;
        }
        cur_vcc = p.vcc;
        if (have && p.ce_low && !ce_was_low) {
            /* MX26C2000B p.11-12: tVCS and tVPEL before /CE falls. A VCC
             * that did not change since power-up counts as set. */
            if (s.t_vcs_us && vcc_changed && t < t_vcc + s.t_vcs_us) {
                rule(t, FIRMWARE, "tVCS", "%s: /CE fell %llu us after VCC switched; tVCS is %llu us [%s]",
                     s.part, (unsigned long long)(t - t_vcc), (unsigned long long)s.t_vcs_us, s.cite_ac);
            }
            if (s.t_vpel_us && high && t < t_vpph_up + s.t_vpel_us) {
                rule(t, FIRMWARE, "tVPEL", "%s: /CE fell %llu us after VPP reached VPPH; tVPEL is %llu us [%s]",
                     s.part, (unsigned long long)(t - t_vpph_up), (unsigned long long)s.t_vpel_us, s.cite_ac);
            }
        }
        ce_was_low = p.ce_low;
        have = true;
        if (high != vpp_high && s.vpp_switch_high && (high || !s.vpp_switch_rise_only)) {
            const uint8_t low = (p.ce_low ? VPP_SWITCH_CE : 0) | (p.oe_low ? VPP_SWITCH_OE : 0) |
                                (p.we_low ? VPP_SWITCH_WE : 0);
            if (low & s.vpp_switch_high) {
                rule(t, FIRMWARE, "vpp_switch", "%s: VPP switched to %s with%s%s%s low; it must switch with them high [%s]",
                     s.part, level_name(p.vpp), (low & VPP_SWITCH_CE) ? " /CE" : "", (low & VPP_SWITCH_OE) ? " /OE" : "",
                     (low & VPP_SWITCH_WE) ? " /WE" : "", s.cite_vpp_switch);
            }
        }
        if (vpp_high && !high) {
            end_operation(t);
            mode = READ; /* the command register is 00H with VPP low */
            program_pulses = 0;
            erase_pulses = 0;
        }
        vpp_high = high;
    }

    void strobe(uint32_t address, uint8_t data, bool we_low, uint64_t start_us, uint64_t end_us) override {
        (void)start_us;
        if (!we_low) {
            return;
        }
        address %= s.size;
        if (!vpp_high) {
            if (is_hv(cur_vpp)) {
                rule(end_us, FIRMWARE, "vpp_level", "%s: %02Xh written with VPP at %s; a command write needs VPPH "
                     "(VPP), and above VPPL it selects no mode [%s]", s.part, data, level_name(cur_vpp),
                     s.cite_vpp_level);
            }
            return; /* the command register is active only at VPPH */
        }
        command_writes++;
        if (auto_busy(end_us)) {
            /* M5M28F101A p.2: no write during an auto operation. Not given
             * for the other parts: the model ignores the write. */
            if (s.timer_ends_operation) {
                rule(end_us, FIRMWARE, "write_while_busy",
                     "%s: %02Xh written during the auto operation; the part ignores a write until the end [%s]",
                     s.part, data, s.cite_ops);
            }
            return;
        }
        if (mode == AUTO_ERASING || mode == AUTO_PROGRAMMING) {
            mode = READ;
        }
        if (mode == PROGRAMMING || mode == ERASING) {
            operation_write(address, data, end_us);
            return;
        }
        if (mode == PROGRAM_SETUP) {
            start_program(address, data, end_us);
            return;
        }
        if (mode == ERASE_SETUP) {
            erase_second_write(data, end_us);
            return;
        }
        if (mode == AUTO_ERASE_SETUP) {
            if (data == 0x30) {
                start_auto_erase(end_us);
            } else {
                rule(end_us, FIRMWARE, "erase_setup",
                     "%s: %02Xh after Set-up Auto Erase; the command is 30H then 30H [%s]", s.part, data, s.cite_auto);
                mode = READ;
            }
            return;
        }
        if (mode == AUTO_PROGRAM_SETUP) {
            start_auto_program(address, data, end_us);
            return;
        }
        command(address, data, end_us);
    }

    uint8_t read(uint32_t address, uint64_t t_us) override {
        address %= s.size;
        if (is_hv(cur_a9)) {
            return hardware_identifier(address, t_us);
        }
        switch (mode) {
            case IDENTIFIER:
                return (address & 1) ? id_device : s.manufacturer_id;
            case PROGRAMMING:
            case ERASING:
                rule(t_us, FIRMWARE, "read_during_operation",
                     "%s: read during the %s operation; the part has no status register, and the algorithm reads "
                     "only after the verify command [%s]",
                     s.part, mode == PROGRAMMING ? "program" : "erase",
                     mode == PROGRAMMING ? s.cite_program : s.cite_erase);
                return mem[address];
            case PROGRAM_VERIFY:
            case ERASE_VERIFY: {
                if (t_us < verify_from) {
                    rule(t_us, FIRMWARE, "t_whgl", "%s: verify read %llu us after the verify command; tWHGL is %llu us [%s]",
                         s.part, (unsigned long long)(t_us - verify_cmd_us), (unsigned long long)s.t_whgl_us,
                         s.cite_ac);
                }
                const uint8_t v = mem[verify_address];
                if (mode == ERASE_VERIFY && v != 0xFF) {
                    erase_armed = true; /* M5M28F101A p.2 */
                }
                return v;
            }
            case AUTO_ERASING:
                if (t_us < auto_end) {
                    /* DQ7 is 0 until the end. The datasheets do not give
                     * the other bits: the model gives 0. */
                    return 0x00;
                }
                mode = READ;
                return mem[address];
            case AUTO_PROGRAMMING:
                if (t_us < auto_end) {
                    return (uint8_t)~auto_data; /* the inverse of the data until the end */
                }
                mode = READ;
                return mem[address];
            default:
                return mem[address];
        }
    }

private:
    enum Mode {
        READ,
        IDENTIFIER,
        ERASE_SETUP,
        ERASING,
        ERASE_VERIFY,
        PROGRAM_SETUP,
        PROGRAMMING,
        PROGRAM_VERIFY,
        RESET_FIRST,
        AUTO_ERASE_SETUP,
        AUTO_ERASING,
        AUTO_PROGRAM_SETUP,
        AUTO_PROGRAMMING
    };
    const QuickPulse28FSpec& s;
    Mode mode = READ;
    bool vpp_high = false;
    Level cur_a9 = LOGIC_LOW;
    Level cur_vpp = LOGIC_LOW;
    Level cur_vcc = LOGIC_LOW;
    bool have = false;
    bool ce_was_low = false;
    bool vcc_changed = false;
    uint64_t t_vcc = 0;
    uint64_t t_vpph_up = 0;
    uint8_t id_device = 0;
    uint32_t program_address = 0;
    uint8_t program_data = 0xFF;
    uint32_t verify_address = 0;
    uint64_t verify_from = 0;
    uint64_t verify_cmd_us = 0;
    uint64_t op_start = 0;
    bool erase_enabled = true;  /* false: an erase that the part does not run (erase_needs_arm) */
    bool erase_armed = false;
    uint32_t program_pulses = 0;
    uint32_t pulse_address = 0;
    uint32_t erase_pulses = 0;
    uint64_t auto_end = 0;
    uint8_t auto_data = 0xFF;

    uint64_t op_length() const { return mode == PROGRAMMING ? s.t_whwh1_us : s.t_whwh2_us; }

    bool auto_busy(uint64_t t) const { return (mode == AUTO_ERASING || mode == AUTO_PROGRAMMING) && t < auto_end; }

    void command(uint32_t address, uint8_t data, uint64_t t) {
        if (s.alt_id_command && data == s.alt_id_command) {
            mode = IDENTIFIER;
            id_device = s.alt_device_id ? s.alt_device_id : s.device_id;
            return;
        }
        if (s.auto_erase_us && data == 0x30) {
            mode = AUTO_ERASE_SETUP;
            return;
        }
        if (s.auto_program_us && (data == 0x10 || data == 0x50)) {
            mode = AUTO_PROGRAM_SETUP;
            return;
        }
        if (data == (s.id_command ? s.id_command : 0x90)) {
            mode = IDENTIFIER;
            id_device = s.device_id;
            return;
        }
        switch (data) {
            case 0x00: mode = READ; break;
            case 0x20: mode = ERASE_SETUP; break;
            case 0x40: mode = PROGRAM_SETUP; break;
            case 0xA0: start_verify(ERASE_VERIFY, address, t); break;
            case 0xC0: start_verify(PROGRAM_VERIFY, program_address, t); break;
            case 0xFF: mode = (mode == RESET_FIRST || s.ff_resets) ? READ : RESET_FIRST; break;
            default:
                rule(t, FIRMWARE, "reserved_command", "%s: %02Xh is not a command [%s]", s.part, data, s.cite_cmd);
                mode = READ;
                break;
        }
    }

    void start_program(uint32_t address, uint8_t data, uint64_t t) {
        if (program_pulses && address == pulse_address) {
            program_pulses++;
        } else {
            program_pulses = 1;
            pulse_address = address;
        }
        if (program_pulses > s.max_program_pulses) {
            rule(t, FIRMWARE, "program_pulses", "%s: program pulse %u on 0x%05X; the algorithm allows %u per byte [%s]",
                 s.part, (unsigned)program_pulses, (unsigned)address, (unsigned)s.max_program_pulses, s.cite_program);
        }
        erase_pulses = 0; /* the erase algorithm starts after the 00H program */
        mode = PROGRAMMING;
        program_address = address;
        program_data = data;
        op_start = t;
    }

    void erase_second_write(uint8_t data, uint64_t t) {
        if (data == 0x20) {
            for (uint32_t i = 0; !s.erase_no_preprogram && i < s.size; i++) {
                if (mem[i] != 0x00) {
                    rule(t, FIRMWARE, "erase_not_zeroed",
                         "%s: erase with 0x%05X = %02Xh; every byte must be 00H first [%s]", s.part, (unsigned)i,
                         mem[i], s.cite_erase);
                    break;
                }
            }
            erase_pulses++;
            if (s.max_erase_pulses && erase_pulses > s.max_erase_pulses) {
                rule(t, FIRMWARE, "erase_pulses", "%s: erase pulse %u; the algorithm allows %u [%s]", s.part,
                     (unsigned)erase_pulses, (unsigned)s.max_erase_pulses, s.cite_erase);
            }
            program_pulses = 0;
            erase_enabled = erase_armed || !s.erase_needs_arm;
            mode = ERASING;
            op_start = t;
            return;
        }
        if (data == 0xFF) {
            /* FFH, FFH aborts the setup. With ff_resets, one FFH. */
            mode = s.ff_resets ? READ : RESET_FIRST;
            return;
        }
        rule(t, FIRMWARE, "erase_setup", "%s: %02Xh after Set-up Erase; the erase command is 20H then 20H [%s]",
             s.part, data, s.cite_cmd);
        mode = READ;
    }

    void start_auto_erase(uint64_t t) {
        program_pulses = 0;
        erase_pulses = 0;
        if (s.erase_needs_arm && !erase_armed) {
            mode = READ; /* M5M28F101A p.2: the part does not run the erase */
            return;
        }
        memset(mem.data(), 0xFF, mem.size());
        mode = AUTO_ERASING;
        auto_end = t + s.auto_erase_us;
    }

    void start_auto_program(uint32_t address, uint8_t data, uint64_t t) {
        program_pulses = 0;
        erase_pulses = 0;
        mem[address] &= data;
        erase_armed = true;
        auto_data = data;
        mode = AUTO_PROGRAMMING;
        auto_end = t + s.auto_program_us;
    }

    void start_verify(Mode m, uint32_t address, uint64_t t) {
        mode = m;
        verify_address = address;
        verify_cmd_us = t;
        verify_from = t + s.t_whgl_us;
    }

    /* The write that ends a program or erase operation. */
    void operation_write(uint32_t address, uint8_t data, uint64_t t) {
        const bool program = mode == PROGRAMMING;
        if (program && data == 0xFF && program_data == 0xFF) {
            /* 40H, then FFH, FFH: the setup is aborted, and the memory does
             * not change. */
            program_pulses = 0;
            mode = READ;
            return;
        }
        if (s.timer_ends_operation && t < op_start + op_length()) {
            rule(t, FIRMWARE, "write_while_busy",
                 "%s: %02Xh written %llu us into the %s operation; the part ignores a write until the internal "
                 "timer ends it [%s]",
                 s.part, data, (unsigned long long)(t - op_start), program ? "program" : "erase", s.cite_ops);
            return;
        }
        const bool verify = (program && data == 0xC0) || (!program && data == 0xA0);
        if (!verify) {
            rule(t, FIRMWARE, "operation_end", "%s: %02Xh ends the %s operation; the next write must be %s [%s]",
                 s.part, data, program ? "program" : "erase", program ? "C0H (Program Verify)" : "A0H (Erase Verify)",
                 program ? s.cite_program : s.cite_erase);
        }
        end_operation(t);
        if (verify) {
            start_verify(program ? PROGRAM_VERIFY : ERASE_VERIFY, program ? program_address : address, t);
        } else {
            mode = READ;
        }
    }

    /* tWHWH1 and tWHWH2 are the minimum durations. A shorter operation
     * changes nothing. With timer_ends_operation the timer ends it at the
     * minimum. */
    void end_operation(uint64_t t) {
        if (mode == PROGRAMMING) {
            if (t - op_start >= s.t_whwh1_us) {
                mem[program_address] &= program_data;
                erase_armed = true;
            } else {
                rule(t, FIRMWARE, "t_whwh1", "%s: program operation of %llu us; tWHWH1 is %llu us [%s]", s.part,
                     (unsigned long long)(t - op_start), (unsigned long long)s.t_whwh1_us, s.cite_ac);
            }
        } else if (mode == ERASING) {
            const uint64_t d = t - op_start;
            if (s.t_whwh2_max_us && d > s.t_whwh2_max_us) {
                rule(t, FIRMWARE, "t_whwh2_max", "%s: erase operation of %llu us; the maximum is %llu us [%s]", s.part,
                     (unsigned long long)d, (unsigned long long)s.t_whwh2_max_us, s.cite_ac);
            }
            if (d >= s.t_whwh2_us) {
                if (erase_enabled) {
                    memset(mem.data(), 0xFF, mem.size());
                }
            } else {
                rule(t, FIRMWARE, "t_whwh2", "%s: erase operation of %llu us; tWHWH2 is %llu us [%s]", s.part,
                     (unsigned long long)d, (unsigned long long)s.t_whwh2_us, s.cite_ac);
            }
        }
    }

    /* A9 at VID (VPE), A0 selects the code, the other addresses low. */
    uint8_t hardware_identifier(uint32_t address, uint64_t t) {
        if (cur_a9 != VPE) {
            rule(t, FIRMWARE, "vh_level", "%s: A9 at %s for the identifier; VID is VPE [%s]", s.part,
                 level_name(cur_a9), s.cite_dc);
        }
        check_id_vpp(*this, s.id_vpp, cur_vpp, t, s.part, s.cite_id_vpp);
        if (!s.id_others_x && (address & ~(uint32_t)0x201) != 0) {
            rule(t, FIRMWARE, "hw_id_address",
                 "%s: identifier read at 0x%05X; the codes are at 0000H and 0001H, all other addresses low [%s]",
                 s.part, (unsigned)address, s.cite_id);
        }
        return (address & 1) ? s.device_id : s.manufacturer_id;
    }
};

}  // namespace ds
