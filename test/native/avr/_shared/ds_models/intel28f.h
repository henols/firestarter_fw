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
 *     p. 7  RP#: low = deep power-down; VHH allows boot block programming
 *     p. 11 Figure 6 and 7: memory maps (-T: main 00000-1BFFF, parameter
 *           1C000-1CFFF and 1D000-1DFFF, boot 1E000-1FFFF)
 *     p. 12 Table 2 note 6: program and erase only with VPP = VPPH; note 8:
 *           the boot block needs RP# or /OE at VHH
 *     p. 14 Table 3 command definitions: FF, 90, 70, 50, 20+D0 (BA), 40+PD
 *     p. 15 erase is one block at a time; SR.3 is set when VPP is low
 *     p. 16 Table 4 status register: SR.7 ready, SR.5 erase error, SR.4
 *           program error, SR.3 VPP low; SR.5 and SR.4 both 1 = improper
 *           command sequence
 *     p. 4  revision -006: a boot block program or erase with RP# at VIH
 *           sets the program or erase status bit
 *     p. 32 10.7: boot and parameter block erase 14.9 s max, main block
 *           20.9 s max
 *   28F010.pdf  Intel 28F010, Order Number 290207-010
 *     p. 8  Table 3 commands: 00 read, 90 identifier, 20+20 erase, A0 erase
 *           verify, 40+PD program, C0 program verify, FF+FF reset; with VPP
 *           low the command register stays 00H (read only)
 *     p. 9  the erase runs from the rising edge of the second 20H to the
 *           rising edge of the next write (A0H)
 *     p. 9-10 the program runs from the rising edge of the data write to the
 *           rising edge of the next write (C0H)
 *     p. 10 every byte must be 00H before an erase
 *     p. 11 Figure 5 Quick Pulse Programming; p. 12 Figure 6 Quick Erase
 *     p. 23 tWHWH1 10 us, tWHWH2 9.5 ms, tWHGL 6 us (all minimum)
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
};

class Wsm28F : public Chip {
public:
    explicit Wsm28F(const Wsm28FSpec& spec) : s(spec), mem(spec.size, 0xFF) {}

    std::vector<uint8_t> mem;
    std::set<uint32_t> failing_addresses;  /* fault: the program of these bytes fails (SR.4) */
    bool vpp_pin_open = false;             /* fault: VPP does not reach the part (SR.3) */
    uint32_t programs = 0;
    uint32_t erases = 0;   /* erase confirms (D0H) the WSM accepted, also the aborted ones */

    /* p. 12 Table 2 note 8: the boot block also unlocks with /OE at VHH. */
    uint8_t high_voltage_pins() const override { return HV_OE; }

    bool in_read_array_mode() const { return mode == READ_ARRAY; }

    void vpp(bool on, uint64_t t_us) override {
        (void)t_us;
        vpp_high = on;
    }

    void strobe(uint32_t address, uint8_t data, bool we_low, uint64_t start_us, uint64_t end_us) override {
        (void)start_us;
        if (!we_low) {
            return;
        }
        address %= s.size;
        if (end_us < busy_until) {
            violate(end_us, "%s: write %02Xh while the write state machine is busy; 28F001BX.pdf p.14: not recognized",
                    s.part, data);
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
                sr |= 0x30; /* p. 16 Table 4: improper command sequence */
                mode = STATUS;
            }
            return;
        }
        switch (data) {
            case 0xFF: mode = READ_ARRAY; break;
            case 0x90: mode = IDENTIFIER; break;
            case 0x70: mode = STATUS; break;
            case 0x50: sr &= (uint8_t)~0x38; break;
            case 0x20: mode = ERASE_SETUP; break;
            case 0x40: mode = PROGRAM_SETUP; break;
            default:
                violate(end_us, "%s: %02Xh is not a command; 28F001BX.pdf p.14 Table 3 note 5", s.part, data);
                break;
        }
    }

    uint8_t read(uint32_t address, uint64_t t_us) override {
        address %= s.size;
        switch (mode) {
            case STATUS:
                return (uint8_t)(sr | (t_us >= busy_until ? 0x80 : 0x00));
            case IDENTIFIER:
                return (address & 1) ? s.device_id : 0x89;
            case READ_ARRAY:
                return mem[address];
            default:
                return 0xFF;
        }
    }

private:
    enum Mode { READ_ARRAY, IDENTIFIER, STATUS, ERASE_SETUP, PROGRAM_SETUP };
    const Wsm28FSpec& s;
    Mode mode = READ_ARRAY;
    uint8_t sr = 0;
    uint64_t busy_until = 0;
    bool vpp_high = false;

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

    bool vpp_ok() const { return vpp_high && !vpp_pin_open; }

    void start_program(uint32_t a, uint8_t d, uint64_t t) {
        mode = STATUS;
        programs++;
        if (!vpp_ok()) {
            sr |= 0x18; /* p. 16 Table 4: SR.3 VPP low, the program is aborted */
            return;
        }
        if (in_boot_block(a) && !oe_high_voltage_on()) {
            sr |= 0x10; /* p. 4 rev. -006 and p. 12 note 8: RP# at VIH */
            busy_until = t + s.program_us;
            return;
        }
        busy_until = t + s.program_us;
        if (failing_addresses.count(a)) {
            sr |= 0x10;
            return;
        }
        mem[a] &= d;
        if (mem[a] != d) {
            sr |= 0x10; /* a program changes 1 to 0 only */
        }
    }

    void start_erase(uint32_t a, uint64_t t) {
        mode = STATUS;
        erases++;
        if (!vpp_ok()) {
            sr |= 0x28; /* p. 15: block erase with VPP low sets SR.3 */
            return;
        }
        uint32_t first, last;
        uint64_t time;
        block_of(a, &first, &last, &time);
        busy_until = t + time;
        if (in_boot_block(a) && !oe_high_voltage_on()) {
            sr |= 0x20;
            return;
        }
        memset(mem.data() + first, 0xFF, last - first + 1);
    }
};

/* ------------------------------------------------------------------ 28F010 */

struct QuickPulse28FSpec {
    const char* part;
    uint32_t size;
    uint8_t manufacturer_id;
    uint8_t device_id;
};

class QuickPulse28F : public Chip {
public:
    explicit QuickPulse28F(const QuickPulse28FSpec& spec) : s(spec), mem(spec.size, 0xFF) {}

    std::vector<uint8_t> mem;

    /* p. 7 Table 2: the intelligent identifier with A9 at VID. */
    uint8_t high_voltage_pins() const override { return HV_A9; }

    void vpp(bool on, uint64_t t_us) override {
        vpp_high = on;
        if (!on) {
            end_operation(t_us);
            mode = READ; /* p. 8: with VPP low the register is 00H */
        }
    }

    void strobe(uint32_t address, uint8_t data, bool we_low, uint64_t start_us, uint64_t end_us) override {
        (void)start_us;
        if (!we_low) {
            return;
        }
        address %= s.size;
        if (!vpp_high) {
            return; /* p. 8: read-only; command writes have no effect */
        }
        if (mode == PROGRAMMING || mode == ERASING) {
            bool verify = (mode == PROGRAMMING && data == 0xC0) || (mode == ERASING && data == 0xA0);
            if (!verify) {
                violate(end_us, "%s: %02Xh ends the %s operation; 28F010.pdf p.%s: the next write must be %s",
                        s.part, data, mode == PROGRAMMING ? "program" : "erase", mode == PROGRAMMING ? "11 Figure 5" : "12 Figure 6",
                        mode == PROGRAMMING ? "C0H (Program Verify)" : "A0H (Erase Verify)");
            }
            end_operation(end_us);
            if (verify) {
                mode = (data == 0xC0) ? PROGRAM_VERIFY : ERASE_VERIFY;
                verify_address = (data == 0xC0) ? program_address : address;
                verify_from = end_us + 6; /* p. 23 tWHGL */
                return;
            }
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
                        violate(end_us, "%s: erase with 0x%05X = %02Xh; 28F010.pdf p.12 Figure 6: every byte must be 00H first",
                                s.part, (unsigned)i, mem[i]);
                        break;
                    }
                }
                mode = ERASING;
                op_start = end_us;
                return;
            }
            violate(end_us, "%s: %02Xh after Set-up Erase; 28F010.pdf p.8 Table 3: the erase command is 20H then 20H",
                    s.part, data);
            mode = READ;
            return;
        }
        switch (data) {
            case 0x00: mode = READ; break;
            case 0x90: mode = IDENTIFIER; break;
            case 0x20: mode = ERASE_SETUP; break;
            case 0x40: mode = PROGRAM_SETUP; break;
            case 0xA0: mode = ERASE_VERIFY; verify_address = address; verify_from = end_us + 6; break;
            case 0xC0: mode = PROGRAM_VERIFY; verify_address = program_address; verify_from = end_us + 6; break;
            case 0xFF: mode = (mode == RESET_FIRST) ? READ : RESET_FIRST; break;
            default:
                violate(end_us, "%s: %02Xh is not a command; 28F010.pdf p.8 Table 3", s.part, data);
                mode = READ;
                break;
        }
    }

    uint8_t read(uint32_t address, uint64_t t_us) override {
        address %= s.size;
        switch (mode) {
            case IDENTIFIER:
                return (address & 1) ? s.device_id : s.manufacturer_id;
            case PROGRAMMING:
            case ERASING:
                if (!read_during_operation_seen) {
                    read_during_operation_seen = true;
                    violate(t_us, "%s: read during the %s operation; 28F010.pdf p.11-12: the part has no status register,"
                            " the verify command ends the operation first", s.part, mode == PROGRAMMING ? "program" : "erase");
                }
                return mem[address];
            case PROGRAM_VERIFY:
            case ERASE_VERIFY:
                if (t_us < verify_from) {
                    violate(t_us, "%s: verify read before tWHGL (6 us); 28F010.pdf p.23", s.part);
                }
                return mem[mode == PROGRAM_VERIFY ? verify_address : address];
            default:
                return mem[address];
        }
    }

private:
    enum Mode { READ, IDENTIFIER, ERASE_SETUP, ERASING, ERASE_VERIFY, PROGRAM_SETUP, PROGRAMMING, PROGRAM_VERIFY, RESET_FIRST };
    const QuickPulse28FSpec& s;
    Mode mode = READ;
    bool vpp_high = false;
    bool read_during_operation_seen = false;
    uint32_t program_address = 0;
    uint8_t program_data = 0xFF;
    uint32_t verify_address = 0;
    uint64_t verify_from = 0;
    uint64_t op_start = 0;

    /* p. 23: tWHWH1 10 us and tWHWH2 9.5 ms are the minimum durations. A
     * shorter operation changes nothing. */
    void end_operation(uint64_t t) {
        if (mode == PROGRAMMING) {
            if (t - op_start >= 10) {
                mem[program_address] &= program_data;
            } else {
                violate(t, "%s: program operation of %llu us; 28F010.pdf p.23: tWHWH1 is 10 us", s.part,
                        (unsigned long long)(t - op_start));
            }
        } else if (mode == ERASING) {
            if (t - op_start >= 9500) {
                memset(mem.data(), 0xFF, mem.size());
            } else {
                violate(t, "%s: erase operation of %llu us; 28F010.pdf p.23: tWHWH2 is 9.5 ms", s.part,
                        (unsigned long long)(t - op_start));
            }
        }
    }
};

}  // namespace ds
