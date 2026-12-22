/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Self-tests of the 24-pin parts from Memory_Datasheets/ (folders 27-30):
 * the EPROM model (_shared/ds_models/eprom27.h) with the specs of
 * eprom27_parts.h, and the TMS2716 model (_shared/ds_models/tms2716.h).
 *
 * A reference test does the function as the datasheet shows it: no
 * violation, and the documented result. A negative test breaks one rule: the
 * rule fires with its page.
 */

#include <unity.h>

#include "../_shared/ds_models/eprom27_parts.h"
#include "../_shared/ds_models/tms2716.h"
#include "../_shared/ds_pins.h"
#include "selftest.h"

using namespace ds;

namespace {

struct Bench {
    explicit Bench(const EpromSpec& spec) : s(spec), c(spec), d(c, spec.vpp_on_oe) {}
    const EpromSpec& s;
    Eprom27 c;
    PinDriver d;
};

const uint8_t DATA[4] = {0x12, 0x34, 0x00, 0xA5};

/* ------------------------------------------------------------------ */
/* CE/PGM active-high parts (the 2716 kind)                            */
/* ------------------------------------------------------------------ */

/* One active-high pulse on CE/PGM with /OE high: address and data, then CE
 * high for width (2716 kind: Memory_Datasheets/29/AM2716.pdf p.4, Memory_Datasheets/27/TMS2516.pdf p.7). */
void high_pulse(PinDriver& d, uint32_t a, uint8_t v, uint64_t width) {
    d.address(a);
    d.data(v);
    d.wait(2);
    d.ce(false);
    d.wait(width);
    d.ce(true);
    d.wait(2);
}

/* The verify: CE/PGM and /OE low (program verify). */
uint8_t high_verify(PinDriver& d, uint32_t a) {
    d.release();
    d.address(a);
    d.wait(2);
    d.oe(true);
    d.wait(1);
    uint8_t v = d.read();
    d.oe(false);
    d.wait(2);
    return v;
}

/* Program inhibit (CE/PGM low, /OE high), VPP up, one pulse per byte, a
 * verify of each byte, VPP back to +5 V. */
void high_program(PinDriver& d, uint16_t vpp, uint32_t start, size_t n, uint64_t width = 50000) {
    d.ce(true);
    d.oe(false);
    d.wait(2);
    d.vpp(vpp);
    d.wait(2);
    for (size_t i = 0; i < n; i++) {
        high_pulse(d, start + (uint32_t)i, DATA[i], width);
    }
    for (size_t i = 0; i < n; i++) {
        high_verify(d, start + (uint32_t)i);
    }
    d.vpp(5000);
    d.wait(2);
}

/* The fast and interactive algorithms of the active-high parts: per byte,
 * pulses of width until the verify passes, at most max; then (opw > 0) one
 * overprogram pulse per byte; then VCC = VPP = 5 V and a read of all bytes
 * (Memory_Datasheets/29/NMC27C16B.pdf p.6 Figure 1, Memory_Datasheets/29/AM2716B-AM2732B.pdf p.11). */
void high_fast(PinDriver& d, uint16_t vcc, uint16_t vpp, uint64_t width, uint64_t opw, uint32_t start, size_t n,
               int max, bool final_check = true) {
    d.vcc(vcc);
    d.ce(true);
    d.oe(false);
    d.wait(2);
    d.vpp(vpp);
    d.wait(2);
    for (size_t i = 0; i < n; i++) {
        for (int x = 0; x < max; x++) {
            high_pulse(d, start + (uint32_t)i, DATA[i], width);
            if (high_verify(d, start + (uint32_t)i) == DATA[i]) {
                break;
            }
        }
    }
    for (size_t i = 0; opw && i < n; i++) {
        high_pulse(d, start + (uint32_t)i, DATA[i], opw);
    }
    d.release();
    d.vpp(5000);
    d.vcc(5000);
    d.wait(2);
    for (size_t i = 0; final_check && i < n; i++) {
        high_verify(d, start + (uint32_t)i);
    }
}

/* A read: CE/PGM and /OE low, VPP at +5 V. */
uint8_t high_read(PinDriver& d, uint32_t a) {
    d.release();
    d.address(a);
    d.ce(true);
    d.oe(true);
    d.wait(1);
    uint8_t v = d.read();
    d.oe(false);
    return v;
}

void program_and_check(const EpromSpec& s, uint16_t vpp) {
    Bench b(s);
    high_program(b.d, vpp, 0x100, 4);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x100, DATA, 4);
}

/* ------------------------------------------------------------------ */
/* /CE active-low parts with VPP on OE/VPP (the 2732 kind)             */
/* ------------------------------------------------------------------ */

/* One pulse: G high, address and data, OE/VPP to VPP, /CE low for width,
 * /CE high, VPP off after the hold (Memory_Datasheets/30/ETC2732.pdf p.8, Memory_Datasheets/30/M2732A.pdf p.6). */
void g_pulse(PinDriver& d, uint32_t a, uint8_t v, uint16_t vpp, uint64_t width, uint64_t hold = 2) {
    d.oe(false);
    d.address(a);
    d.data(v);
    d.wait(2);
    d.vpp(vpp);
    d.wait(2);
    d.ce(true);
    d.wait(width);
    d.ce(false);
    d.wait(hold);
    d.vpp(0);
}

/* The verify: OE/VPP to VIL tVR after VPP, then /CE low. */
uint8_t g_verify(PinDriver& d) {
    d.wait(2);
    d.release();
    d.oe(true);
    d.wait(2);
    d.ce(true);
    d.wait(1);
    uint8_t v = d.read();
    d.ce(false);
    d.oe(false);
    return v;
}

uint8_t g_read(PinDriver& d, uint32_t a) {
    d.release();
    d.address(a);
    d.oe(true);
    d.wait(2);
    d.ce(true);
    d.wait(1);
    uint8_t v = d.read();
    d.ce(false);
    return v;
}

void g_program_and_check(const EpromSpec& s, uint16_t vpp, uint64_t width) {
    Bench b(s);
    for (uint32_t i = 0; i < 4; i++) {
        g_pulse(b.d, 0x200 + i, DATA[i], vpp, width);
        TEST_ASSERT_EQUAL_HEX8(DATA[i], g_verify(b.d));
    }
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x200, DATA, 4);
}

/* The fast algorithms of the G/VPP parts: per byte, pulse and verify up to
 * max, then (opw > 0) one overprogram pulse per byte, then VCC 5 V and a
 * read of all bytes (Memory_Datasheets/30/NMC27C32B.pdf p.6 Figure 1). */
void g_fast(PinDriver& d, uint16_t vcc, uint16_t vpp, uint64_t width, uint64_t opw, int max, bool final_check = true) {
    d.vcc(vcc);
    d.wait(2);
    for (uint32_t i = 0; i < 4; i++) {
        for (int x = 0; x < max; x++) {
            g_pulse(d, 0x200 + i, DATA[i], vpp, width);
            if (g_verify(d) == DATA[i]) {
                break;
            }
        }
    }
    for (uint32_t i = 0; opw && i < 4; i++) {
        g_pulse(d, 0x200 + i, DATA[i], vpp, opw);
    }
    d.vcc(5000);
    d.wait(2);
    for (uint32_t i = 0; final_check && i < 4; i++) {
        g_read(d, 0x200 + i);
    }
}

}  // namespace

/* =================================================================== */
/* TMS2516                                                              */
/* =================================================================== */

void test_tms2516_program(void) { program_and_check(tms2516(), 25000); }

void test_tms2516_read(void) {
    Bench b(tms2516());
    b.c.mem[0x7FF] = 0x42;
    TEST_ASSERT_EQUAL_HEX8(0x42, high_read(b.d, 0x7FF));
    ASSERT_CLEAN(b.c);
}

void test_tms2516_program_inhibit(void) {
    Bench b(tms2516());
    b.d.ce(true); /* PD/PGM low, /CS high, VPP 25 V */
    b.d.vpp(25000);
    b.d.address(0x10);
    b.d.data(0x00);
    b.d.wait(60000);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x10]);
    ASSERT_CLEAN(b.c);
}

void test_tms2516_pulse_of_500us(void) {
    Bench b(tms2516());
    high_program(b.d, 25000, 0x100, 1, 500);
    ASSERT_ONLY_RULE(b.c, "tPW", "Memory_Datasheets/27/TMS2516.pdf p.5");
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x100]);
}

void test_tms2516_vpp_25v_in_power_down(void) {
    Bench b(tms2516());
    b.d.oe(true); /* /CS low, PD/PGM high */
    b.d.vpp(25000);
    ASSERT_ONLY_RULE(b.c, "vpp_standby", "Memory_Datasheets/27/TMS2516.pdf p.2");
}

void test_tms2516_vpp_above_28v(void) {
    Bench b(tms2516());
    b.d.ce(true);
    b.d.vpp(28500);
    ASSERT_RULE(b.c, "vpp_abs", "Memory_Datasheets/27/TMS2516.pdf p.3");
}

void test_tms2516_has_no_identifier(void) {
    Bench b(tms2516());
    b.d.a9(12000);
    high_read(b.d, 0);
    ASSERT_RULE(b.c, "no_id", "Memory_Datasheets/27/TMS2516.pdf p.2");
    ASSERT_RULE(b.c, "a9_abs", "Memory_Datasheets/27/TMS2516.pdf p.3");
}

/* =================================================================== */
/* TMS2532: PD/PGM (the /OE line) pulsed low, A11 on the /CE line       */
/* =================================================================== */

/* p.2 and p.7: PD/PGM high, VPP 25 V, per byte the address and data and a
 * 50 ms low pulse on PD/PGM; VPP back to +5 V; the verify is a read. A11 is
 * pin 18: /CE line low = A11 low. */
void tms2532_program(PinDriver& d, uint32_t start, size_t n, uint64_t width = 50000) {
    d.ce(true);
    d.oe(false);
    d.wait(2);
    d.vpp(25000);
    d.wait(2);
    for (size_t i = 0; i < n; i++) {
        d.address(start + (uint32_t)i);
        d.data(DATA[i]);
        d.wait(2);
        d.oe(true);
        d.wait(width);
        d.oe(false);
        d.wait(2);
    }
    d.vpp(5000);
    d.wait(2);
    d.release();
    for (size_t i = 0; i < n; i++) {
        d.address(start + (uint32_t)i);
        d.wait(2);
        d.oe(true);
        d.wait(1);
        d.read();
        d.oe(false);
    }
}

void test_tms2532_program(void) {
    Bench b(tms2532());
    tms2532_program(b.d, 0x100, 4);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x100, DATA, 4);
}

void test_tms2532_a11_is_pin_18(void) {
    Bench b(tms2532());
    b.c.mem[0x900] = 0x5A;
    b.d.ce(false); /* pin 18 high: A11 = 1 */
    b.d.address(0x100);
    b.d.wait(2);
    b.d.oe(true);
    b.d.wait(1);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.d.read());
    ASSERT_CLEAN(b.c);
}

void test_tms2532_program_inhibit(void) {
    Bench b(tms2532());
    b.d.vpp(25000); /* PD/PGM high */
    b.d.address(0x10);
    b.d.data(0x00);
    b.d.wait(60000);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x10]);
    ASSERT_CLEAN(b.c);
}

void test_tms2532_verify_at_25v(void) {
    Bench b(tms2532());
    b.d.ce(true);
    b.d.vpp(25000);
    b.d.address(0x10);
    b.d.wait(2);
    b.d.oe(true); /* PD/PGM low at 25 V: a program pulse */
    b.d.wait(1);
    b.d.read();
    ASSERT_RULE(b.c, "verify_vpp", "Memory_Datasheets/27/TMS2532.pdf p.2");
}

void test_tms2532_vpp_off_during_the_pulse(void) {
    Bench b(tms2532());
    b.d.ce(true);
    b.d.vpp(25000);
    b.d.address(0x10);
    b.d.data(0x00);
    b.d.wait(2);
    b.d.oe(true);
    b.d.wait(50000);
    b.d.vpp(5000);
    ASSERT_RULE(b.c, "vpp_drop", "Memory_Datasheets/27/TMS2532.pdf p.5");
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x10]);
}

void test_tms2532_pulse_of_500us(void) {
    Bench b(tms2532());
    tms2532_program(b.d, 0x100, 1, 500);
    ASSERT_ONLY_RULE(b.c, "tPW", "Memory_Datasheets/27/TMS2532.pdf p.5");
}

/* =================================================================== */
/* AM2716, MBM2716, NMC27C16                                            */
/* =================================================================== */

void test_am2716_program(void) { program_and_check(am2716(), 25000); }
void test_mbm2716_program(void) { program_and_check(mbm2716(), 25000); }
void test_nmc27c16_program(void) { program_and_check(nmc27c16(), 25000); }

/* Memory_Datasheets/29/AM2716.pdf p.4 note 2: VPP must not switch 5 V <-> 25 V with OE and
 * CE/PGM high. */
void test_am2716_vpp_switched_with_oe_and_ce_high(void) {
    Bench b(am2716());
    b.d.oe(false);
    b.d.ce(false);
    b.d.wait(2);
    b.d.vpp(25000);
    ASSERT_RULE(b.c, "vpp_switch", "Memory_Datasheets/29/AM2716.pdf p.4");
}

/* Memory_Datasheets/29/AM2716.pdf p.1 MODE SELECTION: Program is VPP +25. A pulse with VPP at
 * 18 V selects no mode and programs nothing. */
void test_am2716_pulse_with_vpp_at_18v(void) {
    Bench b(am2716());
    high_program(b.d, 18000, 0x100, 1);
    ASSERT_RULE(b.c, "mode", "Memory_Datasheets/29/AM2716.pdf p.1");
    ASSERT_RULE(b.c, "vpp_level", "Memory_Datasheets/29/AM2716.pdf p.1"); /* the verify read at 18 V */
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x100]);
}

void test_mbm2716_read_with_vpp_at_vss(void) {
    Bench b(mbm2716());
    b.d.vpp(0); /* p.2: VPP 0.0 to VCC + 0.6 V in read */
    b.c.mem[0x10] = 0x77;
    TEST_ASSERT_EQUAL_HEX8(0x77, high_read(b.d, 0x10));
    ASSERT_CLEAN(b.c);
}

void test_nmc27c16_vpp_above_26_5v(void) {
    Bench b(nmc27c16());
    b.d.ce(true);
    b.d.vpp(27000);
    ASSERT_RULE(b.c, "vpp_abs", "Memory_Datasheets/29/NMC27C16.pdf p.3");
}

/* =================================================================== */
/* NMC27C16B, AM2716B: fast algorithms                                  */
/* =================================================================== */

void test_nmc27c16b_fast_programming(void) {
    Bench b(nmc27c16b());
    b.c.pulses_needed[0x101] = 3;
    high_fast(b.d, 6250, 12750, 100, 0, 0x100, 4, 25);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x100, DATA, 4);
}

void test_nmc27c16b_no_final_check(void) {
    Bench b(nmc27c16b());
    high_fast(b.d, 6250, 12750, 100, 0, 0x100, 4, 25, false);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "final_check", "Memory_Datasheets/29/NMC27C16B.pdf p.6");
}

void test_nmc27c16b_program_at_5v_is_a_hardware_limit(void) {
    Bench b(nmc27c16b());
    high_fast(b.d, 5000, 12750, 100, 0, 0x100, 1, 25);
    ASSERT_RULE(b.c, "vcc_prog", "Memory_Datasheets/29/NMC27C16B.pdf p.5");
}

void test_nmc27c16b_identifier(void) {
    Bench b(nmc27c16b());
    b.d.a9(12000);
    TEST_ASSERT_EQUAL_HEX8(0x8F, high_read(b.d, 0));
    TEST_ASSERT_EQUAL_HEX8(0x80, high_read(b.d, 1));
    ASSERT_CLEAN(b.c);
}

void test_am2716b_interactive_programming(void) {
    Bench b(am2716b());
    b.c.pulses_needed[0x102] = 4;
    high_fast(b.d, 5000, 12500, 1000, 2000, 0x100, 4, 15);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x100, DATA, 4);
}

void test_am2716b_no_overprogram_pulse(void) {
    Bench b(am2716b());
    high_fast(b.d, 5000, 12500, 1000, 0, 0x100, 4, 15);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "overprogram", "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.5");
}

void test_am2716b_overprogram_pulse_of_1ms(void) {
    Bench b(am2716b());
    high_fast(b.d, 5000, 12500, 1000, 1000, 0x100, 1, 15);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "tOPW", "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.12");
}

void test_am2716b_identifier(void) {
    Bench b(am2716b());
    b.d.a9(12000);
    TEST_ASSERT_EQUAL_HEX8(0x01, high_read(b.d, 0));
    TEST_ASSERT_EQUAL_HEX8(0x86, high_read(b.d, 1));
    ASSERT_CLEAN(b.c);
}

/* =================================================================== */
/* 2732, ETC2732, M2732A, MBM2732, TMS2732A                             */
/* =================================================================== */

void test_2732_program(void) { g_program_and_check(i2732(), 25000, 50000); }
void test_etc2732_program(void) { g_program_and_check(etc2732(), 25000, 50000); }
void test_m2732a_program(void) { g_program_and_check(m2732a(), 21000, 50000); }
void test_mbm2732_program(void) { g_program_and_check(mbm2732(), 25000, 50000); }
void test_tms2732a_program(void) { g_program_and_check(tms2732a(), 21000, 10000); }

void test_2732_pulse_longer_than_55ms(void) {
    Bench b(i2732());
    g_pulse(b.d, 0x200, 0x00, 25000, 60000);
    ASSERT_ONLY_RULE(b.c, "tPW", "Memory_Datasheets/30/2732.pdf p.6");
}

void test_tms2732a_pulse_of_50ms(void) {
    Bench b(tms2732a());
    g_pulse(b.d, 0x200, 0x00, 21000, 50000);
    ASSERT_ONLY_RULE(b.c, "tPW", "Memory_Datasheets/30/TMS2732A.pdf p.5");
}

void test_m2732a_vpp_of_25v(void) {
    Bench b(m2732a());
    g_pulse(b.d, 0x200, 0x00, 25000, 50000);
    ASSERT_RULE(b.c, "vpp_abs", "Memory_Datasheets/30/M2732A.pdf p.2");
}

void test_etc2732_verify_too_soon_after_vpp(void) {
    Bench b(etc2732());
    g_pulse(b.d, 0x200, 0x00, 25000, 50000);
    b.d.release();
    b.d.oe(true);
    b.d.ce(true); /* tVR 0 us */
    b.d.wait(1);
    b.d.read();
    ASSERT_ONLY_RULE(b.c, "tVR", "Memory_Datasheets/30/ETC2732.pdf p.8");
}

/* Memory_Datasheets/30/MBM2732.pdf p.6 note 2: VPP must not switch with /CE low. */
void test_mbm2732_vpp_switched_with_ce_low(void) {
    Bench b(mbm2732());
    b.d.oe(false);
    b.d.ce(true);
    b.d.wait(2);
    b.d.vpp(25000);
    ASSERT_RULE(b.c, "vpp_switch", "Memory_Datasheets/30/MBM2732.pdf p.6");
}

/* Memory_Datasheets/30/MBM2732.pdf p.7: with OE/VPP held at VPP from one pulse to the next
 * (waveform No. 2), tAH is more than 2 us. */
void test_mbm2732_address_hold_with_vpp_held(void) {
    Bench b(mbm2732());
    b.d.oe(false);
    b.d.address(0x200);
    b.d.data(0x00);
    b.d.wait(2);
    b.d.vpp(25000);
    b.d.wait(2);
    b.d.ce(true);
    b.d.wait(50000);
    b.d.ce(false);
    b.d.wait(2); /* 2 us: not more than 2 us */
    b.d.address(0x201);
    ASSERT_ONLY_RULE(b.c, "tAH", "Memory_Datasheets/30/MBM2732.pdf p.6, p.7");
}

void test_mbm2732_address_hold_with_vpp_held_3us(void) {
    Bench b(mbm2732());
    b.d.oe(false);
    b.d.address(0x200);
    b.d.data(0x00);
    b.d.wait(2);
    b.d.vpp(25000);
    b.d.wait(2);
    b.d.ce(true);
    b.d.wait(50000);
    b.d.ce(false);
    b.d.wait(3);
    b.d.address(0x201);
    ASSERT_CLEAN(b.c);
}

/* =================================================================== */
/* NMC27C32B, AM2732B: fast algorithms on OE/VPP                        */
/* =================================================================== */

void test_nmc27c32b_fast_programming(void) {
    Bench b(nmc27c32b());
    b.c.pulses_needed[0x201] = 2;
    g_fast(b.d, 6250, 12750, 100, 0, 25);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x200, DATA, 4);
}

void test_nmc27c32b_no_final_check(void) {
    Bench b(nmc27c32b());
    g_fast(b.d, 6250, 12750, 100, 0, 25, false);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "final_check", "Memory_Datasheets/30/NMC27C32B.pdf p.6");
}

void test_nmc27c32b_identifier(void) {
    Bench b(nmc27c32b());
    b.d.a9(12000);
    TEST_ASSERT_EQUAL_HEX8(0x8F, g_read(b.d, 0));
    TEST_ASSERT_EQUAL_HEX8(0x01, g_read(b.d, 1));
    ASSERT_CLEAN(b.c);
}

void test_am2732b_interactive_programming(void) {
    Bench b(am2732b());
    b.c.pulses_needed[0x203] = 5;
    g_fast(b.d, 5000, 12500, 1000, 2000, 15);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x200, DATA, 4);
}

void test_am2732b_sixteen_pulses(void) {
    Bench b(am2732b());
    b.c.pulses_needed[0x200] = 100;
    for (int x = 0; x < 16; x++) {
        g_pulse(b.d, 0x200, 0x12, 12500, 1000);
        g_verify(b.d);
    }
    ASSERT_ONLY_RULE(b.c, "max_pulses", "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.5");
}

void test_am2732b_identifier(void) {
    Bench b(am2732b());
    b.d.a9(12000);
    TEST_ASSERT_EQUAL_HEX8(0x01, g_read(b.d, 0));
    TEST_ASSERT_EQUAL_HEX8(0x07, g_read(b.d, 1));
    ASSERT_CLEAN(b.c);
}

/* =================================================================== */
/* TMS2716: three supplies                                              */
/* =================================================================== */

void test_tms2716_read_records_the_supplies(void) {
    Tms2716 c;
    PinDriver d(c, false);
    d.vpp(0);
    c.mem[0x7FF] = 0x3C;
    d.address(0x3FF); /* A10 is pin 20, the /OE line: /OE high = A10 high */
    d.oe(false);
    d.ce(true);
    d.wait(1);
    TEST_ASSERT_EQUAL_HEX8(0x3C, d.read());
    ASSERT_RULE(c, "supplies", "Memory_Datasheets/28/TMS2716.pdf p.1");
}

void test_tms2716_vpp_rail_on_vbb(void) {
    Tms2716 c;
    PinDriver d(c, false);
    d.vpp(18000);
    ASSERT_RULE(c, "vbb_positive", "Memory_Datasheets/28/TMS2716.pdf p.3");
    /* The shield cannot supply the part: every rule is HARDWARE (#272). */
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, c.count(FIRMWARE), all_text(c).c_str());
}

void test_tms2716_data_driven(void) {
    Tms2716 c;
    PinDriver d(c, false);
    d.vpp(0);
    d.data(0x00);
    ASSERT_RULE(c, "program_levels", "Memory_Datasheets/28/TMS2716.pdf p.2");
}

void run_eprom24_tests(void) {
    RUN_TEST(test_tms2516_program);
    RUN_TEST(test_tms2516_read);
    RUN_TEST(test_tms2516_program_inhibit);
    RUN_TEST(test_tms2516_pulse_of_500us);
    RUN_TEST(test_tms2516_vpp_25v_in_power_down);
    RUN_TEST(test_tms2516_vpp_above_28v);
    RUN_TEST(test_tms2516_has_no_identifier);
    RUN_TEST(test_tms2532_program);
    RUN_TEST(test_tms2532_a11_is_pin_18);
    RUN_TEST(test_tms2532_program_inhibit);
    RUN_TEST(test_tms2532_verify_at_25v);
    RUN_TEST(test_tms2532_vpp_off_during_the_pulse);
    RUN_TEST(test_tms2532_pulse_of_500us);
    RUN_TEST(test_am2716_program);
    RUN_TEST(test_mbm2716_program);
    RUN_TEST(test_nmc27c16_program);
    RUN_TEST(test_am2716_vpp_switched_with_oe_and_ce_high);
    RUN_TEST(test_am2716_pulse_with_vpp_at_18v);
    RUN_TEST(test_mbm2716_read_with_vpp_at_vss);
    RUN_TEST(test_nmc27c16_vpp_above_26_5v);
    RUN_TEST(test_nmc27c16b_fast_programming);
    RUN_TEST(test_nmc27c16b_no_final_check);
    RUN_TEST(test_nmc27c16b_program_at_5v_is_a_hardware_limit);
    RUN_TEST(test_nmc27c16b_identifier);
    RUN_TEST(test_am2716b_interactive_programming);
    RUN_TEST(test_am2716b_no_overprogram_pulse);
    RUN_TEST(test_am2716b_overprogram_pulse_of_1ms);
    RUN_TEST(test_am2716b_identifier);
    RUN_TEST(test_2732_program);
    RUN_TEST(test_etc2732_program);
    RUN_TEST(test_m2732a_program);
    RUN_TEST(test_mbm2732_program);
    RUN_TEST(test_tms2732a_program);
    RUN_TEST(test_2732_pulse_longer_than_55ms);
    RUN_TEST(test_tms2732a_pulse_of_50ms);
    RUN_TEST(test_m2732a_vpp_of_25v);
    RUN_TEST(test_etc2732_verify_too_soon_after_vpp);
    RUN_TEST(test_mbm2732_vpp_switched_with_ce_low);
    RUN_TEST(test_mbm2732_address_hold_with_vpp_held);
    RUN_TEST(test_mbm2732_address_hold_with_vpp_held_3us);
    RUN_TEST(test_nmc27c32b_fast_programming);
    RUN_TEST(test_nmc27c32b_no_final_check);
    RUN_TEST(test_nmc27c32b_identifier);
    RUN_TEST(test_am2732b_interactive_programming);
    RUN_TEST(test_am2732b_sixteen_pulses);
    RUN_TEST(test_am2732b_identifier);
    RUN_TEST(test_tms2716_read_records_the_supplies);
    RUN_TEST(test_tms2716_vpp_rail_on_vbb);
    RUN_TEST(test_tms2716_data_driven);
}
