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

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/eprom27_parts.h"

using namespace ds;

/* DIP28_27512: A0-A15 on bus lines 0-15, no /WE, VPP on /OE (pin 22). */
static const bus_config_t BUS_27512 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15});
/* DIP28_2764: A0-A12 on bus lines 0-12, /PGM (pin 27) on line 14, VPP (pin 1)
 * on line 15. */
static const bus_config_t BUS_2764 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, 14, 15);
/* DIP32_27C020: A0-A16 on bus lines 0-16, /PGM (pin 31) on line 22, VPP
 * (pin 1) on line 21. */
static const bus_config_t BUS_27C010 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}, 22, 21);

/* A part as the host sends it: the protocol, the socket, the pin map, the
 * VPP route, the database VPP (chip_database.json "vpp_mv"; the host has no
 * chip-ID voltage for these rows, so the chip-ID command also gets it), the
 * pulse time, and where the test writes start. */
struct Fixture {
    const EpromSpec& spec;
    uint8_t protocol;
    uint8_t pins;
    const bus_config_t& bus;
    rurp_register_t vpp_route;
    uint16_t vpp_mv;
    uint32_t pulse_us;
    uint32_t start;
    uint16_t db_flags; /* the flags of the database row (ds_harness.h) */
};

static const Fixture M27C512 = {m27c512(), PROTO_EPROM_28PIN, 28, BUS_27512, VPP_ON_OE, 13000, 100, 0x1000, DB_FLAGS_NONE};
static const Fixture M27C1001 = {m27c1001(), PROTO_EPROM_32PIN, 32, BUS_27C010, VPP_ON_PIN_1, 13000, 100, 0x1FF00, DB_FLAGS_NONE};
static const Fixture I2764A = {i2764a(), PROTO_EPROM_28PIN, 28, BUS_2764, VPP_ON_PIN_1, 12000, 1000, 0x0100, DB_FLAGS_NONE};
/* The W27C512 rail is the database VPP for every command: no row has
 * erase_mv (firestarter_app database.py operation-voltages), so the host shows
 * 12 V for the erase too. W27C512.pdf p.4 gives VPE 14 V. */
static const Fixture W27C512 = {w27c512(), PROTO_EPROM_28PIN, 28, BUS_27512, VPP_ON_OE, 12000, 100, 0, DB_FLAGS_ERASABLE};

/* The issues of the known failures, the rule keys that each tracks, and the
 * reasons that more than one test gives. */
#define I_MARGIN "#250" /* M27C512: no SET/RESET MARGIN MODE */
#define K_MARGIN "margin margin_reset"
#define I_HOLD "#251" /* data hold and VPP recovery after the pulse */
#define K_HOLD "tDH tVR"
#define I_PGM "#252" /* /PGM parts: pulse on /CE, verify with VPP off */
#define K_PGM "tCES verify_mode"
#define I_CHIPID "#253" /* chip ID at the write VPP: A9 above VID */
#define K_CHIPID "a9_level"
#define I_IDVPP "#254" /* M27C1001 identifier with VPP not at VCC */
#define K_IDVPP "id_vpp"
#define I_ERASE "#255" /* W27C512 erase pins and erase verify */
#define K_ERASE "erase_pins erase_verify"
#define I_ERASE_MV "#268" /* W27C512 erase at the database VPP 12 V, VPE is 14 V */
#define K_ERASE_MV "mode"
#define I_VCC "#249" /* the shield supplies VCC 5 V only */
#define R_M27C512 "no SET/RESET MARGIN MODE; tDH and tVR not guaranteed"
#define R_PGM "pulse on /CE with /PGM low; verify with VPP off; tDH not guaranteed"
#define R_VCC "the shield supplies VCC 5 V only"

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

/* ---- Scenarios. Each runs the real handler once. ------------------------ */

static firestarter_handle_t command(Eprom27& chip, const Fixture& fx, uint8_t cmd) {
    attach(&chip, fx.bus, fx.vpp_route);
    firestarter_handle_t h = make_handle(fx.protocol, cmd, fx.pins, fx.spec.size, fx.bus, fx.db_flags);
    h.vpp_mv = fx.vpp_mv;
    h.pulse_delay = fx.pulse_us;
    return h;
}

/* A write of len bytes of pattern() at fx.start. */
static uint8_t write(Eprom27& chip, const Fixture& fx, uint32_t len) {
    firestarter_handle_t h = command(chip, fx, CMD_WRITE);
    return write_pattern(&h, fx.start, len);
}

static uint8_t chip_id(Eprom27& chip, const Fixture& fx, uint16_t id) {
    firestarter_handle_t h = command(chip, fx, CMD_CHECK_CHIP_ID);
    h.chip_id = id;
    return run(&h, 0, nullptr, 0);
}

/* The erase of a part that holds 00h in every byte. rail_mv: another rail
 * than the fixture's (0: the fixture's). */
static uint8_t erase(Eprom27& chip, const Fixture& fx, uint16_t rail_mv = 0) {
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, fx, CMD_ERASE);
    if (rail_mv) {
        h.vpp_mv = rail_mv;
    }
    return run(&h, 0, nullptr, 0);
}

/* ---- M27C512 (0x07, PRESTO IIB) ----------------------------------------- */

/* M27C512.pdf p.7 Figure 4 (PRESTO IIB): SET MARGIN MODE, then 100 us pulses
 * on E with a verify after each, at most 25, then RESET MARGIN MODE and the
 * final check. p.16 Table 13: the AC programming times. */
void test_m27c512_write_with_presto_iib(void) {
    DS_KNOWN_FAILURE(I_MARGIN " " I_HOLD, R_M27C512);
    Eprom27 chip(m27c512());
    uint8_t rc = write(chip, M27C512, 64);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, 0x1000, 64);
}

/* M27C512.pdf p.7 Figure 4: a byte that needs three pulses gets a verify
 * after each and programs. */
void test_m27c512_byte_that_needs_three_pulses_programs(void) {
    DS_KNOWN_FAILURE(I_MARGIN " " I_HOLD, R_M27C512);
    Eprom27 chip(m27c512());
    chip.pulses_needed[0x1003] = 3;
    uint8_t rc = write(chip, M27C512, 16);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, 0x1000, 16);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(3, chip.pulses[0x1003], "three pulses for the slow byte");
}

/* Guard (every CI): the same write. Only the tracked rules break, every byte
 * programs, and the slow byte gets exactly three pulses. */
void test_m27c512_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(m27c512());
    chip.pulses_needed[0x1003] = 3;
    uint8_t rc = write(chip, M27C512, 16);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_MARGIN " " I_HOLD, K_MARGIN " " K_HOLD);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, 0x1000, 16);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(3, chip.pulses[0x1003], "M27C512.pdf p.7 Figure 4: a verify after each pulse");
}

/* M27C512.pdf p.7 Figure 4: after 25 pulses with no good verify, FAIL. */
void test_m27c512_byte_that_never_programs_fails_after_25_pulses(void) {
    DS_KNOWN_FAILURE(I_MARGIN " " I_HOLD, R_M27C512);
    Eprom27 chip(m27c512());
    chip.pulses_needed[0x1005] = 1000;
    uint8_t rc = write(chip, M27C512, 8);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "M27C512.pdf p.7 Figure 4: FAIL after 25 pulses");
}

/* Guard (every CI): the same failure. Only the tracked rules break, the
 * byte gets exactly 25 pulses, and the failure path switches off the
 * regulator and every route (eprom.cpp report_budget_failure). */
void test_m27c512_failure_after_25_pulses_breaks_only_tracked_rules(void) {
    Eprom27 chip(m27c512());
    chip.pulses_needed[0x1005] = 1000;
    uint8_t rc = write(chip, M27C512, 8);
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
    DS_KNOWN_FAILURE(I_VCC, R_VCC);
    Eprom27 chip(m27c512());
    write(chip, M27C512, 8);
    DS_ASSERT_NO_HARDWARE_LIMITS(chip);
}

/* M27C512.pdf p.8 2.9 "Electronic Signature": A9 at VID 11.5-12.5 V
 * (p.14 Table 11), A0 selects the manufacturer (20h) or the device (3Dh)
 * code, all other address lines at VIL. */
void test_m27c512_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_CHIPID, "A9 at the write VPP (13 V), VID is 11.5-12.5 V");
    Eprom27 chip(m27c512());
    uint8_t rc = chip_id(chip, M27C512, 0x203D);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
}

/* Guard (every CI): the same chip ID. Only the tracked rule breaks, and the
 * firmware reads the codes 20h and 3Dh. */
void test_m27c512_check_chip_id_breaks_only_tracked_rules(void) {
    Eprom27 chip(m27c512());
    uint8_t rc = chip_id(chip, M27C512, 0x203D);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_CHIPID, K_CHIPID);
    DS_ASSERT_OK(rc);
}

/* ---- M27C1001 (0x08, PRESTO II) ----------------------------------------- */

/* M27C1001.pdf p.9 2.5: program is "E at VIL and P pulsed to VIL". p.17
 * Table 11: tELPL (E low to P low) 2 us min. p.10 2.8: verify with P at VIH
 * and VPP at 12.75 V. */
void test_m27c1001_write_with_presto_ii(void) {
    DS_KNOWN_FAILURE(I_PGM " " I_HOLD, R_PGM);
    Eprom27 chip(m27c1001());
    uint8_t rc = write(chip, M27C1001, 32);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, 0x1FF00, 32);
}

/* Guard (every CI): the same write. Only the tracked rules break. The
 * pulses program nothing, so the write fails with the regulator and every
 * route off. */
void test_m27c1001_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(m27c1001());
    uint8_t rc = write(chip, M27C1001, 4);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_PGM " " I_HOLD, K_PGM " " K_HOLD);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    TEST_ASSERT_FALSE_MESSAGE(hv_on_at_end(), "the failure path switches the regulator and every route off");
}

/* M27C1001.pdf p.13 Table 6 and p.10 Figure 5: VCC 6.25 V, final check at
 * 6 V and 4.2 V. HARDWARE. */
void test_m27c1001_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, R_VCC);
    Eprom27 chip(m27c1001());
    write(chip, M27C1001, 8);
    DS_ASSERT_NO_HARDWARE_LIMITS(chip);
}

/* M27C1001.pdf p.10 2.9: A9 at VID 11.5-12.5 V with VPP = VCC. */
void test_m27c1001_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_CHIPID " " I_IDVPP, "A9 at the write VPP (13 V); the VPP pin is not at VCC");
    Eprom27 chip(m27c1001());
    uint8_t rc = chip_id(chip, M27C1001, 0x2005);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
}

/* Guard (every CI): the same chip ID. Only the tracked rules break. */
void test_m27c1001_check_chip_id_breaks_only_tracked_rules(void) {
    Eprom27 chip(m27c1001());
    chip_id(chip, M27C1001, 0x2005);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_CHIPID " " I_IDVPP, K_CHIPID " " K_IDVPP);
}

/* ---- 2764A (0x07, inteligent Programming) ------------------------------- */

/* 2764A.pdf p.5 and p.9: the pulse is on PGM with CE low; the verify is with
 * PGM high and Vpp at 12.5 V; after a byte verifies at X initial 1 ms pulses,
 * one overprogram pulse of 3X ms (p.8: tOPW 2.85-78.75 ms). */
void test_2764a_write_with_inteligent_programming(void) {
    DS_KNOWN_FAILURE(I_PGM " " I_HOLD, R_PGM);
    Eprom27 chip(i2764a());
    chip.pulses_needed[0x0102] = 2;
    uint8_t rc = write(chip, I2764A, 8);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, 0x0100, 8);
}

/* Guard (every CI): the same write. Only the tracked rules break, and the
 * write fails with the regulator and every route off. */
void test_2764a_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(i2764a());
    chip.pulses_needed[0x0102] = 2;
    uint8_t rc = write(chip, I2764A, 4);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_PGM " " I_HOLD, K_PGM " " K_HOLD);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    TEST_ASSERT_FALSE_MESSAGE(hv_on_at_end(), "the failure path switches the regulator and every route off");
}

/* 2764A.pdf p.7: Vcc = 6.0 V +- 0.25 V while programming. HARDWARE. */
void test_2764a_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, R_VCC);
    Eprom27 chip(i2764a());
    chip.pulses_needed[0x0102] = 2;
    write(chip, I2764A, 4);
    DS_ASSERT_NO_HARDWARE_LIMITS(chip);
}

/* ---- W27C512 (0x07, electrical erase) ----------------------------------- */

/* W27C512.pdf p.2 "Erase Mode", p.7 TPWE 95-105 ms and p.12 Smart Erase:
 * OE/VPP and A9 at 14 V, address pins low, data pins high, one CE low pulse,
 * then the erase verify of every byte. */
void test_w27c512_electrical_erase(void) {
    DS_KNOWN_FAILURE(I_ERASE " " I_ERASE_MV, "erase at 12 V; data pins not high during the erase pulse; no erase verify");
    Eprom27 chip(w27c512());
    uint8_t rc = erase(chip, W27C512);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, chip.erases, "W27C512.pdf p.2: one erase pulse");
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0xFFFF]);
}

/* Guard (every CI): the same erase at the database rail. Only the tracked
 * rule breaks (at 12 V, CE low selects no mode, p.3), and the regulator and
 * every route are off at the end. */
void test_w27c512_erase_breaks_only_tracked_rules(void) {
    Eprom27 chip(w27c512());
    uint8_t rc = erase(chip, W27C512);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_ERASE_MV, K_ERASE_MV);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_FALSE_MESSAGE(hv_on_at_end(), "the erase switches the regulator and every route off");
}

/* Guard (every CI): the erase at VPE 14 V, the rail that #268 asks for, so
 * that the erase waveform stays covered. Only the rules of #255 break, the
 * firmware gives one erase pulse, and the regulator and every route are off
 * at the end. The pulse breaks erase_pins, so the model erases nothing
 * (eprom27.h): the strict test checks the blank part. */
void test_w27c512_erase_at_vpe_breaks_only_tracked_rules(void) {
    Eprom27 chip(w27c512());
    uint8_t rc = erase(chip, W27C512, 14000);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_ERASE, K_ERASE);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, chip.erase_pulses, "W27C512.pdf p.2: one erase pulse");
    TEST_ASSERT_FALSE_MESSAGE(hv_on_at_end(), "the erase switches the regulator and every route off");
}

/* W27C512.pdf p.4: the erase verify at VCC 3.75 V. HARDWARE. */
void test_w27c512_erase_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC " " I_ERASE_MV, R_VCC "; erase at 12 V");
    Eprom27 chip(w27c512());
    erase(chip, W27C512);
    TEST_ASSERT_TRUE_MESSAGE(chip.erase_pulses > 0, "W27C512.pdf p.12: the erase pulse comes before its verify");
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
    RUN_TEST(test_w27c512_erase_at_vpe_breaks_only_tracked_rules);
    RUN_TEST(test_w27c512_erase_at_the_datasheet_vcc);
    return UNITY_END();
}
