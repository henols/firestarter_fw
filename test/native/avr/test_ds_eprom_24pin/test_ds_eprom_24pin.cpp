/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Protocol 0x0B (24-pin EPROM, configure_eprom) against datasheet models
 * (_shared/ds_models/eprom27.h, specs and feature matrix in eprom27_parts.h;
 * the TMS2716 in tms2716.h) of the Intel 2716 and 2732A, and of each 24-pin
 * part of Memory_Datasheets/ folders 27-30 that has a database row. Most are
 * programmed with ONE pulse of about 50 ms per byte. The Am2716B, Am2732B,
 * NMC27C16B and NMC27C32B have a fast algorithm with a pulse limit.
 *
 * Each test runs the real handler through the virtual socket and asserts what
 * the datasheet requires. The rail is the database VPP of the row, because
 * the operator sets the regulator to the value that the host shows. The
 * pulse is the database pulse of the row. The clock checks only minimum times
 * (_shared/ds_socket.h).
 *
 * The TI 2532 row is not here: its pin 18 is A11 and pin 20 is PD/PGM, the
 * shield drives them as /CE and /OE, and the host refuses the row. The model
 * of the part (tms2532()) has self-tests only.
 *
 * A datasheet rule is a hard rule: a test that the firmware fails is a known
 * failure with its GitHub issue, and its assertions stay strict.
 */

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/eprom27_parts.h"
#include "../_shared/ds_models/tms2716.h"

using namespace ds;

/* DIP24_2716 as the host sends it: A0-A10 on bus lines 0-10, VPP (pin 21) on
 * line 11 through JP4, line 13 held high. 2716.pdf p. 2 Table 1: CE/PGM is
 * pin 18, OE pin 20, VPP pin 21. */
static const bus_config_t BUS_2716 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10}, 0xFF, 11, (uint32_t)1 << 13);
/* DIP24_2732: A0-A11 on bus lines 0-11, VPP on /OE (pin 20), line 13 held
 * high. 2732A.pdf p. 4: OE/VPP is pin 20. */
static const bus_config_t BUS_2732 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}, 0xFF, 0xFF, (uint32_t)1 << 13);

/* The database VPP of both parts (chip_database.json "vpp_mv"). */
static const uint16_t DB_VPP = 25000;

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

/* The issues of the known failures, and the rule keys that each tracks. */
/* The 2716-type parts have VPP on pin 21 (socket pin 25). On a Rev 0/1 shield
 * that needs an adapter, and the socket prints a HARDWARE warning and does not
 * run the test. So their known failures are DS_KNOWN_FAILURE_ON(DS_REV2). */
#define I_2716 "#256"   /* 2716: 500 us /CE-low pulses, not one 50 ms CE high pulse */
#define K_2716 "vpp_standby tOES tDH tAH tPW vpp_drop"
#define I_2732A "#257" /* 2732A row: VPP 25 V and 500 us pulses */
#define K_2732A "vpp_abs mode tPW"

/* A write of 4 bytes of pattern() at start, as the host sends it for a row:
 * the database VPP and pulse. VPP_ON_PIN_1 is pin 21 through JP4. */
template <class C>
static uint8_t write_row(C& chip, const bus_config_t& bus, VppRoute vpp_route, uint32_t start, uint16_t vpp_mv,
                         uint32_t pulse_us) {
    attach(&chip, bus, vpp_route, 24);
    firestarter_handle_t h = make_handle(PROTO_EPROM_24PIN, CMD_WRITE, 24, (uint32_t)chip.mem.size(), bus, DB_FLAGS_NONE);
    h.vpp_mv = vpp_mv;
    h.pulse_delay = pulse_us;
    return write_pattern(&h, start, 4);
}

/* The INTEL 2716 and 2732A rows: VPP 25 V and 500 us pulses. */
static uint8_t write(Eprom27& chip, const bus_config_t& bus, VppRoute vpp_route, uint32_t start) {
    return write_row(chip, bus, vpp_route, start, DB_VPP, 500);
}

/* 2716.pdf p.2: one 45-55 ms active-high pulse on CE/PGM per byte. CE/PGM
 * low with VPP on is Program Inhibit. The host sends 500 us (INTEL M2716
 * row). */
void test_2716_write_with_one_50_ms_active_high_pulse(void) {
    DS_KNOWN_FAILURE_ON(DS_REV2, I_2716, "500 us CE-low pulses, 2716 needs one 50 ms CE-high pulse");
    Eprom27 chip(i2716());
    uint8_t rc = write(chip, BUS_2716, VPP_ON_PIN_1, 0x100);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, 0x100, 4);
}

/* Guard (every CI): the same write. Only the tracked rules break, and no
 * high voltage reaches a pin other than VPP. */
void test_2716_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(i2716());
    write(chip, BUS_2716, VPP_ON_PIN_1, 0x100);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_2716, K_2716);
}

/* 2732A.pdf p.4 and p.6: one CE low pulse of 20-55 ms (50 typical) per byte
 * with OE/VPP at 21 V +- 0.5 V. p.2 and p.4 CAUTION: 22 V absolute maximum
 * on OE/VPP. The host sends 500 us and the database VPP is 25 V (INTEL 2732A
 * row). */
void test_2732a_write_with_one_50_ms_pulse(void) {
    DS_KNOWN_FAILURE(I_2732A, "database VPP 25 V and 500 us pulses, 2732A needs 21 V and one 50 ms pulse");
    Eprom27 chip(i2732a());
    uint8_t rc = write(chip, BUS_2732, VPP_ON_OE, 0x200);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, 0x200, 4);
}

/* Guard (every CI): the same write. Only the tracked rules break. */
void test_2732a_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(i2732a());
    write(chip, BUS_2732, VPP_ON_OE, 0x200);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_2732A, K_2732A);
}

/* =================================================================== */
/* Memory_Datasheets/ folders 27-30                                     */
/* =================================================================== */

#define I_DB24 "#270"   /* the row VPP or pulse is not the datasheet value */
#define I_FAST24 "#271" /* 0x0B: no datasheet pulse limit, overprogram or final check */
#define I_TMS2716 "#272" /* HARDWARE: the shield has no -5 V (VBB) and no +12 V (VDD) */
#define I_TDH "#251"    /* tDH: the next latch write 1 us after the pulse */
#define I_VCC "#249"    /* HARDWARE: the shield supplies VCC 5 V only */
#define K_MODE "mode"
#define K_FAST_2716 "vpp_standby tOES tDH tAH tPW vpp_drop verify_between max_pulses"
#define K_FAST_2732 "tPW tDH max_pulses"

/* A row write: the model sees no break of a rule, the firmware reports no
 * error, and the part holds the bytes. */
#define ASSERT_ROW_WRITE(chip, rc, start)    \
    do {                                     \
        DS_ASSERT_NO_VIOLATIONS(chip);       \
        DS_ASSERT_OK(rc);                    \
        assert_holds((chip).mem, (start), 4); \
    } while (0)

/* TI 2516 row (25 V, 500 us). Memory_Datasheets/27/TMS2516.pdf p.2, p.5: one
 * 45-55 ms high pulse on PD/PGM with /CS high, the JEDEC 2716 pins. */
void test_tms2516_write(void) {
    DS_KNOWN_FAILURE_ON(DS_REV2, I_2716, "500 us CE-low pulses, the TMS2516 needs one 50 ms PD/PGM-high pulse");
    Eprom27 chip(tms2516());
    uint8_t rc = write_row(chip, BUS_2716, VPP_ON_PIN_1, 0x100, 25000, 500);
    ASSERT_ROW_WRITE(chip, rc, 0x100);
}

void test_tms2516_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(tms2516());
    write_row(chip, BUS_2716, VPP_ON_PIN_1, 0x100, 25000, 500);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_2716, K_2716);
}

/* AMD AM2716 row (18 V, 500 us). Memory_Datasheets/29/AM2716.pdf p.1, p.4:
 * VPP 25 V +- 1 V. */
void test_am2716_write(void) {
    DS_KNOWN_FAILURE_ON(DS_REV2, I_DB24 " " I_2716, "database VPP 18 V, the AM2716 needs 25 V");
    Eprom27 chip(am2716());
    uint8_t rc = write_row(chip, BUS_2716, VPP_ON_PIN_1, 0x100, 18000, 500);
    ASSERT_ROW_WRITE(chip, rc, 0x100);
}

void test_am2716_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(am2716());
    write_row(chip, BUS_2716, VPP_ON_PIN_1, 0x100, 18000, 500);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_DB24, K_MODE);
}

/* FUJITSU MBM2716 row (12 V, 500 us). Memory_Datasheets/29/MBM2716.pdf p.2,
 * p.5: VPP 25 V +- 1 V. */
void test_mbm2716_write(void) {
    DS_KNOWN_FAILURE_ON(DS_REV2, I_DB24 " " I_2716, "database VPP 12 V, the MBM2716 needs 25 V");
    Eprom27 chip(mbm2716());
    uint8_t rc = write_row(chip, BUS_2716, VPP_ON_PIN_1, 0x100, 12000, 500);
    ASSERT_ROW_WRITE(chip, rc, 0x100);
}

void test_mbm2716_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(mbm2716());
    write_row(chip, BUS_2716, VPP_ON_PIN_1, 0x100, 12000, 500);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_DB24, K_MODE);
}

/* FAIRCHILD and NSC NMC27C16 rows (18 V, 500 us).
 * Memory_Datasheets/29/NMC27C16.pdf p.5, p.7: VPP 25 V +- 1 V. */
void test_nmc27c16_write(void) {
    DS_KNOWN_FAILURE_ON(DS_REV2, I_DB24 " " I_2716, "database VPP 18 V, the NMC27C16 needs 25 V");
    Eprom27 chip(nmc27c16());
    uint8_t rc = write_row(chip, BUS_2716, VPP_ON_PIN_1, 0x100, 18000, 500);
    ASSERT_ROW_WRITE(chip, rc, 0x100);
}

void test_nmc27c16_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(nmc27c16());
    write_row(chip, BUS_2716, VPP_ON_PIN_1, 0x100, 18000, 500);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_DB24, K_MODE);
}

/* FAIRCHILD and NSC NMC27C16B rows (13 V, 500 us).
 * Memory_Datasheets/29/NMC27C16B.pdf p.5-7: 100 us high pulses on CE/PGM,
 * up to 25, at VCC 6.25 V; then a verify of all bytes at 5 V. */
void test_nmc27c16b_write(void) {
    DS_KNOWN_FAILURE_ON(DS_REV2, I_2716 " " I_FAST24 " " I_DB24, "CE-low pulses of 500 us and no pulse limit, the NMC27C16B "
                     "needs 100 us high pulses, at most 25, and a final check");
    Eprom27 chip(nmc27c16b());
    uint8_t rc = write_row(chip, BUS_2716, VPP_ON_PIN_1, 0x100, 13000, 500);
    ASSERT_ROW_WRITE(chip, rc, 0x100);
}

void test_nmc27c16b_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(nmc27c16b());
    write_row(chip, BUS_2716, VPP_ON_PIN_1, 0x100, 13000, 500);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_2716 " " I_FAST24, K_FAST_2716);
}

/* HARDWARE: the program and the verify need VCC 6.0-6.5 V (p.5). */
void test_nmc27c16b_write_at_the_datasheet_vcc(void) {
    Eprom27 chip(nmc27c16b());
    write_row(chip, BUS_2716, VPP_ON_PIN_1, 0x100, 13000, 500);
    DS_WARN_HARDWARE_LIMITS(chip, I_VCC);
}

/* AMD AM2716B row (13 V, 500 us). Memory_Datasheets/29/AM2716B-AM2732B.pdf
 * p.5, p.11-12: 1 ms high pulses on CE/PGM, up to 15, one overprogram pulse
 * per byte (tOPW 1.9-55 ms), a verify of all bytes at 5 V. */
void test_am2716b_write(void) {
    DS_KNOWN_FAILURE_ON(DS_REV2, I_2716 " " I_FAST24 " " I_DB24, "CE-low pulses of 500 us and no pulse limit, the AM2716B "
                     "needs 1 ms high pulses, at most 15, an overprogram pulse and a final check");
    Eprom27 chip(am2716b());
    uint8_t rc = write_row(chip, BUS_2716, VPP_ON_PIN_1, 0x100, 13000, 500);
    ASSERT_ROW_WRITE(chip, rc, 0x100);
}

void test_am2716b_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(am2716b());
    write_row(chip, BUS_2716, VPP_ON_PIN_1, 0x100, 13000, 500);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_2716 " " I_FAST24, K_FAST_2716);
}

/* TI TMS2716 row (18 V, 1000 us). Memory_Datasheets/28/TMS2716.pdf p.1-3: a
 * three-supply part (VBB -5 V on pin 21, VDD +12 V on pin 19). The shield
 * cannot supply the part, so every rule of the model is HARDWARE and the test
 * prints them as a warning (#272). It is not a known failure. The shield
 * cannot program the part, so the test does not check the result of the
 * write: it checks only that no FIRMWARE rule breaks. */
void test_tms2716_write(void) {
    Tms2716 chip;
    write_row(chip, BUS_2716, VPP_ON_PIN_1, 0x100, 18000, 1000);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, chip.count(ds::FIRMWARE), chip.violations_text(ds::FIRMWARE).c_str());
    DS_WARN_HARDWARE_LIMITS(chip, I_TMS2716);
}

/* INTEL 2732 row (shared with the 2732A: 25 V, 500 us).
 * Memory_Datasheets/30/2732.pdf p.6: OE/VPP to 25 V, a /CE low pulse of at
 * most 55 ms. The file gives no minimum pulse width. */
void test_2732_write(void) {
    Eprom27 chip(i2732());
    uint8_t rc = write_row(chip, BUS_2732, VPP_ON_OE, 0x200, 25000, 500);
    ASSERT_ROW_WRITE(chip, rc, 0x200);
}

/* SGS-THOMSON and ST ETC2732 rows (18 V, 1000 us).
 * Memory_Datasheets/30/ETC2732.pdf p.2, p.8: VPP 25 V +- 1 V, tPW 45-55 ms. */
void test_etc2732_write(void) {
    DS_KNOWN_FAILURE(I_DB24, "database VPP 18 V and 1 ms, the ETC2732 needs 25 V and a 50 ms pulse");
    Eprom27 chip(etc2732());
    uint8_t rc = write_row(chip, BUS_2732, VPP_ON_OE, 0x200, 18000, 1000);
    ASSERT_ROW_WRITE(chip, rc, 0x200);
}

void test_etc2732_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(etc2732());
    write_row(chip, BUS_2732, VPP_ON_OE, 0x200, 18000, 1000);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_DB24, K_MODE);
}

/* SGS-THOMSON and ST M2732A rows (21 V, 500 us).
 * Memory_Datasheets/30/M2732A.pdf p.6: tPW 45-55 ms, tDH 2 us. */
void test_m2732a_write(void) {
    DS_KNOWN_FAILURE(I_2732A " " I_TDH, "500 us pulses, the M2732A needs 45-55 ms; tDH 2 us");
    Eprom27 chip(m2732a());
    uint8_t rc = write_row(chip, BUS_2732, VPP_ON_OE, 0x200, 21000, 500);
    ASSERT_ROW_WRITE(chip, rc, 0x200);
}

void test_m2732a_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(m2732a());
    write_row(chip, BUS_2732, VPP_ON_OE, 0x200, 21000, 500);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_2732A " " I_TDH, "tPW tDH");
}

/* FUJITSU MBM2732 row (18 V, 200 us). Memory_Datasheets/30/MBM2732.pdf p.3,
 * p.6: VPP 25 V +- 1 V, tPW 45-55 ms. */
void test_mbm2732_write(void) {
    DS_KNOWN_FAILURE(I_DB24, "database VPP 18 V and 200 us, the MBM2732 needs 25 V and a 50 ms pulse");
    Eprom27 chip(mbm2732());
    uint8_t rc = write_row(chip, BUS_2732, VPP_ON_OE, 0x200, 18000, 200);
    ASSERT_ROW_WRITE(chip, rc, 0x200);
}

void test_mbm2732_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(mbm2732());
    write_row(chip, BUS_2732, VPP_ON_OE, 0x200, 18000, 200);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_DB24, K_MODE);
}

/* TI TMS2732A row (18 V, 1000 us). Memory_Datasheets/30/TMS2732A.pdf p.2,
 * p.5: VPP 21 V +- 0.5 V, tPW 9-11 ms. */
void test_tms2732a_write(void) {
    DS_KNOWN_FAILURE(I_DB24, "database VPP 18 V and 1 ms, the TMS2732A needs 21 V and a 10 ms pulse");
    Eprom27 chip(tms2732a());
    uint8_t rc = write_row(chip, BUS_2732, VPP_ON_OE, 0x200, 18000, 1000);
    ASSERT_ROW_WRITE(chip, rc, 0x200);
}

void test_tms2732a_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(tms2732a());
    write_row(chip, BUS_2732, VPP_ON_OE, 0x200, 18000, 1000);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_DB24, K_MODE);
}

/* NSC NMC27C32B row (12 V, 200 us). Memory_Datasheets/30/NMC27C32B.pdf p.5:
 * VPP 12.5-13.0 V. */
void test_nmc27c32b_nsc_write(void) {
    DS_KNOWN_FAILURE(I_DB24 " " I_FAST24, "database VPP 12 V, the NMC27C32B needs 12.5-13.0 V");
    Eprom27 chip(nmc27c32b());
    uint8_t rc = write_row(chip, BUS_2732, VPP_ON_OE, 0x200, 12000, 200);
    ASSERT_ROW_WRITE(chip, rc, 0x200);
}

void test_nmc27c32b_nsc_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(nmc27c32b());
    write_row(chip, BUS_2732, VPP_ON_OE, 0x200, 12000, 200);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_DB24, K_MODE);
}

/* FAIRCHILD NMC27C32B row (13 V, 200 us). Memory_Datasheets/30/NMC27C32B.pdf
 * p.5-7: 100 us pulses, up to 25, then a verify of all bytes at VCC 5 V. */
void test_nmc27c32b_write(void) {
    DS_KNOWN_FAILURE(I_DB24 " " I_FAST24 " " I_TDH, "200 us pulses and no pulse limit, the NMC27C32B needs 100 us "
                     "pulses, at most 25, and a final check");
    Eprom27 chip(nmc27c32b());
    uint8_t rc = write_row(chip, BUS_2732, VPP_ON_OE, 0x200, 13000, 200);
    ASSERT_ROW_WRITE(chip, rc, 0x200);
}

void test_nmc27c32b_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(nmc27c32b());
    write_row(chip, BUS_2732, VPP_ON_OE, 0x200, 13000, 200);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_DB24 " " I_FAST24 " " I_TDH, K_FAST_2732);
}

/* HARDWARE: the program and the verify need VCC 6.0-6.5 V (p.5). */
void test_nmc27c32b_write_at_the_datasheet_vcc(void) {
    Eprom27 chip(nmc27c32b());
    write_row(chip, BUS_2732, VPP_ON_OE, 0x200, 13000, 200);
    DS_WARN_HARDWARE_LIMITS(chip, I_VCC);
}

/* AMD AM2732B row (13 V, 500 us). Memory_Datasheets/29/AM2716B-AM2732B.pdf
 * p.5, p.11-12: 1 ms /CE low pulses with OE/VPP at VPP, up to 15, one
 * overprogram pulse per byte (tOPW 1.9-55 ms), a verify of all bytes at 5 V. */
void test_am2732b_write(void) {
    DS_KNOWN_FAILURE(I_DB24 " " I_FAST24 " " I_TDH, "500 us pulses and no pulse limit, the AM2732B needs 1 ms "
                     "pulses, at most 15, an overprogram pulse and a final check");
    Eprom27 chip(am2732b());
    uint8_t rc = write_row(chip, BUS_2732, VPP_ON_OE, 0x200, 13000, 500);
    ASSERT_ROW_WRITE(chip, rc, 0x200);
}

void test_am2732b_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(am2732b());
    write_row(chip, BUS_2732, VPP_ON_OE, 0x200, 13000, 500);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_DB24 " " I_FAST24 " " I_TDH, K_FAST_2732);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_2716_write_with_one_50_ms_active_high_pulse);
    RUN_TEST(test_2716_write_breaks_only_tracked_rules);
    RUN_TEST(test_2732a_write_with_one_50_ms_pulse);
    RUN_TEST(test_2732a_write_breaks_only_tracked_rules);
    RUN_TEST(test_tms2516_write);
    RUN_TEST(test_tms2516_write_breaks_only_tracked_rules);
    RUN_TEST(test_am2716_write);
    RUN_TEST(test_am2716_write_breaks_only_tracked_rules);
    RUN_TEST(test_mbm2716_write);
    RUN_TEST(test_mbm2716_write_breaks_only_tracked_rules);
    RUN_TEST(test_nmc27c16_write);
    RUN_TEST(test_nmc27c16_write_breaks_only_tracked_rules);
    RUN_TEST(test_nmc27c16b_write);
    RUN_TEST(test_nmc27c16b_write_breaks_only_tracked_rules);
    RUN_TEST(test_nmc27c16b_write_at_the_datasheet_vcc);
    RUN_TEST(test_am2716b_write);
    RUN_TEST(test_am2716b_write_breaks_only_tracked_rules);
    RUN_TEST(test_tms2716_write);
    RUN_TEST(test_2732_write);
    RUN_TEST(test_etc2732_write);
    RUN_TEST(test_etc2732_write_breaks_only_tracked_rules);
    RUN_TEST(test_m2732a_write);
    RUN_TEST(test_m2732a_write_breaks_only_tracked_rules);
    RUN_TEST(test_mbm2732_write);
    RUN_TEST(test_mbm2732_write_breaks_only_tracked_rules);
    RUN_TEST(test_tms2732a_write);
    RUN_TEST(test_tms2732a_write_breaks_only_tracked_rules);
    RUN_TEST(test_nmc27c32b_nsc_write);
    RUN_TEST(test_nmc27c32b_nsc_write_breaks_only_tracked_rules);
    RUN_TEST(test_nmc27c32b_write);
    RUN_TEST(test_nmc27c32b_write_breaks_only_tracked_rules);
    RUN_TEST(test_nmc27c32b_write_at_the_datasheet_vcc);
    RUN_TEST(test_am2732b_write);
    RUN_TEST(test_am2732b_write_breaks_only_tracked_rules);
    return UNITY_END();
}
