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

#include <Arduino.h>
#include <ArduinoFake.h>
#include <unity.h>

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/eprom27_parts.h"
#include "firestarter.h"
#include "messages.h"

using namespace ds;

/* DIP24_2716 as the host sends it: A0-A10 on bus lines 0-10, VPP (pin 21) on
 * line 11 through JP4, line 13 held high. 2716.pdf p. 2 Table 1: CE/PGM is
 * pin 18, OE pin 20, VPP pin 21. */
static const bus_config_t BUS_2716 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10}, 0xFF, 11, (uint32_t)1 << 13);
/* DIP24_2732: A0-A11 on bus lines 0-11, VPP on /OE (pin 20), line 13 held
 * high. 2732A.pdf p. 4: OE/VPP is pin 20. */
static const bus_config_t BUS_2732 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}, 0xFF, 0xFF, (uint32_t)1 << 13);

static const Wiring VPP_ON_PIN_21 = {CTRL_VPP_P1_ENABLE, false};
static const Wiring VPP_ON_OE = {CTRL_VPE_ENABLE, false};

/* The database VPP of both parts (chip_database.json "vpp_mv"). */
static const uint16_t DB_VPP = 25000;

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

static uint8_t pattern(uint32_t i) {
    return (uint8_t)(i * 17u + 2u);
}

static uint8_t write_pattern(firestarter_handle_t* h, uint32_t start, uint32_t len) {
    std::vector<uint8_t> data(len);
    for (uint32_t i = 0; i < len; i++) {
        data[i] = pattern(i);
    }
    return run(h, start, data.data(), len);
}

/* The issues of the known failures, and the rule keys that each tracks. */
#define I_2716 "#256"   /* 2716: 500 us /CE-low pulses, not one 50 ms CE high pulse */
#define K_2716 "vpp_standby tOES tDH tAH tPW vpp_drop"
#define I_2732A "#257" /* 2732A row: VPP 25 V and 500 us pulses */
#define K_2732A "vpp_abs mode tPW"

static uint8_t i2716_write(Eprom27& chip) {
    attach(&chip, BUS_2716, VPP_ON_PIN_21);
    set_rail_mv(DB_VPP);
    firestarter_handle_t h = make_handle(0x0B, CMD_WRITE, 24, i2716().size, BUS_2716);
    h.vpp_mv = DB_VPP;
    h.pulse_delay = 500;
    uint8_t rc = write_pattern(&h, 0x100, 4);
    chip.finish(now_us());
    return rc;
}

static uint8_t i2732a_write(Eprom27& chip) {
    attach(&chip, BUS_2732, VPP_ON_OE);
    set_rail_mv(DB_VPP);
    firestarter_handle_t h = make_handle(0x0B, CMD_WRITE, 24, i2732a().size, BUS_2732);
    h.vpp_mv = DB_VPP;
    h.pulse_delay = 500;
    uint8_t rc = write_pattern(&h, 0x200, 4);
    chip.finish(now_us());
    return rc;
}

/* 2716.pdf p.2: one 45-55 ms active-high pulse on CE/PGM per byte. CE/PGM
 * low with VPP on is Program Inhibit. The host sends 500 us (INTEL M2716
 * row). */
void test_2716_write_with_one_50_ms_active_high_pulse(void) {
    DS_KNOWN_FAILURE(I_2716, "500 us CE-low pulses, 2716 needs one 50 ms CE-high pulse");
    Eprom27 chip(i2716());
    uint8_t rc = i2716_write(chip);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    for (uint32_t i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), chip.mem[0x100 + i], "the part must hold the written byte");
    }
}

/* Guard (every CI): the same write. Only the tracked rules break, and no
 * high voltage reaches a pin other than VPP. */
void test_2716_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(i2716());
    i2716_write(chip);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_2716, K_2716);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
}

/* 2732A.pdf p.4 and p.6: one CE low pulse of 20-55 ms (50 typical) per byte
 * with OE/VPP at 21 V +- 0.5 V. p.2 and p.4 CAUTION: 22 V absolute maximum
 * on OE/VPP. The host sends 500 us and the database VPP is 25 V (INTEL 2732A
 * row). */
void test_2732a_write_with_one_50_ms_pulse(void) {
    DS_KNOWN_FAILURE(I_2732A, "database VPP 25 V and 500 us pulses, 2732A needs 21 V and one 50 ms pulse");
    Eprom27 chip(i2732a());
    uint8_t rc = i2732a_write(chip);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    for (uint32_t i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), chip.mem[0x200 + i], "the part must hold the written byte");
    }
}

/* Guard (every CI): the same write. Only the tracked rules break. */
void test_2732a_write_breaks_only_tracked_rules(void) {
    Eprom27 chip(i2732a());
    i2732a_write(chip);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_2732A, K_2732A);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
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
