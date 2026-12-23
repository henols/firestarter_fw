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
 * the datasheet requires. Every voltage is correct: a pin is at LOGIC_LOW,
 * LOGIC_HIGH, VPP or VPE, and the latch bits select the level of the rail
 * (_shared/ds_socket.h). The clock checks only minimum times.
 *
 * A datasheet rule is a hard rule: a test that the firmware fails is a known
 * failure with its GitHub issue, and its assertions stay strict. A HARDWARE
 * rule (a level that the shield cannot make or cannot route to the pin) is a
 * warning: the test prints it and passes.
 */

#include "../_shared/ds_harness.h"
#include "../_shared/host_pin_maps.h"
#include "../_shared/ds_models/eprom27_parts.h"
#include "../_shared/ds_models/intel28f_parts.h"

using namespace ds;

/* A part as the host sends it: the protocol, the socket and the pin map of
 * its database row (HOST_<part>, _shared/host_pin_maps.h; the model is wired
 * from the datasheet pinout of the spec, ds::wiring), the database VPP
 * (chip_database.json "vpp_mv": the firmware selects the rail level from it,
 * eprom.cpp eprom_hv_route_mask; the host has no chip-ID voltage for these
 * rows, so the chip-ID command also gets it), the pulse time, and where the
 * test writes start. */
struct Fixture {
    const EpromSpec& spec;
    uint8_t protocol;
    uint8_t pins;
    const bus_config_t& bus;
    uint16_t vpp_mv;
    uint32_t pulse_us;
    uint32_t start;
    uint16_t db_flags; /* the flags of the database row (ds_harness.h) */
    uint32_t row_size; /* the size of the database row */
};

static const Fixture M27C512 = {m27c512(), PROTO_EPROM_28PIN, HOST_M27C512.pins, HOST_M27C512.bus, 13000, 100, 0x1000, DB_FLAGS_NONE, HOST_M27C512.size};
static const Fixture M27C1001 = {m27c1001(), PROTO_EPROM_32PIN, HOST_M27C1001.pins, HOST_M27C1001.bus, 13000, 100, 0x1FF00, DB_FLAGS_NONE, HOST_M27C1001.size};
static const Fixture I2764A = {i2764a(), PROTO_EPROM_28PIN, HOST_I2764A.pins, HOST_I2764A.bus, 12000, 1000, 0x0100, DB_FLAGS_NONE, HOST_I2764A.size};
/* The W27C512 row has no erase voltage (firestarter_app database.py
 * operation-voltages): the erase command also gets the database VPP. */
static const Fixture W27C512 = {w27c512(), PROTO_EPROM_28PIN, HOST_W27C512.pins, HOST_W27C512.bus, 12000, 100, 0, DB_FLAGS_ERASABLE, HOST_W27C512.size};

/* The parts of Memory_Datasheets/ folders 18, 20, 21, 23, 24 and 26 with
 * their database rows (chip_database.json). The writes start near the top of
 * the part, so the highest address lines change. */
static const Fixture AM27C256 = {am27c256(), PROTO_EPROM_28PIN, HOST_AM27C256.pins, HOST_AM27C256.bus, 13000, 100, 0x7F00, DB_FLAGS_NONE, HOST_AM27C256.size};
static const Fixture M27C256B = {m27c256b(), PROTO_EPROM_28PIN, HOST_M27C256B.pins, HOST_M27C256B.bus, 13000, 100, 0x7F00, DB_FLAGS_NONE, HOST_M27C256B.size};
static const Fixture AM27C128 = {am27c128(), PROTO_EPROM_28PIN, HOST_AM27C128.pins, HOST_AM27C128.bus, 13000, 100, 0x3F00, DB_FLAGS_NONE, HOST_AM27C128.size};
static const Fixture AM27C64 = {am27c64(), PROTO_EPROM_28PIN, HOST_AM27C64.pins, HOST_AM27C64.bus, 13000, 100, 0x1F00, DB_FLAGS_NONE, HOST_AM27C64.size};
static const Fixture I2764 = {i2764(), PROTO_EPROM_28PIN, HOST_I2764.pins, HOST_I2764.bus, 18000, 1000, 0x1F00, DB_FLAGS_NONE, HOST_I2764.size};
static const Fixture I27128 = {i27128(), PROTO_EPROM_28PIN, HOST_I27128.pins, HOST_I27128.bus, 18000, 1000, 0x3F00, DB_FLAGS_NONE, HOST_I27128.size};
static const Fixture UPD2764 = {upd2764(), PROTO_EPROM_28PIN, HOST_UPD2764.pins, HOST_UPD2764.bus, 18000, 1000, 0x1F00, DB_FLAGS_NONE, HOST_UPD2764.size};
static const Fixture AM27C080 = {am27c080(), PROTO_EPROM_32PIN, HOST_AM27C080.pins, HOST_AM27C080.bus, 13000, 100, 0xFFF00, DB_FLAGS_NONE, HOST_AM27C080.size};
static const Fixture M27C801 = {m27c801(), PROTO_EPROM_32PIN, HOST_M27C801.pins, HOST_M27C801.bus, 13000, 50, 0xFFF00, DB_FLAGS_NONE, HOST_M27C801.size};
static const Fixture AM27C020 = {am27c020(), PROTO_EPROM_32PIN, HOST_AM27C020.pins, HOST_AM27C020.bus, 13000, 100, 0x3FF00, DB_FLAGS_NONE, HOST_AM27C020.size};
static const Fixture MX27C1000A = {mx27c1000a(), PROTO_EPROM_32PIN, HOST_MX27C1000A.pins, HOST_MX27C1000A.bus, 13000, 10, 0x1FF00, DB_FLAGS_NONE, HOST_MX27C1000A.size};
static const Fixture MX27C4000A = {mx27c4000a(), PROTO_EPROM_32PIN, HOST_MX27C4000A.pins, HOST_MX27C4000A.bus, 13000, 10, 0x7FF00, DB_FLAGS_NONE, HOST_MX27C4000A.size};
/* Memory_Datasheets/ folders 19, 22 and 25. The DIP28_27011 map has no line for the page. */
static const Fixture I27011 = {i27011(), PROTO_EPROM_28PIN, HOST_I27011.pins, HOST_I27011.bus, 13000, 100, 0x3F00, DB_FLAGS_NONE, HOST_I27011.size};
static const Fixture AT27C011 = {at27c011(), PROTO_EPROM_28PIN, HOST_AT27C011.pins, HOST_AT27C011.bus, 13000, 100, 0x3F00, DB_FLAGS_NONE, HOST_AT27C011.size};
static const Fixture SST27SF256 = {sst27sf256(), PROTO_EPROM_28PIN, HOST_SST27SF256.pins, HOST_SST27SF256.bus, 12000, 50, 0x7F00, DB_FLAGS_ERASABLE, HOST_SST27SF256.size};
static const Fixture SST27SF512 = {sst27sf512(), PROTO_EPROM_28PIN, HOST_SST27SF512.pins, HOST_SST27SF512.bus, 12000, 50, 0xFF00, DB_FLAGS_ERASABLE, HOST_SST27SF512.size};
static const Fixture SST27SF010 = {sst27sf010(), PROTO_EPROM_32PIN, HOST_SST27SF010.pins, HOST_SST27SF010.bus, 12000, 50, 0x1FF00, DB_FLAGS_ERASABLE, HOST_SST27SF010.size};
static const Fixture SST27SF020 = {sst27sf020(), PROTO_EPROM_32PIN, HOST_SST27SF020.pins, HOST_SST27SF020.bus, 12000, 50, 0x3FF00, DB_FLAGS_ERASABLE, HOST_SST27SF020.size};
static const Fixture MX26C1000 = {mx26c1000a(), PROTO_EPROM_32PIN, HOST_MX26C1000.pins, HOST_MX26C1000.bus, 12000, 100, 0x1FF00, DB_FLAGS_ERASABLE, HOST_MX26C1000.size};
static const Fixture MX26C4000 = {mx26c4000b(), PROTO_EPROM_32PIN, HOST_MX26C4000.pins, HOST_MX26C4000.bus, 12000, 100, 0x7FF00, DB_FLAGS_ERASABLE, HOST_MX26C4000.size};

/* The issues of the known failures, the rule keys that each tracks, and the
 * reasons that more than one test gives. */
/* HARDWARE: PRESTO IIB MARGIN MODE needs A9 at VPE and VPP on G at the same
 * time, and the shield has one rail (M27C512, M27C801). A warning. */
#define I_MARGIN "#250"
#define I_HOLD "#251" /* data hold and VPP recovery after the pulse */
#define K_HOLD "tDH tVR"
#define I_PGM "#252" /* pulse on /CE with /PGM low (tCES); verify with VPP off (verify_mode) */
#define K_PGM "tCES verify_mode"
#define I_IDVPP "#254" /* identifier with VPP not at VCC: the Rev 2.x pin-1 node (HARDWARE) */
#define I_ERASE "#255" /* W27C512 erase pins and erase verify */
#define K_ERASE "erase_pins erase_verify"
#define K_VERIFY "verify_mode"
#define I_DB27 "#290" /* 2764 and M27C256B(2) rows: chip IDs that are not in the datasheet */
#define I_CONT "#291" /* 27256 kind: data driven with /OE low and VPP on */
#define K_CONT "bus_contention"
#define I_P1READ "#293" /* 32-pin VPP-on-pin-1 parts: reads in the write with pin 1 at 0 V */
#define K_P1READ "vpp_level"
#define I_INTEL "#289" /* 0x07: 25 pulses and no overprogram pulse; 2764 kind: 15, then 4X ms */
#define K_INTEL "max_pulses tOPW overprogram"
#define I_PAGE "#294" /* 27011, AT27C011: the page register is never written */
#define I_SSTDB "#295" /* SST27SF rows: pulse 50 us, TPW is 20-30 us */
#define K_SSTDB "tPW max_pulses"
#define I_MXDB "#296" /* the MX26C2000 row on a 27C protocol */
#define I_ERASE2 "#297" /* SST27SF, MX26C erase: HV off with the pulse, /CE pulse, 100 ms, no PROGRAM ALL 0 */
#define K_ERASE2 "tVPH tA9H tCEH tPWE preprogram"
#define K_ERASE_V "erase_verify erase_verify_mode"
#define K_HOLD_A "tAH"
#define I_PWR "#303" /* Rev 2.x: VCC of a 28-pin part rises with the first address of a command */
#define R_PUR "Rev 2.x: VCC rises with the first address, and the read comes before tPUR"
#define I_NEW_VPE "#310" /* 2764, 27128, uPD2764: the program pulse on the rail without the drop bit (VPE) */
#define R_M27C512 "tDH and tVR not guaranteed"
#define R_PGM "pulse on /CE with /PGM low; verify with VPP off; tDH not guaranteed"

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

/* ---- Scenarios. Each runs the real handler once. ------------------------ */

/* The model is wired as its datasheet pinout shows (ds::wiring), and the
 * firmware gets the bus of the row. */
static firestarter_handle_t command(Eprom27& chip, const Fixture& fx, uint8_t cmd) {
    attach(&chip, wiring(fx.spec, fx), fx.pins);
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

/* The erase of a part that holds 00h in every byte. */
static uint8_t erase(Eprom27& chip, const Fixture& fx) {
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, fx, CMD_ERASE);
    return run(&h, 0, nullptr, 0);
}

/* ---- M27C512 (0x07, PRESTO IIB) ----------------------------------------- */

/* M27C512.pdf p.7 Figure 4 (PRESTO IIB): SET MARGIN MODE, then 100 us pulses
 * on E with a verify after each, at most 25, then RESET MARGIN MODE and the
 * final check. p.16 Table 13: the AC programming times. */
void test_m27c512_write_with_presto_iib(void) {
    DS_KNOWN_FAILURE(I_HOLD, R_M27C512);
    Eprom27 chip(m27c512());
    uint8_t rc = write(chip, M27C512, 64);
    DS_WARN_HARDWARE_LIMITS(chip, I_MARGIN);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, 0x1000, 64);
}

/* M27C512.pdf p.7 Figure 4: a byte that needs three pulses gets a verify
 * after each and programs. */
void test_m27c512_byte_that_needs_three_pulses_programs(void) {
    DS_KNOWN_FAILURE(I_HOLD, R_M27C512);
    Eprom27 chip(m27c512());
    chip.pulses_needed[0x1003] = 3;
    uint8_t rc = write(chip, M27C512, 16);
    DS_WARN_HARDWARE_LIMITS(chip, I_MARGIN);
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
    DS_WARN_HARDWARE_LIMITS(chip, I_MARGIN);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_HOLD, K_HOLD);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, 0x1000, 16);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(3, chip.pulses[0x1003], "M27C512.pdf p.7 Figure 4: a verify after each pulse");
}

/* M27C512.pdf p.7 Figure 4: after 25 pulses with no good verify, FAIL. */
void test_m27c512_byte_that_never_programs_fails_after_25_pulses(void) {
    DS_KNOWN_FAILURE(I_HOLD, R_M27C512);
    Eprom27 chip(m27c512());
    chip.pulses_needed[0x1005] = 1000;
    uint8_t rc = write(chip, M27C512, 8);
    DS_WARN_HARDWARE_LIMITS(chip, I_MARGIN);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "M27C512.pdf p.7 Figure 4: FAIL after 25 pulses");
}

/* Guard (every CI): the same failure. Only the tracked rules break, and the
 * byte gets exactly 25 pulses before the flow ends at FAIL. */
void test_m27c512_failure_after_25_pulses_breaks_only_tracked_rules(void) {
    Eprom27 chip(m27c512());
    chip.pulses_needed[0x1005] = 1000;
    uint8_t rc = write(chip, M27C512, 8);
    DS_WARN_HARDWARE_LIMITS(chip, I_MARGIN);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_HOLD, K_HOLD);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "M27C512.pdf p.7 Figure 4: FAIL after 25 pulses");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(25, chip.pulses[0x1005], "M27C512.pdf p.7 Figure 4: exactly 25 pulses");
}


/* M27C512.pdf p.8 2.9 "Electronic Signature": A9 at VID 11.5-12.5 V
 * (p.14 Table 11), A0 selects the manufacturer (20h) or the device (3Dh)
 * code, all other address lines at VIL. */
void test_m27c512_check_chip_id(void) {
    Eprom27 chip(m27c512());
    uint8_t rc = chip_id(chip, M27C512, 0x203D);
    DS_ASSERT_NO_VIOLATIONS(chip);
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
 * pulses program nothing, so the flow ends at FAIL. */
void test_m27c1001_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(m27c1001());
    uint8_t rc = write(chip, M27C1001, 4);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_PGM " " I_HOLD, K_PGM " " K_HOLD);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
}


/* M27C1001.pdf p.10 2.9: A9 at VID 11.5-12.5 V with VPP = VCC. */
void test_m27c1001_check_chip_id(void) {
    Eprom27 chip(m27c1001());
    uint8_t rc = chip_id(chip, M27C1001, 0x2005);
    DS_WARN_HARDWARE_LIMITS(chip, I_IDVPP); /* Rev 2.x: pin 1 is VPE or 0 V */
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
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

/* Guard (every CI): the same write. Only the tracked rules break. The
 * pulses program nothing, so the flow ends at FAIL. */
void test_2764a_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(i2764a());
    chip.pulses_needed[0x0102] = 2;
    uint8_t rc = write(chip, I2764A, 4);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_PGM " " I_HOLD, K_PGM " " K_HOLD);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
}


/* ---- W27C512 (0x07, electrical erase) ----------------------------------- */

/* W27C512.pdf p.2 "Erase Mode", p.7 TPWE 95-105 ms and p.12 Smart Erase:
 * OE/VPP and A9 at 14 V, address pins low, data pins high, one CE low pulse,
 * then the erase verify of every byte. */
void test_w27c512_electrical_erase(void) {
    DS_KNOWN_FAILURE(I_ERASE, "data pins not high during the erase pulse; no erase verify");
    Eprom27 chip(w27c512());
    uint8_t rc = erase(chip, W27C512);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, chip.erases, "W27C512.pdf p.2: one erase pulse");
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0xFFFF]);
}


/* Guard (every CI): the same erase. Only the rules of I_ERASE break. The pulse
 * breaks erase_pins, so the model erases nothing (eprom27.h): the strict
 * test checks the result. */
void test_w27c512_erase_breaks_only_tracked_rules(void) {
    Eprom27 chip(w27c512());
    erase(chip, W27C512);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_ERASE, K_ERASE);
    TEST_ASSERT_TRUE_MESSAGE(chip.erase_pulses >= 1, "test check: the erase reached the part");
}


/* ---- The parts of Memory_Datasheets/ folders 18-26 ---------------------- */

/* The write of 16 bytes at the fixture's start; the fourth byte needs three
 * pulses (not on a part with one pulse per byte). */
static uint8_t part_write(Eprom27& chip, const Fixture& fx) {
    if (fx.spec.max_pulses != 1) { /* SST27SF: one pulse per byte */
        chip.pulses_needed[fx.start + 3] = 3;
    }
    return write(chip, fx, 16);
}

/* The strict write: no violation, the firmware reports no error, every byte
 * programs. */
static void strict_write(const Fixture& fx) {
    Eprom27 chip(fx.spec);
    uint8_t rc = part_write(chip, fx);
    DS_WARN_HARDWARE_LIMITS(chip, I_MARGIN); /* the only HARDWARE rule of a write: margin */
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, fx.start, 16);
}

/* The guard of a write that programs every byte. */
static void guard_write_ok(const Fixture& fx, const char* issues, const char* tracked) {
    Eprom27 chip(fx.spec);
    uint8_t rc = part_write(chip, fx);
    DS_WARN_HARDWARE_LIMITS(chip, I_MARGIN);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, tracked);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, fx.start, 16);
}

/* The guard of a write that fails: the pulses program nothing, so the flow
 * ends at FAIL. */
static void guard_write_fails(const Fixture& fx, const char* issues, const char* tracked) {
    Eprom27 chip(fx.spec);
    uint8_t rc = part_write(chip, fx);
    DS_WARN_HARDWARE_LIMITS(chip, I_MARGIN);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, tracked);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
}

static void strict_chip_id(const Fixture& fx, uint16_t id) {
    Eprom27 chip(fx.spec);
    uint8_t rc = chip_id(chip, fx, id);
    DS_WARN_HARDWARE_LIMITS(chip, I_IDVPP); /* the only HARDWARE rule of an identifier read: id_vpp */
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
}

/* The guard of a chip ID: only the tracked rules break. ok: the codes of
 * the datasheet are the codes of the row, so the check passes. Else the
 * check fails. */
static void guard_chip_id(const Fixture& fx, uint16_t id, const char* issues, const char* tracked, bool ok) {
    Eprom27 chip(fx.spec);
    uint8_t rc = chip_id(chip, fx, id);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, tracked);
    if (ok) {
        DS_ASSERT_OK(rc);
    } else {
        TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    }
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
/* Memory_Datasheets/18/AM27C256.pdf p.5, p.6: A9 at VH 11.5-12.5 V, codes 01h 10h. */
void test_am27c256_check_chip_id(void) {
    strict_chip_id(AM27C256, 0x0110);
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
/* Memory_Datasheets/18/M27C256B.pdf p.10, p.11 Table 3: A9 at VID, VCC = VPP = 5 V, codes 20h 8Dh. */
void test_m27c256b_check_chip_id(void) {
    strict_chip_id(M27C256B, 0x208D);
}
/* The ST M27C256B(2) row: chip ID 158Ch. Memory_Datasheets/18/M27C256B.pdf p.11 Table 3 gives
 * 20h 8Dh only. */
void test_m27c256b_2_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_DB27, "the row's chip ID 158Ch is not in the datasheet");
    strict_chip_id(M27C256B, 0x158C);
}
void test_m27c256b_2_check_chip_id_breaks_only_tracked_rules(void) {
    guard_chip_id(M27C256B, 0x158C, I_DB27, "", false);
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
void test_am27c128_check_chip_id(void) {
    strict_chip_id(AM27C128, 0x0116);
}

/* Memory_Datasheets/20/AM27C64.pdf p.5, p.6: as the AM27C128. */
void test_am27c64_write(void) {
    DS_KNOWN_FAILURE(I_PGM, "verify with VPP off");
    strict_write(AM27C64);
}
void test_am27c64_write_breaks_only_tracked_rules(void) {
    guard_write_ok(AM27C64, I_PGM, K_VERIFY);
}
void test_am27c64_check_chip_id(void) {
    strict_chip_id(AM27C64, 0x0115);
}

/* The rows have VPP 18 V, above the drop path (eprom.cpp
 * eprom_hv_route_mask), so the firmware programs on the rail without the
 * drop bit: VPE. */
#define R_INTEL "program pulses with VPP at VPE; " R_PGM "; 25 pulses and no 4X ms overprogram pulse"
#define I_W27 I_NEW_VPE " " I_PGM " " I_HOLD " " I_INTEL
#define K_W27 "mode " K_PGM " " K_HOLD " " K_INTEL

/* Memory_Datasheets/21/2764.pdf p.7 Figure 3, p.8 (inteligent Programming: VPP 21 V, VCC 6 V,
 * 1 ms /PGM pulses with /CE low, at most 15, a 4X ms overprogram pulse). */
void test_2764_write(void) {
    DS_KNOWN_FAILURE(I_W27, R_INTEL);
    strict_write(I2764);
}
void test_2764_write_breaks_only_tracked_rules(void) {
    guard_write_fails(I2764, I_W27, K_W27);
}
/* Memory_Datasheets/21/2764.pdf p.10: A9 at VID 11.5-12.5 V, codes 89h 02h. */
void test_2764_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_DB27, "the row's chip ID 8908h is not in the datasheet");
    strict_chip_id(I2764, 0x8908);
}
void test_2764_check_chip_id_breaks_only_tracked_rules(void) {
    guard_chip_id(I2764, 0x8908, I_DB27, "", false);
}

/* Memory_Datasheets/21/27128.pdf p.7 Figure 3, p.8: as the 2764. The extract has no identifier
 * codes: no chip ID test. */
void test_27128_write(void) {
    DS_KNOWN_FAILURE(I_W27, R_INTEL);
    strict_write(I27128);
}
void test_27128_write_breaks_only_tracked_rules(void) {
    guard_write_fails(I27128, I_W27, K_W27);
}

/* Memory_Datasheets/21/UPD2764.pdf p.1, p.3: VPP 21 V, high-speed mode at VCC 6 V. No identifier:
 * no chip ID test. */
void test_upd2764_write(void) {
    DS_KNOWN_FAILURE(I_W27, R_INTEL);
    strict_write(UPD2764);
}
void test_upd2764_write_breaks_only_tracked_rules(void) {
    guard_write_fails(UPD2764, I_W27, K_W27);
}

/* Memory_Datasheets/23/AM27C080.pdf p.6, p.7: 100 us /CE pulses with OE/VPP at 12.75 V, the verify
 * with OE/VPP at VIL. The write is at the top of the part (A19 = 1). A19 is on chip pin 1 and VPP
 * is on /OE, so no rail route connects to pin 1 (_shared/ds_socket.h). */
void test_am27c080_write(void) {
    strict_write(AM27C080);
}
void test_am27c080_check_chip_id(void) {
    strict_chip_id(AM27C080, 0x011C);
}

/* Memory_Datasheets/23/M27C801.pdf p.9 Figure 8 (PRESTO IIB: MARGIN MODE, 50 us /E pulses, at
 * most 25, CHECK ALL BYTES at 6 V and 4.2 V), p.8 Table 11. */
void test_m27c801_write(void) {
    DS_KNOWN_FAILURE(I_HOLD, R_M27C512);
    strict_write(M27C801);
}
void test_m27c801_write_breaks_only_tracked_rules(void) {
    guard_write_ok(M27C801, I_HOLD, K_HOLD);
}
void test_m27c801_check_chip_id(void) {
    strict_chip_id(M27C801, 0x2042);
}

/* Memory_Datasheets/24/AM27C020.pdf p.5, p.6: as the AM27C128, PGM# on pin 31. */
void test_am27c020_write(void) {
    DS_KNOWN_FAILURE(I_PGM, "verify with VPP off");
    strict_write(AM27C020);
}
void test_am27c020_write_breaks_only_tracked_rules(void) {
    guard_write_ok(AM27C020, I_PGM, K_VERIFY);
}
void test_am27c020_check_chip_id(void) {
    strict_chip_id(AM27C020, 0x0197);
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
/* Memory_Datasheets/26/MX27C1000A.pdf p.2, p.3: A9 at VH, VPP = VCC, codes C2h CAh. */
void test_mx27c1000a_check_chip_id(void) {
    strict_chip_id(MX27C1000A, 0xC2CA);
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
void test_mx27c4000a_check_chip_id(void) {
    strict_chip_id(MX27C4000A, 0xC2C0);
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
static void strict_erase(const Fixture& fx) {
    Eprom27 chip(fx.spec);
    uint8_t rc = erase(chip, fx);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[fx.spec.size - 1]);
}

/* The guard of an erase: only the tracked rules break. erased: the erase
 * works, so the flow ends at pass with the part blank. Else the strict test
 * checks the result. */
static void guard_erase(const Fixture& fx, const char* issues, const char* tracked, bool erased) {
    Eprom27 chip(fx.spec);
    uint8_t rc = erase(chip, fx);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, tracked);
    TEST_ASSERT_TRUE_MESSAGE(chip.erase_pulses >= 1, "test check: the erase reached the part");
    if (erased) {
        DS_ASSERT_OK(rc);
        TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
        TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[fx.spec.size - 1]);
    }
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
/* p.8 Table 2: a write in page 7 needs the page-select write of 7. */
void test_27011_write_in_page_7(void) {
    DS_KNOWN_FAILURE(I_PAGE " " I_PGM " " I_HOLD, "no page-select write; " R_PAGED);
    strict_write(at_start(I27011, 0x1FF00));
}
void test_27011_write_in_page_7_breaks_only_tracked_rules(void) {
    guard_write_fails(at_start(I27011, 0x1FF00), I_PAGE " " I_PGM " " I_HOLD, K_PGM " " K_HOLD);
}
/* Memory_Datasheets/19/27011.pdf p.7, p.9: A9 at VID 11.5-12.5 V, codes 89h 85h. */
void test_27011_check_chip_id(void) {
    strict_chip_id(I27011, 0x8985);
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
void test_at27c011_write_in_page_7(void) {
    DS_KNOWN_FAILURE(I_PAGE " " I_PGM " " I_HOLD " " I_INTEL, "no page-select write; " R_PAGED);
    strict_write(at_start(AT27C011, 0x1FF00));
}
void test_at27c011_write_in_page_7_breaks_only_tracked_rules(void) {
    guard_write_fails(at_start(AT27C011, 0x1FF00), I_PAGE " " I_PGM " " I_HOLD " " I_INTEL, K_PGM " " K_HOLD " " K_INTEL);
}
/* Memory_Datasheets/19/AT27C011.pdf p.2, p.7: codes 1Eh 85h. */
void test_at27c011_check_chip_id(void) {
    strict_chip_id(AT27C011, 0x1E85);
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
#define R_MX_WRITE "erase pulse 100 ms, no PROGRAM ALL 0, no erase verify; verify with VPP off; reads with pin 1 at 0 V; no overprogram pulse; tDH 2 us"
#define I_MX1_WRITE I_ERASE2 " " I_ERASE " " I_P1READ " " I_PGM " " I_HOLD " " I_INTEL
#define K_MX1_WRITE K_ERASE2 " " K_ERASE_V " " K_P1READ " " K_VERIFY " " K_HOLD " " K_INTEL

void test_mx26c1000_write(void) {
    DS_KNOWN_FAILURE(I_MX1_WRITE, R_MX_WRITE);
    strict_write(MX26C1000);
}
void test_mx26c1000_write_breaks_only_tracked_rules(void) {
    guard_write_ok(MX26C1000, I_MX1_WRITE, K_MX1_WRITE);
}
/* p.2, p.4: A9 at VH, VPP = VCC, codes C2h D2h. */
void test_mx26c1000_check_chip_id(void) {
    /* Rev 2.x: pin 1 is VPE or 0 V, a HARDWARE warning (I_IDVPP). On Rev 0/1
     * the read-high of A18 puts pin 1 at VCC through D33. */
    strict_chip_id(MX26C1000, 0xC2D2);
}
void test_mx26c1000_erase(void) {
    DS_KNOWN_FAILURE(I_ERASE2 " " I_ERASE, "erase pulse 100 ms; no PROGRAM ALL 0; no erase verify");
    strict_erase(MX26C1000);
}
void test_mx26c1000_erase_breaks_only_tracked_rules(void) {
    guard_erase(MX26C1000, I_ERASE2 " " I_ERASE, K_ERASE2 " " K_ERASE_V, false);
}

/* Memory_Datasheets/25/MX26C4000B.pdf p.6 (100 us /CE pulses with /OE at VIH, VCC 6.25 V, at most
 * 25; then all bytes at 6 V and 4.2 V), p.13. The erase (p.7, p.12): A9 =
 * VPP = 12.5 V, VCC 5 V, 500 ms /CE pulses, an erase verify at VPP 12.5 V
 * after each, at most 10. */
#define I_MX4_WRITE I_ERASE2 " " I_ERASE " " I_P1READ " " I_CONT " " I_PGM " " I_HOLD
#define K_MX4_WRITE K_ERASE2 " " K_ERASE_V " " K_P1READ " " K_CONT " " K_VERIFY " " K_HOLD
#define R_MX4_WRITE "erase pulse 100 ms, A9 falls with the pulse, no erase verify; reads with pin 1 at 0 V; data " \
                    "driven with /OE low and VPP on; verify with VPP off; tDH 2 us"

void test_mx26c4000_write(void) {
    DS_KNOWN_FAILURE(I_MX4_WRITE, R_MX4_WRITE);
    strict_write(MX26C4000);
}
void test_mx26c4000_write_breaks_only_tracked_rules(void) {
    guard_write_ok(MX26C4000, I_MX4_WRITE, K_MX4_WRITE);
}
/* p.3, p.5: A9 at VID, VPP = VPPL, codes C2h C0h. */
void test_mx26c4000_check_chip_id(void) {
    /* Rev 2.x: pin 1 is VPE or 0 V, a HARDWARE warning (I_IDVPP). On Rev 0/1
     * the read-high of A18 puts pin 1 at VCC through D33. */
    strict_chip_id(MX26C4000, 0xC2C0);
}
void test_mx26c4000_erase(void) {
    DS_KNOWN_FAILURE(I_ERASE2 " " I_ERASE, "erase pulse 100 ms; A9 falls with the pulse; no erase verify");
    strict_erase(MX26C4000);
}
void test_mx26c4000_erase_breaks_only_tracked_rules(void) {
    guard_erase(MX26C4000, I_ERASE2 " " I_ERASE, K_ERASE2 " " K_ERASE_V, false);
}

/* ---- The read of each part --------------------------------------------- */

/* The read row of the mode table (spec.cite_modes): /CE and /OE low, VPP at
 * its read level. The part holds address_pattern(), the host reads the whole
 * row, and each byte must be the byte at its address. */
static ReadResult read_part(Eprom27& chip, const Fixture& fx) {
    firestarter_handle_t h = command(chip, fx, CMD_READ);
    h.mem_size = fx.row_size;
    return read_seeded(chip.mem, &h);
}

static void strict_read(const Fixture& fx) {
    Eprom27 chip(fx.spec);
    const ReadResult r = read_part(chip, fx);
    DS_ASSERT_NO_VIOLATIONS(chip);
    assert_read_matches(r, fx.row_size, read_cite(fx.spec));
}

/* Guard: the read breaks only the tracked rules. The strict test checks the
 * data. */
static void guard_read(const Fixture& fx, const char* issues, const char* tracked) {
    Eprom27 chip(fx.spec);
    read_part(chip, fx);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, tracked);
}

void test_m27c512_read(void) {
    strict_read(M27C512);
}
/* M27C512.pdf p.4 Figure 2 DIP connections. */
void test_m27c512_pin_map_matches_the_datasheet(void) {
    assert_pin_map(m27c512(), HOST_M27C512);
}
void test_m27c1001_read(void) {
    strict_read(M27C1001);
}
/* M27C1001.pdf p.6 Figure 2 DIP Connections. */
void test_m27c1001_pin_map_matches_the_datasheet(void) {
    assert_pin_map(m27c1001(), HOST_M27C1001);
}
void test_2764a_read(void) {
    strict_read(I2764A);
}
/* 2764A.pdf p.1 Figure 2 Pin Configurations. */
void test_2764a_pin_map_matches_the_datasheet(void) {
    assert_pin_map(i2764a(), HOST_I2764A);
}
void test_w27c512_read(void) {
    strict_read(W27C512);
}
/* W27C512.pdf p.1 PIN CONFIGURATIONS (28-pin DIP). */
void test_w27c512_pin_map_matches_the_datasheet(void) {
    assert_pin_map(w27c512(), HOST_W27C512);
}
void test_am27c256_read(void) {
    strict_read(AM27C256);
}
/* Memory_Datasheets/18/AM27C256.pdf p.2 CONNECTION DIAGRAMS (DIP). */
void test_am27c256_pin_map_matches_the_datasheet(void) {
    assert_pin_map(am27c256(), HOST_AM27C256);
}
void test_m27c256b_read(void) {
    strict_read(M27C256B);
}
/* Memory_Datasheets/18/M27C256B.pdf p.6 Figure 2 DIP connections. */
void test_m27c256b_pin_map_matches_the_datasheet(void) {
    assert_pin_map(m27c256b(), HOST_M27C256B);
}
void test_am27c128_read(void) {
    strict_read(AM27C128);
}
/* Memory_Datasheets/20/AM27C128.pdf p.2 CONNECTION DIAGRAMS (DIP). */
void test_am27c128_pin_map_matches_the_datasheet(void) {
    assert_pin_map(am27c128(), HOST_AM27C128);
}
void test_am27c64_read(void) {
    strict_read(AM27C64);
}
/* Memory_Datasheets/20/AM27C64.pdf p.2 CONNECTION DIAGRAMS (DIP). */
void test_am27c64_pin_map_matches_the_datasheet(void) {
    assert_pin_map(am27c64(), HOST_AM27C64);
}
void test_2764_read(void) {
    strict_read(I2764);
}
/* Memory_Datasheets/21/2764.pdf p.1 Figure 2 Pin Configurations. */
void test_2764_pin_map_matches_the_datasheet(void) {
    assert_pin_map(i2764(), HOST_I2764);
}
void test_27128_read(void) {
    strict_read(I27128);
}
/* Memory_Datasheets/21/27128.pdf p.1 Figure 2 Pin Configurations. */
void test_27128_pin_map_matches_the_datasheet(void) {
    assert_pin_map(i27128(), HOST_I27128);
}
void test_upd2764_read(void) {
    strict_read(UPD2764);
}
/* Memory_Datasheets/21/UPD2764.pdf p.1 Pin Configuration. */
void test_upd2764_pin_map_matches_the_datasheet(void) {
    assert_pin_map(upd2764(), HOST_UPD2764);
}
void test_am27c080_read(void) {
    strict_read(AM27C080);
}
/* Memory_Datasheets/23/AM27C080.pdf p.2 CONNECTION DIAGRAMS (DIP). */
void test_am27c080_pin_map_matches_the_datasheet(void) {
    assert_pin_map(am27c080(), HOST_AM27C080);
}
void test_m27c801_read(void) {
    strict_read(M27C801);
}
/* Memory_Datasheets/23/M27C801.pdf p.2 Figure 2A DIP Connections. */
void test_m27c801_pin_map_matches_the_datasheet(void) {
    assert_pin_map(m27c801(), HOST_M27C801);
}
void test_am27c020_read(void) {
    strict_read(AM27C020);
}
/* Memory_Datasheets/24/AM27C020.pdf p.2 CONNECTION DIAGRAMS (DIP). */
void test_am27c020_pin_map_matches_the_datasheet(void) {
    assert_pin_map(am27c020(), HOST_AM27C020);
}
void test_mx27c1000a_read(void) {
    strict_read(MX27C1000A);
}
/* Memory_Datasheets/26/MX27C1000A.pdf p.1 PIN CONFIGURATIONS (32 PDIP/SOP). */
void test_mx27c1000a_pin_map_matches_the_datasheet(void) {
    assert_pin_map(mx27c1000a(), HOST_MX27C1000A);
}
void test_mx27c4000a_read(void) {
    strict_read(MX27C4000A);
}
/* Memory_Datasheets/26/MX27C4000A.pdf p.1 PIN CONFIGURATIONS (32 PDIP/SOP). */
void test_mx27c4000a_pin_map_matches_the_datasheet(void) {
    assert_pin_map(mx27c4000a(), HOST_MX27C4000A);
}
/* 27011.pdf p.8 Table 2: each page needs its page-select write. */
void test_27011_read(void) {
    DS_KNOWN_FAILURE(I_PAGE, "no page-select write: each page reads as page 0");
    strict_read(I27011);
}
/* Memory_Datasheets/19/27011.pdf p.2 Figure 2 Pin Configuration. */
void test_27011_pin_map_matches_the_datasheet(void) {
    assert_pin_map(i27011(), HOST_I27011);
}
void test_27011_read_breaks_only_tracked_rules(void) {
    guard_read(I27011, I_PAGE, "");
}
void test_at27c011_read(void) {
    DS_KNOWN_FAILURE(I_PAGE, "no page-select write: each page reads as page 0");
    strict_read(AT27C011);
}
/* Memory_Datasheets/19/AT27C011.pdf p.1 Pin Configurations (DIP). */
void test_at27c011_pin_map_matches_the_datasheet(void) {
    assert_pin_map(at27c011(), HOST_AT27C011);
}
void test_at27c011_read_breaks_only_tracked_rules(void) {
    guard_read(AT27C011, I_PAGE, "");
}
/* SST27SF256-512-010-020.pdf p.10: a read needs tPUR after VCC rises. */
void test_sst27sf256_read(void) {
    DS_KNOWN_FAILURE_ON(DS_REV2, I_PWR, R_PUR);
    strict_read(SST27SF256);
}
/* Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.5 Figure 3 (28-pin PDIP). */
void test_sst27sf256_pin_map_matches_the_datasheet(void) {
    assert_pin_map(sst27sf256(), HOST_SST27SF256);
}
void test_sst27sf256_read_breaks_only_tracked_rules(void) {
    guard_read(SST27SF256, I_PWR, "tPUR");
}
void test_sst27sf512_read(void) {
    DS_KNOWN_FAILURE_ON(DS_REV2, I_PWR, R_PUR);
    strict_read(SST27SF512);
}
/* Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.5 Figure 3 (28-pin PDIP). */
void test_sst27sf512_pin_map_matches_the_datasheet(void) {
    assert_pin_map(sst27sf512(), HOST_SST27SF512);
}
void test_sst27sf512_read_breaks_only_tracked_rules(void) {
    guard_read(SST27SF512, I_PWR, "tPUR");
}
void test_sst27sf010_read(void) {
    strict_read(SST27SF010);
}
/* Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.5 Figure 3 (32-pin PDIP). */
void test_sst27sf010_pin_map_matches_the_datasheet(void) {
    assert_pin_map(sst27sf010(), HOST_SST27SF010);
}
void test_sst27sf020_read(void) {
    strict_read(SST27SF020);
}
/* Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.5 Figure 3 (32-pin PDIP). */
void test_sst27sf020_pin_map_matches_the_datasheet(void) {
    assert_pin_map(sst27sf020(), HOST_SST27SF020);
}
void test_mx26c1000_read(void) {
    strict_read(MX26C1000);
}
/* Memory_Datasheets/25/MX26C1000A.pdf p.1 PIN CONFIGURATIONS (PDIP/SOP). */
void test_mx26c1000_pin_map_matches_the_datasheet(void) {
    assert_pin_map(mx26c1000a(), HOST_MX26C1000);
}
void test_mx26c4000_read(void) {
    strict_read(MX26C4000);
}
/* Memory_Datasheets/25/MX26C4000B.pdf p.1 PIN CONFIGURATIONS (32 PDIP/SOP). */
void test_mx26c4000_pin_map_matches_the_datasheet(void) {
    assert_pin_map(mx26c4000b(), HOST_MX26C4000);
}

/* ---- MX26C2000B (the MX26C2000 row): a command-register part ------------ */

/* Memory_Datasheets/25/MX26C2000B.pdf p.3-8, p.13: the 28F010 command set with VPP at VPPH
 * (12.5-13.0 V, p.10): 40H, the address and the data, 10 us, C0H, 6 us, a
 * read, at most 25 pulses; the erase 20H 20H, 100 ms, A0H, 6 us, a read, at
 * most 30. The row uses protocol 0x08 (27C pulses). */
static firestarter_handle_t mx2000_command(QuickPulse28F& chip, uint8_t cmd) {
    attach(&chip, wiring(mx26c2000b(), HOST_MX26C2000), HOST_MX26C2000.pins);
    firestarter_handle_t h =
        make_handle(PROTO_EPROM_32PIN, cmd, HOST_MX26C2000.pins, 0x40000, HOST_MX26C2000.bus, DB_FLAGS_ERASABLE);
    h.vpp_mv = 12000; /* the database VPP of the row */
    h.pulse_delay = 100;
    return h;
}

static uint8_t mx2000_write(QuickPulse28F& chip) {
    firestarter_handle_t h = mx2000_command(chip, CMD_WRITE);
    return write_pattern(&h, 0x3FF00, 16);
}

static uint8_t mx2000_erase(QuickPulse28F& chip) {
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = mx2000_command(chip, CMD_ERASE);
    return run(&h, 0, nullptr, 0);
}

#define R_MX2000 "the row uses 27C pulses (0x08); the part needs the 28F010 commands at VPPH"
#define K_MX2000 "vpp_level reserved_command"

void test_mx26c2000_write(void) {
    DS_KNOWN_FAILURE(I_MXDB, R_MX2000);
    QuickPulse28F chip(mx26c2000b());
    uint8_t rc = mx2000_write(chip);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, 0x3FF00, 16);
}
/* Guard: the erase writes with VPP at VPE, which selects no mode. Then, with
 * VPP at VPPH, the part decodes the 27C data as commands. Nothing programs,
 * and the write fails. */
void test_mx26c2000_write_breaks_only_tracked_rules(void) {
    QuickPulse28F chip(mx26c2000b());
    uint8_t rc = mx2000_write(chip);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_MXDB, K_MX2000);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x3FF00]);
}
/* p.4, p.5: A9 at VID 12.0 V +- 0.5 V with VPP = VPPL, codes C2h C3h. */
void test_mx26c2000_check_chip_id(void) {
    QuickPulse28F chip(mx26c2000b());
    firestarter_handle_t h = mx2000_command(chip, CMD_CHECK_CHIP_ID);
    h.chip_id = 0xC2C3;
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
}
/* p.5 Table 1 BUS OPERATIONS: Read is VPP at VPPL, /CE and /OE at VIL, /WE
 * at VIH. */
void test_mx26c2000_read(void) {
    QuickPulse28F chip(mx26c2000b());
    firestarter_handle_t h = mx2000_command(chip, CMD_READ);
    h.mem_size = HOST_MX26C2000.size;
    const ReadResult r = read_seeded(chip.mem, &h);
    DS_ASSERT_NO_VIOLATIONS(chip);
    assert_read_matches(r, HOST_MX26C2000.size, "Memory_Datasheets/25/MX26C2000B.pdf p.5 Table 1");
}

/* Memory_Datasheets/25/MX26C2000B.pdf p.1 Pin Configurations (32 PDIP/SOP). */
void test_mx26c2000_pin_map_matches_the_datasheet(void) {
    assert_pin_map(mx26c2000b(), HOST_MX26C2000);
}
void test_mx26c2000_erase(void) {
    DS_KNOWN_FAILURE(I_MXDB, R_MX2000);
    QuickPulse28F chip(mx26c2000b());
    uint8_t rc = mx2000_erase(chip);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
}
/* Guard: the erase writes one byte with VPP at VPE. Only the tracked rules
 * break. The strict test checks the result. */
void test_mx26c2000_erase_breaks_only_tracked_rules(void) {
    QuickPulse28F chip(mx26c2000b());
    mx2000_erase(chip);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_MXDB, K_MX2000);
    TEST_ASSERT_TRUE_MESSAGE(chip.has("vpp_level"), "test check: the erase reached the part");
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv)) return r;
    UNITY_BEGIN();
    RUN_TEST(test_m27c512_write_with_presto_iib);
    RUN_TEST(test_m27c512_byte_that_needs_three_pulses_programs);
    RUN_TEST(test_m27c512_write_breaks_only_tracked_rules);
    RUN_TEST(test_m27c512_byte_that_never_programs_fails_after_25_pulses);
    RUN_TEST(test_m27c512_failure_after_25_pulses_breaks_only_tracked_rules);
    RUN_TEST(test_m27c512_check_chip_id);
    RUN_TEST(test_m27c1001_write_with_presto_ii);
    RUN_TEST(test_m27c1001_write_breaks_only_tracked_rules);
    RUN_TEST(test_m27c1001_check_chip_id);
    RUN_TEST(test_2764a_write_with_inteligent_programming);
    RUN_TEST(test_2764a_write_breaks_only_tracked_rules);
    RUN_TEST(test_w27c512_electrical_erase);
    RUN_TEST(test_w27c512_erase_breaks_only_tracked_rules);
    RUN_TEST(test_am27c256_write);
    RUN_TEST(test_am27c256_write_breaks_only_tracked_rules);
    RUN_TEST(test_am27c256_check_chip_id);
    RUN_TEST(test_m27c256b_write);
    RUN_TEST(test_m27c256b_write_breaks_only_tracked_rules);
    RUN_TEST(test_m27c256b_check_chip_id);
    RUN_TEST(test_m27c256b_2_check_chip_id);
    RUN_TEST(test_m27c256b_2_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_am27c128_write);
    RUN_TEST(test_am27c128_write_breaks_only_tracked_rules);
    RUN_TEST(test_am27c128_check_chip_id);
    RUN_TEST(test_am27c64_write);
    RUN_TEST(test_am27c64_write_breaks_only_tracked_rules);
    RUN_TEST(test_am27c64_check_chip_id);
    RUN_TEST(test_2764_write);
    RUN_TEST(test_2764_write_breaks_only_tracked_rules);
    RUN_TEST(test_2764_check_chip_id);
    RUN_TEST(test_2764_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_27128_write);
    RUN_TEST(test_27128_write_breaks_only_tracked_rules);
    RUN_TEST(test_upd2764_write);
    RUN_TEST(test_upd2764_write_breaks_only_tracked_rules);
    RUN_TEST(test_am27c080_write);
    RUN_TEST(test_am27c080_check_chip_id);
    RUN_TEST(test_m27c801_write);
    RUN_TEST(test_m27c801_write_breaks_only_tracked_rules);
    RUN_TEST(test_m27c801_check_chip_id);
    RUN_TEST(test_am27c020_write);
    RUN_TEST(test_am27c020_write_breaks_only_tracked_rules);
    RUN_TEST(test_am27c020_check_chip_id);
    RUN_TEST(test_mx27c1000a_write);
    RUN_TEST(test_mx27c1000a_write_breaks_only_tracked_rules);
    RUN_TEST(test_mx27c1000a_check_chip_id);
    RUN_TEST(test_mx27c4000a_write);
    RUN_TEST(test_mx27c4000a_write_breaks_only_tracked_rules);
    RUN_TEST(test_mx27c4000a_check_chip_id);
    RUN_TEST(test_27011_write);
    RUN_TEST(test_27011_write_breaks_only_tracked_rules);
    RUN_TEST(test_27011_write_in_page_7);
    RUN_TEST(test_27011_write_in_page_7_breaks_only_tracked_rules);
    RUN_TEST(test_27011_check_chip_id);
    RUN_TEST(test_at27c011_write);
    RUN_TEST(test_at27c011_write_breaks_only_tracked_rules);
    RUN_TEST(test_at27c011_write_in_page_7);
    RUN_TEST(test_at27c011_write_in_page_7_breaks_only_tracked_rules);
    RUN_TEST(test_at27c011_check_chip_id);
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
    RUN_TEST(test_mx26c1000_check_chip_id);
    RUN_TEST(test_mx26c1000_erase);
    RUN_TEST(test_mx26c1000_erase_breaks_only_tracked_rules);
    RUN_TEST(test_mx26c4000_write);
    RUN_TEST(test_mx26c4000_write_breaks_only_tracked_rules);
    RUN_TEST(test_mx26c4000_check_chip_id);
    RUN_TEST(test_mx26c4000_erase);
    RUN_TEST(test_mx26c4000_erase_breaks_only_tracked_rules);
    RUN_TEST(test_mx26c2000_write);
    RUN_TEST(test_mx26c2000_write_breaks_only_tracked_rules);
    RUN_TEST(test_mx26c2000_check_chip_id);
    RUN_TEST(test_mx26c2000_erase);
    RUN_TEST(test_mx26c2000_erase_breaks_only_tracked_rules);
    RUN_TEST(test_m27c512_read);
    RUN_TEST(test_m27c512_pin_map_matches_the_datasheet);
    RUN_TEST(test_m27c1001_read);
    RUN_TEST(test_m27c1001_pin_map_matches_the_datasheet);
    RUN_TEST(test_2764a_read);
    RUN_TEST(test_2764a_pin_map_matches_the_datasheet);
    RUN_TEST(test_w27c512_read);
    RUN_TEST(test_w27c512_pin_map_matches_the_datasheet);
    RUN_TEST(test_am27c256_read);
    RUN_TEST(test_am27c256_pin_map_matches_the_datasheet);
    RUN_TEST(test_m27c256b_read);
    RUN_TEST(test_m27c256b_pin_map_matches_the_datasheet);
    RUN_TEST(test_am27c128_read);
    RUN_TEST(test_am27c128_pin_map_matches_the_datasheet);
    RUN_TEST(test_am27c64_read);
    RUN_TEST(test_am27c64_pin_map_matches_the_datasheet);
    RUN_TEST(test_2764_read);
    RUN_TEST(test_2764_pin_map_matches_the_datasheet);
    RUN_TEST(test_27128_read);
    RUN_TEST(test_27128_pin_map_matches_the_datasheet);
    RUN_TEST(test_upd2764_read);
    RUN_TEST(test_upd2764_pin_map_matches_the_datasheet);
    RUN_TEST(test_am27c080_read);
    RUN_TEST(test_am27c080_pin_map_matches_the_datasheet);
    RUN_TEST(test_m27c801_read);
    RUN_TEST(test_m27c801_pin_map_matches_the_datasheet);
    RUN_TEST(test_am27c020_read);
    RUN_TEST(test_am27c020_pin_map_matches_the_datasheet);
    RUN_TEST(test_mx27c1000a_read);
    RUN_TEST(test_mx27c1000a_pin_map_matches_the_datasheet);
    RUN_TEST(test_mx27c4000a_read);
    RUN_TEST(test_mx27c4000a_pin_map_matches_the_datasheet);
    RUN_TEST(test_27011_read);
    RUN_TEST(test_27011_pin_map_matches_the_datasheet);
    RUN_TEST(test_27011_read_breaks_only_tracked_rules);
    RUN_TEST(test_at27c011_read);
    RUN_TEST(test_at27c011_pin_map_matches_the_datasheet);
    RUN_TEST(test_at27c011_read_breaks_only_tracked_rules);
    RUN_TEST(test_sst27sf256_read);
    RUN_TEST(test_sst27sf256_pin_map_matches_the_datasheet);
    RUN_TEST(test_sst27sf256_read_breaks_only_tracked_rules);
    RUN_TEST(test_sst27sf512_read);
    RUN_TEST(test_sst27sf512_pin_map_matches_the_datasheet);
    RUN_TEST(test_sst27sf512_read_breaks_only_tracked_rules);
    RUN_TEST(test_sst27sf010_read);
    RUN_TEST(test_sst27sf010_pin_map_matches_the_datasheet);
    RUN_TEST(test_sst27sf020_read);
    RUN_TEST(test_sst27sf020_pin_map_matches_the_datasheet);
    RUN_TEST(test_mx26c1000_read);
    RUN_TEST(test_mx26c1000_pin_map_matches_the_datasheet);
    RUN_TEST(test_mx26c4000_read);
    RUN_TEST(test_mx26c4000_pin_map_matches_the_datasheet);
    RUN_TEST(test_mx26c2000_read);
    RUN_TEST(test_mx26c2000_pin_map_matches_the_datasheet);
    return UNITY_END();
}
