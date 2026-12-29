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

/* HM6264A.pdf p.3 Truth Table: every row, CS2 on bus line 13. */
void test_hm6264a_truth_table(void) {
    TruthAdapter a;
    a.make = [] { return std::unique_ptr<Chip>(new Sram(hm6264a_cs2())); };
    a.cs2_line = kCs2Line;
    a.seed = [](Chip& c, uint32_t at, uint8_t v) { static_cast<Sram&>(c).cells[at] = v; };
    a.cell = [](Chip& c, uint32_t at) { return static_cast<Sram&>(c).cells[at]; };
    a.did = [](Chip& c) { return static_cast<Sram&>(c).writes > 0; };
    check_truth_table(hm6264a().truth, a);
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

/* Data retention: the data is kept down to VDR. VCC off is below VDR: the
 * data is lost. */
static void ref_retention(const SramSpec& s) {
    if (!s.retention) {
        return;
    }
    Bench b(s);
    b.we_write(0x10, 0x3C);
    TEST_ASSERT_EQUAL_HEX8(0x3C, b.read(0x10));
    b.d.vcc(LOGIC_LOW);
    b.d.vcc(LOGIC_HIGH);
    TEST_ASSERT_NOT_EQUAL(0x3C, b.read(0x10));
    ASSERT_CLEAN(b.c);
}

/* The power-fail protection: below VPFD (VCC off) the inputs are "don't
 * care" and the outputs are off; after VCC is back, the part stays
 * deselected for tREC. The battery keeps the data. */
static void ref_power_fail(const SramSpec& s) {
    if (!s.power_fail) {
        return;
    }
    Bench b(s);
    b.we_write(0x10, 0x3C);
    b.d.vcc(LOGIC_LOW);
    b.d.wait(s.wpt_us + 1);
    b.we_write(0x10, 0xC3);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.read(0x10), "the outputs are off below VPFD");
    b.d.vcc(LOGIC_HIGH);
    b.d.wait(s.trec_us + 1);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x3C, b.read(0x10), "the write below VPFD was ignored");
    ASSERT_CLEAN(b.c);
}

/* /CE low in tREC after VCC is back: the part stays deselected, and the
 * access breaks "tREC". */
static void ref_trec(const SramSpec& s) {
    if (!s.power_fail || !s.trec_us) {
        return;
    }
    Bench b(s);
    b.d.vcc(LOGIC_LOW);
    b.d.wait(s.wpt_us + 1);
    b.d.vcc(LOGIC_HIGH);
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
    RUN_TEST(test_##name##_retention);          \
    RUN_TEST(test_##name##_power_fail);         \
    RUN_TEST(test_##name##_trec);               \
    RUN_TEST(test_##name##_ce_low_max);         \
    RUN_TEST(test_##name##_clock_counts);       \
    RUN_TEST(test_##name##_clock_read_bit);     \
    RUN_TEST(test_##name##_clock_reserved_bit); \
    RUN_TEST(test_##name##_clock_ft)

#define SRAM_PARTS(X)                                                                                     \
    X(hm6116) X(hm62256b) X(hm628128d) X(w24010) X(ds1245ab) X(ds1245y) X(ds1220ab) X(ds1220y) X(ds1225ab) X(ds1225y)  \
    X(ds1230ab) X(ds1230y) X(ds1230w) X(bq4010) X(bq4010y) X(bq4011) X(bq4011y) X(bq4013) X(bq4013y)        \
    X(bq4014) X(bq4014y) X(m48t02) X(m48t12) X(m48t08) X(m48t18) X(m48t35) X(m48t35y) X(m48t59) X(m48t59y) \
    X(m48t128y) X(m48t128v) X(m48t512y) X(m48t512v) X(fm1208) X(fm1608) X(fm1808) X(ds1249ab) X(ds1249y)    \
    X(ds1250ab) X(ds1250y) X(bq4015y) X(m48t129y) X(m48z128y) X(m48z129y) X(m48z512y) X(w24256) X(w2464)    \
    X(m48t35ay) X(m48z35ay) X(m48z35v) X(m48z08y) X(m48z59) X(m48z59y)

#define SRAM_DEFINE(name) SRAM_PART_SELFTESTS(name, name())
SRAM_PARTS(SRAM_DEFINE)
#undef SRAM_DEFINE

/* ------------------------------------------------------------ M48T02 */

/* p.10: with a low battery, the first write after power-up is blocked, and
 * the flag clears. */
void test_m48t02_bok(void) {
    Bench b(m48t02());
    b.c.battery_low = true;
    b.d.vcc(LOGIC_LOW);
    b.d.vcc(LOGIC_HIGH);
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
    b.d.vcc(LOGIC_LOW);
    TEST_ASSERT_TRUE(b.c.int_low());
    b.d.vcc(LOGIC_HIGH);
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
    b.d.vcc(LOGIC_LOW);
    b.d.vcc(LOGIC_HIGH);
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
    b.d.vcc(LOGIC_LOW);
    b.d.vcc(LOGIC_HIGH);
    b.d.wait(m48t59().trec_us + 1);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x1FF7));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x1FF6));
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x1FFC));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x1FF8) & 0xC0);
    ASSERT_CLEAN(b.c);
}

/* ---------------------------------------------------------- M48T129Y */

/* The M48T129Y with /RST on line 21 and IRQ/FT on line 20 (socket_lines()). */
static const SramSpec& m48t129y_lines() {
    static const SramSpec s = socket_lines(m48t129y());
    return s;
}

/* p.18: RST is low for tREC after VCC passes VPFD (max). */
void test_m48t129y_power_on_reset(void) {
    Bench b(m48t129y_lines());
    b.d.vcc(LOGIC_LOW);
    b.d.vcc(LOGIC_HIGH);
    TEST_ASSERT_TRUE(b.c.rst_low(b.d.t));
    b.d.wait(m48t129y().trec_us + 1);
    TEST_ASSERT_FALSE(b.c.rst_low(b.d.t));
    ASSERT_CLEAN(b.c);
}

/* p.17: WDS = 0, multiplier 1, 1/16 s: after 62.5 ms WDF is set and
 * IRQ/FT goes low; a read of the flags (1FFF0h) clears it. */
void test_m48t129y_watchdog(void) {
    Bench b(m48t129y_lines());
    b.we_write(0x1FFF7, 0x04);
    b.d.wait(62501);
    b.d.address(0);
    TEST_ASSERT_TRUE(b.c.irq_low(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x1FFF0) & 0x80);
    TEST_ASSERT_FALSE(b.c.irq_low(b.d.t));
    ASSERT_CLEAN(b.c);
}

/* p.17: WDS = 1: a RST pulse, and the watchdog register goes to 0. */
void test_m48t129y_watchdog_reset(void) {
    Bench b(m48t129y_lines());
    b.we_write(0x1FFF7, 0x84);
    b.d.wait(62501);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x1FFF7));
    TEST_ASSERT_TRUE(b.c.rst_low(b.d.t));
    b.d.wait(m48t129y().rst_pulse_us);
    TEST_ASSERT_FALSE(b.c.rst_low(b.d.t));
    ASSERT_CLEAN(b.c);
}

/* p.16 Table 6: RPT5-RPT1 = 11110 is once per minute (the seconds match).
 * AFE = 1: AF and IRQ/FT at the match; a read of the flags clears both. */
void test_m48t129y_alarm(void) {
    Bench b(m48t129y_lines());
    b.we_write(0x1FFF2, 0x05);      /* RPT1 = 0, alarm seconds 05 */
    b.we_write(0x1FFF3, 0x80);      /* RPT2 */
    b.we_write(0x1FFF4, 0x80);      /* RPT3 */
    b.we_write(0x1FFF5, 0xC0);      /* RPT4, RPT5 */
    b.we_write(0x1FFF6, 0x80);      /* AFE */
    b.we_write(0x1FFF9, 0x00);      /* ST = 0, seconds 00 */
    b.d.wait(4000001);
    b.d.address(0);
    TEST_ASSERT_FALSE_MESSAGE(b.c.irq_low(b.d.t), "no match before second 05");
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x1FFF0) & 0x40);
    b.d.wait(1000000);
    b.d.address(0);
    TEST_ASSERT_TRUE_MESSAGE(b.c.irq_low(b.d.t), "AFE: the alarm pulls IRQ/FT low");
    TEST_ASSERT_EQUAL_HEX8(0x40, b.read(0x1FFF0) & 0x40);
    TEST_ASSERT_FALSE(b.c.irq_low(b.d.t));
    ASSERT_CLEAN(b.c);
}

/* p.13 Table 5, p.16 Table 6: RPT5-RPT1 = 00000 sets AF once per year, on
 * a match of the alarm month, date, hours, minutes and seconds. 10000 sets
 * AF once per month: the alarm month is not compared. */
static bool m48t129y_alarm_at(uint8_t alarm_date, uint8_t alarm_month) {
    Bench b(m48t129y_lines());
    b.we_write(0x1FFF8, 0x80); /* W = 1 */
    b.we_write(0x1FFF9, 0x00); /* ST = 0, seconds 00 */
    b.we_write(0x1FFFA, 0x00);
    b.we_write(0x1FFFB, 0x00);
    b.we_write(0x1FFFD, 0x15); /* date 15 */
    b.we_write(0x1FFFE, 0x06); /* month 06 */
    b.we_write(0x1FFF8, 0x00); /* W = 0: the counters load */
    b.we_write(0x1FFF2, 0x01); /* RPT1 = 0, alarm seconds 01 */
    b.we_write(0x1FFF3, 0x00); /* RPT2 = 0 */
    b.we_write(0x1FFF4, 0x00); /* RPT3 = 0 */
    b.we_write(0x1FFF5, alarm_date);
    b.we_write(0x1FFF6, alarm_month);
    b.d.wait(1000001);
    b.d.address(0);
    const bool af = (b.read(0x1FFF0) & 0x40) != 0;
    ASSERT_CLEAN(b.c);
    return af;
}

void test_m48t129y_alarm_once_per_year(void) {
    TEST_ASSERT_TRUE_MESSAGE(m48t129y_alarm_at(0x15, 0x06), "00000: month 06 matches");
    TEST_ASSERT_FALSE_MESSAGE(m48t129y_alarm_at(0x15, 0x07), "00000: month 07 does not match");
    TEST_ASSERT_FALSE_MESSAGE(m48t129y_alarm_at(0x16, 0x06), "00000: date 16 does not match");
}

void test_m48t129y_alarm_once_per_month(void) {
    TEST_ASSERT_TRUE_MESSAGE(m48t129y_alarm_at(0x55, 0x07), "10000: the month is not compared");
    TEST_ASSERT_FALSE_MESSAGE(m48t129y_alarm_at(0x56, 0x06), "10000: date 16 does not match");
}

/* p.14: ST = 0, FT = 1, AFE = 0 and the watchdog register 0: IRQ/FT toggles
 * at 512 Hz. */
void test_m48t129y_ft(void) {
    Bench b(m48t129y_lines());
    b.we_write(0x1FFF9, 0x00);
    b.we_write(0x1FFFC, 0x41);
    const bool l1 = b.c.irq_low(b.d.t);
    b.d.wait(977);
    TEST_ASSERT_NOT_EQUAL(l1, b.c.irq_low(b.d.t));
    ASSERT_CLEAN(b.c);
}

/* p.18: BL (D4 of 1FFF0h) is set at power-up when the battery is low. */
void test_m48t129y_battery_low(void) {
    Bench b(m48t129y());
    b.c.battery_low = true;
    b.d.vcc(LOGIC_LOW);
    b.d.vcc(LOGIC_HIGH);
    b.d.wait(m48t129y().trec_us + 1);
    TEST_ASSERT_EQUAL_HEX8(0x10, b.read(0x1FFF0) & 0x10);
    ASSERT_CLEAN(b.c);
}

/* p.18: the power-on defaults: W, R, FT, the watchdog, AFE and ABE go to 0. */
void test_m48t129y_power_on_defaults(void) {
    Bench b(m48t129y());
    b.we_write(0x1FFF7, 0x7F);
    b.we_write(0x1FFF6, 0xA0);
    b.we_write(0x1FFFC, 0x41);
    b.we_write(0x1FFF8, 0xC0);
    b.d.vcc(LOGIC_LOW);
    b.d.vcc(LOGIC_HIGH);
    b.d.wait(m48t129y().trec_us + 1);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x1FFF7));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x1FFF6) & 0xA0);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x1FFFC));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x1FFF8) & 0xC0);
    ASSERT_CLEAN(b.c);
}

/* --------------------------------------------- M48T35AY, M48Z35AY */

/* With a low battery, the first write after power-up is blocked, and the
 * flag clears. */
static void ref_bok(const SramSpec& s) {
    Bench b(s);
    b.c.battery_low = true;
    b.d.vcc(LOGIC_LOW);
    b.d.vcc(LOGIC_HIGH);
    b.d.wait(s.trec_us + 1);
    b.we_write(0x10, 0x11);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.read(0x10), "the first write is blocked");
    b.we_write(0x10, 0x11);
    TEST_ASSERT_EQUAL_HEX8(0x11, b.read(0x10));
    ASSERT_CLEAN(b.c);
}

/* M48T35AY.pdf p.13 Figure 11. */
void test_m48t35ay_bok(void) {
    ref_bok(m48t35ay());
}

/* M48Z35AY.pdf p.12 Figure 11. */
void test_m48z35ay_bok(void) {
    ref_bok(m48z35ay());
}

/* M48T35AY.pdf p.15 Table 11: with CEB = 1, CB toggles when the year rolls
 * over from 99 to 00. CEB is written without W. */
void test_m48t35ay_century(void) {
    const SramSpec& s = m48t35ay();
    Bench b(s);
    const uint32_t tb = s.size - 8;
    b.we_write(tb + 1, 0x00); /* ST = 0 */
    b.we_write(tb, 0x80);     /* W */
    const uint8_t t[8] = {0x80, 0x59, 0x59, 0x23, 0x07, 0x31, 0x12, 0x99};
    for (uint32_t i = 1; i < 8; i++) {
        b.we_write(tb + i, t[i]);
    }
    b.we_write(tb, 0x00);
    b.we_write(tb + 4, 0x27); /* CEB with W = 0 */
    b.d.wait(1000001);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x31, b.read(tb + 4), "CEB set, CB toggled to 1, day 1");
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(tb + 7));
    ASSERT_CLEAN(b.c);
}

/* -------------------------------------------------------------- M48Z59 */

/* M48Z59.pdf p.2 Figure 2A: E2 on pin 26 (line 13), RST on pin 1 (socket
 * 3, line 15). */
static const SramSpec& m48z59_lines() {
    static const SramSpec s = socket_lines(m48z59());
    return s;
}
static const SramSpec& m48z59y_lines() {
    static const SramSpec s = socket_lines(m48z59y());
    return s;
}

/* M48Z59.pdf p.5 Table 8, p.9: RST is low for tREC after VCC passes VPFD. */
void test_m48z59_rst(void) {
    Bench b(m48z59_lines());
    TEST_ASSERT_FALSE(b.c.rst_low(b.d.t));
    b.d.vcc(LOGIC_LOW);
    b.d.vcc(LOGIC_HIGH);
    TEST_ASSERT_TRUE(b.c.rst_low(b.d.t));
    b.d.wait(m48z59().trec_us + 1);
    TEST_ASSERT_FALSE(b.c.rst_low(b.d.t));
    ASSERT_CLEAN(b.c);
}

/* M48Z59.pdf p.1, p.9: RST is an open-drain output. RST pulls low while the
 * shield drives pin 1 (line 15) high. */
void test_sram_rule_open_drain_driven_rst(void) {
    Bench b(m48z59_lines());
    b.d.vcc(LOGIC_LOW);
    b.d.vcc(LOGIC_HIGH);
    b.d.lines((1u << kCs2Line) | (1u << 15));
    b.d.address(0);
    assert_only_rule(b.c, "open_drain_driven", "Memory_Datasheets/47/M48Z59.pdf p.1, p.9");
}

/* M48Z59.pdf p.2 Table 3: E2 low deselects; no write. */
void test_m48z59_e2_low_deselects(void) {
    Bench b(m48z59_lines());
    b.d.lines(0);
    b.d.write(0x10, 0x00);
    TEST_ASSERT_EQUAL_UINT32(0, b.c.writes);
    ASSERT_CLEAN(b.c);
}

/* --------------------------------------------------------------- W2464 */

/* W2464.pdf p.1: CS2 on pin 26 (line 13). */
static const SramSpec& w2464_lines() {
    static const SramSpec s = socket_lines(w2464());
    return s;
}

/* W2464.pdf p.2 Truth Table: CS2 low, not selected; no write, outputs off. */
void test_w2464_cs2_low_deselects(void) {
    Bench b(w2464_lines());
    b.d.lines(0);
    b.d.write(0x10, 0x00);
    TEST_ASSERT_EQUAL_UINT32(0, b.c.writes);
    b.c.cells[0x10] = 0x42;
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.read(0x10), "the bus floats");
    ASSERT_CLEAN(b.c);
}

/* ---------------------------------------------------------- M48Z129Y */

/* p.4 Table 1, p.9, p.12: RST low for tREC after the power-up. p.1, p.4: BL
 * low while the battery is low. */
void test_m48z129y_rst_and_bl(void) {
    static const SramSpec s = socket_lines(m48z129y());
    Bench b(s);
    TEST_ASSERT_FALSE(b.c.bl_low());
    b.c.battery_low = true;
    b.d.vcc(LOGIC_LOW);
    b.d.vcc(LOGIC_HIGH);
    TEST_ASSERT_TRUE(b.c.rst_low(b.d.t));
    TEST_ASSERT_TRUE(b.c.bl_low());
    b.d.wait(m48z129y().trec_us + 1);
    TEST_ASSERT_FALSE(b.c.rst_low(b.d.t));
    ASSERT_CLEAN(b.c);
}

/* p.4 Table 1: BL is an open-drain output. BL pulls low while the shield
 * drives pin 30 (line 20) high. */
void test_sram_rule_open_drain_driven_bl(void) {
    static const SramSpec s = socket_lines(m48z129y());
    Bench b(s);
    b.c.battery_low = true;
    b.d.vcc(LOGIC_LOW);
    b.d.vcc(LOGIC_HIGH);
    b.d.wait(m48z129y().trec_us + 1);
    b.d.lines(1u << 20);
    b.d.address(0);
    assert_only_rule(b.c, "open_drain_driven", "Memory_Datasheets/47/M48Z129Y.pdf p.4 Table 1");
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
    b.d.vcc(LOGIC_LOW);
    b.d.vcc(LOGIC_HIGH);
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
    b.d.vcc(LOGIC_LOW);
    b.d.wait(1);
    b.d.vcc(LOGIC_HIGH);
    ASSERT_CLEAN(b.c);
}

void test_fm1608_power_cycle(void) { ref_power_cycle(fm1608()); }
void test_fm1808_power_cycle(void) { ref_power_cycle(fm1808()); }

/* VDD off and back in the same us: less than tPOFF at 0 V. */
void test_sram_rule_power_cycle(void) {
    Bench b(fm1608());
    b.d.vcc(LOGIC_LOW);
    b.d.vcc(LOGIC_HIGH);
    assert_only_rule(b.c, "power_cycle", "Memory_Datasheets/40/FM1608.pdf p.8");
}

/* The first power-up of a part in the socket is not a power cycle: the part
 * was at 0 V before it. The first pin state has VCC off, the next has VCC on
 * at the same time. */
void test_fm1608_first_power_up_is_not_a_power_cycle(void) {
    Sram c(fm1608());
    Pins p{};
    p.vcc = LOGIC_LOW;
    p.vpp = LOGIC_LOW;
    p.a9 = LOGIC_LOW;
    p.oe = LOGIC_HIGH;
    p.data = 0xFF;
    c.pins(p, 0);
    p.vcc = LOGIC_HIGH;
    c.pins(p, 0);
    ASSERT_CLEAN(c);
}

/* ------------------------------------------------- the other rules */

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

/* ------------------------------------------------- the truth tables */

/* The adapter of a part: the select lines of the spec (CS2, E2, D/NV), the
 * cell store, and the count of the stored bytes as the result of a write. */
static TruthAdapter sram_truth(const SramSpec& s, uint64_t step_us, uint64_t pulse_us) {
    TruthAdapter a;
    const SramSpec* sp = &s;
    a.make = [sp] { return std::unique_ptr<Chip>(new Sram(*sp)); };
    a.cs2_line = s.cs2_line;
    a.aux_line = s.dnv_line;
    a.step_us = step_us;
    a.pulse_us = pulse_us;
    /* A row with VCC off: the time to the write protection (BQ401x tWPT,
     * M48T08 tPFX max; 0 for the other parts). */
    a.vcc_off_us = s.wpt_us;
    a.seed = [](Chip& c, uint32_t at, uint8_t v) {
        Sram& r = static_cast<Sram&>(c);
        r.cells[at % r.cells.size()] = v;
    };
    a.cell = [](Chip& c, uint32_t at) {
        Sram& r = static_cast<Sram&>(c);
        return r.cells[at % r.cells.size()];
    };
    a.did = [](Chip& c) { return static_cast<Sram&>(c).writes > 0; };
    return a;
}

/* A static RAM or an NV SRAM: each setup, hold and pulse time is in ns, so
 * 10 us between two pin changes and a 1 us pulse are longer than every
 * minimum. The parts have no maximum. */
#define SRAM_TRUTH_TEST(name, SPEC)                                                                    \
    void test_##name##_truth_table(void) { check_truth_table((SPEC).truth, sram_truth(SPEC, 10, 1)); }

/* An F-RAM: tCA max is 10,000 ns (FM1208 p.6, FM1608 p.8, FM1808 p.8), so
 * 1 us steps keep /CE low for less than 10 us. tWP and tCA min are below
 * 1 us. */
#define FRAM_TRUTH_TEST(name, SPEC)                                                                   \
    void test_##name##_truth_table(void) { check_truth_table((SPEC).truth, sram_truth(SPEC, 1, 1)); }

/* HM628128D p.3: CS2 on pin 30, here on bus line 13. */
static const SramSpec& hm628128d_cs2() {
    static SramSpec s = [] {
        SramSpec e = hm628128d();
        e.cs2_line = kCs2Line;
        return e;
    }();
    return s;
}

/* W24010 p.1: CS2 on pin 30, here on bus line 13. */
static const SramSpec& w24010_cs2() {
    static SramSpec s = [] {
        SramSpec e = w24010();
        e.cs2_line = kCs2Line;
        return e;
    }();
    return s;
}

/* M48T08.pdf p.4: E2 on pin 26, here on bus line 13. */
static const SramSpec& m48t08_e2() {
    static const SramSpec s = m48t08_lines(-1);
    return s;
}
static const SramSpec& m48t18_e2() {
    static SramSpec s = [] {
        SramSpec e = m48t18();
        e.cs2_line = kCs2Line;
        return e;
    }();
    return s;
}

FRAM_TRUTH_TEST(fm16w08, fm16w08())
SRAM_TRUTH_TEST(hm6116, hm6116())
SRAM_TRUTH_TEST(hm62256b, hm62256b())
SRAM_TRUTH_TEST(hm628128d, hm628128d_cs2())
SRAM_TRUTH_TEST(w24010, w24010_cs2())
SRAM_TRUTH_TEST(ds1245ab, ds1245ab())
SRAM_TRUTH_TEST(ds1245y, ds1245y())
SRAM_TRUTH_TEST(ds1220ab, ds1220ab())
SRAM_TRUTH_TEST(ds1220y, ds1220y())
SRAM_TRUTH_TEST(ds1225ab, ds1225ab())
SRAM_TRUTH_TEST(ds1225y, ds1225y())
SRAM_TRUTH_TEST(ds1230ab, ds1230ab())
SRAM_TRUTH_TEST(ds1230y, ds1230y())
SRAM_TRUTH_TEST(ds1230w, ds1230w())
SRAM_TRUTH_TEST(bq4010, bq4010())
SRAM_TRUTH_TEST(bq4010y, bq4010y())
SRAM_TRUTH_TEST(bq4011, bq4011())
SRAM_TRUTH_TEST(bq4011y, bq4011y())
SRAM_TRUTH_TEST(bq4013, bq4013())
SRAM_TRUTH_TEST(bq4013y, bq4013y())
SRAM_TRUTH_TEST(bq4014, bq4014())
SRAM_TRUTH_TEST(bq4014y, bq4014y())
SRAM_TRUTH_TEST(m48t02, m48t02())
SRAM_TRUTH_TEST(m48t12, m48t12())
SRAM_TRUTH_TEST(m48t08, m48t08_e2())
SRAM_TRUTH_TEST(m48t18, m48t18_e2())
SRAM_TRUTH_TEST(m48t35, m48t35())
SRAM_TRUTH_TEST(m48t35y, m48t35y())
SRAM_TRUTH_TEST(m48t59, m48t59())
SRAM_TRUTH_TEST(m48t59y, m48t59y())
SRAM_TRUTH_TEST(m48t128y, m48t128y())
SRAM_TRUTH_TEST(m48t128v, m48t128v())
SRAM_TRUTH_TEST(m48t512y, m48t512y())
SRAM_TRUTH_TEST(m48t512v, m48t512v())
SRAM_TRUTH_TEST(ds1249ab, ds1249ab())
SRAM_TRUTH_TEST(ds1249y, ds1249y())
SRAM_TRUTH_TEST(ds1250ab, ds1250ab())
SRAM_TRUTH_TEST(ds1250y, ds1250y())
SRAM_TRUTH_TEST(bq4015y, bq4015y())
SRAM_TRUTH_TEST(m48t129y, m48t129y())
SRAM_TRUTH_TEST(m48z128y, m48z128y())
SRAM_TRUTH_TEST(m48z129y, m48z129y())
SRAM_TRUTH_TEST(m48z512y, m48z512y())
SRAM_TRUTH_TEST(w24256, w24256())
SRAM_TRUTH_TEST(w2464, w2464_lines())
SRAM_TRUTH_TEST(m48t35ay, m48t35ay())
SRAM_TRUTH_TEST(m48z35ay, m48z35ay())
SRAM_TRUTH_TEST(m48z35v, m48z35v())
SRAM_TRUTH_TEST(m48z08y, m48z08y())
SRAM_TRUTH_TEST(m48z59, m48z59_lines())
SRAM_TRUTH_TEST(m48z59y, m48z59y_lines())
FRAM_TRUTH_TEST(fm1208, fm1208_dnv())
FRAM_TRUTH_TEST(fm1608, fm1608())
FRAM_TRUTH_TEST(fm1808, fm1808())

#undef SRAM_TRUTH_TEST
#undef FRAM_TRUTH_TEST

/* ------------------------------------------------------ the pinouts */

/* Each spec with a DIP pinout: the pinout has every pin once (A0..An-1 of
 * the size, DQ0..DQ7, /CE, /OE, /WE, VCC, GND), and the pins of the
 * spec's functions: a CS2 column in the truth table and a CS2 (E2) pin,
 * a D/NV column and the DNV pin, an FT output and the IRQ/FT pin, a reset
 * output and the RST pin, an open-drain cite and an open-drain pin (INT,
 * RST, IRQ/FT, BL). */
static void assert_pinout_agrees(const SramSpec& s) {
    const Pinout& p = s.pinout;
    if (!p.cite) {
        return;
    }
    char m[200];
    snprintf(m, sizeof(m), "%s: %s", s.part, p.cite);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(p.pins, (uint8_t)p.pin.size(), m);
    uint8_t bits = 0;
    while (((uint32_t)1 << bits) < s.size) bits++;
    for (int a = 0; a < 24; a++) {
        int count = 0;
        for (const std::string& n : p.pin) count += address_bit(n) == a ? 1 : 0;
        TEST_ASSERT_EQUAL_INT_MESSAGE(a < bits ? 1 : 0, count, (std::string(m) + ": A" + std::to_string(a)).c_str());
    }
    for (int d = 0; d < 8; d++) {
        int count = 0;
        for (const std::string& n : p.pin) count += numbered_token(n, "DQ") == d ? 1 : 0;
        TEST_ASSERT_EQUAL_INT_MESSAGE(1, count, (std::string(m) + ": DQ" + std::to_string(d)).c_str());
    }
    for (const char* t : {"CE", "OE", "WE", "VCC", "GND"}) {
        TEST_ASSERT_NOT_EQUAL_MESSAGE(0, pin_with(p, t), (std::string(m) + ": no " + t).c_str());
    }
    bool cs2_column = false;
    bool aux_column = false;
    for (const TruthRow& r : s.truth.rows) {
        cs2_column = cs2_column || r.cs2 != T::X;
        aux_column = aux_column || r.aux != T::X;
    }
    TEST_ASSERT_EQUAL_MESSAGE(cs2_column, pin_with(p, "CS2") != 0, (std::string(m) + ": CS2").c_str());
    TEST_ASSERT_EQUAL_MESSAGE(aux_column, pin_with(p, "DNV") != 0, (std::string(m) + ": D/NV").c_str());
    TEST_ASSERT_EQUAL_MESSAGE(s.refresh_us != 0, pin_with(p, "DNV") != 0, (std::string(m) + ": D/NV").c_str());
    TEST_ASSERT_EQUAL_MESSAGE(s.clock.ft == ClockSpec::FT_PIN, pin_with(p, "FT") != 0, (std::string(m) + ": FT").c_str());
    TEST_ASSERT_EQUAL_MESSAGE(s.rst_out, pin_with(p, "RST") != 0, (std::string(m) + ": RST").c_str());
    const bool open_drain = pin_with(p, "INT") || pin_with(p, "RST") || pin_with(p, "IRQ") || pin_with(p, "BL");
    TEST_ASSERT_EQUAL_MESSAGE(s.cite_od != nullptr, open_drain, (std::string(m) + ": open drain").c_str());
}

void test_sram_pinouts_agree_with_the_specs(void) {
    assert_pinout_agrees(hm6264a());
    assert_pinout_agrees(fm16w08());
#define SRAM_PINOUT(name) assert_pinout_agrees(name());
    SRAM_PARTS(SRAM_PINOUT)
#undef SRAM_PINOUT
}

/* The pins that the spec comments name, and the socket lines that the
 * firmware suite gives the model (socket_lines()). */
void test_sram_special_pins_match_the_pinouts(void) {
    /* HM6264A.pdf p.2: CS2 on pin 26, socket 28, line 13. */
    TEST_ASSERT_EQUAL_UINT8(26, pin_with(hm6264a().pinout, "CS2"));
    TEST_ASSERT_EQUAL_INT(13, socket_lines(hm6264a()).cs2_line);
    /* HM628128D.pdf p.3: CS2 on pin 30, socket 30, line 20. */
    TEST_ASSERT_EQUAL_UINT8(30, pin_with(hm628128d().pinout, "CS2"));
    TEST_ASSERT_EQUAL_INT(20, socket_lines(hm628128d()).cs2_line);
    /* W24010.pdf p.1: CS2 on pin 30, socket 30, line 20. */
    TEST_ASSERT_EQUAL_UINT8(30, pin_with(w24010().pinout, "CS2"));
    TEST_ASSERT_EQUAL_INT(20, socket_lines(w24010()).cs2_line);
    /* M48T08.pdf p.4: E2 on pin 26 (line 13), /INT on pin 1 (socket 3,
     * line 15). */
    for (const SramSpec* e : {&m48t08(), &m48t18()}) {
        TEST_ASSERT_EQUAL_UINT8(26, pin_with(e->pinout, "CS2"));
        TEST_ASSERT_EQUAL_UINT8(1, pin_with(e->pinout, "INT"));
        const SramSpec l = socket_lines(*e);
        TEST_ASSERT_EQUAL_INT(13, l.cs2_line);
        TEST_ASSERT_EQUAL_INT(15, l.int_line);
        TEST_ASSERT_EQUAL_INT(-1, l.irq_line);
        TEST_ASSERT_EQUAL_INT(-1, l.rst_line);
    }
    /* M48T59.pdf p.2: /RST on pin 1 (line 15), /IRQ/FT on pin 26 (line
     * 13). */
    for (const SramSpec* e : {&m48t59(), &m48t59y()}) {
        TEST_ASSERT_EQUAL_UINT8(1, pin_with(e->pinout, "RST"));
        TEST_ASSERT_EQUAL_UINT8(26, pin_with(e->pinout, "IRQ"));
        TEST_ASSERT_EQUAL_UINT8(26, pin_with(e->pinout, "FT"));
        const SramSpec l = socket_lines(*e);
        TEST_ASSERT_EQUAL_INT(15, l.rst_line);
        TEST_ASSERT_EQUAL_INT(13, l.irq_line);
        TEST_ASSERT_EQUAL_INT(-1, l.cs2_line);
        TEST_ASSERT_EQUAL_INT(-1, l.int_line);
    }
    /* FM1208.pdf p.1: pin 19 NC, D/NV on pin 22 (24-pin: socket 26, line
     * 9). */
    TEST_ASSERT_EQUAL_UINT8(19, pin_with(fm1208().pinout, "NC"));
    TEST_ASSERT_EQUAL_UINT8(22, pin_with(fm1208().pinout, "DNV"));
    TEST_ASSERT_EQUAL_INT(9, socket_lines(fm1208()).dnv_line);
    /* M48T512Y.pdf p.3: A18 on pin 1, A17 on pin 30. */
    for (const SramSpec* e : {&m48t512y(), &m48t512v()}) {
        TEST_ASSERT_EQUAL_UINT8(1, pin_with(e->pinout, "A18"));
        TEST_ASSERT_EQUAL_UINT8(30, pin_with(e->pinout, "A17"));
    }
    /* M48T129Y.pdf p.6 Figure 2: RST on pin 1 (line 21), IRQ/FT on pin 30
     * (line 20). M48Z129Y.pdf p.4 Figure 3: RST on pin 1, BL on pin 30. */
    TEST_ASSERT_EQUAL_UINT8(1, pin_with(m48t129y().pinout, "RST"));
    TEST_ASSERT_EQUAL_UINT8(30, pin_with(m48t129y().pinout, "IRQ"));
    TEST_ASSERT_EQUAL_UINT8(30, pin_with(m48t129y().pinout, "FT"));
    TEST_ASSERT_EQUAL_INT(21, socket_lines(m48t129y()).rst_line);
    TEST_ASSERT_EQUAL_INT(20, socket_lines(m48t129y()).irq_line);
    TEST_ASSERT_EQUAL_INT(-1, socket_lines(m48t129y()).cs2_line);
    TEST_ASSERT_EQUAL_UINT8(1, pin_with(m48z129y().pinout, "RST"));
    TEST_ASSERT_EQUAL_UINT8(30, pin_with(m48z129y().pinout, "BL"));
    TEST_ASSERT_EQUAL_INT(21, socket_lines(m48z129y()).rst_line);
    TEST_ASSERT_EQUAL_INT(20, socket_lines(m48z129y()).bl_line);
    TEST_ASSERT_EQUAL_INT(-1, socket_lines(m48z129y()).irq_line);
    /* A18 on pin 1, A17 on pin 30: BQ4015.pdf p.1, DS1250Y-AB.pdf p.1,
     * M48Z512.pdf p.2. DS1249Y-AB.pdf p.1 and M48Z128.pdf p.6: pin 1 NC. */
    for (const SramSpec* e : {&bq4015y(), &ds1250ab(), &m48z512y()}) {
        TEST_ASSERT_EQUAL_UINT8(1, pin_with(e->pinout, "A18"));
        TEST_ASSERT_EQUAL_UINT8(30, pin_with(e->pinout, "A17"));
    }
    TEST_ASSERT_EQUAL_UINT8(30, pin_with(ds1249ab().pinout, "A17"));
    TEST_ASSERT_EQUAL_INT(-1, socket_lines(ds1249ab()).cs2_line);
    TEST_ASSERT_EQUAL_INT(-1, socket_lines(m48z128y()).cs2_line);
    /* DS1245Y-AB.pdf p.1: pin 30 is NC (no CS2). FM16W08.pdf p.3: pin 26
     * is NC; the part has no DIP package. */
    TEST_ASSERT_EQUAL_INT(-1, socket_lines(ds1245ab()).cs2_line);
    /* M48Z59.pdf p.2 Figure 2A: RST on pin 1 (line 15), E2 on pin 26 (line
     * 13). W2464.pdf p.1: CS2 on pin 26. M48Z08Y.pdf p.4 Figure 4: pins 1
     * and 26 NC. */
    for (const SramSpec* e : {&m48z59(), &m48z59y()}) {
        TEST_ASSERT_EQUAL_UINT8(1, pin_with(e->pinout, "RST"));
        TEST_ASSERT_EQUAL_UINT8(26, pin_with(e->pinout, "CS2"));
        TEST_ASSERT_EQUAL_INT(15, socket_lines(*e).rst_line);
        TEST_ASSERT_EQUAL_INT(13, socket_lines(*e).cs2_line);
    }
    TEST_ASSERT_EQUAL_UINT8(26, pin_with(w2464().pinout, "CS2"));
    TEST_ASSERT_EQUAL_INT(13, socket_lines(w2464()).cs2_line);
    TEST_ASSERT_EQUAL_INT(-1, socket_lines(m48z08y()).cs2_line);
    TEST_ASSERT_EQUAL_INT(-1, socket_lines(w24256()).cs2_line);
    TEST_ASSERT_NULL(fm16w08().pinout.cite);
    TEST_ASSERT_EQUAL_INT(-1, socket_lines(fm16w08()).cs2_line);
}

void run_sram_tests(void) {
    RUN_TEST(test_hm6264a_read);
    RUN_TEST(test_hm6264a_read_follows_the_address);
    RUN_TEST(test_hm6264a_ce_controlled_write);
    RUN_TEST(test_hm6264a_we_controlled_write);
    RUN_TEST(test_hm6264a_retention);
    RUN_TEST(test_hm6264a_write_with_oe_low);
    RUN_TEST(test_hm6264a_cs2_low_deselects);
    RUN_TEST(test_hm6264a_truth_table);
    RUN_TEST(test_fm16w08_read_latches_the_address);
    RUN_TEST(test_fm16w08_ce_controlled_write);
    RUN_TEST(test_fm16w08_we_controlled_write);
    RUN_TEST(test_sram_stuck_bit);
    RUN_TEST(test_sram_open_address_line);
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
    RUN_TEST(test_m48t129y_power_on_reset);
    RUN_TEST(test_m48t129y_watchdog);
    RUN_TEST(test_m48t129y_watchdog_reset);
    RUN_TEST(test_m48t129y_alarm);
    RUN_TEST(test_m48t129y_alarm_once_per_year);
    RUN_TEST(test_m48t129y_alarm_once_per_month);
    RUN_TEST(test_m48t129y_ft);
    RUN_TEST(test_m48t129y_battery_low);
    RUN_TEST(test_m48t129y_power_on_defaults);
    RUN_TEST(test_m48t35ay_bok);
    RUN_TEST(test_m48z35ay_bok);
    RUN_TEST(test_m48t35ay_century);
    RUN_TEST(test_m48z59_rst);
    RUN_TEST(test_sram_rule_open_drain_driven_rst);
    RUN_TEST(test_m48z59_e2_low_deselects);
    RUN_TEST(test_w2464_cs2_low_deselects);
    RUN_TEST(test_m48z129y_rst_and_bl);
    RUN_TEST(test_sram_rule_open_drain_driven_bl);
    RUN_TEST(test_fm1208_nonvolatile);
    RUN_TEST(test_fm1208_dynamic_conversion);
    RUN_TEST(test_fm1208_dynamic_power_loss);
    RUN_TEST(test_fm1608_power_cycle);
    RUN_TEST(test_fm1808_power_cycle);
    RUN_TEST(test_sram_rule_dynamic_refresh);
    RUN_TEST(test_sram_rule_oe_low_in_write);
    RUN_TEST(test_sram_rule_power_cycle);
    RUN_TEST(test_fm1608_first_power_up_is_not_a_power_cycle);
    RUN_TEST(test_sram_rule_open_drain_driven);
    RUN_TEST(test_fm16w08_truth_table);
    RUN_TEST(test_hm6116_truth_table);
    RUN_TEST(test_hm62256b_truth_table);
    RUN_TEST(test_hm628128d_truth_table);
    RUN_TEST(test_w24010_truth_table);
    RUN_TEST(test_ds1245ab_truth_table);
    RUN_TEST(test_ds1245y_truth_table);
    RUN_TEST(test_ds1220ab_truth_table);
    RUN_TEST(test_ds1220y_truth_table);
    RUN_TEST(test_ds1225ab_truth_table);
    RUN_TEST(test_ds1225y_truth_table);
    RUN_TEST(test_ds1230ab_truth_table);
    RUN_TEST(test_ds1230y_truth_table);
    RUN_TEST(test_ds1230w_truth_table);
    RUN_TEST(test_bq4010_truth_table);
    RUN_TEST(test_bq4010y_truth_table);
    RUN_TEST(test_bq4011_truth_table);
    RUN_TEST(test_bq4011y_truth_table);
    RUN_TEST(test_bq4013_truth_table);
    RUN_TEST(test_bq4013y_truth_table);
    RUN_TEST(test_bq4014_truth_table);
    RUN_TEST(test_bq4014y_truth_table);
    RUN_TEST(test_m48t02_truth_table);
    RUN_TEST(test_m48t12_truth_table);
    RUN_TEST(test_m48t08_truth_table);
    RUN_TEST(test_m48t18_truth_table);
    RUN_TEST(test_m48t35_truth_table);
    RUN_TEST(test_m48t35y_truth_table);
    RUN_TEST(test_m48t59_truth_table);
    RUN_TEST(test_m48t59y_truth_table);
    RUN_TEST(test_m48t128y_truth_table);
    RUN_TEST(test_m48t128v_truth_table);
    RUN_TEST(test_m48t512y_truth_table);
    RUN_TEST(test_m48t512v_truth_table);
    RUN_TEST(test_ds1249ab_truth_table);
    RUN_TEST(test_ds1249y_truth_table);
    RUN_TEST(test_ds1250ab_truth_table);
    RUN_TEST(test_ds1250y_truth_table);
    RUN_TEST(test_bq4015y_truth_table);
    RUN_TEST(test_m48t129y_truth_table);
    RUN_TEST(test_m48z128y_truth_table);
    RUN_TEST(test_m48z129y_truth_table);
    RUN_TEST(test_m48z512y_truth_table);
    RUN_TEST(test_w24256_truth_table);
    RUN_TEST(test_w2464_truth_table);
    RUN_TEST(test_m48t35ay_truth_table);
    RUN_TEST(test_m48z35ay_truth_table);
    RUN_TEST(test_m48z35v_truth_table);
    RUN_TEST(test_m48z08y_truth_table);
    RUN_TEST(test_m48z59_truth_table);
    RUN_TEST(test_m48z59y_truth_table);
    RUN_TEST(test_fm1208_truth_table);
    RUN_TEST(test_fm1608_truth_table);
    RUN_TEST(test_fm1808_truth_table);
    RUN_TEST(test_sram_pinouts_agree_with_the_specs);
    RUN_TEST(test_sram_special_pins_match_the_pinouts);
}
