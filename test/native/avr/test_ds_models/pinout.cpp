/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Self-tests of the pinout check (_shared/ds_models/pinout.h): the socket
 * table agrees with the socket model, a row that agrees with its pinout
 * passes, and each kind of wrong row fails with the pin named.
 */

#include <unity.h>

#include <string>

#include "../_shared/ds_models/pinout.h"
#include "selftest.h"

using namespace ds;

/* AM29F040B.pdf p.4 Connection Diagrams, 32-pin PDIP. */
static const Pinout kAm29f040b = {"AM29F040B.pdf p.4 Connection Diagrams (PDIP)", 32,
                                  {"A18", "A16", "A15", "A12", "A7", "A6", "A5", "A4", "A3", "A2", "A1",
                                   "A0", "DQ0", "DQ1", "DQ2", "GND", "DQ3", "DQ4", "DQ5", "DQ6", "DQ7", "CE",
                                   "A10", "OE", "A11", "A9", "A8", "A13", "A14", "A17", "WE", "VCC"}};

/* AM29F002B.pdf p.6 Connection Diagrams, 32-pin PDIP: RESET# on pin 1. */
static Pinout am29f002() {
    Pinout p = kAm29f040b;
    p.cite = "AM29F002B.pdf p.6 Connection Diagrams (PDIP)";
    p.pin[0] = "RESET";
    return p;
}

/* AT28C256.pdf p.4 1. Package Types, 28-lead PDIP. */
static const Pinout kAt28c256 = {"AT28C256.pdf p.4 Package Types (28-lead PDIP)", 28,
                                 {"A14", "A12", "A7", "A6", "A5", "A4", "A3", "A2", "A1", "A0",
                                  "DQ0", "DQ1", "DQ2", "GND", "DQ3", "DQ4", "DQ5", "DQ6", "DQ7", "CE",
                                  "A10", "OE", "A11", "A9", "A8", "A13", "WE", "VCC"}};

static const bus_config_t kRow040 =  /* not a host map: a pinout self-test map. */
    pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 21}, 22);

#define ASSERT_AGREES(v) TEST_ASSERT_TRUE_MESSAGE((v).empty(), joined(v).c_str())
#define ASSERT_NAMES(v, text)                                                                        \
    TEST_ASSERT_TRUE_MESSAGE(joined(v).find(text) != std::string::npos,                               \
                             (std::string("expected \"") + text + "\" in: " + joined(v)).c_str())

/* The socket table and the socket model take the same schematic nets. */
void test_pinout_socket_table_agrees_with_the_socket(void) {
    TEST_ASSERT_EQUAL_UINT8(p1_pin_line(1), kSocketLine[1]);
    TEST_ASSERT_EQUAL_UINT8(p1_pin_line(3), kSocketLine[3]);
    TEST_ASSERT_EQUAL_UINT8(p1_pin_line(25), kSocketLine[25]);
    TEST_ASSERT_EQUAL_UINT8(kP28Line, kSocketLine[28]);
    TEST_ASSERT_EQUAL_UINT8(kP30Line, kSocketLine[30]);
    TEST_ASSERT_EQUAL_UINT8(16, kSocketLine[2]);  /* U4 Q5 */
    TEST_ASSERT_EQUAL_UINT8(22, kSocketLine[31]); /* U4 Q6, ~RW */
    TEST_ASSERT_EQUAL_UINT8(9, kSocketLine[26]);  /* A9, the A9 rail route */
    TEST_ASSERT_EQUAL_STRING("OE", kSocketNet[24]);
    TEST_ASSERT_EQUAL_STRING("CE", kSocketNet[22]);
}

void test_pinout_tokens(void) {
    TEST_ASSERT_TRUE(has_token("OE/VPP", "VPP"));
    TEST_ASSERT_TRUE(has_token("OE/VPP", "OE"));
    TEST_ASSERT_FALSE(has_token("OE/VPP", "VP"));
    TEST_ASSERT_EQUAL_INT(9, address_bit("A9/VID"));
    TEST_ASSERT_EQUAL_INT(-1, address_bit("DQ1"));
    TEST_ASSERT_EQUAL_INT(-1, address_bit("A"));
}

void test_pinout_row_that_agrees_passes(void) {
    ASSERT_AGREES(check_pinout(kAm29f040b, 32, 0x80000, kRow040));
    /* not a host map: a pinout self-test map. */
    ASSERT_AGREES(check_pinout(kAt28c256, 28, 0x8000, pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 15}, 14)));
}

void test_pinout_swapped_address_lines_fail(void) {
    /* not a host map: a pinout self-test map. */
    const bus_config_t bus = pin_map({1, 0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 21}, 22);
    const std::vector<std::string> v = check_pinout(kAm29f040b, 32, 0x80000, bus);
    ASSERT_NAMES(v, "pin 12 (socket 12, line 0): datasheet A0, row A1");
    ASSERT_NAMES(v, "pin 11 (socket 11, line 1): datasheet A1, row A0");
}

void test_pinout_missing_address_line_fails(void) {
    /* not a host map: a pinout self-test map. */
    const bus_config_t bus = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20}, 22);
    ASSERT_NAMES(check_pinout(kAm29f040b, 32, 0x80000, bus), "datasheet A18, row no address line");
}

void test_pinout_rw_on_an_address_pin_fails(void) {
    /* not a host map: a pinout self-test map. */
    const bus_config_t bus = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 21}, 14);
    const std::vector<std::string> v = check_pinout(kAm29f040b, 32, 0x80000, bus);
    ASSERT_NAMES(v, "datasheet A14, row rw");
    ASSERT_NAMES(v, "pin 31 (socket 31, line 22): datasheet WE, row not the rw line");
}

void test_pinout_vpp_on_we_fails(void) {
    bus_config_t bus = kRow040;
    bus.vpp_line = 22;
    ASSERT_NAMES(check_pinout(kAm29f040b, 32, 0x80000, bus), "datasheet WE, row vpp");
}

void test_pinout_reset_not_held_high_fails(void) {
    const Pinout p = am29f002();
    /* not a host map: a pinout self-test map. */
    const bus_config_t low = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20}, 22);
    ASSERT_NAMES(check_pinout(p, 32, 0x40000, low), "pin 1 (socket 1, line 21): datasheet RESET, row not held high");
    const bus_config_t high =  /* not a host map: a pinout self-test map. */
        pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20}, 22, 0xFF, 1u << 21);
    ASSERT_AGREES(check_pinout(p, 32, 0x40000, high));
}

void test_pinout_static_high_on_an_address_pin_fails(void) {
    bus_config_t bus = kRow040;
    bus.static_high_mask = 1u << 20;
    ASSERT_NAMES(check_pinout(kAm29f040b, 32, 0x80000, bus), "datasheet A17, row held high");
}

void test_pinout_wrong_package_fails(void) {
    ASSERT_NAMES(check_pinout(kAt28c256, 32, 0x8000, kRow040), "package: datasheet DIP28, row DIP32");
}

void test_pinout_fixed_net_on_a_wrong_pin_fails(void) {
    Pinout p = kAm29f040b;
    std::swap(p.pin[21], p.pin[23]); /* /CE and /OE swapped in the drawing */
    ASSERT_NAMES(check_pinout(p, 32, 0x80000, kRow040), "pin 22 (socket 22): datasheet OE, row socket net CE");
}

/* TMS2716.pdf p.1: VDD on pin 19, A10 on pin 20 (socket 24, the /OE net),
 * VBB on pin 21. The 2716 row puts A10 on pin 19 and VPP on pin 21. No row
 * can serve these three pins, so each difference is HARDWARE. */
void test_pinout_pins_that_no_row_can_serve_are_hardware(void) {
    Pinout p = {"TMS2716.pdf p.1 24-pin dual-in-line package", 24,
                {"A7", "A6", "A5", "A4", "A3", "A2", "A1", "A0", "DQ0", "DQ1", "DQ2", "GND",
                 "DQ3", "DQ4", "DQ5", "DQ6", "DQ7", "CE/PROGRAM", "VDD", "A10", "VBB", "A9", "A8", "VCC/PE"}};
    /* not a host map: a pinout self-test map. */
    const bus_config_t row = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10}, kNoLine, 11);
    std::vector<std::string> hw;
    ASSERT_AGREES(check_pinout(p, 24, 0x800, row, &hw));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(3, (uint32_t)hw.size(), joined(hw).c_str());
    ASSERT_NAMES(hw, "pin 19 (socket 23, line 10): datasheet VDD, row A10");
    ASSERT_NAMES(hw, "pin 20 (socket 24): datasheet A10, row socket net OE");
    ASSERT_NAMES(hw, "pin 21 (socket 25, line 11): datasheet VBB, row vpp");
    /* A difference at a pin that a row can serve stays a row difference. */
    bus_config_t swapped = row;
    std::swap(swapped.address_lines[0], swapped.address_lines[1]);
    hw.clear();
    ASSERT_NAMES(check_pinout(p, 24, 0x800, swapped, &hw), "pin 8 (socket 12, line 0): datasheet A0, row A1");
}

void test_pinout_part_bus_is_the_datasheet_wiring(void) {
    const bus_config_t b = part_bus(kAm29f040b);
    for (uint8_t i = 0; i < 19; i++) TEST_ASSERT_EQUAL_UINT8(kRow040.address_lines[i], b.address_lines[i]);
    TEST_ASSERT_EQUAL_UINT8(kNoLine, b.address_lines[19]);
    TEST_ASSERT_EQUAL_UINT8(22, b.rw_line);
    TEST_ASSERT_EQUAL_UINT8(kNoLine, b.vpp_line);
    TEST_ASSERT_EQUAL_UINT32(kRow040.address_mask, b.address_mask);
    const bus_config_t c = part_bus(kAt28c256);
    TEST_ASSERT_EQUAL_UINT8(15, c.address_lines[14]); /* A14 on pin 1, socket 3 */
    TEST_ASSERT_EQUAL_UINT8(14, c.rw_line);           /* /WE on pin 27, socket 29 */
}

void run_pinout_tests(void) {
    RUN_TEST(test_pinout_pins_that_no_row_can_serve_are_hardware);
    RUN_TEST(test_pinout_socket_table_agrees_with_the_socket);
    RUN_TEST(test_pinout_tokens);
    RUN_TEST(test_pinout_row_that_agrees_passes);
    RUN_TEST(test_pinout_swapped_address_lines_fail);
    RUN_TEST(test_pinout_missing_address_line_fails);
    RUN_TEST(test_pinout_rw_on_an_address_pin_fails);
    RUN_TEST(test_pinout_vpp_on_we_fails);
    RUN_TEST(test_pinout_reset_not_held_high_fails);
    RUN_TEST(test_pinout_static_high_on_an_address_pin_fails);
    RUN_TEST(test_pinout_wrong_package_fails);
    RUN_TEST(test_pinout_fixed_net_on_a_wrong_pin_fails);
    RUN_TEST(test_pinout_part_bus_is_the_datasheet_wiring);
}
