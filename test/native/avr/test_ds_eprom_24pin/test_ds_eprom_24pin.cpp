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
 * the datasheet requires. Every voltage is correct: a pin is at LOGIC_LOW,
 * LOGIC_HIGH, VPP or VPE, and the latch bits select the level of the rail
 * (_shared/ds_socket.h). The firmware selects the rail from the database VPP
 * of the row (eprom.cpp eprom_hv_route_mask). The pulse is the database pulse
 * of the row. The clock checks only minimum times.
 *
 * The TI 2532 row is not here: its pin 18 is A11 and pin 20 is PD/PGM, the
 * shield drives them as /CE and /OE, and the host refuses the row. The model
 * of the part (tms2532()) has self-tests only.
 *
 * A datasheet rule is a hard rule: a test that the firmware fails is a known
 * failure with its GitHub issue, and its assertions stay strict. A HARDWARE
 * rule is a warning: the test prints it and passes.
 */

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/eprom27_parts.h"
#include "../_shared/ds_models/tms2716.h"
#include "../_shared/host_pin_maps.h"

using namespace ds;

/* Each test gives the firmware the pin map of its row from the host database
 * (_shared/host_pin_maps.h) and wires the model as the DIP pinout of its
 * datasheet shows (EpromSpec::pinout). 2716.pdf p. 2 Table 1: CE/PGM is pin
 * 18, OE pin 20, VPP pin 21. 2732A.pdf p. 4: OE/VPP is pin 20. */

/* The database VPP of both parts (chip_database.json "vpp_mv"). */
static const uint16_t DB_VPP = 25000;

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

/* The issues of the known failures, and the rule keys that each tracks. */
/* The 0x0B row selects the rail without the drop bit (eprom_rows.toml
 * vpp_path), so every program pulse has VPP at VPE. */
#define I_VPE "#310" /* the program pulse on the rail without the drop bit (VPE) */
#define K_VPE "mode"
#define R_VPE "program pulses with VPP at VPE; "
/* The 2716-type parts have VPP on pin 21 (socket pin 25). On a Rev 0/1 shield
 * no route reaches that pin, and the socket prints a HARDWARE warning and does not
 * run the test. So their known failures are DS_KNOWN_FAILURE_ON(DS_REV2). */
#define I_2716 "#256"   /* 2716: 500 us /CE-low pulses, not one 50 ms CE high pulse */
#define K_2716 "vpp_standby tOES tDH tAH tPW vpp_drop"
#define I_2732A "#257" /* 2732A row: 500 us pulses */
#define K_2732A "tPW"

/* A write of 4 bytes of pattern() at start, as the host sends it for a row:
 * the pin map, the database VPP and pulse. The model is wired as the
 * datasheet pinout of the spec shows (ds::wiring), and the firmware gets the
 * bus of the row. */
template <class C, class S>
static uint8_t write_row(C& chip, const S& spec, const HostRow& row, uint32_t start, uint16_t vpp_mv,
                         uint32_t pulse_us) {
    attach(&chip, wiring(spec, row), row.pins);
    firestarter_handle_t h =
        make_handle(PROTO_EPROM_24PIN, CMD_WRITE, row.pins, (uint32_t)chip.mem.size(), row.bus, DB_FLAGS_NONE);
    h.vpp_mv = vpp_mv;
    h.pulse_delay = pulse_us;
    return write_pattern(&h, start, 4);
}

/* The guard of a row write. Only the tracked rules break, and the firmware
 * gave a program pulse (non-vacuity). The pulses do not program the part, so
 * the verify fails and the write must fail. */
static void guard_row(const EpromSpec& spec, const HostRow& row, uint32_t start, uint16_t vpp_mv, uint32_t pulse_us,
                      const char* issues, const char* tracked) {
    Eprom27 chip(spec);
    uint8_t rc = write_row(chip, spec, row, start, vpp_mv, pulse_us);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, tracked);
    /* With VPP at VPE (I_VPE) the pins select no mode: the model records
     * "mode" for the pulse and counts no program pulse. */
    TEST_ASSERT_TRUE_MESSAGE(chip.pulses[start] >= 1 || chip.has("mode"),
                             "non-vacuity: the firmware gave a program pulse with VPP on");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
}

/* The INTEL 2716 and 2732A rows: VPP 25 V and 500 us pulses. */
static uint8_t write(Eprom27& chip, const EpromSpec& spec, const HostRow& row, uint32_t start) {
    return write_row(chip, spec, row, start, DB_VPP, 500);
}

/* 2716.pdf p.2: one 45-55 ms active-high pulse on CE/PGM per byte. CE/PGM
 * low with VPP on is Program Inhibit. The host sends 500 us (INTEL M2716
 * row). */
void test_2716_write_with_one_50_ms_active_high_pulse(void) {
    DS_KNOWN_FAILURE_ON(DS_REV2, I_VPE " " I_2716, R_VPE "500 us CE-low pulses, 2716 needs one 50 ms CE-high pulse");
    Eprom27 chip(i2716());
    uint8_t rc = write(chip, i2716(), HOST_2716, 0x100);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, 0x100, 4);
}

/* Guard (every CI): the same write. Only the tracked rules break, and no
 * high voltage reaches a pin other than VPP. */
void test_2716_write_breaks_only_tracked_rules(void) {
    guard_row(i2716(), HOST_2716, 0x100, DB_VPP, 500, I_VPE " " I_2716, K_VPE " " K_2716);
}

/* 2732A.pdf p.4 and p.6: one CE low pulse of 20-55 ms (50 typical) per byte
 * with OE/VPP at VPP. The host sends 500 us (INTEL 2732A row). */
void test_2732a_write_with_one_50_ms_pulse(void) {
    DS_KNOWN_FAILURE(I_VPE " " I_2732A, R_VPE "500 us pulses, 2732A needs one 50 ms pulse");
    Eprom27 chip(i2732a());
    uint8_t rc = write(chip, i2732a(), HOST_2732, 0x200);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, 0x200, 4);
}

/* Guard (every CI): the same write. Only the tracked rules break. */
void test_2732a_write_breaks_only_tracked_rules(void) {
    guard_row(i2732a(), HOST_2732, 0x200, DB_VPP, 500, I_VPE " " I_2732A, K_VPE " " K_2732A);
}

/* =================================================================== */
/* Memory_Datasheets/ folders 27-30                                     */
/* =================================================================== */

#define I_DB24 "#270"   /* the row pulse is not the datasheet value */
#define I_FAST24 "#271" /* 0x0B: no datasheet pulse limit, overprogram or final check */
#define I_TMS2716 "#272" /* HARDWARE: the shield has no -5 V (VBB) and no +12 V (VDD) */
#define I_TDH "#251"    /* tDH: the next latch write 1 us after the pulse */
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
    DS_KNOWN_FAILURE_ON(DS_REV2, I_VPE " " I_2716, R_VPE "500 us CE-low pulses, the TMS2516 needs one 50 ms PD/PGM-high pulse");
    Eprom27 chip(tms2516());
    uint8_t rc = write_row(chip, tms2516(), HOST_TMS2516, 0x100, 25000, 500);
    ASSERT_ROW_WRITE(chip, rc, 0x100);
}

void test_tms2516_write_breaks_only_tracked_rules(void) {
    guard_row(tms2516(), HOST_TMS2516, 0x100, 25000, 500, I_VPE " " I_2716, K_VPE " " K_2716);
}

/* AMD AM2716 row (18 V, 500 us). Memory_Datasheets/29/AM2716.pdf p.1, p.4:
 * one 45-55 ms CE/PGM high pulse. */
void test_am2716_write(void) {
    DS_KNOWN_FAILURE_ON(DS_REV2, I_VPE " " I_2716, R_VPE "500 us CE-low pulses, the AM2716 needs one 50 ms CE-high pulse");
    Eprom27 chip(am2716());
    uint8_t rc = write_row(chip, am2716(), HOST_AM2716, 0x100, 18000, 500);
    ASSERT_ROW_WRITE(chip, rc, 0x100);
}

void test_am2716_write_breaks_only_tracked_rules(void) {
    guard_row(am2716(), HOST_AM2716, 0x100, 18000, 500, I_VPE " " I_2716, K_VPE " " K_2716);
}

/* FUJITSU MBM2716 row (12 V, 500 us). Memory_Datasheets/29/MBM2716.pdf p.2,
 * p.5: one 45-55 ms CE/PGM high pulse. */
void test_mbm2716_write(void) {
    DS_KNOWN_FAILURE_ON(DS_REV2, I_VPE " " I_2716, R_VPE "500 us CE-low pulses, the MBM2716 needs one 50 ms CE-high pulse");
    Eprom27 chip(mbm2716());
    uint8_t rc = write_row(chip, mbm2716(), HOST_MBM2716, 0x100, 12000, 500);
    ASSERT_ROW_WRITE(chip, rc, 0x100);
}

void test_mbm2716_write_breaks_only_tracked_rules(void) {
    guard_row(mbm2716(), HOST_MBM2716, 0x100, 12000, 500, I_VPE " " I_2716, K_VPE " " K_2716);
}

/* FAIRCHILD and NSC NMC27C16 rows (18 V, 500 us).
 * Memory_Datasheets/29/NMC27C16.pdf p.5, p.7: one 45-55 ms CE/PGM high pulse. */
void test_nmc27c16_write(void) {
    DS_KNOWN_FAILURE_ON(DS_REV2, I_VPE " " I_2716, R_VPE "500 us CE-low pulses, the NMC27C16 needs one 50 ms CE-high pulse");
    Eprom27 chip(nmc27c16());
    uint8_t rc = write_row(chip, nmc27c16(), HOST_NMC27C16, 0x100, 18000, 500);
    ASSERT_ROW_WRITE(chip, rc, 0x100);
}

void test_nmc27c16_write_breaks_only_tracked_rules(void) {
    guard_row(nmc27c16(), HOST_NMC27C16, 0x100, 18000, 500, I_VPE " " I_2716, K_VPE " " K_2716);
}

/* FAIRCHILD and NSC NMC27C16B rows (13 V, 500 us).
 * Memory_Datasheets/29/NMC27C16B.pdf p.5-7: 100 us high pulses on CE/PGM,
 * up to 25, at VCC 6.25 V; then a verify of all bytes at 5 V. */
void test_nmc27c16b_write(void) {
    DS_KNOWN_FAILURE_ON(DS_REV2, I_VPE " " I_2716 " " I_FAST24 " " I_DB24, R_VPE "CE-low pulses of 500 us and no pulse limit, the NMC27C16B "
                     "needs 100 us high pulses, at most 25, and a final check");
    Eprom27 chip(nmc27c16b());
    uint8_t rc = write_row(chip, nmc27c16b(), HOST_NMC27C16B, 0x100, 13000, 500);
    ASSERT_ROW_WRITE(chip, rc, 0x100);
}

void test_nmc27c16b_write_breaks_only_tracked_rules(void) {
    guard_row(nmc27c16b(), HOST_NMC27C16B, 0x100, 13000, 500, I_VPE " " I_2716 " " I_FAST24, K_VPE " " K_FAST_2716);
}


/* AMD AM2716B row (13 V, 500 us). Memory_Datasheets/29/AM2716B-AM2732B.pdf
 * p.5, p.11-12: 1 ms high pulses on CE/PGM, up to 15, one overprogram pulse
 * per byte (tOPW 1.9-55 ms), a verify of all bytes at 5 V. */
void test_am2716b_write(void) {
    DS_KNOWN_FAILURE_ON(DS_REV2, I_VPE " " I_2716 " " I_FAST24 " " I_DB24, R_VPE "CE-low pulses of 500 us and no pulse limit, the AM2716B "
                     "needs 1 ms high pulses, at most 15, an overprogram pulse and a final check");
    Eprom27 chip(am2716b());
    uint8_t rc = write_row(chip, am2716b(), HOST_AM2716B, 0x100, 13000, 500);
    ASSERT_ROW_WRITE(chip, rc, 0x100);
}

void test_am2716b_write_breaks_only_tracked_rules(void) {
    guard_row(am2716b(), HOST_AM2716B, 0x100, 13000, 500, I_VPE " " I_2716 " " I_FAST24, K_VPE " " K_FAST_2716);
}

/* TI TMS2716 row (18 V, 1000 us). Memory_Datasheets/28/TMS2716.pdf p.1-3: a
 * three-supply part (VBB -5 V on pin 21, VDD +12 V on pin 19). The shield
 * cannot supply the part, so every rule of the model is HARDWARE and the test
 * prints them as a warning (I_TMS2716). It is not a known failure. The shield
 * cannot program the part, so the write must fail. The test checks that no
 * FIRMWARE rule breaks and that data reached the part. */
void test_tms2716_write(void) {
    Tms2716 chip;
    uint8_t rc = write_row(chip, tms2716_spec(), HOST_TMS2716, 0x100, 18000, 1000);
    DS_WARN_HARDWARE_LIMITS(chip, I_TMS2716);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_TRUE_MESSAGE(chip.driven.test(0x100), "non-vacuity: the firmware drove the first byte into the part");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "the part is not programmed, so the write must fail");
}
/* Memory_Datasheets/28/TMS2716.pdf p.1 24-pin dual-in-line package. No row
 * can serve pins 19-21: pin 20 (A10) sits on socket pin 24, the /OE net, and
 * the shield has no VDD (pin 19) and no VBB (pin 21). The test prints them as
 * a HARDWARE warning (I_TMS2716). */
void test_tms2716_pin_map_matches_the_datasheet(void) {
    assert_pin_map(tms2716_spec(), HOST_TMS2716, I_TMS2716);
}

/* INTEL 2732 row (shared with the 2732A: 25 V, 500 us).
 * Memory_Datasheets/30/2732.pdf p.6: OE/VPP to 25 V, a /CE low pulse of at
 * most 55 ms. The file gives no minimum pulse width. */
void test_2732_write(void) {
    DS_KNOWN_FAILURE(I_VPE, "program pulses with VPP at VPE");
    Eprom27 chip(i2732());
    uint8_t rc = write_row(chip, i2732(), HOST_2732, 0x200, 25000, 500);
    ASSERT_ROW_WRITE(chip, rc, 0x200);
}

void test_2732_write_breaks_only_tracked_rules(void) {
    guard_row(i2732(), HOST_2732, 0x200, 25000, 500, I_VPE, K_VPE);
}

/* SGS-THOMSON and ST ETC2732 rows (18 V, 1000 us).
 * Memory_Datasheets/30/ETC2732.pdf p.2, p.8: tPW 45-55 ms. */
void test_etc2732_write(void) {
    DS_KNOWN_FAILURE(I_VPE " " I_DB24, R_VPE "1 ms pulses, the ETC2732 needs a 50 ms pulse");
    Eprom27 chip(etc2732());
    uint8_t rc = write_row(chip, etc2732(), HOST_ETC2732, 0x200, 18000, 1000);
    ASSERT_ROW_WRITE(chip, rc, 0x200);
}

void test_etc2732_write_breaks_only_tracked_rules(void) {
    guard_row(etc2732(), HOST_ETC2732, 0x200, 18000, 1000, I_VPE " " I_DB24, K_VPE " tPW");
}

/* SGS-THOMSON and ST M2732A rows (21 V, 500 us).
 * Memory_Datasheets/30/M2732A.pdf p.6: tPW 45-55 ms, tDH 2 us. */
void test_m2732a_write(void) {
    DS_KNOWN_FAILURE(I_VPE " " I_2732A " " I_TDH, R_VPE "500 us pulses, the M2732A needs 45-55 ms; tDH 2 us");
    Eprom27 chip(m2732a());
    uint8_t rc = write_row(chip, m2732a(), HOST_M2732A, 0x200, 21000, 500);
    ASSERT_ROW_WRITE(chip, rc, 0x200);
}

void test_m2732a_write_breaks_only_tracked_rules(void) {
    guard_row(m2732a(), HOST_M2732A, 0x200, 21000, 500, I_VPE " " I_2732A " " I_TDH, K_VPE " tPW tDH");
}

/* FUJITSU MBM2732 row (18 V, 200 us). Memory_Datasheets/30/MBM2732.pdf p.3,
 * p.6: tPW 45-55 ms. */
void test_mbm2732_write(void) {
    DS_KNOWN_FAILURE(I_VPE " " I_DB24, R_VPE "200 us pulses, the MBM2732 needs a 50 ms pulse");
    Eprom27 chip(mbm2732());
    uint8_t rc = write_row(chip, mbm2732(), HOST_MBM2732, 0x200, 18000, 200);
    ASSERT_ROW_WRITE(chip, rc, 0x200);
}

void test_mbm2732_write_breaks_only_tracked_rules(void) {
    guard_row(mbm2732(), HOST_MBM2732, 0x200, 18000, 200, I_VPE " " I_DB24, K_VPE " tPW");
}

/* TI TMS2732A row (18 V, 1000 us). Memory_Datasheets/30/TMS2732A.pdf p.2,
 * p.5: tPW 9-11 ms. */
void test_tms2732a_write(void) {
    DS_KNOWN_FAILURE(I_VPE " " I_DB24, R_VPE "1 ms pulses, the TMS2732A needs a 10 ms pulse");
    Eprom27 chip(tms2732a());
    uint8_t rc = write_row(chip, tms2732a(), HOST_TMS2732A, 0x200, 18000, 1000);
    ASSERT_ROW_WRITE(chip, rc, 0x200);
}

void test_tms2732a_write_breaks_only_tracked_rules(void) {
    guard_row(tms2732a(), HOST_TMS2732A, 0x200, 18000, 1000, I_VPE " " I_DB24, K_VPE " tPW");
}

/* NSC NMC27C32B row (12 V, 200 us). Memory_Datasheets/30/NMC27C32B.pdf
 * p.5-7: 100 us pulses, up to 25, then a verify of all bytes at VCC 5 V. */
void test_nmc27c32b_nsc_write(void) {
    DS_KNOWN_FAILURE(I_VPE " " I_DB24 " " I_FAST24 " " I_TDH, R_VPE "200 us pulses and no pulse limit, the NMC27C32B needs 100 us "
                     "pulses, at most 25, and a final check");
    Eprom27 chip(nmc27c32b());
    uint8_t rc = write_row(chip, nmc27c32b(), HOST_NMC27C32B_NSC, 0x200, 12000, 200);
    ASSERT_ROW_WRITE(chip, rc, 0x200);
}

void test_nmc27c32b_nsc_write_breaks_only_tracked_rules(void) {
    guard_row(nmc27c32b(), HOST_NMC27C32B_NSC, 0x200, 12000, 200, I_VPE " " I_DB24 " " I_FAST24 " " I_TDH, K_VPE " " K_FAST_2732);
}

/* FAIRCHILD NMC27C32B row (13 V, 200 us). Memory_Datasheets/30/NMC27C32B.pdf
 * p.5-7: 100 us pulses, up to 25, then a verify of all bytes at VCC 5 V. */
void test_nmc27c32b_write(void) {
    DS_KNOWN_FAILURE(I_VPE " " I_DB24 " " I_FAST24 " " I_TDH, R_VPE "200 us pulses and no pulse limit, the NMC27C32B needs 100 us "
                     "pulses, at most 25, and a final check");
    Eprom27 chip(nmc27c32b());
    uint8_t rc = write_row(chip, nmc27c32b(), HOST_NMC27C32B, 0x200, 13000, 200);
    ASSERT_ROW_WRITE(chip, rc, 0x200);
}

void test_nmc27c32b_write_breaks_only_tracked_rules(void) {
    guard_row(nmc27c32b(), HOST_NMC27C32B, 0x200, 13000, 200, I_VPE " " I_DB24 " " I_FAST24 " " I_TDH, K_VPE " " K_FAST_2732);
}


/* AMD AM2732B row (13 V, 500 us). Memory_Datasheets/29/AM2716B-AM2732B.pdf
 * p.5, p.11-12: 1 ms /CE low pulses with OE/VPP at VPP, up to 15, one
 * overprogram pulse per byte (tOPW 1.9-55 ms), a verify of all bytes at 5 V. */
void test_am2732b_write(void) {
    DS_KNOWN_FAILURE(I_VPE " " I_DB24 " " I_FAST24 " " I_TDH, R_VPE "500 us pulses and no pulse limit, the AM2732B needs 1 ms "
                     "pulses, at most 15, an overprogram pulse and a final check");
    Eprom27 chip(am2732b());
    uint8_t rc = write_row(chip, am2732b(), HOST_AM2732B, 0x200, 13000, 500);
    ASSERT_ROW_WRITE(chip, rc, 0x200);
}

void test_am2732b_write_breaks_only_tracked_rules(void) {
    guard_row(am2732b(), HOST_AM2732B, 0x200, 13000, 500, I_VPE " " I_DB24 " " I_FAST24 " " I_TDH, K_VPE " " K_FAST_2732);
}

/* =================================================================== */
/* The read of each row                                                 */
/* =================================================================== */

/* The read row of the mode table (spec.cite_modes). The part holds
 * address_pattern(), the host reads the whole row, and each byte must be the
 * byte at its address. The TMS2716 has no read test: the shield cannot
 * supply the part (I_TMS2716). */
static ReadResult read_row(Eprom27& chip, const EpromSpec& spec, const HostRow& row) {
    attach(&chip, wiring(spec, row), row.pins);
    firestarter_handle_t h = make_handle(PROTO_EPROM_24PIN, CMD_READ, row.pins, row.size, row.bus, DB_FLAGS_NONE);
    return read_seeded(chip.mem, &h);
}

static void strict_read(const EpromSpec& spec, const HostRow& row) {
    Eprom27 chip(spec);
    const ReadResult r = read_row(chip, spec, row);
    DS_ASSERT_NO_VIOLATIONS(chip);
    assert_read_matches(r, row.size, read_cite(spec));
}

void test_2716_read(void) {
    strict_read(i2716(), HOST_2716);
}
/* 2716.pdf p.1 Figure 1 Pin Configuration. */
void test_2716_pin_map_matches_the_datasheet(void) {
    assert_pin_map(i2716(), HOST_2716);
}
void test_2732a_read(void) {
    strict_read(i2732a(), HOST_2732);
}
/* 2732A.pdf p.1 Figure 2 Pin Configuration. */
void test_2732a_pin_map_matches_the_datasheet(void) {
    assert_pin_map(i2732a(), HOST_2732);
}
void test_tms2516_read(void) {
    strict_read(tms2516(), HOST_TMS2516);
}
/* Memory_Datasheets/27/TMS2516.pdf p.1 24-pin dual-in-line package. */
void test_tms2516_pin_map_matches_the_datasheet(void) {
    assert_pin_map(tms2516(), HOST_TMS2516);
}
void test_am2716_read(void) {
    strict_read(am2716(), HOST_AM2716);
}
/* Memory_Datasheets/29/AM2716.pdf p.1 CONNECTION DIAGRAM. */
void test_am2716_pin_map_matches_the_datasheet(void) {
    assert_pin_map(am2716(), HOST_AM2716);
}
void test_mbm2716_read(void) {
    strict_read(mbm2716(), HOST_MBM2716);
}
/* Memory_Datasheets/29/MBM2716.pdf p.1 PIN ASSIGNMENT. */
void test_mbm2716_pin_map_matches_the_datasheet(void) {
    assert_pin_map(mbm2716(), HOST_MBM2716);
}
void test_nmc27c16_read(void) {
    strict_read(nmc27c16(), HOST_NMC27C16);
}
/* Memory_Datasheets/29/NMC27C16.pdf p.2 Connection Diagram. */
void test_nmc27c16_pin_map_matches_the_datasheet(void) {
    assert_pin_map(nmc27c16(), HOST_NMC27C16);
}
void test_nmc27c16b_read(void) {
    strict_read(nmc27c16b(), HOST_NMC27C16B);
}
/* Memory_Datasheets/29/NMC27C16B.pdf p.2 Connection Diagram. */
void test_nmc27c16b_pin_map_matches_the_datasheet(void) {
    assert_pin_map(nmc27c16b(), HOST_NMC27C16B);
}
void test_am2716b_read(void) {
    strict_read(am2716b(), HOST_AM2716B);
}
/* Memory_Datasheets/29/AM2716B-AM2732B.pdf p.2 CONNECTION DIAGRAMS (DIP, notes 1 and 2). */
void test_am2716b_pin_map_matches_the_datasheet(void) {
    assert_pin_map(am2716b(), HOST_AM2716B);
}
void test_2732_read(void) {
    strict_read(i2732(), HOST_2732);
}
/* Memory_Datasheets/30/2732.pdf p.3 2732 PIN CONFIGURATION. */
void test_2732_pin_map_matches_the_datasheet(void) {
    assert_pin_map(i2732(), HOST_2732);
}
void test_etc2732_read(void) {
    strict_read(etc2732(), HOST_ETC2732);
}
/* Memory_Datasheets/30/ETC2732.pdf p.1 PIN CONNECTIONS. */
void test_etc2732_pin_map_matches_the_datasheet(void) {
    assert_pin_map(etc2732(), HOST_ETC2732);
}
void test_m2732a_read(void) {
    strict_read(m2732a(), HOST_M2732A);
}
/* Memory_Datasheets/30/M2732A.pdf p.2 Figure 2 DIP Pin Connections. */
void test_m2732a_pin_map_matches_the_datasheet(void) {
    assert_pin_map(m2732a(), HOST_M2732A);
}
void test_mbm2732_read(void) {
    strict_read(mbm2732(), HOST_MBM2732);
}
/* Memory_Datasheets/30/MBM2732.pdf p.1 PIN ASSIGNMENT. */
void test_mbm2732_pin_map_matches_the_datasheet(void) {
    assert_pin_map(mbm2732(), HOST_MBM2732);
}
void test_tms2732a_read(void) {
    strict_read(tms2732a(), HOST_TMS2732A);
}
/* Memory_Datasheets/30/TMS2732A.pdf p.1 J package (top view). */
void test_tms2732a_pin_map_matches_the_datasheet(void) {
    assert_pin_map(tms2732a(), HOST_TMS2732A);
}
void test_nmc27c32b_nsc_read(void) {
    strict_read(nmc27c32b(), HOST_NMC27C32B_NSC);
}
/* Memory_Datasheets/30/NMC27C32B.pdf p.2 Connection Diagram. */
void test_nmc27c32b_nsc_pin_map_matches_the_datasheet(void) {
    assert_pin_map(nmc27c32b(), HOST_NMC27C32B_NSC);
}
void test_nmc27c32b_read(void) {
    strict_read(nmc27c32b(), HOST_NMC27C32B);
}
/* Memory_Datasheets/30/NMC27C32B.pdf p.2 Connection Diagram. */
void test_nmc27c32b_pin_map_matches_the_datasheet(void) {
    assert_pin_map(nmc27c32b(), HOST_NMC27C32B);
}
void test_am2732b_read(void) {
    strict_read(am2732b(), HOST_AM2732B);
}
/* Memory_Datasheets/29/AM2716B-AM2732B.pdf p.2 CONNECTION DIAGRAMS (DIP, notes 1 and 2). */
void test_am2732b_pin_map_matches_the_datasheet(void) {
    assert_pin_map(am2732b(), HOST_AM2732B);
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv)) return r;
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
    RUN_TEST(test_am2716b_write);
    RUN_TEST(test_am2716b_write_breaks_only_tracked_rules);
    RUN_TEST(test_tms2716_write);
    RUN_TEST(test_tms2716_pin_map_matches_the_datasheet);
    RUN_TEST(test_2732_write);
    RUN_TEST(test_2732_write_breaks_only_tracked_rules);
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
    RUN_TEST(test_am2732b_write);
    RUN_TEST(test_am2732b_write_breaks_only_tracked_rules);
    RUN_TEST(test_2716_read);
    RUN_TEST(test_2716_pin_map_matches_the_datasheet);
    RUN_TEST(test_2732a_read);
    RUN_TEST(test_2732a_pin_map_matches_the_datasheet);
    RUN_TEST(test_tms2516_read);
    RUN_TEST(test_tms2516_pin_map_matches_the_datasheet);
    RUN_TEST(test_am2716_read);
    RUN_TEST(test_am2716_pin_map_matches_the_datasheet);
    RUN_TEST(test_mbm2716_read);
    RUN_TEST(test_mbm2716_pin_map_matches_the_datasheet);
    RUN_TEST(test_nmc27c16_read);
    RUN_TEST(test_nmc27c16_pin_map_matches_the_datasheet);
    RUN_TEST(test_nmc27c16b_read);
    RUN_TEST(test_nmc27c16b_pin_map_matches_the_datasheet);
    RUN_TEST(test_am2716b_read);
    RUN_TEST(test_am2716b_pin_map_matches_the_datasheet);
    RUN_TEST(test_2732_read);
    RUN_TEST(test_2732_pin_map_matches_the_datasheet);
    RUN_TEST(test_etc2732_read);
    RUN_TEST(test_etc2732_pin_map_matches_the_datasheet);
    RUN_TEST(test_m2732a_read);
    RUN_TEST(test_m2732a_pin_map_matches_the_datasheet);
    RUN_TEST(test_mbm2732_read);
    RUN_TEST(test_mbm2732_pin_map_matches_the_datasheet);
    RUN_TEST(test_tms2732a_read);
    RUN_TEST(test_tms2732a_pin_map_matches_the_datasheet);
    RUN_TEST(test_nmc27c32b_nsc_read);
    RUN_TEST(test_nmc27c32b_nsc_pin_map_matches_the_datasheet);
    RUN_TEST(test_nmc27c32b_read);
    RUN_TEST(test_nmc27c32b_pin_map_matches_the_datasheet);
    RUN_TEST(test_am2732b_read);
    RUN_TEST(test_am2732b_pin_map_matches_the_datasheet);
    return UNITY_END();
}
