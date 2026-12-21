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
#include "selftest.h"

using namespace ds;

namespace {

template <class Part, class Spec>
struct IntelBench {
    explicit IntelBench(const Spec& spec) : s(spec), c(spec), d(c, false) {}
    const Spec& s;
    Part c;
    PinDriver d;

    /* One /CE-controlled write cycle, then 1 us. */
    void w(uint32_t a, uint8_t v) {
        d.write(a, v);
        d.wait(1);
    }
    /* A read cycle: /CE low, then /OE low (the later fall), then both high. */
    uint8_t read(uint32_t a) {
        d.release();
        d.address(a);
        d.ce(true);
        d.oe(true);
        const uint8_t v = d.read();
        d.oe(false);
        d.ce(false);
        return v;
    }
    void wait(uint64_t us) { d.wait(us); }
    void fill(uint32_t from, uint32_t len, uint8_t v) { memset(c.mem.data() + from, v, len); }
};

struct Wsm : IntelBench<Wsm28F, Wsm28FSpec> {
    explicit Wsm(const Wsm28FSpec& spec = p28f001bx_t()) : IntelBench(spec) {}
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
    Qp() : IntelBench(p28f010()) {}
    void program_pulse(uint32_t a, uint8_t v) {
        w(a, 0x40);
        w(a, v);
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
    b.d.vpp(kVpph);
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
    b.d.vpp(kVpph);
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
    b.d.vpp(kVpph);
    b.program(0x10, 0x00);
    TEST_ASSERT_TRUE(b.c.busy());
    TEST_ASSERT_EQUAL_HEX8(0x00, b.status() & 0x80);
    ASSERT_CLEAN(b.c);
}

/* 28F001BX.pdf p.15: one block per erase, BA in the block. p.11 Figure 6. */
void test_wsm_block_erase(void) {
    Wsm b;
    b.fill(0, b.s.size, 0x00);
    b.d.vpp(kVpph);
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
    b.d.vpp(kVpph);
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
    b.d.vpp(0);
    b.program(0x10, 0x00);
    TEST_ASSERT_EQUAL_HEX8(0x88, b.read(0));
    b.d.vpp(kVpph);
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
    b.d.vpp(kVpph);
    b.program(0x10, 0x00);
    b.d.vpp(0);
    TEST_ASSERT_FALSE(b.c.busy());
    TEST_ASSERT_EQUAL_HEX8(0x88, b.read(0));
    ASSERT_CLEAN(b.c);
}

/* 28F001BX.pdf p.17: "The internal WSM verify only detects errors for 1s
 * that do not successfully program to 0s". A 0 that the data asks to be 1
 * stays 0, and SR.4 stays 0. */
void test_wsm_zero_to_one_is_not_an_error(void) {
    Wsm b;
    b.d.vpp(kVpph);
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
    b.d.vpp(kVpph);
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
    b.d.vpp(kVpph);
    b.d.oe_hv(12000);
    b.program(0x1E000, 0x12);
    b.d.oe_hv(0);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0x12, b.c.mem[0x1E000]);
    ASSERT_CLEAN(b.c);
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
    b.d.a9(12000);
    TEST_ASSERT_EQUAL_HEX8(0x89, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0x94, b.read(1));
    b.d.a9(0);
    ASSERT_CLEAN(b.c);
}

/* 28F001BX.pdf p.13: RP# low aborts the program and turns off the outputs;
 * after RP# goes high the part is in read array mode with status 80H. */
void test_wsm_deep_power_down(void) {
    static Wsm28FSpec spec = [] {
        Wsm28FSpec e = p28f001bx_t();
        e.rp_line = 20;
        return e;
    }();
    Wsm b(spec);
    b.d.lines(1u << 20);
    b.d.vpp(kVpph);
    b.program(0x10, 0x00);
    b.d.lines(0);
    TEST_ASSERT_TRUE(b.c.deep_power_down());
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.read(0x10), "the outputs are off");
    b.w(0x20, 0x40);
    b.d.lines(1u << 20);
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
    b.d.vpp(kVpph);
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
    b.d.vpp(kVpph);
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
    b.d.vpp(kVpph);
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
    b.d.vpp(kVpph);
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
    b.d.vpp(kVpph);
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
    b.d.a9(12000);
    TEST_ASSERT_EQUAL_HEX8(0x89, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0xB4, b.read(1));
    b.d.a9(0);
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------------------ negative tests */

void test_wsm_rule_hv_abs_a9(void) {
    Wsm b;
    b.d.a9(14000);
    ASSERT_ONLY_RULE(b.c, "hv_abs", "28F001BX.pdf p.24");
}

void test_wsm_rule_hv_abs_oe(void) {
    Wsm b;
    b.d.oe_hv(14000);
    ASSERT_ONLY_RULE(b.c, "hv_abs", "28F001BX.pdf p.24");
}

/* FFH during the program (28F001BX.pdf p.14, p.17). */
void test_wsm_rule_command_while_busy(void) {
    Wsm b;
    b.d.vpp(kVpph);
    b.program(0x10, 0x00);
    b.w(0, 0xFF);
    ASSERT_ONLY_RULE(b.c, "command_while_busy", "28F001BX.pdf p.14-17");
    TEST_ASSERT_FALSE_MESSAGE(b.c.in_read_array_mode(), "FFH is not recognized");
}

/* 40H in erase suspend (28F001BX.pdf p.16). */
void test_wsm_rule_command_in_suspend(void) {
    Wsm b;
    b.d.vpp(kVpph);
    b.erase(0);
    b.w(0, 0xB0);
    b.wait(b.s.suspend_us);
    b.w(0x1C000, 0x40);
    ASSERT_ONLY_RULE(b.c, "command_in_suspend", "28F001BX.pdf p.16");
}

/* 20H, then FFH (28F001BX.pdf p.17): SR.5 and SR.4 are 1. */
void test_wsm_rule_command_sequence(void) {
    Wsm b;
    b.d.vpp(kVpph);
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

/* VPP at 9 V: between VPPL and VPPH (28F001BX.pdf p.17, p.26). */
void test_wsm_rule_vpp_level(void) {
    Wsm b;
    b.d.vpp(9000);
    b.program(0x10, 0x00);
    ASSERT_ONLY_RULE(b.c, "vpp_level", "28F001BX.pdf p.17, p.26");
}

/* A9 at 11 V for the identifier (28F001BX.pdf p.25). */
void test_wsm_rule_vh_level_a9(void) {
    Wsm b;
    b.d.a9(11000);
    b.read(0);
    ASSERT_ONLY_RULE(b.c, "vh_level", "28F001BX.pdf p.25");
}

/* OE# at 10 V for the boot block (28F001BX.pdf p.18, p.26). */
void test_wsm_rule_vh_level_oe(void) {
    Wsm b;
    b.d.vpp(kVpph);
    b.d.oe_hv(10000);
    b.program(0x1E000, 0x12);
    ASSERT_ONLY_RULE(b.c, "vh_level", "28F001BX.pdf p.18, p.26");
}

/* A9 at VID with A1 high (28F001BX.pdf p.12 Table 2 note 4). */
void test_wsm_rule_hw_id_address(void) {
    Wsm b;
    b.d.a9(12000);
    b.read(2);
    ASSERT_ONLY_RULE(b.c, "hw_id_address", "28F001BX.pdf p.12 Table 2");
}

void test_qp_rule_hv_abs(void) {
    Qp b;
    b.d.a9(14000);
    ASSERT_ONLY_RULE(b.c, "hv_abs", "28F010.pdf p.14");
}

/* 00H in place of C0H after the program (28F010.pdf p.11 Figure 5). */
void test_qp_rule_operation_end(void) {
    Qp b;
    b.d.vpp(kVpph);
    b.program_pulse(0x10, 0x00);
    b.wait(b.s.t_whwh1_us);
    b.w(0, 0x00);
    ASSERT_ONLY_RULE(b.c, "operation_end", "28F010.pdf p.11 Figure 5");
}

/* C0H 2 us after the data write (28F010.pdf p.23). */
void test_qp_rule_t_whwh1(void) {
    Qp b;
    b.d.vpp(kVpph);
    b.program_pulse(0x10, 0x00);
    b.w(0, 0xC0);
    ASSERT_ONLY_RULE(b.c, "t_whwh1", "28F010.pdf p.23");
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x10]);
}

/* A verify read 2 us after C0H (28F010.pdf p.23). */
void test_qp_rule_t_whgl(void) {
    Qp b;
    b.d.vpp(kVpph);
    b.program_pulse(0x10, 0x00);
    b.wait(b.s.t_whwh1_us);
    b.w(0, 0xC0);
    b.read(0);
    ASSERT_ONLY_RULE(b.c, "t_whgl", "28F010.pdf p.23");
}

/* A read before the verify command (28F010.pdf p.11 Figure 5). */
void test_qp_rule_read_during_operation(void) {
    Qp b;
    b.d.vpp(kVpph);
    b.program_pulse(0x10, 0x00);
    b.read(0x10);
    ASSERT_ONLY_RULE(b.c, "read_during_operation", "28F010.pdf p.11 Figure 5");
}

/* An erase of bytes that are not 00H (28F010.pdf p.10, p.12 Figure 6). */
void test_qp_rule_erase_not_zeroed(void) {
    Qp b;
    b.d.vpp(kVpph);
    b.w(0, 0x20);
    b.w(0, 0x20);
    ASSERT_ONLY_RULE(b.c, "erase_not_zeroed", "28F010.pdf p.10");
}

/* 20H, then D0H (28F010.pdf p.8 Table 3). */
void test_qp_rule_erase_setup(void) {
    Qp b;
    b.d.vpp(kVpph);
    b.w(0, 0x20);
    b.w(0, 0xD0);
    ASSERT_ONLY_RULE(b.c, "erase_setup", "28F010.pdf p.8 Table 3");
}

/* A0H 100 us after the erase command (28F010.pdf p.23). */
void test_qp_rule_t_whwh2(void) {
    Qp b;
    b.fill(0, b.s.size, 0x00);
    b.d.vpp(kVpph);
    b.w(0, 0x20);
    b.w(0, 0x20);
    b.wait(100);
    b.w(0, 0xA0);
    ASSERT_ONLY_RULE(b.c, "t_whwh2", "28F010.pdf p.23");
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0]);
}

void test_qp_rule_reserved_command(void) {
    Qp b;
    b.d.vpp(kVpph);
    b.w(0, 0x50);
    ASSERT_ONLY_RULE(b.c, "reserved_command", "28F010.pdf p.8 Table 3");
}

/* A9 at 11 V for the identifier (28F010.pdf p.15). */
void test_qp_rule_vh_level(void) {
    Qp b;
    b.d.a9(11000);
    b.read(0);
    ASSERT_ONLY_RULE(b.c, "vh_level", "28F010.pdf p.15");
}

/* A9 at VID with A4 high (28F010.pdf p.7 Table 2 note 2). */
void test_qp_rule_hw_id_address(void) {
    Qp b;
    b.d.a9(12000);
    b.read(0x10);
    ASSERT_ONLY_RULE(b.c, "hw_id_address", "28F010.pdf p.7 Table 2");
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
    RUN_TEST(test_wsm_rule_hv_abs_a9);
    RUN_TEST(test_wsm_rule_hv_abs_oe);
    RUN_TEST(test_wsm_rule_command_while_busy);
    RUN_TEST(test_wsm_rule_command_in_suspend);
    RUN_TEST(test_wsm_rule_command_sequence);
    RUN_TEST(test_wsm_rule_reserved_command);
    RUN_TEST(test_wsm_rule_vpp_level);
    RUN_TEST(test_wsm_rule_vh_level_a9);
    RUN_TEST(test_wsm_rule_vh_level_oe);
    RUN_TEST(test_wsm_rule_hw_id_address);
    RUN_TEST(test_qp_rule_hv_abs);
    RUN_TEST(test_qp_rule_operation_end);
    RUN_TEST(test_qp_rule_t_whwh1);
    RUN_TEST(test_qp_rule_t_whgl);
    RUN_TEST(test_qp_rule_read_during_operation);
    RUN_TEST(test_qp_rule_erase_not_zeroed);
    RUN_TEST(test_qp_rule_erase_setup);
    RUN_TEST(test_qp_rule_t_whwh2);
    RUN_TEST(test_qp_rule_reserved_command);
    RUN_TEST(test_qp_rule_vh_level);
    RUN_TEST(test_qp_rule_hw_id_address);
}
