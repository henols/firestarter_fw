/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Self-tests of the 27C parts from Memory_Datasheets/ (folders 18, 20, 21,
 * 23, 24, 26 and 47): the EPROM model (_shared/ds_models/eprom27.h) with the
 * specs of eprom27_parts.h.
 *
 * A reference test does the function as the datasheet shows it: no
 * violation, and the documented result. A negative test breaks one rule: the
 * rule fires with its page. The driver below takes every level and time from
 * the spec, so one driver serves every pulse kind.
 */

#include <unity.h>

#include <algorithm>

#include "bench27.h"
#include "pinout27.h"
#include "truth27.h"

using namespace ds;
using namespace ds::b27;


/* ---- The part list ----------------------------------------------------- */

/* X(name, spec, flow page) */
#define EPROM27C_PARTS(X)                                                  \
    X(am27c256, am27c256(), "Memory_Datasheets/18/AM27C256.pdf p.5")       \
    X(am27c128, am27c128(), "Memory_Datasheets/20/AM27C128.pdf p.5")       \
    X(am27c64, am27c64(), "Memory_Datasheets/20/AM27C64.pdf p.5")          \
    X(am27c020, am27c020(), "Memory_Datasheets/24/AM27C020.pdf p.5")       \
    X(am27c010, am27c010(), "Memory_Datasheets/47/AM27C010.pdf p.5")       \
    X(am27h010, am27h010(), "Memory_Datasheets/47/AM27H010.pdf p.6")       \
    X(am27c040, am27c040(), "Memory_Datasheets/47/AM27C040.pdf p.5")       \
    X(am27c080, am27c080(), "Memory_Datasheets/23/AM27C080.pdf p.6")       \
    X(m27c256b, m27c256b(), "Memory_Datasheets/18/M27C256B.pdf p.10")      \
    X(m27c801, m27c801(), "Memory_Datasheets/23/M27C801.pdf p.9")          \
    X(m27c2001, m27c2001(), "Memory_Datasheets/47/M27C2001.pdf p.9")       \
    X(m27c4001, m27c4001(), "Memory_Datasheets/47/M27C4001.pdf p.8")       \
    X(mx27c1000, mx27c1000(), "Memory_Datasheets/47/MX27C1000.pdf p.6") \
    X(mx27c2000, mx27c2000(), "Memory_Datasheets/47/MX27C2000.pdf p.5") \
    X(mx27c4000, mx27c4000(), "Memory_Datasheets/47/MX27C4000.pdf p.5") \
    X(at27c010, at27c010(), "Memory_Datasheets/47/AT27C010.pdf p.7") \
    X(at27c020, at27c020(), "Memory_Datasheets/47/AT27C020.pdf p.9") \
    X(at27c040, at27c040(), "Memory_Datasheets/47/AT27C040.pdf p.8") \
    X(w27c020, w27c020(), "Memory_Datasheets/47/W27C020.pdf p.10") \
    X(tms27c010a, tms27c010a(), "Memory_Datasheets/47/TMS27C010A.pdf p.4") \
    X(tms27c020, tms27c020(), "Memory_Datasheets/47/TMS27C020.pdf p.5") \
    X(tms27c040, tms27c040(), "Memory_Datasheets/47/TMS27C040.pdf p.4") \
    X(nm27c010, nm27c010(), "Memory_Datasheets/47/NM27C010.pdf p.6") \
    X(nm27c040, nm27c040(), "Memory_Datasheets/47/NM27C040.pdf p.6") \
    X(at27c080, at27c080(), "Memory_Datasheets/47/AT27C080.pdf p.8") \
    X(w27c010, w27c010(), "Memory_Datasheets/47/W27C010.pdf p.10") \
    X(w27e040, w27e040(), "Memory_Datasheets/47/W27E040.pdf p.10") \
    X(mx27c8000, mx27c8000(), "Memory_Datasheets/47/MX27C8000.pdf p.4") \
    X(i27c010, i27c010(), "Memory_Datasheets/47/I27C010.pdf p.9") \
    X(i27c020, i27c020(), "Memory_Datasheets/47/I27C020.pdf p.8") \
    X(i27c040, i27c040(), "Memory_Datasheets/47/I27C040.pdf p.8") \
    X(is27c010, is27c010(), "Memory_Datasheets/47/IS27C010.pdf p.10") \
    X(is27hc010, is27hc010(), "Memory_Datasheets/47/IS27HC010.pdf p.10") \
    X(msm27c2000, msm27c2000(), "Memory_Datasheets/47/MSM27C2000.pdf p.7") \
    X(nm27p040, nm27p040(), "Memory_Datasheets/47/NM27P040.pdf p.7") \
    X(tms27c010, tms27c010(), "Memory_Datasheets/47/TMS27C010.pdf p.5") \
    X(hn27c101ag, hn27c101ag(), "Memory_Datasheets/47/HN27C101AG.pdf p.9") \
    X(mx27c2000a, mx27c2000a(), "Memory_Datasheets/47/MX27C2000A.pdf p.4") \
    X(mx27c8000a, mx27c8000a(), "Memory_Datasheets/47/MX27C8000A.pdf p.4") \
    X(mx27c1000a, mx27c1000a(), "Memory_Datasheets/26/MX27C1000A.pdf p.4") \
    X(mx27c4000a, mx27c4000a(), "Memory_Datasheets/26/MX27C4000A.pdf p.4") \
    X(i2764, i2764(), "Memory_Datasheets/21/2764.pdf p.7")                 \
    X(i27128, i27128(), "Memory_Datasheets/21/27128.pdf p.7")              \
    X(upd2764, upd2764(), "Memory_Datasheets/21/UPD2764.pdf p.3")       \
    X(hn482764g, hn482764g(), "Memory_Datasheets/47/HN482764G.pdf p.4")

#define EPROM27C_TESTS(name, spec, flow)                                         \
    void test_##name##_algorithm(void) { part_algorithm(spec); }                 \
    void test_##name##_read(void) { part_read(spec); }                           \
    void test_##name##_program_inhibit(void) { part_program_inhibit(spec); }     \
    void test_##name##_no_final_check(void) { part_no_final_check(spec, flow); } \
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

void test_am27c010_identifier(void) {
    Bench b(am27c010());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_am27h010_identifier(void) {
    Bench b(am27h010());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_am27c040_identifier(void) {
    Bench b(am27c040());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/47/AM27H010.pdf p.7 MODE SELECT TABLE: the read row has VPP at VIH. */
void test_am27h010_read_with_vpp_at_vss(void) {
    Bench b(am27h010());
    b.d.vpp(LOGIC_LOW);
    read_at(b, 0x10);
    ASSERT_ONLY_RULE(b.c, "vpp_level", "Memory_Datasheets/47/AM27H010.pdf p.7");
}

/* Memory_Datasheets/47/AM27C010.pdf p.6 MODE SELECT TABLE: the read row has VPP X. */
void test_am27c010_read_with_vpp_at_vss(void) {
    Bench b(am27c010());
    b.d.vpp(LOGIC_LOW);
    read_at(b, 0x10);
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
    b.d.vpp(VPP);
    b.d.a9(VPE);
    b.d.wait(2);
    read_at(b, 0);
    ASSERT_RULE(b.c, "id_vpp", "Memory_Datasheets/18/M27C256B.pdf p.10");
}

void test_m27c801_identifier(void) {
    Bench b(m27c801());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_m27c2001_identifier(void) {
    Bench b(m27c2001());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_m27c4001_identifier(void) {
    Bench b(m27c4001());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_mx27c1000_identifier(void) {
    Bench b(mx27c1000());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_at27c010_identifier(void) {
    Bench b(at27c010());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_at27c020_identifier(void) {
    Bench b(at27c020());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_at27c040_identifier(void) {
    Bench b(at27c040());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_w27c020_identifier(void) {
    Bench b(w27c020());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_tms27c010a_identifier(void) {
    Bench b(tms27c010a());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_tms27c020_identifier(void) {
    Bench b(tms27c020());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_tms27c040_identifier(void) {
    Bench b(tms27c040());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_nm27c010_identifier(void) {
    Bench b(nm27c010());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_nm27c040_identifier(void) {
    Bench b(nm27c040());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_at27c080_identifier(void) {
    Bench b(at27c080());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_w27c010_identifier(void) {
    Bench b(w27c010());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_w27e040_identifier(void) {
    Bench b(w27e040());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_mx27c8000_identifier(void) {
    Bench b(mx27c8000());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_i27c010_identifier(void) {
    Bench b(i27c010());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_i27c020_identifier(void) {
    Bench b(i27c020());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_i27c040_identifier(void) {
    Bench b(i27c040());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_is27c010_identifier(void) {
    Bench b(is27c010());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_is27hc010_identifier(void) {
    Bench b(is27hc010());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_msm27c2000_identifier(void) {
    Bench b(msm27c2000());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_nm27p040_identifier(void) {
    Bench b(nm27p040());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_tms27c010_identifier(void) {
    Bench b(tms27c010());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_hn27c101ag_identifier(void) {
    Bench b(hn27c101ag());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_mx27c2000a_identifier(void) {
    Bench b(mx27c2000a());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_mx27c8000a_identifier(void) {
    Bench b(mx27c8000a());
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

/* Memory_Datasheets/21/UPD2764.pdf p.1: no identifier row. */
void test_upd2764_has_no_identifier(void) {
    Bench b(upd2764());
    b.d.a9(VPE);
    b.d.wait(2);
    read_at(b, 0);
    ASSERT_ONLY_RULE(b.c, "no_id", "Memory_Datasheets/21/UPD2764.pdf p.1");
}

/* Memory_Datasheets/47/HN482764G.pdf p.1: no identifier row. */
void test_hn482764g_has_no_identifier(void) {
    Bench b(hn482764g());
    b.d.a9(VPE);
    b.d.wait(2);
    read_at(b, 0);
    ASSERT_ONLY_RULE(b.c, "no_id", "Memory_Datasheets/47/HN482764G.pdf p.1");
}

/* ---- The pulse limits of the parts that give one ---------------------- */

void test_m27c256b_pulse_limit(void) { part_pulse_limit(m27c256b(), "Memory_Datasheets/18/M27C256B.pdf p.10"); }
void test_m27c801_pulse_limit(void) { part_pulse_limit(m27c801(), "Memory_Datasheets/23/M27C801.pdf p.9"); }
void test_m27c2001_pulse_limit(void) { part_pulse_limit(m27c2001(), "Memory_Datasheets/47/M27C2001.pdf p.9"); }
void test_m27c4001_pulse_limit(void) { part_pulse_limit(m27c4001(), "Memory_Datasheets/47/M27C4001.pdf p.8"); }
void test_mx27c1000_pulse_limit(void) { part_pulse_limit(mx27c1000(), "Memory_Datasheets/47/MX27C1000.pdf p.6"); }
void test_at27c010_pulse_limit(void) { part_pulse_limit(at27c010(), "Memory_Datasheets/47/AT27C010.pdf p.7"); }
void test_at27c020_pulse_limit(void) { part_pulse_limit(at27c020(), "Memory_Datasheets/47/AT27C020.pdf p.9"); }
void test_at27c040_pulse_limit(void) { part_pulse_limit(at27c040(), "Memory_Datasheets/47/AT27C040.pdf p.8"); }
void test_w27c020_pulse_limit(void) { part_pulse_limit(w27c020(), "Memory_Datasheets/47/W27C020.pdf p.10"); }
void test_tms27c010a_pulse_limit(void) { part_pulse_limit(tms27c010a(), "Memory_Datasheets/47/TMS27C010A.pdf p.4"); }
void test_tms27c020_pulse_limit(void) { part_pulse_limit(tms27c020(), "Memory_Datasheets/47/TMS27C020.pdf p.5"); }
void test_tms27c040_pulse_limit(void) { part_pulse_limit(tms27c040(), "Memory_Datasheets/47/TMS27C040.pdf p.4"); }
void test_nm27c010_pulse_limit(void) { part_pulse_limit(nm27c010(), "Memory_Datasheets/47/NM27C010.pdf p.6"); }
void test_nm27c040_pulse_limit(void) { part_pulse_limit(nm27c040(), "Memory_Datasheets/47/NM27C040.pdf p.6"); }
void test_at27c080_pulse_limit(void) { part_pulse_limit(at27c080(), "Memory_Datasheets/47/AT27C080.pdf p.8"); }
void test_w27c010_pulse_limit(void) { part_pulse_limit(w27c010(), "Memory_Datasheets/47/W27C010.pdf p.10"); }
void test_w27e040_pulse_limit(void) { part_pulse_limit(w27e040(), "Memory_Datasheets/47/W27E040.pdf p.10"); }
void test_mx27c8000_pulse_limit(void) { part_pulse_limit(mx27c8000(), "Memory_Datasheets/47/MX27C8000.pdf p.4"); }
void test_i27c010_pulse_limit(void) { part_pulse_limit(i27c010(), "Memory_Datasheets/47/I27C010.pdf p.9"); }
void test_i27c020_pulse_limit(void) { part_pulse_limit(i27c020(), "Memory_Datasheets/47/I27C020.pdf p.8"); }
void test_i27c040_pulse_limit(void) { part_pulse_limit(i27c040(), "Memory_Datasheets/47/I27C040.pdf p.8"); }
void test_is27c010_pulse_limit(void) { part_pulse_limit(is27c010(), "Memory_Datasheets/47/IS27C010.pdf p.10"); }
void test_is27hc010_pulse_limit(void) { part_pulse_limit(is27hc010(), "Memory_Datasheets/47/IS27HC010.pdf p.10"); }
void test_msm27c2000_pulse_limit(void) { part_pulse_limit(msm27c2000(), "Memory_Datasheets/47/MSM27C2000.pdf p.7"); }
void test_nm27p040_pulse_limit(void) { part_pulse_limit(nm27p040(), "Memory_Datasheets/47/NM27P040.pdf p.7"); }
void test_tms27c010_pulse_limit(void) { part_pulse_limit(tms27c010(), "Memory_Datasheets/47/TMS27C010.pdf p.5"); }
void test_hn27c101ag_pulse_limit(void) { part_pulse_limit(hn27c101ag(), "Memory_Datasheets/47/HN27C101AG.pdf p.9"); }
void test_mx27c2000a_pulse_limit(void) { part_pulse_limit(mx27c2000a(), "Memory_Datasheets/47/MX27C2000A.pdf p.4"); }
void test_mx27c8000a_pulse_limit(void) { part_pulse_limit(mx27c8000a(), "Memory_Datasheets/47/MX27C8000A.pdf p.4"); }
void test_mx27c1000a_pulse_limit(void) { part_pulse_limit(mx27c1000a(), "Memory_Datasheets/26/MX27C1000A.pdf p.4"); }
void test_mx27c4000a_pulse_limit(void) { part_pulse_limit(mx27c4000a(), "Memory_Datasheets/26/MX27C4000A.pdf p.4"); }

/* AMD Flashrite gives no pulse limit (Memory_Datasheets/18/AM27C256.pdf p.5): 30 pulses with a
 * verify after each break no rule. */
void test_am27c256_no_pulse_limit_in_the_datasheet(void) {
    Bench b(am27c256());
    b.d.vpp(VPP);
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
    b.d.vpp(VPP);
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
    b.d.vpp(VPP);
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

/* Memory_Datasheets/47/M27C4001.pdf p.3 Table 3: the read row needs VPP at VCC or VSS, the
 * verify row /E at VIH. A verify with /E low is no mode. */
void test_m27c4001_verify_with_e_low(void) {
    Bench b(m27c4001());
    b.d.vpp(VPP);
    b.d.wait(2);
    pulse(b, 0x100, 0x00, 100);
    b.d.release();
    b.d.wait(2);
    b.d.oe(true); /* /G first: /E low with /G high is a pulse */
    b.d.ce(true);
    b.d.wait(1);
    b.d.read();
    ASSERT_ONLY_RULE(b.c, "verify_ce", "Memory_Datasheets/47/M27C4001.pdf p.3");
}

/* Memory_Datasheets/47/M27C4001.pdf p.3 Table 3: the read row is VPP at VCC or VSS. */
void test_m27c4001_read_with_vpp_at_vss(void) {
    Bench b(m27c4001());
    b.d.vpp(LOGIC_LOW);
    read_at(b, 0x10);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/18/M27C256B.pdf p.11 Table 2: the read row is VPP = VCC. VSS is not in the
 * row. */
void test_m27c256b_read_with_vpp_at_vss(void) {
    Bench b(m27c256b());
    b.d.vpp(LOGIC_LOW);
    read_at(b, 0x10);
    ASSERT_ONLY_RULE(b.c, "vpp_level", "Memory_Datasheets/18/M27C256B.pdf p.11");
}

/* Memory_Datasheets/18/M27C256B.pdf p.18 Table 11: tQXGL 2 us from the data inputs to /G low. */
void test_m27c256b_g_low_right_after_the_data(void) {
    Bench b(m27c256b());
    b.d.vpp(VPP);
    b.d.wait(2);
    pulse(b, 0x100, 0x00, 100);
    b.d.release();
    b.d.oe(true);
    ASSERT_ONLY_RULE(b.c, "tQXGL", "Memory_Datasheets/18/M27C256B.pdf p.18");
}

/* Memory_Datasheets/18/M27C256B.pdf p.18 Table 11: tVCHEL 2 us from VCC to /E low. */
void test_m27c256b_pulse_right_after_vcc(void) {
    Bench b(m27c256b());
    b.d.vpp(VPP);
    b.d.oe(false);
    b.d.address(0x100);
    b.d.data(0x00);
    b.d.wait(2);
    /* VCC off and on again: VCC must not be off while VPP is on (vcc_seq
     * also fires), so tVCS cannot fire alone. */
    b.d.vcc(LOGIC_LOW);
    b.d.vcc(LOGIC_HIGH);
    b.d.ce(true);
    ASSERT_RULE(b.c, "tVCS", "Memory_Datasheets/18/M27C256B.pdf p.18");
}

/* Memory_Datasheets/26/MX27C4000A.pdf p.7: tOES 2 us, /OE high before the /CE pulse. */
void test_mx27c4000a_oe_high_too_late(void) {
    Bench b(mx27c4000a());
    b.d.vpp(VPP);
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
    d.vpp(VPP);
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
    d.vpp(VPP);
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

/* Memory_Datasheets/20/AM27C64.pdf p.6: the Program row has OE# X and the
 * outputs DIN. With OE# low the part does not drive D0..D7 in the pulse. */
void test_am27c64_outputs_off_in_the_pulse_with_oe_low(void) {
    Bench b(am27c64());
    PinDriver& d = b.d;
    d.vpp(VPP);
    d.address(0x100);
    d.data(0x00);
    d.wait(2);
    d.ce(true);
    d.oe(true);
    d.wait(2);
    TEST_ASSERT_TRUE_MESSAGE(b.c.outputs_enabled(d.p), "the Program Verify row: the part drives D0..D7");
    d.pgm(true);
    TEST_ASSERT_FALSE_MESSAGE(b.c.outputs_enabled(d.p), "the Program row: the outputs are DIN");
    d.wait(100);
    d.pgm(false);
    TEST_ASSERT_TRUE_MESSAGE(b.c.violations_text(FIRMWARE).empty(), all_text(b.c).c_str());
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x100]);
}

/* Memory_Datasheets/26/MX27C1000A.pdf p.7: tCES 2 us before a pulse that begins on /PGM. */
void test_mx27c1000a_pgm_too_soon_after_ce(void) {
    Bench b(mx27c1000a());
    PinDriver& d = b.d;
    d.vpp(VPP);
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
    d.vpp(VPP);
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
    b.d.vpp(VPP);
    b.d.wait(2);
    pulse(b, 0x100, 0x00, 100);
    ASSERT_ONLY_RULE(b.c, "tPW", "Memory_Datasheets/26/MX27C1000A.pdf p.7");
}

/* ---- M27C801 MARGIN MODE (p.9 Figure 8) -------------------------------- */

void test_m27c801_program_without_margin_mode(void) {
    Bench b(m27c801());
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
    d.vpp(VPP);
    d.wait(2);
    for (int i = 0; i < 4; i++) {
        pulse(b, 0x100 + (uint32_t)i, DATA[i], 50000);
    }
    for (int i = 0; i < 4; i++) {
        d.address(0x100 + (uint32_t)i);
        d.wait(2);
        TEST_ASSERT_EQUAL_HEX8(DATA[i], verify(b));
    }
    d.vpp(LOGIC_HIGH);
    b.c.finish(d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x100, DATA, 4);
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

/* Memory_Datasheets/21/2764.pdf p.8: tVCS 2 us. VCC comes on before VPP (p.2 note 1). */
void test_2764_pulse_right_after_vcc(void) {
    Bench b(i2764());
    PinDriver& d = b.d;
    d.vcc(LOGIC_LOW);
    d.oe(false);
    d.address(0x100);
    d.data(0x00);
    d.wait(2);
    d.vcc(LOGIC_HIGH);
    d.vpp(VPP);
    d.ce(true);
    d.pgm(true);
    ASSERT_RULE(b.c, "tVCS", "Memory_Datasheets/21/2764.pdf p.4, p.8");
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

/* Memory_Datasheets/21/UPD2764.pdf: no VCC sequence note. VPP before VCC breaks no rule. */
void test_upd2764_vpp_before_vcc_has_no_rule_in_the_datasheet(void) {
    Bench b(upd2764());
    b.d.vcc(LOGIC_LOW);
    b.d.vpp(VPP);
    b.d.wait(2);
    b.d.vcc(LOGIC_HIGH);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/47/HN482764G.pdf p.4: a byte that needs 16 pulses fails 15 verifies
 * (S = 15), gets the 4n ms overprogram pulse, and verifies. */
void test_hn482764g_overprogram_after_15_pulses(void) {
    Bench b(hn482764g());
    b.c.pulses_needed[0x100] = 16;
    TEST_ASSERT_TRUE(algorithm(b, 0x100, 1));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_EQUAL_HEX8(DATA[0], b.c.mem[0x100]);
}

/* Memory_Datasheets/47/HN482764G.pdf p.4: at n = S = 15 the overprogram pulse is
 * 4n = 60 ms. A 4 ms pulse there breaks tOPW. */
void test_hn482764g_overprogram_of_4ms_after_15_pulses(void) {
    Bench b(hn482764g());
    b.c.pulses_needed[0x100] = 16;
    Algo o;
    o.limit_opw_us = 4000;
    algorithm(b, 0x100, 1, o);
    ASSERT_RULE(b.c, "tOPW", "Memory_Datasheets/47/HN482764G.pdf p.4");
}

/* Memory_Datasheets/47/HN482764G.pdf p.4: at n = S = 15 the overprogram pulse is
 * 4n = 60 ms. A 60 ms pulse there programs the byte. */
void test_hn482764g_overprogram_of_60ms_after_15_pulses(void) {
    Bench b(hn482764g());
    b.c.pulses_needed[0x100] = 16;
    Algo o;
    o.limit_opw_us = 60000;
    TEST_ASSERT_TRUE(algorithm(b, 0x100, 1, o));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_EQUAL_HEX8(DATA[0], b.c.mem[0x100]);
}

/* Memory_Datasheets/47/HN482764G.pdf p.4: the verify after the overprogram pulse at
 * n = S fails: FAIL, and no read of all addresses follows. */
void test_hn482764g_device_failed_after_the_overprogram_pulse(void) {
    Bench b(hn482764g());
    b.c.pulses_needed[0x100] = 1000;
    TEST_ASSERT_FALSE(algorithm(b, 0x100, 1));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/47/HN482764G.pdf p.4: after a verify GO at n < S, one 4n ms pulse. */
void test_hn482764g_no_overprogram_pulse(void) {
    Bench b(hn482764g());
    Algo o;
    o.overprogram = false;
    algorithm(b, 0x100, 2, o);
    b.c.finish(b.d.t);
    ASSERT_RULE(b.c, "overprogram", "Memory_Datasheets/47/HN482764G.pdf p.4");
}

/* Memory_Datasheets/47/HN482764G.pdf p.4: tVCS 2 us. */
void test_hn482764g_pulse_right_after_vcc(void) {
    Bench b(hn482764g());
    PinDriver& d = b.d;
    d.vcc(LOGIC_LOW);
    d.oe(false);
    d.address(0x100);
    d.data(0x00);
    d.wait(2);
    d.vcc(LOGIC_HIGH);
    d.vpp(VPP);
    d.ce(true);
    d.pgm(true);
    ASSERT_RULE(b.c, "tVCS", "Memory_Datasheets/47/HN482764G.pdf p.3, p.4");
}

/* Memory_Datasheets/47/HN482764G.pdf p.1: the Program row has OE X. A 1 ms pulse
 * with OE low programs the byte. */
void test_hn482764g_pulse_with_oe_low(void) {
    Bench b(hn482764g());
    PinDriver& d = b.d;
    d.vpp(VPP);
    d.address(0x100);
    d.data(0x00);
    d.wait(2);
    d.ce(true);
    d.oe(true);
    d.wait(2);
    d.pgm(true);
    d.wait(1000);
    d.pgm(false);
    TEST_ASSERT_TRUE_MESSAGE(b.c.violations_text(FIRMWARE).empty(), all_text(b.c).c_str());
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x100]);
}

/* Memory_Datasheets/47/HN482764G.pdf p.3: the standard 50 ms pulse at VCC 5 V. */
void test_hn482764g_standard_programming(void) {
    Bench b(hn482764g());
    PinDriver& d = b.d;
    d.vpp(VPP);
    d.wait(2);
    for (int i = 0; i < 4; i++) {
        pulse(b, 0x100 + (uint32_t)i, DATA[i], 50000);
    }
    for (int i = 0; i < 4; i++) {
        d.address(0x100 + (uint32_t)i);
        d.wait(2);
        TEST_ASSERT_EQUAL_HEX8(DATA[i], verify(b));
    }
    d.vpp(LOGIC_HIGH);
    b.c.finish(d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x100, DATA, 4);
}

/* Memory_Datasheets/47/HN482764G.pdf: no VCC sequence note. VPP before VCC breaks no rule. */
void test_hn482764g_vpp_before_vcc_has_no_rule_in_the_datasheet(void) {
    Bench b(hn482764g());
    b.d.vcc(LOGIC_LOW);
    b.d.vpp(VPP);
    b.d.wait(2);
    b.d.vcc(LOGIC_HIGH);
    ASSERT_CLEAN(b.c);
}

void test_2764_vpp_before_vcc(void) {
    Bench b(i2764());
    b.d.vcc(LOGIC_LOW);
    b.d.vpp(VPP);
    ASSERT_ONLY_RULE(b.c, "vcc_seq", "Memory_Datasheets/21/2764.pdf p.2");
}

/* Memory_Datasheets/18/AM27C256.pdf p.6 MODE SELECT TABLE: every row. p.5: 100 us pulses. */
void test_am27c256_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(am27c256(), w);
}

/* Memory_Datasheets/20/AM27C128.pdf p.6 MODE SELECT TABLE: every row. p.5: 100 us pulses. */
void test_am27c128_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(am27c128(), w);
}

/* Memory_Datasheets/20/AM27C64.pdf p.6 MODE SELECT TABLE: every row. p.5: 100 us pulses. */
void test_am27c64_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(am27c64(), w);
}

/* Memory_Datasheets/24/AM27C020.pdf p.6 MODE SELECT TABLE: every row. p.5: 100 us pulses. */
void test_am27c020_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(am27c020(), w);
}

/* Memory_Datasheets/47/AM27C010.pdf p.6 MODE SELECT TABLE: every row. p.5: 100 us pulses. */
void test_am27c010_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(am27c010(), w);
}

/* Memory_Datasheets/47/AM27H010.pdf p.7 MODE SELECT TABLE: every row. p.6: 100 us pulses. */
void test_am27h010_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(am27h010(), w);
}

/* Memory_Datasheets/47/AM27C040.pdf p.6 MODE SELECT TABLE: every row. p.5: 100 us pulses. */
void test_am27c040_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(am27c040(), w);
}

/* Memory_Datasheets/23/AM27C080.pdf p.7 MODE SELECT TABLE: every row. p.6: 100 us pulses. */
void test_am27c080_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(am27c080(), w);
}

/* Memory_Datasheets/18/M27C256B.pdf p.11 Table 2, Table 3: every row. p.18 Table 11: tELEH 100 us. */
void test_m27c256b_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(m27c256b(), w);
}

/* Memory_Datasheets/23/M27C801.pdf p.3 Table 3, Table 4: every row. p.8 Table 11: tELEH 50 us. */
void test_m27c801_truth_table(void) {
    t27::Widths w;
    w.program_us = 50;
    t27::check(m27c801(), w);
}

/* Memory_Datasheets/47/M27C2001.pdf p.11 Table 2, Table 3: every row. p.17 Table 11: tPLPH 100 us. */
void test_m27c2001_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(m27c2001(), w);
}

/* Memory_Datasheets/47/M27C4001.pdf p.3 Table 3, Table 4: every row. p.6 Table 9: tELEH 100 us. */
void test_m27c4001_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(m27c4001(), w);
}

/* Memory_Datasheets/47/MX27C1000.pdf p.4 MODE SELECT TABLE: every row. p.10: tPW (fast) 95-105 us. */
void test_mx27c1000_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(mx27c1000(), w);
}

void test_mx27c2000_identifier(void) {
    Bench b(mx27c2000());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_at27c010_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(at27c010(), w);
}

void test_at27c020_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(at27c020(), w);
}

void test_at27c040_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(at27c040(), w);
}

/* Memory_Datasheets/47/W27C020.pdf p.2 Erase Mode and Erase Verify Mode, p.11 Smart Erase: VPP
 * and A9 at VPE, /CE low, /OE high, A0 and the other address pins low, data
 * pins high, one /PGM low pulse of 100 ms; then the erase verify of every
 * byte with VPP at VPE, /CE and /OE low, /PGM high. */
bool w020_erase(Bench& b, Level verify_vpp) {
    PinDriver& d = b.d;
    d.ce(false);
    d.oe(false);
    d.pgm(false);
    d.address(0);
    d.data(0xFF);
    d.wait(2);
    d.vpp(VPE);
    d.wait(2); /* TVPS */
    d.ce(true);
    d.a9(VPE);
    d.wait(2); /* TCES, TOES */
    d.pgm(true);
    d.wait(100000); /* TPWE */
    d.pgm(false);
    d.wait(2); /* TAHE */
    d.a9(LOGIC_LOW);
    d.vpp(verify_vpp);
    d.release();
    d.wait(2);
    d.oe(true);
    bool pass = true;
    for (uint32_t a = 0; a < b.s.size; a++) {
        d.address(a);
        d.wait(1);
        if (d.read() != 0xFF) {
            pass = false;
            break;
        }
    }
    d.ce(false);
    d.oe(false);
    d.vpp(LOGIC_HIGH);
    d.wait(2);
    return pass;
}

void test_w27c020_erase(void) {
    Bench b(w27c020());
    std::fill(b.c.mem.begin(), b.c.mem.end(), 0x00);
    TEST_ASSERT_TRUE(w020_erase(b, VPE));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.erases);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x3FFFF]);
}

void test_w27c020_erase_verify_with_vpp_at_vcc(void) {
    Bench b(w27c020());
    std::fill(b.c.mem.begin(), b.c.mem.end(), 0x00);
    w020_erase(b, LOGIC_HIGH);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "erase_verify_mode", "Memory_Datasheets/47/W27C020.pdf p.2");
}

/* W27C020.pdf p.3 Table of Operating Modes: VPP at VPE is the Erase Verify
 * row, after an erase pulse. The pins of that row with no erase before them
 * are in no row: a read needs VPP at VCC. ce_low is the /CE level of the
 * part's Erase Verify row. */
void read_at_vpe_without_erase(Bench& b, bool ce_low) {
    PinDriver& d = b.d;
    std::fill(b.c.mem.begin(), b.c.mem.end(), 0xAA);
    d.ce(false);
    d.oe(false);
    d.pgm(false);
    d.address(0x100);
    d.wait(2);
    d.vpp(VPE);
    d.wait(2);
    d.ce(ce_low);
    d.oe(true);
    d.wait(1);
    TEST_ASSERT_EQUAL_HEX8(0xAA, d.read());
    d.ce(false);
    d.oe(false);
    d.vpp(LOGIC_HIGH);
    d.wait(2);
    b.c.finish(b.d.t);
}

void test_w27c020_read_at_vpe_without_erase(void) {
    Bench b(w27c020());
    read_at_vpe_without_erase(b, true);
    ASSERT_ONLY_RULE(b.c, "vpp_level", "Memory_Datasheets/47/W27C020.pdf p.3");
}

void test_w27c020_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    w.erase_us = 100000;
    t27::check(w27c020(), w);
}

void test_tms27c010a_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(tms27c010a(), w);
}

void test_tms27c020_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(tms27c020(), w);
}

void test_tms27c040_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(tms27c040(), w);
}

void test_nm27c010_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(nm27c010(), w);
}

void test_nm27c040_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(nm27c040(), w);
}

void test_at27c080_truth_table(void) {
    t27::Widths w;
    w.program_us = 50;
    t27::check(at27c080(), w);
}

void test_w27c010_erase(void) {
    Bench b(w27c010());
    std::fill(b.c.mem.begin(), b.c.mem.end(), 0x00);
    TEST_ASSERT_TRUE(w020_erase(b, VPE));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.erases);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1FFFF]);
}

void test_w27c010_erase_verify_with_vpp_at_vcc(void) {
    Bench b(w27c010());
    std::fill(b.c.mem.begin(), b.c.mem.end(), 0x00);
    w020_erase(b, LOGIC_HIGH);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "erase_verify_mode", "W27C010.pdf p.2");
}

void test_w27c010_read_at_vpe_without_erase(void) {
    Bench b(w27c010());
    read_at_vpe_without_erase(b, true);
    ASSERT_ONLY_RULE(b.c, "vpp_level", "Memory_Datasheets/47/W27C010.pdf p.3");
}

void test_w27c010_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    w.erase_us = 100000;
    t27::check(w27c010(), w);
}

/* W27E040.pdf p.2 Erase Mode and Erase Verify Mode, p.11 Smart Erase: VPP
 * and A9 at VPE, /OE high, A0 and the other address pins low, data pins high,
 * one /CE low pulse of 100 ms; then the erase verify of every byte with VPP at
 * VPE, /CE high and /OE low. */
bool w27e040_erase(Bench& b, Level verify_vpp, bool verify_ce_low = false) {
    PinDriver& d = b.d;
    d.ce(false);
    d.oe(false);
    d.address(0);
    d.data(0xFF);
    d.wait(2);
    d.vpp(VPE);
    d.a9(VPE);
    d.wait(2); /* TVPS, TOES */
    d.ce(true);
    d.wait(100000); /* TPWE */
    d.ce(false);
    d.wait(2); /* TAHC */
    d.a9(LOGIC_LOW);
    d.vpp(verify_vpp);
    d.release();
    d.wait(2);
    d.ce(verify_ce_low);
    d.oe(true);
    bool pass = true;
    for (uint32_t a = 0; a < b.s.size; a++) {
        d.address(a);
        d.wait(1);
        if (d.read() != 0xFF) {
            pass = false;
            break;
        }
    }
    d.ce(false);
    d.oe(false);
    d.vpp(LOGIC_HIGH);
    d.wait(2);
    return pass;
}

void test_w27e040_erase(void) {
    Bench b(w27e040());
    std::fill(b.c.mem.begin(), b.c.mem.end(), 0x00);
    TEST_ASSERT_TRUE(w27e040_erase(b, VPE));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.erases);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x7FFFF]);
}

/* /CE and /OE low with VPP at VCC is the Read row, not the Erase Verify row. */
void test_w27e040_erase_verify_with_vpp_at_vcc(void) {
    Bench b(w27e040());
    std::fill(b.c.mem.begin(), b.c.mem.end(), 0x00);
    w27e040_erase(b, LOGIC_HIGH, true);
    b.c.finish(b.d.t);
    ASSERT_ONLY_RULE(b.c, "erase_verify_mode", "W27E040.pdf p.2");
}

void test_w27e040_read_at_vpe_without_erase(void) {
    Bench b(w27e040());
    read_at_vpe_without_erase(b, false);
    ASSERT_ONLY_RULE(b.c, "vpp_level", "Memory_Datasheets/47/W27E040.pdf p.3");
}

void test_w27e040_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    w.erase_us = 100000;
    t27::check(w27e040(), w);
}

void test_mx27c8000_truth_table(void) {
    t27::Widths w;
    w.program_us = 50;
    t27::check(mx27c8000(), w);
}

void test_i27c010_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(i27c010(), w);
}

void test_i27c020_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(i27c020(), w);
}

void test_i27c040_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(i27c040(), w);
}

void test_is27c010_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(is27c010(), w);
}

void test_is27hc010_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(is27hc010(), w);
}

void test_msm27c2000_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(msm27c2000(), w);
}

void test_nm27p040_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(nm27p040(), w);
}

/* The truth table lists the page data latch and page program rows, the page
 * programming method. The model has no page data latch, so the check skips
 * these rows. */
void test_tms27c010_truth_table(void) {
    t27::Widths w;
    w.program_us = 500;
    t27::check(tms27c010(), w, {"Page Data Latch", "Programming Four Byte"});
}

/* The truth table lists the page data latch and page program rows, the page
 * programming method. The model has no page data latch, so the check skips
 * these rows. */
void test_hn27c101ag_truth_table(void) {
    t27::Widths w;
    w.program_us = 200;
    t27::check(hn27c101ag(), w, {"Page data latch", "Page program"});
}

/* Memory_Datasheets/47/HN27C101AG.pdf p.9: after a verify GO at n, one 0.2n ms pulse. */
void test_hn27c101ag_no_overprogram_pulse(void) {
    Bench b(hn27c101ag());
    Algo o;
    o.overprogram = false;
    algorithm(b, 0x100, 2, o);
    b.c.finish(b.d.t);
    ASSERT_RULE(b.c, "overprogram", "Memory_Datasheets/47/HN27C101AG.pdf p.9");
}

void test_mx27c2000a_truth_table(void) {
    t27::Widths w;
    w.program_us = 10;
    t27::check(mx27c2000a(), w);
}

void test_mx27c8000a_truth_table(void) {
    t27::Widths w;
    w.program_us = 50;
    t27::check(mx27c8000a(), w);
}

void test_mx27c2000_pulse_limit(void) { part_pulse_limit(mx27c2000(), "Memory_Datasheets/47/MX27C2000.pdf p.5"); }
void test_mx27c2000_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(mx27c2000(), w);
}

void test_mx27c4000_identifier(void) {
    Bench b(mx27c4000());
    identifier(b);
    ASSERT_CLEAN(b.c);
}

void test_mx27c4000_pulse_limit(void) { part_pulse_limit(mx27c4000(), "Memory_Datasheets/47/MX27C4000.pdf p.5"); }
void test_mx27c4000_truth_table(void) {
    t27::Widths w;
    w.program_us = 100;
    t27::check(mx27c4000(), w);
}

/* Memory_Datasheets/26/MX27C1000A.pdf p.3 MODE SELECT TABLE: every row. p.2: a 10 us pulse. */
void test_mx27c1000a_truth_table(void) {
    t27::Widths w;
    w.program_us = 10;
    t27::check(mx27c1000a(), w);
}

/* Memory_Datasheets/26/MX27C4000A.pdf p.3 MODE SELECT TABLE: every row. p.2: a 10 us pulse. */
void test_mx27c4000a_truth_table(void) {
    t27::Widths w;
    w.program_us = 10;
    t27::check(mx27c4000a(), w);
}

/* Memory_Datasheets/21/2764.pdf p.6 Table 1: every row. p.6: the standard 50 ms
 * pulse (Program). p.8: the inteligent 1 ms pulse. */
void test_2764_truth_table(void) {
    t27::Widths w;
    w.program_us = 1000;
    w.named["Program"] = 50000;
    t27::check(i2764(), w);
}

/* Memory_Datasheets/21/27128.pdf p.5 Table 1: every row. The standard 50 ms
 * pulse (Program), the inteligent 1 ms pulse. */
/* The file has no identifier codes (it ends at p.9): the checker has no code to
 * compare. */
void test_27128_truth_table(void) {
    t27::Widths w;
    w.program_us = 1000;
    w.named["Program"] = 50000;
    t27::check(i27128(), w, {"inteligent Identifier, manufacturer", "inteligent Identifier, device"});
}

/* Memory_Datasheets/21/UPD2764.pdf p.1 Mode Selection: every row. p.2: the 50 ms pulse. */
void test_upd2764_truth_table(void) {
    t27::Widths w;
    w.program_us = 50000;
    t27::check(upd2764(), w);
}

/* Memory_Datasheets/47/HN482764G.pdf p.1 Mode Selection: every row. p.4: the 1 ms
 * high performance pulse. p.3: the standard 50 ms pulse. */
void test_hn482764g_truth_table(void) {
    t27::Widths w;
    w.program_us = 1000;
    t27::check(hn482764g(), w);
}

/* The spec fields that name a pin agree with the DIP pinout of each
 * datasheet (pinout27.h). */
void test_eprom27c_pinouts(void) {
    p27::assert_spec_pins({&am27c256(), &am27c128(), &am27c64(), &am27c020(), &am27c010(), &am27h010(), &am27c040(), &am27c080(), &m27c256b(), &m27c801(), &m27c2001(), &m27c4001(), &mx27c1000(), &mx27c2000(), &mx27c4000(), &at27c010(), &at27c020(), &at27c040(), &w27c020(), &tms27c010a(), &tms27c020(), &tms27c040(), &nm27c010(), &nm27c040(), &at27c080(), &w27c010(), &w27e040(), &mx27c8000(), &i27c010(), &i27c020(), &i27c040(), &is27c010(), &is27hc010(), &msm27c2000(), &nm27p040(), &tms27c010(), &hn27c101ag(), &mx27c2000a(), &mx27c8000a(), &mx27c1000a(), &mx27c4000a(), &i2764(), &i27128(), &upd2764(), &hn482764g()});
}

void run_eprom27c_tests(void) {
#define EPROM27C_RUN(name, spec, flow)       \
    RUN_TEST(test_##name##_algorithm);       \
    RUN_TEST(test_##name##_read);            \
    RUN_TEST(test_##name##_program_inhibit); \
    RUN_TEST(test_##name##_no_final_check);  \
    RUN_TEST(test_##name##_two_pulses_without_a_verify);
    EPROM27C_PARTS(EPROM27C_RUN)
#undef EPROM27C_RUN
    RUN_TEST(test_am27c256_identifier);
    RUN_TEST(test_am27c128_identifier_with_a13_high);
    RUN_TEST(test_am27c128_identifier_with_a12_high);
    RUN_TEST(test_am27c64_identifier);
    RUN_TEST(test_am27c020_identifier);
    RUN_TEST(test_am27c010_identifier);
    RUN_TEST(test_am27h010_identifier);
    RUN_TEST(test_am27c040_identifier);
    RUN_TEST(test_am27h010_read_with_vpp_at_vss);
    RUN_TEST(test_am27c010_read_with_vpp_at_vss);
    RUN_TEST(test_am27c080_identifier);
    RUN_TEST(test_m27c256b_identifier);
    RUN_TEST(test_m27c256b_identifier_with_vpp_not_at_vcc);
    RUN_TEST(test_m27c801_identifier);
    RUN_TEST(test_m27c2001_identifier);
    RUN_TEST(test_m27c4001_identifier);
    RUN_TEST(test_mx27c1000_identifier);
    RUN_TEST(test_at27c010_identifier);
    RUN_TEST(test_at27c020_identifier);
    RUN_TEST(test_at27c040_identifier);
    RUN_TEST(test_w27c020_identifier);
    RUN_TEST(test_tms27c010a_identifier);
    RUN_TEST(test_tms27c020_identifier);
    RUN_TEST(test_tms27c040_identifier);
    RUN_TEST(test_nm27c010_identifier);
    RUN_TEST(test_nm27c040_identifier);
    RUN_TEST(test_at27c080_identifier);
    RUN_TEST(test_w27c010_identifier);
    RUN_TEST(test_w27e040_identifier);
    RUN_TEST(test_mx27c8000_identifier);
    RUN_TEST(test_i27c010_identifier);
    RUN_TEST(test_i27c020_identifier);
    RUN_TEST(test_i27c040_identifier);
    RUN_TEST(test_is27c010_identifier);
    RUN_TEST(test_is27hc010_identifier);
    RUN_TEST(test_msm27c2000_identifier);
    RUN_TEST(test_nm27p040_identifier);
    RUN_TEST(test_tms27c010_identifier);
    RUN_TEST(test_hn27c101ag_identifier);
    RUN_TEST(test_mx27c2000a_identifier);
    RUN_TEST(test_mx27c8000a_identifier);
    RUN_TEST(test_mx27c1000a_identifier);
    RUN_TEST(test_mx27c4000a_identifier);
    RUN_TEST(test_2764_identifier);
    RUN_TEST(test_upd2764_has_no_identifier);
    RUN_TEST(test_hn482764g_has_no_identifier);
    RUN_TEST(test_m27c256b_pulse_limit);
    RUN_TEST(test_m27c801_pulse_limit);
    RUN_TEST(test_m27c2001_pulse_limit);
    RUN_TEST(test_m27c4001_pulse_limit);
    RUN_TEST(test_mx27c1000_pulse_limit);
    RUN_TEST(test_at27c010_pulse_limit);
    RUN_TEST(test_at27c020_pulse_limit);
    RUN_TEST(test_at27c040_pulse_limit);
    RUN_TEST(test_w27c020_pulse_limit);
    RUN_TEST(test_tms27c010a_pulse_limit);
    RUN_TEST(test_tms27c020_pulse_limit);
    RUN_TEST(test_tms27c040_pulse_limit);
    RUN_TEST(test_nm27c010_pulse_limit);
    RUN_TEST(test_nm27c040_pulse_limit);
    RUN_TEST(test_at27c080_pulse_limit);
    RUN_TEST(test_w27c010_pulse_limit);
    RUN_TEST(test_w27e040_pulse_limit);
    RUN_TEST(test_mx27c8000_pulse_limit);
    RUN_TEST(test_i27c010_pulse_limit);
    RUN_TEST(test_i27c020_pulse_limit);
    RUN_TEST(test_i27c040_pulse_limit);
    RUN_TEST(test_is27c010_pulse_limit);
    RUN_TEST(test_is27hc010_pulse_limit);
    RUN_TEST(test_msm27c2000_pulse_limit);
    RUN_TEST(test_nm27p040_pulse_limit);
    RUN_TEST(test_tms27c010_pulse_limit);
    RUN_TEST(test_hn27c101ag_pulse_limit);
    RUN_TEST(test_mx27c2000a_pulse_limit);
    RUN_TEST(test_mx27c8000a_pulse_limit);
    RUN_TEST(test_mx27c1000a_pulse_limit);
    RUN_TEST(test_mx27c4000a_pulse_limit);
    RUN_TEST(test_am27c256_no_pulse_limit_in_the_datasheet);
    RUN_TEST(test_am27c256_read_with_vpp_on_programs_nothing);
    RUN_TEST(test_m27c256b_verify_with_e_low);
    RUN_TEST(test_m27c256b_read_with_vpp_at_vss);
    RUN_TEST(test_m27c4001_verify_with_e_low);
    RUN_TEST(test_m27c4001_read_with_vpp_at_vss);
    RUN_TEST(test_m27c256b_g_low_right_after_the_data);
    RUN_TEST(test_m27c256b_pulse_right_after_vcc);
    RUN_TEST(test_mx27c4000a_oe_high_too_late);
    RUN_TEST(test_am27c64_pulse_on_ce_with_pgm_low);
    RUN_TEST(test_am27c64_pulse_with_oe_low);
    RUN_TEST(test_am27c64_outputs_off_in_the_pulse_with_oe_low);
    RUN_TEST(test_mx27c1000a_pgm_too_soon_after_ce);
    RUN_TEST(test_mx27c1000a_pulse_of_100us);
    RUN_TEST(test_m27c801_program_without_margin_mode);
    RUN_TEST(test_m27c801_margin_mode_not_reset);
    RUN_TEST(test_2764_standard_programming);
    RUN_TEST(test_2764_ce_rises_before_pgm);
    RUN_TEST(test_2764_overprogram_after_15_pulses);
    RUN_TEST(test_2764_overprogram_of_4ms_after_15_pulses);
    RUN_TEST(test_2764_device_failed_after_the_overprogram_pulse);
    RUN_TEST(test_2764_pulse_right_after_vcc);
    RUN_TEST(test_2764_no_overprogram_pulse);
    RUN_TEST(test_upd2764_vpp_before_vcc_has_no_rule_in_the_datasheet);
    RUN_TEST(test_hn482764g_overprogram_after_15_pulses);
    RUN_TEST(test_hn482764g_overprogram_of_4ms_after_15_pulses);
    RUN_TEST(test_hn482764g_overprogram_of_60ms_after_15_pulses);
    RUN_TEST(test_hn482764g_device_failed_after_the_overprogram_pulse);
    RUN_TEST(test_hn482764g_no_overprogram_pulse);
    RUN_TEST(test_hn482764g_pulse_right_after_vcc);
    RUN_TEST(test_hn482764g_pulse_with_oe_low);
    RUN_TEST(test_hn482764g_standard_programming);
    RUN_TEST(test_hn482764g_vpp_before_vcc_has_no_rule_in_the_datasheet);
    RUN_TEST(test_2764_vpp_before_vcc);
    RUN_TEST(test_am27c256_truth_table);
    RUN_TEST(test_am27c128_truth_table);
    RUN_TEST(test_am27c64_truth_table);
    RUN_TEST(test_am27c020_truth_table);
    RUN_TEST(test_am27c010_truth_table);
    RUN_TEST(test_am27h010_truth_table);
    RUN_TEST(test_am27c040_truth_table);
    RUN_TEST(test_am27c080_truth_table);
    RUN_TEST(test_m27c256b_truth_table);
    RUN_TEST(test_m27c801_truth_table);
    RUN_TEST(test_m27c2001_truth_table);
    RUN_TEST(test_m27c4001_truth_table);
    RUN_TEST(test_at27c010_truth_table);
    RUN_TEST(test_at27c020_truth_table);
    RUN_TEST(test_at27c040_truth_table);
    RUN_TEST(test_w27c020_read_at_vpe_without_erase);
    RUN_TEST(test_w27c020_truth_table);
    RUN_TEST(test_w27c020_erase);
    RUN_TEST(test_w27c020_erase_verify_with_vpp_at_vcc);
    RUN_TEST(test_tms27c010a_truth_table);
    RUN_TEST(test_tms27c020_truth_table);
    RUN_TEST(test_tms27c040_truth_table);
    RUN_TEST(test_nm27c010_truth_table);
    RUN_TEST(test_nm27c040_truth_table);
    RUN_TEST(test_at27c080_truth_table);
    RUN_TEST(test_w27c010_read_at_vpe_without_erase);
    RUN_TEST(test_w27c010_truth_table);
    RUN_TEST(test_w27c010_erase);
    RUN_TEST(test_w27c010_erase_verify_with_vpp_at_vcc);
    RUN_TEST(test_w27e040_read_at_vpe_without_erase);
    RUN_TEST(test_w27e040_truth_table);
    RUN_TEST(test_w27e040_erase);
    RUN_TEST(test_w27e040_erase_verify_with_vpp_at_vcc);
    RUN_TEST(test_mx27c8000_truth_table);
    RUN_TEST(test_i27c010_truth_table);
    RUN_TEST(test_i27c020_truth_table);
    RUN_TEST(test_i27c040_truth_table);
    RUN_TEST(test_is27c010_truth_table);
    RUN_TEST(test_is27hc010_truth_table);
    RUN_TEST(test_msm27c2000_truth_table);
    RUN_TEST(test_nm27p040_truth_table);
    RUN_TEST(test_tms27c010_truth_table);
    RUN_TEST(test_hn27c101ag_truth_table);
    RUN_TEST(test_hn27c101ag_no_overprogram_pulse);
    RUN_TEST(test_mx27c2000a_truth_table);
    RUN_TEST(test_mx27c8000a_truth_table);
    RUN_TEST(test_mx27c1000_truth_table);
    RUN_TEST(test_mx27c2000_identifier);
    RUN_TEST(test_mx27c2000_pulse_limit);
    RUN_TEST(test_mx27c2000_truth_table);
    RUN_TEST(test_mx27c4000_identifier);
    RUN_TEST(test_mx27c4000_pulse_limit);
    RUN_TEST(test_mx27c4000_truth_table);
    RUN_TEST(test_mx27c1000a_truth_table);
    RUN_TEST(test_mx27c4000a_truth_table);
    RUN_TEST(test_2764_truth_table);
    RUN_TEST(test_27128_truth_table);
    RUN_TEST(test_upd2764_truth_table);
    RUN_TEST(test_hn482764g_truth_table);
    RUN_TEST(test_eprom27c_pinouts);
}
