/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Self-tests of the SRAM and F-RAM model (_shared/ds_models/sram.h) with the
 * specs of sram_parts.h. A pin driver (_shared/ds_pins.h) plays each
 * waveform as the datasheet draws it.
 *
 * For each row of the feature matrix, a reference test does the function as
 * the datasheet shows: the model records no violation and gives the
 * documented result. For each rule(...) call of the model, a negative test
 * breaks that one rule: it fires, with its page.
 */

#include <unity.h>

#include "../_shared/ds_models/sram_parts.h"
#include "../_shared/ds_pins.h"
#include "selftest.h"

using namespace ds;

namespace {

const int kCs2Line = 13;

/* The HM6264A spec with CS2 on bus line 13. */
const SramSpec& hm6264a_cs2() {
    static SramSpec s = [] {
        SramSpec e = hm6264a();
        e.cs2_line = kCs2Line;
        return e;
    }();
    return s;
}

struct Bench {
    explicit Bench(const SramSpec& spec) : c(spec), d(c, false) {
        d.lines(1u << kCs2Line);
    }
    Sram c;
    PinDriver d;

    /* A read: /CE low, /OE low, read, both high. */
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
    /* HM6264A p.7 Write Timing Waveform (1): /CE low, then a /WE pulse. The
     * data is valid tDW before the end of the write (p.6), so it can change
     * while /WE is low. */
    void we_write(uint32_t a, uint8_t v) {
        d.address(a);
        d.ce(true);
        d.data((uint8_t)~v);
        d.we(true);
        d.data(v);
        d.wait(1);
        d.we(false);
        d.ce(false);
        d.release();
    }
};

}  // namespace

/* ------------------------------------------------------------- HM6264A */

/* HM6264A.pdf p.3: WE H, CS1 L, CS2 H, OE L is a read. */
void test_hm6264a_read(void) {
    Bench b(hm6264a_cs2());
    b.c.cells[0x123] = 0x5A;
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x123));
    ASSERT_CLEAN(b.c);
}

/* HM6264A.pdf p.1 "no clock or timing strobe", p.5 tOH: with CS1 and OE
 * low, the output follows the address. */
void test_hm6264a_read_follows_the_address(void) {
    Bench b(hm6264a_cs2());
    b.c.cells[1] = 0x11;
    b.c.cells[2] = 0x22;
    b.d.address(1);
    b.d.ce(true);
    b.d.oe(true);
    TEST_ASSERT_EQUAL_HEX8(0x11, b.d.read());
    b.d.address(2);
    TEST_ASSERT_EQUAL_HEX8(0x22, b.d.read());
    b.d.oe(false);
    b.d.ce(false);
    ASSERT_CLEAN(b.c);
}

/* HM6264A.pdf p.3 write cycle 1 and p.8 Waveform (2): /WE low, then a /CE
 * pulse, with /OE high. */
void test_hm6264a_ce_controlled_write(void) {
    Bench b(hm6264a_cs2());
    b.d.write(0x100, 0xA5);
    TEST_ASSERT_EQUAL_HEX8(0xA5, b.c.cells[0x100]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.writes);
    ASSERT_CLEAN(b.c);
}

/* HM6264A.pdf p.7 Write Timing Waveform (1): /CE low, then a /WE pulse. The
 * byte at the end of the write is stored (p.6 tDW, tDH). */
void test_hm6264a_we_controlled_write(void) {
    Bench b(hm6264a_cs2());
    b.we_write(0x200, 0x3C);
    TEST_ASSERT_EQUAL_HEX8(0x3C, b.c.cells[0x200]);
    ASSERT_CLEAN(b.c);
}

/* HM6264A.pdf p.3 write cycle 2 and p.8 "OE Low Fix": /OE low all the time.
 * /WE low turns the outputs off, and the write takes place. */
void test_hm6264a_write_with_oe_low(void) {
    Bench b(hm6264a_cs2());
    b.d.oe(true);
    b.d.address(0x300);
    b.d.ce(true);
    b.d.we(true);
    TEST_ASSERT_FALSE(b.c.outputs_enabled(b.d.p));
    b.d.data(0x77);
    b.d.wait(1);
    b.d.we(false);
    b.d.release();
    TEST_ASSERT_EQUAL_HEX8(0x77, b.d.read());
    b.d.ce(false);
    b.d.oe(false);
    TEST_ASSERT_EQUAL_HEX8(0x77, b.c.cells[0x300]);
    ASSERT_CLEAN(b.c);
}

/* HM6264A.pdf p.3: CS2 low: not selected; no write, outputs off. */
void test_hm6264a_cs2_low_deselects(void) {
    Bench b(hm6264a_cs2());
    b.d.lines(0);
    b.d.write(0x10, 0x00);
    TEST_ASSERT_EQUAL_UINT32(0, b.c.writes);
    b.c.cells[0x10] = 0x42;
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.read(0x10), "the bus floats");
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------------------------- FM16W08 */

/* FM16W08.pdf p.3-4: the address is latched at the fall of /CE. A later
 * address change has no effect until the next fall. */
void test_fm16w08_read_latches_the_address(void) {
    Bench b(fm16w08());
    b.c.cells[1] = 0x11;
    b.c.cells[2] = 0x22;
    b.d.address(1);
    b.d.ce(true);
    b.d.oe(true);
    b.d.address(2);
    TEST_ASSERT_EQUAL_HEX8(0x11, b.d.read());
    b.d.oe(false);
    b.d.ce(false);
    TEST_ASSERT_EQUAL_HEX8(0x22, b.read(2));
    ASSERT_CLEAN(b.c);
}

/* FM16W08.pdf p.4 and p.11 Figure 7: /WE low before /CE falls. The part does
 * not drive the bus in this cycle, whatever /OE is. */
void test_fm16w08_ce_controlled_write(void) {
    Bench b(fm16w08());
    b.d.address(0x40);
    b.d.data(0x99);
    b.d.we(true);
    b.d.oe(true);
    b.d.ce(true);
    TEST_ASSERT_FALSE(b.c.outputs_enabled(b.d.p));
    b.d.wait(1);
    b.d.we(false); /* p.4: the write ends at the first rise of WE or CE */
    TEST_ASSERT_FALSE_MESSAGE(b.c.outputs_enabled(b.d.p), "p.4: the cycle began as a write; no drive");
    b.d.ce(false);
    b.d.oe(false);
    TEST_ASSERT_EQUAL_HEX8(0x99, b.c.cells[0x40]);
    ASSERT_CLEAN(b.c);
}

/* FM16W08.pdf p.3-4 and p.12 Figure 8: /CE falls at the address, then the
 * address changes, then a /WE pulse writes to the latched address. */
void test_fm16w08_we_controlled_write(void) {
    Bench b(fm16w08());
    b.d.address(0x50);
    b.d.ce(true);
    b.d.address(0x51);
    b.d.data(0x5A);
    b.d.we(true);
    b.d.wait(1);
    b.d.we(false);
    b.d.ce(false);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.c.cells[0x50]);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.cells[0x51]);
    ASSERT_CLEAN(b.c);
}

/* --------------------------------------------------------------- faults */

void test_sram_stuck_bit(void) {
    Bench b(hm6264a_cs2());
    b.c.stuck_address = 0x20;
    b.c.stuck_mask = 0x08;
    b.c.stuck_value = 0x00;
    b.d.write(0x20, 0xFF);
    TEST_ASSERT_EQUAL_HEX8(0xF7, b.read(0x20));
    ASSERT_CLEAN(b.c);
}

void test_sram_open_address_line(void) {
    Bench b(hm6264a_cs2());
    b.c.open_address_bit = 0x20;
    b.d.write(0x20, 0x12);
    TEST_ASSERT_EQUAL_HEX8(0x12, b.read(0x00));
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------------------ negative tests */

/* /OE at 8 V (HM6264A.pdf p.3: 7.0 V). */
void test_sram_rule_hv_abs(void) {
    Bench b(hm6264a_cs2());
    b.d.oe_hv(8000);
    ASSERT_ONLY_RULE(b.c, "hv_abs", "HM6264A.pdf p.3");
}

/* The address changes while /CE and /WE are low (HM6264A.pdf p.6, p.8). */
void test_sram_rule_address_change_in_write(void) {
    Bench b(hm6264a_cs2());
    b.d.address(0x10);
    b.d.data(0x01);
    b.d.ce(true);
    b.d.we(true);
    b.d.address(0x11);
    b.d.we(false);
    b.d.ce(false);
    ASSERT_ONLY_RULE(b.c, "address_change_in_write", "HM6264A.pdf p.6");
}

void run_sram_tests(void) {
    RUN_TEST(test_hm6264a_read);
    RUN_TEST(test_hm6264a_read_follows_the_address);
    RUN_TEST(test_hm6264a_ce_controlled_write);
    RUN_TEST(test_hm6264a_we_controlled_write);
    RUN_TEST(test_hm6264a_write_with_oe_low);
    RUN_TEST(test_hm6264a_cs2_low_deselects);
    RUN_TEST(test_fm16w08_read_latches_the_address);
    RUN_TEST(test_fm16w08_ce_controlled_write);
    RUN_TEST(test_fm16w08_we_controlled_write);
    RUN_TEST(test_sram_stuck_bit);
    RUN_TEST(test_sram_open_address_line);
    RUN_TEST(test_sram_rule_hv_abs);
    RUN_TEST(test_sram_rule_address_change_in_write);
}
