/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Self-tests of the pinout helpers (_shared/ds_models/pinout.h): the
 * generated socket table (_shared/ds_pinouts.h) agrees with the socket
 * model, the pin-name tokens, and the bus that part_bus() wires a part
 * with.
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

/* AT28C256.pdf p.4 1. Package Types, 28-lead PDIP. */
static const Pinout kAt28c256 = {"AT28C256.pdf p.4 Package Types (28-lead PDIP)", 28,
                                 {"A14", "A12", "A7", "A6", "A5", "A4", "A3", "A2", "A1", "A0",
                                  "DQ0", "DQ1", "DQ2", "GND", "DQ3", "DQ4", "DQ5", "DQ6", "DQ7", "CE",
                                  "A10", "OE", "A11", "A9", "A8", "A13", "WE", "VCC"}};

static const bus_config_t kRow040 =  /* not a host map: a pinout self-test map. */
    pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 21}, 22);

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
    RUN_TEST(test_pinout_socket_table_agrees_with_the_socket);
    RUN_TEST(test_pinout_tokens);
    RUN_TEST(test_pinout_part_bus_is_the_datasheet_wiring);
}
