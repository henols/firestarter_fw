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
#include "pinout27.h"
#include "truth27.h"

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
void high_program(PinDriver& d, uint32_t start, size_t n, uint64_t width = 50000, Level vpp = VPP) {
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
    d.vpp(LOGIC_HIGH);
    d.wait(2);
}

/* The fast and interactive algorithms of the active-high parts: per byte,
 * pulses of width until the verify passes, at most max; then (opw > 0) one
 * overprogram pulse per byte; then VPP at VCC and a read of all bytes
 * (Memory_Datasheets/29/NMC27C16B.pdf p.6 Figure 1, Memory_Datasheets/29/AM2716B-AM2732B.pdf p.11). */
void high_fast(PinDriver& d, uint64_t width, uint64_t opw, uint32_t start, size_t n, int max,
               bool final_check = true) {
    d.ce(true);
    d.oe(false);
    d.wait(2);
    d.vpp(VPP);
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
    d.vpp(LOGIC_HIGH);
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

void program_and_check(const EpromSpec& s) {
    Bench b(s);
    high_program(b.d, 0x100, 4);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x100, DATA, 4);
}

/* ------------------------------------------------------------------ */
/* /CE active-low parts with VPP on OE/VPP (the 2732 kind)             */
/* ------------------------------------------------------------------ */

/* One pulse: G high, address and data, OE/VPP to VPP, /CE low for width,
 * /CE high, VPP off after the hold (Memory_Datasheets/30/ETC2732.pdf p.8, Memory_Datasheets/30/M2732A.pdf p.6). */
void g_pulse(PinDriver& d, uint32_t a, uint8_t v, uint64_t width, uint64_t hold = 2) {
    d.oe(false);
    d.address(a);
    d.data(v);
    d.wait(2);
    d.vpp(VPP);
    d.wait(2);
    d.ce(true);
    d.wait(width);
    d.ce(false);
    d.wait(hold);
    d.vpp(LOGIC_LOW);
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

void g_program_and_check(const EpromSpec& s, uint64_t width) {
    Bench b(s);
    for (uint32_t i = 0; i < 4; i++) {
        g_pulse(b.d, 0x200 + i, DATA[i], width);
        TEST_ASSERT_EQUAL_HEX8(DATA[i], g_verify(b.d));
    }
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x200, DATA, 4);
}

/* The fast algorithms of the G/VPP parts: per byte, pulse and verify up to
 * max, then (opw > 0) one overprogram pulse per byte, then a read of all
 * bytes (Memory_Datasheets/30/NMC27C32B.pdf p.6 Figure 1). */
void g_fast(PinDriver& d, uint64_t width, uint64_t opw, int max, bool final_check = true) {
    d.wait(2);
    for (uint32_t i = 0; i < 4; i++) {
        for (int x = 0; x < max; x++) {
            g_pulse(d, 0x200 + i, DATA[i], width);
            if (g_verify(d) == DATA[i]) {
                break;
            }
        }
    }
    for (uint32_t i = 0; opw && i < 4; i++) {
        g_pulse(d, 0x200 + i, DATA[i], opw);
    }
    d.wait(2);
    for (uint32_t i = 0; final_check && i < 4; i++) {
        g_read(d, 0x200 + i);
    }
}

}  // namespace

/* =================================================================== */
/* TMS2516                                                              */
/* =================================================================== */

void test_tms2516_program(void) { program_and_check(tms2516()); }

void test_tms2516_read(void) {
    Bench b(tms2516());
    b.c.mem[0x7FF] = 0x42;
    TEST_ASSERT_EQUAL_HEX8(0x42, high_read(b.d, 0x7FF));
    ASSERT_CLEAN(b.c);
}

void test_tms2516_program_inhibit(void) {
    Bench b(tms2516());
    b.d.ce(true); /* PD/PGM low, /CS high, VPP 25 V */
    b.d.vpp(VPP);
    b.d.address(0x10);
    b.d.data(0x00);
    b.d.wait(60000);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x10]);
    ASSERT_CLEAN(b.c);
}

void test_tms2516_pulse_of_500us(void) {
    Bench b(tms2516());
    high_program(b.d, 0x100, 1, 500);
    ASSERT_ONLY_RULE(b.c, "tPW", "Memory_Datasheets/27/TMS2516.pdf p.5");
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x100]);
}

void test_tms2516_vpp_at_vpp_in_power_down(void) {
    Bench b(tms2516());
    b.d.oe(true); /* /CS low, PD/PGM high */
    b.d.vpp(VPP);
    ASSERT_ONLY_RULE(b.c, "vpp_standby", "Memory_Datasheets/27/TMS2516.pdf p.2");
}

void test_tms2516_has_no_identifier(void) {
    Bench b(tms2516());
    b.d.a9(VPE);
    high_read(b.d, 0);
    ASSERT_ONLY_RULE(b.c, "no_id", "Memory_Datasheets/27/TMS2516.pdf p.2");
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
    d.vpp(VPP);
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
    d.vpp(LOGIC_HIGH);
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
    b.d.vpp(VPP); /* PD/PGM high */
    b.d.address(0x10);
    b.d.data(0x00);
    b.d.wait(60000);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x10]);
    ASSERT_CLEAN(b.c);
}

void test_tms2532_verify_with_vpp_on(void) {
    Bench b(tms2532());
    b.d.ce(true);
    b.d.vpp(VPP);
    b.d.address(0x10);
    b.d.wait(2);
    b.d.oe(true); /* PD/PGM low with VPP on: a program pulse */
    b.d.wait(1);
    b.d.read();
    ASSERT_RULE(b.c, "verify_vpp", "Memory_Datasheets/27/TMS2532.pdf p.2");
}

void test_tms2532_vpp_off_during_the_pulse(void) {
    Bench b(tms2532());
    b.d.ce(true);
    b.d.vpp(VPP);
    b.d.address(0x10);
    b.d.data(0x00);
    b.d.wait(2);
    b.d.oe(true);
    b.d.wait(50000);
    b.d.vpp(LOGIC_HIGH);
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

void test_am2716_program(void) { program_and_check(am2716()); }
void test_mbm2716_program(void) { program_and_check(mbm2716()); }
void test_nmc27c16_program(void) { program_and_check(nmc27c16()); }
void test_m2716_program(void) { program_and_check(m2716()); }

/* Memory_Datasheets/29/AM2716.pdf p.4 note 2: VPP must not switch 5 V <-> 25 V with OE and
 * CE/PGM high. */
void test_am2716_vpp_switched_with_oe_and_ce_high(void) {
    Bench b(am2716());
    b.d.oe(false);
    b.d.ce(false);
    b.d.wait(2);
    b.d.vpp(VPP);
    ASSERT_RULE(b.c, "vpp_switch", "Memory_Datasheets/29/AM2716.pdf p.4");
}

/* Memory_Datasheets/29/AM2716.pdf p.1 MODE SELECTION: Program is VPP +25 (VPP). A pulse with VPP
 * at VPE selects no mode and programs nothing. */
void test_am2716_pulse_with_vpp_at_vpe(void) {
    Bench b(am2716());
    high_program(b.d, 0x100, 1, 50000, VPE);
    ASSERT_RULE(b.c, "mode", "Memory_Datasheets/29/AM2716.pdf p.1");
    ASSERT_RULE(b.c, "vpp_level", "Memory_Datasheets/29/AM2716.pdf p.1"); /* the verify read at VPE */
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x100]);
}

void test_mbm2716_read_with_vpp_at_vss(void) {
    Bench b(mbm2716());
    b.d.vpp(LOGIC_LOW); /* p.2: VPP 0.0 to VCC + 0.6 V in read */
    b.c.mem[0x10] = 0x77;
    TEST_ASSERT_EQUAL_HEX8(0x77, high_read(b.d, 0x10));
    ASSERT_CLEAN(b.c);
}

/* =================================================================== */
/* NMC27C16B, AM2716B: fast algorithms                                  */
/* =================================================================== */

void test_nmc27c16b_fast_programming(void) {
    Bench b(nmc27c16b());
    b.c.pulses_needed[0x101] = 3;
    high_fast(b.d, 100, 0, 0x100, 4, 25);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x100, DATA, 4);
}

void test_nmc27c16b_no_final_check(void) {
    Bench b(nmc27c16b());
    high_fast(b.d, 100, 0, 0x100, 4, 25, false);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "final_check", "Memory_Datasheets/29/NMC27C16B.pdf p.6");
}

void test_nmc27c16b_identifier(void) {
    Bench b(nmc27c16b());
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0x8F, high_read(b.d, 0));
    TEST_ASSERT_EQUAL_HEX8(0x80, high_read(b.d, 1));
    ASSERT_CLEAN(b.c);
}

void test_am2716b_interactive_programming(void) {
    Bench b(am2716b());
    b.c.pulses_needed[0x102] = 4;
    high_fast(b.d, 1000, 2000, 0x100, 4, 15);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x100, DATA, 4);
}

void test_am2716b_no_overprogram_pulse(void) {
    Bench b(am2716b());
    high_fast(b.d, 1000, 0, 0x100, 4, 15);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "overprogram", "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.5");
}

void test_am2716b_overprogram_pulse_of_1ms(void) {
    Bench b(am2716b());
    high_fast(b.d, 1000, 1000, 0x100, 1, 15);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "tOPW", "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.12");
}

void test_am2716b_identifier(void) {
    Bench b(am2716b());
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0x01, high_read(b.d, 0));
    TEST_ASSERT_EQUAL_HEX8(0x86, high_read(b.d, 1));
    ASSERT_CLEAN(b.c);
}

/* =================================================================== */
/* 2732, ETC2732, M2732A, MBM2732, TMS2732A                             */
/* =================================================================== */

void test_2732_program(void) { g_program_and_check(i2732(), 50000); }
void test_etc2732_program(void) { g_program_and_check(etc2732(), 50000); }
void test_m2732a_program(void) { g_program_and_check(m2732a(), 50000); }
void test_mbm2732_program(void) { g_program_and_check(mbm2732(), 50000); }
void test_tms2732a_program(void) { g_program_and_check(tms2732a(), 10000); }
void test_m2732a_intel_program(void) { g_program_and_check(m2732a_intel(), 50000); }
void test_mbm2732a_program(void) { g_program_and_check(mbm2732a(), 50000); }
void test_nmc2732_program(void) { g_program_and_check(nmc2732(), 50000); }
void test_am2732_program(void) { g_program_and_check(am2732(), 50000); }
void test_am2732a_program(void) { g_program_and_check(am2732a(), 50000); }
void test_nmc27c32_program(void) { g_program_and_check(nmc27c32(), 50000); }
void test_nmc27c32h_program(void) { g_program_and_check(nmc27c32h(), 10000); }

void test_nmc27c32_pulse_of_10ms(void) {
    Bench b(nmc27c32());
    g_pulse(b.d, 0x200, 0x00, 10000);
    ASSERT_ONLY_RULE(b.c, "tPW", "Memory_Datasheets/47/NMC27C32.pdf p.5");
}

void test_nmc27c32h_pulse_of_50ms(void) {
    Bench b(nmc27c32h());
    g_pulse(b.d, 0x200, 0x00, 50000);
    ASSERT_ONLY_RULE(b.c, "tPW", "Memory_Datasheets/47/NMC27C32.pdf p.5");
}

void test_nmc2732_pulse_of_10ms(void) {
    Bench b(nmc2732());
    g_pulse(b.d, 0x200, 0x00, 10000);
    ASSERT_ONLY_RULE(b.c, "tPW", "Memory_Datasheets/47/NMC2732.pdf p.4");
}

void test_m2732a_intel_pulse_longer_than_55ms(void) {
    Bench b(m2732a_intel());
    g_pulse(b.d, 0x200, 0x00, 60000);
    ASSERT_ONLY_RULE(b.c, "tPW", "Memory_Datasheets/47/M2732A_INTEL.pdf p.6");
}

void test_2732_pulse_longer_than_55ms(void) {
    Bench b(i2732());
    g_pulse(b.d, 0x200, 0x00, 60000);
    ASSERT_ONLY_RULE(b.c, "tPW", "Memory_Datasheets/30/2732.pdf p.6");
}

void test_tms2732a_pulse_of_50ms(void) {
    Bench b(tms2732a());
    g_pulse(b.d, 0x200, 0x00, 50000);
    ASSERT_ONLY_RULE(b.c, "tPW", "Memory_Datasheets/30/TMS2732A.pdf p.5");
}

void test_etc2732_verify_too_soon_after_vpp(void) {
    Bench b(etc2732());
    g_pulse(b.d, 0x200, 0x00, 50000);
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
    b.d.vpp(VPP);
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
    b.d.vpp(VPP);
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
    b.d.vpp(VPP);
    b.d.wait(2);
    b.d.ce(true);
    b.d.wait(50000);
    b.d.ce(false);
    b.d.wait(3);
    b.d.address(0x201);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/47/MBM2732A.pdf p.5 note 2: VPP must not switch with /CE low. */
void test_mbm2732a_vpp_switched_with_ce_low(void) {
    Bench b(mbm2732a());
    b.d.oe(false);
    b.d.ce(true);
    b.d.wait(2);
    b.d.vpp(VPP);
    ASSERT_RULE(b.c, "vpp_switch", "Memory_Datasheets/47/MBM2732A.pdf p.5 note 2");
}

/* Memory_Datasheets/47/MBM2732A.pdf p.6 note: with OE/VPP held at VPP from one pulse to the
 * next (waveform No. 2), tAH is more than 2 us. */
void test_mbm2732a_address_hold_with_vpp_held(void) {
    Bench b(mbm2732a());
    b.d.oe(false);
    b.d.address(0x200);
    b.d.data(0x00);
    b.d.wait(2);
    b.d.vpp(VPP);
    b.d.wait(2);
    b.d.ce(true);
    b.d.wait(50000);
    b.d.ce(false);
    b.d.wait(2); /* 2 us: not more than 2 us */
    b.d.address(0x201);
    ASSERT_ONLY_RULE(b.c, "tAH", "Memory_Datasheets/47/MBM2732A.pdf p.5, p.6");
}

void test_am2732_pulse_longer_than_55ms(void) {
    Bench b(am2732());
    g_pulse(b.d, 0x200, 0x00, 60000);
    ASSERT_ONLY_RULE(b.c, "tPW", "Memory_Datasheets/47/AM2732.pdf p.4");
}

void test_am2732a_pulse_of_10ms(void) {
    Bench b(am2732a());
    g_pulse(b.d, 0x200, 0x00, 10000);
    ASSERT_ONLY_RULE(b.c, "tPW", "Memory_Datasheets/47/AM2732A.pdf p.4");
}

/* Memory_Datasheets/47/AM2732.pdf p.4: tAH is 2 us. */
void test_am2732_address_hold(void) {
    Bench b(am2732());
    b.d.oe(false);
    b.d.address(0x200);
    b.d.data(0x00);
    b.d.wait(2);
    b.d.vpp(VPP);
    b.d.wait(2);
    b.d.ce(true);
    b.d.wait(50000);
    b.d.ce(false);
    b.d.wait(1);
    b.d.address(0x201);
    ASSERT_ONLY_RULE(b.c, "tAH", "Memory_Datasheets/47/AM2732.pdf p.4");
}

/* Memory_Datasheets/47/AM2732A.pdf p.6 note 1: VCC with or before VPP. */
void test_am2732a_vpp_before_vcc(void) {
    Bench b(am2732a());
    b.d.vcc(LOGIC_LOW);
    b.d.vpp(VPP);
    ASSERT_ONLY_RULE(b.c, "vcc_seq", "Memory_Datasheets/47/AM2732A.pdf p.6 note 1");
}

/* =================================================================== */
/* NMC27C32B, AM2732B: fast algorithms on OE/VPP                        */
/* =================================================================== */

void test_nmc27c32b_fast_programming(void) {
    Bench b(nmc27c32b());
    b.c.pulses_needed[0x201] = 2;
    g_fast(b.d, 100, 0, 25);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x200, DATA, 4);
}

void test_nmc27c32b_no_final_check(void) {
    Bench b(nmc27c32b());
    g_fast(b.d, 100, 0, 25, false);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "final_check", "Memory_Datasheets/30/NMC27C32B.pdf p.6");
}

void test_nmc27c32b_identifier(void) {
    Bench b(nmc27c32b());
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0x8F, g_read(b.d, 0));
    TEST_ASSERT_EQUAL_HEX8(0x01, g_read(b.d, 1));
    ASSERT_CLEAN(b.c);
}

void test_am2732b_interactive_programming(void) {
    Bench b(am2732b());
    b.c.pulses_needed[0x203] = 5;
    g_fast(b.d, 1000, 2000, 15);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x200, DATA, 4);
}

void test_am2732b_sixteen_pulses(void) {
    Bench b(am2732b());
    b.c.pulses_needed[0x200] = 100;
    for (int x = 0; x < 16; x++) {
        g_pulse(b.d, 0x200, 0x12, 1000);
        g_verify(b.d);
    }
    ASSERT_ONLY_RULE(b.c, "max_pulses", "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.5");
}

void test_am2732b_identifier(void) {
    Bench b(am2732b());
    b.d.a9(VPE);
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
    d.vpp(LOGIC_LOW);
    c.mem[0x7FF] = 0x3C;
    d.address(0x3FF); /* A10 is pin 20, the /OE line: /OE high = A10 high */
    d.oe(false);
    d.ce(true);
    d.wait(1);
    TEST_ASSERT_EQUAL_HEX8(0x3C, d.read());
    ASSERT_RULE(c, "supplies", "Memory_Datasheets/28/TMS2716.pdf p.1");
}

void test_tms2716_data_driven(void) {
    Tms2716 c;
    PinDriver d(c, false);
    d.vpp(LOGIC_LOW);
    d.data(0x00);
    ASSERT_RULE(c, "program_levels", "Memory_Datasheets/28/TMS2716.pdf p.2");
}

/* Memory_Datasheets/27/TMS2516.pdf p.2 operation: every row. p.2: a 50 ms pulse. */
void test_tms2516_truth_table(void) {
    t27::Widths w;
    w.program_us = 50000;
    t27::check(tms2516(), w);
}

/* Memory_Datasheets/27/TMS2532.pdf p.2 operation: every row. p.2: a 50 ms pulse. */
void test_tms2532_truth_table(void) {
    t27::Widths w;
    w.program_us = 50000;
    t27::check(tms2532(), w);
}

/* Memory_Datasheets/29/AM2716.pdf p.1 MODE SELECTION: every row. p.4: tPW 45-55 ms. */
void test_am2716_truth_table(void) {
    t27::Widths w;
    w.program_us = 50000;
    t27::check(am2716(), w);
}

/* Memory_Datasheets/29/MBM2716.pdf p.2 FUNCTIONS AND PIN CONNECTIONS: every row. p.5: tPW 45-55 ms. */
void test_mbm2716_truth_table(void) {
    t27::Widths w;
    w.program_us = 50000;
    t27::check(mbm2716(), w);
}

/* Memory_Datasheets/29/NMC27C16.pdf p.7 Table I: every row. p.5: tPW 45-55 ms. */
void test_nmc27c16_truth_table(void) {
    t27::Widths w;
    w.program_us = 50000;
    t27::check(nmc27c16(), w);
}

/* Memory_Datasheets/29/NMC27C16B.pdf p.7 Table I, p.8 Table III: every row. p.5: 100 us pulses. */
void test_nmc27c16b_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(nmc27c16b(), w);
}

/* Memory_Datasheets/29/AM2716B-AM2732B.pdf p.6 Table 1, p.12 Table 4: every row. p.12: tPW 1 ms. */
/* Table 1 prints the Program row with the levels of Program Inhibit (CE/PGM L,
 * OE H, VPP). The model takes the active-high pulse of the p.13 waveform
 * (eprom27_parts.h, am2716b()). The two rows cannot both hold. */
void test_am2716b_truth_table(void) {
    t27::Widths w;
    w.program_us = 1000;
    t27::check(am2716b(), w, {"Program"});
}

/* Memory_Datasheets/29/AM2716B-AM2732B.pdf p.6 Table 2, p.12 Table 4: every row. p.12: tPW 1 ms. */
void test_am2732b_truth_table(void) {
    t27::Widths w;
    w.program_us = 1000;
    t27::check(am2732b(), w);
}

/* Memory_Datasheets/30/2732.pdf p.6 Table 1: every row. p.6: a 50 ms pulse. */
void test_2732_truth_table(void) {
    t27::Widths w;
    w.program_us = 50000;
    t27::check(i2732(), w);
}

/* Memory_Datasheets/30/ETC2732.pdf p.5 OPERATING MODES: every row. p.5: a 50 ms pulse. */
void test_etc2732_truth_table(void) {
    t27::Widths w;
    w.program_us = 50000;
    t27::check(etc2732(), w);
}

/* Memory_Datasheets/30/M2732A.pdf p.3 Table 3: every row. p.6: tPW 45-55 ms. */
void test_m2732a_truth_table(void) {
    t27::Widths w;
    w.program_us = 50000;
    t27::check(m2732a(), w);
}

/* Memory_Datasheets/30/MBM2732.pdf p.3 FUNCTIONS AND PIN CONNECTIONS: every row. p.6: tPW 45-55 ms. */
void test_mbm2732_truth_table(void) {
    t27::Widths w;
    w.program_us = 50000;
    t27::check(mbm2732(), w);
}

/* Memory_Datasheets/30/TMS2732A.pdf p.2 operation: every row. p.2: a 10 ms pulse. */
void test_tms2732a_truth_table(void) {
    t27::Widths w;
    w.program_us = 10000;
    t27::check(tms2732a(), w);
}

/* Memory_Datasheets/30/NMC27C32B.pdf p.7 Table I, p.8 Table II: every row. p.7: 100 us pulses. */
void test_nmc27c32b_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(nmc27c32b(), w);
}

/* Memory_Datasheets/47/M2716.pdf p.3 Table 3: every row. p.6 Table 8: tPHPL 45-55 ms. */
void test_m2716_truth_table(void) {
    t27::Widths w;
    w.program_us = 50000;
    t27::check(m2716(), w);
}

/* Memory_Datasheets/47/M2732A_INTEL.pdf p.4 Table 1: every row. p.6: tPW 45-55 ms. */
void test_m2732a_intel_truth_table(void) {
    t27::Widths w;
    w.program_us = 50000;
    t27::check(m2732a_intel(), w);
}

/* Memory_Datasheets/47/MBM2732A.pdf p.2 FUNCTIONS AND PIN CONNECTIONS: every row. p.5: tPW 45-55 ms. */
void test_mbm2732a_truth_table(void) {
    t27::Widths w;
    w.program_us = 50000;
    t27::check(mbm2732a(), w);
}

/* Memory_Datasheets/47/NMC2732.pdf p.5 Table I, Table II: every row. p.4: tPW 45-55 ms. */
void test_nmc2732_truth_table(void) {
    t27::Widths w;
    w.program_us = 50000;
    t27::check(nmc2732(), w);
}

/* Memory_Datasheets/47/AM2732.pdf and AM2732A.pdf p.1 MODE SELECT TABLE: every row. p.4: tPW
 * 45-55 ms. */
void test_am2732_truth_table(void) {
    t27::Widths w;
    w.program_us = 50000;
    t27::check(am2732(), w);
    t27::check(am2732a(), w);
}

/* Memory_Datasheets/47/NMC27C32.pdf p.7 Table I: every row. p.5: tPW 45-55 ms, 9-11 ms (H). */
void test_nmc27c32_truth_table(void) {
    t27::Widths w;
    w.program_us = 50000;
    t27::check(nmc27c32(), w);
    w.program_us = 10000;
    t27::check(nmc27c32h(), w);
}

/* The spec fields that name a pin agree with the DIP pinout of each
 * datasheet (pinout27.h). */
void test_eprom24_pinouts(void) {
    p27::assert_spec_pins({&tms2516(), &tms2532(), &am2716(), &mbm2716(), &nmc27c16(), &nmc27c16b(), &am2716b(), &am2732b(), &i2732(), &etc2732(), &m2732a(), &mbm2732(), &tms2732a(), &nmc27c32b(), &m2716(), &m2732a_intel(), &mbm2732a(), &nmc2732(),
                           &nmc27c32(), &nmc27c32h(), &am2732(), &am2732a()});
}

/* tms2716.h reads A10 from the /OE line (socket pin 24) and gives no VPP pin:
 * Memory_Datasheets/28/TMS2716.pdf p.1 has A10 on pin 20 and no VPP pin. */
void test_tms2716_pinout(void) {
    const Pinout& p = tms2716_spec().pinout;
    TEST_ASSERT_EQUAL_UINT8(p27::pin_on_socket(24, 24), pin_with(p, "A10"));
    TEST_ASSERT_EQUAL_UINT8(0, pin_with(p, "VPP"));
    TEST_ASSERT_EQUAL_UINT8(Tms2716().vpp_pin(24), pin_with(p, "VPP"));
}

void run_eprom24_tests(void) {
    RUN_TEST(test_tms2516_program);
    RUN_TEST(test_tms2516_read);
    RUN_TEST(test_tms2516_program_inhibit);
    RUN_TEST(test_tms2516_pulse_of_500us);
    RUN_TEST(test_tms2516_vpp_at_vpp_in_power_down);
    RUN_TEST(test_tms2516_has_no_identifier);
    RUN_TEST(test_tms2532_program);
    RUN_TEST(test_tms2532_a11_is_pin_18);
    RUN_TEST(test_tms2532_program_inhibit);
    RUN_TEST(test_tms2532_verify_with_vpp_on);
    RUN_TEST(test_tms2532_vpp_off_during_the_pulse);
    RUN_TEST(test_tms2532_pulse_of_500us);
    RUN_TEST(test_am2716_program);
    RUN_TEST(test_mbm2716_program);
    RUN_TEST(test_nmc27c16_program);
    RUN_TEST(test_m2716_program);
    RUN_TEST(test_am2716_vpp_switched_with_oe_and_ce_high);
    RUN_TEST(test_am2716_pulse_with_vpp_at_vpe);
    RUN_TEST(test_mbm2716_read_with_vpp_at_vss);
    RUN_TEST(test_nmc27c16b_fast_programming);
    RUN_TEST(test_nmc27c16b_no_final_check);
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
    RUN_TEST(test_etc2732_verify_too_soon_after_vpp);
    RUN_TEST(test_mbm2732_vpp_switched_with_ce_low);
    RUN_TEST(test_mbm2732_address_hold_with_vpp_held);
    RUN_TEST(test_mbm2732_address_hold_with_vpp_held_3us);
    RUN_TEST(test_m2732a_intel_program);
    RUN_TEST(test_mbm2732a_program);
    RUN_TEST(test_nmc2732_program);
    RUN_TEST(test_nmc27c32_program);
    RUN_TEST(test_nmc27c32h_program);
    RUN_TEST(test_nmc27c32_pulse_of_10ms);
    RUN_TEST(test_nmc27c32h_pulse_of_50ms);
    RUN_TEST(test_nmc2732_pulse_of_10ms);
    RUN_TEST(test_m2732a_intel_pulse_longer_than_55ms);
    RUN_TEST(test_mbm2732a_vpp_switched_with_ce_low);
    RUN_TEST(test_mbm2732a_address_hold_with_vpp_held);
    RUN_TEST(test_am2732_program);
    RUN_TEST(test_am2732a_program);
    RUN_TEST(test_am2732_pulse_longer_than_55ms);
    RUN_TEST(test_am2732a_pulse_of_10ms);
    RUN_TEST(test_am2732_address_hold);
    RUN_TEST(test_am2732a_vpp_before_vcc);
    RUN_TEST(test_nmc27c32b_fast_programming);
    RUN_TEST(test_nmc27c32b_no_final_check);
    RUN_TEST(test_nmc27c32b_identifier);
    RUN_TEST(test_am2732b_interactive_programming);
    RUN_TEST(test_am2732b_sixteen_pulses);
    RUN_TEST(test_am2732b_identifier);
    RUN_TEST(test_tms2716_read_records_the_supplies);
    RUN_TEST(test_tms2716_data_driven);
    RUN_TEST(test_tms2516_truth_table);
    RUN_TEST(test_tms2532_truth_table);
    RUN_TEST(test_am2716_truth_table);
    RUN_TEST(test_mbm2716_truth_table);
    RUN_TEST(test_nmc27c16_truth_table);
    RUN_TEST(test_nmc27c16b_truth_table);
    RUN_TEST(test_am2716b_truth_table);
    RUN_TEST(test_am2732b_truth_table);
    RUN_TEST(test_2732_truth_table);
    RUN_TEST(test_etc2732_truth_table);
    RUN_TEST(test_m2732a_truth_table);
    RUN_TEST(test_mbm2732_truth_table);
    RUN_TEST(test_tms2732a_truth_table);
    RUN_TEST(test_nmc27c32b_truth_table);
    RUN_TEST(test_m2716_truth_table);
    RUN_TEST(test_m2732a_intel_truth_table);
    RUN_TEST(test_mbm2732a_truth_table);
    RUN_TEST(test_nmc2732_truth_table);
    RUN_TEST(test_nmc27c32_truth_table);
    RUN_TEST(test_am2732_truth_table);
    RUN_TEST(test_eprom24_pinouts);
    RUN_TEST(test_tms2716_pinout);
}
