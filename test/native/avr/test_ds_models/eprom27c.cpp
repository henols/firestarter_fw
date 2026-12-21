/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Self-tests of the 27C parts from Memory_Datasheets/ (folders 18, 20, 21,
 * 23, 24 and 26): the EPROM model (_shared/ds_models/eprom27.h) with the
 * specs of eprom27_parts.h.
 *
 * A reference test does the function as the datasheet shows it: no
 * violation, and the documented result. A negative test breaks one rule: the
 * rule fires with its page. The driver below takes every level and time from
 * the spec, so one driver serves every pulse kind.
 */

#include <unity.h>

#include "../_shared/ds_models/eprom27_parts.h"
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

const uint8_t DATA[8] = {0x12, 0x34, 0x00, 0xA5, 0x5A, 0x80, 0x01, 0xFE};

/* ASSERT_RULE with a page that is not a literal (the part-list helpers). */
void assert_rule(const Chip& c, const char* key, const char* page) {
    TEST_ASSERT_TRUE_MESSAGE(c.has(key), (std::string("rule ") + key + " did not fire; " + all_text(c)).c_str());
    TEST_ASSERT_TRUE_MESSAGE(c.text_of(key).find(page) != std::string::npos,
                             (c.text_of(key) + " does not cite " + page).c_str());
}

uint16_t mid(Band b) { return (uint16_t)((b.min_mv + b.max_mv) / 2); }

/* The nominal pulse: the middle of tPW, or 100 us where the datasheet gives
 * only "100 us" (AMD Flashrite). */
uint64_t nominal_pw(const EpromSpec& s) { return s.tpw_max_us == kNoMaxUs ? 100 : (s.tpw_min_us + s.tpw_max_us) / 2; }

bool g_part(const EpromSpec& s) { return s.kind == CE_LOW && s.vpp_on_oe; }

/* One program pulse of width w as the datasheet draws it:
 *   G/VPP (M27C801, AM27C080): G/VPP to VPP, /CE low pulse, VPP off.
 *   27256 kind (AM27C256, M27C256B, MX27C4000A): /OE high, /CE low pulse.
 *   /PGM parts: /OE high, /CE low, then /PGM low pulse.
 * VPP of a separate VPP pin is already on. */
void pulse(Bench& b, uint32_t a, uint8_t v, uint64_t w) {
    const EpromSpec& s = b.s;
    PinDriver& d = b.d;
    d.oe(false);
    d.address(a);
    d.data(v);
    d.wait(2);
    if (g_part(s)) {
        d.vpp(mid(s.vpp));
        d.wait(2);
        d.ce(true);
        d.wait(w);
        d.ce(false);
        d.wait(2);
        d.vpp(0);
    } else if (s.kind == CE_LOW) {
        d.ce(true);
        d.wait(w);
        d.ce(false);
        d.wait(2);
    } else {
        d.ce(true);
        d.wait(2);
        d.pgm(true);
        d.wait(w);
        d.pgm(false);
        d.wait(2);
    }
}

/* The program verify of the part (its verify row). */
uint8_t verify(Bench& b) {
    const EpromSpec& s = b.s;
    PinDriver& d = b.d;
    d.release();
    d.wait(2);
    uint8_t v;
    if (g_part(s)) {
        d.oe(true); /* G at VIL, tVR after VPP left it */
        d.wait(2);
        d.ce(true);
        d.wait(1);
        v = d.read();
        d.ce(false);
        d.oe(false);
    } else if (s.kind == CE_LOW) {
        d.oe(true); /* /CE at VIH, /OE at VIL, VPP on */
        d.wait(1);
        v = d.read();
        d.oe(false);
    } else {
        d.oe(true); /* /CE and /OE at VIL, /PGM at VIH, VPP on */
        d.ce(true);
        d.wait(1);
        v = d.read();
        d.oe(false);
        d.ce(false);
    }
    return v;
}

/* A read cycle: /CE and /OE (G) at VIL. */
uint8_t read_at(Bench& b, uint32_t a) {
    PinDriver& d = b.d;
    d.release();
    d.address(a);
    d.oe(true);
    d.wait(2);
    d.ce(true);
    d.wait(1);
    uint8_t v = d.read();
    d.ce(false);
    d.oe(false);
    d.wait(2);
    return v;
}

/* MARGIN MODE (Memory_Datasheets/23/M27C801.pdf p.8 Figure 6): A8 high, A9 at VID, G/VPP at VPP,
 * an /E pulse with A10 high (SET) or low (RESET). */
void margin(Bench& b, bool set) {
    PinDriver& d = b.d;
    d.ce(false);
    d.oe(false);
    d.address(0x0100u | (set ? 0x0400u : 0u));
    d.wait(2);
    d.a9(12000);
    d.wait(2);
    d.vpp(12750);
    d.wait(2);
    d.ce(true);
    d.wait(2);
    d.ce(false);
    d.wait(2);
    d.vpp(0);
    d.wait(2);
    d.a9(0);
    d.wait(2);
}

/* The steps of an algorithm. A self-test changes one. */
struct Algo {
    uint16_t vcc_mv = 0;       /* 0: the middle of the program VCC */
    uint64_t width_us = 0;     /* 0: nominal */
    bool final_check = true;
    bool overprogram = true;
    uint64_t limit_opw_us = 0; /* the pulse after the limit (2764 kind); 0: the datasheet width */
};

/* The algorithm of the part: per byte, pulses with a verify after each, up
 * to the limit; an overprogram pulse where the part has one; then the
 * final check at the VCC levels of the flowchart. Returns false at FAIL. */
bool algorithm(Bench& b, uint32_t start, size_t n, const Algo& o = Algo()) {
    const EpromSpec& s = b.s;
    PinDriver& d = b.d;
    d.vcc(o.vcc_mv ? o.vcc_mv : mid(s.vcc_prog));
    d.wait(2);
    if (s.margin_mode) {
        margin(b, true);
    }
    if (!s.vpp_on_oe) {
        d.vpp(mid(s.vpp));
        d.wait(2);
    }
    const uint64_t w = o.width_us ? o.width_us : nominal_pw(s);
    const int limit = s.max_pulses == kNoPulseLimit ? 25 : s.max_pulses;
    bool ok = true;
    for (size_t i = 0; i < n; i++) {
        const uint32_t a = start + (uint32_t)i;
        int x = 0;
        bool good = false;
        for (;;) {
            pulse(b, a, DATA[i], w);
            x++;
            good = verify(b) == DATA[i];
            if (good || x == limit) {
                break;
            }
        }
        if (!good && s.overprogram_at_limit) {
            /* 2764 p.7 Figure 3: X = 15, overprogram, verify. */
            uint64_t opw = o.limit_opw_us;
            if (!opw) {
                opw = s.overprogram_factor ? (uint64_t)s.overprogram_factor * limit * w : 60000;
            }
            pulse(b, a, DATA[i], opw);
            good = verify(b) == DATA[i];
        } else if (good && o.overprogram && (s.overprogram_factor || s.topw_max_us)) {
            pulse(b, a, DATA[i], s.overprogram_factor ? (uint64_t)s.overprogram_factor * x * w : 4000ull * x);
        }
        if (!good) {
            ok = false;
            break;
        }
    }
    if (s.margin_mode) {
        margin(b, false);
    }
    if (o.final_check && ok && s.final_vcc1_mv) {
        const uint16_t levels[2] = {s.final_vcc1_mv, s.final_vcc2_mv};
        for (uint16_t vcc : levels) {
            if (!vcc) {
                continue;
            }
            d.vcc(vcc);
            if (!s.vpp_on_oe) {
                /* VCC = VPP (AMD, Macronix, Intel, and the M27C256B read
                 * row). */
                d.vpp(s.vpp_read.contains(vcc) || s.vpp_read_at_vcc ? vcc : 5000);
            }
            d.wait(2);
            for (size_t i = 0; i < n; i++) {
                read_at(b, start + (uint32_t)i);
            }
        }
    }
    d.vcc(5000);
    if (!s.vpp_on_oe) {
        d.vpp(5000);
    }
    d.wait(2);
    return ok;
}

/* The identifier: A9 at VID, A0 low and high. */
void identifier(Bench& b, uint32_t extra_address = 0) {
    PinDriver& d = b.d;
    d.address(extra_address);
    d.a9(12000);
    d.wait(2);
    TEST_ASSERT_EQUAL_HEX8(b.s.manufacturer_id, read_at(b, extra_address));
    TEST_ASSERT_EQUAL_HEX8(b.s.device_id, read_at(b, extra_address | 1));
    d.a9(0);
}

/* ---- Reference and negative tests of every part ----------------------- */

void part_algorithm(const EpromSpec& s) {
    Bench b(s);
    b.c.pulses_needed[0x101] = 3;
    TEST_ASSERT_TRUE(algorithm(b, 0x100, 8));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x100, DATA, 8);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(3, b.c.pulses[0x101], "a verify after each pulse");
}

void part_read(const EpromSpec& s) {
    Bench b(s);
    b.c.mem[0x123] = 0x5A;
    TEST_ASSERT_EQUAL_HEX8(0x5A, read_at(b, 0x123));
    ASSERT_CLEAN(b.c);
}

/* The program inhibit row: /CE at VIH with VPP on. Nothing programs. */
void part_program_inhibit(const EpromSpec& s) {
    Bench b(s);
    PinDriver& d = b.d;
    d.vcc(mid(s.vcc_prog));
    d.wait(2);
    d.oe(false);
    d.address(0x40);
    d.data(0x00);
    d.wait(2);
    d.vpp(mid(s.vpp));
    d.wait(2);
    if (s.kind == PGM_LOW) {
        d.pgm(true);
        d.wait(nominal_pw(s));
        d.pgm(false);
    } else {
        d.wait(nominal_pw(s));
    }
    d.wait(2);
    d.vpp(s.vpp_on_oe ? 0 : 5000);
    d.vcc(5000);
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x40]);
}

/* The algorithm at VCC 5 V: a HARDWARE rule (the shield gives 5 V). */
void part_program_at_5v(const EpromSpec& s, const char* page) {
    Bench b(s);
    Algo o;
    o.vcc_mv = 5000;
    algorithm(b, 0x100, 2, o);
    b.c.finish(b.d.t);
    assert_rule(b.c, "vcc_prog", page);
    TEST_ASSERT_TRUE_MESSAGE(b.c.violations_text(FIRMWARE).empty(), all_text(b.c).c_str());
}

void part_vpp_above_abs(const EpromSpec& s, const char* page) {
    Bench b(s);
    b.d.vpp(s.vpp_abs_max_mv + 500);
    assert_rule(b.c, "vpp_abs", page);
}

void part_no_final_check(const EpromSpec& s, const char* page) {
    Bench b(s);
    Algo o;
    o.final_check = false;
    algorithm(b, 0x100, 2, o);
    b.c.finish(b.d.t);
    assert_rule(b.c, "final_check", page);
}

/* A byte that never programs: FAIL at the pulse limit, and one pulse more
 * breaks max_pulses. */
void part_pulse_limit(const EpromSpec& s, const char* page) {
    Bench b(s);
    b.c.pulses_needed[0x100] = 1000;
    TEST_ASSERT_FALSE(algorithm(b, 0x100, 1));
    b.c.finish(b.d.t);
    TEST_ASSERT_TRUE_MESSAGE(b.c.violations_text(FIRMWARE).empty(), all_text(b.c).c_str());
    b.d.vcc(mid(s.vcc_prog));
    if (!s.vpp_on_oe) {
        b.d.vpp(mid(s.vpp));
    }
    b.d.wait(2);
    pulse(b, 0x100, DATA[0], nominal_pw(s));
    assert_rule(b.c, "max_pulses", page);
}

void part_two_pulses_without_a_verify(const EpromSpec& s, const char* page) {
    Bench b(s);
    b.d.vcc(mid(s.vcc_prog));
    if (!s.vpp_on_oe) {
        b.d.vpp(mid(s.vpp));
    }
    b.d.wait(2);
    b.c.pulses_needed[0x100] = 3;
    pulse(b, 0x100, 0x00, nominal_pw(s));
    pulse(b, 0x100, 0x00, nominal_pw(s));
    assert_rule(b.c, "verify_between", page);
}

}  // namespace

/* ---- The part list ----------------------------------------------------- */

/* X(name, spec, flow page, dc page, abs page) */
#define EPROM27C_PARTS(X)                                                                    \
    X(am27c256, am27c256(), "Memory_Datasheets/18/AM27C256.pdf p.5",                         \
      "Memory_Datasheets/18/AM27C256.pdf p.5", "Memory_Datasheets/18/AM27C256.pdf p.7")      \
    X(am27c128, am27c128(), "Memory_Datasheets/20/AM27C128.pdf p.5",                         \
      "Memory_Datasheets/20/AM27C128.pdf p.5", "Memory_Datasheets/20/AM27C128.pdf p.7")      \
    X(am27c64, am27c64(), "Memory_Datasheets/20/AM27C64.pdf p.5",                            \
      "Memory_Datasheets/20/AM27C64.pdf p.5", "Memory_Datasheets/20/AM27C64.pdf p.7")        \
    X(am27c020, am27c020(), "Memory_Datasheets/24/AM27C020.pdf p.5",                         \
      "Memory_Datasheets/24/AM27C020.pdf p.5", "Memory_Datasheets/24/AM27C020.pdf p.7")      \
    X(am27c080, am27c080(), "Memory_Datasheets/23/AM27C080.pdf p.6",                         \
      "Memory_Datasheets/23/AM27C080.pdf p.6", "Memory_Datasheets/23/AM27C080.pdf p.8")      \
    X(m27c256b, m27c256b(), "Memory_Datasheets/18/M27C256B.pdf p.10",                        \
      "Memory_Datasheets/18/M27C256B.pdf p.15", "Memory_Datasheets/18/M27C256B.pdf p.12")    \
    X(m27c801, m27c801(), "Memory_Datasheets/23/M27C801.pdf p.9",                            \
      "Memory_Datasheets/23/M27C801.pdf p.7", "Memory_Datasheets/23/M27C801.pdf p.3")        \
    X(mx27c1000a, mx27c1000a(), "Memory_Datasheets/26/MX27C1000A.pdf p.4",                   \
      "Memory_Datasheets/26/MX27C1000A.pdf p.7", "Memory_Datasheets/26/MX27C1000A.pdf p.6")  \
    X(mx27c4000a, mx27c4000a(), "Memory_Datasheets/26/MX27C4000A.pdf p.4",                   \
      "Memory_Datasheets/26/MX27C4000A.pdf p.7", "Memory_Datasheets/26/MX27C4000A.pdf p.6")  \
    X(i2764, i2764(), "Memory_Datasheets/21/2764.pdf p.7",                                   \
      "Memory_Datasheets/21/2764.pdf p.4, p.8", "Memory_Datasheets/21/2764.pdf p.2")         \
    X(i27128, i27128(), "Memory_Datasheets/21/27128.pdf p.7",                                \
      "Memory_Datasheets/21/27128.pdf p.4, p.8", "Memory_Datasheets/21/27128.pdf p.2")       \
    X(upd2764, upd2764(), "Memory_Datasheets/21/UPD2764.pdf p.3",                            \
      "Memory_Datasheets/21/UPD2764.pdf p.2", "Memory_Datasheets/21/UPD2764.pdf p.1")

#define EPROM27C_TESTS(name, spec, flow, dc, abs)                                     \
    void test_##name##_algorithm(void) { part_algorithm(spec); }                      \
    void test_##name##_read(void) { part_read(spec); }                                \
    void test_##name##_program_inhibit(void) { part_program_inhibit(spec); }          \
    void test_##name##_program_at_5v_is_a_hardware_limit(void) { part_program_at_5v(spec, dc); } \
    void test_##name##_vpp_above_its_absolute_maximum(void) { part_vpp_above_abs(spec, abs); }   \
    void test_##name##_no_final_check(void) { part_no_final_check(spec, flow); }      \
    void test_##name##_two_pulses_without_a_verify(void) { part_two_pulses_without_a_verify(spec, flow); }
EPROM27C_PARTS(EPROM27C_TESTS)

/* ---- The identifier of each part with codes --------------------------- */

void test_am27c256_identifier(void) {
    Bench b(am27c256());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/20/AM27C128.pdf p.6 note: A13 = X in autoselect. */
void test_am27c128_identifier_with_a13_high(void) {
    Bench b(am27c128());
    identifier(b, 1u << 13);
    ASSERT_CLEAN(b.c);
}

void test_am27c128_identifier_with_a12_high(void) {
    Bench b(am27c128());
    identifier(b, 1u << 12);
    ASSERT_RULE(b.c, "id_lines", "Memory_Datasheets/20/AM27C128.pdf p.5");
}

void test_am27c64_identifier(void) {
    Bench b(am27c64());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_am27c020_identifier(void) {
    Bench b(am27c020());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_am27c080_identifier(void) {
    Bench b(am27c080());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_m27c256b_identifier(void) {
    Bench b(m27c256b());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_m27c256b_identifier_with_vpp_not_at_vcc(void) {
    Bench b(m27c256b());
    b.d.vpp(12750);
    b.d.a9(12000);
    b.d.wait(2);
    read_at(b, 0);
    ASSERT_RULE(b.c, "id_vpp", "Memory_Datasheets/18/M27C256B.pdf p.10");
}

void test_m27c801_identifier(void) {
    Bench b(m27c801());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_mx27c1000a_identifier(void) {
    Bench b(mx27c1000a());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_mx27c4000a_identifier(void) {
    Bench b(mx27c4000a());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_2764_identifier(void) {
    Bench b(i2764());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/21/UPD2764.pdf p.1: no identifier row, inputs 6.5 V absolute maximum. */
void test_upd2764_has_no_identifier(void) {
    Bench b(upd2764());
    b.d.a9(12000);
    b.d.wait(2);
    read_at(b, 0);
    ASSERT_RULE(b.c, "no_id", "Memory_Datasheets/21/UPD2764.pdf p.1");
    ASSERT_RULE(b.c, "a9_abs", "Memory_Datasheets/21/UPD2764.pdf p.1");
}

/* ---- The pulse limits of the parts that give one ---------------------- */

void test_m27c256b_pulse_limit(void) { part_pulse_limit(m27c256b(), "Memory_Datasheets/18/M27C256B.pdf p.10"); }
void test_m27c801_pulse_limit(void) { part_pulse_limit(m27c801(), "Memory_Datasheets/23/M27C801.pdf p.9"); }
void test_mx27c1000a_pulse_limit(void) { part_pulse_limit(mx27c1000a(), "Memory_Datasheets/26/MX27C1000A.pdf p.4"); }
void test_mx27c4000a_pulse_limit(void) { part_pulse_limit(mx27c4000a(), "Memory_Datasheets/26/MX27C4000A.pdf p.4"); }

/* AMD Flashrite gives no pulse limit (Memory_Datasheets/18/AM27C256.pdf p.5): 30 pulses with a
 * verify after each break no rule. */
void test_am27c256_no_pulse_limit_in_the_datasheet(void) {
    Bench b(am27c256());
    b.d.vcc(6250);
    b.d.vpp(12750);
    b.d.wait(2);
    b.c.pulses_needed[0x100] = 30;
    for (int i = 0; i < 30; i++) {
        pulse(b, 0x100, 0x00, 100);
        verify(b);
    }
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x100]);
    TEST_ASSERT_TRUE_MESSAGE(b.c.violations_text(FIRMWARE).empty(), all_text(b.c).c_str());
}

/* ---- The 27256 kind: /CE pulse with /OE at VIH, verify with /CE at VIH -- */

/* Memory_Datasheets/18/AM27C256.pdf p.6: /CE and /OE low with VPP on is a read (VPP X), not a
 * pulse. Nothing programs. */
void test_am27c256_read_with_vpp_on_programs_nothing(void) {
    Bench b(am27c256());
    b.d.vpp(12750);
    b.d.wait(2);
    b.d.address(0x40);
    TEST_ASSERT_EQUAL_HEX8(0xFF, read_at(b, 0x40));
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_EQUAL_UINT32(0, (uint32_t)b.c.pulses.size());
}

/* Memory_Datasheets/18/M27C256B.pdf p.11 Table 2: the read row needs VPP = VCC, the verify row
 * /E at VIH. A verify with /E low is no mode. */
void test_m27c256b_verify_with_e_low(void) {
    Bench b(m27c256b());
    b.d.vcc(6250);
    b.d.vpp(12750);
    b.d.wait(2);
    pulse(b, 0x100, 0x00, 100);
    b.d.release();
    b.d.wait(2);
    b.d.oe(true); /* /G first: /E low with /G high is a pulse */
    b.d.ce(true);
    b.d.wait(1);
    b.d.read();
    ASSERT_ONLY_RULE(b.c, "verify_ce", "Memory_Datasheets/18/M27C256B.pdf p.11");
}

/* Memory_Datasheets/18/M27C256B.pdf p.11 Table 2: the read row is VPP = VCC, also at VCC 6 V
 * (CHECK ALL BYTES). */
void test_m27c256b_read_with_vpp_at_vcc_6v(void) {
    Bench b(m27c256b());
    b.d.vcc(6000);
    b.d.vpp(6000);
    read_at(b, 0x10);
    ASSERT_CLEAN(b.c);
}

void test_m27c256b_read_with_vpp_at_3v(void) {
    Bench b(m27c256b());
    b.d.vpp(3000);
    read_at(b, 0x10);
    ASSERT_ONLY_RULE(b.c, "vpp_level", "Memory_Datasheets/18/M27C256B.pdf p.11");
}

/* Memory_Datasheets/18/M27C256B.pdf p.18 Table 11: tQXGL 2 us from the data inputs to /G low. */
void test_m27c256b_g_low_right_after_the_data(void) {
    Bench b(m27c256b());
    b.d.vcc(6250);
    b.d.vpp(12750);
    b.d.wait(2);
    pulse(b, 0x100, 0x00, 100);
    b.d.release();
    b.d.oe(true);
    ASSERT_ONLY_RULE(b.c, "tQXGL", "Memory_Datasheets/18/M27C256B.pdf p.18");
}

/* Memory_Datasheets/18/M27C256B.pdf p.18 Table 11: tVCHEL 2 us from VCC to /E low. */
void test_m27c256b_pulse_right_after_vcc(void) {
    Bench b(m27c256b());
    b.d.vpp(12750);
    b.d.oe(false);
    b.d.address(0x100);
    b.d.data(0x00);
    b.d.wait(2);
    b.d.vcc(6250);
    b.d.ce(true);
    ASSERT_ONLY_RULE(b.c, "tVCS", "Memory_Datasheets/18/M27C256B.pdf p.18");
}

/* Memory_Datasheets/26/MX27C4000A.pdf p.7: tOES 2 us, /OE high before the /CE pulse. */
void test_mx27c4000a_oe_high_too_late(void) {
    Bench b(mx27c4000a());
    b.d.vcc(6250);
    b.d.vpp(12750);
    b.d.address(0x100);
    b.d.data(0x00);
    b.d.oe(true);
    b.d.wait(2);
    b.d.oe(false);
    b.d.ce(true);
    ASSERT_ONLY_RULE(b.c, "tOES", "Memory_Datasheets/26/MX27C4000A.pdf p.7");
}

/* ---- The overlap pulse of the AMD and Macronix /PGM parts -------------- */

/* Memory_Datasheets/20/AM27C64.pdf p.5: "A TTL low-level program pulse applied to one device's
 * CE# input with VPP = 12.75 V and PGM# LOW" programs. */
void test_am27c64_pulse_on_ce_with_pgm_low(void) {
    Bench b(am27c64());
    PinDriver& d = b.d;
    d.vcc(6250);
    d.vpp(12750);
    d.oe(false);
    d.address(0x100);
    d.data(0x00);
    d.pgm(true);
    d.wait(2);
    d.ce(true);
    d.wait(100);
    d.ce(false);
    d.wait(2);
    d.pgm(false);
    TEST_ASSERT_EQUAL_HEX8(0x00, verify(b));
    TEST_ASSERT_TRUE_MESSAGE(b.c.violations_text(FIRMWARE).empty(), all_text(b.c).c_str());
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x100]);
}

/* Memory_Datasheets/20/AM27C64.pdf p.6: Program OE# X. A pulse with OE# low programs. */
void test_am27c64_pulse_with_oe_low(void) {
    Bench b(am27c64());
    PinDriver& d = b.d;
    d.vcc(6250);
    d.vpp(12750);
    d.address(0x100);
    d.data(0x00);
    d.wait(2);
    d.ce(true);
    d.oe(true);
    d.wait(2);
    d.pgm(true);
    d.wait(100);
    d.pgm(false);
    TEST_ASSERT_TRUE_MESSAGE(b.c.violations_text(FIRMWARE).empty(), all_text(b.c).c_str());
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x100]);
}

/* Memory_Datasheets/26/MX27C1000A.pdf p.7: tCES 2 us before a pulse that begins on /PGM. */
void test_mx27c1000a_pgm_too_soon_after_ce(void) {
    Bench b(mx27c1000a());
    PinDriver& d = b.d;
    d.vcc(6250);
    d.vpp(12750);
    d.oe(false);
    d.address(0x100);
    d.data(0x00);
    d.wait(2);
    d.ce(true);
    d.wait(1);
    d.pgm(true);
    d.wait(10);
    d.pgm(false);
    ASSERT_ONLY_RULE(b.c, "tCES", "Memory_Datasheets/26/MX27C1000A.pdf p.7");
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x100]);
}

/* Memory_Datasheets/21/2764.pdf p.8: /CE low over the whole /PGM pulse. The AMD overlap pulse
 * can end on CE# (test_am27c64_pulse_on_ce_with_pgm_low); the 2764 pulse
 * cannot. */
void test_2764_ce_rises_before_pgm(void) {
    Bench b(i2764());
    PinDriver& d = b.d;
    d.vcc(6000);
    d.vpp(21000);
    d.oe(false);
    d.address(0x100);
    d.data(0x00);
    d.wait(2);
    d.ce(true);
    d.wait(2);
    d.pgm(true);
    d.wait(1000);
    d.ce(false);
    ASSERT_ONLY_RULE(b.c, "tCES", "Memory_Datasheets/21/2764.pdf p.4, p.8");
}

/* Memory_Datasheets/26/MX27C1000A.pdf p.7: tPW 10-50 us. */
void test_mx27c1000a_pulse_of_100us(void) {
    Bench b(mx27c1000a());
    b.d.vcc(6250);
    b.d.vpp(12750);
    b.d.wait(2);
    pulse(b, 0x100, 0x00, 100);
    ASSERT_ONLY_RULE(b.c, "tPW", "Memory_Datasheets/26/MX27C1000A.pdf p.7");
}

/* ---- M27C801 MARGIN MODE (p.9 Figure 8) -------------------------------- */

void test_m27c801_program_without_margin_mode(void) {
    Bench b(m27c801());
    b.d.vcc(6250);
    b.d.wait(2);
    pulse(b, 0x100, 0x00, 50);
    ASSERT_ONLY_RULE(b.c, "margin", "Memory_Datasheets/23/M27C801.pdf p.9");
}

void test_m27c801_margin_mode_not_reset(void) {
    Bench b(m27c801());
    margin(b, true);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "margin_reset", "Memory_Datasheets/23/M27C801.pdf p.9");
}

/* ---- The NMOS 2764 kind: two methods ---------------------------------- */

/* Memory_Datasheets/21/2764.pdf p.4, p.6: the standard method, one 50 ms pulse per byte at VCC
 * 5 V, then a verify. No algorithm rule applies. */
void test_2764_standard_programming(void) {
    Bench b(i2764());
    PinDriver& d = b.d;
    d.vpp(21000);
    d.wait(2);
    for (int i = 0; i < 4; i++) {
        pulse(b, 0x100 + (uint32_t)i, DATA[i], 50000);
    }
    for (int i = 0; i < 4; i++) {
        d.address(0x100 + (uint32_t)i);
        d.wait(2);
        TEST_ASSERT_EQUAL_HEX8(DATA[i], verify(b));
    }
    d.vpp(5000);
    b.c.finish(d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x100, DATA, 4);
}

/* Memory_Datasheets/21/2764.pdf p.4: the standard method verifies at VCC 5 V +- 5 % too. */
void test_2764_standard_verify_at_6v(void) {
    Bench b(i2764());
    b.d.vpp(21000);
    b.d.wait(2);
    pulse(b, 0x100, 0x00, 50000);
    b.d.vcc(6000);
    verify(b);
    ASSERT_ONLY_RULE(b.c, "vcc_verify", "Memory_Datasheets/21/2764.pdf p.4");
}

/* Memory_Datasheets/21/2764.pdf p.4: the standard method needs VCC 5 V +- 5 %. */
void test_2764_standard_pulse_at_6v(void) {
    Bench b(i2764());
    b.d.vcc(6000);
    b.d.vpp(21000);
    b.d.wait(2);
    pulse(b, 0x100, 0x00, 50000);
    ASSERT_ONLY_RULE(b.c, "vcc_prog", "Memory_Datasheets/21/2764.pdf p.4");
}

/* Memory_Datasheets/21/2764.pdf p.7 Figure 3: a byte that needs 16 pulses fails 15 verifies,
 * gets the 60 ms overprogram pulse, and verifies. */
void test_2764_overprogram_after_15_pulses(void) {
    Bench b(i2764());
    b.c.pulses_needed[0x100] = 16;
    TEST_ASSERT_TRUE(algorithm(b, 0x100, 1));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_EQUAL_HEX8(DATA[0], b.c.mem[0x100]);
}

/* Memory_Datasheets/21/2764.pdf p.8: tOPW 3.8-63 ms; after 15 pulses the overprogram pulse is
 * 4 x 15 ms. A 4 ms pulse there breaks tOPW. */
void test_2764_overprogram_of_4ms_after_15_pulses(void) {
    Bench b(i2764());
    b.c.pulses_needed[0x100] = 16;
    Algo o;
    o.limit_opw_us = 4000;
    algorithm(b, 0x100, 1, o);
    ASSERT_RULE(b.c, "tOPW", "Memory_Datasheets/21/2764.pdf p.7");
}

/* Memory_Datasheets/21/2764.pdf p.7 Figure 3: the verify after the overprogram pulse fails:
 * DEVICE FAILED, and no final check follows. */
void test_2764_device_failed_after_the_overprogram_pulse(void) {
    Bench b(i2764());
    b.c.pulses_needed[0x100] = 1000;
    TEST_ASSERT_FALSE(algorithm(b, 0x100, 1));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/21/2764.pdf p.8: tVCS 2 us. */
void test_2764_pulse_right_after_vcc(void) {
    Bench b(i2764());
    PinDriver& d = b.d;
    d.vpp(21000);
    d.oe(false);
    d.address(0x100);
    d.data(0x00);
    d.ce(true);
    d.wait(2);
    d.vcc(6000);
    d.pgm(true);
    ASSERT_ONLY_RULE(b.c, "tVCS", "Memory_Datasheets/21/2764.pdf p.4, p.8");
}

/* Memory_Datasheets/21/2764.pdf p.7 Figure 3: after a verify at X < 15, one 4X ms pulse. */
void test_2764_no_overprogram_pulse(void) {
    Bench b(i2764());
    Algo o;
    o.overprogram = false;
    algorithm(b, 0x100, 2, o);
    b.c.finish(b.d.t);
    ASSERT_RULE(b.c, "overprogram", "Memory_Datasheets/21/2764.pdf p.7");
}

/* Memory_Datasheets/21/UPD2764.pdf p.3: high-speed mode at VCC 6 V; a 1 ms pulse at 5 V is a
 * HARDWARE limit. No VCC sequence note: VPP before VCC breaks no rule. */
void test_upd2764_vpp_before_vcc_has_no_rule_in_the_datasheet(void) {
    Bench b(upd2764());
    b.d.vcc(0);
    b.d.vpp(21000);
    b.d.wait(2);
    b.d.vcc(5000);
    ASSERT_CLEAN(b.c);
}

void test_2764_vpp_before_vcc(void) {
    Bench b(i2764());
    b.d.vcc(0);
    b.d.vpp(21000);
    ASSERT_ONLY_RULE(b.c, "vcc_seq", "Memory_Datasheets/21/2764.pdf p.2");
}

void run_eprom27c_tests(void) {
#define EPROM27C_RUN(name, spec, flow, dc, abs)                      \
    RUN_TEST(test_##name##_algorithm);                               \
    RUN_TEST(test_##name##_read);                                    \
    RUN_TEST(test_##name##_program_inhibit);                         \
    RUN_TEST(test_##name##_program_at_5v_is_a_hardware_limit);       \
    RUN_TEST(test_##name##_vpp_above_its_absolute_maximum);          \
    RUN_TEST(test_##name##_no_final_check);                          \
    RUN_TEST(test_##name##_two_pulses_without_a_verify);
    EPROM27C_PARTS(EPROM27C_RUN)
#undef EPROM27C_RUN
    RUN_TEST(test_am27c256_identifier);
    RUN_TEST(test_am27c128_identifier_with_a13_high);
    RUN_TEST(test_am27c128_identifier_with_a12_high);
    RUN_TEST(test_am27c64_identifier);
    RUN_TEST(test_am27c020_identifier);
    RUN_TEST(test_am27c080_identifier);
    RUN_TEST(test_m27c256b_identifier);
    RUN_TEST(test_m27c256b_identifier_with_vpp_not_at_vcc);
    RUN_TEST(test_m27c801_identifier);
    RUN_TEST(test_mx27c1000a_identifier);
    RUN_TEST(test_mx27c4000a_identifier);
    RUN_TEST(test_2764_identifier);
    RUN_TEST(test_upd2764_has_no_identifier);
    RUN_TEST(test_m27c256b_pulse_limit);
    RUN_TEST(test_m27c801_pulse_limit);
    RUN_TEST(test_mx27c1000a_pulse_limit);
    RUN_TEST(test_mx27c4000a_pulse_limit);
    RUN_TEST(test_am27c256_no_pulse_limit_in_the_datasheet);
    RUN_TEST(test_am27c256_read_with_vpp_on_programs_nothing);
    RUN_TEST(test_m27c256b_verify_with_e_low);
    RUN_TEST(test_m27c256b_read_with_vpp_at_vcc_6v);
    RUN_TEST(test_m27c256b_read_with_vpp_at_3v);
    RUN_TEST(test_m27c256b_g_low_right_after_the_data);
    RUN_TEST(test_m27c256b_pulse_right_after_vcc);
    RUN_TEST(test_mx27c4000a_oe_high_too_late);
    RUN_TEST(test_am27c64_pulse_on_ce_with_pgm_low);
    RUN_TEST(test_am27c64_pulse_with_oe_low);
    RUN_TEST(test_mx27c1000a_pgm_too_soon_after_ce);
    RUN_TEST(test_mx27c1000a_pulse_of_100us);
    RUN_TEST(test_m27c801_program_without_margin_mode);
    RUN_TEST(test_m27c801_margin_mode_not_reset);
    RUN_TEST(test_2764_standard_programming);
    RUN_TEST(test_2764_standard_verify_at_6v);
    RUN_TEST(test_2764_standard_pulse_at_6v);
    RUN_TEST(test_2764_ce_rises_before_pgm);
    RUN_TEST(test_2764_overprogram_after_15_pulses);
    RUN_TEST(test_2764_overprogram_of_4ms_after_15_pulses);
    RUN_TEST(test_2764_device_failed_after_the_overprogram_pulse);
    RUN_TEST(test_2764_pulse_right_after_vcc);
    RUN_TEST(test_2764_no_overprogram_pulse);
    RUN_TEST(test_upd2764_vpp_before_vcc_has_no_rule_in_the_datasheet);
    RUN_TEST(test_2764_vpp_before_vcc);
}
