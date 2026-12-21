/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Protocol 0x0B (24-pin EPROM, configure_eprom) against datasheet models
 * (_shared/ds_models/eprom27.h, specs and feature matrix in eprom27_parts.h)
 * of the Intel 2716 and 2732A. Both are programmed with ONE pulse of about
 * 50 ms per byte. Neither datasheet has a verify-and-repeat algorithm.
 *
 * Each test runs the real handler through the virtual socket and asserts what
 * the datasheet requires. The rail is the database VPP of the part (25 V for
 * both), because the operator sets the regulator to the value that the host
 * shows. The clock checks only minimum times (_shared/ds_socket.h).
 *
 * A datasheet rule is a hard rule: a test that the firmware fails is a known
 * failure with its GitHub issue, and its assertions stay strict.
 */

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/eprom27_parts.h"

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
#define I_2716 "#256"   /* 2716: 500 us /CE-low pulses, not one 50 ms CE high pulse */
#define K_2716 "vpp_standby tOES tDH tAH tPW vpp_drop"
#define I_2732A "#257" /* 2732A row: VPP 25 V and 500 us pulses */
#define K_2732A "vpp_abs mode tPW"

/* A write of 4 bytes of pattern() at start, as the host sends it for the
 * INTEL rows: the database VPP and 500 us pulses. VPP_ON_PIN_1 is pin 21 of
 * the 2716 through JP4. */
static uint8_t write(Eprom27& chip, const bus_config_t& bus, rurp_register_t vpp_route, uint32_t start) {
    attach(&chip, bus, vpp_route);
    firestarter_handle_t h = make_handle(PROTO_EPROM_24PIN, CMD_WRITE, 24, (uint32_t)chip.mem.size(), bus, DB_FLAGS_NONE);
    h.vpp_mv = DB_VPP;
    h.pulse_delay = 500;
    return write_pattern(&h, start, 4);
}

/* 2716.pdf p.2: one 45-55 ms active-high pulse on CE/PGM per byte. CE/PGM
 * low with VPP on is Program Inhibit. The host sends 500 us (INTEL M2716
 * row). */
void test_2716_write_with_one_50_ms_active_high_pulse(void) {
    DS_KNOWN_FAILURE(I_2716, "500 us CE-low pulses, 2716 needs one 50 ms CE-high pulse");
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

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_2716_write_with_one_50_ms_active_high_pulse);
    RUN_TEST(test_2716_write_breaks_only_tracked_rules);
    RUN_TEST(test_2732a_write_with_one_50_ms_pulse);
    RUN_TEST(test_2732a_write_breaks_only_tracked_rules);
    return UNITY_END();
}
