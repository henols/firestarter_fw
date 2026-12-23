/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Self-tests of the paged and the electrically erasable 27C parts from
 * Memory_Datasheets/ (folders 19, 22 and 25): Intel 27011, AT27C011,
 * SST27SF256/512/010/020, MX26C1000A and MX26C4000B, with the EPROM model
 * (_shared/ds_models/eprom27.h) and the specs of eprom27_parts.h. The
 * MX26C2000B has a command register: its self-tests are in intel28f.cpp.
 *
 * A reference test does the function as the datasheet shows it: no
 * violation, and the documented result. A negative test breaks one rule: the
 * rule fires with its page.
 */

#include <unity.h>

#include <algorithm>

#include "bench27.h"
#include "pinout27.h"
#include "truth27.h"

using namespace ds;
using namespace ds::b27;

namespace {

/* ---- The electrical erase ---------------------------------------------- */

/* The erase of the SST27SF and MX26C parts: VPP and A9 at VPE,
 * the address and data pins X, one pulse of TPWE (on /CE for the 27256 kind
 * and the G/VPP part, on /PGM with /CE low for the /PGM parts), A9 and VPP
 * back; then the erase verify from the first location, which stops at the
 * first byte that is not FFh. The MX26C erase verify has VPP at the program
 * level (Memory_Datasheets/25/MX26C1000A.pdf p.4, p.6; Memory_Datasheets/25/MX26C4000B.pdf
 * p.7). */
struct Er {
    uint64_t width_us = 0;        /* 0: TPWE min */
    uint64_t a9_setup_us = 2;     /* A9 at VPE before the pulse */
    uint64_t hold_us = 2;         /* the end of the pulse to A9 and VPP leaving VPE */
    Level a9 = VPE;
    Level vpp = VPE;              /* the VPP pin in the pulse */
    bool verify = true;
    bool verify_vpp_given = false; /* false: VPP (MX26C) or the read level */
    Level verify_vpp = LOGIC_HIGH;
    uint64_t verify_delay_us = 0; /* 0: tEVS, else 2 us */
    uint32_t verify_from = 0;
    bool verify_ce_high = false;  /* MX26C4000B p.12: /CE at VIH in the erase verify */
};

/* VPP at its read level: G at VIL (G/VPP part) or 5 V. */
void vpp_to_read(Bench& b) { b.d.vpp(b.s.vpp_on_oe ? LOGIC_LOW : LOGIC_HIGH); }

void erase_pulse(Bench& b, const Er& e = Er()) {
    const EpromSpec& s = b.s;
    PinDriver& d = b.d;
    d.ce(false);
    d.oe(false);
    d.pgm(false);
    d.address(0);
    d.release();
    d.wait(2);
    d.vpp(e.vpp);
    d.wait(2);
    if (s.kind == PGM_LOW) {
        d.ce(true);
        d.wait(2);
    }
    d.a9(e.a9);
    d.wait(e.a9_setup_us);
    const uint64_t w = e.width_us ? e.width_us : s.tpwe_min_us;
    if (s.kind == PGM_LOW) {
        d.pgm(true);
        d.wait(w);
        d.pgm(false);
    } else {
        d.ce(true);
        d.wait(w);
        d.ce(false);
    }
    d.wait(e.hold_us);
    d.a9(LOGIC_LOW);
    if (e.verify_vpp_given) {
        d.vpp(e.verify_vpp);
    } else if (s.erase_verify_with_vpp) {
        d.vpp(VPP);
    } else {
        vpp_to_read(b);
    }
    if (s.kind == PGM_LOW) {
        d.wait(2);
        d.ce(false);
    }
}

/* Returns true when every byte read FFh. */
bool erase_verify(Bench& b, const Er& e = Er()) {
    const EpromSpec& s = b.s;
    PinDriver& d = b.d;
    d.wait(e.verify_delay_us ? e.verify_delay_us : (s.t_evs_us ? s.t_evs_us : 2));
    d.release();
    d.oe(true);
    if (!e.verify_ce_high) {
        d.ce(true);
    }
    bool pass = true;
    for (uint32_t a = e.verify_from; a < s.size; a++) {
        d.address(a);
        d.wait(1);
        if (d.read() != 0xFF) {
            pass = false;
            break;
        }
    }
    d.ce(false);
    d.oe(false);
    vpp_to_read(b);
    d.wait(2);
    return pass;
}

/* One erase pulse and, if e.verify, the erase verify. */
bool erase(Bench& b, const Er& e = Er()) {
    erase_pulse(b, e);
    return e.verify && erase_verify(b, e);
}

void fill(Bench& b, uint8_t v) { std::fill(b.c.mem.begin(), b.c.mem.end(), v); }

bool all_ff(const Bench& b) {
    return std::all_of(b.c.mem.begin(), b.c.mem.end(), [](uint8_t v) { return v == 0xFF; });
}

/* ---- The page register (27011, AT27C011) ------------------------------- */

/* The page-select write (Memory_Datasheets/19/27011.pdf p.7 Table 1, p.8 Table 2): pin 1
 * (VPP/RST) at VIH, the page number on D2..D0, a /PGM pulse with /CE low and
 * /OE at VIH. */
void page_select(Bench& b, uint8_t page, bool drive = true) {
    PinDriver& d = b.d;
    d.vpp(LOGIC_HIGH);
    d.oe(false);
    if (drive) {
        d.data(page);
    } else {
        d.release();
    }
    d.wait(2);
    d.ce(true);
    d.wait(2);
    d.pgm(true);
    d.wait(2);
    d.pgm(false);
    d.wait(2);
    d.ce(false);
    d.wait(2);
}

void paged_program_in_page(const EpromSpec& s) {
    Bench b(s);
    page_select(b, 3);
    TEST_ASSERT_EQUAL_UINT32(3, b.c.page);
    TEST_ASSERT_TRUE(algorithm(b, 0x100, 8));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 3 * 0x4000 + 0x100, DATA, 8);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.c.mem[0x100], "page 0 is not programmed");
}

void paged_read_in_page(const EpromSpec& s) {
    Bench b(s);
    b.c.mem[7 * 0x4000 + 0x10] = 0x77;
    b.c.mem[0x10] = 0x11;
    TEST_ASSERT_EQUAL_HEX8(0x11, read_at(b, 0x10)); /* page 0 at power-up */
    page_select(b, 7);
    TEST_ASSERT_EQUAL_HEX8(0x77, read_at(b, 0x10));
    ASSERT_CLEAN(b.c);
}

/* Page Reset row: pin 1 at VIL clears the page latch. */
void paged_reset_with_pin1_low(const EpromSpec& s) {
    Bench b(s);
    page_select(b, 5);
    TEST_ASSERT_EQUAL_UINT32(5, b.c.page);
    b.d.vpp(LOGIC_LOW);
    TEST_ASSERT_EQUAL_UINT32(0, b.c.page);
    ASSERT_CLEAN(b.c);
}

/* VCC below VCLR (VCC off) clears the page latch. */
void paged_reset_with_vcc_off(const EpromSpec& s) {
    Bench b(s);
    page_select(b, 5);
    b.d.vcc(LOGIC_LOW);
    TEST_ASSERT_EQUAL_UINT32(0, b.c.page);
    ASSERT_CLEAN(b.c);
}

/* Page DIN is D2..D0: the other data bits select nothing. */
void paged_select_uses_d2_d0(const EpromSpec& s) {
    Bench b(s);
    page_select(b, 0xF9);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.page);
    ASSERT_CLEAN(b.c);
}

void paged_select_with_data_not_driven(const EpromSpec& s, const char* page) {
    Bench b(s);
    page_select(b, 0, false);
    assert_rule(b.c, "page_data", page);
}

/* "OE must be high during write cycle": /OE low ends the write in no mode. */
void paged_select_ended_by_oe(const EpromSpec& s, const char* page) {
    Bench b(s);
    PinDriver& d = b.d;
    d.oe(false);
    d.data(2);
    d.wait(2);
    d.ce(true);
    d.wait(2);
    d.pgm(true);
    d.wait(2);
    d.oe(true);
    assert_rule(b.c, "mode", page);
    TEST_ASSERT_EQUAL_UINT32(0, b.c.page);
}

/* ---- SST27SF: one pulse per byte, then the compare ---------------------- */

void sst_algorithm(const EpromSpec& s) {
    Bench b(s);
    TEST_ASSERT_TRUE(algorithm(b, 0x100, 8));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x100, DATA, 8);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.pulses[0x101]);
}

void sst_program_on(Bench& b) {
    if (!b.s.vpp_on_oe) {
        b.d.vpp(VPP);
    }
    b.d.wait(2);
}

/* "a single pulse": a second pulse on a byte breaks the algorithm. */
void sst_second_pulse(const EpromSpec& s, const char* page) {
    Bench b(s);
    sst_program_on(b);
    pulse(b, 0x100, 0x00, 25);
    pulse(b, 0x100, 0x00, 25);
    assert_rule(b.c, "max_pulses", page);
}

/* The 50 us pulse of the database rows: TPW is 20-30 us. */
void sst_pulse_of_50us(const EpromSpec& s, const char* page) {
    Bench b(s);
    sst_program_on(b);
    pulse(b, 0x100, 0x00, 50);
    assert_rule(b.c, "tPW", page);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x100]);
}

void sst_erase(const EpromSpec& s) {
    Bench b(s);
    fill(b, 0x00);
    TEST_ASSERT_TRUE(erase(b));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_TRUE(all_ff(b));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.erases);
}

void sst_erase_without_a_verify(const EpromSpec& s, const char* page) {
    Bench b(s);
    Er e;
    e.verify = false;
    erase(b, e);
    b.c.finish(b.d.t);
    assert_rule(b.c, "erase_verify", page);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.violations.size());
}

void sst_erase_pulse_of_50ms(const EpromSpec& s, const char* page) {
    Bench b(s);
    fill(b, 0x00);
    Er e;
    e.width_us = 50000;
    TEST_ASSERT_FALSE(erase(b, e));
    assert_rule(b.c, "tPWE", page);
}

/* One erase pulse (TEW 100-500 ms); the flowchart has no second one. */
void sst_second_erase_pulse(const EpromSpec& s, const char* page) {
    Bench b(s);
    fill(b, 0x00);
    b.c.erase_pulses_needed = 2;
    TEST_ASSERT_FALSE(erase(b));
    TEST_ASSERT_TRUE(erase(b));
    b.c.finish(b.d.t);
    assert_rule(b.c, "max_erase", page);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.violations.size());
}

void sst_erase_with_a9_late(const EpromSpec& s, const char* page) {
    Bench b(s);
    Er e;
    e.a9_setup_us = 0;
    erase(b, e);
    assert_rule(b.c, "tA9S", page);
}

void sst_erase_with_a9_and_vpp_down_at_once(const EpromSpec& s, const char* page) {
    Bench b(s);
    Er e;
    e.hold_us = 0;
    erase(b, e);
    assert_rule(b.c, "tA9H", page);
    assert_rule(b.c, "tVPH", page);
}

void sst_identifier_with_vpp_at_vss(const EpromSpec& s) {
    Bench b(s);
    b.d.vpp(LOGIC_LOW);
    identifier(b);
    ASSERT_CLEAN(b.c);
}

/* ---- MX26C1000A: the erase (p.6 Figure 3) ------------------------------ */

/* PROGRAM ALL 0, the erase pulses with an erase verify after each, and one
 * more pulse after the verify passed. */
void mx1000_erase(Bench& b) {
    TEST_ASSERT_TRUE(erase(b));
    Er last;
    last.verify = false;
    erase(b, last);
}

}  // namespace

/* ---- The part lists ---------------------------------------------------- */

/* X(name, spec, flow page) */
#define EPROM27E_PARTS(X)                                                               \
    X(i27011, i27011(), "Memory_Datasheets/19/27011.pdf p.10 Figure 4")                 \
    X(at27c011, at27c011(), "Memory_Datasheets/19/AT27C011.pdf p.7")                    \
    X(sst27sf256, sst27sf256(), "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.20") \
    X(sst27sf512, sst27sf512(), "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.21") \
    X(sst27sf010, sst27sf010(), "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.22") \
    X(sst27sf020, sst27sf020(), "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.22") \
    X(mx26c1000a, mx26c1000a(), "Memory_Datasheets/25/MX26C1000A.pdf p.5")              \
    X(mx26c4000b, mx26c4000b(), "Memory_Datasheets/25/MX26C4000B.pdf p.6")

#define EPROM27E_TESTS(name, spec, flow)                                         \
    void test_##name##_read(void) { part_read(spec); }                           \
    void test_##name##_program_inhibit(void) { part_program_inhibit(spec); }     \
    void test_##name##_no_final_check(void) { part_no_final_check(spec, flow); } \
    void test_##name##_identifier(void) {                                        \
        Bench b(spec);                                                           \
        identifier(b);                                                           \
        ASSERT_CLEAN(b.c);                                                       \
    }
EPROM27E_PARTS(EPROM27E_TESTS)

/* The parts with a verify after each pulse. X(name, spec, flow page) */
#define EPROM27E_LOOP_PARTS(X)                                       \
    X(i27011, i27011(), "Memory_Datasheets/19/27011.pdf p.10 Figure 4") \
    X(at27c011, at27c011(), "Memory_Datasheets/19/AT27C011.pdf p.7")   \
    X(mx26c1000a, mx26c1000a(), "Memory_Datasheets/25/MX26C1000A.pdf p.5") \
    X(mx26c4000b, mx26c4000b(), "Memory_Datasheets/25/MX26C4000B.pdf p.6")

#define EPROM27E_LOOP_TESTS(name, spec, flow)                                                         \
    void test_##name##_algorithm(void) { part_algorithm(spec); }                                      \
    void test_##name##_pulse_limit(void) { part_pulse_limit(spec, flow); }                            \
    void test_##name##_two_pulses_without_a_verify(void) { part_two_pulses_without_a_verify(spec, flow); }
EPROM27E_LOOP_PARTS(EPROM27E_LOOP_TESTS)

/* The page register. X(name, spec, page cite) */
#define PAGED_PARTS(X)                                                                \
    X(i27011, i27011(), "Memory_Datasheets/19/27011.pdf p.7 Table 1, p.8 Table 2")    \
    X(at27c011, at27c011(), "Memory_Datasheets/19/AT27C011.pdf p.2")

#define PAGED_TESTS(name, spec, page)                                                                            \
    void test_##name##_program_in_page_3(void) { paged_program_in_page(spec); }                                  \
    void test_##name##_read_in_page_7(void) { paged_read_in_page(spec); }                                        \
    void test_##name##_page_reset_with_pin1_low(void) { paged_reset_with_pin1_low(spec); }                       \
    void test_##name##_page_reset_with_vcc_off(void) { paged_reset_with_vcc_off(spec); }                         \
    void test_##name##_page_select_uses_d2_d0(void) { paged_select_uses_d2_d0(spec); }                           \
    void test_##name##_page_select_with_data_not_driven(void) { paged_select_with_data_not_driven(spec, page); } \
    void test_##name##_page_select_ended_by_oe(void) { paged_select_ended_by_oe(spec, page); }
PAGED_PARTS(PAGED_TESTS)

/* SST27SF. X(name, spec, flow page, erase page) */
#define SST_PARTS(X)                                                                                        \
    X(sst27sf256, sst27sf256(), "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.20",                       \
      "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.2, p.17")                                            \
    X(sst27sf512, sst27sf512(), "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.21",                       \
      "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.2, p.18")                                            \
    X(sst27sf010, sst27sf010(), "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.22",                       \
      "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.2, p.19")                                            \
    X(sst27sf020, sst27sf020(), "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.22",                       \
      "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.2, p.19")

#define SST_AC "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.11"

#define SST_TESTS(name, spec, flow, er)                                                                       \
    void test_##name##_algorithm(void) { sst_algorithm(spec); }                                               \
    void test_##name##_second_pulse(void) { sst_second_pulse(spec, flow); }                                   \
    void test_##name##_pulse_of_50us(void) { sst_pulse_of_50us(spec, SST_AC); }                               \
    void test_##name##_erase(void) { sst_erase(spec); }                                                       \
    void test_##name##_erase_without_a_verify(void) { sst_erase_without_a_verify(spec, er); }                 \
    void test_##name##_erase_pulse_of_50ms(void) { sst_erase_pulse_of_50ms(spec, SST_AC); }                   \
    void test_##name##_second_erase_pulse(void) { sst_second_erase_pulse(spec, er); }                         \
    void test_##name##_erase_with_a9_late(void) { sst_erase_with_a9_late(spec, SST_AC); }                     \
    void test_##name##_erase_with_a9_and_vpp_down_at_once(void) { sst_erase_with_a9_and_vpp_down_at_once(spec, SST_AC); }
SST_PARTS(SST_TESTS)

/* ---- SST27SF: one part each ------------------------------------------- */

/* p.2, p.7: the identifier with VPP at VDD or VSS. The SST27SF512 has VPP on
 * OE#/VPP: its identifier needs it at VIL. */
void test_sst27sf256_identifier_with_vpp_at_vss(void) { sst_identifier_with_vpp_at_vss(sst27sf256()); }
void test_sst27sf010_identifier_with_vpp_at_vss(void) { sst_identifier_with_vpp_at_vss(sst27sf010()); }

void test_sst27sf256_identifier_with_vpp_at_vpph(void) {
    Bench b(sst27sf256());
    b.d.vpp(VPP);
    identifier(b);
    ASSERT_RULE(b.c, "id_vpp", "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.2, p.7");
}

/* p.7 Table 5: the SST27SF256 has no verify row. A read with VPP at VPPH is
 * no mode. */
void test_sst27sf256_read_with_vpp_at_vpph(void) {
    Bench b(sst27sf256());
    b.d.vpp(VPP);
    b.d.wait(2);
    read_at(b, 0x100);
    ASSERT_ONLY_RULE(b.c, "no_verify", "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.7");
}

/* p.22: the SST27SF010/020 flowchart reads with VPP still at VPPH. */
void test_sst27sf010_read_with_vpp_at_vpph(void) {
    Bench b(sst27sf010());
    b.d.vpp(VPP);
    b.d.wait(2);
    b.c.mem[0x100] = 0x5A;
    TEST_ASSERT_EQUAL_HEX8(0x5A, read_at(b, 0x100));
    ASSERT_CLEAN(b.c);
}

/* p.11 TVR: /CE low 1 us or more after OE#/VPP left VPPH. */
void test_sst27sf512_read_right_after_vpp(void) {
    Bench b(sst27sf512());
    PinDriver& d = b.d;
    sst_program_on(b);
    pulse(b, 0x100, 0x00, 25);
    d.release();
    d.oe(true); /* G at VIL now: VPP fell before */
    d.vpp(VPP);
    d.wait(2);
    d.vpp(LOGIC_LOW);
    d.ce(true);
    d.wait(1);
    d.read();
    ASSERT_RULE(b.c, "tVR", SST_AC);
}

/* p.11 TVPH: OE#/VPP at VPPH 1 us after CE# rose. */
void test_sst27sf512_vpp_down_with_ce(void) {
    Bench b(sst27sf512());
    PinDriver& d = b.d;
    sst_program_on(b);
    d.oe(false);
    d.address(0x100);
    d.data(0x00);
    d.wait(2);
    d.vpp(VPP);
    d.wait(2);
    d.ce(true);
    d.wait(25);
    d.ce(false);
    d.vpp(LOGIC_LOW);
    ASSERT_RULE(b.c, "tVPH", SST_AC);
}

/* p.11 TVPH: VPP at VPPH 1 us after CE# rose (a separate VPP pin). */
void test_sst27sf256_vpp_down_with_ce(void) {
    Bench b(sst27sf256());
    PinDriver& d = b.d;
    sst_program_on(b);
    d.oe(false);
    d.address(0x100);
    d.data(0x00);
    d.wait(2);
    d.ce(true);
    d.wait(25);
    d.ce(false);
    d.vpp(LOGIC_HIGH);
    ASSERT_RULE(b.c, "tVPH", SST_AC);
}

/* p.11 TCEH: CE# low 1 us after PGM# rose. */
void test_sst27sf010_ce_up_with_pgm(void) {
    Bench b(sst27sf010());
    PinDriver& d = b.d;
    sst_program_on(b);
    d.oe(false);
    d.address(0x100);
    d.data(0x00);
    d.wait(2);
    d.ce(true);
    d.wait(2);
    d.pgm(true);
    d.wait(25);
    d.pgm(false);
    d.ce(false);
    ASSERT_RULE(b.c, "tCEH", SST_AC);
}

/* p.11: the erase pulse is on PGM# with CE# low (TCES before, TCEH after).
 * CE# that rises before PGM# ends the pulse too early. */
void test_sst27sf010_erase_ends_with_ce(void) {
    Bench b(sst27sf010());
    PinDriver& d = b.d;
    fill(b, 0x00);
    d.ce(false);
    d.oe(false);
    d.pgm(false);
    d.address(0);
    d.release();
    d.wait(2);
    d.vpp(VPE);
    d.wait(2);
    d.ce(true);
    d.wait(2);
    d.a9(VPE);
    d.wait(2);
    d.pgm(true);
    d.wait(b.s.tpwe_min_us);
    d.ce(false);
    d.wait(2);
    d.pgm(false);
    d.wait(2);
    d.a9(LOGIC_LOW);
    d.vpp(LOGIC_HIGH);
    ASSERT_RULE(b.c, "tCEH", SST_AC);
}

/* p.7 Table 5: the erase is a PGM# pulse. A CE# pulse with PGM# high (the
 * W27C512 erase) is no erase. */
void test_sst27sf010_erase_on_ce_erases_nothing(void) {
    Bench b(sst27sf010());
    PinDriver& d = b.d;
    fill(b, 0x00);
    d.oe(false);
    d.address(0);
    d.vpp(VPP);
    d.a9(VPE);
    d.wait(2);
    d.ce(true);
    d.wait(100000);
    d.ce(false);
    d.wait(2);
    d.a9(LOGIC_LOW);
    d.vpp(LOGIC_HIGH);
    TEST_ASSERT_EQUAL_UINT32(0, b.c.erase_pulses);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0]);
}

/* p.7 Table 5: the erase row has A9 at VH. A9 at a TTL level is the program
 * row. */
void test_sst27sf010_erase_pins_with_a9_at_a_logic_level(void) {
    Bench b(sst27sf010());
    Er e;
    e.a9 = LOGIC_LOW;
    erase(b, e);
    ASSERT_RULE(b.c, "mode", "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.7");
    TEST_ASSERT_EQUAL_UINT32(0, b.c.erase_pulses);
}

/* p.7 Tables 3-5: Chip-Erase with VPP (OE#/VPP on the SST27SF512) at VPPH,
 * the program voltage, and A9 at VH. */
void sst_erase_with_vpp_at_vpph(const EpromSpec& s) {
    Bench b(s);
    fill(b, 0x00);
    Er e;
    e.vpp = VPP;
    TEST_ASSERT_TRUE(erase(b, e));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_TRUE(all_ff(b));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.erases);
}

void test_sst27sf256_erase_with_vpp_at_vpph(void) { sst_erase_with_vpp_at_vpph(sst27sf256()); }
void test_sst27sf512_erase_with_vpp_at_vpph(void) { sst_erase_with_vpp_at_vpph(sst27sf512()); }
void test_sst27sf010_erase_with_vpp_at_vpph(void) { sst_erase_with_vpp_at_vpph(sst27sf010()); }

/* Memory_Datasheets/19/27011.pdf p.7 Table 1 Page-Reset, note 7: with VPP/RST
 * at VIL the page latch is page 0, and the outputs follow /CE and /OE as in
 * Read, with PGM/WE X. */
void test_27011_read_at_page_reset(void) {
    Bench b(i27011());
    b.c.mem[0x10] = 0x11;
    b.c.mem[5 * 0x4000 + 0x10] = 0x55;
    page_select(b, 5);
    PinDriver& d = b.d;
    d.release();
    d.vpp(LOGIC_LOW);
    d.pgm(true);
    d.address(0x10);
    d.oe(true);
    d.ce(true);
    d.wait(2);
    TEST_ASSERT_EQUAL_HEX8(0x11, d.read());
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/19/AT27C011.pdf p.2 Operating Modes: Page Reset (RST/VPP
 * at VIL) has the outputs at High Z, with /CE and /OE X. */
void test_at27c011_page_reset_outputs_off(void) {
    Bench b(at27c011());
    b.c.mem[0x10] = 0x11;
    PinDriver& d = b.d;
    d.vpp(LOGIC_LOW);
    d.address(0x10);
    d.oe(true);
    d.ce(true);
    d.wait(2);
    TEST_ASSERT_FALSE(b.c.outputs_enabled(d.p));
    TEST_ASSERT_EQUAL_HEX8(0xFF, d.read());
    ASSERT_CLEAN(b.c);
}

/* ---- MX26C1000A ---------------------------------------------------------- */

#define MX1_ER "Memory_Datasheets/25/MX26C1000A.pdf p.2, p.6"
#define MX1_AC "Memory_Datasheets/25/MX26C1000A.pdf p.10"
#define MX1_OB "Memory_Datasheets/25/MX26C1000A.pdf p.2, p.4"

/* p.4 Figure 1: the On-Board algorithm at VCC 5 V. */
void test_mx26c1000a_on_board_algorithm(void) {
    Bench b(mx26c1000a());
    b.c.pulses_needed[0x101] = 3;
    Algo o;
    o.on_board = true;
    TEST_ASSERT_TRUE(algorithm(b, 0x100, 8, o));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x100, DATA, 8);
    TEST_ASSERT_EQUAL_UINT32(3, b.c.pulses[0x101]);
}

void test_mx26c1000a_on_board_overprogram_of_200us(void) {
    Bench b(mx26c1000a());
    PinDriver& d = b.d;
    d.vpp(VPP);
    d.wait(2);
    pulse(b, 0x100, 0x00, 25);
    TEST_ASSERT_EQUAL_HEX8(0x00, verify(b));
    pulse(b, 0x100, 0x00, 200);
    ASSERT_RULE(b.c, "tOPW", MX1_OB);
}

/* p.2: "up to 20 times". FAIL after 20 pulses ends the On-Board flow, so
 * no final check follows. */
void test_mx26c1000a_on_board_pulse_limit(void) {
    Bench b(mx26c1000a());
    b.c.pulses_needed[0x100] = 1000;
    Algo o;
    o.on_board = true;
    TEST_ASSERT_FALSE(algorithm(b, 0x100, 1, o));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_EQUAL_UINT32(20, b.c.pulses[0x100]);
}

void test_mx26c1000a_erase(void) {
    Bench b(mx26c1000a());
    fill(b, 0x00);
    mx1000_erase(b);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_TRUE(all_ff(b));
    TEST_ASSERT_EQUAL_UINT32(2, b.c.erase_pulses);
}

void test_mx26c1000a_erase_with_two_pulses(void) {
    Bench b(mx26c1000a());
    fill(b, 0x00);
    b.c.erase_pulses_needed = 2;
    TEST_ASSERT_FALSE(erase(b));
    mx1000_erase(b);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_TRUE(all_ff(b));
}

void test_mx26c1000a_erase_without_program_all_0(void) {
    Bench b(mx26c1000a());
    fill(b, 0x00);
    b.c.mem[0x1234] = 0x5A;
    mx1000_erase(b);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "preprogram", MX1_ER);
}

void test_mx26c1000a_erase_without_the_last_pulse(void) {
    Bench b(mx26c1000a());
    fill(b, 0x00);
    TEST_ASSERT_TRUE(erase(b));
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "erase_final", MX1_ER);
}

void test_mx26c1000a_erase_without_a_verify(void) {
    Bench b(mx26c1000a());
    fill(b, 0x00);
    Er e;
    e.verify = false;
    erase(b, e);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "erase_verify", MX1_ER);
}

/* p.10 tEVS 0.5 s. */
void test_mx26c1000a_erase_verify_too_soon(void) {
    Bench b(mx26c1000a());
    fill(b, 0x00);
    Er e;
    e.verify_delay_us = 100000;
    TEST_ASSERT_TRUE(erase(b, e));
    Er last;
    last.verify = false;
    erase(b, last);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "tEVS", MX1_AC);
}

/* p.4: the erase verify has VPP at VPP2. */
void test_mx26c1000a_erase_verify_with_vpp_at_vcc(void) {
    Bench b(mx26c1000a());
    fill(b, 0x00);
    Er e;
    e.verify_vpp_given = true;
    TEST_ASSERT_TRUE(erase(b, e));
    Er last;
    last.verify = false;
    erase(b, last);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "erase_verify_mode", MX1_ER);
}

/* p.10 tEW 0.5 s: the firmware erase pulse is 100 ms. */
void test_mx26c1000a_erase_pulse_of_100ms(void) {
    Bench b(mx26c1000a());
    fill(b, 0x00);
    Er e;
    e.width_us = 100000;
    TEST_ASSERT_FALSE(erase(b, e));
    ASSERT_RULE(b.c, "tPWE", MX1_AC);
}

/* p.6: at most 200 erase pulses. */
void test_mx26c1000a_201_erase_pulses(void) {
    Bench b(mx26c1000a());
    fill(b, 0x00);
    b.c.erase_pulses_needed = 1000;
    for (int i = 0; i < 200; i++) {
        erase(b);
    }
    TEST_ASSERT_FALSE(b.c.has("max_erase"));
    erase(b);
    ASSERT_ONLY_RULE(b.c, "max_erase", MX1_ER);
}

void test_mx26c1000a_erase_with_a9_late(void) {
    Bench b(mx26c1000a());
    fill(b, 0x00);
    Er e;
    e.a9_setup_us = 0;
    erase(b, e);
    ASSERT_RULE(b.c, "tA9S", MX1_AC);
}

/* p.4: the erase row has A9 at the erase voltage (VPE). A9 at VPP with the
 * erase pins is no mode. */
/* p.4 MODE SELECT TABLE Erase: A9 and VPP at VPP; p.2: "A9 = VPP = 12.75V".
 * The erase with the levels of the table, then the one more pulse. */
void test_mx26c1000a_erase_with_a9_and_vpp_at_vpp(void) {
    Bench b(mx26c1000a());
    fill(b, 0x00);
    Er e;
    e.a9 = VPP;
    e.vpp = VPP;
    TEST_ASSERT_TRUE(erase(b, e));
    e.verify = false;
    erase(b, e);
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_TRUE(all_ff(b));
    TEST_ASSERT_EQUAL_UINT32(2, b.c.erase_pulses);
}

/* p.6: the erase is a /PGM pulse. The /CE pulse of the firmware erase is no
 * erase. */
void test_mx26c1000a_erase_on_ce_erases_nothing(void) {
    Bench b(mx26c1000a());
    PinDriver& d = b.d;
    fill(b, 0x00);
    d.oe(false);
    d.address(0);
    d.vpp(VPP);
    d.a9(VPE);
    d.wait(2);
    d.ce(true);
    d.wait(100000);
    d.ce(false);
    d.wait(2);
    d.a9(LOGIC_LOW);
    d.vpp(LOGIC_HIGH);
    TEST_ASSERT_EQUAL_UINT32(0, b.c.erase_pulses);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0]);
}

/* ---- MX26C4000B: the erase (p.7) ----------------------------------------- */

#define MX4_ER "Memory_Datasheets/25/MX26C4000B.pdf p.3, p.7"
#define MX4_EAC "Memory_Datasheets/25/MX26C4000B.pdf p.12"

void test_mx26c4000b_erase(void) {
    Bench b(mx26c4000b());
    fill(b, 0x00);
    TEST_ASSERT_TRUE(erase(b));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_TRUE(all_ff(b));
}

/* p.12: the erase verify with /CE at VIH (the p.3 text: at VIL). */
void test_mx26c4000b_erase_verify_with_ce_high(void) {
    Bench b(mx26c4000b());
    Er e;
    e.verify_ce_high = true;
    TEST_ASSERT_TRUE(erase(b, e));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
}

/* p.3: "verification may start at the stored address location". */
void test_mx26c4000b_erase_verify_from_the_failed_byte(void) {
    Bench b(mx26c4000b());
    b.c.mem[0x100] = 0x00;
    b.c.erase_pulses_needed = 2;
    TEST_ASSERT_FALSE(erase(b));
    Er e;
    e.verify_from = 0x100;
    TEST_ASSERT_TRUE(erase(b, e));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
}

void test_mx26c4000b_erase_verify_after_the_failed_byte(void) {
    Bench b(mx26c4000b());
    b.c.mem[0x100] = 0x00;
    b.c.erase_pulses_needed = 2;
    TEST_ASSERT_FALSE(erase(b));
    Er e;
    e.verify_from = 0x101;
    TEST_ASSERT_TRUE(erase(b, e));
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "erase_verify", MX4_ER);
}

void test_mx26c4000b_erase_without_a_verify(void) {
    Bench b(mx26c4000b());
    Er e;
    e.verify = false;
    erase(b, e);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "erase_verify", MX4_ER);
}

/* p.3: at most 10 erase pulses. */
void test_mx26c4000b_11_erase_pulses(void) {
    Bench b(mx26c4000b());
    b.c.mem[0] = 0x00;
    b.c.erase_pulses_needed = 1000;
    for (int i = 0; i < 10; i++) {
        erase(b);
    }
    TEST_ASSERT_FALSE(b.c.has("max_erase"));
    erase(b);
    ASSERT_ONLY_RULE(b.c, "max_erase", MX4_ER);
}

/* p.12 tER 500 ms: the firmware erase pulse is 100 ms. */
void test_mx26c4000b_erase_pulse_of_100ms(void) {
    Bench b(mx26c4000b());
    b.c.mem[0] = 0x00;
    Er e;
    e.width_us = 100000;
    TEST_ASSERT_FALSE(erase(b, e));
    ASSERT_RULE(b.c, "tPWE", MX4_EAC);
}

void test_mx26c4000b_erase_with_a9_late(void) {
    Bench b(mx26c4000b());
    Er e;
    e.a9_setup_us = 0;
    erase(b, e);
    ASSERT_RULE(b.c, "tA9S", MX4_EAC);
}

void test_mx26c4000b_a9_down_with_ce(void) {
    Bench b(mx26c4000b());
    Er e;
    e.hold_us = 0;
    erase(b, e);
    ASSERT_RULE(b.c, "tA9H", MX4_EAC);
}

/* p.7: the erase verify has VPP at 12.5 V (VPP). */
void test_mx26c4000b_erase_verify_with_vpp_at_vcc(void) {
    Bench b(mx26c4000b());
    Er e;
    e.verify_vpp_given = true;
    TEST_ASSERT_TRUE(erase(b, e));
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "erase_verify_mode", MX4_ER);
}

/* p.5: the program verify with /CE at VIH; p.3: at VIL. Both read. */
void test_mx26c4000b_verify_with_ce_low(void) {
    Bench b(mx26c4000b());
    PinDriver& d = b.d;
    d.vpp(VPP);
    d.wait(2);
    pulse(b, 0x100, 0x00, 100);
    d.release();
    d.wait(2);
    d.oe(true);
    d.ce(true);
    d.wait(1);
    TEST_ASSERT_EQUAL_HEX8(0x00, d.read());
    d.ce(false);
    d.oe(false);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.10: TPU-READ and
 * TPU-WRITE 100 us after VCC rises. */
void test_sst27sf256_power_up_times(void) {
    Bench b(sst27sf256());
    b.c.vcc_switched(false, b.d.t);
    b.c.vcc_switched(true, b.d.t);
    read_at(b, 0x0123);
    assert_rule(b.c, "tPUR", "SST27SF256-512-010-020.pdf p.10");
    algorithm(b, 0x0040, 1);
    assert_rule(b.c, "tPUW", "SST27SF256-512-010-020.pdf p.10");
}

/* Memory_Datasheets/19/27011.pdf p.7 Table 1: every row. 100 us pulses (p.10 Figure 4). */
void test_27011_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(i27011(), w);
}

/* Memory_Datasheets/19/AT27C011.pdf p.2 Operating Modes: every row. 100 us pulses (p.7). */
void test_at27c011_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(at27c011(), w);
}

/* Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.7 Table 3: every row. p.11: TPW 20-30 us, TEW 100-500 ms. */
void test_sst27sf256_truth_table(void) {
    t27::Widths w;
    w.program_us = 25;
    w.erase_us = 100000;
    t27::check(sst27sf256(), w);
}

/* Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.7 Table 4: every row. p.11: TPW 20-30 us, TEW 100-500 ms. */
void test_sst27sf512_truth_table(void) {
    t27::Widths w;
    w.program_us = 25;
    w.erase_us = 100000;
    t27::check(sst27sf512(), w);
}

/* Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.7 Table 5: every row. p.11: TPW 20-30 us, TEW 100-500 ms. */
void test_sst27sf010_truth_table(void) {
    t27::Widths w;
    w.program_us = 25;
    w.erase_us = 100000;
    t27::check(sst27sf010(), w);
}

/* Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.7 Table 5: every row. p.11: TPW 20-30 us, TEW 100-500 ms. */
void test_sst27sf020_truth_table(void) {
    t27::Widths w;
    w.program_us = 25;
    w.erase_us = 100000;
    t27::check(sst27sf020(), w);
}

/* Memory_Datasheets/25/MX26C1000A.pdf p.4 MODE SELECT TABLE: every row. p.2: 25 us pulses, p.6: 0.5 s erase pulses. */
void test_mx26c1000a_truth_table(void) {
    t27::Widths w;
    w.program_us = 25;
    w.erase_us = 500000;
    t27::check(mx26c1000a(), w);
}

/* Memory_Datasheets/25/MX26C4000B.pdf p.5 Table 1: every row. p.6: 100 us pulses. */
void test_mx26c4000b_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(mx26c4000b(), w);
}

/* The spec fields that name a pin agree with the DIP pinout of each
 * datasheet (pinout27.h). */
void test_eprom27e_pinouts(void) {
    p27::assert_spec_pins({&i27011(), &at27c011(), &sst27sf256(), &sst27sf512(), &sst27sf010(), &sst27sf020(), &mx26c1000a(), &mx26c4000b()});
}

void run_eprom27e_tests(void) {
#define EPROM27E_RUN(name, spec, flow)       \
    RUN_TEST(test_##name##_read);            \
    RUN_TEST(test_##name##_program_inhibit); \
    RUN_TEST(test_##name##_no_final_check);  \
    RUN_TEST(test_##name##_identifier);
    EPROM27E_PARTS(EPROM27E_RUN)
#define EPROM27E_LOOP_RUN(name, spec, flow)            \
    RUN_TEST(test_##name##_algorithm);                 \
    RUN_TEST(test_##name##_pulse_limit);               \
    RUN_TEST(test_##name##_two_pulses_without_a_verify);
    EPROM27E_LOOP_PARTS(EPROM27E_LOOP_RUN)
#define PAGED_RUN(name, spec, page)                           \
    RUN_TEST(test_##name##_program_in_page_3);                \
    RUN_TEST(test_##name##_read_in_page_7);                   \
    RUN_TEST(test_##name##_page_reset_with_pin1_low);         \
    RUN_TEST(test_##name##_page_reset_with_vcc_off);          \
    RUN_TEST(test_##name##_page_select_uses_d2_d0);           \
    RUN_TEST(test_##name##_page_select_with_data_not_driven); \
    RUN_TEST(test_##name##_page_select_ended_by_oe);
    PAGED_PARTS(PAGED_RUN)
#define SST_RUN(name, spec, flow, er)                              \
    RUN_TEST(test_##name##_algorithm);                             \
    RUN_TEST(test_##name##_second_pulse);                          \
    RUN_TEST(test_##name##_pulse_of_50us);                         \
    RUN_TEST(test_##name##_erase);                                 \
    RUN_TEST(test_##name##_erase_without_a_verify);                \
    RUN_TEST(test_##name##_erase_pulse_of_50ms);                   \
    RUN_TEST(test_##name##_second_erase_pulse);                    \
    RUN_TEST(test_##name##_erase_with_a9_late);                    \
    RUN_TEST(test_##name##_erase_with_a9_and_vpp_down_at_once);
    SST_PARTS(SST_RUN)
    RUN_TEST(test_sst27sf256_identifier_with_vpp_at_vss);
    RUN_TEST(test_sst27sf010_identifier_with_vpp_at_vss);
    RUN_TEST(test_sst27sf256_identifier_with_vpp_at_vpph);
    RUN_TEST(test_sst27sf256_read_with_vpp_at_vpph);
    RUN_TEST(test_sst27sf010_read_with_vpp_at_vpph);
    RUN_TEST(test_sst27sf512_read_right_after_vpp);
    RUN_TEST(test_sst27sf512_vpp_down_with_ce);
    RUN_TEST(test_sst27sf256_vpp_down_with_ce);
    RUN_TEST(test_sst27sf010_ce_up_with_pgm);
    RUN_TEST(test_sst27sf010_erase_ends_with_ce);
    RUN_TEST(test_sst27sf010_erase_on_ce_erases_nothing);
    RUN_TEST(test_sst27sf010_erase_pins_with_a9_at_a_logic_level);
    RUN_TEST(test_mx26c1000a_on_board_algorithm);
    RUN_TEST(test_mx26c1000a_on_board_overprogram_of_200us);
    RUN_TEST(test_mx26c1000a_on_board_pulse_limit);
    RUN_TEST(test_mx26c1000a_erase);
    RUN_TEST(test_mx26c1000a_erase_with_two_pulses);
    RUN_TEST(test_mx26c1000a_erase_without_program_all_0);
    RUN_TEST(test_mx26c1000a_erase_without_the_last_pulse);
    RUN_TEST(test_mx26c1000a_erase_without_a_verify);
    RUN_TEST(test_mx26c1000a_erase_verify_too_soon);
    RUN_TEST(test_mx26c1000a_erase_verify_with_vpp_at_vcc);
    RUN_TEST(test_mx26c1000a_erase_pulse_of_100ms);
    RUN_TEST(test_mx26c1000a_201_erase_pulses);
    RUN_TEST(test_mx26c1000a_erase_with_a9_late);
    RUN_TEST(test_mx26c1000a_erase_with_a9_and_vpp_at_vpp);
    RUN_TEST(test_sst27sf256_erase_with_vpp_at_vpph);
    RUN_TEST(test_sst27sf512_erase_with_vpp_at_vpph);
    RUN_TEST(test_sst27sf010_erase_with_vpp_at_vpph);
    RUN_TEST(test_27011_read_at_page_reset);
    RUN_TEST(test_at27c011_page_reset_outputs_off);
    RUN_TEST(test_mx26c1000a_erase_on_ce_erases_nothing);
    RUN_TEST(test_mx26c4000b_erase);
    RUN_TEST(test_mx26c4000b_erase_verify_with_ce_high);
    RUN_TEST(test_mx26c4000b_erase_verify_from_the_failed_byte);
    RUN_TEST(test_mx26c4000b_erase_verify_after_the_failed_byte);
    RUN_TEST(test_mx26c4000b_erase_without_a_verify);
    RUN_TEST(test_mx26c4000b_11_erase_pulses);
    RUN_TEST(test_mx26c4000b_erase_pulse_of_100ms);
    RUN_TEST(test_mx26c4000b_erase_with_a9_late);
    RUN_TEST(test_mx26c4000b_a9_down_with_ce);
    RUN_TEST(test_mx26c4000b_erase_verify_with_vpp_at_vcc);
    RUN_TEST(test_mx26c4000b_verify_with_ce_low);
    RUN_TEST(test_sst27sf256_power_up_times);
    RUN_TEST(test_27011_truth_table);
    RUN_TEST(test_at27c011_truth_table);
    RUN_TEST(test_sst27sf256_truth_table);
    RUN_TEST(test_sst27sf512_truth_table);
    RUN_TEST(test_sst27sf010_truth_table);
    RUN_TEST(test_sst27sf020_truth_table);
    RUN_TEST(test_mx26c1000a_truth_table);
    RUN_TEST(test_mx26c4000b_truth_table);
    RUN_TEST(test_eprom27e_pinouts);
}
