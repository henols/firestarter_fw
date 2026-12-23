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

#include <deque>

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
template <class Spec>
struct FixtureOf {
    const Spec& spec;
    uint8_t protocol;
    uint8_t pins;
    const bus_config_t& bus;
    uint16_t vpp_mv;
    uint32_t pulse_us;
    uint32_t start;
    uint16_t db_flags; /* the flags of the database row (ds_harness.h) */
    uint32_t row_size; /* the size of the database row */
};
using Fixture = FixtureOf<EpromSpec>;     /* a part of the 27C model (Eprom27) */
using QpFixture = FixtureOf<QuickPulse28FSpec>; /* a part of the command-register model (QuickPulse28F) */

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
/* Memory_Datasheets/25/MX26C2000B.pdf (the MX26C2000 row) on the command-register model of
 * intel28f.h. The row uses protocol 0x08 (27C pulses) with the database VPP. */
static const QpFixture MX26C2000 = {mx26c2000b(), PROTO_EPROM_32PIN, HOST_MX26C2000.pins, HOST_MX26C2000.bus, 12000, 100, 0x3FF00, DB_FLAGS_ERASABLE, HOST_MX26C2000.size};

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
#define K_MX2000 "vpp_level reserved_command"
#define R_MX2000 "the row uses 27C pulses (0x08); the part needs the 28F010 commands at VPPH"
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
template <class Chip, class Spec>
static firestarter_handle_t command(Chip& chip, const FixtureOf<Spec>& fx, uint8_t cmd) {
    attach(&chip, wiring(fx.spec, fx), fx.pins);
    firestarter_handle_t h = make_handle(fx.protocol, cmd, fx.pins, fx.spec.size, fx.bus, fx.db_flags);
    h.vpp_mv = fx.vpp_mv;
    h.pulse_delay = fx.pulse_us;
    return h;
}

/* A write of len bytes of pattern() at fx.start. */
template <class Chip, class Spec>
static uint8_t write(Chip& chip, const FixtureOf<Spec>& fx, uint32_t len) {
    firestarter_handle_t h = command(chip, fx, CMD_WRITE);
    return write_pattern(&h, fx.start, len);
}

template <class Chip, class Spec>
static uint8_t chip_id(Chip& chip, const FixtureOf<Spec>& fx, uint16_t id) {
    firestarter_handle_t h = command(chip, fx, CMD_CHECK_CHIP_ID);
    h.chip_id = id;
    return run(&h, 0, nullptr, 0);
}

/* The erase of a part that holds 00h in every byte. */
template <class Chip, class Spec>
static uint8_t erase(Chip& chip, const FixtureOf<Spec>& fx) {
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, fx, CMD_ERASE);
    return run(&h, 0, nullptr, 0);
}

/* ---- M27C512 (0x07, PRESTO IIB) ----------------------------------------- */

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

/* ---- The part operations ------------------------------------------------- */

/* The write of a write test: len bytes of pattern() at the start. The byte at
 * start + slow needs `pulses` pulses (0: each byte needs one pulse). */
struct WriteRun {
    uint32_t len;
    uint32_t slow;
    uint32_t pulses;
};

/* The write tests of a part. */
struct WriteForm {
    WriteRun strict;         /* the write of the strict test */
    WriteRun guard;          /* the write of the guard */
    bool margin;             /* the tests print the HARDWARE warning of MARGIN MODE (I_MARGIN) */
    const char* pulses_cite; /* the guard of a write that programs asserts that the slow byte gets exactly
                                `pulses` pulses, with this cite (nullptr: no such check) */
};

/* The write of 16 bytes at the fixture's start; the fourth byte needs three
 * pulses (not on a part with one pulse per byte). */
static WriteForm generic_write(const Fixture& fx) {
    const WriteRun run = {16, 3, fx.spec.max_pulses != 1 ? 3u : 0u}; /* SST27SF: one pulse per byte */
    return {run, run, true, nullptr};
}

/* M27C512.pdf p.7 Figure 4 (PRESTO IIB): SET MARGIN MODE, then 100 us pulses
 * on E with a verify after each, at most 25, then RESET MARGIN MODE and the
 * final check. p.16 Table 13: the AC programming times. The strict test
 * writes 64 bytes. The guard writes 16 bytes: only the tracked rules break,
 * every byte programs, and the slow byte gets exactly three pulses. */
static const WriteForm kPrestoIIB = {{64, 0, 0}, {16, 3, 3}, true,
                                     "M27C512.pdf p.7 Figure 4: a verify after each pulse"};

/* M27C1001.pdf p.9 2.5: program is "E at VIL and P pulsed to VIL". p.17
 * Table 11: tELPL (E low to P low) 2 us min. p.10 2.8: verify with P at VIH
 * and VPP at 12.75 V. The strict test writes 32 bytes. The guard writes 4
 * bytes: only the tracked rules break, the pulses program nothing, so the
 * flow ends at FAIL. */
static const WriteForm kPrestoII = {{32, 0, 0}, {4, 0, 0}, false, nullptr};

/* 2764A.pdf p.5 and p.9: the pulse is on PGM with CE low; the verify is with
 * PGM high and Vpp at 12.5 V; after a byte verifies at X initial 1 ms pulses,
 * one overprogram pulse of 3X ms (p.8: tOPW 2.85-78.75 ms). The third byte
 * needs two pulses. The strict test writes 8 bytes. The guard writes 4
 * bytes: only the tracked rules break, the pulses program nothing, so the
 * flow ends at FAIL. */
static const WriteForm kInteligent = {{8, 2, 2}, {4, 2, 2}, false, nullptr};

static uint8_t part_write(Eprom27& chip, const Fixture& fx, const WriteRun& run) {
    if (run.pulses != 0) {
        chip.pulses_needed[fx.start + run.slow] = run.pulses;
    }
    return write(chip, fx, run.len);
}

/* The strict write: no violation, the firmware reports no error, every byte
 * programs. */
static void strict_write(const Fixture& fx, const WriteForm& form) {
    Eprom27 chip(fx.spec);
    uint8_t rc = part_write(chip, fx, form.strict);
    if (form.margin) {
        DS_WARN_HARDWARE_LIMITS(chip, I_MARGIN); /* the only HARDWARE rule of a write: margin */
    }
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, fx.start, form.strict.len);
}

/* The guard of a write that programs every byte. */
static void guard_write_ok(const Fixture& fx, const WriteForm& form, const char* issues, const char* tracked) {
    Eprom27 chip(fx.spec);
    uint8_t rc = part_write(chip, fx, form.guard);
    if (form.margin) {
        DS_WARN_HARDWARE_LIMITS(chip, I_MARGIN);
    }
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, tracked);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, fx.start, form.guard.len);
    if (form.pulses_cite) {
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(form.guard.pulses, chip.pulses[fx.start + form.guard.slow],
                                         form.pulses_cite);
    }
}

/* The guard of a write that fails: the pulses program nothing, so the flow
 * ends at FAIL. */
static void guard_write_fails(const Fixture& fx, const WriteForm& form, const char* issues, const char* tracked) {
    Eprom27 chip(fx.spec);
    uint8_t rc = part_write(chip, fx, form.guard);
    if (form.margin) {
        DS_WARN_HARDWARE_LIMITS(chip, I_MARGIN);
    }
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

/* The strict erase: no violation, no error, every byte FFh. one_pulse: the
 * cite of an erase of exactly one pulse (nullptr: no check of the count). */
static void strict_erase(const Fixture& fx, const char* one_pulse) {
    Eprom27 chip(fx.spec);
    uint8_t rc = erase(chip, fx);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    if (one_pulse) {
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, chip.erases, one_pulse);
    }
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

/* The read row of the mode table (spec.cite_modes): /CE and /OE low, VPP at
 * its read level. The part holds address_pattern(), the host reads the whole
 * row, and each byte must be the byte at its address. */
template <class Chip, class Spec>
static ReadResult read_part(Chip& chip, const FixtureOf<Spec>& fx) {
    firestarter_handle_t h = command(chip, fx, CMD_READ);
    h.mem_size = fx.row_size;
    return read_seeded(chip.mem, &h);
}

template <class Chip, class Spec>
static void strict_read(const FixtureOf<Spec>& fx, const char* cite) {
    Chip chip(fx.spec);
    const ReadResult r = read_part(chip, fx);
    DS_ASSERT_NO_VIOLATIONS(chip);
    assert_read_matches(r, fx.row_size, cite);
}

/* Guard: the read breaks only the tracked rules. The strict test checks the
 * data. */
static void guard_read(const Fixture& fx, const char* issues, const char* tracked) {
    Eprom27 chip(fx.spec);
    read_part(chip, fx);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, tracked);
}

/* ---- The command-register model (QuickPulse28F) ---------------------------
 *
 * Memory_Datasheets/25/MX26C2000B.pdf p.3-8, p.13: the 28F010 command set
 * with VPP at VPPH (12.5-13.0 V, p.10): 40H, the address and the data,
 * 10 us, C0H, 6 us, a read, at most 25 pulses; the erase 20H 20H, 100 ms,
 * A0H, 6 us, a read, at most 30.
 */

static void qp_strict_write(const QpFixture& fx) {
    QuickPulse28F chip(fx.spec);
    uint8_t rc = write(chip, fx, 16);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, fx.start, 16);
}

/* Guard: the erase writes with VPP at VPE, which selects no mode. Then, with
 * VPP at VPPH, the part decodes the 27C data as commands. Nothing programs,
 * and the write fails. */
static void qp_guard_write_fails(const QpFixture& fx, const char* issues, const char* tracked) {
    QuickPulse28F chip(fx.spec);
    uint8_t rc = write(chip, fx, 16);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, tracked);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[fx.start]);
}

static void qp_strict_chip_id(const QpFixture& fx, uint16_t id) {
    QuickPulse28F chip(fx.spec);
    uint8_t rc = chip_id(chip, fx, id);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
}

static void qp_strict_erase(const QpFixture& fx) {
    QuickPulse28F chip(fx.spec);
    uint8_t rc = erase(chip, fx);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
}

/* Guard: the erase writes one byte with VPP at VPE. Only the tracked rules
 * break. The strict test checks the result. */
static void qp_guard_erase(const QpFixture& fx, const char* issues, const char* tracked) {
    QuickPulse28F chip(fx.spec);
    erase(chip, fx);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, tracked);
    TEST_ASSERT_TRUE_MESSAGE(chip.has("vpp_level"), "test check: the erase reached the part");
}

/* ---- The part table -------------------------------------------------------
 *
 * Each part of kEpromParts gets one test for each operation in its ops:
 *
 *   write                          strict_write(): the write of the part's
 *                                  WriteForm (generic_write(): 16 bytes at
 *                                  the fixture's start)
 *   write_in_page_7                strict_write() at page7_start
 *   write_at_25us                  only the guard: the write with pulse_us
 *                                  pulses
 *   check_chip_id                  strict_chip_id() with chip_id
 *   erase                          strict_erase()
 *   read                           strict_read() of the whole row
 *   pin_map_matches_the_datasheet  the row puts each pin where the DIP
 *                                  drawing of the datasheet has it
 *
 * A part of the command-register model (MODEL_QP28F) gets the qp_ tests of
 * its operations.
 *
 * A part operation that the firmware does not do as the datasheet shows is
 * in kEpromKnown. That operation is a known failure, and it gets a guard
 * (_breaks_only_tracked_rules) that runs in every CI.
 * ---------------------------------------------------------------------- */

enum EpromOp {
    OP_WRITE,
    OP_WRITE_IN_PAGE_7,
    OP_WRITE_AT_25US,
    OP_CHECK_CHIP_ID,
    OP_ERASE,
    OP_READ,
    OP_PIN_MAP,
    OP_COUNT
};
static const char* const kEpromOpName[OP_COUNT] = {"write", "write_in_page_7", "write_at_25us", "check_chip_id",
                                                   "erase", "read",            "pin_map_matches_the_datasheet"};
#define OPS(...) ops_mask({__VA_ARGS__})
static constexpr unsigned ops_mask(std::initializer_list<EpromOp> ops) {
    unsigned m = 0;
    for (EpromOp op : ops) m |= 1u << op;
    return m;
}

/* An operation that has only its guard: the write test of the part is its
 * strict test. */
static bool guard_only(int op) {
    return op == OP_WRITE_AT_25US;
}

/* The model class of a part. */
enum EpromModel {
    MODEL_EPROM27, /* Eprom27 (eprom27.h) */
    MODEL_QP28F,   /* QuickPulse28F (intel28f.h) */
};

#define E27(fx) MODEL_EPROM27, fx, nullptr
#define QP28F(fx) MODEL_QP28F, nullptr, fx

struct EpromPart {
    const char* name;
    EpromModel model;
    const Fixture* fx;      /* MODEL_EPROM27 */
    const QpFixture* qp;    /* MODEL_QP28F */
    const HostRow* row;     /* the part's database row */
    unsigned ops;           /* the operations of the part (OPS) */
    uint16_t chip_id;       /* check_chip_id: the chip ID of the row */
    uint32_t page7_start;   /* write_in_page_7: the first address of the write */
    uint32_t pulse_us;      /* write_at_25us: the pulse time */
    const WriteForm* write; /* MODEL_EPROM27 write: the write tests (nullptr: generic_write()) */
    const char* one_erase;  /* MODEL_EPROM27 erase: the cite of an erase of exactly one pulse (nullptr: no check
                               of the count) */
    const char* read_cite;  /* read: the cite of the read check (nullptr: read_cite() of the spec) */
};

/* The write tests of a MODEL_EPROM27 part. */
static WriteForm write_form(const EpromPart& p) {
    return p.write ? *p.write : generic_write(*p.fx);
}

/* The result that the guard of a known failure asserts. */
enum GuardResult {
    GUARD_PASSES,    /* the write programs, the chip ID check passes, the erase leaves the part blank */
    GUARD_FAILS,     /* the write or the chip ID check ends with an error */
    GUARD_NO_RESULT, /* no result check: the strict test checks it */
};

struct EpromKnown {
    const char* name;
    EpromOp op;
    const char* issues;
    const char* keys;   /* the rule keys the issues track ("": the defect is not a rule of the model) */
    const char* reason; /* nullptr: an operation with only its guard */
    GuardResult guard;
    unsigned shields; /* the strict test is a known failure on DS_REV2, DS_REV01 (0: every shield) */
};

#define READS OP_READ, OP_PIN_MAP

static const EpromPart kEpromParts[] = {
    /* Write: M27C512.pdf p.7 Figure 4 (PRESTO IIB, kPrestoIIB), p.16 Table
     * 13. M27C512.pdf p.8 2.9 "Electronic Signature": A9 at VID 11.5-12.5 V
     * (p.14 Table 11), A0 selects the manufacturer (20h) or the device (3Dh)
     * code, all other address lines at VIL. Pin map: M27C512.pdf p.4 Figure
     * 2 DIP connections. */
    {"m27c512", E27(&M27C512), &HOST_M27C512, OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x203D, 0, 0, &kPrestoIIB},
    /* Write: M27C1001.pdf p.9 2.5, p.10 2.8, p.17 Table 11 (PRESTO II,
     * kPrestoII). M27C1001.pdf p.10 2.9: A9 at VID 11.5-12.5 V with VPP =
     * VCC. Pin map: M27C1001.pdf p.6 Figure 2 DIP Connections. */
    {"m27c1001", E27(&M27C1001), &HOST_M27C1001, OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x2005, 0, 0, &kPrestoII},
    /* Write: 2764A.pdf p.5, p.8 and p.9 (inteligent Programming,
     * kInteligent). Pin map: 2764A.pdf p.1 Figure 2 Pin Configurations. */
    {"2764a", E27(&I2764A), &HOST_I2764A, OPS(OP_WRITE, READS), 0, 0, 0, &kInteligent},
    /* Erase: W27C512.pdf p.2 "Erase Mode", p.7 TPWE 95-105 ms and p.12 Smart
     * Erase: OE/VPP and A9 at 14 V, address pins low, data pins high, one CE
     * low pulse, then the erase verify of every byte. Pin map: W27C512.pdf
     * p.1 PIN CONFIGURATIONS (28-pin DIP). */
    {"w27c512", E27(&W27C512), &HOST_W27C512, OPS(OP_ERASE, READS), 0, 0, 0, nullptr,
     "W27C512.pdf p.2: one erase pulse"},
    /* Memory_Datasheets/18/AM27C256.pdf p.5 (Flashrite: 100 us /CE pulses with /OE at VIH, a verify
     * after each with /CE at VIH, /OE at VIL and VPP 12.75 V) and p.6 (the mode
     * table). Chip ID: Memory_Datasheets/18/AM27C256.pdf p.5, p.6: A9 at VH 11.5-12.5 V, codes 01h 10h.
     * Pin map: Memory_Datasheets/18/AM27C256.pdf p.2 CONNECTION DIAGRAMS (DIP). */
    {"am27c256", E27(&AM27C256), &HOST_AM27C256, OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x0110},
    /* Memory_Datasheets/18/M27C256B.pdf p.10 Figure 4 (PRESTO II: 100 us /E pulses with /G at VIH, at
     * most 25, a verify after each with /E at VIH; CHECK ALL BYTES at 6 V and
     * 4.2 V), p.11 Table 2, p.18 Table 11. Chip ID: Memory_Datasheets/18/M27C256B.pdf p.10, p.11
     * Table 3: A9 at VID, VCC = VPP = 5 V, codes 20h 8Dh. Pin map: Memory_Datasheets/18/M27C256B.pdf
     * p.6 Figure 2 DIP connections. */
    {"m27c256b", E27(&M27C256B), &HOST_M27C256B, OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x208D},
    /* The ST M27C256B(2) row: chip ID 158Ch. Memory_Datasheets/18/M27C256B.pdf p.11 Table 3 gives
     * 20h 8Dh only. */
    {"m27c256b_2", E27(&M27C256B), &HOST_M27C256B, OPS(OP_CHECK_CHIP_ID), 0x158C},
    /* Memory_Datasheets/20/AM27C128.pdf p.5, p.6: 100 us pulses (the overlap of CE# and PGM# at VIL),
     * the verify with VPP 12.75 V. Pin map: Memory_Datasheets/20/AM27C128.pdf p.2 CONNECTION
     * DIAGRAMS (DIP). */
    {"am27c128", E27(&AM27C128), &HOST_AM27C128, OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x0116},
    /* Memory_Datasheets/20/AM27C64.pdf p.5, p.6: as the AM27C128. Pin map:
     * Memory_Datasheets/20/AM27C64.pdf p.2 CONNECTION DIAGRAMS (DIP). */
    {"am27c64", E27(&AM27C64), &HOST_AM27C64, OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x0115},
    /* Memory_Datasheets/21/2764.pdf p.7 Figure 3, p.8 (inteligent Programming: VPP 21 V, VCC 6 V,
     * 1 ms /PGM pulses with /CE low, at most 15, a 4X ms overprogram pulse).
     * Chip ID: Memory_Datasheets/21/2764.pdf p.10: A9 at VID 11.5-12.5 V, codes 89h 02h. Pin map:
     * Memory_Datasheets/21/2764.pdf p.1 Figure 2 Pin Configurations. */
    {"2764", E27(&I2764), &HOST_I2764, OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x8908},
    /* Memory_Datasheets/21/27128.pdf p.7 Figure 3, p.8: as the 2764. The extract has no identifier
     * codes: no chip ID test. Pin map: Memory_Datasheets/21/27128.pdf p.1 Figure 2 Pin
     * Configurations. */
    {"27128", E27(&I27128), &HOST_I27128, OPS(OP_WRITE, READS)},
    /* Memory_Datasheets/21/UPD2764.pdf p.1, p.3: VPP 21 V, high-speed mode at VCC 6 V. No identifier:
     * no chip ID test. Pin map: Memory_Datasheets/21/UPD2764.pdf p.1 Pin Configuration. */
    {"upd2764", E27(&UPD2764), &HOST_UPD2764, OPS(OP_WRITE, READS)},
    /* Memory_Datasheets/23/AM27C080.pdf p.6, p.7: 100 us /CE pulses with OE/VPP at 12.75 V, the verify
     * with OE/VPP at VIL. The write is at the top of the part (A19 = 1). A19 is on chip pin 1 and VPP
     * is on /OE, so no rail route connects to pin 1 (_shared/ds_socket.h). Pin map:
     * Memory_Datasheets/23/AM27C080.pdf p.2 CONNECTION DIAGRAMS (DIP). */
    {"am27c080", E27(&AM27C080), &HOST_AM27C080, OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x011C},
    /* Memory_Datasheets/23/M27C801.pdf p.9 Figure 8 (PRESTO IIB: MARGIN MODE, 50 us /E pulses, at
     * most 25, CHECK ALL BYTES at 6 V and 4.2 V), p.8 Table 11. Pin map:
     * Memory_Datasheets/23/M27C801.pdf p.2 Figure 2A DIP Connections. */
    {"m27c801", E27(&M27C801), &HOST_M27C801, OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x2042},
    /* Memory_Datasheets/24/AM27C020.pdf p.5, p.6: as the AM27C128, PGM# on pin 31. Pin map:
     * Memory_Datasheets/24/AM27C020.pdf p.2 CONNECTION DIAGRAMS (DIP). */
    {"am27c020", E27(&AM27C020), &HOST_AM27C020, OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x0197},
    /* Memory_Datasheets/26/MX27C1000A.pdf p.4 Figure 1 (fast programming: 10-50 us pulses, at most
     * 25, VERIFY ALL BYTES at 5.25 V), p.3 (the read row: VPP = VCC), p.7.
     * Chip ID: Memory_Datasheets/26/MX27C1000A.pdf p.2, p.3: A9 at VH, VPP = VCC, codes C2h CAh. Pin
     * map: Memory_Datasheets/26/MX27C1000A.pdf p.1 PIN CONFIGURATIONS (32 PDIP/SOP). */
    {"mx27c1000a", E27(&MX27C1000A), &HOST_MX27C1000A, OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0xC2CA},
    /* Memory_Datasheets/26/MX27C4000A.pdf p.4 Figure 1, p.3 (the 27256 kind on 32 pins), p.7. Pin
     * map: Memory_Datasheets/26/MX27C4000A.pdf p.1 PIN CONFIGURATIONS (32 PDIP/SOP). */
    {"mx27c4000a", E27(&MX27C4000A), &HOST_MX27C4000A, OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0xC2C0},
    /* Memory_Datasheets/19/27011.pdf p.10 Figure 4 (Quick-Pulse: 100 us /PGM pulses with /CE low,
     * at most 25, VCC 6.25 V, VPP 12.75 V; then all bytes at VCC = VPP = 5 V),
     * p.11. The write is in page 0. p.8 Table 2: a write in page 7 needs the
     * page-select write of 7. Chip ID: Memory_Datasheets/19/27011.pdf p.7, p.9: A9 at VID
     * 11.5-12.5 V, codes 89h 85h. Read: 27011.pdf p.8 Table 2: each page needs
     * its page-select write. Pin map: Memory_Datasheets/19/27011.pdf p.2 Figure 2 Pin
     * Configuration. */
    {"27011", E27(&I27011), &HOST_I27011, OPS(OP_WRITE, OP_WRITE_IN_PAGE_7, OP_CHECK_CHIP_ID, READS), 0x8985, 0x1FF00},
    /* Memory_Datasheets/19/AT27C011.pdf p.7 (Rapid Programming: one 100 us PGM/WE pulse per
     * address, then a verify and up to 10 more pulses, VCC 6.5 V, VPP 13 V), p.6.
     * Chip ID: Memory_Datasheets/19/AT27C011.pdf p.2, p.7: codes 1Eh 85h. Pin map:
     * Memory_Datasheets/19/AT27C011.pdf p.1 Pin Configurations (DIP). */
    {"at27c011", E27(&AT27C011), &HOST_AT27C011, OPS(OP_WRITE, OP_WRITE_IN_PAGE_7, OP_CHECK_CHIP_ID, READS), 0x1E85,
     0x1FF00},
    /* Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.20-22 (one 20-30 us pulse per byte at VPP
     * 12 V, no verify between pulses, then the compare of all bytes), p.11. The
     * row is erasable, so the write erases first: p.17-19, one 100-500 ms pulse
     * with VPP and A9 at 12 V, then every byte FFh. write_at_25us: the write
     * with 25 us pulses, the pulse that the database issue asks for, so that
     * the waveform stays covered. Chip ID: p.2, p.7: A9 at VH 11.4-12.6 V, VPP
     * at VDD or VSS, codes BFh A3h. Read: SST27SF256-512-010-020.pdf p.10: a
     * read needs tPUR after VCC rises. Pin map:
     * Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.5 Figure 3 (28-pin PDIP). */
    {"sst27sf256", E27(&SST27SF256), &HOST_SST27SF256,
     OPS(OP_WRITE, OP_WRITE_AT_25US, OP_CHECK_CHIP_ID, OP_ERASE, READS),
     0xBFA3, 0, 25},
    /* Pin map: Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.5 Figure 3 (28-pin PDIP). */
    {"sst27sf512", E27(&SST27SF512), &HOST_SST27SF512,
     OPS(OP_WRITE, OP_WRITE_AT_25US, OP_CHECK_CHIP_ID, OP_ERASE, READS),
     0xBFA4, 0, 25},
    /* p.22: the pulse is on PGM# with CE# low TCES before and TCEH after. The
     * erase (p.19) is a PGM# pulse too. Pin map:
     * Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.5 Figure 3 (32-pin PDIP). */
    {"sst27sf010", E27(&SST27SF010), &HOST_SST27SF010,
     OPS(OP_WRITE, OP_WRITE_AT_25US, OP_CHECK_CHIP_ID, OP_ERASE, READS),
     0xBFA5, 0, 25},
    /* Pin map: Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.5 Figure 3 (32-pin PDIP). */
    {"sst27sf020", E27(&SST27SF020), &HOST_SST27SF020, OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_ERASE, READS), 0xBFA6},
    /* Memory_Datasheets/25/MX26C1000A.pdf p.4-6: VPP 12.5-13.0 V (p.9). The firmware programs at
     * VCC 5 V: that is the On-Board algorithm (p.4 Figure 1: 25 us pulses, at
     * most 20, one 25 us overprogram pulse, then all bytes at VCC = VPP = 5 V).
     * The erase (p.6): PROGRAM ALL 0, 0.5 s pulses with A9 = VPP = 12.75 V, an
     * erase verify at VPP 12.75 V after each, and one more pulse at the end.
     * Chip ID: p.2, p.4: A9 at VH, VPP = VCC, codes C2h D2h. Rev 2.x: pin 1 is
     * VPE or 0 V, a HARDWARE warning (I_IDVPP). On Rev 0/1 the read-high of A18
     * puts pin 1 at VCC through D33. Pin map: Memory_Datasheets/25/MX26C1000A.pdf p.1 PIN
     * CONFIGURATIONS (PDIP/SOP). */
    {"mx26c1000", E27(&MX26C1000), &HOST_MX26C1000, OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_ERASE, READS), 0xC2D2},
    /* Memory_Datasheets/25/MX26C4000B.pdf p.6 (100 us /CE pulses with /OE at VIH, VCC 6.25 V, at most
     * 25; then all bytes at 6 V and 4.2 V), p.13. The erase (p.7, p.12): A9 =
     * VPP = 12.5 V, VCC 5 V, 500 ms /CE pulses, an erase verify at VPP 12.5 V
     * after each, at most 10. Chip ID: p.3, p.5: A9 at VID, VPP = VPPL, codes
     * C2h C0h. Rev 2.x: pin 1 is VPE or 0 V, a HARDWARE warning (I_IDVPP). On
     * Rev 0/1 the read-high of A18 puts pin 1 at VCC through D33. Pin map:
     * Memory_Datasheets/25/MX26C4000B.pdf p.1 PIN CONFIGURATIONS (32 PDIP/SOP). */
    {"mx26c4000", E27(&MX26C4000), &HOST_MX26C4000, OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_ERASE, READS), 0xC2C0},
    /* Memory_Datasheets/25/MX26C2000B.pdf p.3-8, p.13: write and erase with the 28F010 command set
     * at VPPH (QuickPulse28F); the row uses 27C pulses (I_MXDB). Chip ID: p.4, p.5: A9 at VID
     * 12.0 V +- 0.5 V with VPP = VPPL, codes C2h C3h. Read: p.5 Table 1 BUS OPERATIONS: Read is VPP
     * at VPPL, /CE and /OE at VIL, /WE at VIH. Pin map: Memory_Datasheets/25/MX26C2000B.pdf p.1 Pin
     * Configurations (32 PDIP/SOP). */
    {"mx26c2000", QP28F(&MX26C2000), &HOST_MX26C2000, OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_ERASE, READS), 0xC2C3, 0, 0,
     nullptr, nullptr, "Memory_Datasheets/25/MX26C2000B.pdf p.5 Table 1"},
};

#undef READS

/* The rows have VPP 18 V, above the drop path (eprom.cpp
 * eprom_hv_route_mask), so the firmware programs on the rail without the
 * drop bit: VPE. */
#define R_INTEL "program pulses with VPP at VPE; " R_PGM "; 25 pulses and no 4X ms overprogram pulse"
#define I_W27 I_NEW_VPE " " I_PGM " " I_HOLD " " I_INTEL
#define K_W27 "mode " K_PGM " " K_HOLD " " K_INTEL

#define R_PAGED "/PGM already low when /CE falls; verify with VPP off; tDH 2 us"

#define R_SST "database pulse 50 us; VPP and A9 fall with the erase pulse; no erase verify; tAH and tDH 1 us"
#define I_SST I_SSTDB " " I_ERASE2 " " I_ERASE " " I_HOLD
#define K_SST K_SSTDB " " K_ERASE2 " " K_ERASE_V " " K_HOLD " " K_HOLD_A
#define I_SST_PGM I_SST " " I_PGM
#define K_SST_PGM K_SST " " K_PGM

#define R_MX_WRITE "erase pulse 100 ms, no PROGRAM ALL 0, no erase verify; verify with VPP off; reads with pin 1 at 0 V; no overprogram pulse; tDH 2 us"
#define I_MX1_WRITE I_ERASE2 " " I_ERASE " " I_P1READ " " I_PGM " " I_HOLD " " I_INTEL
#define K_MX1_WRITE K_ERASE2 " " K_ERASE_V " " K_P1READ " " K_VERIFY " " K_HOLD " " K_INTEL

#define I_MX4_WRITE I_ERASE2 " " I_ERASE " " I_P1READ " " I_CONT " " I_PGM " " I_HOLD
#define K_MX4_WRITE K_ERASE2 " " K_ERASE_V " " K_P1READ " " K_CONT " " K_VERIFY " " K_HOLD
#define R_MX4_WRITE "erase pulse 100 ms, A9 falls with the pulse, no erase verify; reads with pin 1 at 0 V; data " \
                    "driven with /OE low and VPP on; verify with VPP off; tDH 2 us"

static const EpromKnown kEpromKnown[] = {
    {"m27c512", OP_WRITE, I_HOLD, K_HOLD, R_M27C512, GUARD_PASSES, 0},
    {"m27c1001", OP_WRITE, I_PGM " " I_HOLD, K_PGM " " K_HOLD, R_PGM, GUARD_FAILS, 0},
    {"2764a", OP_WRITE, I_PGM " " I_HOLD, K_PGM " " K_HOLD, R_PGM, GUARD_FAILS, 0},
    /* The pulse breaks erase_pins, so the model erases nothing (eprom27.h):
     * the strict test checks the result. */
    {"w27c512", OP_ERASE, I_ERASE, K_ERASE, "data pins not high during the erase pulse; no erase verify",
     GUARD_NO_RESULT, 0},
    {"am27c256", OP_WRITE, I_CONT " " I_PGM, K_CONT " " K_VERIFY,
     "data driven with /OE low and VPP on; verify with VPP off", GUARD_PASSES, 0},
    {"m27c256b", OP_WRITE, I_CONT " " I_PGM " " I_HOLD, K_CONT " " K_VERIFY " " K_HOLD,
     "data driven with /G low and VPP on; verify with VPP off; tDH 2 us", GUARD_PASSES, 0},
    {"m27c256b_2", OP_CHECK_CHIP_ID, I_DB27, "", "the row's chip ID 158Ch is not in the datasheet", GUARD_FAILS, 0},
    {"am27c128", OP_WRITE, I_PGM, K_VERIFY, "verify with VPP off", GUARD_PASSES, 0},
    {"am27c64", OP_WRITE, I_PGM, K_VERIFY, "verify with VPP off", GUARD_PASSES, 0},
    {"2764", OP_WRITE, I_W27, K_W27, R_INTEL, GUARD_FAILS, 0},
    {"2764", OP_CHECK_CHIP_ID, I_DB27, "", "the row's chip ID 8908h is not in the datasheet", GUARD_FAILS, 0},
    {"27128", OP_WRITE, I_W27, K_W27, R_INTEL, GUARD_FAILS, 0},
    {"upd2764", OP_WRITE, I_W27, K_W27, R_INTEL, GUARD_FAILS, 0},
    {"m27c801", OP_WRITE, I_HOLD, K_HOLD, R_M27C512, GUARD_PASSES, 0},
    {"am27c020", OP_WRITE, I_PGM, K_VERIFY, "verify with VPP off", GUARD_PASSES, 0},
    {"mx27c1000a", OP_WRITE, I_P1READ " " I_PGM " " I_HOLD, K_P1READ " " K_VERIFY " " K_HOLD,
     "reads with pin 1 at 0 V; verify with VPP off; tDH 2 us", GUARD_PASSES, 0},
    {"mx27c4000a", OP_WRITE, I_P1READ " " I_CONT " " I_PGM " " I_HOLD, K_P1READ " " K_CONT " " K_VERIFY " " K_HOLD,
     "reads with pin 1 at 0 V; data driven with /OE low and VPP on; verify with VPP off; tDH 2 us", GUARD_PASSES, 0},
    {"27011", OP_WRITE, I_PGM " " I_HOLD, K_PGM " " K_HOLD, R_PAGED, GUARD_FAILS, 0},
    {"27011", OP_WRITE_IN_PAGE_7, I_PAGE " " I_PGM " " I_HOLD, K_PGM " " K_HOLD, "no page-select write; " R_PAGED,
     GUARD_FAILS, 0},
    {"27011", OP_READ, I_PAGE, "", "no page-select write: each page reads as page 0", GUARD_NO_RESULT, 0},
    {"at27c011", OP_WRITE, I_PGM " " I_HOLD " " I_INTEL, K_PGM " " K_HOLD " " K_INTEL,
     R_PAGED "; 25 pulses, the algorithm allows 11", GUARD_FAILS, 0},
    {"at27c011", OP_WRITE_IN_PAGE_7, I_PAGE " " I_PGM " " I_HOLD " " I_INTEL, K_PGM " " K_HOLD " " K_INTEL,
     "no page-select write; " R_PAGED, GUARD_FAILS, 0},
    {"at27c011", OP_READ, I_PAGE, "", "no page-select write: each page reads as page 0", GUARD_NO_RESULT, 0},
    {"sst27sf256", OP_WRITE, I_SST, K_SST, R_SST, GUARD_FAILS, 0},
    {"sst27sf256", OP_WRITE_AT_25US, I_ERASE2 " " I_ERASE " " I_HOLD, K_ERASE2 " " K_ERASE_V " " K_HOLD " " K_HOLD_A,
     nullptr, GUARD_PASSES, 0},
    {"sst27sf256", OP_ERASE, I_ERASE2 " " I_ERASE, K_ERASE2 " " K_ERASE_V,
     "VPP and A9 fall with the erase pulse; no erase verify", GUARD_PASSES, 0},
    {"sst27sf256", OP_READ, I_PWR, "tPUR", R_PUR, GUARD_NO_RESULT, DS_REV2},
    {"sst27sf512", OP_WRITE, I_SST, K_SST, R_SST, GUARD_FAILS, 0},
    {"sst27sf512", OP_WRITE_AT_25US, I_ERASE2 " " I_ERASE " " I_HOLD, K_ERASE2 " " K_ERASE_V " " K_HOLD " " K_HOLD_A,
     nullptr, GUARD_PASSES, 0},
    {"sst27sf512", OP_ERASE, I_ERASE2 " " I_ERASE, K_ERASE2 " " K_ERASE_V,
     "VPP and A9 fall with the erase pulse; no erase verify", GUARD_PASSES, 0},
    {"sst27sf512", OP_READ, I_PWR, "tPUR", R_PUR, GUARD_NO_RESULT, DS_REV2},
    {"sst27sf010", OP_WRITE, I_SST_PGM, K_SST_PGM, R_SST "; /PGM already low when /CE falls", GUARD_FAILS, 0},
    {"sst27sf010", OP_WRITE_AT_25US, I_SST_PGM, K_SST_PGM, nullptr, GUARD_FAILS, 0},
    {"sst27sf010", OP_ERASE, I_ERASE2 " " I_PGM " " I_ERASE, K_ERASE2 " " K_PGM " " K_ERASE_V,
     "a /CE pulse with /PGM low; VPP and A9 fall with it; no erase verify", GUARD_NO_RESULT, 0},
    {"sst27sf020", OP_WRITE, I_SST_PGM, K_SST_PGM, R_SST "; /PGM already low when /CE falls", GUARD_FAILS, 0},
    {"sst27sf020", OP_ERASE, I_ERASE2 " " I_PGM " " I_ERASE, K_ERASE2 " " K_PGM " " K_ERASE_V,
     "a /CE pulse with /PGM low; VPP and A9 fall with it; no erase verify", GUARD_NO_RESULT, 0},
    {"mx26c1000", OP_WRITE, I_MX1_WRITE, K_MX1_WRITE, R_MX_WRITE, GUARD_PASSES, 0},
    {"mx26c1000", OP_ERASE, I_ERASE2 " " I_ERASE, K_ERASE2 " " K_ERASE_V,
     "erase pulse 100 ms; no PROGRAM ALL 0; no erase verify", GUARD_NO_RESULT, 0},
    {"mx26c4000", OP_WRITE, I_MX4_WRITE, K_MX4_WRITE, R_MX4_WRITE, GUARD_PASSES, 0},
    {"mx26c4000", OP_ERASE, I_ERASE2 " " I_ERASE, K_ERASE2 " " K_ERASE_V,
     "erase pulse 100 ms; A9 falls with the pulse; no erase verify", GUARD_NO_RESULT, 0},
    {"mx26c2000", OP_WRITE, I_MXDB, K_MX2000, R_MX2000, GUARD_FAILS, 0},
    {"mx26c2000", OP_ERASE, I_MXDB, K_MX2000, R_MX2000, GUARD_NO_RESULT, 0},
};

static const EpromPart* g_part;
static EpromOp g_op;
static const EpromKnown* g_known;

static const EpromKnown* known_failure(const char* name, EpromOp op) {
    for (const EpromKnown& k : kEpromKnown) {
        if (strcmp(k.name, name) == 0 && k.op == op) {
            return &k;
        }
    }
    return nullptr;
}

/* The shared operation tests (_shared/ds_shared.h): the groups that
 * scripts/ds_shared_groups.py found in the trace run. */
static const std::vector<ds::SharedGroup> kShared = {
    {"read", "am27c256", {"m27c256b"}},
    {"read", "2764", {"upd2764"}},
    {"read", "27011", {"at27c011"}},
    {"write", "2764", {"upd2764"}},
};

static const EpromPart* find_part(const char* name) {
    for (const EpromPart& p : kEpromParts) {
        if (strcmp(p.name, name) == 0) return &p;
    }
    return nullptr;
}

/* The part table gives the part the operation. */
static bool has_op(const EpromPart& p, int op) {
    return ((p.ops >> op) & 1u) != 0;
}

static int op_of(const char* name) {
    for (int op = 0; op < OP_COUNT; op++) {
        if (strcmp(kEpromOpName[op], name) == 0) return op;
    }
    return -1;
}

/* Calls f with the fixture of the part. */
template <class F>
static void with_fixture(const EpromPart& p, F f) {
    if (p.model == MODEL_QP28F) {
        f(*p.qp);
    } else {
        f(*p.fx);
    }
}

/* All that the test of the operation sends to the firmware or attaches
 * (command(): the wiring, the protocol, the row's pins and bus, the size,
 * VPP, the pulse, the start and the flags; the values of the operation),
 * the model, the part's checks of the operation, and the known failure
 * entry. */
static std::string share_key(const EpromPart& p, EpromOp op) {
    const EpromKnown* k = known_failure(p.name, op);
    ds::ShareKey key;
    key.add((uint64_t)p.model);
    with_fixture(p, [&](const auto& fx) {
        key.row(*p.row).add(ds::wiring(fx.spec, fx)).add((uint64_t)op);
        key.add((uint64_t)fx.protocol).add((uint64_t)fx.pins).add(fx.bus).add((uint64_t)fx.spec.size);
        key.add((uint64_t)fx.vpp_mv).add((uint64_t)fx.pulse_us).add((uint64_t)fx.start).add((uint64_t)fx.db_flags);
        key.add((uint64_t)fx.row_size);
    });
    if (op == OP_CHECK_CHIP_ID) key.add((uint64_t)p.chip_id);
    if (op == OP_WRITE_IN_PAGE_7) key.add((uint64_t)p.page7_start);
    if (op == OP_WRITE_AT_25US) key.add((uint64_t)p.pulse_us);
    if (p.model == MODEL_EPROM27 && (op == OP_WRITE || op == OP_WRITE_IN_PAGE_7 || op == OP_WRITE_AT_25US)) {
        const WriteForm f = write_form(p);
        for (const WriteRun& r : {f.strict, f.guard}) {
            key.add((uint64_t)r.len).add((uint64_t)r.slow).add((uint64_t)r.pulses);
        }
        key.add((uint64_t)f.margin).add(f.pulses_cite);
    }
    if (op == OP_ERASE) key.add(p.one_erase);
    if (op == OP_READ) key.add(p.read_cite);
    key.add(k ? k->issues : "").add(k ? k->keys : "");
    key.add((uint64_t)(k ? k->guard : 0)).add((uint64_t)(k ? k->shields : 0));
    return key.bytes();
}

/* Each part of the groups has the operation in the part table. */
static void test_shared_groups_name_part_operations(void) {
    ds::assert_groups_name_parts(kShared, [](const char* name, const char* op) {
        const EpromPart* p = find_part(name);
        return p && op_of(op) >= 0 && has_op(*p, op_of(op));
    });
}

static void assert_shared_if_lead(void) {
    if (const ds::SharedGroup* g = ds::shared_lead(kShared, g_part->name, kEpromOpName[g_op])) {
        ds::assert_shared(*g, [](const char* name) { return share_key(*find_part(name), g_op); });
    }
}

/* The test of one operation of a MODEL_QP28F part. */
static void qp_part_op(const QpFixture& fx) {
    switch (g_op) {
        case OP_WRITE: qp_strict_write(fx); break;
        case OP_CHECK_CHIP_ID: qp_strict_chip_id(fx, g_part->chip_id); break;
        case OP_ERASE: qp_strict_erase(fx); break;
        case OP_READ: strict_read<QuickPulse28F>(fx, g_part->read_cite ? g_part->read_cite : read_cite(fx.spec)); break;
        /* The pinout cite: QuickPulse28FSpec::pinout of the part (intel28f_parts.h). */
        case OP_PIN_MAP: assert_pin_map(fx.spec, *g_part->row); break;
        default: TEST_FAIL_MESSAGE("the operation has no strict test"); break;
    }
}

/* The test of one part operation: the datasheet result. */
static void test_part_op(void) {
    if (g_known && !(DS_KNOWN_FAILURES) &&
        (g_known->shields == 0 || ((g_known->shields >> ds::kBuildShield) & 1u))) {
        static char msg[512];
        snprintf(msg, sizeof(msg), "known datasheet divergence (henols/firestarter %s): %s (run " DS_STRICT_RUN ")",
                 g_known->issues, g_known->reason);
        TEST_IGNORE_MESSAGE(msg);
    }
    assert_shared_if_lead();
    if (g_part->model == MODEL_QP28F) {
        qp_part_op(*g_part->qp);
        return;
    }
    const Fixture& fx = *g_part->fx;
    const WriteForm form = write_form(*g_part);
    switch (g_op) {
        case OP_WRITE: strict_write(fx, form); break;
        case OP_WRITE_IN_PAGE_7: strict_write(at_start(fx, g_part->page7_start), form); break;
        case OP_CHECK_CHIP_ID: strict_chip_id(fx, g_part->chip_id); break;
        case OP_ERASE: strict_erase(fx, g_part->one_erase); break;
        case OP_READ: strict_read<Eprom27>(fx, g_part->read_cite ? g_part->read_cite : read_cite(fx.spec)); break;
        /* The pinout cite: EpromSpec::pinout of the part (eprom27_parts.h). */
        case OP_PIN_MAP: assert_pin_map(fx.spec, *g_part->row); break;
        default: TEST_FAIL_MESSAGE("the operation has no strict test"); break;
    }
}

/* The guard of a known failure of a MODEL_QP28F part. */
static void qp_part_op_guard(const QpFixture& fx, const char* issues, const char* keys) {
    switch (g_op) {
        case OP_WRITE:
            TEST_ASSERT_EQUAL_MESSAGE(GUARD_FAILS, g_known->guard, "test check: the write guard expects an error");
            qp_guard_write_fails(fx, issues, keys);
            break;
        case OP_ERASE:
            TEST_ASSERT_EQUAL_MESSAGE(GUARD_NO_RESULT, g_known->guard, "test check: the erase guard has no result check");
            qp_guard_erase(fx, issues, keys);
            break;
        default: TEST_FAIL_MESSAGE("the operation has no guard"); break;
    }
}

/* The guard of a known failure: every firmware violation is one that the
 * issues track, and the result is the result of kEpromKnown. */
static void test_part_op_guard(void) {
    if (guard_only(g_op)) {
        assert_shared_if_lead();
    }
    const char* issues = g_known->issues;
    const char* keys = g_known->keys;
    if (g_part->model == MODEL_QP28F) {
        qp_part_op_guard(*g_part->qp, issues, keys);
        return;
    }
    const Fixture& fx = *g_part->fx;
    const WriteForm form = write_form(*g_part);
    const bool passes = g_known->guard == GUARD_PASSES;
    switch (g_op) {
        case OP_WRITE:
        case OP_WRITE_IN_PAGE_7:
        case OP_WRITE_AT_25US: {
            const Fixture f = g_op == OP_WRITE_IN_PAGE_7  ? at_start(fx, g_part->page7_start)
                              : g_op == OP_WRITE_AT_25US ? with_pulse(fx, g_part->pulse_us)
                                                         : fx;
            if (passes) {
                guard_write_ok(f, form, issues, keys);
            } else {
                guard_write_fails(f, form, issues, keys);
            }
            break;
        }
        case OP_CHECK_CHIP_ID: guard_chip_id(fx, g_part->chip_id, issues, keys, passes); break;
        case OP_ERASE: guard_erase(fx, issues, keys, passes); break;
        case OP_READ: guard_read(fx, issues, keys); break;
        default: TEST_FAIL_MESSAGE("the operation has no guard"); break;
    }
}

static void run_part_tests(void) {
    static std::deque<std::string> names; /* Unity keeps the name pointers: a deque does not move them */
    RUN_TEST(test_shared_groups_name_part_operations);
    for (const EpromPart& p : kEpromParts) {
        for (int op = 0; op < OP_COUNT; op++) {
            if (!has_op(p, op)) {
                continue;
            }
            /* A member of a shared group has no test of its own. The trace
             * run (DS_TRACE) runs every part, to find the groups. */
            if (!DS_TRACE && ds::shared_member(kShared, p.name, kEpromOpName[op])) {
                continue;
            }
            g_part = &p;
            g_op = (EpromOp)op;
            g_known = known_failure(p.name, g_op);
            if (!guard_only(op)) {
                names.push_back(std::string("test_") + p.name + "_" + kEpromOpName[op]);
                if (DS_TRACE) ds::trace_part_op(p.name, kEpromOpName[op], share_key(p, g_op));
                ds::run_test(test_part_op, names.back().c_str(), __LINE__);
            }
            if (g_known) {
                names.push_back(std::string("test_") + p.name + "_" + kEpromOpName[op] + "_breaks_only_tracked_rules");
                /* An operation with only its guard: the guard is the test of the operation. */
                if (DS_TRACE && guard_only(op)) ds::trace_part_op(p.name, kEpromOpName[op], share_key(p, g_op));
                ds::run_test(test_part_op_guard, names.back().c_str(), __LINE__);
            }
        }
    }
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv)) return r;
    UNITY_BEGIN();
    RUN_TEST(test_m27c512_byte_that_needs_three_pulses_programs);
    RUN_TEST(test_m27c512_byte_that_never_programs_fails_after_25_pulses);
    RUN_TEST(test_m27c512_failure_after_25_pulses_breaks_only_tracked_rules);
    run_part_tests();
    return UNITY_END();
}
