/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Protocols 0x07 (28-pin EPROM) and 0x08 (32-pin EPROM), configure_eprom,
 * against the datasheet models (_shared/ds_models/eprom27.h, specs and
 * feature matrix in eprom27_parts.h) of the ST M27C512 and M27C1001, the
 * Intel 2764A and the Winbond W27C512.
 *
 * Each test runs the real handler through the virtual socket and asserts what
 * the datasheet requires. The rail is the database VPP of the part
 * (firestarter_app chip_database.json), because the operator sets the
 * regulator to the value that the host shows. The clock checks only minimum
 * times (_shared/ds_socket.h).
 *
 * A datasheet rule is a hard rule: a test that the firmware fails is a known
 * failure with its GitHub issue, and its assertions stay strict. The
 * *_at_the_datasheet_vcc tests assert the HARDWARE rules (VCC 6.25 V, 6.0 V
 * and 3.75 V). The shield supplies 5 V, so they fail until a new shield.
 */

#include <Arduino.h>
#include <ArduinoFake.h>
#include <unity.h>

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/eprom27_parts.h"
#include "firestarter.h"
#include "messages.h"

using namespace ds;

/* DIP28_27512: A0-A15 on bus lines 0-15, no /WE, VPP on /OE (pin 22). */
static const bus_config_t BUS_27512 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15});
/* DIP28_2764: A0-A12 on bus lines 0-12, /PGM (pin 27) on line 14, VPP (pin 1)
 * on line 15. */
static const bus_config_t BUS_2764 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, 14, 15);
/* DIP32_27C020: A0-A16 on bus lines 0-16, /PGM (pin 31) on line 22, VPP
 * (pin 1) on line 21. */
static const bus_config_t BUS_27C010 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}, 22, 21);

/* The datasheets allow a high voltage on VPP, and on A9 for the identifier
 * (and the W27C512 erase). */
static const Wiring VPP_ON_OE = {CTRL_VPE_ENABLE, false};
static const Wiring VPP_ON_OE_AND_A9 = {CTRL_VPE_ENABLE, true};
static const Wiring VPP_ON_PIN_1 = {CTRL_VPP_P1_ENABLE, true};

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

static firestarter_handle_t handle_for(uint8_t protocol, uint8_t pins, const EpromSpec& spec, uint8_t cmd,
                                       const bus_config_t& bus, uint16_t vpp_mv, uint32_t pulse_us) {
    set_rail_mv(vpp_mv);
    firestarter_handle_t h = make_handle(protocol, cmd, pins, spec.size, bus);
    h.vpp_mv = vpp_mv;
    h.pulse_delay = pulse_us;
    return h;
}

static uint8_t pattern(uint32_t i) {
    return (uint8_t)(i * 97u + 1u);
}

static uint8_t write_pattern(firestarter_handle_t* h, uint32_t start, uint32_t len) {
    std::vector<uint8_t> data(len);
    for (uint32_t i = 0; i < len; i++) {
        data[i] = pattern(i);
    }
    return run(h, start, data.data(), len);
}

static void assert_written(Eprom27& chip, uint32_t start, uint32_t len) {
    for (uint32_t i = 0; i < len; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), chip.mem[start + i], "the part must hold the written byte");
    }
}

/* The database VPP of each part (chip_database.json "vpp_mv"). The host has
 * no chip-ID voltage for these rows, so the chip-ID command also gets it. */
static const uint16_t DB_VPP_M27C512 = 13000;
static const uint16_t DB_VPP_M27C1001 = 13000;
static const uint16_t DB_VPP_2764A = 12000;
/* The erase voltage of the W27C512 (W27C512.pdf p.4: VPE 14 V). */
static const uint16_t VPE_W27C512 = 14000;

/* The issues of the known failures, and the rule keys that each tracks. */
#define I_MARGIN "#250"   /* M27C512: no SET/RESET MARGIN MODE */
#define K_MARGIN "margin margin_reset"
#define I_HOLD "#251"       /* data hold and VPP recovery after the pulse */
#define K_HOLD "tDH tVR"
#define I_PGM "#252"         /* /PGM parts: pulse on /CE, verify with VPP off */
#define K_PGM "tCES verify_mode"
#define I_CHIPID "#253"   /* chip ID at the write VPP: A9 above VID */
#define K_CHIPID "a9_level"
#define I_IDVPP "#254"     /* M27C1001 identifier with VPP not at VCC */
#define K_IDVPP "id_vpp"
#define I_ERASE "#255"     /* W27C512 erase pins and erase verify */
#define K_ERASE "erase_pins erase_verify"
#define I_VCC "#249"         /* the shield supplies VCC 5 V only */

/* ---- Scenarios. Each runs the real handler once. ------------------------ */

/* M27C512 write of len bytes at 0x1000, one byte (slow) needs n pulses. */
static uint8_t m27c512_write(Eprom27& chip, uint32_t len, uint32_t slow, uint32_t n) {
    if (n) {
        chip.pulses_needed[slow] = n;
    }
    attach(&chip, BUS_27512, VPP_ON_OE);
    firestarter_handle_t h = handle_for(0x07, 28, m27c512(), CMD_WRITE, BUS_27512, DB_VPP_M27C512, 100);
    uint8_t rc = write_pattern(&h, 0x1000, len);
    chip.finish(now_us());
    return rc;
}

static uint8_t chip_id(Eprom27& chip, uint8_t protocol, uint8_t pins, const EpromSpec& spec, const bus_config_t& bus,
                       const Wiring& wiring, uint16_t vpp_mv, uint16_t id) {
    attach(&chip, bus, wiring);
    firestarter_handle_t h = handle_for(protocol, pins, spec, CMD_CHECK_CHIP_ID, bus, vpp_mv, 100);
    h.chip_id = id;
    uint8_t rc = run(&h, 0, nullptr, 0);
    chip.finish(now_us());
    return rc;
}

static uint8_t m27c1001_write(Eprom27& chip, uint32_t len) {
    attach(&chip, BUS_27C010, VPP_ON_PIN_1);
    firestarter_handle_t h = handle_for(0x08, 32, m27c1001(), CMD_WRITE, BUS_27C010, DB_VPP_M27C1001, 100);
    uint8_t rc = write_pattern(&h, 0x1FF00, len);
    chip.finish(now_us());
    return rc;
}

static uint8_t i2764a_write(Eprom27& chip, uint32_t len) {
    chip.pulses_needed[0x0102] = 2;
    attach(&chip, BUS_2764, VPP_ON_PIN_1);
    firestarter_handle_t h = handle_for(0x07, 28, i2764a(), CMD_WRITE, BUS_2764, DB_VPP_2764A, 1000);
    uint8_t rc = write_pattern(&h, 0x0100, len);
    chip.finish(now_us());
    return rc;
}

static uint8_t w27c512_erase(Eprom27& chip) {
    memset(chip.mem.data(), 0x00, chip.mem.size());
    attach(&chip, BUS_27512, VPP_ON_OE_AND_A9);
    firestarter_handle_t h = handle_for(0x07, 28, w27c512(), CMD_ERASE, BUS_27512, VPE_W27C512, 100);
    uint8_t rc = run(&h, 0, nullptr, 0);
    chip.finish(now_us());
    return rc;
}

/* ---- M27C512 (0x07, PRESTO IIB) ----------------------------------------- */

/* M27C512.pdf p.7 Figure 4 (PRESTO IIB): SET MARGIN MODE, then 100 us pulses
 * on E with a verify after each, at most 25, then RESET MARGIN MODE and the
 * final check. p.16 Table 13: the AC programming times. */
void test_m27c512_write_with_presto_iib(void) {
    DS_KNOWN_FAILURE(I_MARGIN " " I_HOLD, "no SET/RESET MARGIN MODE; tDH and tVR not guaranteed");
    Eprom27 chip(m27c512());
    uint8_t rc = m27c512_write(chip, 64, 0, 0);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    assert_written(chip, 0x1000, 64);
}

/* M27C512.pdf p.7 Figure 4: a byte that needs three pulses gets a verify
 * after each and programs. */
void test_m27c512_byte_that_needs_three_pulses_programs(void) {
    DS_KNOWN_FAILURE(I_MARGIN " " I_HOLD, "no SET/RESET MARGIN MODE; tDH and tVR not guaranteed");
    Eprom27 chip(m27c512());
    uint8_t rc = m27c512_write(chip, 16, 0x1003, 3);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    assert_written(chip, 0x1000, 16);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(3, chip.pulses[0x1003], "three pulses for the slow byte");
}

/* Guard (every CI): the same write. Only the tracked rules break, every byte
 * programs, and the slow byte gets exactly three pulses. */
void test_m27c512_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(m27c512());
    uint8_t rc = m27c512_write(chip, 16, 0x1003, 3);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_MARGIN " " I_HOLD, K_MARGIN " " K_HOLD);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    assert_written(chip, 0x1000, 16);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(3, chip.pulses[0x1003], "M27C512.pdf p.7 Figure 4: a verify after each pulse");
}

/* M27C512.pdf p.7 Figure 4: after 25 pulses with no good verify, FAIL. */
void test_m27c512_byte_that_never_programs_fails_after_25_pulses(void) {
    DS_KNOWN_FAILURE(I_MARGIN " " I_HOLD, "no SET/RESET MARGIN MODE; tDH and tVR not guaranteed");
    Eprom27 chip(m27c512());
    uint8_t rc = m27c512_write(chip, 8, 0x1005, 1000);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "M27C512.pdf p.7 Figure 4: FAIL after 25 pulses");
}

/* Guard (every CI): the same failure. Only the tracked rules break, the
 * byte gets exactly 25 pulses, and the failure path switches off the
 * regulator and every route (eprom.cpp report_budget_failure). */
void test_m27c512_failure_after_25_pulses_breaks_only_tracked_rules(void) {
    Eprom27 chip(m27c512());
    uint8_t rc = m27c512_write(chip, 8, 0x1005, 1000);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_MARGIN " " I_HOLD, K_MARGIN " " K_HOLD);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "M27C512.pdf p.7 Figure 4: FAIL after 25 pulses");
    TEST_ASSERT_TRUE_MESSAGE(sent(MSG_ERR_MAX_PULSES), ids_text().c_str());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(25, chip.pulses[0x1005], "M27C512.pdf p.7 Figure 4: exactly 25 pulses");
    TEST_ASSERT_FALSE_MESSAGE(hv_on_at_end(), "the failure path switches the regulator and every route off");
}

/* M27C512.pdf p.14 Table 11 and p.7 Figure 4: program and verify at VCC
 * 6.25 V, final check at 6 V and 4.2 V. A HARDWARE rule: the shield supplies
 * 5 V. */
void test_m27c512_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, "the shield supplies VCC 5 V only");
    Eprom27 chip(m27c512());
    m27c512_write(chip, 8, 0, 0);
    DS_ASSERT_NO_HARDWARE_LIMITS(chip);
}

/* M27C512.pdf p.8 2.9 "Electronic Signature": A9 at VID 11.5-12.5 V
 * (p.14 Table 11), A0 selects the manufacturer (20h) or the device (3Dh)
 * code, all other address lines at VIL. */
void test_m27c512_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_CHIPID, "A9 at the write VPP (13 V), VID is 11.5-12.5 V");
    Eprom27 chip(m27c512());
    uint8_t rc = chip_id(chip, 0x07, 28, m27c512(), BUS_27512, VPP_ON_OE_AND_A9, DB_VPP_M27C512, 0x203D);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
}

/* Guard (every CI): the same chip ID. Only the tracked rule breaks, and the
 * firmware reads the codes 20h and 3Dh. */
void test_m27c512_check_chip_id_breaks_only_tracked_rules(void) {
    Eprom27 chip(m27c512());
    uint8_t rc = chip_id(chip, 0x07, 28, m27c512(), BUS_27512, VPP_ON_OE_AND_A9, DB_VPP_M27C512, 0x203D);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_CHIPID, K_CHIPID);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
}

/* ---- M27C1001 (0x08, PRESTO II) ----------------------------------------- */

/* M27C1001.pdf p.9 2.5: program is "E at VIL and P pulsed to VIL". p.17
 * Table 11: tELPL (E low to P low) 2 us min. p.10 2.8: verify with P at VIH
 * and VPP at 12.75 V. */
void test_m27c1001_write_with_presto_ii(void) {
    DS_KNOWN_FAILURE(I_PGM " " I_HOLD, "pulse on /CE with /PGM low; verify with VPP off; tDH not guaranteed");
    Eprom27 chip(m27c1001());
    uint8_t rc = m27c1001_write(chip, 32);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    assert_written(chip, 0x1FF00, 32);
}

/* Guard (every CI): the same write. Only the tracked rules break. The
 * pulses program nothing, so the write fails with the regulator and every
 * route off. */
void test_m27c1001_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(m27c1001());
    uint8_t rc = m27c1001_write(chip, 4);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_PGM " " I_HOLD, K_PGM " " K_HOLD);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    TEST_ASSERT_FALSE_MESSAGE(hv_on_at_end(), "the failure path switches the regulator and every route off");
}

/* M27C1001.pdf p.13 Table 6 and p.10 Figure 5: VCC 6.25 V, final check at
 * 6 V and 4.2 V. HARDWARE. */
void test_m27c1001_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, "the shield supplies VCC 5 V only");
    Eprom27 chip(m27c1001());
    m27c1001_write(chip, 8);
    DS_ASSERT_NO_HARDWARE_LIMITS(chip);
}

/* M27C1001.pdf p.10 2.9: A9 at VID 11.5-12.5 V with VPP = VCC. */
void test_m27c1001_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_CHIPID " " I_IDVPP, "A9 at the write VPP (13 V); the VPP pin is not at VCC");
    Eprom27 chip(m27c1001());
    uint8_t rc = chip_id(chip, 0x08, 32, m27c1001(), BUS_27C010, VPP_ON_PIN_1, DB_VPP_M27C1001, 0x2005);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
}

/* Guard (every CI): the same chip ID. Only the tracked rules break. */
void test_m27c1001_check_chip_id_breaks_only_tracked_rules(void) {
    Eprom27 chip(m27c1001());
    chip_id(chip, 0x08, 32, m27c1001(), BUS_27C010, VPP_ON_PIN_1, DB_VPP_M27C1001, 0x2005);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_CHIPID " " I_IDVPP, K_CHIPID " " K_IDVPP);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
}

/* ---- 2764A (0x07, inteligent Programming) ------------------------------- */

/* 2764A.pdf p.5 and p.9: the pulse is on PGM with CE low; the verify is with
 * PGM high and Vpp at 12.5 V; after a byte verifies at X initial 1 ms pulses,
 * one overprogram pulse of 3X ms (p.8: tOPW 2.85-78.75 ms). */
void test_2764a_write_with_inteligent_programming(void) {
    DS_KNOWN_FAILURE(I_PGM " " I_HOLD, "pulse on /CE with /PGM low; verify with Vpp off; tDH not guaranteed");
    Eprom27 chip(i2764a());
    uint8_t rc = i2764a_write(chip, 8);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    assert_written(chip, 0x0100, 8);
}

/* Guard (every CI): the same write. Only the tracked rules break, and the
 * write fails with the regulator and every route off. */
void test_2764a_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(i2764a());
    uint8_t rc = i2764a_write(chip, 4);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_PGM " " I_HOLD, K_PGM " " K_HOLD);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    TEST_ASSERT_FALSE_MESSAGE(hv_on_at_end(), "the failure path switches the regulator and every route off");
}

/* 2764A.pdf p.7: Vcc = 6.0 V +- 0.25 V while programming. HARDWARE. */
void test_2764a_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, "the shield supplies VCC 5 V only");
    Eprom27 chip(i2764a());
    i2764a_write(chip, 4);
    DS_ASSERT_NO_HARDWARE_LIMITS(chip);
}

/* ---- W27C512 (0x07, electrical erase) ----------------------------------- */

/* W27C512.pdf p.2 "Erase Mode", p.7 TPWE 95-105 ms and p.12 Smart Erase:
 * OE/VPP and A9 at 14 V, address pins low, data pins high, one CE low pulse,
 * then the erase verify of every byte. */
void test_w27c512_electrical_erase(void) {
    DS_KNOWN_FAILURE(I_ERASE, "data pins not high during the erase pulse; no erase verify");
    Eprom27 chip(w27c512());
    uint8_t rc = w27c512_erase(chip);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, chip.erases, "W27C512.pdf p.2: one erase pulse");
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0xFFFF]);
}

/* Guard (every CI): the same erase. Only the tracked rules break, the
 * firmware gives one erase pulse, and the regulator and every route are off
 * at the end. The pulse breaks erase_pins, so the model erases nothing
 * (eprom27.h): the strict test checks the blank part. */
void test_w27c512_erase_breaks_only_tracked_rules(void) {
    Eprom27 chip(w27c512());
    uint8_t rc = w27c512_erase(chip);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_ERASE, K_ERASE);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, chip.erase_pulses, "W27C512.pdf p.2: one erase pulse");
    TEST_ASSERT_FALSE_MESSAGE(hv_on_at_end(), "the erase switches the regulator and every route off");
}

/* W27C512.pdf p.4: the erase verify at VCC 3.75 V. HARDWARE. */
void test_w27c512_erase_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, "the shield supplies VCC 5 V only");
    Eprom27 chip(w27c512());
    w27c512_erase(chip);
    DS_ASSERT_NO_HARDWARE_LIMITS(chip);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_m27c512_write_with_presto_iib);
    RUN_TEST(test_m27c512_byte_that_needs_three_pulses_programs);
    RUN_TEST(test_m27c512_write_breaks_only_tracked_rules);
    RUN_TEST(test_m27c512_byte_that_never_programs_fails_after_25_pulses);
    RUN_TEST(test_m27c512_failure_after_25_pulses_breaks_only_tracked_rules);
    RUN_TEST(test_m27c512_write_at_the_datasheet_vcc);
    RUN_TEST(test_m27c512_check_chip_id);
    RUN_TEST(test_m27c512_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_m27c1001_write_with_presto_ii);
    RUN_TEST(test_m27c1001_write_breaks_only_tracked_rules);
    RUN_TEST(test_m27c1001_write_at_the_datasheet_vcc);
    RUN_TEST(test_m27c1001_check_chip_id);
    RUN_TEST(test_m27c1001_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_2764a_write_with_inteligent_programming);
    RUN_TEST(test_2764a_write_breaks_only_tracked_rules);
    RUN_TEST(test_2764a_write_at_the_datasheet_vcc);
    RUN_TEST(test_w27c512_electrical_erase);
    RUN_TEST(test_w27c512_erase_breaks_only_tracked_rules);
    RUN_TEST(test_w27c512_erase_at_the_datasheet_vcc);
    return UNITY_END();
}
