/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * 12 V Intel flash (protocol 0x10). Two parts with two different algorithms,
 * from these datasheets in firestarter_app/datasheets/:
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
 *     p. 24 absolute maximum: A9, RP#, OE# 13.5 V; VPP 14.0 V
 *     p. 25-26 VID 11.5-13.0 V, VHH 11.4-12.6 V, VPPL 0-6.5 V, VPPH
 *           11.4-12.6 V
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
 *     p. 14 absolute maximum: A9 13.5 V; p. 15 VID 11.5-13.0 V, VPPH
 *           11.4-12.6 V
 *     p. 23 tWHWH1 10 us, tWHWH2 9.5 ms, tWHGL 6 us (all minimum). The text
 *           layer of the PDF shows "ms" for us; the rendered page shows us.
 *
 * The feature matrix of both parts is in intel28f_parts.h.
 */

#pragma once

#include <string.h>

#include <set>
#include <vector>

#include "../ds_socket.h"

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
    Band vid;          /* p.25 */
    Band vhh;          /* p.26 */
    Band vpph;         /* p.26 */
    uint16_t vppl_max_mv;  /* p.26 */
    uint16_t a9_abs_max_mv;
    uint16_t oe_abs_max_mv;
    /* The bus line of pin 30 (RP#), or -1: RP# is at VIH. The line depends
     * on the pin map, so the suite sets it. */
    int rp_line;
};

class Wsm28F : public Chip {
public:
    explicit Wsm28F(const Wsm28FSpec& spec) : s(spec), mem(spec.size, 0xFF) {}

    std::vector<uint8_t> mem;
    std::set<uint32_t> failing_addresses;  /* fault: the program of these bytes fails (SR.4) */
    bool vpp_pin_open = false;             /* fault: VPP does not reach the part (SR.3) */
    uint32_t programs = 0;
    uint32_t erases = 0;   /* erase confirms (D0H), also the ones that set an error bit */

    /* p.12 Table 2: A9 at VID for the identifier. p.12 note 8: OE# at VHH
     * for the boot block. */
    uint8_t high_voltage_pins() const override { return HV_A9 | HV_OE; }

    bool in_read_array_mode() const { return mode == READ_ARRAY; }
    bool busy() const { return op != NONE && !suspended; }
    bool erase_suspended() const { return op == ERASE && suspended; }
    bool deep_power_down() const { return rp_low; }
    void advance(uint64_t t) { update(t); }

    /* p.12 Table 2: the outputs are on with CE# and OE# low, WE# high and
     * RP# high. OE# at VHH is not low. */
    bool outputs_enabled(const Pins& p) const override {
        return p.ce_low && p.oe_low && !p.we_low && p.oe_mv <= 800 && !rp_low_from(p);
    }

    void pins(const Pins& p, uint64_t t) override {
        update(t);
        if (p.a9_mv > s.a9_abs_max_mv) {
            rule(t, FIRMWARE, "hv_abs", "%s: A9 at %u mV; the absolute maximum is %u mV [28F001BX.pdf p.24]", s.part,
                 p.a9_mv, s.a9_abs_max_mv);
        }
        if (p.oe_mv > s.oe_abs_max_mv) {
            rule(t, FIRMWARE, "hv_abs", "%s: OE# at %u mV; the absolute maximum is %u mV [28F001BX.pdf p.24]", s.part,
                 p.oe_mv, s.oe_abs_max_mv);
        }
        cur_a9_mv = p.a9_mv;
        cur_oe_mv = p.oe_mv;
        cur_vpp_mv = vpp_pin_open ? 0 : p.vpp_mv;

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
        if (busy() && cur_vpp_mv <= s.vppl_max_mv) {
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
                     "SR.5 and SR.4 [28F001BX.pdf p.17]",
                     s.part, data);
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
                setup_oe_mv = cur_oe_mv;
                break;
            case 0x40:
                mode = PROGRAM_SETUP;
                setup_oe_mv = cur_oe_mv;
                break;
            case 0xB0:
            case 0xD0:
                /* Not in the datasheet: Erase Suspend or Erase Resume with
                 * no erase. The model ignores the write. */
                break;
            default:
                rule(end_us, FIRMWARE, "reserved_command",
                     "%s: %02Xh is not a command; other codes are reserved [28F001BX.pdf p.14 Table 3 note 5]",
                     s.part, data);
                break;
        }
    }

    uint8_t read(uint32_t address, uint64_t t_us) override {
        address %= s.size;
        update(t_us);
        if (cur_a9_mv > kHighVoltageMv) {
            return hardware_identifier(address, t_us);
        }
        switch (mode) {
            case STATUS:
                return latched;
            case IDENTIFIER:
                return (address & 1) ? s.device_id : 0x89;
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

    uint16_t cur_a9_mv = 0;
    uint16_t cur_oe_mv = kLogicHighMv;
    uint16_t cur_vpp_mv = 0;
    uint16_t setup_oe_mv = kLogicHighMv;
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
             "%s: %02Xh while the WSM runs the %s. Only 70H is valid during a program (p.17), FFH is not "
             "recognized (p.14), and during an erase the datasheet gives an effect only for 70H and B0H (p.15) "
             "[28F001BX.pdf p.14-17]",
             s.part, data, op == PROGRAM ? "program" : "erase");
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
        rule(t, FIRMWARE, "command_in_suspend",
             "%s: %02Xh in erase suspend; the only valid commands are FFH, 70H and D0H [28F001BX.pdf p.16]", s.part,
             data);
    }

    /* p.22: SR.3 set: the WSM sets the status bit of the operation and does
     * nothing. p.12 note 6, p.15, p.17: VPP at VPPL sets SR.3. Between VPPL
     * and VPPH the result is "spurious" (p.17, p.26 note 3). */
    bool vpp_refuses(uint8_t error_bit, uint64_t t) {
        if (sr & 0x08) {
            sr |= error_bit;
            return true;
        }
        if (cur_vpp_mv <= s.vppl_max_mv) {
            sr |= 0x08;
            return true;
        }
        if (!s.vpph.contains(cur_vpp_mv)) {
            rule(t, FIRMWARE, "vpp_level",
                 "%s: VPP at %u mV for a program or erase; VPPH is %u-%u mV, and between VPPL and VPPH the result "
                 "is not guaranteed [28F001BX.pdf p.17, p.26]",
                 s.part, cur_vpp_mv, s.vpph.min_mv, s.vpph.max_mv);
        }
        return false;
    }

    /* p.18: OE# at VHH from before the setup command until after the
     * confirm. */
    bool boot_unlocked(uint64_t t) {
        const bool setup_hv = setup_oe_mv > kHighVoltageMv;
        const bool now_hv = cur_oe_mv > kHighVoltageMv;
        if ((setup_hv && !s.vhh.contains(setup_oe_mv)) || (now_hv && !s.vhh.contains(cur_oe_mv))) {
            rule(t, FIRMWARE, "vh_level",
                 "%s: OE# at %u mV (setup) and %u mV (confirm) for the boot block; VHH is %u-%u mV [28F001BX.pdf "
                 "p.18, p.26]",
                 s.part, setup_oe_mv, cur_oe_mv, s.vhh.min_mv, s.vhh.max_mv);
        }
        return s.vhh.contains(setup_oe_mv) && s.vhh.contains(cur_oe_mv);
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

    /* p.12 Table 2, p.13 3.5.1: A9 at VID, A0 selects the code. */
    uint8_t hardware_identifier(uint32_t address, uint64_t t) {
        if (!s.vid.contains(cur_a9_mv)) {
            rule(t, FIRMWARE, "vh_level", "%s: A9 at %u mV for the identifier; VID is %u-%u mV [28F001BX.pdf p.25]",
                 s.part, cur_a9_mv, s.vid.min_mv, s.vid.max_mv);
        }
        if ((address & ~(uint32_t)0x201) != 0) {
            rule(t, FIRMWARE, "hw_id_address",
                 "%s: identifier read at 0x%05X; the codes are at 00000H and 00001H, other addresses VIL "
                 "[28F001BX.pdf p.12 Table 2 note 4, p.13]",
                 s.part, (unsigned)address);
        }
        return (address & 1) ? s.device_id : 0x89;
    }
};

/* ------------------------------------------------------------------ 28F010 */

struct QuickPulse28FSpec {
    const char* part;
    uint32_t size;
    uint8_t manufacturer_id;
    uint8_t device_id;
    uint64_t t_whwh1_us;   /* p.23: program operation, minimum */
    uint64_t t_whwh2_us;   /* p.23: erase operation, minimum */
    uint64_t t_whgl_us;    /* p.23: write recovery before read */
    Band vid;              /* p.15 */
    Band vpph;             /* p.15 */
    uint16_t a9_abs_max_mv;  /* p.14 */
};

class QuickPulse28F : public Chip {
public:
    explicit QuickPulse28F(const QuickPulse28FSpec& spec) : s(spec), mem(spec.size, 0xFF) {}

    std::vector<uint8_t> mem;

    /* p. 7 Table 2: the intelligent identifier with A9 at VID. */
    uint8_t high_voltage_pins() const override { return HV_A9; }

    bool in_read_mode() const { return mode == READ; }

    void pins(const Pins& p, uint64_t t) override {
        if (p.a9_mv > s.a9_abs_max_mv) {
            rule(t, FIRMWARE, "hv_abs", "%s: A9 at %u mV; the absolute maximum is %u mV [28F010.pdf p.14]", s.part,
                 p.a9_mv, s.a9_abs_max_mv);
        }
        cur_a9_mv = p.a9_mv;
        const bool high = s.vpph.contains(p.vpp_mv);
        if (vpp_high && !high) {
            end_operation(t);
            mode = READ; /* p.8: with VPP low the register is 00H */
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
            return; /* p.6: the command register is active only at VPPH */
        }
        if (mode == PROGRAMMING || mode == ERASING) {
            operation_write(address, data, end_us);
            return;
        }
        if (mode == PROGRAM_SETUP) {
            mode = PROGRAMMING;
            program_address = address;
            program_data = data;
            op_start = end_us;
            return;
        }
        if (mode == ERASE_SETUP) {
            if (data == 0x20) {
                for (uint32_t i = 0; i < s.size; i++) {
                    if (mem[i] != 0x00) {
                        rule(end_us, FIRMWARE, "erase_not_zeroed",
                             "%s: erase with 0x%05X = %02Xh; every byte must be 00H first [28F010.pdf p.10, p.12 "
                             "Figure 6]",
                             s.part, (unsigned)i, mem[i]);
                        break;
                    }
                }
                mode = ERASING;
                op_start = end_us;
                return;
            }
            if (data == 0xFF) {
                mode = RESET_FIRST; /* p.10: FFH, FFH aborts the setup */
                return;
            }
            rule(end_us, FIRMWARE, "erase_setup",
                 "%s: %02Xh after Set-up Erase; the erase command is 20H then 20H [28F010.pdf p.8 Table 3]", s.part,
                 data);
            mode = READ;
            return;
        }
        switch (data) {
            case 0x00: mode = READ; break;
            case 0x90: mode = IDENTIFIER; break;
            case 0x20: mode = ERASE_SETUP; break;
            case 0x40: mode = PROGRAM_SETUP; break;
            case 0xA0: start_verify(ERASE_VERIFY, address, end_us); break;
            case 0xC0: start_verify(PROGRAM_VERIFY, program_address, end_us); break;
            case 0xFF: mode = (mode == RESET_FIRST) ? READ : RESET_FIRST; break;
            default:
                rule(end_us, FIRMWARE, "reserved_command", "%s: %02Xh is not a command [28F010.pdf p.8 Table 3]",
                     s.part, data);
                mode = READ;
                break;
        }
    }

    uint8_t read(uint32_t address, uint64_t t_us) override {
        address %= s.size;
        if (cur_a9_mv > kHighVoltageMv) {
            return hardware_identifier(address, t_us);
        }
        switch (mode) {
            case IDENTIFIER:
                return (address & 1) ? s.device_id : s.manufacturer_id;
            case PROGRAMMING:
            case ERASING:
                rule(t_us, FIRMWARE, "read_during_operation",
                     "%s: read during the %s operation; the part has no status register, and the algorithm reads "
                     "only after the verify command [28F010.pdf p.11 Figure 5, p.12 Figure 6]",
                     s.part, mode == PROGRAMMING ? "program" : "erase");
                return mem[address];
            case PROGRAM_VERIFY:
            case ERASE_VERIFY:
                if (t_us < verify_from) {
                    rule(t_us, FIRMWARE, "t_whgl", "%s: verify read %llu us after the verify command; tWHGL is %llu us "
                         "[28F010.pdf p.23]", s.part, (unsigned long long)(t_us - verify_cmd_us),
                         (unsigned long long)s.t_whgl_us);
                }
                return mem[verify_address];
            default:
                return mem[address];
        }
    }

private:
    enum Mode { READ, IDENTIFIER, ERASE_SETUP, ERASING, ERASE_VERIFY, PROGRAM_SETUP, PROGRAMMING, PROGRAM_VERIFY, RESET_FIRST };
    const QuickPulse28FSpec& s;
    Mode mode = READ;
    bool vpp_high = false;
    uint16_t cur_a9_mv = 0;
    uint32_t program_address = 0;
    uint8_t program_data = 0xFF;
    uint32_t verify_address = 0;
    uint64_t verify_from = 0;
    uint64_t verify_cmd_us = 0;
    uint64_t op_start = 0;

    void start_verify(Mode m, uint32_t address, uint64_t t) {
        mode = m;
        verify_address = address;
        verify_cmd_us = t;
        verify_from = t + s.t_whgl_us;
    }

    /* The write that ends a program or erase operation (p.9-10). */
    void operation_write(uint32_t address, uint8_t data, uint64_t t) {
        const bool program = mode == PROGRAMMING;
        if (program && data == 0xFF && program_data == 0xFF) {
            /* p.10: 40H, then FFH, FFH: the setup is aborted, and the memory
             * does not change. */
            mode = READ;
            return;
        }
        const bool verify = (program && data == 0xC0) || (!program && data == 0xA0);
        if (!verify) {
            rule(t, FIRMWARE, "operation_end",
                 "%s: %02Xh ends the %s operation; the next write must be %s [28F010.pdf %s]", s.part, data,
                 program ? "program" : "erase", program ? "C0H (Program Verify)" : "A0H (Erase Verify)",
                 program ? "p.11 Figure 5" : "p.12 Figure 6");
        }
        end_operation(t);
        if (verify) {
            start_verify(program ? PROGRAM_VERIFY : ERASE_VERIFY, program ? program_address : address, t);
        } else {
            mode = READ;
        }
    }

    /* p. 23: tWHWH1 and tWHWH2 are the minimum durations. A shorter
     * operation changes nothing. */
    void end_operation(uint64_t t) {
        if (mode == PROGRAMMING) {
            if (t - op_start >= s.t_whwh1_us) {
                mem[program_address] &= program_data;
            } else {
                rule(t, FIRMWARE, "t_whwh1", "%s: program operation of %llu us; tWHWH1 is %llu us [28F010.pdf p.23]",
                     s.part, (unsigned long long)(t - op_start), (unsigned long long)s.t_whwh1_us);
            }
        } else if (mode == ERASING) {
            if (t - op_start >= s.t_whwh2_us) {
                memset(mem.data(), 0xFF, mem.size());
            } else {
                rule(t, FIRMWARE, "t_whwh2", "%s: erase operation of %llu us; tWHWH2 is %llu us [28F010.pdf p.23]",
                     s.part, (unsigned long long)(t - op_start), (unsigned long long)s.t_whwh2_us);
            }
        }
    }

    /* p.7 Table 2, p.8: A9 at VID, A0 selects the code, other addresses
     * low (p.7 note 2). */
    uint8_t hardware_identifier(uint32_t address, uint64_t t) {
        if (!s.vid.contains(cur_a9_mv)) {
            rule(t, FIRMWARE, "vh_level", "%s: A9 at %u mV for the identifier; VID is %u-%u mV [28F010.pdf p.15]",
                 s.part, cur_a9_mv, s.vid.min_mv, s.vid.max_mv);
        }
        if ((address & ~(uint32_t)0x201) != 0) {
            rule(t, FIRMWARE, "hw_id_address",
                 "%s: identifier read at 0x%05X; the codes are at 0000H and 0001H, all other addresses low "
                 "[28F010.pdf p.7 Table 2 note 2, p.8]",
                 s.part, (unsigned)address);
        }
        return (address & 1) ? s.device_id : s.manufacturer_id;
    }
};

}  // namespace ds
