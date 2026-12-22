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

#include <string>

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

/* The VCC of a test: 5 V, or the middle of the range of a 3.3 V part. */
uint16_t nominal(const SramSpec& s) {
    return (s.vcc.has() && !s.vcc.contains(kVccMv)) ? (uint16_t)((s.vcc.min_mv + s.vcc.max_mv) / 2) : kVccMv;
}

struct Bench {
    explicit Bench(const SramSpec& spec) : c(spec), d(c, false, nominal(spec)) {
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


/* ------------------------------------------- the parts of folders 01-40 */

/* The rule fired with the page of the spec, and no other rule did. */
static void assert_only_rule(const Chip& c, const char* key, const char* cite) {
    TEST_ASSERT_TRUE_MESSAGE(c.has(key), (std::string("rule ") + key + " did not fire; " + all_text(c)).c_str());
    TEST_ASSERT_TRUE_MESSAGE(c.text_of(key).find(cite) != std::string::npos,
                             (c.text_of(key) + " does not cite " + cite).c_str());
    for (const Violation& v : c.violations) {
        TEST_ASSERT_EQUAL_STRING_MESSAGE(key, v.key.c_str(), all_text(c).c_str());
    }
}

/* The top RAM address, below the clock registers. */
static uint32_t ram_top(const SramSpec& s) {
    return s.size - 1 - s.clock.regs;
}

/* The truth table: a /WE-controlled write and a read at three addresses. */
static void ref_read_and_write(const SramSpec& s) {
    Bench b(s);
    const uint32_t a[3] = {0, s.size / 2 + 0x23, ram_top(s)};
    for (uint32_t i = 0; i < 3; i++) {
        b.we_write(a[i], (uint8_t)(0x5A ^ i));
    }
    for (uint32_t i = 0; i < 3; i++) {
        TEST_ASSERT_EQUAL_HEX8((uint8_t)(0x5A ^ i), b.read(a[i]));
    }
    ASSERT_CLEAN(b.c);
}

/* A /CE-controlled write: /WE low first, then a /CE pulse. */
static void ref_ce_write(const SramSpec& s) {
    Bench b(s);
    b.d.write(0x41, 0xA5);
    b.d.release();
    TEST_ASSERT_EQUAL_HEX8(0xA5, b.read(0x41));
    ASSERT_CLEAN(b.c);
}

/* An access above the VCC range. */
static void ref_vcc_range(const SramSpec& s) {
    Bench b(s);
    b.d.vcc((uint16_t)(s.vcc.max_mv + 100));
    b.read(0);
    assert_only_rule(b.c, "vcc_range", s.cite_vcc);
}

/* Data retention: /CE high, VCC at VDR keeps the data; below VDR it is
 * lost. */
static void ref_retention(const SramSpec& s) {
    if (!s.vdr_mv) {
        return;
    }
    Bench b(s);
    b.we_write(0x10, 0x3C);
    b.d.vcc(s.vdr_mv);
    b.d.wait(1000);
    b.d.vcc(nominal(s));
    TEST_ASSERT_EQUAL_HEX8(0x3C, b.read(0x10));
    b.d.vcc((uint16_t)(s.vdr_mv - 100));
    b.d.vcc(nominal(s));
    TEST_ASSERT_NOT_EQUAL(0x3C, b.read(0x10));
    ASSERT_CLEAN(b.c);
}

/* The power-fail protection: below VPFD the inputs are "don't care" and the
 * outputs are off; after VCC is back, the part stays deselected for tREC.
 * The battery keeps the data. */
static void ref_power_fail(const SramSpec& s) {
    if (!s.vpfd.has()) {
        return;
    }
    Bench b(s);
    b.we_write(0x10, 0x3C);
    b.d.vcc((uint16_t)(s.vpfd.min_mv - 100));
    b.d.wait(s.wpt_us + 1);
    b.we_write(0x10, 0xC3);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.read(0x10), "the outputs are off below VPFD");
    b.d.vcc(nominal(s));
    b.d.wait(s.trec_us + 1);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x3C, b.read(0x10), "the write below VPFD was ignored");
    ASSERT_CLEAN(b.c);
}

/* /CE low in tREC after VCC is back: the part stays deselected, and the
 * access breaks "tREC". */
static void ref_trec(const SramSpec& s) {
    if (!s.vpfd.has() || !s.trec_us) {
        return;
    }
    Bench b(s);
    b.d.vcc((uint16_t)(s.vpfd.min_mv - 100));
    b.d.wait(s.wpt_us + 1);
    b.d.vcc(nominal(s));
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.read(0x10), "deselected for tREC");
    assert_only_rule(b.c, "tREC", s.cite_pf);
}

/* /CE low longer than tCA max. */
static void ref_ce_low_max(const SramSpec& s) {
    if (!s.ce_low_max_us) {
        return;
    }
    Bench b(s);
    b.d.address(0);
    b.d.ce(true);
    b.d.wait(s.ce_low_max_us + 1);
    b.d.ce(false);
    assert_only_rule(b.c, "ce_low_max", s.cite_ce_low);
}

/* The clock: ST = 0 starts the oscillator, the registers count once per
 * second; with W = 1 the registers take a time, W = 0 loads it and every
 * register rolls over at the end of the year. */
static void ref_clock_counts(const SramSpec& s) {
    if (!s.clock.regs) {
        return;
    }
    Bench b(s);
    const uint32_t tb = s.size - 8;
    b.we_write(tb + 1, 0x00); /* ST = 0 */
    b.d.wait(1000001);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(tb + 1));
    b.we_write(tb, 0x80); /* W */
    const uint8_t t[8] = {0x80, 0x59, 0x59, 0x23, 0x07, 0x31, 0x12, 0x99};
    for (uint32_t i = 1; i < 8; i++) {
        b.we_write(tb + i, t[i]);
    }
    b.we_write(tb, 0x00);
    b.d.wait(1000001);
    const uint8_t want[8] = {0x00, 0x00, 0x00, 0x00, 0x01, 0x01, 0x01, 0x00};
    for (uint32_t i = 1; i < 8; i++) {
        TEST_ASSERT_EQUAL_HEX8(want[i], b.read(tb + i));
    }
    ASSERT_CLEAN(b.c);
}

/* R = 1 halts the update of the registers; the counters go on. */
static void ref_clock_read_bit(const SramSpec& s) {
    if (!s.clock.regs) {
        return;
    }
    Bench b(s);
    const uint32_t tb = s.size - 8;
    b.we_write(tb + 1, 0x00);
    b.we_write(tb, 0x40); /* R */
    b.d.wait(2000002);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(tb + 1));
    b.we_write(tb, 0x00);
    b.d.wait(1000000);
    TEST_ASSERT_EQUAL_HEX8(0x03, b.read(tb + 1));
    ASSERT_CLEAN(b.c);
}

/* A 1 in a "0 = Must be set to '0'" bit (minutes D7). */
static void ref_clock_reserved_bit(const SramSpec& s) {
    if (!s.clock.regs) {
        return;
    }
    Bench b(s);
    b.we_write(s.size - 6, 0x80);
    assert_only_rule(b.c, "clock_reserved_bit", s.cite_clock);
}

/* FT = 1 with the oscillator running: DQ0 of the seconds register toggles
 * at 512 Hz. */
static void ref_clock_ft(const SramSpec& s) {
    if (s.clock.ft != ClockSpec::FT_DQ0) {
        return;
    }
    Bench b(s);
    const uint32_t tb = s.size - 8;
    b.we_write(tb + 1, 0x00);
    b.we_write(tb + 4, 0x41);
    const uint8_t v1 = b.read(tb + 1);
    b.d.wait(977);
    const uint8_t v2 = b.read(tb + 1);
    TEST_ASSERT_NOT_EQUAL(v1 & 1, v2 & 1);
    b.we_write(tb + 4, 0x01);
    ASSERT_CLEAN(b.c);
}

/* HM6264A.pdf p.9: VDR 2.0 V. */
void test_hm6264a_retention(void) {
    ref_retention(hm6264a_cs2());
}

#define SRAM_PART_SELFTESTS(name, SPEC)                                         \
    void test_##name##_read_and_write(void) { ref_read_and_write(SPEC); }      \
    void test_##name##_ce_write(void) { ref_ce_write(SPEC); }                  \
    void test_##name##_vcc_range(void) { ref_vcc_range(SPEC); }                \
    void test_##name##_retention(void) { ref_retention(SPEC); }                \
    void test_##name##_power_fail(void) { ref_power_fail(SPEC); }              \
    void test_##name##_trec(void) { ref_trec(SPEC); }                          \
    void test_##name##_ce_low_max(void) { ref_ce_low_max(SPEC); }              \
    void test_##name##_clock_counts(void) { ref_clock_counts(SPEC); }          \
    void test_##name##_clock_read_bit(void) { ref_clock_read_bit(SPEC); }      \
    void test_##name##_clock_reserved_bit(void) { ref_clock_reserved_bit(SPEC); } \
    void test_##name##_clock_ft(void) { ref_clock_ft(SPEC); }

#define SRAM_PART_RUN(name)                     \
    RUN_TEST(test_##name##_read_and_write);     \
    RUN_TEST(test_##name##_ce_write);           \
    RUN_TEST(test_##name##_vcc_range);          \
    RUN_TEST(test_##name##_retention);          \
    RUN_TEST(test_##name##_power_fail);         \
    RUN_TEST(test_##name##_trec);               \
    RUN_TEST(test_##name##_ce_low_max);         \
    RUN_TEST(test_##name##_clock_counts);       \
    RUN_TEST(test_##name##_clock_read_bit);     \
    RUN_TEST(test_##name##_clock_reserved_bit); \
    RUN_TEST(test_##name##_clock_ft)

#define SRAM_PARTS(X)                                                                                     \
    X(hm6116) X(hm62256b) X(hm628128d) X(ds1245ab) X(ds1245y) X(ds1220ab) X(ds1220y) X(ds1225ab) X(ds1225y)  \
    X(ds1230ab) X(ds1230y) X(ds1230w) X(bq4010) X(bq4010y) X(bq4011) X(bq4011y) X(bq4013) X(bq4013y)        \
    X(bq4014) X(bq4014y) X(m48t02) X(m48t12) X(m48t08) X(m48t18) X(m48t35) X(m48t35y) X(m48t59) X(m48t59y) \
    X(m48t128y) X(m48t128v) X(m48t512y) X(m48t512v) X(fm1208) X(fm1608) X(fm1808)

#define SRAM_DEFINE(name) SRAM_PART_SELFTESTS(name, name())
SRAM_PARTS(SRAM_DEFINE)
#undef SRAM_DEFINE

/* ------------------------------------------------------------ M48T02 */

/* p.10: with a low battery, the first write after power-up is blocked, and
 * the flag clears. */
void test_m48t02_bok(void) {
    Bench b(m48t02());
    b.c.battery_low = true;
    b.d.vcc(4000);
    b.d.vcc(kVccMv);
    b.d.wait(m48t02().trec_us + 1);
    b.we_write(0x10, 0x11);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.read(0x10), "p.10: the first write is blocked");
    b.we_write(0x10, 0x11);
    TEST_ASSERT_EQUAL_HEX8(0x11, b.read(0x10));
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------------------------ M48T08 */

/* The M48T08 with E2 on line 13 and /INT on bus line `line`. */
static SramSpec m48t08_lines(int int_line) {
    SramSpec e = m48t08();
    e.cs2_line = kCs2Line;
    e.int_line = int_line;
    return e;
}

/* p.14: /INT goes low when VCC falls to the power-fail trip point. */
void test_m48t08_int(void) {
    static const SramSpec s = m48t08_lines(12);
    Bench b(s);
    TEST_ASSERT_FALSE(b.c.int_low());
    b.d.vcc(4400);
    TEST_ASSERT_TRUE(b.c.int_low());
    b.d.vcc(kVccMv);
    TEST_ASSERT_FALSE(b.c.int_low());
    ASSERT_CLEAN(b.c);
}

/* E2 (pin 26) low: not selected. */
void test_m48t08_e2_low_deselects(void) {
    static const SramSpec s = m48t08_lines(-1);
    Bench b(s);
    b.d.lines(0);
    b.d.write(0x10, 0x55);
    TEST_ASSERT_EQUAL_UINT32(0, b.c.writes);
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------------------------ M48T59 */

/* The M48T59 with /IRQ/FT on bus line `irq` and /RST on bus line 12. */
static SramSpec m48t59_lines(int irq) {
    SramSpec e = m48t59();
    e.irq_line = irq;
    e.rst_line = 12;
    return e;
}

/* p.13: WDS = 0, multiplier 1, 1/16 s: after 62.5 ms WDF is set and
 * IRQ/FT goes low; a read of the flags clears it (the model). */
void test_m48t59_watchdog(void) {
    static const SramSpec s = m48t59_lines(11);
    Bench b(s);
    b.we_write(0x1FF7, 0x04);
    b.d.wait(62501);
    b.d.address(0);
    TEST_ASSERT_TRUE(b.c.irq_low(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x1FF0) & 0x80);
    TEST_ASSERT_FALSE(b.c.irq_low(b.d.t));
    ASSERT_CLEAN(b.c);
}

/* p.13: WDS = 1: a /RST pulse, and the watchdog register and FT go to 0. */
void test_m48t59_watchdog_reset(void) {
    static const SramSpec s = m48t59_lines(11);
    Bench b(s);
    b.we_write(0x1FFC, 0x41); /* FT */
    b.we_write(0x1FF7, 0x84);
    b.d.wait(62501);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x1FF7));
    TEST_ASSERT_TRUE(b.c.rst_low(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x1FFC));
    b.d.wait(s.rst_pulse_us);
    TEST_ASSERT_FALSE(b.c.rst_low(b.d.t));
    ASSERT_CLEAN(b.c);
}

/* p.12: AFE = 1, RPT4-RPT1 = 1111 (once per second): AF and IRQ/FT; a read
 * of the flags clears both. */
void test_m48t59_alarm(void) {
    static const SramSpec s = m48t59_lines(11);
    Bench b(s);
    for (uint32_t a = 0x1FF2; a <= 0x1FF5; a++) {
        b.we_write(a, 0x80);
    }
    b.we_write(0x1FF6, 0x80);
    b.we_write(0x1FF9, 0x00);
    b.d.wait(1000001);
    b.d.address(0);
    TEST_ASSERT_TRUE_MESSAGE(b.c.irq_low(b.d.t), "AFE: the alarm pulls IRQ/FT low");
    TEST_ASSERT_EQUAL_HEX8(0x40, b.read(0x1FF0) & 0x40);
    TEST_ASSERT_FALSE(b.c.irq_low(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x1FF0) & 0x40);
    ASSERT_CLEAN(b.c);
}

/* p.12: ST = 0, FT = 1, AFE = 0 and the watchdog register 0: IRQ/FT toggles
 * at 512 Hz. */
void test_m48t59_ft(void) {
    static const SramSpec s = m48t59_lines(11);
    Bench b(s);
    b.we_write(0x1FF9, 0x00);
    b.we_write(0x1FFC, 0x41);
    const bool l1 = b.c.irq_low(b.d.t);
    b.d.wait(977);
    TEST_ASSERT_NOT_EQUAL(l1, b.c.irq_low(b.d.t));
    ASSERT_CLEAN(b.c);
}

/* p.13: BL is set at power-up when the battery is low. */
void test_m48t59_battery_low(void) {
    Bench b(m48t59());
    b.c.battery_low = true;
    b.d.vcc(4000);
    b.d.vcc(kVccMv);
    b.d.wait(m48t59().trec_us + 1);
    TEST_ASSERT_EQUAL_HEX8(0x10, b.read(0x1FF0) & 0x10);
    ASSERT_CLEAN(b.c);
}

/* p.13: the power-on defaults: W, R, FT, the watchdog, AFE and ABE go to 0. */
void test_m48t59_power_on_defaults(void) {
    Bench b(m48t59());
    b.we_write(0x1FF7, 0x7F);
    b.we_write(0x1FF6, 0xA0);
    b.we_write(0x1FFC, 0x41);
    b.we_write(0x1FF8, 0xC0);
    b.d.vcc(4000);
    b.d.vcc(kVccMv);
    b.d.wait(m48t59().trec_us + 1);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x1FF7));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x1FF6));
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x1FFC));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x1FF8) & 0xC0);
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------------------------ FM1208 */

static const int kDnvLine = 9;

static const SramSpec& fm1208_dnv() {
    static SramSpec s = [] {
        SramSpec e = fm1208();
        e.dnv_line = kDnvLine;
        return e;
    }();
    return s;
}

static void dnv(Bench& b, bool high) {
    b.d.lines((1u << kCs2Line) | (high ? 1u << kDnvLine : 0));
}

/* p.3-4: D/NV low (the pull-down): the nonvolatile write and read. */
void test_fm1208_nonvolatile(void) {
    Bench b(fm1208_dnv());
    b.we_write(0x10, 0x12);
    TEST_ASSERT_EQUAL_HEX8(0x12, b.read(0x10));
    TEST_ASSERT_EQUAL_HEX8(0x12, b.c.cells[0x10]);
    ASSERT_CLEAN(b.c);
}

/* p.3, p.7: D/NV high: the row goes to the dynamic store; an access in the
 * nonvolatile mode stores it back. */
void test_fm1208_dynamic_conversion(void) {
    Bench b(fm1208_dnv());
    dnv(b, true);
    b.we_write(0x20, 0x34);
    TEST_ASSERT_EQUAL_HEX8(0x34, b.read(0x20));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.cells[0x20]);
    dnv(b, false);
    b.read(0x21); /* an access to the row in the nonvolatile mode */
    TEST_ASSERT_EQUAL_HEX8(0x34, b.c.cells[0x20]);
    ASSERT_CLEAN(b.c);
}

/* p.4: dynamic data that is not converted before the power loss is lost. */
void test_fm1208_dynamic_power_loss(void) {
    Bench b(fm1208_dnv());
    b.we_write(0x20, 0x11);
    dnv(b, true);
    b.we_write(0x20, 0x34);
    b.d.vcc(2000);
    b.d.vcc(kVccMv);
    dnv(b, false);
    TEST_ASSERT_EQUAL_HEX8(0x11, b.read(0x20));
    ASSERT_CLEAN(b.c);
}

/* p.8: a dynamic row that is not accessed for 1 ms. */
void test_sram_rule_dynamic_refresh(void) {
    Bench b(fm1208_dnv());
    dnv(b, true);
    b.we_write(0x20, 0x34);
    b.d.wait(1001);
    TEST_ASSERT_NOT_EQUAL(0x34, b.read(0x20));
    assert_only_rule(b.c, "dynamic_refresh", "Memory_Datasheets/40/FM1208.pdf p.3, p.7-8");
}

/* p.3: /CE, /WE and /OE low: "Not Allowed". */
void test_sram_rule_oe_low_in_write(void) {
    Bench b(fm1208_dnv());
    b.d.address(0x10);
    b.d.ce(true);
    b.d.oe(true);
    b.d.we(true);
    b.d.we(false);
    b.d.oe(false);
    b.d.ce(false);
    assert_only_rule(b.c, "oe_low_in_write", "Memory_Datasheets/40/FM1208.pdf p.3");
}

/* ----------------------------------------------------- FM1608, FM1808 */

/* p.8 note 1: VDD to 0 V for 1 us, then back: a good power cycle. */
static void ref_power_cycle(const SramSpec& s) {
    Bench b(s);
    b.d.vcc(0);
    b.d.wait(1);
    b.d.vcc(kVccMv);
    ASSERT_CLEAN(b.c);
}

void test_fm1608_power_cycle(void) { ref_power_cycle(fm1608()); }
void test_fm1808_power_cycle(void) { ref_power_cycle(fm1808()); }

/* VDD to 3.9 V and back, not to 0 V. */
void test_sram_rule_power_cycle(void) {
    Bench b(fm1608());
    b.d.vcc(3900);
    b.d.vcc(kVccMv);
    assert_only_rule(b.c, "power_cycle", "Memory_Datasheets/40/FM1608.pdf p.8");
}

/* ------------------------------------------------- the other rules */

/* VCC above the absolute maximum of a 3.3 V part (DS1230W p.3: 4.6 V). */
void test_sram_rule_vcc_abs(void) {
    Bench b(ds1230w());
    b.d.vcc(5000);
    assert_only_rule(b.c, "vcc_abs", "Memory_Datasheets/40/DS1230W.pdf p.3");
}

/* M48T59 /IRQ/FT pulls low (FT at 512 Hz) while the shield drives its bus
 * line high (p.12: the pin needs a pull-up resistor). */
void test_sram_rule_open_drain_driven(void) {
    static const SramSpec s = m48t59_lines(kCs2Line);
    Bench b(s);
    b.we_write(0x1FF9, 0x00);
    b.we_write(0x1FFC, 0x41);
    for (int i = 0; i < 4; i++) {
        b.d.wait(500);
        b.d.address((uint32_t)i);
    }
    assert_only_rule(b.c, "open_drain_driven", "Memory_Datasheets/39/M48T59.pdf p.2, p.12");
}

void run_sram_tests(void) {
    RUN_TEST(test_hm6264a_read);
    RUN_TEST(test_hm6264a_read_follows_the_address);
    RUN_TEST(test_hm6264a_ce_controlled_write);
    RUN_TEST(test_hm6264a_we_controlled_write);
    RUN_TEST(test_hm6264a_retention);
    RUN_TEST(test_hm6264a_write_with_oe_low);
    RUN_TEST(test_hm6264a_cs2_low_deselects);
    RUN_TEST(test_fm16w08_read_latches_the_address);
    RUN_TEST(test_fm16w08_ce_controlled_write);
    RUN_TEST(test_fm16w08_we_controlled_write);
    RUN_TEST(test_sram_stuck_bit);
    RUN_TEST(test_sram_open_address_line);
    RUN_TEST(test_sram_rule_hv_abs);
    RUN_TEST(test_sram_rule_address_change_in_write);
#define SRAM_RUN(name) SRAM_PART_RUN(name);
    SRAM_PARTS(SRAM_RUN)
#undef SRAM_RUN
    RUN_TEST(test_m48t02_bok);
    RUN_TEST(test_m48t08_int);
    RUN_TEST(test_m48t08_e2_low_deselects);
    RUN_TEST(test_m48t59_watchdog);
    RUN_TEST(test_m48t59_watchdog_reset);
    RUN_TEST(test_m48t59_alarm);
    RUN_TEST(test_m48t59_ft);
    RUN_TEST(test_m48t59_battery_low);
    RUN_TEST(test_m48t59_power_on_defaults);
    RUN_TEST(test_fm1208_nonvolatile);
    RUN_TEST(test_fm1208_dynamic_conversion);
    RUN_TEST(test_fm1208_dynamic_power_loss);
    RUN_TEST(test_fm1608_power_cycle);
    RUN_TEST(test_fm1808_power_cycle);
    RUN_TEST(test_sram_rule_dynamic_refresh);
    RUN_TEST(test_sram_rule_oe_low_in_write);
    RUN_TEST(test_sram_rule_power_cycle);
    RUN_TEST(test_sram_rule_vcc_abs);
    RUN_TEST(test_sram_rule_open_drain_driven);
}
