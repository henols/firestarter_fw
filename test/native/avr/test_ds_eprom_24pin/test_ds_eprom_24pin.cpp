/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Protocol 0x0B (24-pin EPROM, configure_eprom) against datasheet models
 * (_shared/ds_models/eprom27.h) of the Intel 2716 and 2732A. Both are
 * programmed with ONE pulse of about 50 ms per byte; neither datasheet has a
 * verify-and-repeat algorithm.
 *
 * Each test runs the real handler through the virtual socket and asserts what
 * the datasheet requires. The clock checks only minimum times
 * (_shared/ds_socket.h).
 */

#include <Arduino.h>
#include <ArduinoFake.h>
#include <unity.h>

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/eprom27.h"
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

/* 2716.pdf p. 2 "Programming": with VPP at 25 V and OE at VIH, "a 50 msec,
 * active-high, TTL program pulse is applied to the CE input", maximum 55 ms;
 * Table 1: CE/PGM at VIL is Program Inhibit. p. 6: tPW 45-55 ms, tOES 2 us.
 * The 2716 has no identifier. */
static const EpromSpec I2716 = {"2716", "2716.pdf p.2 Programming", "2716.pdf p.6 A.C. Programming",
                                0x800, CE_HIGH, false, false, 45000, 55000, 1, 0, 2, 0, 0, 0, 0};

/* 2732A.pdf p. 4 "Programming": with OE/VPP at 21 V, "a 50 msec, active low,
 * TTL program pulse is applied to the CE input", maximum 55 ms. p. 6: tPW
 * 20-55 ms, tOES 2 us, VPP 21 V +- 0.5 V. */
static const EpromSpec I2732A = {"2732A", "2732A.pdf p.4 Programming", "2732A.pdf p.6 A.C. Programming",
                                 0x1000, CE_LOW, true, false, 20000, 55000, 1, 0, 2, 0, 0, 0, 0};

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

/* 2716.pdf p. 2: one 45-55 ms active-high pulse on CE/PGM per byte; CE/PGM
 * low with VPP on is Program Inhibit. The host sends 500 us (INTEL M2716
 * row). */
void test_2716_write_with_one_50_ms_active_high_pulse(void) {
    DS_KNOWN_FAILURE("500 us CE-low pulses, 2716 needs one 50 ms CE-high pulse");
    Eprom27 chip(I2716);
    attach(&chip, BUS_2716, VPP_ON_PIN_21);
    set_rail_mv(25000);
    firestarter_handle_t h = make_handle(0x0B, CMD_WRITE, 24, I2716.size, BUS_2716);
    h.vpp_mv = 25000;
    h.pulse_delay = 500;
    uint8_t rc = write_pattern(&h, 0x100, 4);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    for (uint32_t i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), chip.mem[0x100 + i], "the part must hold the written byte");
    }
}

/* 2732A.pdf p. 4 and p. 6: one CE low pulse of 20-55 ms (50 typical) per
 * byte with OE/VPP at 21 V. The host sends 500 us (INTEL 2732A row). */
void test_2732a_write_with_one_50_ms_pulse(void) {
    DS_KNOWN_FAILURE("500 us pulses, 2732A needs one 50 ms pulse");
    Eprom27 chip(I2732A);
    attach(&chip, BUS_2732, VPP_ON_OE);
    set_rail_mv(21000);
    firestarter_handle_t h = make_handle(0x0B, CMD_WRITE, 24, I2732A.size, BUS_2732);
    h.vpp_mv = 21000;
    h.pulse_delay = 500;
    uint8_t rc = write_pattern(&h, 0x200, 4);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    for (uint32_t i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), chip.mem[0x200 + i], "the part must hold the written byte");
    }
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_2716_write_with_one_50_ms_active_high_pulse);
    RUN_TEST(test_2732a_write_with_one_50_ms_pulse);
    return UNITY_END();
}
