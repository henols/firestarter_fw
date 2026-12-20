/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Protocols 0x07 (28-pin EPROM) and 0x08 (32-pin EPROM), configure_eprom,
 * against datasheet models (_shared/ds_models/eprom27.h) of the ST M27C512
 * and M27C1001, the Intel 2764A and the Winbond W27C512.
 *
 * Each test runs the real handler through the virtual socket and asserts what
 * the datasheet requires. The clock checks only minimum times
 * (_shared/ds_socket.h).
 *
 * Not tested, because the shield cannot do it and no firmware change can:
 * the datasheets program at a raised VCC (6.25 V on the M27C512 and
 * M27C1001, 6.0 V on the 2764A) and verify every byte at two VCC levels
 * (M27C512.pdf p. 7 Figure 4: 6 V and 4.2 V). The shield supplies 5 V.
 */

#include <Arduino.h>
#include <ArduinoFake.h>
#include <unity.h>

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/eprom27.h"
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

static const Wiring VPP_ON_OE = {CTRL_VPE_ENABLE, true};
static const Wiring VPP_ON_PIN_1 = {CTRL_VPP_P1_ENABLE, true};

/* M27C512.pdf p. 7 Figure 4 and 2.6 "PRESTO IIB": 100 us pulses on E, a
 * verify after each, at most 25, no overprogram pulse. p. 16 Table 13: tPW
 * 95-105 us, tVPHEL 2 us. p. 8 2.8: verify with G at VIL. Electronic
 * signature 20h/3Dh. */
static const EpromSpec M27C512 = {"M27C512", "M27C512.pdf p.7 Figure 4", "M27C512.pdf p.16 Table 13",
                                  0x10000, CE_LOW, true, false, 95, 105, 25, 0, 2, 0x20, 0x3D, 0, 0};

/* M27C1001.pdf p. 9 2.5: "E is at VIL and P is pulsed to VIL"; p. 10 Figure
 * 5 Presto II: 100 us pulses, at most 25. p. 17 Table 11: tPLPH 95-105 us,
 * tELPL (E low to P low) 2 us min, tVPHPL 2 us. Signature 20h/05h. */
static const EpromSpec M27C1001 = {"M27C1001", "M27C1001.pdf p.10 Figure 5", "M27C1001.pdf p.17 Table 11",
                                   0x20000, PGM_LOW, false, true, 95, 105, 25, 0, 2, 0x20, 0x05, 0, 0};

/* 2764A.pdf p. 5 "inteligent Programming Algorithm": 1 ms initial pulses, up
 * to 25 per byte, then one overprogram pulse of 3X ms (X = the initial pulses
 * the byte needed). p. 8: tPW 0.95-1.05 ms, tOPW 2.85-78.75 ms, tVPS 2 us.
 * Identifier 89h/08h. */
static const EpromSpec I2764A = {"2764A", "2764A.pdf p.5 inteligent Programming", "2764A.pdf p.8 A.C. Programming",
                                 0x2000, PGM_LOW, false, false, 950, 1050, 25, 3, 2, 0x89, 0x08, 0, 0};

/* W27C512.pdf p. 2 "Erase Mode": OE/VPP and A9 at VPE (14 V), A0 low, "all
 * other address pins low and data input pins high", then a CE low pulse.
 * p. 7: TPWE 95-105 ms, TPWP 95-105 us. Identifier DAh/08h. */
static const EpromSpec W27C512 = {"W27C512", "W27C512.pdf p.2 Erase Mode", "W27C512.pdf p.7 AC Programming/Erase",
                                  0x10000, CE_LOW, true, false, 95, 105, 25, 0, 2, 0xDA, 0x08, 95000, 105000};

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

/* M27C512.pdf p. 7 Figure 4 (PRESTO IIB) and p. 16 Table 13. */
void test_m27c512_write_with_presto_iib(void) {
    Eprom27 chip(M27C512);
    attach(&chip, BUS_27512, VPP_ON_OE);
    firestarter_handle_t h = handle_for(0x07, 28, M27C512, CMD_WRITE, BUS_27512, 12750, 100);
    uint8_t rc = write_pattern(&h, 0x1000, 64);
    chip.finish(now_us());
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    assert_written(chip, 0x1000, 64);
    TEST_ASSERT_FALSE_MESSAGE(vpp_on(), "VPP must be off at the end");
}

/* M27C512.pdf p. 7 Figure 4: "100us Pulse ... VERIFY ... ++n = 25": a byte
 * that needs three pulses gets a verify after each and programs. */
void test_m27c512_byte_that_needs_three_pulses_programs(void) {
    Eprom27 chip(M27C512);
    chip.pulses_needed[0x1003] = 3;
    attach(&chip, BUS_27512, VPP_ON_OE);
    firestarter_handle_t h = handle_for(0x07, 28, M27C512, CMD_WRITE, BUS_27512, 12750, 100);
    uint8_t rc = write_pattern(&h, 0x1000, 16);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    DS_ASSERT_NO_VIOLATIONS(chip);
    assert_written(chip, 0x1000, 16);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(3, chip.pulses[0x1003], "three pulses for the slow byte");
}

/* M27C512.pdf p. 7 Figure 4: after 25 pulses with no verify, FAIL. */
void test_m27c512_byte_that_never_programs_fails_after_25_pulses(void) {
    Eprom27 chip(M27C512);
    chip.pulses_needed[0x1005] = 1000;
    attach(&chip, BUS_27512, VPP_ON_OE);
    firestarter_handle_t h = handle_for(0x07, 28, M27C512, CMD_WRITE, BUS_27512, 12750, 100);
    uint8_t rc = write_pattern(&h, 0x1000, 8);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "M27C512.pdf p.7 Figure 4: FAIL after 25 pulses");
    TEST_ASSERT_TRUE_MESSAGE(sent(MSG_ERR_MAX_PULSES), ids_text().c_str());
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(25, chip.pulses[0x1005], "M27C512.pdf p.7 Figure 4: exactly 25 pulses");
    TEST_ASSERT_FALSE_MESSAGE(vpp_on(), "VPP must be off after the failure");
}

/* M27C512.pdf p. 8 2.9 "Electronic Signature": A9 at VH, A0 selects the
 * manufacturer (20h) or device (3Dh) code. */
void test_m27c512_check_chip_id(void) {
    Eprom27 chip(M27C512);
    attach(&chip, BUS_27512, VPP_ON_OE);
    firestarter_handle_t h = handle_for(0x07, 28, M27C512, CMD_CHECK_CHIP_ID, BUS_27512, 12750, 100);
    h.chip_id = 0x203D;
    uint8_t rc = run(&h, 0, nullptr, 0);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
}

/* M27C1001.pdf p. 9 2.5: programming mode is "E at VIL and P pulsed to VIL";
 * p. 10 2.7: "A TTL low level pulse applied to a M27C1001's P input, with E
 * low". p. 17 Table 11: tELPL, E low to P low, 2 us min. */
void test_m27c1001_write_with_presto_ii(void) {
    DS_KNOWN_FAILURE("pulse on /CE, not on /PGM");
    Eprom27 chip(M27C1001);
    attach(&chip, BUS_27C010, VPP_ON_PIN_1);
    firestarter_handle_t h = handle_for(0x08, 32, M27C1001, CMD_WRITE, BUS_27C010, 12750, 100);
    uint8_t rc = write_pattern(&h, 0x1FF00, 32);
    chip.finish(now_us());
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    assert_written(chip, 0x1FF00, 32);
}

/* 2764A.pdf p. 5: after a byte verifies at X initial 1 ms pulses, one
 * overprogram pulse of 3X ms. p. 8: tOPW 2.85-78.75 ms. */
void test_2764a_write_with_inteligent_programming(void) {
    DS_KNOWN_FAILURE("no 3X ms overprogram pulse");
    Eprom27 chip(I2764A);
    chip.pulses_needed[0x0102] = 2;
    attach(&chip, BUS_2764, VPP_ON_PIN_1);
    firestarter_handle_t h = handle_for(0x07, 28, I2764A, CMD_WRITE, BUS_2764, 12500, 1000);
    uint8_t rc = write_pattern(&h, 0x0100, 8);
    chip.finish(now_us());
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    assert_written(chip, 0x0100, 8);
}

/* W27C512.pdf p. 2 "Erase Mode" and p. 7 TPWE 95-105 ms: OE/VPP and A9 at
 * 14 V, address pins low, data pins high, one CE low pulse. */
void test_w27c512_electrical_erase(void) {
    DS_KNOWN_FAILURE("data pins not high during erase");
    Eprom27 chip(W27C512);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    attach(&chip, BUS_27512, VPP_ON_OE);
    firestarter_handle_t h = handle_for(0x07, 28, W27C512, CMD_ERASE, BUS_27512, 14000, 100);
    uint8_t rc = run(&h, 0, nullptr, 0);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, chip.erases, "W27C512.pdf p.2: one erase pulse");
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0xFFFF]);
    TEST_ASSERT_FALSE_MESSAGE(vpp_on(), "VPP must be off at the end");
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_m27c512_write_with_presto_iib);
    RUN_TEST(test_m27c512_byte_that_needs_three_pulses_programs);
    RUN_TEST(test_m27c512_byte_that_never_programs_fails_after_25_pulses);
    RUN_TEST(test_m27c512_check_chip_id);
    RUN_TEST(test_m27c1001_write_with_presto_ii);
    RUN_TEST(test_2764a_write_with_inteligent_programming);
    RUN_TEST(test_w27c512_electrical_erase);
    return UNITY_END();
}
