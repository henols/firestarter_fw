/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Self-tests of the EPROM model (_shared/ds_models/eprom27.h) with the specs
 * of eprom27_parts.h. A pin driver (_shared/ds_pins.h) plays each waveform as
 * the datasheet draws it.
 *
 * For each row of the feature matrix:
 *   - a reference test does the function exactly as the datasheet shows. The
 *     model must record no violation and give the documented result. This
 *     shows that a correct programmer passes every rule, also the rules that
 *     the firmware breaks now.
 *   - a negative test breaks one rule of the row. That rule must fire, with
 *     its page.
 */

#include <unity.h>

#include <string>

#include "../_shared/ds_models/eprom27_parts.h"
#include "../_shared/ds_pins.h"

using namespace ds;

namespace {

struct Bench {
    explicit Bench(const EpromSpec& spec) : s(spec), c(spec), d(c, spec.vpp_on_oe) {}
    const EpromSpec& s;
    Eprom27 c;
    PinDriver d;
};

std::string all_text(const Eprom27& c) {
    return c.keys_text() + " | " + c.violations_text(FIRMWARE) + " | " + c.violations_text(HARDWARE);
}

#define ASSERT_CLEAN(c) TEST_ASSERT_TRUE_MESSAGE((c).violations.empty(), all_text(c).c_str())

/* The rule fired, and its text cites the page. */
#define ASSERT_RULE(c, K, page)                                                                       \
    do {                                                                                              \
        TEST_ASSERT_TRUE_MESSAGE((c).has(K), (std::string("rule " K " did not fire; ") +              \
                                              all_text(c)).c_str());                                  \
        TEST_ASSERT_TRUE_MESSAGE((c).text_of(K).find(page) != std::string::npos,                      \
                                 ((c).text_of(K) + " does not cite " page).c_str());                  \
    } while (0)

/* The rule fired, and no other rule did. */
#define ASSERT_ONLY_RULE(c, K, page)                                                                  \
    do {                                                                                              \
        ASSERT_RULE(c, K, page);                                                                      \
        for (const Violation& _v : (c).violations) {                                                  \
            TEST_ASSERT_EQUAL_STRING_MESSAGE(K, _v.key.c_str(), all_text(c).c_str());                 \
        }                                                                                             \
    } while (0)

const uint8_t DATA[8] = {0x12, 0x34, 0x00, 0xA5, 0x5A, 0x80, 0x01, 0xFE};

/* ------------------------------------------------------------------ */
/* G/VPP parts with a /CE low pulse: M27C512, W27C512, 2732A.          */
/* ------------------------------------------------------------------ */

struct GTimes {
    uint16_t vpp_mv;
    uint64_t width_us;
    uint64_t setup_us;  /* tAS, tDS: address and data before VPP */
    uint64_t vps_us;    /* VPP to /CE low */
    uint64_t vph_us;    /* /CE high to VPP off */
};

/* One program pulse: address, data, G/VPP to VPP, /CE low pulse, VPP off
 * (M27C512.pdf p.16 Figure 9, 2732A.pdf p.7, W27C512.pdf p.9). open: up to
 * the fall of /CE. close: the rest. */
void g_pulse_open(PinDriver& d, uint32_t a, uint8_t v, const GTimes& g) {
    d.oe(false);
    d.address(a);
    d.data(v);
    d.wait(g.setup_us);
    d.vpp(g.vpp_mv);
    d.wait(g.vps_us);
    d.ce(true);
}

void g_pulse_close(PinDriver& d, const GTimes& g) {
    d.wait(g.width_us);
    d.ce(false);
    d.wait(g.vph_us);
    d.vpp(0);
}

void g_pulse(PinDriver& d, uint32_t a, uint8_t v, const GTimes& g) {
    g_pulse_open(d, a, v, g);
    g_pulse_close(d, g);
}

/* A verify: G at VIL tVR after VPP left it, then /CE low. */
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

/* A read cycle with G/VPP at VIL. */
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

const GTimes M512 = {12750, 100, 2, 2, 2};

/* The times of a MARGIN MODE cycle, in us (M27C512.pdf p.14 Table 12). A
 * self-test sets one of them below its minimum. */
struct MarginTimes {
    uint64_t a9_to_vpp = 2;     /* tA9HVPH */
    uint64_t vpp_to_e = 2;      /* tVPHEL */
    uint64_t e_to_vpp_off = 2;  /* tEXVPX, tEXA10X */
    uint64_t vpp_to_a9_off = 2; /* tVPXA9X */
};

/* M27C512.pdf p.15 Figure 8: SET (A10 high) or RESET (A10 low) MARGIN MODE. */
void m512_margin(PinDriver& d, bool set, const MarginTimes& m = MarginTimes()) {
    d.ce(false);
    d.oe(false);
    d.address(0x0100u | (set ? 0x0400u : 0u)); /* A8 high */
    d.wait(2);
    d.a9(12000); /* A9 at VID */
    d.wait(m.a9_to_vpp);
    d.vpp(12750);
    d.wait(m.vpp_to_e);
    d.ce(true);
    d.wait(2);
    d.ce(false); /* A10 stable for tA10HEH / tA10LEH */
    d.wait(m.e_to_vpp_off);
    d.vpp(0);
    d.wait(m.vpp_to_a9_off);
    d.a9(0);
    d.wait(2);
}

/* The steps of PRESTO IIB. A self-test leaves one out. */
struct PrestoSteps {
    bool set_margin = true;
    bool reset_margin = true;
    bool final_check = true;
};
const PrestoSteps NO_FINAL_CHECK = {true, true, false};
const PrestoSteps NO_MARGIN_MODE = {false, false, true};
const PrestoSteps NO_MARGIN_RESET = {true, false, false};

/* M27C512.pdf p.7 Figure 4, PRESTO IIB. Returns false at FAIL. */
bool presto_iib(PinDriver& d, uint32_t start, const uint8_t* data, size_t n, const PrestoSteps& steps = PrestoSteps()) {
    d.vcc(6250);
    d.wait(2);
    if (steps.set_margin) {
        m512_margin(d, true);
    }
    bool ok = true;
    for (size_t i = 0; i < n && ok; i++) {
        for (int k = 0;;) {
            g_pulse(d, start + (uint32_t)i, data[i], M512);
            if (g_verify(d) == data[i]) {
                break;
            }
            if (++k == 25) {
                ok = false;
                break;
            }
        }
    }
    if (steps.reset_margin) {
        m512_margin(d, false);
    }
    if (steps.final_check) {
        const uint16_t levels[2] = {6000, 4200};
        for (uint16_t vcc : levels) {
            d.vcc(vcc);
            for (size_t i = 0; i < n; i++) {
                g_read(d, start + (uint32_t)i);
            }
        }
    }
    d.oe(false);
    d.vcc(5000);
    return ok;
}

/* MARGIN MODE set, VCC 6.25 V, and a program pulse at 0x40 that has begun
 * (E low). */
void m512_pulse_open(Bench& b) {
    m512_margin(b.d, true);
    b.d.vcc(6250);
    g_pulse_open(b.d, 0x40, 0x00, M512);
}

void assert_mem(const Eprom27& c, uint32_t start, const uint8_t* data, size_t n) {
    for (size_t i = 0; i < n; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(data[i], c.mem[start + i], "the part holds the programmed byte");
    }
}

/* ------------------------------------------------------------------ */
/* /PGM parts: M27C1001, 2764A.                                        */
/* ------------------------------------------------------------------ */

struct PTimes {
    uint16_t vpp_mv;
    uint64_t width_us;
    uint64_t ces_us; /* /CE low to /PGM low */
};

/* One /PGM pulse with /CE low and /OE high (M27C1001.pdf p.17, 2764A.pdf
 * p.9). VPP is already on. */
void p_pulse(PinDriver& d, uint32_t a, uint8_t v, const PTimes& p) {
    d.oe(false);
    d.address(a);
    d.data(v);
    d.wait(2);
    d.ce(true);
    d.wait(p.ces_us);
    d.pgm(true);
    d.wait(p.width_us);
    d.pgm(false);
    d.wait(2);
}

/* The verify: /CE and /OE low, /PGM high, VPP still at the program level. */
uint8_t p_verify(PinDriver& d) {
    d.release();
    d.oe(true);
    d.wait(1);
    uint8_t v = d.read();
    d.oe(false);
    d.ce(false);
    return v;
}

uint8_t p_read(PinDriver& d, uint32_t a) {
    d.release();
    d.address(a);
    d.oe(true);
    d.ce(true);
    d.wait(1);
    uint8_t v = d.read();
    d.ce(false);
    return v;
}

const PTimes M1001 = {12750, 100, 2};
const PTimes I2764 = {12500, 1000, 2};

/* M27C1001.pdf p.10 Figure 5, Presto II. */
bool presto_ii(PinDriver& d, uint32_t start, const uint8_t* data, size_t n, bool verify_with_vpp = true) {
    d.vcc(6250);
    d.wait(2);
    d.vpp(12750);
    d.wait(2);
    bool ok = true;
    for (size_t i = 0; i < n && ok; i++) {
        for (int k = 0;;) {
            p_pulse(d, start + (uint32_t)i, data[i], M1001);
            if (!verify_with_vpp) {
                d.vpp(5000);
            }
            uint8_t got = p_verify(d);
            if (!verify_with_vpp) {
                d.vpp(12750);
                d.wait(2);
            }
            if (got == data[i]) {
                break;
            }
            if (++k == 25) {
                ok = false;
                break;
            }
        }
    }
    d.vpp(5000); /* VPP = VCC for the reads */
    const uint16_t levels[2] = {6000, 4200};
    for (uint16_t vcc : levels) {
        d.vcc(vcc);
        if (vcc < 4500) {
            d.vpp(0); /* "VCC or VSS": VSS when VCC is below 4.5 V */
        }
        for (size_t i = 0; i < n; i++) {
            p_read(d, start + (uint32_t)i);
        }
    }
    d.vcc(5000);
    d.vpp(5000);
    return ok;
}

/* 2764A.pdf p.5 and p.6 Figure 3: 1 ms pulses with a verify after each, up to
 * 25, then one pulse of 3X ms; at the end Vcc = Vpp = 5 V and every byte
 * read. */
void inteligent(PinDriver& d, uint32_t start, const uint8_t* data, size_t n, uint32_t overprogram_factor = 3) {
    d.vcc(6000);
    d.wait(2);
    d.vpp(12500);
    d.wait(2);
    for (size_t i = 0; i < n; i++) {
        uint32_t x = 0;
        for (;;) {
            p_pulse(d, start + (uint32_t)i, data[i], I2764);
            x++;
            if (p_verify(d) == data[i] || x == 25) {
                break;
            }
        }
        if (overprogram_factor) {
            PTimes over = I2764;
            over.width_us = overprogram_factor * x * 1000;
            p_pulse(d, start + (uint32_t)i, data[i], over);
            p_verify(d);
        }
    }
    d.vcc(5000);
    d.vpp(5000);
    d.wait(2);
    for (size_t i = 0; i < n; i++) {
        p_read(d, start + (uint32_t)i);
    }
}

}  // namespace

/* =================================================================== */
/* M27C512                                                              */
/* =================================================================== */

void test_m27c512_presto_iib(void) {
    Bench b(m27c512());
    b.c.pulses_needed[0x1003] = 3;
    TEST_ASSERT_TRUE(presto_iib(b.d, 0x1000, DATA, 8));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x1000, DATA, 8);
    TEST_ASSERT_EQUAL_UINT32(3, b.c.pulses[0x1003]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.margin_sets);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.margin_resets);
}

void test_m27c512_presto_iib_fails_after_25_pulses(void) {
    Bench b(m27c512());
    b.c.pulses_needed[0x1001] = 1000;
    TEST_ASSERT_FALSE(presto_iib(b.d, 0x1000, DATA, 2, NO_FINAL_CHECK));
    TEST_ASSERT_EQUAL_UINT32(25, b.c.pulses[0x1001]);
    /* The flow ends at FAIL: no final check is due. */
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
}

void test_m27c512_read(void) {
    Bench b(m27c512());
    b.c.mem[0x2345] = 0x67;
    TEST_ASSERT_EQUAL_HEX8(0x67, g_read(b.d, 0x2345));
    ASSERT_CLEAN(b.c);
}

void test_m27c512_read_before_the_access_time(void) {
    Bench b(m27c512());
    b.d.address(0x10);
    b.d.oe(true);
    b.d.ce(true);
    b.d.wait(0);
    b.c.read(0x10, b.d.t); /* sampled in the same us as /CE fell */
    ASSERT_ONLY_RULE(b.c, "tACC", "M27C512.pdf p.13");
}

void test_m27c512_program_inhibit(void) {
    Bench b(m27c512());
    b.d.address(0x20);
    b.d.data(0x00);
    b.d.wait(2);
    b.d.vpp(12750); /* E high: program inhibit */
    b.d.wait(200);
    b.d.vpp(0);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x20]);
    ASSERT_CLEAN(b.c);
}

void test_m27c512_program_changes_1_to_0_only(void) {
    Bench b(m27c512());
    b.c.mem[0x30] = 0xF0;
    m512_margin(b.d, true);
    b.d.vcc(6250);
    g_pulse(b.d, 0x30, 0x0F, M512);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x30]);
}

void test_m27c512_signature(void) {
    Bench b(m27c512());
    b.d.a9(12000);
    b.d.wait(2);
    TEST_ASSERT_EQUAL_HEX8(0x20, g_read(b.d, 0x0000));
    TEST_ASSERT_EQUAL_HEX8(0x3D, g_read(b.d, 0x0001));
    b.d.a9(0);
    ASSERT_CLEAN(b.c);
}

void test_m27c512_signature_with_a9_above_vid(void) {
    Bench b(m27c512());
    b.d.a9(13000);
    g_read(b.d, 0x0000);
    ASSERT_ONLY_RULE(b.c, "a9_level", "M27C512.pdf p.8");
}

void test_m27c512_signature_with_another_address_line_high(void) {
    Bench b(m27c512());
    b.d.a9(12000);
    g_read(b.d, 0x0002);
    ASSERT_ONLY_RULE(b.c, "id_lines", "M27C512.pdf p.8");
}

void test_m27c512_a9_above_its_absolute_maximum(void) {
    Bench b(m27c512());
    b.d.a9(14000);
    ASSERT_RULE(b.c, "a9_abs", "M27C512.pdf p.10");
}

void test_m27c512_vpp_above_its_absolute_maximum(void) {
    Bench b(m27c512());
    b.d.vpp(14500);
    ASSERT_RULE(b.c, "vpp_abs", "M27C512.pdf p.10");
}

void test_m27c512_vpp_before_vcc(void) {
    Bench b(m27c512());
    b.d.vcc(0);
    b.d.vpp(12750);
    ASSERT_ONLY_RULE(b.c, "vcc_seq", "M27C512.pdf p.16");
}

void test_m27c512_program_without_margin_mode(void) {
    Bench b(m27c512());
    presto_iib(b.d, 0x1000, DATA, 2, NO_MARGIN_MODE);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "margin", "M27C512.pdf p.7");
}

void test_m27c512_margin_mode_not_reset(void) {
    Bench b(m27c512());
    presto_iib(b.d, 0x1000, DATA, 2, NO_MARGIN_RESET);
    b.c.finish(b.d.t);
    ASSERT_RULE(b.c, "margin_reset", "M27C512.pdf p.7");
}

void test_m27c512_margin_vpp_with_a9(void) {
    Bench b(m27c512());
    MarginTimes m;
    m.a9_to_vpp = 0;
    m512_margin(b.d, true, m);
    ASSERT_RULE(b.c, "tA9HVPH", "M27C512.pdf p.14");
}

void test_m27c512_margin_e_low_with_vpp(void) {
    Bench b(m27c512());
    MarginTimes m;
    m.vpp_to_e = 0;
    m512_margin(b.d, true, m);
    ASSERT_RULE(b.c, "tVPHEL", "M27C512.pdf p.14");
}

/* M27C512.pdf p.15 Figure 8: E falls, then A10 goes to its SET level while
 * E is low, tA10HEH (1 us) before E rises. MARGIN MODE decodes only A8, A9
 * and A10, so the A10 change is no address hold break. */
void test_m27c512_margin_a10_while_e_is_low(void) {
    Bench b(m27c512());
    b.d.address(0x0100); /* A8 high, A10 low */
    b.d.wait(2);
    b.d.a9(12000);
    b.d.wait(2); /* tA9HVPH */
    b.d.vpp(12750);
    b.d.wait(2); /* tVPHEL */
    b.d.ce(true);
    b.d.wait(2);
    b.d.address(0x0500); /* A10 high while E is low */
    b.d.wait(1);         /* tA10HEH */
    b.d.ce(false);
    b.d.wait(1); /* tEXA10X */
    b.d.address(0x0100);
    b.d.wait(1); /* tEXVPX: 2 us after E rose */
    b.d.vpp(0);
    b.d.wait(2); /* tVPXA9X */
    b.d.a9(0);
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_TRUE_MESSAGE(b.c.margin, "M27C512.pdf p.15 Figure 8: MARGIN MODE is set");
}

void test_m27c512_margin_a10_late(void) {
    Bench b(m27c512());
    b.d.address(0x0100);
    b.d.wait(2);
    b.d.a9(12000);
    b.d.wait(2);
    b.d.vpp(12750);
    b.d.wait(2);
    b.d.ce(true);
    b.d.wait(2);
    b.d.address(0x0500); /* A10 high in the same us as E rises */
    b.d.ce(false);
    ASSERT_ONLY_RULE(b.c, "tA10HEH", "M27C512.pdf p.14");
}

void test_m27c512_margin_a10_changes_after_e(void) {
    Bench b(m27c512());
    b.d.address(0x0500);
    b.d.wait(2);
    b.d.a9(12000);
    b.d.wait(2);
    b.d.vpp(12750);
    b.d.wait(2);
    b.d.ce(true);
    b.d.wait(2);
    b.d.ce(false);
    b.d.address(0x0100); /* no tEXA10X */
    ASSERT_RULE(b.c, "tEXA10X", "M27C512.pdf p.14");
}

void test_m27c512_margin_vpp_off_with_e(void) {
    Bench b(m27c512());
    MarginTimes m;
    m.e_to_vpp_off = 0;
    m512_margin(b.d, true, m);
    ASSERT_RULE(b.c, "tEXVPX", "M27C512.pdf p.14");
}

void test_m27c512_margin_a9_off_with_vpp(void) {
    Bench b(m27c512());
    MarginTimes m;
    m.vpp_to_a9_off = 0;
    m512_margin(b.d, true, m);
    ASSERT_RULE(b.c, "tVPXA9X", "M27C512.pdf p.14");
}

void test_m27c512_e_low_with_a9_at_vid_and_a8_low(void) {
    Bench b(m27c512());
    b.d.address(0x0000);
    b.d.a9(12000);
    b.d.wait(2);
    b.d.vpp(12750);
    b.d.wait(2);
    b.d.ce(true);
    ASSERT_RULE(b.c, "mode", "M27C512.pdf p.5");
}

/* One rule of the program pulse broken at a time. */
void m512_one_pulse(Bench& b, GTimes g) {
    m512_margin(b.d, true);
    b.d.vcc(6250);
    g_pulse(b.d, 0x40, 0x00, g);
}

void test_m27c512_short_pulse_programs_nothing(void) {
    Bench b(m27c512());
    GTimes g = M512;
    g.width_us = 50;
    m512_one_pulse(b, g);
    ASSERT_ONLY_RULE(b.c, "tPW", "M27C512.pdf p.16");
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x40]);
}

void test_m27c512_long_pulse(void) {
    Bench b(m27c512());
    GTimes g = M512;
    g.width_us = 110;
    m512_one_pulse(b, g);
    ASSERT_ONLY_RULE(b.c, "tPW", "M27C512.pdf p.16");
}

void test_m27c512_pulse_too_soon_after_vpp(void) {
    Bench b(m27c512());
    GTimes g = M512;
    g.vps_us = 1;
    m512_one_pulse(b, g);
    ASSERT_ONLY_RULE(b.c, "tVPS", "M27C512.pdf p.16");
}

void test_m27c512_address_too_late(void) {
    Bench b(m27c512());
    m512_margin(b.d, true);
    b.d.vcc(6250);
    b.d.data(0x00);
    b.d.wait(2);
    b.d.vpp(12750);
    b.d.wait(1);
    b.d.address(0x40);
    b.d.wait(1); /* tAVEL 1 us */
    b.d.ce(true);
    ASSERT_ONLY_RULE(b.c, "tAS", "M27C512.pdf p.16");
}

void test_m27c512_data_too_late(void) {
    Bench b(m27c512());
    m512_margin(b.d, true);
    b.d.vcc(6250);
    b.d.address(0x40);
    b.d.wait(2);
    b.d.vpp(12750);
    b.d.wait(1);
    b.d.data(0x00);
    b.d.wait(1); /* tQVEL 1 us */
    b.d.ce(true);
    ASSERT_ONLY_RULE(b.c, "tDS", "M27C512.pdf p.16");
}

void test_m27c512_data_not_driven(void) {
    Bench b(m27c512());
    m512_margin(b.d, true);
    b.d.vcc(6250);
    b.d.release();
    b.d.address(0x40);
    b.d.wait(2);
    b.d.vpp(12750);
    b.d.wait(2);
    b.d.ce(true);
    ASSERT_ONLY_RULE(b.c, "tDS", "M27C512.pdf p.16");
}

void test_m27c512_data_changes_after_the_pulse(void) {
    Bench b(m27c512());
    m512_pulse_open(b);
    b.d.wait(100);
    b.d.ce(false);
    b.d.wait(1);
    b.d.data(0x55); /* tEHQX 1 us */
    ASSERT_ONLY_RULE(b.c, "tDH", "M27C512.pdf p.16");
}

void test_m27c512_address_changes_during_the_pulse(void) {
    Bench b(m27c512());
    m512_pulse_open(b);
    b.d.wait(50);
    b.d.address(0x41);
    b.d.wait(50);
    b.d.ce(false);
    ASSERT_ONLY_RULE(b.c, "tAH", "M27C512.pdf p.16");
}

void test_m27c512_vpp_off_too_soon_after_the_pulse(void) {
    Bench b(m27c512());
    GTimes g = M512;
    g.vph_us = 1;
    m512_one_pulse(b, g);
    ASSERT_ONLY_RULE(b.c, "tVPH", "M27C512.pdf p.16");
}

void test_m27c512_vpp_off_during_the_pulse(void) {
    Bench b(m27c512());
    m512_pulse_open(b);
    b.d.wait(100);
    b.d.vpp(0);
    ASSERT_RULE(b.c, "tVPH", "M27C512.pdf p.16");
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x40]);
}

void test_m27c512_verify_too_soon_after_vpp(void) {
    Bench b(m27c512());
    m512_one_pulse(b, M512);
    b.d.release();
    b.d.oe(true);
    b.d.ce(true); /* tVPLEL 0 us after VPP left G */
    b.d.wait(1);
    b.d.read();
    ASSERT_RULE(b.c, "tVR", "M27C512.pdf p.16");
}

void test_m27c512_verify_with_vpp_on_g(void) {
    Bench b(m27c512());
    m512_pulse_open(b);
    b.d.wait(100);
    b.d.ce(false);
    b.d.wait(2);
    b.d.oe(true); /* the /OE signal low, but G/VPP stays at VPP */
    b.d.ce(true);
    b.d.wait(1);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.d.read());
    ASSERT_RULE(b.c, "verify_g", "M27C512.pdf p.8");
}

void test_m27c512_two_pulses_without_a_verify(void) {
    Bench b(m27c512());
    m512_margin(b.d, true);
    b.d.vcc(6250);
    g_pulse(b.d, 0x40, 0x00, M512);
    b.d.wait(2);
    g_pulse(b.d, 0x40, 0x00, M512);
    ASSERT_ONLY_RULE(b.c, "verify_between", "M27C512.pdf p.7");
}

void test_m27c512_pulse_26(void) {
    Bench b(m27c512());
    b.c.pulses_needed[0x40] = 1000;
    m512_margin(b.d, true);
    b.d.vcc(6250);
    for (int i = 0; i < 26; i++) {
        g_pulse(b.d, 0x40, 0x00, M512);
        g_verify(b.d);
    }
    ASSERT_ONLY_RULE(b.c, "max_pulses", "M27C512.pdf p.7");
}

void test_m27c512_pulse_after_a_good_verify(void) {
    Bench b(m27c512());
    m512_margin(b.d, true);
    b.d.vcc(6250);
    g_pulse(b.d, 0x40, 0x00, M512);
    TEST_ASSERT_EQUAL_HEX8(0x00, g_verify(b.d));
    g_pulse(b.d, 0x40, 0x00, M512);
    ASSERT_ONLY_RULE(b.c, "after_verify", "M27C512.pdf p.7");
}

void test_m27c512_no_final_check(void) {
    Bench b(m27c512());
    presto_iib(b.d, 0x1000, DATA, 2, NO_FINAL_CHECK);
    b.c.finish(b.d.t);
    /* The missing read also breaks the HARDWARE level rule: it stands alone. */
    ASSERT_RULE(b.c, "final_check", "M27C512.pdf p.7");
    ASSERT_RULE(b.c, "final_vcc", "M27C512.pdf p.7");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, b.c.count(ds::FIRMWARE), all_text(b.c).c_str());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, b.c.count(ds::HARDWARE), all_text(b.c).c_str());
}

void test_m27c512_final_check_at_5v_is_a_hardware_limit(void) {
    Bench b(m27c512());
    presto_iib(b.d, 0x1000, DATA, 2, NO_FINAL_CHECK);
    for (uint32_t i = 0; i < 2; i++) {
        g_read(b.d, 0x1000 + i); /* at VCC 5 V */
    }
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "final_vcc", "M27C512.pdf p.7");
    TEST_ASSERT_EQUAL(1, (int)b.c.count(HARDWARE));
}

void test_m27c512_program_at_5v_is_a_hardware_limit(void) {
    Bench b(m27c512());
    m512_margin(b.d, true);
    b.d.vcc(5000);
    g_pulse(b.d, 0x40, 0x00, M512);
    ASSERT_ONLY_RULE(b.c, "vcc_prog", "M27C512.pdf p.14");
    TEST_ASSERT_EQUAL(0, (int)b.c.count(FIRMWARE));
}

void test_m27c512_verify_at_5v_is_a_hardware_limit(void) {
    Bench b(m27c512());
    m512_margin(b.d, true);
    b.d.vcc(6250);
    g_pulse(b.d, 0x40, 0x00, M512);
    b.d.vcc(5000);
    g_verify(b.d);
    ASSERT_ONLY_RULE(b.c, "vcc_verify", "M27C512.pdf p.8");
}

/* =================================================================== */
/* M27C1001                                                             */
/* =================================================================== */

void test_m27c1001_presto_ii(void) {
    Bench b(m27c1001());
    b.c.pulses_needed[0x1FF02] = 4;
    TEST_ASSERT_TRUE(presto_ii(b.d, 0x1FF00, DATA, 8));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x1FF00, DATA, 8);
    TEST_ASSERT_EQUAL_UINT32(4, b.c.pulses[0x1FF02]);
}

void test_m27c1001_read_with_vpp_at_vcc_or_vss(void) {
    Bench b(m27c1001());
    b.c.mem[0x12345] = 0x9A;
    TEST_ASSERT_EQUAL_HEX8(0x9A, p_read(b.d, 0x12345));
    b.d.vpp(0);
    TEST_ASSERT_EQUAL_HEX8(0x9A, p_read(b.d, 0x12345));
    ASSERT_CLEAN(b.c);
}

void test_m27c1001_read_with_vpp_between_levels(void) {
    Bench b(m27c1001());
    b.d.vpp(9000);
    p_read(b.d, 0x10);
    ASSERT_ONLY_RULE(b.c, "vpp_level", "M27C1001.pdf p.8");
}

void test_m27c1001_pulse_on_e_with_p_already_low(void) {
    Bench b(m27c1001());
    b.d.vcc(6250);
    b.d.vpp(12750);
    b.d.wait(2);
    b.d.oe(false);
    b.d.address(0x10);
    b.d.data(0x00);
    b.d.pgm(true);
    b.d.wait(2);
    b.d.ce(true); /* E pulse with P low: what the firmware drives */
    b.d.wait(100);
    b.d.ce(false);
    ASSERT_ONLY_RULE(b.c, "tCES", "M27C1001.pdf p.17");
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x10]);
}

void test_m27c1001_p_too_soon_after_e(void) {
    Bench b(m27c1001());
    b.d.vcc(6250);
    b.d.vpp(12750);
    b.d.wait(2);
    PTimes p = M1001;
    p.ces_us = 1;
    p_pulse(b.d, 0x10, 0x00, p);
    ASSERT_ONLY_RULE(b.c, "tCES", "M27C1001.pdf p.17");
}

void test_m27c1001_verify_with_vpp_off(void) {
    Bench b(m27c1001());
    presto_ii(b.d, 0x100, DATA, 2, false);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "verify_mode", "M27C1001.pdf p.10");
}

void test_m27c1001_program_inhibit(void) {
    Bench b(m27c1001());
    b.d.vcc(6250);
    b.d.vpp(12750);
    b.d.wait(2);
    b.d.address(0x10);
    b.d.data(0x00);
    b.d.wait(2);
    b.d.pgm(true); /* E high: program inhibit */
    b.d.wait(100);
    b.d.pgm(false);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x10]);
    ASSERT_CLEAN(b.c);
}

void test_m27c1001_signature(void) {
    Bench b(m27c1001());
    b.d.a9(12000);
    TEST_ASSERT_EQUAL_HEX8(0x20, p_read(b.d, 0));
    TEST_ASSERT_EQUAL_HEX8(0x05, p_read(b.d, 1));
    ASSERT_CLEAN(b.c);
}

void test_m27c1001_signature_with_vpp_not_at_vcc(void) {
    Bench b(m27c1001());
    b.d.vpp(0);
    b.d.a9(12000);
    p_read(b.d, 0);
    ASSERT_ONLY_RULE(b.c, "id_vpp", "M27C1001.pdf p.10");
}

/* =================================================================== */
/* 2764A                                                                */
/* =================================================================== */

void test_2764a_inteligent_programming(void) {
    Bench b(i2764a());
    b.c.pulses_needed[0x0102] = 2;
    inteligent(b.d, 0x0100, DATA, 8);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x0100, DATA, 8);
    TEST_ASSERT_EQUAL_UINT32(2, b.c.pulses[0x0102]);
}

void test_2764a_no_overprogram_pulse(void) {
    Bench b(i2764a());
    inteligent(b.d, 0x0100, DATA, 2, 0);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "overprogram", "2764A.pdf p.5");
}

void test_2764a_overprogram_pulse_of_the_wrong_width(void) {
    Bench b(i2764a());
    inteligent(b.d, 0x0100, DATA, 2, 2); /* 2X ms, not 3X */
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "tOPW", "2764A.pdf p.5");
}

void test_2764a_oe_high_too_late(void) {
    Bench b(i2764a());
    b.d.vcc(6000);
    b.d.vpp(12500);
    b.d.oe(true);
    b.d.address(0x10);
    b.d.data(0x00);
    b.d.ce(true);
    b.d.wait(2);
    b.d.oe(false);
    b.d.wait(1); /* tOES 1 us */
    b.d.pgm(true);
    ASSERT_ONLY_RULE(b.c, "tOES", "2764A.pdf p.8");
}

void test_2764a_read_with_pgm_low(void) {
    Bench b(i2764a());
    b.d.pgm(true);
    p_read(b.d, 0x10);
    ASSERT_ONLY_RULE(b.c, "read_pgm", "2764A.pdf p.4");
}

/* 2764A.pdf p.4 Table 1: Read is CE and OE at VIL, PGM at VIH, Vpp = Vcc. */
void test_2764a_read(void) {
    Bench b(i2764a());
    b.c.mem[0x1FFF] = 0x3C;
    TEST_ASSERT_EQUAL_HEX8(0x3C, p_read(b.d, 0x1FFF));
    ASSERT_CLEAN(b.c);
}

void test_2764a_read_with_vpp_low(void) {
    Bench b(i2764a());
    b.d.vpp(0);
    p_read(b.d, 0x10);
    ASSERT_ONLY_RULE(b.c, "vpp_level", "2764A.pdf p.4");
}

void test_2764a_identifier(void) {
    Bench b(i2764a());
    b.d.a9(12000);
    TEST_ASSERT_EQUAL_HEX8(0x89, p_read(b.d, 0));
    TEST_ASSERT_EQUAL_HEX8(0x08, p_read(b.d, 1));
    ASSERT_CLEAN(b.c);
}

void test_2764a_vpp_above_14v(void) {
    Bench b(i2764a());
    b.d.vpp(14500);
    ASSERT_RULE(b.c, "vpp_abs", "2764A.pdf p.2");
}

/* =================================================================== */
/* 2716                                                                 */
/* =================================================================== */

/* 2716.pdf p.2 and p.6: CE low (program inhibit) while Vpp rises to 25 V;
 * for each byte the address and data, then CE high for 50 ms with OE high. */
void i2716_program(PinDriver& d, uint32_t start, const uint8_t* data, size_t n, uint64_t width = 50000) {
    d.ce(true);
    d.oe(false);
    d.wait(2);
    d.vpp(25000);
    d.wait(2);
    for (size_t i = 0; i < n; i++) {
        d.address(start + (uint32_t)i);
        d.data(data[i]);
        d.wait(2);
        d.ce(false); /* the active-high pulse */
        d.wait(width);
        d.ce(true);
        d.wait(2);
    }
    /* A verify at Vpp 25 V: CE and OE low. */
    d.release();
    for (size_t i = 0; i < n; i++) {
        d.address(start + (uint32_t)i);
        d.wait(2);
        d.oe(true);
        d.wait(1);
        d.read();
        d.oe(false);
        d.wait(2);
    }
    d.vpp(5000);
}

/* Program inhibit with Vpp at 25 V, then a program pulse at 0x10 that has
 * begun (CE/PGM high). */
void i2716_pulse_open(PinDriver& d) {
    d.ce(true);
    d.vpp(25000);
    d.address(0x10);
    d.data(0x00);
    d.wait(2);
    d.ce(false);
}

void test_2716_program(void) {
    Bench b(i2716());
    i2716_program(b.d, 0x100, DATA, 4);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x100, DATA, 4);
}

void test_2716_read(void) {
    Bench b(i2716());
    b.c.mem[0x7FF] = 0x42;
    TEST_ASSERT_EQUAL_HEX8(0x42, p_read(b.d, 0x7FF));
    ASSERT_CLEAN(b.c);
}

void test_2716_program_inhibit(void) {
    Bench b(i2716());
    b.d.ce(true);
    b.d.vpp(25000);
    b.d.address(0x10);
    b.d.data(0x00);
    b.d.wait(60000); /* CE low, OE high, Vpp 25 V */
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x10]);
    ASSERT_CLEAN(b.c);
}

void test_2716_ce_held_high(void) {
    Bench b(i2716());
    i2716_program(b.d, 0x100, DATA, 1, 60000); /* "no DC signal on CE": 60 ms */
    ASSERT_ONLY_RULE(b.c, "tPW", "2716.pdf p.6");
}

void test_2716_vpp_25v_in_standby(void) {
    Bench b(i2716());
    b.d.oe(true);
    b.d.vpp(25000); /* CE high, OE low */
    ASSERT_ONLY_RULE(b.c, "vpp_standby", "2716.pdf p.2");
}

void test_2716_read_with_vpp_off(void) {
    Bench b(i2716());
    b.d.vpp(0);
    p_read(b.d, 0x10);
    ASSERT_ONLY_RULE(b.c, "vpp_level", "2716.pdf p.2");
}

void test_2716_oe_low_right_after_the_pulse(void) {
    Bench b(i2716());
    i2716_pulse_open(b.d);
    b.d.wait(50000);
    b.d.ce(true);
    b.d.wait(1);
    b.d.oe(true); /* tOEH 1 us */
    ASSERT_RULE(b.c, "tOEH", "2716.pdf p.6");
}

void test_2716_address_change_right_after_the_pulse(void) {
    Bench b(i2716());
    i2716_pulse_open(b.d);
    b.d.wait(50000);
    b.d.ce(true);
    b.d.wait(1);
    b.d.address(0x11); /* tAH 1 us */
    ASSERT_ONLY_RULE(b.c, "tAH", "2716.pdf p.6");
}

void test_2716_vpp_off_during_the_pulse(void) {
    Bench b(i2716());
    i2716_pulse_open(b.d);
    b.d.wait(50000);
    b.d.vpp(5000);
    ASSERT_RULE(b.c, "vpp_drop", "2716.pdf p.6");
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x10]);
}

void test_2716_has_no_identifier(void) {
    Bench b(i2716());
    b.d.a9(5500);
    b.d.a9(12000);
    p_read(b.d, 0);
    ASSERT_RULE(b.c, "no_id", "2716.pdf p.2");
    ASSERT_RULE(b.c, "a9_abs", "2716.pdf p.3");
}

/* =================================================================== */
/* 2732A                                                                */
/* =================================================================== */

const GTimes I2732 = {21000, 50000, 2, 2, 2};

void test_2732a_program(void) {
    Bench b(i2732a());
    for (uint32_t i = 0; i < 4; i++) {
        g_pulse(b.d, 0x200 + i, DATA[i], I2732);
        TEST_ASSERT_EQUAL_HEX8(DATA[i], g_verify(b.d));
    }
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
}

void test_2732a_read(void) {
    Bench b(i2732a());
    b.c.mem[0xFFF] = 0x24;
    TEST_ASSERT_EQUAL_HEX8(0x24, g_read(b.d, 0xFFF));
    ASSERT_CLEAN(b.c);
}

void test_2732a_vpp_of_25v(void) {
    Bench b(i2732a());
    GTimes g = I2732;
    g.vpp_mv = 25000;
    g_pulse(b.d, 0x200, 0x00, g);
    ASSERT_RULE(b.c, "vpp_abs", "2732A.pdf p.2");
}

void test_2732a_pulse_too_soon_after_vpp(void) {
    Bench b(i2732a());
    GTimes g = I2732;
    g.vps_us = 0;
    g_pulse(b.d, 0x200, 0x00, g);
    ASSERT_ONLY_RULE(b.c, "tVPS", "2732A.pdf p.6");
}

void test_2732a_vpp_off_with_ce(void) {
    Bench b(i2732a());
    GTimes g = I2732;
    g.vph_us = 0;
    g_pulse(b.d, 0x200, 0x00, g);
    ASSERT_ONLY_RULE(b.c, "tVPH", "2732A.pdf p.6");
}

void test_2732a_500us_pulse(void) {
    Bench b(i2732a());
    GTimes g = I2732;
    g.width_us = 500;
    g_pulse(b.d, 0x200, 0x00, g);
    ASSERT_ONLY_RULE(b.c, "tPW", "2732A.pdf p.6");
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x200]);
}

void test_2732a_identifier(void) {
    Bench b(i2732a());
    b.d.a9(12000);
    TEST_ASSERT_EQUAL_HEX8(0x89, g_read(b.d, 0));
    TEST_ASSERT_EQUAL_HEX8(0x01, g_read(b.d, 1));
    ASSERT_CLEAN(b.c);
}

/* =================================================================== */
/* W27C512                                                              */
/* =================================================================== */

const GTimes W512 = {12000, 100, 2, 2, 2};

/* W27C512.pdf p.11 Smart Programming Algorithm 2: per byte, pulse and verify,
 * X up to 25; then compare all bytes at VCC = 5 V. compare = false leaves
 * the compare out. */
void smart_2(PinDriver& d, uint32_t start, const uint8_t* data, size_t n, bool compare = true) {
    for (size_t i = 0; i < n; i++) {
        for (int x = 0; x < 25; x++) {
            g_pulse(d, start + (uint32_t)i, data[i], W512);
            if (g_verify(d) == data[i]) {
                break;
            }
        }
    }
    for (size_t i = 0; compare && i < n; i++) {
        g_read(d, start + (uint32_t)i);
    }
}

/* W27C512.pdf p.10 Smart Programming Algorithm 1: one pulse on every byte,
 * then verify each byte with pulses until it passes. */
void smart_1(PinDriver& d, uint32_t start, const uint8_t* data, size_t n) {
    for (size_t i = 0; i < n; i++) {
        g_pulse(d, start + (uint32_t)i, data[i], W512);
        d.wait(2);
    }
    for (size_t i = 0; i < n; i++) {
        d.address(start + (uint32_t)i);
        for (int x = 1; g_verify(d) != data[i] && x < 25; x++) {
            g_pulse(d, start + (uint32_t)i, data[i], W512);
        }
    }
    for (size_t i = 0; i < n; i++) {
        g_read(d, start + (uint32_t)i);
    }
}

void test_w27c512_smart_programming_1(void) {
    Bench b(w27c512());
    b.c.pulses_needed[0x10] = 3;
    smart_1(b.d, 0x10, DATA, 8);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x10, DATA, 8);
}

void test_w27c512_smart_programming_2(void) {
    Bench b(w27c512());
    b.c.pulses_needed[0x12] = 2;
    smart_2(b.d, 0x10, DATA, 8);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x10, DATA, 8);
}

/* W27C512.pdf p.11: the verify of each byte after its own pulse is not the
 * compare. A later pulse can disturb a byte, so the compare of all bytes
 * comes after the last address. */
void test_w27c512_smart_programming_without_the_compare(void) {
    Bench b(w27c512());
    smart_2(b.d, 0x10, DATA, 8, false);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "final_check", "W27C512.pdf p.10-11");
}

void test_w27c512_vpp_with_ce_low(void) {
    Bench b(w27c512());
    b.d.address(0x10);
    b.d.data(0x00);
    b.d.ce(true);
    b.d.wait(2);
    b.d.vpp(12000); /* OE/VPP rises with CE low */
    ASSERT_RULE(b.c, "tVS", "W27C512.pdf p.7");
}

/* W27C512.pdf p.2 Erase Mode and p.12 Smart Erase: OE/VPP and A9 at VPE, A0
 * low, the other address pins low, data pins high, one CE low pulse of
 * 100 ms; then the erase verify from the first location at VCC 3.75 V,
 * which stops at the first byte that fails; when all pass, the compare of
 * all bytes to FF at VCC 5 V. */
struct Erase {
    uint64_t width_us = 100000;
    uint8_t data = 0xFF;
    uint32_t address = 0;
    uint16_t verify_vcc = 3750; /* 0: no erase verify */
    bool compare = true;        /* the compare to FF after a verify that passed */
};
const Erase NO_VERIFY = {100000, 0xFF, 0, 0, false};

/* Up to the fall of CE: the erase pulse has begun. */
void w512_erase_open(PinDriver& d, const Erase& e = Erase()) {
    d.ce(false);
    d.oe(false);
    d.address(e.address);
    d.data(e.data);
    d.wait(2);
    d.a9(14000);
    d.vpp(14000);
    d.wait(2); /* TOES */
    d.ce(true);
}

/* Reads every byte from the first location at this VCC. stop_on_fail: the
 * read stops at the first byte that is not FF. Returns true when all are
 * FF. */
bool w512_read_all(PinDriver& d, uint16_t vcc, bool stop_on_fail) {
    bool pass = true;
    d.vcc(vcc);
    d.release();
    d.oe(true);
    d.ce(true);
    for (uint32_t a = 0; a < 0x10000; a++) {
        d.address(a);
        d.wait(1);
        if (d.read() != 0xFF) {
            pass = false;
            if (stop_on_fail) {
                break;
            }
        }
    }
    d.ce(false);
    d.oe(false);
    d.vcc(5000);
    return pass;
}

/* One erase pulse, its erase verify and, when the verify passes, the
 * compare. Returns true when the verify passed. */
bool w512_erase(PinDriver& d, const Erase& e = Erase()) {
    w512_erase_open(d, e);
    d.wait(e.width_us);
    d.ce(false);
    d.wait(2); /* TOEH, TAHC */
    d.vpp(0);
    d.a9(0);
    d.wait(2); /* TVR */
    if (!e.verify_vcc) {
        return false;
    }
    const bool pass = w512_read_all(d, e.verify_vcc, true);
    if (pass && e.compare) {
        w512_read_all(d, 5000, false);
    }
    return pass;
}

void test_w27c512_erase(void) {
    Bench b(w27c512());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    w512_erase(b.d);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.erases);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0xFFFF]);
}

void test_w27c512_erase_with_data_not_high(void) {
    Bench b(w27c512());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    Erase e;
    e.data = 0x86;
    w512_erase(b.d, e);
    b.c.finish(b.d.t);
    /* The pulse erases nothing, so the verify fails at the first location
     * and the algorithm is not complete (erase_verify). */
    ASSERT_RULE(b.c, "erase_pins", "W27C512.pdf p.2");
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0]);
}

void test_w27c512_erase_with_an_address_line_high(void) {
    Bench b(w27c512());
    Erase e;
    e.address = 0x0001;
    w512_erase(b.d, e);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "erase_pins", "W27C512.pdf p.2");
}

void test_w27c512_short_erase_pulse(void) {
    Bench b(w27c512());
    Erase e;
    e.width_us = 50000;
    w512_erase(b.d, e);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "tPWE", "W27C512.pdf p.7");
}

/* W27C512.pdf p.12: a part that needs two pulses. The first verify fails at
 * the first location, so a second pulse follows; then the verify passes and
 * the compare follows. */
void test_w27c512_smart_erase_with_two_pulses(void) {
    Bench b(w27c512());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.c.erase_pulses_needed = 2;
    TEST_ASSERT_FALSE(w512_erase(b.d));
    TEST_ASSERT_TRUE(w512_erase(b.d));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_EQUAL_UINT32(2, b.c.erases);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0]);
}

/* W27C512.pdf p.12: X = 20 is the last pulse. Each pulse follows a verify
 * that failed, so only the pulse count breaks. */
void test_w27c512_21_erase_pulses(void) {
    Bench b(w27c512());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.c.erase_pulses_needed = 21;
    for (int i = 0; i < 20; i++) {
        w512_erase(b.d);
    }
    TEST_ASSERT_FALSE(b.c.has("max_erase"));
    TEST_ASSERT_TRUE(w512_erase(b.d));
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "max_erase", "W27C512.pdf p.2");
}

/* W27C512.pdf p.12: a second erase pulse with no failed verify since the
 * first one. */
void test_w27c512_erase_pulse_without_a_failed_verify(void) {
    Bench b(w27c512());
    w512_erase(b.d, NO_VERIFY);
    w512_erase(b.d);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "erase_verify_between", "W27C512.pdf p.2");
}

/* W27C512.pdf p.12: the verify passes, and no compare to FF at VCC 5 V
 * follows. */
void test_w27c512_erase_without_the_compare(void) {
    Bench b(w27c512());
    Erase e;
    e.compare = false;
    w512_erase(b.d, e);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "erase_compare", "W27C512.pdf p.2");
}

void test_w27c512_no_erase_verify(void) {
    Bench b(w27c512());
    w512_erase(b.d, NO_VERIFY);
    b.c.finish(b.d.t);
    /* The missing read also breaks the HARDWARE level rule: it stands alone. */
    ASSERT_RULE(b.c, "erase_verify", "W27C512.pdf p.2");
    ASSERT_RULE(b.c, "erase_vcc", "W27C512.pdf p.2");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, b.c.count(ds::FIRMWARE), all_text(b.c).c_str());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, b.c.count(ds::HARDWARE), all_text(b.c).c_str());
}

void test_w27c512_erase_verify_at_5v_is_a_hardware_limit(void) {
    Bench b(w27c512());
    Erase e;
    e.verify_vcc = 5000;
    w512_erase(b.d, e);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "erase_vcc", "W27C512.pdf p.2");
    TEST_ASSERT_EQUAL(0, (int)b.c.count(FIRMWARE));
}

void test_w27c512_address_change_right_after_erase(void) {
    Bench b(w27c512());
    w512_erase_open(b.d);
    b.d.wait(100000);
    b.d.ce(false);
    b.d.wait(1);
    b.d.address(0x10); /* TAHC 1 us */
    ASSERT_RULE(b.c, "tAHC", "W27C512.pdf p.7");
}

void test_w27c512_erase_inhibit(void) {
    Bench b(w27c512());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.d.address(0);
    b.d.data(0xFF);
    b.d.wait(2);
    b.d.a9(14000);
    b.d.vpp(14000);
    b.d.wait(100000); /* CE high: erase inhibit */
    b.d.vpp(0);
    b.d.a9(0);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0]);
    TEST_ASSERT_EQUAL_UINT32(0, b.c.erase_pulses);
    ASSERT_CLEAN(b.c);
}

void test_w27c512_ce_low_with_vpe_and_a9_logic(void) {
    Bench b(w27c512());
    b.d.address(0);
    b.d.data(0xFF);
    b.d.wait(2);
    b.d.vpp(14000);
    b.d.wait(2);
    b.d.ce(true);
    ASSERT_RULE(b.c, "mode", "W27C512.pdf p.3");
}

/* W27C512.pdf p.3 Table of Operating Modes: Read is CE and OE/VPP at VIL. */
void test_w27c512_read(void) {
    Bench b(w27c512());
    b.c.mem[0xFFFF] = 0xC3;
    TEST_ASSERT_EQUAL_HEX8(0xC3, g_read(b.d, 0xFFFF));
    ASSERT_CLEAN(b.c);
}

void test_w27c512_identifier(void) {
    Bench b(w27c512());
    b.d.a9(12000);
    TEST_ASSERT_EQUAL_HEX8(0xDA, g_read(b.d, 0));
    TEST_ASSERT_EQUAL_HEX8(0x08, g_read(b.d, 1));
    ASSERT_CLEAN(b.c);
}

/* =================================================================== */
/* Branches that the rule sweep found with no test of their own.       */
/* =================================================================== */

/* M27C512.pdf p.16 Table 13: the data must be stable during the pulse. */
void test_m27c512_data_changes_during_the_pulse(void) {
    Bench b(m27c512());
    m512_pulse_open(b);
    b.d.wait(50);
    b.d.data(0x55);
    b.d.wait(50);
    b.d.ce(false);
    ASSERT_RULE(b.c, "tDH", "M27C512.pdf p.16");
    TEST_ASSERT_NOT_NULL(strstr(b.c.text_of("tDH").c_str(), "during the program pulse"));
}

/* M27C512.pdf p.14 Table 12: VPP and A9 stay at their margin levels until
 * E rises (tEXVPX). Here VPP falls while E is still low. */
void test_m27c512_margin_vpp_off_while_e_is_low(void) {
    Bench b(m27c512());
    b.d.address(0x0500);
    b.d.wait(2);
    b.d.a9(12000);
    b.d.wait(2);
    b.d.vpp(12750);
    b.d.wait(2);
    b.d.ce(true);
    b.d.wait(2);
    b.d.vpp(0); /* E still low */
    b.d.ce(false);
    ASSERT_RULE(b.c, "tEXVPX", "M27C512.pdf p.14");
    TEST_ASSERT_NOT_NULL(strstr(b.c.text_of("tEXVPX").c_str(), "before E rose"));
    TEST_ASSERT_EQUAL_UINT32(0, b.c.margin_sets);
}

/* M27C1001.pdf p.17 Table 11: P rises before E (tPHEH). Here E rises
 * first. */
void test_m27c1001_e_rises_before_p(void) {
    Bench b(m27c1001());
    b.d.vcc(6250);
    b.d.vpp(12750);
    b.d.wait(2);
    b.d.oe(false);
    b.d.address(0x10);
    b.d.data(0x00);
    b.d.wait(2);
    b.d.ce(true);
    b.d.wait(2);
    b.d.pgm(true);
    b.d.wait(100);
    b.d.ce(false); /* P still low */
    b.d.wait(2);
    b.d.pgm(false);
    ASSERT_RULE(b.c, "tCES", "M27C1001.pdf p.17");
    TEST_ASSERT_NOT_NULL(strstr(b.c.text_of("tCES").c_str(), "/CE rose before /PGM"));
}

/* 2716.pdf p.6 A.C. Programming: OE stays high during the program pulse and
 * for tOEH after it. Here OE falls during the pulse. */
void test_2716_oe_low_during_the_pulse(void) {
    Bench b(i2716());
    i2716_pulse_open(b.d);
    b.d.wait(50000);
    b.d.oe(true); /* CE/PGM still high */
    ASSERT_RULE(b.c, "tOEH", "2716.pdf p.6");
    TEST_ASSERT_NOT_NULL(strstr(b.c.text_of("tOEH").c_str(), "during the program pulse"));
}

/* W27C512.pdf p.2 Erase Mode and p.7: VPE stays on OE/VPP and A9 until CE
 * rises. Here G/VPP falls during the erase pulse: the pulse erases
 * nothing. */
void test_w27c512_vpe_off_during_the_erase_pulse(void) {
    Bench b(w27c512());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    w512_erase_open(b.d);
    b.d.wait(100000);
    b.d.vpp(0); /* CE still low */
    b.d.a9(0);
    b.d.ce(false);
    ASSERT_RULE(b.c, "tVPH", "W27C512.pdf p.7");
    TEST_ASSERT_EQUAL_UINT32(0, b.c.erases);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0]);
}

/* W27C512.pdf p.4: VCE is 5.0 V +- 0.25 V for the erase. A HARDWARE rule:
 * the shield has no other VCC. */
void test_w27c512_erase_at_vcc_6v(void) {
    Bench b(w27c512());
    b.d.vcc(6000);
    w512_erase(b.d, NO_VERIFY);
    ASSERT_RULE(b.c, "vcc_prog", "W27C512.pdf p.4");
    TEST_ASSERT_EQUAL_UINT32(1, b.c.count(ds::HARDWARE));
}

void run_eprom27_tests(void) {
    RUN_TEST(test_m27c512_presto_iib);
    RUN_TEST(test_m27c512_presto_iib_fails_after_25_pulses);
    RUN_TEST(test_m27c512_read);
    RUN_TEST(test_m27c512_read_before_the_access_time);
    RUN_TEST(test_m27c512_program_inhibit);
    RUN_TEST(test_m27c512_program_changes_1_to_0_only);
    RUN_TEST(test_m27c512_signature);
    RUN_TEST(test_m27c512_signature_with_a9_above_vid);
    RUN_TEST(test_m27c512_signature_with_another_address_line_high);
    RUN_TEST(test_m27c512_a9_above_its_absolute_maximum);
    RUN_TEST(test_m27c512_vpp_above_its_absolute_maximum);
    RUN_TEST(test_m27c512_vpp_before_vcc);
    RUN_TEST(test_m27c512_program_without_margin_mode);
    RUN_TEST(test_m27c512_margin_mode_not_reset);
    RUN_TEST(test_m27c512_margin_vpp_with_a9);
    RUN_TEST(test_m27c512_margin_e_low_with_vpp);
    RUN_TEST(test_m27c512_margin_a10_while_e_is_low);
    RUN_TEST(test_m27c512_margin_a10_late);
    RUN_TEST(test_m27c512_margin_a10_changes_after_e);
    RUN_TEST(test_m27c512_margin_vpp_off_with_e);
    RUN_TEST(test_m27c512_margin_a9_off_with_vpp);
    RUN_TEST(test_m27c512_e_low_with_a9_at_vid_and_a8_low);
    RUN_TEST(test_m27c512_short_pulse_programs_nothing);
    RUN_TEST(test_m27c512_long_pulse);
    RUN_TEST(test_m27c512_pulse_too_soon_after_vpp);
    RUN_TEST(test_m27c512_address_too_late);
    RUN_TEST(test_m27c512_data_too_late);
    RUN_TEST(test_m27c512_data_not_driven);
    RUN_TEST(test_m27c512_data_changes_after_the_pulse);
    RUN_TEST(test_m27c512_address_changes_during_the_pulse);
    RUN_TEST(test_m27c512_vpp_off_too_soon_after_the_pulse);
    RUN_TEST(test_m27c512_vpp_off_during_the_pulse);
    RUN_TEST(test_m27c512_verify_too_soon_after_vpp);
    RUN_TEST(test_m27c512_verify_with_vpp_on_g);
    RUN_TEST(test_m27c512_two_pulses_without_a_verify);
    RUN_TEST(test_m27c512_pulse_26);
    RUN_TEST(test_m27c512_pulse_after_a_good_verify);
    RUN_TEST(test_m27c512_no_final_check);
    RUN_TEST(test_m27c512_final_check_at_5v_is_a_hardware_limit);
    RUN_TEST(test_m27c512_program_at_5v_is_a_hardware_limit);
    RUN_TEST(test_m27c512_verify_at_5v_is_a_hardware_limit);

    RUN_TEST(test_m27c1001_presto_ii);
    RUN_TEST(test_m27c1001_read_with_vpp_at_vcc_or_vss);
    RUN_TEST(test_m27c1001_read_with_vpp_between_levels);
    RUN_TEST(test_m27c1001_pulse_on_e_with_p_already_low);
    RUN_TEST(test_m27c1001_p_too_soon_after_e);
    RUN_TEST(test_m27c1001_verify_with_vpp_off);
    RUN_TEST(test_m27c1001_program_inhibit);
    RUN_TEST(test_m27c1001_signature);
    RUN_TEST(test_m27c1001_signature_with_vpp_not_at_vcc);

    RUN_TEST(test_2764a_inteligent_programming);
    RUN_TEST(test_2764a_no_overprogram_pulse);
    RUN_TEST(test_2764a_overprogram_pulse_of_the_wrong_width);
    RUN_TEST(test_2764a_oe_high_too_late);
    RUN_TEST(test_2764a_read_with_pgm_low);
    RUN_TEST(test_2764a_read);
    RUN_TEST(test_2764a_read_with_vpp_low);
    RUN_TEST(test_2764a_identifier);
    RUN_TEST(test_2764a_vpp_above_14v);

    RUN_TEST(test_2716_program);
    RUN_TEST(test_2716_read);
    RUN_TEST(test_2716_program_inhibit);
    RUN_TEST(test_2716_ce_held_high);
    RUN_TEST(test_2716_vpp_25v_in_standby);
    RUN_TEST(test_2716_read_with_vpp_off);
    RUN_TEST(test_2716_oe_low_right_after_the_pulse);
    RUN_TEST(test_2716_address_change_right_after_the_pulse);
    RUN_TEST(test_2716_vpp_off_during_the_pulse);
    RUN_TEST(test_2716_has_no_identifier);

    RUN_TEST(test_2732a_program);
    RUN_TEST(test_2732a_read);
    RUN_TEST(test_2732a_vpp_of_25v);
    RUN_TEST(test_2732a_pulse_too_soon_after_vpp);
    RUN_TEST(test_2732a_vpp_off_with_ce);
    RUN_TEST(test_2732a_500us_pulse);
    RUN_TEST(test_2732a_identifier);

    RUN_TEST(test_w27c512_smart_programming_1);
    RUN_TEST(test_w27c512_smart_programming_2);
    RUN_TEST(test_w27c512_smart_programming_without_the_compare);
    RUN_TEST(test_w27c512_vpp_with_ce_low);
    RUN_TEST(test_w27c512_erase);
    RUN_TEST(test_w27c512_erase_with_data_not_high);
    RUN_TEST(test_w27c512_erase_with_an_address_line_high);
    RUN_TEST(test_w27c512_short_erase_pulse);
    RUN_TEST(test_w27c512_smart_erase_with_two_pulses);
    RUN_TEST(test_w27c512_21_erase_pulses);
    RUN_TEST(test_w27c512_erase_pulse_without_a_failed_verify);
    RUN_TEST(test_w27c512_erase_without_the_compare);
    RUN_TEST(test_w27c512_no_erase_verify);
    RUN_TEST(test_w27c512_erase_verify_at_5v_is_a_hardware_limit);
    RUN_TEST(test_w27c512_address_change_right_after_erase);
    RUN_TEST(test_w27c512_erase_inhibit);
    RUN_TEST(test_w27c512_ce_low_with_vpe_and_a9_logic);
    RUN_TEST(test_w27c512_read);
    RUN_TEST(test_w27c512_identifier);
    RUN_TEST(test_m27c512_data_changes_during_the_pulse);
    RUN_TEST(test_m27c512_margin_vpp_off_while_e_is_low);
    RUN_TEST(test_m27c1001_e_rises_before_p);
    RUN_TEST(test_2716_oe_low_during_the_pulse);
    RUN_TEST(test_w27c512_vpe_off_during_the_erase_pulse);
    RUN_TEST(test_w27c512_erase_at_vcc_6v);
}
