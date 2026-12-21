/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Protocols 0x07 (28-pin EPROM) and 0x08 (32-pin EPROM), configure_eprom,
 * against the datasheet models (_shared/ds_models/eprom27.h, specs and
 * feature matrix in eprom27_parts.h) of the ST M27C512 and M27C1001, the
 * Intel 2764A and the Winbond W27C512, and of the parts of
 * Memory_Datasheets/ folders 18, 20, 21, 23, 24 and 26 (AMD AM27C64,
 * AM27C128, AM27C256, AM27C020, AM27C080; ST M27C256B, M27C801; Macronix
 * MX27C1000A, MX27C4000A; Intel 2764, 27128; NEC uPD2764), and folders 19,
 * 22 and 25 (Intel 27011, Atmel AT27C011; SST27SF256/512/010/020; Macronix
 * MX26C1000A, MX26C4000B, and the MX26C2000B on the command-register model
 * of intel28f.h).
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
#include "../_shared/ds_models/intel28f_parts.h"

using namespace ds;

/* DIP28_27512: A0-A15 on bus lines 0-15, no /WE, VPP on /OE (pin 22). */
static const bus_config_t BUS_27512 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15});
/* DIP28_2764: A0-A12 on bus lines 0-12, /PGM (pin 27) on line 14, VPP (pin 1)
 * on line 15. */
static const bus_config_t BUS_2764 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, 14, 15);
/* DIP32_27C020: A0-A16 on bus lines 0-16, /PGM (pin 31) on line 22, VPP
 * (pin 1) on line 21. */
static const bus_config_t BUS_27C010 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}, 22, 21);
/* DIP28_27256: A0-A14 on bus lines 0-14 (A14 on pin 27), no /PGM, VPP (pin
 * 1) on line 15. */
static const bus_config_t BUS_27256 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14}, 0xFF, 15);
/* DIP28_27128: A0-A13 on bus lines 0-13 (A13 on pin 26), /PGM (pin 27) on
 * line 14, VPP (pin 1) on line 15. */
static const bus_config_t BUS_27128 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13}, 14, 15);
/* DIP32_27C020: A0-A16 on bus lines 0-16, A17 (pin 30) on line 20, /PGM (pin
 * 31) on line 22, VPP (pin 1) on line 21. */
static const bus_config_t BUS_27C020 =
    pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20}, 22, 21);
/* DIP32_STD: A0-A16 on bus lines 0-16, A17 (pin 30) on line 20, A18 (pin 31)
 * on line 22, VPP (pin 1) on line 21. */
static const bus_config_t BUS_32STD =
    pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 22}, 0xFF, 21);
/* DIP32_27C801: A0-A16 on bus lines 0-16, A17 (pin 30) on line 20, A18 (pin
 * 31) on line 22, A19 (pin 1) on line 21, VPP on OE/VPP (pin 24). */
static const bus_config_t BUS_27C801 =
    pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 22, 21});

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

/* The parts of Memory_Datasheets/ folders 18, 20, 21, 23, 24 and 26 with
 * their database rows (chip_database.json). The writes start near the top of
 * the part, so the highest address lines change. */
static const Fixture AM27C256 = {am27c256(), PROTO_EPROM_28PIN, 28, BUS_27256, VPP_ON_PIN_1, 13000, 100, 0x7F00, DB_FLAGS_NONE};
static const Fixture M27C256B = {m27c256b(), PROTO_EPROM_28PIN, 28, BUS_27256, VPP_ON_PIN_1, 13000, 100, 0x7F00, DB_FLAGS_NONE};
static const Fixture AM27C128 = {am27c128(), PROTO_EPROM_28PIN, 28, BUS_27128, VPP_ON_PIN_1, 13000, 100, 0x3F00, DB_FLAGS_NONE};
static const Fixture AM27C64 = {am27c64(), PROTO_EPROM_28PIN, 28, BUS_2764, VPP_ON_PIN_1, 13000, 100, 0x1F00, DB_FLAGS_NONE};
static const Fixture I2764 = {i2764(), PROTO_EPROM_28PIN, 28, BUS_2764, VPP_ON_PIN_1, 18000, 1000, 0x1F00, DB_FLAGS_NONE};
static const Fixture I27128 = {i27128(), PROTO_EPROM_28PIN, 28, BUS_27128, VPP_ON_PIN_1, 18000, 1000, 0x3F00, DB_FLAGS_NONE};
static const Fixture UPD2764 = {upd2764(), PROTO_EPROM_28PIN, 28, BUS_2764, VPP_ON_PIN_1, 18000, 1000, 0x1F00, DB_FLAGS_NONE};
static const Fixture AM27C080 = {am27c080(), PROTO_EPROM_32PIN, 32, BUS_27C801, VPP_ON_OE, 13000, 100, 0xFFF00, DB_FLAGS_NONE};
static const Fixture M27C801 = {m27c801(), PROTO_EPROM_32PIN, 32, BUS_27C801, VPP_ON_OE, 13000, 50, 0xFFF00, DB_FLAGS_NONE};
static const Fixture AM27C020 = {am27c020(), PROTO_EPROM_32PIN, 32, BUS_27C020, VPP_ON_PIN_1, 13000, 100, 0x3FF00, DB_FLAGS_NONE};
static const Fixture MX27C1000A = {mx27c1000a(), PROTO_EPROM_32PIN, 32, BUS_27C020, VPP_ON_PIN_1, 13000, 10, 0x1FF00, DB_FLAGS_NONE};
static const Fixture MX27C4000A = {mx27c4000a(), PROTO_EPROM_32PIN, 32, BUS_32STD, VPP_ON_PIN_1, 13000, 10, 0x7FF00, DB_FLAGS_NONE};
/* Memory_Datasheets/ folders 19, 22 and 25. DIP28_27011: A0-A13 on bus lines 0-13, /PGM (pin
 * 27) on line 14, VPP/RST (pin 1) on line 15. The pin map has no line for the page. */
static const bus_config_t& BUS_27011 = BUS_27128;
static const Fixture I27011 = {i27011(), PROTO_EPROM_28PIN, 28, BUS_27011, VPP_ON_PIN_1, 13000, 100, 0x3F00, DB_FLAGS_NONE};
static const Fixture AT27C011 = {at27c011(), PROTO_EPROM_28PIN, 28, BUS_27011, VPP_ON_PIN_1, 13000, 100, 0x3F00, DB_FLAGS_NONE};
static const Fixture SST27SF256 = {sst27sf256(), PROTO_EPROM_28PIN, 28, BUS_27256, VPP_ON_PIN_1, 12000, 50, 0x7F00, DB_FLAGS_ERASABLE};
static const Fixture SST27SF512 = {sst27sf512(), PROTO_EPROM_28PIN, 28, BUS_27512, VPP_ON_OE, 12000, 50, 0xFF00, DB_FLAGS_ERASABLE};
static const Fixture SST27SF010 = {sst27sf010(), PROTO_EPROM_32PIN, 32, BUS_27C020, VPP_ON_PIN_1, 12000, 50, 0x1FF00, DB_FLAGS_ERASABLE};
static const Fixture SST27SF020 = {sst27sf020(), PROTO_EPROM_32PIN, 32, BUS_27C020, VPP_ON_PIN_1, 12000, 50, 0x3FF00, DB_FLAGS_ERASABLE};
static const Fixture MX26C1000 = {mx26c1000a(), PROTO_EPROM_32PIN, 32, BUS_27C020, VPP_ON_PIN_1, 12000, 100, 0x1FF00, DB_FLAGS_ERASABLE};
static const Fixture MX26C4000 = {mx26c4000b(), PROTO_EPROM_32PIN, 32, BUS_32STD, VPP_ON_PIN_1, 12000, 100, 0x7FF00, DB_FLAGS_ERASABLE};

/* The issues of the known failures, the rule keys that each tracks, and the
 * reasons that more than one test gives. */
#define I_MARGIN "#250" /* M27C512: no SET/RESET MARGIN MODE */
#define K_MARGIN "margin margin_reset"
#define I_HOLD "#251" /* data hold and VPP recovery after the pulse */
#define K_HOLD "tDH tVR"
#define I_PGM "#252" /* pulse on /CE with /PGM low (tCES); verify with VPP off (verify_mode) */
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
#define K_VERIFY "verify_mode"
#define I_DB27 "#290" /* 2764, 27128, uPD2764 rows: VPP 18 V (21 V); 2764 and M27C256B(2) chip IDs */
#define K_DB27 "mode"
#define I_CONT "#291" /* 27256 kind: data driven with /OE low and VPP on */
#define K_CONT "bus_contention"
#define I_A19 "#292" /* DIP32_27C801: A19 = 1 switches VPE onto pin 1 */
#define K_A19 "stray_hv"
#define I_P1READ "#293" /* 32-pin VPP-on-pin-1 parts: reads in the write with pin 1 at 0 V */
#define K_P1READ "vpp_level"
#define I_INTEL "#289" /* 0x07: 25 pulses and no overprogram pulse; 2764 kind: 15, then 4X ms */
#define K_INTEL "max_pulses tOPW overprogram"
#define I_PAGE "#294" /* 27011, AT27C011: the page register is never written */
#define I_SSTDB "#295" /* SST27SF rows: pulse 50 us, TPW is 20-30 us */
#define K_SSTDB "tPW max_pulses"
#define I_MXDB "#296" /* MX26C rows: VPP 12 V; the MX26C2000 row on a 27C protocol */
#define K_MXDB "mode"
#define I_ERASE2 "#297" /* SST27SF, MX26C erase: HV off with the pulse, /CE pulse, 100 ms, no PROGRAM ALL 0 */
#define K_ERASE2 "tVPH tA9H tCEH tPWE preprogram"
#define K_ERASE_V "erase_verify erase_verify_mode"
#define K_HOLD_A "tAH"
#define R_DB27 "database VPP 18 V, the part needs 21 V"
#define R_CHIPID "A9 at the write VPP, VID is 11.5-12.5 V"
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

/* A write of len bytes of pattern() at fx.start. rail_mv: another rail than
 * the fixture's (0: the fixture's). */
static uint8_t write(Eprom27& chip, const Fixture& fx, uint32_t len, uint16_t rail_mv = 0) {
    firestarter_handle_t h = command(chip, fx, CMD_WRITE);
    if (rail_mv) {
        h.vpp_mv = rail_mv;
    }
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

/* ---- The parts of Memory_Datasheets/ folders 18-26 ---------------------- */

/* The write of 16 bytes at the fixture's start; the fourth byte needs three
 * pulses (not on a part with one pulse per byte). */
static uint8_t part_write(Eprom27& chip, const Fixture& fx, uint16_t rail_mv = 0) {
    if (fx.spec.max_pulses != 1) { /* SST27SF: one pulse per byte */
        chip.pulses_needed[fx.start + 3] = 3;
    }
    return write(chip, fx, 16, rail_mv);
}

/* The strict write: no violation, the firmware reports no error, every byte
 * programs. */
static void strict_write(const Fixture& fx, uint16_t rail_mv = 0) {
    Eprom27 chip(fx.spec);
    uint8_t rc = part_write(chip, fx, rail_mv);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, fx.start, 16);
}

/* The guard of a write that programs every byte. */
static void guard_write_ok(const Fixture& fx, const char* issues, const char* tracked, uint16_t rail_mv = 0) {
    Eprom27 chip(fx.spec);
    uint8_t rc = part_write(chip, fx, rail_mv);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, tracked);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, fx.start, 16);
}

/* The guard of a write that fails: the firmware reports the error and
 * switches the regulator and every route off. */
static void guard_write_fails(const Fixture& fx, const char* issues, const char* tracked, uint16_t rail_mv = 0) {
    Eprom27 chip(fx.spec);
    uint8_t rc = part_write(chip, fx, rail_mv);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, tracked);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    TEST_ASSERT_FALSE_MESSAGE(hv_on_at_end(), "the failure path switches the regulator and every route off");
}

/* The HARDWARE rules of the write (VCC while programming and verifying, the
 * final check levels). */
static void hardware_write(const Fixture& fx, uint16_t rail_mv = 0) {
    Eprom27 chip(fx.spec);
    part_write(chip, fx, rail_mv);
    TEST_ASSERT_TRUE_MESSAGE(chip.pulses.size() > 0, "the write gives program pulses");
    DS_ASSERT_NO_HARDWARE_LIMITS(chip);
}

static void strict_chip_id(const Fixture& fx, uint16_t id) {
    Eprom27 chip(fx.spec);
    uint8_t rc = chip_id(chip, fx, id);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
}

/* The guard of a chip ID: only the tracked rules break; ok: the firmware
 * accepts the codes that the model gives. */
static void guard_chip_id(const Fixture& fx, uint16_t id, const char* issues, const char* tracked, bool ok) {
    Eprom27 chip(fx.spec);
    uint8_t rc = chip_id(chip, fx, id);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, tracked);
    if (ok) {
        DS_ASSERT_OK(rc);
    } else {
        TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    }
    TEST_ASSERT_FALSE_MESSAGE(hv_on_at_end(), "the chip ID switches the regulator and every route off");
}

/* Memory_Datasheets/18/AM27C256.pdf p.5 (Flashrite: 100 us /CE pulses with /OE at VIH, a verify
 * after each with /CE at VIH, /OE at VIL and VPP 12.75 V) and p.6 (the mode
 * table). */
void test_am27c256_write(void) {
    DS_KNOWN_FAILURE(I_CONT " " I_PGM, "data driven with /OE low and VPP on; verify with VPP off");
    strict_write(AM27C256);
}
void test_am27c256_write_breaks_only_tracked_rules(void) {
    guard_write_ok(AM27C256, I_CONT " " I_PGM, K_CONT " " K_VERIFY);
}
/* Memory_Datasheets/18/AM27C256.pdf p.5: VCC 6.25 V while programming. HARDWARE. */
void test_am27c256_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, R_VCC);
    hardware_write(AM27C256);
}
/* Memory_Datasheets/18/AM27C256.pdf p.5, p.6: A9 at VH 11.5-12.5 V, codes 01h 10h. */
void test_am27c256_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_CHIPID, R_CHIPID);
    strict_chip_id(AM27C256, 0x0110);
}
void test_am27c256_check_chip_id_breaks_only_tracked_rules(void) {
    guard_chip_id(AM27C256, 0x0110, I_CHIPID, K_CHIPID, true);
}

/* Memory_Datasheets/18/M27C256B.pdf p.10 Figure 4 (PRESTO II: 100 us /E pulses with /G at VIH, at
 * most 25, a verify after each with /E at VIH; CHECK ALL BYTES at 6 V and
 * 4.2 V), p.11 Table 2, p.18 Table 11. */
void test_m27c256b_write(void) {
    DS_KNOWN_FAILURE(I_CONT " " I_PGM " " I_HOLD, "data driven with /G low and VPP on; verify with VPP off; tDH 2 us");
    strict_write(M27C256B);
}
void test_m27c256b_write_breaks_only_tracked_rules(void) {
    guard_write_ok(M27C256B, I_CONT " " I_PGM " " I_HOLD, K_CONT " " K_VERIFY " " K_HOLD);
}
/* Memory_Datasheets/18/M27C256B.pdf p.15 Table 8, p.10 Figure 4: VCC 6.25 V, final check at 6 V
 * and 4.2 V. HARDWARE. */
void test_m27c256b_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, R_VCC);
    hardware_write(M27C256B);
}
/* Memory_Datasheets/18/M27C256B.pdf p.10, p.11 Table 3: A9 at VID, VCC = VPP = 5 V, codes 20h 8Dh. */
void test_m27c256b_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_CHIPID, R_CHIPID);
    strict_chip_id(M27C256B, 0x208D);
}
void test_m27c256b_check_chip_id_breaks_only_tracked_rules(void) {
    guard_chip_id(M27C256B, 0x208D, I_CHIPID, K_CHIPID, true);
}
/* The ST M27C256B(2) row: chip ID 158Ch. Memory_Datasheets/18/M27C256B.pdf p.11 Table 3 gives
 * 20h 8Dh only. */
void test_m27c256b_2_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_CHIPID " " I_DB27, "A9 at the write VPP; the row's chip ID 158Ch is not in the datasheet");
    strict_chip_id(M27C256B, 0x158C);
}
void test_m27c256b_2_check_chip_id_breaks_only_tracked_rules(void) {
    guard_chip_id(M27C256B, 0x158C, I_CHIPID " " I_DB27, K_CHIPID, false);
}

/* Memory_Datasheets/20/AM27C128.pdf p.5, p.6: 100 us pulses (the overlap of CE# and PGM# at VIL),
 * the verify with VPP 12.75 V. */
void test_am27c128_write(void) {
    DS_KNOWN_FAILURE(I_PGM, "verify with VPP off");
    strict_write(AM27C128);
}
void test_am27c128_write_breaks_only_tracked_rules(void) {
    guard_write_ok(AM27C128, I_PGM, K_VERIFY);
}
void test_am27c128_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, R_VCC);
    hardware_write(AM27C128);
}
void test_am27c128_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_CHIPID, R_CHIPID);
    strict_chip_id(AM27C128, 0x0116);
}
void test_am27c128_check_chip_id_breaks_only_tracked_rules(void) {
    guard_chip_id(AM27C128, 0x0116, I_CHIPID, K_CHIPID, true);
}

/* Memory_Datasheets/20/AM27C64.pdf p.5, p.6: as the AM27C128. */
void test_am27c64_write(void) {
    DS_KNOWN_FAILURE(I_PGM, "verify with VPP off");
    strict_write(AM27C64);
}
void test_am27c64_write_breaks_only_tracked_rules(void) {
    guard_write_ok(AM27C64, I_PGM, K_VERIFY);
}
void test_am27c64_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, R_VCC);
    hardware_write(AM27C64);
}
void test_am27c64_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_CHIPID, R_CHIPID);
    strict_chip_id(AM27C64, 0x0115);
}
void test_am27c64_check_chip_id_breaks_only_tracked_rules(void) {
    guard_chip_id(AM27C64, 0x0115, I_CHIPID, K_CHIPID, true);
}

/* Memory_Datasheets/21/2764.pdf p.7 Figure 3, p.8 (inteligent Programming: VPP 21 V, VCC 6 V,
 * 1 ms /PGM pulses with /CE low, at most 15, a 4X ms overprogram pulse). */
void test_2764_write(void) {
    DS_KNOWN_FAILURE(I_DB27, R_DB27);
    strict_write(I2764);
}
/* Guard: at the database rail (18 V) the pins select no mode (p.6 Table 1),
 * nothing programs, and the write fails. */
void test_2764_write_breaks_only_tracked_rules(void) {
    guard_write_fails(I2764, I_DB27, K_DB27);
}
/* Guard: the write at 21 V, the rail that the database issue asks for, so
 * that the waveform stays covered. */
void test_2764_write_at_21v_breaks_only_tracked_rules(void) {
    guard_write_fails(I2764, I_PGM " " I_HOLD " " I_INTEL, K_PGM " " K_HOLD " " K_INTEL, 21000);
}
/* Memory_Datasheets/21/2764.pdf p.4, p.8: VCC 6 V (inteligent). HARDWARE. At 21 V: at 18 V no
 * pulse programs. */
void test_2764_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, R_VCC);
    hardware_write(I2764, 21000);
}
/* Memory_Datasheets/21/2764.pdf p.10: A9 at VID 11.5-12.5 V, codes 89h 02h. */
void test_2764_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_CHIPID " " I_DB27, "A9 at the write VPP 18 V (absolute maximum 13.5 V); the row's chip ID is 8908h");
    strict_chip_id(I2764, 0x8908);
}
void test_2764_check_chip_id_breaks_only_tracked_rules(void) {
    guard_chip_id(I2764, 0x8908, I_CHIPID " " I_DB27, K_CHIPID " a9_abs", false);
}

/* Memory_Datasheets/21/27128.pdf p.7 Figure 3, p.8: as the 2764. The extract has no identifier
 * codes: no chip ID test. */
void test_27128_write(void) {
    DS_KNOWN_FAILURE(I_DB27, R_DB27);
    strict_write(I27128);
}
void test_27128_write_breaks_only_tracked_rules(void) {
    guard_write_fails(I27128, I_DB27, K_DB27);
}
void test_27128_write_at_21v_breaks_only_tracked_rules(void) {
    guard_write_fails(I27128, I_PGM " " I_HOLD " " I_INTEL, K_PGM " " K_HOLD " " K_INTEL, 21000);
}
void test_27128_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, R_VCC);
    hardware_write(I27128, 21000);
}

/* Memory_Datasheets/21/UPD2764.pdf p.1, p.3: VPP 21 V, high-speed mode at VCC 6 V. No identifier:
 * no chip ID test. */
void test_upd2764_write(void) {
    DS_KNOWN_FAILURE(I_DB27, R_DB27);
    strict_write(UPD2764);
}
void test_upd2764_write_breaks_only_tracked_rules(void) {
    guard_write_fails(UPD2764, I_DB27, K_DB27);
}
void test_upd2764_write_at_21v_breaks_only_tracked_rules(void) {
    guard_write_fails(UPD2764, I_PGM " " I_HOLD " " I_INTEL, K_PGM " " K_HOLD " " K_INTEL, 21000);
}
void test_upd2764_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, R_VCC);
    hardware_write(UPD2764, 21000);
}

/* Memory_Datasheets/23/AM27C080.pdf p.6, p.7: 100 us /CE pulses with OE/VPP at 12.75 V, the verify
 * with OE/VPP at VIL. The write is at the top of the part (A19 = 1). */
void test_am27c080_write(void) {
    DS_KNOWN_FAILURE(I_A19, "A19 high switches VPE onto pin 1");
    strict_write(AM27C080);
}
void test_am27c080_write_breaks_only_tracked_rules(void) {
    guard_write_ok(AM27C080, I_A19, K_A19);
}
void test_am27c080_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, R_VCC);
    hardware_write(AM27C080);
}
void test_am27c080_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_CHIPID, R_CHIPID);
    strict_chip_id(AM27C080, 0x011C);
}
void test_am27c080_check_chip_id_breaks_only_tracked_rules(void) {
    guard_chip_id(AM27C080, 0x011C, I_CHIPID, K_CHIPID, true);
}

/* Memory_Datasheets/23/M27C801.pdf p.9 Figure 8 (PRESTO IIB: MARGIN MODE, 50 us /E pulses, at
 * most 25, CHECK ALL BYTES at 6 V and 4.2 V), p.8 Table 11. */
void test_m27c801_write(void) {
    DS_KNOWN_FAILURE(I_A19 " " I_MARGIN " " I_HOLD, "A19 high switches VPE onto pin 1; " R_M27C512);
    strict_write(M27C801);
}
void test_m27c801_write_breaks_only_tracked_rules(void) {
    guard_write_ok(M27C801, I_A19 " " I_MARGIN " " I_HOLD, K_A19 " " K_MARGIN " " K_HOLD);
}
void test_m27c801_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, R_VCC);
    hardware_write(M27C801);
}
void test_m27c801_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_CHIPID, R_CHIPID);
    strict_chip_id(M27C801, 0x2042);
}
void test_m27c801_check_chip_id_breaks_only_tracked_rules(void) {
    guard_chip_id(M27C801, 0x2042, I_CHIPID, K_CHIPID, true);
}

/* Memory_Datasheets/24/AM27C020.pdf p.5, p.6: as the AM27C128, PGM# on pin 31. */
void test_am27c020_write(void) {
    DS_KNOWN_FAILURE(I_PGM, "verify with VPP off");
    strict_write(AM27C020);
}
void test_am27c020_write_breaks_only_tracked_rules(void) {
    guard_write_ok(AM27C020, I_PGM, K_VERIFY);
}
void test_am27c020_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, R_VCC);
    hardware_write(AM27C020);
}
void test_am27c020_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_CHIPID, R_CHIPID);
    strict_chip_id(AM27C020, 0x0197);
}
void test_am27c020_check_chip_id_breaks_only_tracked_rules(void) {
    guard_chip_id(AM27C020, 0x0197, I_CHIPID, K_CHIPID, true);
}

/* Memory_Datasheets/26/MX27C1000A.pdf p.4 Figure 1 (fast programming: 10-50 us pulses, at most
 * 25, VERIFY ALL BYTES at 5.25 V), p.3 (the read row: VPP = VCC), p.7. */
void test_mx27c1000a_write(void) {
    DS_KNOWN_FAILURE(I_P1READ " " I_PGM " " I_HOLD, "reads with pin 1 at 0 V; verify with VPP off; tDH 2 us");
    strict_write(MX27C1000A);
}
void test_mx27c1000a_write_breaks_only_tracked_rules(void) {
    guard_write_ok(MX27C1000A, I_P1READ " " I_PGM " " I_HOLD, K_P1READ " " K_VERIFY " " K_HOLD);
}
void test_mx27c1000a_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, R_VCC);
    hardware_write(MX27C1000A);
}
/* Memory_Datasheets/26/MX27C1000A.pdf p.2, p.3: A9 at VH, VPP = VCC, codes C2h CAh. */
void test_mx27c1000a_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_CHIPID " " I_IDVPP, "A9 at the write VPP; pin 1 at 0 V, the identifier needs VPP = VCC");
    strict_chip_id(MX27C1000A, 0xC2CA);
}
void test_mx27c1000a_check_chip_id_breaks_only_tracked_rules(void) {
    guard_chip_id(MX27C1000A, 0xC2CA, I_CHIPID " " I_IDVPP, K_CHIPID " " K_IDVPP, true);
}

/* Memory_Datasheets/26/MX27C4000A.pdf p.4 Figure 1, p.3 (the 27256 kind on 32 pins), p.7. */
void test_mx27c4000a_write(void) {
    DS_KNOWN_FAILURE(I_P1READ " " I_CONT " " I_PGM " " I_HOLD,
                     "reads with pin 1 at 0 V; data driven with /OE low and VPP on; verify with VPP off; tDH 2 us");
    strict_write(MX27C4000A);
}
void test_mx27c4000a_write_breaks_only_tracked_rules(void) {
    guard_write_ok(MX27C4000A, I_P1READ " " I_CONT " " I_PGM " " I_HOLD,
                   K_P1READ " " K_CONT " " K_VERIFY " " K_HOLD);
}
void test_mx27c4000a_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, R_VCC);
    hardware_write(MX27C4000A);
}
void test_mx27c4000a_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_CHIPID " " I_IDVPP, "A9 at the write VPP; pin 1 at 0 V, the identifier needs VPP = VCC");
    strict_chip_id(MX27C4000A, 0xC2C0);
}
void test_mx27c4000a_check_chip_id_breaks_only_tracked_rules(void) {
    guard_chip_id(MX27C4000A, 0xC2C0, I_CHIPID " " I_IDVPP, K_CHIPID " " K_IDVPP, true);
}


/* ---- Memory_Datasheets/ folders 19, 22 and 25 --------------------------- */

/* The fixture with another pulse time (the pulse that the datasheet gives). */
static Fixture with_pulse(const Fixture& fx, uint32_t pulse_us) {
    Fixture f = fx;
    f.pulse_us = pulse_us;
    return f;
}

static Fixture at_start(const Fixture& fx, uint32_t start) {
    Fixture f = fx;
    f.start = start;
    return f;
}

/* The strict erase: no violation, no error, every byte FFh. */
static void strict_erase(const Fixture& fx, uint16_t rail_mv = 0) {
    Eprom27 chip(fx.spec);
    uint8_t rc = erase(chip, fx, rail_mv);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[fx.spec.size - 1]);
}

/* The guard of an erase: only the tracked rules break, the firmware reports
 * no error, and the regulator and every route are off at the end. erased:
 * the part is blank at the end. */
static void guard_erase(const Fixture& fx, const char* issues, const char* tracked, bool erased,
                        uint16_t rail_mv = 0) {
    Eprom27 chip(fx.spec);
    uint8_t rc = erase(chip, fx, rail_mv);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, tracked);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(erased ? 0xFF : 0x00, chip.mem[0], "the erase result");
    TEST_ASSERT_FALSE_MESSAGE(hv_on_at_end(), "the erase switches the regulator and every route off");
}

/* The bytes of every MSG_DATA_CHUNK frame of a CMD_READ, in order. */
static std::vector<uint8_t> read_back() {
    std::vector<uint8_t> ids = sent_ids();
    std::vector<std::vector<uint8_t>> params;
    captured_frame_params(&params);
    std::vector<uint8_t> out;
    for (size_t i = 0; i < ids.size() && i < params.size(); i++) {
        if (ids[i] == MSG_DATA_CHUNK) {
            out.insert(out.end(), params[i].begin(), params[i].end());
        }
    }
    return out;
}

/* A read of page 7 (0x1C000-0x1FFFF): page 7 holds pattern(), page 0 11h.
 * Returns the first byte read at 0x1FF00. */
static uint8_t read_page_7(Eprom27& chip, const Fixture& fx, uint8_t* rc) {
    for (uint32_t i = 0; i < 16; i++) {
        chip.mem[0x1FF00 + i] = pattern(i);
        chip.mem[0x3F00 + i] = 0x11;
    }
    captured_frames.clear();
    firestarter_handle_t h = command(chip, fx, CMD_READ);
    *rc = run(&h, 0x1FF00, nullptr, 0);
    const std::vector<uint8_t> data = read_back();
    TEST_ASSERT_TRUE_MESSAGE(data.size() >= 16, ids_text().c_str());
    return data[0];
}

/* Memory_Datasheets/19/27011.pdf p.7 Table 1, p.8 Table 2: the address pins are A0-A13 of the
 * page that the page register holds. A read of page 7 needs a page-select
 * write of 7 first. */
static void strict_read_page_7(const Fixture& fx) {
    Eprom27 chip(fx.spec);
    uint8_t rc;
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(0), read_page_7(chip, fx, &rc), "the byte of page 7");
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
}

/* Guard: the read breaks no rule and ends without an error. */
static void guard_read_page_7(const Fixture& fx) {
    Eprom27 chip(fx.spec);
    uint8_t rc;
    read_page_7(chip, fx, &rc);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_PAGE, "");
    DS_ASSERT_OK(rc);
}

#define R_PAGED "/PGM already low when /CE falls; verify with VPP off; tDH 2 us"

/* Memory_Datasheets/19/27011.pdf p.10 Figure 4 (Quick-Pulse: 100 us /PGM pulses with /CE low,
 * at most 25, VCC 6.25 V, VPP 12.75 V; then all bytes at VCC = VPP = 5 V),
 * p.11. The write is in page 0. */
void test_27011_write(void) {
    DS_KNOWN_FAILURE(I_PGM " " I_HOLD, R_PAGED);
    strict_write(I27011);
}
void test_27011_write_breaks_only_tracked_rules(void) {
    guard_write_fails(I27011, I_PGM " " I_HOLD, K_PGM " " K_HOLD);
}
void test_27011_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, R_VCC);
    hardware_write(I27011);
}
/* p.8 Table 2: a write in page 7 needs the page-select write of 7. */
void test_27011_write_in_page_7(void) {
    DS_KNOWN_FAILURE(I_PAGE " " I_PGM " " I_HOLD, "no page-select write; " R_PAGED);
    strict_write(at_start(I27011, 0x1FF00));
}
void test_27011_read_in_page_7(void) {
    DS_KNOWN_FAILURE(I_PAGE, "no page-select write: the read is in page 0");
    strict_read_page_7(I27011);
}
void test_27011_read_in_page_7_breaks_only_tracked_rules(void) {
    guard_read_page_7(I27011);
}
/* Memory_Datasheets/19/27011.pdf p.7, p.9: A9 at VID 11.5-12.5 V, codes 89h 85h. */
void test_27011_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_CHIPID, R_CHIPID);
    strict_chip_id(I27011, 0x8985);
}
void test_27011_check_chip_id_breaks_only_tracked_rules(void) {
    guard_chip_id(I27011, 0x8985, I_CHIPID, K_CHIPID, true);
}

/* Memory_Datasheets/19/AT27C011.pdf p.7 (Rapid Programming: one 100 us PGM/WE pulse per
 * address, then a verify and up to 10 more pulses, VCC 6.5 V, VPP 13 V), p.6. */
void test_at27c011_write(void) {
    DS_KNOWN_FAILURE(I_PGM " " I_HOLD " " I_INTEL, R_PAGED "; 25 pulses, the algorithm allows 11");
    strict_write(AT27C011);
}
void test_at27c011_write_breaks_only_tracked_rules(void) {
    guard_write_fails(AT27C011, I_PGM " " I_HOLD " " I_INTEL, K_PGM " " K_HOLD " " K_INTEL);
}
void test_at27c011_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, R_VCC);
    hardware_write(AT27C011);
}
void test_at27c011_write_in_page_7(void) {
    DS_KNOWN_FAILURE(I_PAGE " " I_PGM " " I_HOLD " " I_INTEL, "no page-select write; " R_PAGED);
    strict_write(at_start(AT27C011, 0x1FF00));
}
void test_at27c011_read_in_page_7(void) {
    DS_KNOWN_FAILURE(I_PAGE, "no page-select write: the read is in page 0");
    strict_read_page_7(AT27C011);
}
void test_at27c011_read_in_page_7_breaks_only_tracked_rules(void) {
    guard_read_page_7(AT27C011);
}
/* Memory_Datasheets/19/AT27C011.pdf p.2, p.7: codes 1Eh 85h. */
void test_at27c011_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_CHIPID, R_CHIPID);
    strict_chip_id(AT27C011, 0x1E85);
}
void test_at27c011_check_chip_id_breaks_only_tracked_rules(void) {
    guard_chip_id(AT27C011, 0x1E85, I_CHIPID, K_CHIPID, true);
}

/* Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.20-22 (one 20-30 us pulse per byte at VPP
 * 12 V, no verify between pulses, then the compare of all bytes), p.11. The
 * row is erasable, so the write erases first: p.17-19, one 100-500 ms pulse
 * with VPP and A9 at 12 V, then every byte FFh. */
#define R_SST "database pulse 50 us; VPP and A9 fall with the erase pulse; no erase verify; tAH and tDH 1 us"
#define I_SST I_SSTDB " " I_ERASE2 " " I_ERASE " " I_HOLD
#define K_SST K_SSTDB " " K_ERASE2 " " K_ERASE_V " " K_HOLD " " K_HOLD_A
#define I_SST_PGM I_SST " " I_PGM
#define K_SST_PGM K_SST " " K_PGM

void test_sst27sf256_write(void) {
    DS_KNOWN_FAILURE(I_SST, R_SST);
    strict_write(SST27SF256);
}
void test_sst27sf256_write_breaks_only_tracked_rules(void) {
    guard_write_fails(SST27SF256, I_SST, K_SST);
}
/* Guard: the write with 25 us pulses, the pulse that the database issue
 * asks for, so that the waveform stays covered. */
void test_sst27sf256_write_at_25us_breaks_only_tracked_rules(void) {
    guard_write_ok(with_pulse(SST27SF256, 25), I_ERASE2 " " I_ERASE " " I_HOLD,
                   K_ERASE2 " " K_ERASE_V " " K_HOLD " " K_HOLD_A);
}
/* p.2, p.7: A9 at VH 11.4-12.6 V, VPP at VDD or VSS, codes BFh A3h. */
void test_sst27sf256_check_chip_id(void) {
    strict_chip_id(SST27SF256, 0xBFA3);
}
void test_sst27sf256_erase(void) {
    DS_KNOWN_FAILURE(I_ERASE2 " " I_ERASE, "VPP and A9 fall with the erase pulse; no erase verify");
    strict_erase(SST27SF256);
}
void test_sst27sf256_erase_breaks_only_tracked_rules(void) {
    guard_erase(SST27SF256, I_ERASE2 " " I_ERASE, K_ERASE2 " " K_ERASE_V, true);
}

void test_sst27sf512_write(void) {
    DS_KNOWN_FAILURE(I_SST, R_SST);
    strict_write(SST27SF512);
}
void test_sst27sf512_write_breaks_only_tracked_rules(void) {
    guard_write_fails(SST27SF512, I_SST, K_SST);
}
void test_sst27sf512_write_at_25us_breaks_only_tracked_rules(void) {
    guard_write_ok(with_pulse(SST27SF512, 25), I_ERASE2 " " I_ERASE " " I_HOLD,
                   K_ERASE2 " " K_ERASE_V " " K_HOLD " " K_HOLD_A);
}
void test_sst27sf512_check_chip_id(void) {
    strict_chip_id(SST27SF512, 0xBFA4);
}
void test_sst27sf512_erase(void) {
    DS_KNOWN_FAILURE(I_ERASE2 " " I_ERASE, "VPP and A9 fall with the erase pulse; no erase verify");
    strict_erase(SST27SF512);
}
void test_sst27sf512_erase_breaks_only_tracked_rules(void) {
    guard_erase(SST27SF512, I_ERASE2 " " I_ERASE, K_ERASE2 " " K_ERASE_V, true);
}

/* p.22: the pulse is on PGM# with CE# low TCES before and TCEH after. The
 * erase (p.19) is a PGM# pulse too. */
void test_sst27sf010_write(void) {
    DS_KNOWN_FAILURE(I_SST_PGM, R_SST "; /PGM already low when /CE falls");
    strict_write(SST27SF010);
}
void test_sst27sf010_write_breaks_only_tracked_rules(void) {
    guard_write_fails(SST27SF010, I_SST_PGM, K_SST_PGM);
}
void test_sst27sf010_write_at_25us_breaks_only_tracked_rules(void) {
    guard_write_fails(with_pulse(SST27SF010, 25), I_SST_PGM, K_SST_PGM);
}
void test_sst27sf010_check_chip_id(void) {
    strict_chip_id(SST27SF010, 0xBFA5);
}
void test_sst27sf010_erase(void) {
    DS_KNOWN_FAILURE(I_ERASE2 " " I_PGM " " I_ERASE, "a /CE pulse with /PGM low; VPP and A9 fall with it; no erase verify");
    strict_erase(SST27SF010);
}
void test_sst27sf010_erase_breaks_only_tracked_rules(void) {
    guard_erase(SST27SF010, I_ERASE2 " " I_PGM " " I_ERASE, K_ERASE2 " " K_PGM " " K_ERASE_V, false);
}

void test_sst27sf020_write(void) {
    DS_KNOWN_FAILURE(I_SST_PGM, R_SST "; /PGM already low when /CE falls");
    strict_write(SST27SF020);
}
void test_sst27sf020_write_breaks_only_tracked_rules(void) {
    guard_write_fails(SST27SF020, I_SST_PGM, K_SST_PGM);
}
void test_sst27sf020_check_chip_id(void) {
    strict_chip_id(SST27SF020, 0xBFA6);
}
void test_sst27sf020_erase(void) {
    DS_KNOWN_FAILURE(I_ERASE2 " " I_PGM " " I_ERASE, "a /CE pulse with /PGM low; VPP and A9 fall with it; no erase verify");
    strict_erase(SST27SF020);
}
void test_sst27sf020_erase_breaks_only_tracked_rules(void) {
    guard_erase(SST27SF020, I_ERASE2 " " I_PGM " " I_ERASE, K_ERASE2 " " K_PGM " " K_ERASE_V, false);
}

/* Memory_Datasheets/25/MX26C1000A.pdf p.4-6: VPP 12.5-13.0 V (p.9). The firmware programs at
 * VCC 5 V: that is the On-Board algorithm (p.4 Figure 1: 25 us pulses, at
 * most 20, one 25 us overprogram pulse, then all bytes at VCC = VPP = 5 V).
 * The erase (p.6): PROGRAM ALL 0, 0.5 s pulses with A9 = VPP = 12.75 V, an
 * erase verify at VPP 12.75 V after each, and one more pulse at the end. */
#define R_MXDB "database VPP 12 V, the part needs 12.5-13.0 V"
#define R_MX_WRITE "erase pulse 100 ms, no PROGRAM ALL 0, no erase verify; verify with VPP off; reads with pin 1 at 0 V; no overprogram pulse; tDH 2 us"
#define I_MX1_WRITE I_ERASE2 " " I_ERASE " " I_P1READ " " I_PGM " " I_HOLD " " I_INTEL
#define K_MX1_WRITE K_ERASE2 " " K_ERASE_V " " K_P1READ " " K_VERIFY " " K_HOLD " " K_INTEL

void test_mx26c1000_write(void) {
    DS_KNOWN_FAILURE(I_MXDB " " I_P1READ, R_MXDB);
    strict_write(MX26C1000);
}
void test_mx26c1000_write_breaks_only_tracked_rules(void) {
    guard_write_fails(MX26C1000, I_MXDB " " I_P1READ, K_MXDB " " K_P1READ);
}
/* Guard: the write at 12.75 V, the rail that the database issue asks for. */
void test_mx26c1000_write_at_12v75_breaks_only_tracked_rules(void) {
    guard_write_ok(MX26C1000, I_MX1_WRITE, K_MX1_WRITE, 12750);
}
/* p.2, p.4: A9 at VH, VPP = VCC, codes C2h D2h. */
void test_mx26c1000_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_IDVPP, "pin 1 at 0 V, the identifier needs VPP = VCC");
    strict_chip_id(MX26C1000, 0xC2D2);
}
void test_mx26c1000_check_chip_id_breaks_only_tracked_rules(void) {
    guard_chip_id(MX26C1000, 0xC2D2, I_IDVPP, K_IDVPP, true);
}
void test_mx26c1000_erase(void) {
    DS_KNOWN_FAILURE(I_MXDB " " I_ERASE2 " " I_ERASE, R_MXDB "; erase pulse 100 ms; no erase verify");
    strict_erase(MX26C1000);
}
void test_mx26c1000_erase_breaks_only_tracked_rules(void) {
    guard_erase(MX26C1000, I_MXDB, K_MXDB, false);
}
void test_mx26c1000_erase_at_12v75_breaks_only_tracked_rules(void) {
    guard_erase(MX26C1000, I_ERASE2 " " I_ERASE, K_ERASE2 " " K_ERASE_V, false, 12750);
}

/* Memory_Datasheets/25/MX26C4000B.pdf p.6 (100 us /CE pulses with /OE at VIH, VCC 6.25 V, at most
 * 25; then all bytes at 6 V and 4.2 V), p.13. The erase (p.7, p.12): A9 =
 * VPP = 12.5 V, VCC 5 V, 500 ms /CE pulses, an erase verify at VPP 12.5 V
 * after each, at most 10. */
#define I_MX4_WRITE I_ERASE2 " " I_ERASE " " I_P1READ " " I_CONT " " I_PGM " " I_HOLD
#define K_MX4_WRITE K_ERASE2 " " K_ERASE_V " " K_P1READ " " K_CONT " " K_VERIFY " " K_HOLD

void test_mx26c4000_write(void) {
    DS_KNOWN_FAILURE(I_MXDB " " I_P1READ, R_MXDB);
    strict_write(MX26C4000);
}
void test_mx26c4000_write_breaks_only_tracked_rules(void) {
    guard_write_fails(MX26C4000, I_MXDB " " I_P1READ, K_MXDB " " K_P1READ);
}
void test_mx26c4000_write_at_12v75_breaks_only_tracked_rules(void) {
    guard_write_ok(MX26C4000, I_MX4_WRITE, K_MX4_WRITE, 12750);
}
/* p.9, p.13: VCC 6.25 V, final check at 6 V and 4.2 V. HARDWARE. At 12.75 V:
 * at 12 V no pulse programs. */
void test_mx26c4000_write_at_the_datasheet_vcc(void) {
    DS_KNOWN_FAILURE(I_VCC, R_VCC);
    hardware_write(MX26C4000, 12750);
}
/* p.3, p.5: A9 at VID, VPP = VPPL, codes C2h C0h. */
void test_mx26c4000_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_IDVPP, "pin 1 at 0 V, the identifier needs VPP = VCC");
    strict_chip_id(MX26C4000, 0xC2C0);
}
void test_mx26c4000_check_chip_id_breaks_only_tracked_rules(void) {
    guard_chip_id(MX26C4000, 0xC2C0, I_IDVPP, K_IDVPP, true);
}
void test_mx26c4000_erase(void) {
    DS_KNOWN_FAILURE(I_MXDB " " I_ERASE2 " " I_ERASE, R_MXDB "; erase pulse 100 ms; A9 falls with the pulse; no erase verify");
    strict_erase(MX26C4000);
}
void test_mx26c4000_erase_breaks_only_tracked_rules(void) {
    guard_erase(MX26C4000, I_MXDB, K_MXDB, false);
}
void test_mx26c4000_erase_at_12v5_breaks_only_tracked_rules(void) {
    guard_erase(MX26C4000, I_ERASE2 " " I_ERASE, K_ERASE2 " " K_ERASE_V, false, 12500);
}

/* ---- MX26C2000B (the MX26C2000 row): a command-register part ------------ */

/* Memory_Datasheets/25/MX26C2000B.pdf p.3-8, p.13: the 28F010 command set with VPP at VPPH
 * (12.5-13.0 V, p.10): 40H, the address and the data, 10 us, C0H, 6 us, a
 * read, at most 25 pulses; the erase 20H 20H, 100 ms, A0H, 6 us, a read, at
 * most 30. The row uses protocol 0x08 (27C pulses). */
static firestarter_handle_t mx2000_command(QuickPulse28F& chip, uint8_t cmd, uint16_t rail_mv) {
    attach(&chip, BUS_27C020, VPP_ON_PIN_1);
    firestarter_handle_t h = make_handle(PROTO_EPROM_32PIN, cmd, 32, 0x40000, BUS_27C020, DB_FLAGS_ERASABLE);
    h.vpp_mv = rail_mv;
    h.pulse_delay = 100;
    return h;
}

static uint8_t mx2000_write(QuickPulse28F& chip, uint16_t rail_mv = 12000) {
    firestarter_handle_t h = mx2000_command(chip, CMD_WRITE, rail_mv);
    return write_pattern(&h, 0x3FF00, 16);
}

static uint8_t mx2000_erase(QuickPulse28F& chip, uint16_t rail_mv = 12000) {
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = mx2000_command(chip, CMD_ERASE, rail_mv);
    return run(&h, 0, nullptr, 0);
}

#define R_MX2000 "the row uses 27C pulses (0x08); the part needs the 28F010 commands at VPPH"
#define K_MX2000 "vpp_level"
#define K_MX2000_HV "reserved_command"

void test_mx26c2000_write(void) {
    DS_KNOWN_FAILURE(I_MXDB, R_MX2000);
    QuickPulse28F chip(mx26c2000b());
    uint8_t rc = mx2000_write(chip);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, 0x3FF00, 16);
}
/* Guard: at 12 V (below VPPH) every write breaks the VPP rule, nothing
 * programs, and the write fails. */
void test_mx26c2000_write_breaks_only_tracked_rules(void) {
    QuickPulse28F chip(mx26c2000b());
    uint8_t rc = mx2000_write(chip);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_MXDB, K_MX2000);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x3FF00]);
    TEST_ASSERT_FALSE_MESSAGE(hv_on_at_end(), "the failure path switches the regulator and every route off");
}
/* Guard: at 12.75 V the part decodes the 27C data as commands. */
void test_mx26c2000_write_at_12v75_breaks_only_tracked_rules(void) {
    QuickPulse28F chip(mx26c2000b());
    uint8_t rc = mx2000_write(chip, 12750);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_MXDB, K_MX2000_HV);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
}
/* p.4, p.5: A9 at VID 12.0 V +- 0.5 V with VPP = VPPL, codes C2h C3h. */
void test_mx26c2000_check_chip_id(void) {
    QuickPulse28F chip(mx26c2000b());
    firestarter_handle_t h = mx2000_command(chip, CMD_CHECK_CHIP_ID, 12000);
    h.chip_id = 0xC2C3;
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
}
void test_mx26c2000_erase(void) {
    DS_KNOWN_FAILURE(I_MXDB, R_MX2000);
    QuickPulse28F chip(mx26c2000b());
    uint8_t rc = mx2000_erase(chip);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
}
/* Guard: the erase writes one byte at 12 V. It breaks the VPP rule, the
 * part stays as it was, and the firmware reports no error. */
void test_mx26c2000_erase_breaks_only_tracked_rules(void) {
    QuickPulse28F chip(mx26c2000b());
    uint8_t rc = mx2000_erase(chip);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_MXDB, K_MX2000);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_EQUAL_HEX8(0x00, chip.mem[0]);
    TEST_ASSERT_FALSE_MESSAGE(hv_on_at_end(), "the erase switches the regulator and every route off");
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
    RUN_TEST(test_am27c256_write);
    RUN_TEST(test_am27c256_write_breaks_only_tracked_rules);
    RUN_TEST(test_am27c256_write_at_the_datasheet_vcc);
    RUN_TEST(test_am27c256_check_chip_id);
    RUN_TEST(test_am27c256_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_m27c256b_write);
    RUN_TEST(test_m27c256b_write_breaks_only_tracked_rules);
    RUN_TEST(test_m27c256b_write_at_the_datasheet_vcc);
    RUN_TEST(test_m27c256b_check_chip_id);
    RUN_TEST(test_m27c256b_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_m27c256b_2_check_chip_id);
    RUN_TEST(test_m27c256b_2_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_am27c128_write);
    RUN_TEST(test_am27c128_write_breaks_only_tracked_rules);
    RUN_TEST(test_am27c128_write_at_the_datasheet_vcc);
    RUN_TEST(test_am27c128_check_chip_id);
    RUN_TEST(test_am27c128_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_am27c64_write);
    RUN_TEST(test_am27c64_write_breaks_only_tracked_rules);
    RUN_TEST(test_am27c64_write_at_the_datasheet_vcc);
    RUN_TEST(test_am27c64_check_chip_id);
    RUN_TEST(test_am27c64_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_2764_write);
    RUN_TEST(test_2764_write_breaks_only_tracked_rules);
    RUN_TEST(test_2764_write_at_21v_breaks_only_tracked_rules);
    RUN_TEST(test_2764_write_at_the_datasheet_vcc);
    RUN_TEST(test_2764_check_chip_id);
    RUN_TEST(test_2764_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_27128_write);
    RUN_TEST(test_27128_write_breaks_only_tracked_rules);
    RUN_TEST(test_27128_write_at_21v_breaks_only_tracked_rules);
    RUN_TEST(test_27128_write_at_the_datasheet_vcc);
    RUN_TEST(test_upd2764_write);
    RUN_TEST(test_upd2764_write_breaks_only_tracked_rules);
    RUN_TEST(test_upd2764_write_at_21v_breaks_only_tracked_rules);
    RUN_TEST(test_upd2764_write_at_the_datasheet_vcc);
    RUN_TEST(test_am27c080_write);
    RUN_TEST(test_am27c080_write_breaks_only_tracked_rules);
    RUN_TEST(test_am27c080_write_at_the_datasheet_vcc);
    RUN_TEST(test_am27c080_check_chip_id);
    RUN_TEST(test_am27c080_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_m27c801_write);
    RUN_TEST(test_m27c801_write_breaks_only_tracked_rules);
    RUN_TEST(test_m27c801_write_at_the_datasheet_vcc);
    RUN_TEST(test_m27c801_check_chip_id);
    RUN_TEST(test_m27c801_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_am27c020_write);
    RUN_TEST(test_am27c020_write_breaks_only_tracked_rules);
    RUN_TEST(test_am27c020_write_at_the_datasheet_vcc);
    RUN_TEST(test_am27c020_check_chip_id);
    RUN_TEST(test_am27c020_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_mx27c1000a_write);
    RUN_TEST(test_mx27c1000a_write_breaks_only_tracked_rules);
    RUN_TEST(test_mx27c1000a_write_at_the_datasheet_vcc);
    RUN_TEST(test_mx27c1000a_check_chip_id);
    RUN_TEST(test_mx27c1000a_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_mx27c4000a_write);
    RUN_TEST(test_mx27c4000a_write_breaks_only_tracked_rules);
    RUN_TEST(test_mx27c4000a_write_at_the_datasheet_vcc);
    RUN_TEST(test_mx27c4000a_check_chip_id);
    RUN_TEST(test_mx27c4000a_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_27011_write);
    RUN_TEST(test_27011_write_breaks_only_tracked_rules);
    RUN_TEST(test_27011_write_at_the_datasheet_vcc);
    RUN_TEST(test_27011_write_in_page_7);
    RUN_TEST(test_27011_read_in_page_7);
    RUN_TEST(test_27011_read_in_page_7_breaks_only_tracked_rules);
    RUN_TEST(test_27011_check_chip_id);
    RUN_TEST(test_27011_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_at27c011_write);
    RUN_TEST(test_at27c011_write_breaks_only_tracked_rules);
    RUN_TEST(test_at27c011_write_at_the_datasheet_vcc);
    RUN_TEST(test_at27c011_write_in_page_7);
    RUN_TEST(test_at27c011_read_in_page_7);
    RUN_TEST(test_at27c011_read_in_page_7_breaks_only_tracked_rules);
    RUN_TEST(test_at27c011_check_chip_id);
    RUN_TEST(test_at27c011_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_sst27sf256_write);
    RUN_TEST(test_sst27sf256_write_breaks_only_tracked_rules);
    RUN_TEST(test_sst27sf256_write_at_25us_breaks_only_tracked_rules);
    RUN_TEST(test_sst27sf256_check_chip_id);
    RUN_TEST(test_sst27sf256_erase);
    RUN_TEST(test_sst27sf256_erase_breaks_only_tracked_rules);
    RUN_TEST(test_sst27sf512_write);
    RUN_TEST(test_sst27sf512_write_breaks_only_tracked_rules);
    RUN_TEST(test_sst27sf512_write_at_25us_breaks_only_tracked_rules);
    RUN_TEST(test_sst27sf512_check_chip_id);
    RUN_TEST(test_sst27sf512_erase);
    RUN_TEST(test_sst27sf512_erase_breaks_only_tracked_rules);
    RUN_TEST(test_sst27sf010_write);
    RUN_TEST(test_sst27sf010_write_breaks_only_tracked_rules);
    RUN_TEST(test_sst27sf010_write_at_25us_breaks_only_tracked_rules);
    RUN_TEST(test_sst27sf010_check_chip_id);
    RUN_TEST(test_sst27sf010_erase);
    RUN_TEST(test_sst27sf010_erase_breaks_only_tracked_rules);
    RUN_TEST(test_sst27sf020_write);
    RUN_TEST(test_sst27sf020_write_breaks_only_tracked_rules);
    RUN_TEST(test_sst27sf020_check_chip_id);
    RUN_TEST(test_sst27sf020_erase);
    RUN_TEST(test_sst27sf020_erase_breaks_only_tracked_rules);
    RUN_TEST(test_mx26c1000_write);
    RUN_TEST(test_mx26c1000_write_breaks_only_tracked_rules);
    RUN_TEST(test_mx26c1000_write_at_12v75_breaks_only_tracked_rules);
    RUN_TEST(test_mx26c1000_check_chip_id);
    RUN_TEST(test_mx26c1000_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_mx26c1000_erase);
    RUN_TEST(test_mx26c1000_erase_breaks_only_tracked_rules);
    RUN_TEST(test_mx26c1000_erase_at_12v75_breaks_only_tracked_rules);
    RUN_TEST(test_mx26c4000_write);
    RUN_TEST(test_mx26c4000_write_breaks_only_tracked_rules);
    RUN_TEST(test_mx26c4000_write_at_12v75_breaks_only_tracked_rules);
    RUN_TEST(test_mx26c4000_write_at_the_datasheet_vcc);
    RUN_TEST(test_mx26c4000_check_chip_id);
    RUN_TEST(test_mx26c4000_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_mx26c4000_erase);
    RUN_TEST(test_mx26c4000_erase_breaks_only_tracked_rules);
    RUN_TEST(test_mx26c4000_erase_at_12v5_breaks_only_tracked_rules);
    RUN_TEST(test_mx26c2000_write);
    RUN_TEST(test_mx26c2000_write_breaks_only_tracked_rules);
    RUN_TEST(test_mx26c2000_write_at_12v75_breaks_only_tracked_rules);
    RUN_TEST(test_mx26c2000_check_chip_id);
    RUN_TEST(test_mx26c2000_erase);
    RUN_TEST(test_mx26c2000_erase_breaks_only_tracked_rules);
    return UNITY_END();
}
