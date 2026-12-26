/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Self-tests of the 12 V Intel flash models (_shared/ds_models/intel28f.h)
 * with the specs of intel28f_parts.h. A pin driver (_shared/ds_pins.h) plays
 * each waveform as the datasheet draws it.
 *
 * For each row of the feature matrix, a reference test does the function as
 * the datasheet shows: the model records no violation and gives the
 * documented result. For each rule(...) call of a model, a negative test
 * breaks that one rule: it fires, with its page.
 */

#include <unity.h>

#include <string.h>

#include "../_shared/ds_models/intel28f_parts.h"
#include "../_shared/ds_pins.h"
#include "bench28f.h"
#include "selftest.h"

using namespace ds;

namespace {

struct Wsm : IntelBench<Wsm28F, Wsm28FSpec> {
    /* RP# (if the part has it) is held high. */
    explicit Wsm(const Wsm28FSpec& spec = p28f001bx_t()) : IntelBench(spec) {
        if (s.rp_line >= 0) {
            d.lines(1u << s.rp_line);
        }
    }
    void program(uint32_t a, uint8_t v) {
        w(a, 0x40);
        w(a, v);
    }
    void erase(uint32_t a) {
        w(a, 0x20);
        w(a, 0xD0);
    }
    uint8_t status() {
        w(0, 0x70);
        return read(0);
    }
    void wait(uint64_t us) {
        d.wait(us);
        c.advance(d.t);
    }
};

struct Qp : IntelBench<QuickPulse28F, QuickPulse28FSpec> {
    explicit Qp(const QuickPulse28FSpec& spec = p28f010()) : IntelBench(spec) {}
    void program_pulse(uint32_t a, uint8_t v) {
        w(a, 0x40);
        w(a, v);
    }
    /* One loop of the program algorithm: the pulse, the program verify
     * command, tWHGL, the read. */
    uint8_t program_loop(uint32_t a, uint8_t v) {
        program_pulse(a, v);
        wait(s.t_whwh1_us);
        w(0, 0xC0);
        wait(s.t_whgl_us);
        return read(a);
    }
    /* One loop of the erase algorithm: the pulse, the erase verify command
     * at the byte, tWHGL, the read. */
    uint8_t erase_loop(uint32_t a) {
        w(0, 0x20);
        w(0, 0x20);
        wait(s.t_whwh2_us);
        w(a, 0xA0);
        wait(s.t_whgl_us);
        return read(a);
    }
};

const uint16_t kVpph = 12000;

}  // namespace

/* ----------------------------------------------------------- 28F001BX-T */

/* 28F001BX.pdf p.12 Table 2: read with CE# and OE# low. p.13: the status
 * register is 80H after power-up. */
void test_wsm_read_array(void) {
    Wsm b;
    b.c.mem[5] = 0x42;
    TEST_ASSERT_EQUAL_HEX8(0x42, b.read(5));
    TEST_ASSERT_EQUAL_HEX8(0x80, b.status());
    ASSERT_CLEAN(b.c);
}

/* 28F001BX.pdf p.14 Table 3 and p.17: 40H, then PA/PD; status output, SR.7 =
 * 0 until the program ends (p.31 tWHQV1 15 us). */
void test_wsm_program(void) {
    Wsm b;
    b.d.vpp(VPP);
    b.program(0x100, 0x5A);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0) & 0x80);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0));
    b.w(0, 0xFF);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x100));
    TEST_ASSERT_TRUE(b.c.in_read_array_mode());
    ASSERT_CLEAN(b.c);
}

/* 28F001BX.pdf p.15: the status register is latched at the fall of OE# or
 * CE#. OE# or CE# must go high before the next read updates it. */
void test_wsm_status_latch_needs_a_new_read_cycle(void) {
    Wsm b;
    b.d.vpp(VPP);
    b.program(0x100, 0x00);
    b.d.release();
    b.d.ce(true);
    b.d.oe(true);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.d.read() & 0x80);
    b.d.wait(b.s.program_us + 5);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.d.read() & 0x80, "the latch holds the old status");
    b.d.oe(false);
    b.d.oe(true);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.d.read() & 0x80);
    b.d.oe(false);
    b.d.ce(false);
    ASSERT_CLEAN(b.c);
}

/* 28F001BX.pdf p.15: 70H at any time; p.17: it is the one valid command
 * during a program. */
void test_wsm_read_status_during_a_program(void) {
    Wsm b;
    b.d.vpp(VPP);
    b.program(0x10, 0x00);
    TEST_ASSERT_TRUE(b.c.busy());
    TEST_ASSERT_EQUAL_HEX8(0x00, b.status() & 0x80);
    ASSERT_CLEAN(b.c);
}

/* 28F001BX.pdf p.15: one block per erase, BA in the block. p.11 Figure 6. */
void test_wsm_block_erase(void) {
    Wsm b;
    b.fill(0, b.s.size, 0x00);
    b.d.vpp(VPP);
    b.erase(0x1C123);
    TEST_ASSERT_TRUE(b.c.busy());
    b.wait(b.s.parameter_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1C000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1CFFF]);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x1BFFF]);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x1D000]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.erases);
    ASSERT_CLEAN(b.c);
}

/* 28F001BX.pdf p.15-16 and p.21 Figure 10: B0H; poll until SR.7 and SR.6
 * are 1; FFH and read another block; 70H; D0H resumes and clears SR.6. */
void test_wsm_erase_suspend_and_resume(void) {
    Wsm b;
    b.fill(0, b.s.size, 0x00);
    b.d.vpp(VPP);
    b.erase(0x00000);
    b.wait(1000);
    b.w(0, 0xB0);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.read(0) & 0xC0, "not yet suspended");
    b.wait(b.s.suspend_us);
    TEST_ASSERT_EQUAL_HEX8(0xC0, b.read(0) & 0xC0);
    TEST_ASSERT_TRUE(b.c.erase_suspended());
    b.w(0, 0xFF);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x1C000));
    TEST_ASSERT_EQUAL_HEX8(0xC0, b.status() & 0xC0);
    b.w(0, 0xD0);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0) & 0xC0);
    b.wait(b.s.main_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x00000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1BFFF]);
    ASSERT_CLEAN(b.c);
}

/* 28F001BX.pdf p.15: 50H resets SR.5, SR.4 and SR.3. */
void test_wsm_clear_status(void) {
    Wsm b;
    b.program(0x10, 0x00);
    TEST_ASSERT_EQUAL_HEX8(0x88, b.read(0));
    b.w(0, 0x50);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0));
    ASSERT_CLEAN(b.c);
}

/* 28F001BX.pdf p.17: a program with VPP at VPPL sets SR.3. p.22: with SR.3
 * set the next program sets SR.4 and does nothing, until 50H. */
void test_wsm_vpp_low_sets_sr3(void) {
    Wsm b;
    b.d.vpp(LOGIC_LOW);
    b.program(0x10, 0x00);
    TEST_ASSERT_EQUAL_HEX8(0x88, b.read(0));
    b.d.vpp(VPP);
    b.program(0x10, 0x00);
    TEST_ASSERT_EQUAL_HEX8(0x98, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x10]);
    b.w(0, 0x50);
    b.program(0x10, 0x00);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x10]);
    ASSERT_CLEAN(b.c);
}

/* 28F001BX.pdf p.17: VPP drops to VPPL during the program: the WSM stops,
 * and SR.3 (Table 4: "Operation Abort") is 1. */
void test_wsm_vpp_drop_aborts_the_program(void) {
    Wsm b;
    b.d.vpp(VPP);
    b.program(0x10, 0x00);
    b.d.vpp(LOGIC_LOW);
    TEST_ASSERT_FALSE(b.c.busy());
    TEST_ASSERT_EQUAL_HEX8(0x88, b.read(0));
    ASSERT_CLEAN(b.c);
}

/* 28F001BX.pdf p.17: "The internal WSM verify only detects errors for 1s
 * that do not successfully program to 0s". A 0 that the data asks to be 1
 * stays 0, and SR.4 stays 0. */
void test_wsm_zero_to_one_is_not_an_error(void) {
    Wsm b;
    b.d.vpp(VPP);
    b.c.mem[0x10] = 0x0F;
    b.program(0x10, 0xF0);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x10]);
    ASSERT_CLEAN(b.c);
}

/* 28F001BX.pdf p.18: a boot block program or erase with RP# at VIH sets the
 * program or erase status bit. */
void test_wsm_boot_block_is_locked(void) {
    Wsm b;
    b.d.vpp(VPP);
    b.c.mem[0x1E000] = 0x00;
    b.program(0x1E001, 0x00);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0x90, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1E001]);
    b.w(0, 0x50);
    b.erase(0x1E000);
    b.wait(b.s.boot_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xA0, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x1E000]);
    ASSERT_CLEAN(b.c);
}

/* 28F001BX.pdf p.12 note 8 and p.18: OE# at VHH from before the setup
 * until after the confirm unlocks the boot block. */
void test_wsm_boot_block_with_oe_at_vhh(void) {
    Wsm b;
    b.d.vpp(VPP);
    b.d.oe_hv(VPE);
    b.program(0x1E000, 0x12);
    b.d.oe_hv(LOGIC_LOW);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0x12, b.c.mem[0x1E000]);
    ASSERT_CLEAN(b.c);
}

/* On a shield with one rail (the socket sets Chip::one_rail), a boot block
 * program with OE# not at VHH (VPE) breaks the HARDWARE rule boot_block_rail. */
void test_wsm_rule_boot_block_rail(void) {
    Wsm b;
    b.c.one_rail = true;
    b.d.vpp(VPP);
    b.program(0x1E000, 0x12);
    ASSERT_ONLY_RULE(b.c, "boot_block_rail", "28F001BX.pdf p.18, p.26");
    TEST_ASSERT_EQUAL_UINT32(1, (uint32_t)b.c.count(ds::HARDWARE));
}

/* 28F001BX.pdf p.13-14: 90H, 89H at 00000H and 94H at 00001H; it works with
 * VPP at VPPL. */
void test_wsm_identifier_command(void) {
    Wsm b;
    b.w(0, 0x90);
    TEST_ASSERT_EQUAL_HEX8(0x89, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0x94, b.read(1));
    b.w(0, 0xFF);
    TEST_ASSERT_TRUE(b.c.in_read_array_mode());
    ASSERT_CLEAN(b.c);
}

/* 28F001BX.pdf p.12 Table 2 and p.13 3.5.1: A9 at VID (p.25 11.5-13.0 V). */
void test_wsm_identifier_with_a9_at_vid(void) {
    Wsm b;
    TEST_ASSERT_EQUAL_HEX8(HV_A9 | HV_OE, b.c.high_voltage_pins());
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0x89, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0x94, b.read(1));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* 28F001BX.pdf p.13: RP# low aborts the program and turns off the outputs;
 * after RP# goes high the part is in read array mode with status 80H. */
void test_wsm_deep_power_down(void) {
    Wsm b;
    const uint32_t rp_high = 1u << b.s.rp_line;
    b.d.vpp(VPP);
    b.program(0x10, 0x00);
    b.d.lines(0);
    TEST_ASSERT_TRUE(b.c.deep_power_down());
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.read(0x10), "the outputs are off");
    b.w(0x20, 0x40);
    b.d.lines(rp_high);
    TEST_ASSERT_TRUE(b.c.in_read_array_mode());
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x10]);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.status());
    ASSERT_CLEAN(b.c);
}

/* 28F001BX.pdf p.11 Figure 7 and p.12 note 5: the -B part has the boot block
 * at 00000-01FFF and device code 95H. */
void test_wsm_bottom_boot_map(void) {
    Wsm b(p28f001bx_b());
    b.w(0, 0x90);
    TEST_ASSERT_EQUAL_HEX8(0x95, b.read(1));
    b.w(0, 0xFF);
    b.d.vpp(VPP);
    b.fill(0, b.s.size, 0x00);
    b.erase(0x2000);
    b.wait(b.s.parameter_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x2FFF]);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x3000]);
    b.erase(0x0000);
    b.wait(b.s.boot_erase_us);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xA0, b.read(0), "the boot block is locked");
    ASSERT_CLEAN(b.c);
}

/* --------------------------------------------------------------- 28F010 */

/* 28F010.pdf p.6-8: with VPP at VPPL the part is read only, and command
 * writes have no effect. */
void test_qp_read_only_with_vpp_low(void) {
    Qp b;
    b.c.mem[3] = 0x77;
    b.program_pulse(3, 0x00);
    TEST_ASSERT_EQUAL_HEX8(0x77, b.read(3));
    b.w(0, 0x90);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0));
    ASSERT_CLEAN(b.c);
}

/* 28F010.pdf p.11 Figure 5: 40H, PA/PD, 10 us, C0H, 6 us, read, then 00H. */
void test_qp_quick_pulse_programming(void) {
    Qp b;
    b.d.vpp(VPP);
    b.program_pulse(0x100, 0x5A);
    b.wait(b.s.t_whwh1_us);
    b.w(0, 0xC0);
    b.wait(b.s.t_whgl_us);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x5A, b.read(0x3FF), "p.10: no new address is latched");
    b.w(0, 0x00);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x100));
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    ASSERT_CLEAN(b.c);
}

/* 28F010.pdf p.12 Figure 6: every byte 00H, 20H 20H, 10 ms, A0H at the
 * byte, 6 us, read FFH, then 00H. */
void test_qp_quick_erase(void) {
    Qp b;
    b.fill(0, b.s.size, 0x00);
    b.d.vpp(VPP);
    b.w(0, 0x20);
    b.w(0, 0x20);
    b.wait(10000);
    b.w(0x123, 0xA0);
    b.wait(b.s.t_whgl_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0));
    b.w(0, 0x00);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1FFFF]);
    ASSERT_CLEAN(b.c);
}

/* 28F010.pdf p.10: a setup command and two FFH writes abort the operation,
 * and the memory does not change. */
void test_qp_reset_aborts_the_setup(void) {
    Qp b;
    b.c.mem[5] = 0x00;
    b.d.vpp(VPP);
    b.w(5, 0x40);
    b.w(5, 0xFF);
    b.w(5, 0xFF);
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    b.w(0, 0x20);
    b.w(0, 0xFF);
    b.w(0, 0xFF);
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    b.w(0, 0x00);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(5));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[6]);
    ASSERT_CLEAN(b.c);
}

/* 28F010.pdf p.8-9: 90H with VPP at VPPH; 89H at 0000H, B4H at 0001H. */
void test_qp_identifier_command(void) {
    Qp b;
    b.d.vpp(VPP);
    b.w(0, 0x90);
    TEST_ASSERT_EQUAL_HEX8(0x89, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0xB4, b.read(1));
    b.w(0, 0x00);
    ASSERT_CLEAN(b.c);
}

/* 28F010.pdf p.7 Table 2 and p.8: A9 at VID (p.15 11.5-13.0 V). */
void test_qp_identifier_with_a9_at_vid(void) {
    Qp b;
    TEST_ASSERT_EQUAL_HEX8(HV_A9, b.c.high_voltage_pins());
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0x89, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0xB4, b.read(1));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------------------ negative tests */

/* FFH during the program (28F001BX.pdf p.14, p.17). */
void test_wsm_rule_command_while_busy(void) {
    Wsm b;
    b.d.vpp(VPP);
    b.program(0x10, 0x00);
    b.w(0, 0xFF);
    ASSERT_ONLY_RULE(b.c, "command_while_busy", "28F001BX.pdf p.14-17");
    TEST_ASSERT_FALSE_MESSAGE(b.c.in_read_array_mode(), "FFH is not recognized");
}

/* 40H in erase suspend (28F001BX.pdf p.16). */
void test_wsm_rule_command_in_suspend(void) {
    Wsm b;
    b.d.vpp(VPP);
    b.erase(0);
    b.w(0, 0xB0);
    b.wait(b.s.suspend_us);
    b.w(0x1C000, 0x40);
    ASSERT_ONLY_RULE(b.c, "command_in_suspend", "28F001BX.pdf p.16");
}

/* 20H, then FFH (28F001BX.pdf p.17): SR.5 and SR.4 are 1. */
void test_wsm_rule_command_sequence(void) {
    Wsm b;
    b.d.vpp(VPP);
    b.w(0, 0x20);
    b.w(0, 0xFF);
    ASSERT_ONLY_RULE(b.c, "command_sequence", "28F001BX.pdf p.17");
    TEST_ASSERT_EQUAL_HEX8(0xB0, b.read(0));
}

void test_wsm_rule_reserved_command(void) {
    Wsm b;
    b.w(0, 0x10);
    ASSERT_ONLY_RULE(b.c, "reserved_command", "28F001BX.pdf p.14 Table 3");
}

/* VPP at VPE: not VPPH (28F001BX.pdf p.17, p.26). */
void test_wsm_rule_vpp_level(void) {
    Wsm b;
    b.d.vpp(VPE);
    b.program(0x10, 0x00);
    ASSERT_ONLY_RULE(b.c, "vpp_level", "28F001BX.pdf p.17, p.26");
}

/* A9 at VPP, not VID (VPE), for the identifier (28F001BX.pdf p.25). */
void test_wsm_rule_vh_level_a9(void) {
    Wsm b;
    b.d.a9(VPP);
    b.read(0);
    ASSERT_ONLY_RULE(b.c, "vh_level", "28F001BX.pdf p.25");
}

/* OE# at VPP, not VHH (VPE), for the boot block (28F001BX.pdf p.18, p.26). */
void test_wsm_rule_vh_level_oe(void) {
    Wsm b;
    b.d.vpp(VPP);
    b.d.oe_hv(VPP);
    b.program(0x1E000, 0x12);
    ASSERT_ONLY_RULE(b.c, "vh_level", "28F001BX.pdf p.18, p.26");
}

/* A9 at VID with A1 high (28F001BX.pdf p.12 Table 2 note 4). */
void test_wsm_rule_hw_id_address(void) {
    Wsm b;
    b.d.a9(VPE);
    b.read(2);
    ASSERT_ONLY_RULE(b.c, "hw_id_address", "28F001BX.pdf p.12 Table 2");
}

/* 00H in place of C0H after the program (28F010.pdf p.11 Figure 5). */
void test_qp_rule_operation_end(void) {
    Qp b;
    b.d.vpp(VPP);
    b.program_pulse(0x10, 0x00);
    b.wait(b.s.t_whwh1_us);
    b.w(0, 0x00);
    ASSERT_ONLY_RULE(b.c, "operation_end", "28F010.pdf p.11 Figure 5");
}

/* C0H 2 us after the data write (28F010.pdf p.23). */
void test_qp_rule_t_whwh1(void) {
    Qp b;
    b.d.vpp(VPP);
    b.program_pulse(0x10, 0x00);
    b.w(0, 0xC0);
    ASSERT_ONLY_RULE(b.c, "t_whwh1", "28F010.pdf p.23");
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x10]);
}

/* A verify read 2 us after C0H (28F010.pdf p.23). */
void test_qp_rule_t_whgl(void) {
    Qp b;
    b.d.vpp(VPP);
    b.program_pulse(0x10, 0x00);
    b.wait(b.s.t_whwh1_us);
    b.w(0, 0xC0);
    b.read(0);
    ASSERT_ONLY_RULE(b.c, "t_whgl", "28F010.pdf p.23");
}

/* A read before the verify command (28F010.pdf p.11 Figure 5). */
void test_qp_rule_read_during_operation(void) {
    Qp b;
    b.d.vpp(VPP);
    b.program_pulse(0x10, 0x00);
    b.read(0x10);
    ASSERT_ONLY_RULE(b.c, "read_during_operation", "28F010.pdf p.11 Figure 5");
}

/* An erase of bytes that are not 00H (28F010.pdf p.10, p.12 Figure 6). */
void test_qp_rule_erase_not_zeroed(void) {
    Qp b;
    b.d.vpp(VPP);
    b.w(0, 0x20);
    b.w(0, 0x20);
    ASSERT_ONLY_RULE(b.c, "erase_not_zeroed", "28F010.pdf p.10");
}

/* 20H, then D0H (28F010.pdf p.8 Table 3). */
void test_qp_rule_erase_setup(void) {
    Qp b;
    b.d.vpp(VPP);
    b.w(0, 0x20);
    b.w(0, 0xD0);
    ASSERT_ONLY_RULE(b.c, "erase_setup", "28F010.pdf p.8 Table 3");
}

/* A0H 100 us after the erase command (28F010.pdf p.23). */
void test_qp_rule_t_whwh2(void) {
    Qp b;
    b.fill(0, b.s.size, 0x00);
    b.d.vpp(VPP);
    b.w(0, 0x20);
    b.w(0, 0x20);
    b.wait(100);
    b.w(0, 0xA0);
    ASSERT_ONLY_RULE(b.c, "t_whwh2", "28F010.pdf p.23");
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0]);
}

void test_qp_rule_reserved_command(void) {
    Qp b;
    b.d.vpp(VPP);
    b.w(0, 0x50);
    ASSERT_ONLY_RULE(b.c, "reserved_command", "28F010.pdf p.8 Table 3");
}

/* A9 at VPP, not VID (VPE), for the identifier (28F010.pdf p.15). */
void test_qp_rule_vh_level(void) {
    Qp b;
    b.d.a9(VPP);
    b.read(0);
    ASSERT_ONLY_RULE(b.c, "vh_level", "28F010.pdf p.15");
}

/* A command write with VPP at VPE: the bus operations table gives a write
 * with VPP at VPPH (VPP) only (28F010.pdf p.7 Table 2). */
void test_qp_rule_vpp_level(void) {
    Qp b;
    b.d.vpp(VPE);
    b.w(0, 0x40);
    ASSERT_ONLY_RULE(b.c, "vpp_level", "28F010.pdf p.7 Table 2");
}

/* A9 at VID with A4 high (28F010.pdf p.7 Table 2 note 2). */
void test_qp_rule_hw_id_address(void) {
    Qp b;
    b.d.a9(VPE);
    b.read(0x10);
    ASSERT_ONLY_RULE(b.c, "hw_id_address", "28F010.pdf p.7 Table 2");
}

/* ------------------------------------------------ 28F010-kind parts */

/* The reference of a 28F010-kind part, as its datasheet draws it: the
 * identifier command (90H), the program algorithm on one byte, the 00H
 * program of every byte, and the erase algorithm. */
static void qp_reference(const QuickPulse28FSpec& spec) {
    Qp b(spec);
    b.d.vpp(VPP);
    b.wait(spec.t_vpel_us);
    b.w(0, spec.id_command ? spec.id_command : 0x90);
    TEST_ASSERT_EQUAL_HEX8(spec.manufacturer_id, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(spec.device_id, b.read(1));
    b.w(0, 0x00);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.program_loop(0x100, 0x5A));
    b.fill(0, spec.size, 0x00); /* the 00H program of every byte */
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.erase_loop(0));
    b.w(0, 0x00);
    b.d.vpp(LOGIC_LOW);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(spec.size - 1));
    ASSERT_CLEAN(b.c);
    /* The bus operations table of the part: a write needs VPP at VPPH. */
    Qp v(spec);
    v.d.vpp(VPE);
    v.w(0, 0x90);
    TEST_ASSERT_TRUE_MESSAGE(v.c.has("vpp_level"), ds::all_text(v.c).c_str());
    TEST_ASSERT_TRUE_MESSAGE(v.c.text_of("vpp_level").find(spec.cite_vpp_level) != std::string::npos,
                             v.c.text_of("vpp_level").c_str());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, (uint32_t)v.c.violations.size(), ds::all_text(v.c).c_str());
}

void test_qp_28f020_algorithms(void) { qp_reference(p28f020()); }
void test_qp_28f256a_algorithms(void) { qp_reference(p28f256a()); }
void test_qp_28f512_algorithms(void) { qp_reference(p28f512()); }
void test_qp_am28f010_algorithms(void) { qp_reference(am28f010()); }
void test_qp_am28f020_algorithms(void) { qp_reference(am28f020()); }
void test_qp_am28f256_algorithms(void) { qp_reference(am28f256()); }
void test_qp_am28f512_algorithms(void) { qp_reference(am28f512()); }
void test_qp_is28f010_algorithms(void) { qp_reference(is28f010()); }
void test_qp_tms28f010a_algorithms(void) { qp_reference(tms28f010a()); }
void test_qp_mbm28f010_algorithms(void) { qp_reference(mbm28f010()); }
void test_qp_m28f101_algorithms(void) { qp_reference(m28f101()); }
void test_qp_m28f201_algorithms(void) { qp_reference(m28f201()); }
void test_qp_hn28f101_algorithms(void) { qp_reference(hn28f101()); }

/* Memory_Datasheets/37/M5M28F101AFP.pdf p.9 and p.2: the same algorithms. After power-up the
 * part runs no erase until a byte is programmed. */
void test_qp_m5m28f101a_algorithms(void) { qp_reference(m5m28f101a()); }

/* Memory_Datasheets/48/CAT28F010.pdf p.12 Figure 7 and p.10 Figure 5: the same algorithms. */
void test_qp_cat28f010_algorithms(void) { qp_reference(cat28f010()); }

/* Memory_Datasheets/48/CAT28F020.pdf p.12 Figure 7 and p.10 Figure 5: the same algorithms. */
void test_qp_cat28f020_algorithms(void) { qp_reference(cat28f020()); }

/* Memory_Datasheets/48/CAT28F512.pdf p.12 Figure 7 and p.10 Figure 5: the same algorithms. */
void test_qp_cat28f512_algorithms(void) { qp_reference(cat28f512()); }

/* Memory_Datasheets/48/IS28F020.pdf p.7 Figure 1 and p.8 Figure 2: the same algorithms. */
void test_qp_is28f020_algorithms(void) { qp_reference(is28f020()); }

/* Memory_Datasheets/48/TMS28F010B.pdf p.10 Figure 1 and p.11 Figure 2: the same algorithms. */
void test_qp_tms28f010b_algorithms(void) { qp_reference(tms28f010b()); }

/* Memory_Datasheets/48/TMS28F020.pdf p.10 Figure 2 and p.9 Figure 1: the same algorithms. */
void test_qp_tms28f020_algorithms(void) { qp_reference(tms28f020()); }

/* Memory_Datasheets/48/M28F256.pdf p.16 Figure 12 and Figure 13: the same algorithms. */
void test_qp_m28f256_algorithms(void) { qp_reference(m28f256()); }

/* Memory_Datasheets/48/M28F512.pdf p.16 Figure 12 and Figure 13: the same algorithms. */
void test_qp_m28f512_algorithms(void) { qp_reference(m28f512()); }

/* Memory_Datasheets/48/M28F256-INTEL.pdf p.6 Table 3, p.9 Figure 5 and p.10 Figure 6: the
 * identifier command is 80H, the program pulse is 95 us or more, the first erase pulse is
 * 10 ms. */
void test_qp_m28f256_intel_algorithms(void) { qp_reference(m28f256_intel()); }

/* 28F010.pdf p.11 Figure 5: up to 25 pulses on one byte. */
void test_qp_25_program_pulses(void) {
    Qp b;
    b.d.vpp(VPP);
    for (int i = 0; i < 25; i++) {
        b.program_loop(0x10, 0x00);
    }
    b.program_loop(0x11, 0x00); /* the count starts again at the next byte */
    ASSERT_CLEAN(b.c);
}

/* 28F010.pdf p.12 Figure 6: up to 1000 erase pulses. The test gives the
 * bytes 00H again before each pulse, as a part that does not erase. */
static void erase_pulses(Qp& b, int n) {
    for (int i = 0; i < n; i++) {
        b.fill(0, b.s.size, 0x00);
        b.erase_loop(0);
    }
}

void test_qp_1000_erase_pulses(void) {
    Qp b;
    b.d.vpp(VPP);
    erase_pulses(b, 1000);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/M28F256.pdf p.16 Figure 12: the erase loop ends at a LIMIT with no
 * value. More pulses than the 28F010 limit break no rule. */
void test_qp_m28f256_erase_has_no_pulse_limit(void) {
    Qp b(m28f256());
    b.d.vpp(VPP);
    erase_pulses(b, 1001);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/M28F256-INTEL.pdf p.10 Figure 6: PLSCNT = 80 ends the erase with an
 * error. */
void test_qp_m28f256_intel_80_erase_pulses(void) {
    Qp b(m28f256_intel());
    b.d.vpp(VPP);
    erase_pulses(b, 80);
    ASSERT_CLEAN(b.c);
}

void test_qp_m28f256_intel_rule_erase_pulses(void) {
    Qp b(m28f256_intel());
    b.d.vpp(VPP);
    erase_pulses(b, 81);
    ASSERT_ONLY_RULE(b.c, "erase_pulses", "M28F256-INTEL.pdf p.10 Figure 6");
}

/* Memory_Datasheets/48/M28F256-INTEL.pdf p.6 Table 3: the identifier command is 80H. Table 3
 * has no 90H. */
void test_qp_m28f256_intel_rule_90h_is_reserved(void) {
    Qp b(m28f256_intel());
    b.d.vpp(VPP);
    b.w(0, 0x90);
    ASSERT_ONLY_RULE(b.c, "reserved_command", "M28F256-INTEL.pdf p.6 Table 3");
}

/* Memory_Datasheets/48/TMS28F010B.pdf p.16 tsu(VPPEL) 1 us: /E low right after VPP reaches
 * VPPH. */
void test_qp_tms28f010b_ce_low_right_after_vpp(void) {
    Qp b(tms28f010b());
    b.d.vpp(VPP);
    b.w(0, 0x00);
    ASSERT_ONLY_RULE(b.c, "tVPEL", "TMS28F010B.pdf p.16");
}

/* Memory_Datasheets/37/MBM28F010.pdf p.19: X = 3000. */
void test_qp_mbm28f010_3000_erase_pulses(void) {
    Qp b(mbm28f010());
    b.d.vpp(VPP);
    erase_pulses(b, 3000);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/35/AM28F010.pdf p.10 Table 3: 80H or 90H for the identifier; 00H or FFH to
 * read. */
void test_qp_am28f010_identifier_with_80h(void) {
    Qp b(am28f010());
    b.d.vpp(VPP);
    b.w(0, 0x80);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0xA7, b.read(1));
    b.w(0, 0xFF);
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/35/AM28F010.pdf p.19: one FFH resets after 20H; after 40H the first FFH is
 * program data and the second resets. */
void test_qp_am28f010_reset(void) {
    Qp b(am28f010());
    b.d.vpp(VPP);
    b.w(0, 0x20);
    b.w(0, 0xFF);
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    b.c.mem[5] = 0x00;
    b.w(5, 0x40);
    b.w(5, 0xFF);
    TEST_ASSERT_FALSE(b.c.in_read_mode());
    b.w(5, 0xFF);
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(5));
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/35/AM28F010.pdf p.9: the identifier with A9 at VID and VPP at VCC. */
void test_qp_am28f010_identifier_with_a9_at_vid(void) {
    Qp b(am28f010());
    b.d.vpp(LOGIC_HIGH);
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0xA7, b.read(1));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/37/M28F201.pdf p.4: 80H or 90H for the identifier. */
void test_qp_m28f201_identifier_with_80h(void) {
    Qp b(m28f201());
    b.d.vpp(VPP);
    b.w(0, 0x80);
    TEST_ASSERT_EQUAL_HEX8(0x20, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0xF4, b.read(1));
    b.w(0, 0x00);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/37/M5M28F101AFP.pdf p.3: 80H gives 1CH and D9H, 90H gives the common code
 * 1CH and D0H; A9 at VID with VPP at 5 V gives D0H (p.4). */
void test_qp_m5m28f101a_identifiers(void) {
    Qp b(m5m28f101a());
    b.d.vpp(VPP);
    b.w(0, 0x80);
    TEST_ASSERT_EQUAL_HEX8(0x1C, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0xD9, b.read(1));
    b.w(0, 0x90);
    TEST_ASSERT_EQUAL_HEX8(0xD0, b.read(1));
    b.w(0, 0x00);
    b.d.vpp(LOGIC_HIGH);
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0xD0, b.read(1));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/37/M5M28F101AFP.pdf p.3, p.10: 10H or 50H, then the byte; data polling gives
 * the inverse of the data until the end (p.6 tDAP), then the data. */
void test_qp_m5m28f101a_auto_program(void) {
    Qp b(m5m28f101a());
    b.d.vpp(VPP);
    b.w(0x20, 0x10);
    b.w(0x20, 0x5A);
    TEST_ASSERT_EQUAL_HEX8(0xA5, b.read(0x20));
    b.wait(b.s.auto_program_us);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x20));
    b.w(0x21, 0x50);
    b.w(0x21, 0x3C);
    b.wait(b.s.auto_program_us);
    TEST_ASSERT_EQUAL_HEX8(0x3C, b.read(0x21));
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/37/M5M28F101AFP.pdf p.3, p.10: 30H, 30H; D7 is 0 until the end, then FFH. */
void test_qp_m5m28f101a_auto_erase(void) {
    Qp b(m5m28f101a());
    b.d.vpp(VPP);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.program_loop(0x40, 0x00)); /* p.2: a program enables the erase */
    b.w(0, 0x00);
    b.w(0, 0x30);
    b.w(0, 0x30);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x40) & 0x80);
    b.wait(b.s.auto_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x40));
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/37/M5M28F101AFP.pdf p.2: after power-up an erase does nothing; an erase
 * verify that reads a byte other than FFH enables the next erase. */
void test_qp_m5m28f101a_over_erase_protection(void) {
    Qp b(m5m28f101a());
    b.fill(0, b.s.size, 0x00);
    b.d.vpp(VPP);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.erase_loop(0));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.erase_loop(0));
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/37/HN28F101.pdf p.6, p.13: 30H, 30H; I/O7 is low until the end (p.12: 1 s
 * typical); the part needs no 00H program first. */
void test_qp_hn28f101_auto_erase(void) {
    Qp b(hn28f101());
    b.c.mem[7] = 0x12;
    b.d.vpp(VPP);
    b.w(0, 0x30);
    b.w(0, 0x30);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0) & 0x80);
    b.wait(b.s.auto_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(7));
    ASSERT_CLEAN(b.c);
}

/* -------------------------------------------------------- CAT28F001P */

/* Memory_Datasheets/37/CAT28F001P.pdf p.7: 10H is also Program Setup; the identifier is 31H, 94H. */
void test_wsm_cat28f001p_program_with_10h(void) {
    Wsm b(cat28f001p_t());
    b.d.vpp(VPP);
    b.w(0x100, 0x10);
    b.w(0x100, 0x5A);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0));
    b.w(0, 0x90);
    TEST_ASSERT_EQUAL_HEX8(0x31, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0x94, b.read(1));
    b.w(0, 0xFF);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x100));
    ASSERT_CLEAN(b.c);
}

/* The CAT28F001P document does not say that other codes are reserved (p.7):
 * the model ignores the write and makes no rule. */
void test_wsm_cat28f001p_code_not_in_the_table(void) {
    Wsm b(cat28f001p_b());
    b.d.vpp(VPP);
    b.w(0, 0x33);
    b.w(0, 0x90);
    TEST_ASSERT_EQUAL_HEX8(0x95, b.read(1));
    b.w(0, 0xFF);
    ASSERT_CLEAN(b.c);
}

/* ----------------------------------------- negative tests, more rules */

/* A 26th pulse on one byte (28F010.pdf p.11 Figure 5). */
void test_qp_rule_program_pulses(void) {
    Qp b;
    b.d.vpp(VPP);
    for (int i = 0; i < 26; i++) {
        b.program_loop(0x10, 0x00);
    }
    ASSERT_ONLY_RULE(b.c, "program_pulses", "28F010.pdf p.11 Figure 5");
}

/* A 1001st erase pulse (28F010.pdf p.12 Figure 6). */
void test_qp_rule_erase_pulses(void) {
    Qp b;
    b.d.vpp(VPP);
    erase_pulses(b, 1001);
    ASSERT_ONLY_RULE(b.c, "erase_pulses", "28F010.pdf p.10, p.12 Figure 6");
}

/* A9 identifier with VPP at VPPH (Memory_Datasheets/35/AM28F010.pdf p.9: VPP at most VCC + 2 V). */
void test_qp_rule_id_vpp(void) {
    Qp b(am28f010());
    b.d.vpp(VPP);
    b.d.a9(VPE);
    b.read(0);
    ASSERT_ONLY_RULE(b.c, "id_vpp", "Memory_Datasheets/35/AM28F010.pdf p.9");
}

/* VPP up with /E low (Memory_Datasheets/37/TMS28F010A.pdf p.16 tEHVP). */
void test_qp_rule_vpp_switch(void) {
    Qp b(tms28f010a());
    b.d.ce(true);
    b.d.vpp(VPP);
    ASSERT_ONLY_RULE(b.c, "vpp_switch", "Memory_Datasheets/37/TMS28F010A.pdf p.16");
}

/* VPP down with /OE low (Memory_Datasheets/37/HN28F101.pdf p.12 note 1: also the fall). */
void test_qp_hn28f101_rule_vpp_switch_down(void) {
    Qp b(hn28f101());
    b.d.vpp(VPP);
    b.d.oe(true);
    b.d.vpp(LOGIC_HIGH);
    ASSERT_ONLY_RULE(b.c, "vpp_switch", "Memory_Datasheets/37/HN28F101.pdf p.12");
}

/* An erase of 12 ms (Memory_Datasheets/37/HN28F101.pdf p.11 tET 9-11 ms). */
void test_qp_rule_t_whwh2_max(void) {
    Qp b(hn28f101());
    b.fill(0, b.s.size, 0x00);
    b.d.vpp(VPP);
    b.w(0, 0x20);
    b.w(0, 0x20);
    b.wait(12000);
    b.w(0, 0xA0);
    ASSERT_ONLY_RULE(b.c, "t_whwh2_max", "Memory_Datasheets/37/HN28F101.pdf p.11");
}

/* C0H 2 us into the program: the part ignores it (Memory_Datasheets/37/M5M28F101AFP.pdf p.2). */
void test_qp_rule_write_while_busy(void) {
    Qp b(m5m28f101a());
    b.d.vpp(VPP);
    b.program_pulse(0x10, 0x00);
    b.w(0, 0xC0);
    ASSERT_ONLY_RULE(b.c, "write_while_busy", "Memory_Datasheets/37/M5M28F101AFP.pdf p.2");
}

/* A write during the auto program (Memory_Datasheets/37/M5M28F101AFP.pdf p.2). */
void test_qp_rule_write_while_busy_auto(void) {
    Qp b(m5m28f101a());
    b.d.vpp(VPP);
    b.w(0x10, 0x10);
    b.w(0x10, 0x00);
    b.w(0, 0x00);
    ASSERT_ONLY_RULE(b.c, "write_while_busy", "Memory_Datasheets/37/M5M28F101AFP.pdf p.2");
}

/* 30H, then 20H (Memory_Datasheets/37/HN28F101.pdf p.6). */
void test_qp_rule_auto_erase_setup(void) {
    Qp b(hn28f101());
    b.d.vpp(VPP);
    b.w(0, 0x30);
    b.w(0, 0x20);
    ASSERT_ONLY_RULE(b.c, "erase_setup", "Memory_Datasheets/37/HN28F101.pdf p.6");
}

/* ------------------------------------------------------------- MX26C2000B */

#define MX2_PAGE "Memory_Datasheets/25/MX26C2000B.pdf"
const uint16_t kMxVpph = 12750; /* p.10 VPP1 12.5-13.0 V */

/* p.3, p.7, p.8: 90H (p.3), the program algorithm on one byte, and the erase
 * with no 00H program first, whose verify starts at 0000H. */
void test_qp_mx26c2000b_algorithms(void) {
    Qp b(mx26c2000b());
    b.d.vpp(VPP);
    b.wait(2);
    b.w(0, 0x90);
    TEST_ASSERT_EQUAL_HEX8(0xC2, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0xC3, b.read(1));
    b.w(0, 0x00);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.program_loop(0x100, 0x5A));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.erase_loop(0));
    b.w(0, 0x00);
    b.d.vpp(LOGIC_HIGH);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x100));
    ASSERT_CLEAN(b.c);
}

/* p.8: after a failed byte the next pulse, then the verify again at that
 * byte. */
void test_qp_mx26c2000b_erase_verify_resumes(void) {
    Qp b(mx26c2000b());
    b.d.vpp(VPP);
    b.wait(2);
    b.fill(0, b.s.size, 0x00);
    b.w(0, 0x20);
    b.w(0, 0x20);
    b.wait(b.s.t_whwh2_us);
    b.w(0x10, 0xA0);
    b.wait(b.s.t_whgl_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x10));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.erase_loop(0x11));
    ASSERT_CLEAN(b.c);
}

/* p.3, p.6, p.8: at most 30 erase pulses. */
void test_qp_mx26c2000b_31_erase_pulses(void) {
    Qp b(mx26c2000b());
    b.d.vpp(VPP);
    b.wait(2);
    for (int i = 0; i < 30; i++) {
        b.erase_loop(0);
    }
    TEST_ASSERT_FALSE(b.c.has("erase_pulses"));
    b.erase_loop(0);
    ASSERT_ONLY_RULE(b.c, "erase_pulses", MX2_PAGE " p.3, p.6, p.8");
}

/* p.4, p.5: the command register is active only with VPP at VPPH. VPE is
 * above VPPL and is not VPPH. */
void test_qp_mx26c2000b_write_with_vpp_at_vpe(void) {
    Qp b(mx26c2000b());
    b.d.vpp(VPE);
    b.wait(2);
    b.program_loop(0x100, 0x00);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x100]);
    ASSERT_ONLY_RULE(b.c, "vpp_level", MX2_PAGE " p.4, p.5");
}

/* p.12 tVPEL 1 us. */
void test_qp_mx26c2000b_ce_low_right_after_vpp(void) {
    Qp b(mx26c2000b());
    b.d.vpp(VPP);
    b.w(0, 0x00);
    ASSERT_ONLY_RULE(b.c, "tVPEL", MX2_PAGE " p.12");
}

/* p.11, p.12 tVCS 50 us. */
void test_qp_mx26c2000b_ce_low_right_after_vcc(void) {
    Qp b(mx26c2000b());
    b.d.vcc(LOGIC_LOW);
    b.d.vcc(LOGIC_HIGH);
    b.wait(10);
    b.read(0);
    ASSERT_ONLY_RULE(b.c, "tVCS", MX2_PAGE " p.12");
}

/* p.5: the identifier with A9 at VID is a READ-ONLY row (VPP = VPPL). */
void test_qp_mx26c2000b_identifier_with_vpp_high(void) {
    Qp b(mx26c2000b());
    b.d.vpp(VPP);
    b.d.a9(VPE);
    b.wait(2);
    TEST_ASSERT_EQUAL_HEX8(0xC3, b.read(1));
    ASSERT_ONLY_RULE(b.c, "id_vpp", MX2_PAGE " p.5, p.11");
}

void test_qp_mx26c2000b_identifier_with_a9_at_vid(void) {
    Qp b(mx26c2000b());
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0xC2, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0xC3, b.read(1));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------------------- truth tables */

/* AUX is RP# (the bus line of the RP pin of the pinout). */
void wsm_truth_table(const Wsm28FSpec& spec, uint8_t mfr, uint8_t dev) {
    TruthAdapter a = flash_truth<Wsm28F>(spec, mfr, dev);
    a.aux_line = spec.rp_line;
    a.idle.aux = T::H; /* RP# at VIH */
    check_truth_table(spec.truth, a);
}

/* 28F001BX.pdf p.12 Table 2: 89H, 94H (-T). */
void test_28f001bx_t_truth_table(void) {
    wsm_truth_table(p28f001bx_t(), 0x89, 0x94);
}

/* 28F001BX.pdf p.12 Table 2: 89H, 95H (-B). */
void test_28f001bx_b_truth_table(void) {
    wsm_truth_table(p28f001bx_b(), 0x89, 0x95);
}

/* CAT28F001P.pdf p.7 Function Table: 31H, 94H (28F001T). */
void test_cat28f001p_t_truth_table(void) {
    wsm_truth_table(cat28f001p_t(), 0x31, 0x94);
}

/* CAT28F001P.pdf p.7 Function Table: 31H, 95H (28F001B). */
void test_cat28f001p_b_truth_table(void) {
    wsm_truth_table(cat28f001p_b(), 0x31, 0x95);
}

void qp_truth_table(const QuickPulse28FSpec& spec, uint8_t mfr, uint8_t dev) {
    check_truth_table(spec.truth, flash_truth<QuickPulse28F>(spec, mfr, dev));
}

/* 28F010.pdf p.7 Table 2: 89H, B4H. */
void test_28f010_truth_table(void) {
    qp_truth_table(p28f010(), 0x89, 0xB4);
}

/* 28F020.pdf p.6 Table 2: 89H, BDH. */
void test_28f020_truth_table(void) {
    qp_truth_table(p28f020(), 0x89, 0xBD);
}

/* 28F256A.pdf p.6 Table 2: 89H, B9H. */
void test_28f256a_truth_table(void) {
    qp_truth_table(p28f256a(), 0x89, 0xB9);
}

/* 28F512.pdf p.6 Table 2: 89H, B8H. */
void test_28f512_truth_table(void) {
    qp_truth_table(p28f512(), 0x89, 0xB8);
}

/* AM28F010.pdf p.8 Table 1: 01h, A7h. */
void test_am28f010_truth_table(void) {
    qp_truth_table(am28f010(), 0x01, 0xA7);
}

/* AM28F020.pdf p.8 Table 1: 01h, 2Ah. */
void test_am28f020_truth_table(void) {
    qp_truth_table(am28f020(), 0x01, 0x2A);
}

/* AM28F256.pdf p.8 Table 1: 01h, A1h. */
void test_am28f256_truth_table(void) {
    qp_truth_table(am28f256(), 0x01, 0xA1);
}

/* AM28F512.pdf p.8 Table 1: 01H, 25H. */
void test_am28f512_truth_table(void) {
    qp_truth_table(am28f512(), 0x01, 0x25);
}

/* IS28F010.pdf p.4 Table 1: D5H, B4H. */
void test_is28f010_truth_table(void) {
    qp_truth_table(is28f010(), 0xD5, 0xB4);
}

/* TMS28F010A.pdf p.6 Table 1: 89h, B4h. */
void test_tms28f010a_truth_table(void) {
    qp_truth_table(tms28f010a(), 0x89, 0xB4);
}

/* MBM28F010.pdf p.6 3. (1): #04, #8F. */
void test_mbm28f010_truth_table(void) {
    qp_truth_table(mbm28f010(), 0x04, 0x8F);
}

/* M28F101.pdf p.4 Table 4: 20h, 07h. */
void test_m28f101_truth_table(void) {
    qp_truth_table(m28f101(), 0x20, 0x07);
}

/* M28F201.pdf p.3 Table 4: 20h, F4h. */
void test_m28f201_truth_table(void) {
    qp_truth_table(m28f201(), 0x20, 0xF4);
}

/* HN28F101.pdf p.18 Identifier Code: 07, 19. */
void test_hn28f101_truth_table(void) {
    qp_truth_table(hn28f101(), 0x07, 0x19);
}

/* M5M28F101AFP.pdf p.4 Common Device Identifier Code: 1CH, D0H. */
void test_m5m28f101a_truth_table(void) {
    qp_truth_table(m5m28f101a(), 0x1C, 0xD0);
}

/* MX26C2000B.pdf p.5 Table 1: C2H, C3H. */
/* Memory_Datasheets/48/CAT28F010.pdf p.7 Function Table: 31H, B4H. */
void test_cat28f010_truth_table(void) {
    qp_truth_table(cat28f010(), 0x31, 0xB4);
}

/* Memory_Datasheets/48/CAT28F020.pdf p.7 Function Table: 31H, BDH. */
void test_cat28f020_truth_table(void) {
    qp_truth_table(cat28f020(), 0x31, 0xBD);
}

/* Memory_Datasheets/48/CAT28F512.pdf p.7 Function Table: 31H, B8H. */
void test_cat28f512_truth_table(void) {
    qp_truth_table(cat28f512(), 0x31, 0xB8);
}

/* Memory_Datasheets/48/IS28F020.pdf p.4 Table 1: D5H, B4H. */
void test_is28f020_truth_table(void) {
    qp_truth_table(is28f020(), 0xD5, 0xB4);
}

/* Memory_Datasheets/48/TMS28F010B.pdf p.6 Table 1 and Table 2: 89h, B4h. */
void test_tms28f010b_truth_table(void) {
    qp_truth_table(tms28f010b(), 0x89, 0xB4);
}

/* Memory_Datasheets/48/TMS28F020.pdf p.5 Table 1: 89h, BDh. */
void test_tms28f020_truth_table(void) {
    qp_truth_table(tms28f020(), 0x89, 0xBD);
}

/* Memory_Datasheets/48/M28F256.pdf p.3 Table 3 and Table 4: 20h, A8h. */
void test_m28f256_truth_table(void) {
    qp_truth_table(m28f256(), 0x20, 0xA8);
}

/* Memory_Datasheets/48/M28F512.pdf p.3 Table 3 and Table 4: 20h, 02h. */
void test_m28f512_truth_table(void) {
    qp_truth_table(m28f512(), 0x20, 0x02);
}

/* Memory_Datasheets/48/M28F256-INTEL.pdf p.5 Table 2: 89H, B2H. */
void test_m28f256_intel_truth_table(void) {
    qp_truth_table(m28f256_intel(), 0x89, 0xB2);
}

void test_mx26c2000b_truth_table(void) {
    qp_truth_table(mx26c2000b(), 0xC2, 0xC3);
}

/* AM28F010.pdf p.8 Table 1: the Read row at VPPL has WE# X. With WE# low
 * the part drives the array byte. At VPPH the Read row has WE# at VIH: with
 * WE# low the outputs are off. */
void test_qp_am28f010_read_with_we_low_at_vppl(void) {
    Qp b(am28f010());
    b.c.mem[0x123] = 0x3C;
    b.d.address(0x123);
    b.d.we(true);
    b.d.oe(true);
    b.d.ce(true);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x3C, b.d.read(), "p.8 Table 1: Read at VPPL, WE# X");
    b.d.ce(false);
    b.d.oe(false);
    b.d.vpp(VPP);
    b.d.oe(true);
    b.d.ce(true);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.d.read(), "p.8 Table 1: Read at VPPH needs WE# at VIH");
    b.d.ce(false);
    b.d.oe(false);
    b.d.we(false);
    TEST_ASSERT_EQUAL_UINT32(0, b.c.command_writes);
    ASSERT_CLEAN(b.c);
}

/* MBM28F010.pdf p.6 3. Electronic Signature Mode (1): A1 to A16 are X, A9
 * at 12 V. An identifier read with A1 high gives the code and breaks no
 * rule. */
void test_qp_mbm28f010_identifier_with_a1_high(void) {
    Qp b(mbm28f010());
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x04, b.read(0x0002), "BYTE0 (A0 VIL, A1 VIH)");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x8F, b.read(0x1FFFF & ~0x200u), "BYTE1 (A0 VIH, A1-A16 VIH)");
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* 28F010.pdf p.7 Table 2: the Read row has WE# at VIH, also at VPPL. With
 * WE# low the outputs are off. */
void test_qp_read_needs_we_high(void) {
    Qp b;
    b.c.mem[0x123] = 0x3C;
    b.d.address(0x123);
    b.d.we(true);
    b.d.oe(true);
    b.d.ce(true);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.d.read());
    b.d.ce(false);
    b.d.oe(false);
    b.d.we(false);
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------------------- DIP pinouts */

/* The pinout of each 28F001BX-kind spec: VPP on the VPP pin of the model,
 * and rp_line on the bus line of its RP pin (28F001BX.pdf p.8 Figure 2 and
 * CAT28F001P.pdf p.2: RP# on pin 30). */
void test_wsm_pinouts_agree_with_the_specs(void) {
    const Wsm28FSpec* specs[] = {&p28f001bx_t(), &p28f001bx_b(), &cat28f001p_t(), &cat28f001p_b()};
    for (const Wsm28FSpec* s : specs) {
        assert_pinout_agrees<Wsm28F>(*s);
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(30, pin_with(s->pinout, "RP"), s->part);
        TEST_ASSERT_EQUAL_INT_MESSAGE(line_of(s->pinout, "RP"), s->rp_line, s->part);
    }
}

/* The pinout of each 28F010-kind spec: VPP on the VPP pin of the model, and
 * no RP# pin. M28F201.pdf, M5M28F101AFP.pdf, TMS28F010B.pdf and TMS28F020.pdf have no DIP
 * drawing. */
void test_qp_pinouts_agree_with_the_specs(void) {
    const QuickPulse28FSpec* specs[] = {&p28f010(),  &p28f020(),    &p28f256a(),  &p28f512(),   &am28f010(),
                                        &am28f020(), &am28f256(),   &am28f512(),  &is28f010(),  &tms28f010a(),
                                        &mbm28f010(), &m28f101(),   &hn28f101(),  &mx26c2000b(), &cat28f010(),
                                        &cat28f020(), &cat28f512(), &is28f020(),  &m28f256(),   &m28f512(),
                                        &m28f256_intel()};
    for (const QuickPulse28FSpec* s : specs) {
        assert_pinout_agrees<QuickPulse28F>(*s);
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, pin_with(s->pinout, "RP"), s->part);
    }
    const QuickPulse28FSpec* no_dip[] = {&m28f201(), &m5m28f101a(), &tms28f010b(), &tms28f020()};
    for (const QuickPulse28FSpec* s : no_dip) {
        TEST_ASSERT_NULL_MESSAGE(s->pinout.cite, s->part);
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, s->pinout.pins, s->part);
        TEST_ASSERT_TRUE_MESSAGE(s->pinout.pin.empty(), s->part);
    }
}

void run_intel28f_tests(void) {
    RUN_TEST(test_wsm_read_array);
    RUN_TEST(test_wsm_program);
    RUN_TEST(test_wsm_status_latch_needs_a_new_read_cycle);
    RUN_TEST(test_wsm_read_status_during_a_program);
    RUN_TEST(test_wsm_block_erase);
    RUN_TEST(test_wsm_erase_suspend_and_resume);
    RUN_TEST(test_wsm_clear_status);
    RUN_TEST(test_wsm_vpp_low_sets_sr3);
    RUN_TEST(test_wsm_vpp_drop_aborts_the_program);
    RUN_TEST(test_wsm_zero_to_one_is_not_an_error);
    RUN_TEST(test_wsm_boot_block_is_locked);
    RUN_TEST(test_wsm_boot_block_with_oe_at_vhh);
    RUN_TEST(test_wsm_rule_boot_block_rail);
    RUN_TEST(test_wsm_identifier_command);
    RUN_TEST(test_wsm_identifier_with_a9_at_vid);
    RUN_TEST(test_wsm_deep_power_down);
    RUN_TEST(test_wsm_bottom_boot_map);
    RUN_TEST(test_qp_read_only_with_vpp_low);
    RUN_TEST(test_qp_quick_pulse_programming);
    RUN_TEST(test_qp_quick_erase);
    RUN_TEST(test_qp_reset_aborts_the_setup);
    RUN_TEST(test_qp_identifier_command);
    RUN_TEST(test_qp_identifier_with_a9_at_vid);
    RUN_TEST(test_wsm_rule_command_while_busy);
    RUN_TEST(test_wsm_rule_command_in_suspend);
    RUN_TEST(test_wsm_rule_command_sequence);
    RUN_TEST(test_wsm_rule_reserved_command);
    RUN_TEST(test_wsm_rule_vpp_level);
    RUN_TEST(test_wsm_rule_vh_level_a9);
    RUN_TEST(test_wsm_rule_vh_level_oe);
    RUN_TEST(test_wsm_rule_hw_id_address);
    RUN_TEST(test_qp_rule_operation_end);
    RUN_TEST(test_qp_rule_t_whwh1);
    RUN_TEST(test_qp_rule_t_whgl);
    RUN_TEST(test_qp_rule_read_during_operation);
    RUN_TEST(test_qp_rule_erase_not_zeroed);
    RUN_TEST(test_qp_rule_erase_setup);
    RUN_TEST(test_qp_rule_t_whwh2);
    RUN_TEST(test_qp_rule_reserved_command);
    RUN_TEST(test_qp_rule_vh_level);
    RUN_TEST(test_qp_rule_vpp_level);
    RUN_TEST(test_qp_rule_hw_id_address);
    RUN_TEST(test_qp_28f020_algorithms);
    RUN_TEST(test_qp_28f256a_algorithms);
    RUN_TEST(test_qp_28f512_algorithms);
    RUN_TEST(test_qp_am28f010_algorithms);
    RUN_TEST(test_qp_am28f020_algorithms);
    RUN_TEST(test_qp_am28f256_algorithms);
    RUN_TEST(test_qp_am28f512_algorithms);
    RUN_TEST(test_qp_is28f010_algorithms);
    RUN_TEST(test_qp_tms28f010a_algorithms);
    RUN_TEST(test_qp_mbm28f010_algorithms);
    RUN_TEST(test_qp_m28f101_algorithms);
    RUN_TEST(test_qp_m28f201_algorithms);
    RUN_TEST(test_qp_hn28f101_algorithms);
    RUN_TEST(test_qp_m5m28f101a_algorithms);
    RUN_TEST(test_qp_cat28f010_algorithms);
    RUN_TEST(test_qp_cat28f020_algorithms);
    RUN_TEST(test_qp_cat28f512_algorithms);
    RUN_TEST(test_qp_is28f020_algorithms);
    RUN_TEST(test_qp_tms28f010b_algorithms);
    RUN_TEST(test_qp_tms28f020_algorithms);
    RUN_TEST(test_qp_m28f256_algorithms);
    RUN_TEST(test_qp_m28f512_algorithms);
    RUN_TEST(test_qp_m28f256_intel_algorithms);
    RUN_TEST(test_qp_25_program_pulses);
    RUN_TEST(test_qp_1000_erase_pulses);
    RUN_TEST(test_qp_mbm28f010_3000_erase_pulses);
    RUN_TEST(test_qp_m28f256_erase_has_no_pulse_limit);
    RUN_TEST(test_qp_m28f256_intel_80_erase_pulses);
    RUN_TEST(test_qp_m28f256_intel_rule_erase_pulses);
    RUN_TEST(test_qp_m28f256_intel_rule_90h_is_reserved);
    RUN_TEST(test_qp_tms28f010b_ce_low_right_after_vpp);
    RUN_TEST(test_qp_am28f010_identifier_with_80h);
    RUN_TEST(test_qp_am28f010_reset);
    RUN_TEST(test_qp_am28f010_identifier_with_a9_at_vid);
    RUN_TEST(test_qp_m28f201_identifier_with_80h);
    RUN_TEST(test_qp_m5m28f101a_identifiers);
    RUN_TEST(test_qp_mx26c2000b_algorithms);
    RUN_TEST(test_qp_mx26c2000b_erase_verify_resumes);
    RUN_TEST(test_qp_mx26c2000b_31_erase_pulses);
    RUN_TEST(test_qp_mx26c2000b_write_with_vpp_at_vpe);
    RUN_TEST(test_qp_mx26c2000b_ce_low_right_after_vpp);
    RUN_TEST(test_qp_mx26c2000b_ce_low_right_after_vcc);
    RUN_TEST(test_qp_mx26c2000b_identifier_with_vpp_high);
    RUN_TEST(test_qp_mx26c2000b_identifier_with_a9_at_vid);
    RUN_TEST(test_qp_m5m28f101a_auto_program);
    RUN_TEST(test_qp_m5m28f101a_auto_erase);
    RUN_TEST(test_qp_m5m28f101a_over_erase_protection);
    RUN_TEST(test_qp_hn28f101_auto_erase);
    RUN_TEST(test_wsm_cat28f001p_program_with_10h);
    RUN_TEST(test_wsm_cat28f001p_code_not_in_the_table);
    RUN_TEST(test_qp_rule_program_pulses);
    RUN_TEST(test_qp_rule_erase_pulses);
    RUN_TEST(test_qp_rule_id_vpp);
    RUN_TEST(test_qp_rule_vpp_switch);
    RUN_TEST(test_qp_hn28f101_rule_vpp_switch_down);
    RUN_TEST(test_qp_rule_t_whwh2_max);
    RUN_TEST(test_qp_rule_write_while_busy);
    RUN_TEST(test_qp_rule_write_while_busy_auto);
    RUN_TEST(test_qp_rule_auto_erase_setup);
    RUN_TEST(test_28f001bx_t_truth_table);
    RUN_TEST(test_28f001bx_b_truth_table);
    RUN_TEST(test_cat28f001p_t_truth_table);
    RUN_TEST(test_cat28f001p_b_truth_table);
    RUN_TEST(test_28f010_truth_table);
    RUN_TEST(test_28f020_truth_table);
    RUN_TEST(test_28f256a_truth_table);
    RUN_TEST(test_28f512_truth_table);
    RUN_TEST(test_am28f010_truth_table);
    RUN_TEST(test_am28f020_truth_table);
    RUN_TEST(test_am28f256_truth_table);
    RUN_TEST(test_am28f512_truth_table);
    RUN_TEST(test_is28f010_truth_table);
    RUN_TEST(test_tms28f010a_truth_table);
    RUN_TEST(test_mbm28f010_truth_table);
    RUN_TEST(test_m28f101_truth_table);
    RUN_TEST(test_m28f201_truth_table);
    RUN_TEST(test_hn28f101_truth_table);
    RUN_TEST(test_m5m28f101a_truth_table);
    RUN_TEST(test_cat28f010_truth_table);
    RUN_TEST(test_cat28f020_truth_table);
    RUN_TEST(test_cat28f512_truth_table);
    RUN_TEST(test_is28f020_truth_table);
    RUN_TEST(test_tms28f010b_truth_table);
    RUN_TEST(test_tms28f020_truth_table);
    RUN_TEST(test_m28f256_truth_table);
    RUN_TEST(test_m28f512_truth_table);
    RUN_TEST(test_m28f256_intel_truth_table);
    RUN_TEST(test_mx26c2000b_truth_table);
    RUN_TEST(test_qp_am28f010_read_with_we_low_at_vppl);
    RUN_TEST(test_qp_read_needs_we_high);
    RUN_TEST(test_qp_mbm28f010_identifier_with_a1_high);
    RUN_TEST(test_wsm_pinouts_agree_with_the_specs);
    RUN_TEST(test_qp_pinouts_agree_with_the_specs);
}
