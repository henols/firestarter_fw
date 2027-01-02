/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Tests the address fast path of mem_util_set_address() against the real
 * register cache: each address write must leave the latches at the full
 * address (LSB, MSB and the top bits in the control register), whichever path
 * it takes.
 */

#include <ArduinoFake.h>
#include <unity.h>

extern "C" {
#include "memory.h"
#include "memory_utils.h"
}
#include "firestarter.h"
#include "rurp_pinout.h"
#include "rurp_shield.h"

using namespace fakeit;

extern "C" void reset_register_cache(uint8_t lsb, uint8_t msb, rurp_register_t ctrl);

static firestarter_handle_t s_handle;

void setUp(void) {
    ArduinoFakeReset();
    When(OverloadedMethod(ArduinoFake(Serial), write, size_t(uint8_t))).AlwaysReturn(1);
    When(OverloadedMethod(ArduinoFake(Serial), write, size_t(const uint8_t*, size_t))).AlwaysReturn(1);
    When(Method(ArduinoFake(Serial), flush)).AlwaysReturn();
    When(Method(ArduinoFake(), delay)).AlwaysReturn();
    When(Method(ArduinoFake(), delayMicroseconds)).AlwaysReturn();
    When(Method(ArduinoFake(), millis)).AlwaysReturn(0);
    s_handle = {};
    s_handle.protocol = 0x06;
    s_handle.pins = 32;
    s_handle.mem_size = 0x80000;
    s_handle.cmd = CMD_READ;
    s_handle.response_code = RESPONSE_CODE_OK;
    memset(s_handle.bus_config.address_lines, 0xFF, sizeof(s_handle.bus_config.address_lines));
    s_handle.bus_config.address_mask = 0x7FFFF;
    s_handle.bus_config.rw_line = 0xFF;
    s_handle.bus_config.vpp_line = 0xFF;
    configure_memory(&s_handle);
    reset_register_cache(0, 0, 0);
}

void tearDown(void) {}

static void assert_latched(uint32_t address, const char* msg) {
    TEST_ASSERT_EQUAL_HEX8_MESSAGE((uint8_t)address, rurp_read_from_register(LEAST_SIGNIFICANT_BYTE), msg);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE((uint8_t)(address >> 8), rurp_read_from_register(MOST_SIGNIFICANT_BYTE), msg);
    TEST_ASSERT_EQUAL_HEX32_MESSAGE(mem_util_calculate_top_address_register(&s_handle, address),
                                    rurp_read_from_register(CONTROL_REGISTER), msg);
}

/* The command cycles of a flash program: 5555h, 2AAAh, 5555h, then the
 * target. The MSB changes on each cycle, the top bits do not. */
void test_an_msb_change_latches_the_new_msb(void) {
    mem_util_set_address(&s_handle, 0x05555);
    mem_util_set_address(&s_handle, 0x02AAA);
    assert_latched(0x02AAA, "2AAAh after 5555h");
    mem_util_set_address(&s_handle, 0x05555);
    assert_latched(0x05555, "5555h after 2AAAh");
    mem_util_set_address(&s_handle, 0x0F1E2);
    assert_latched(0x0F1E2, "the target after 5555h");
}

void test_a_top_bit_change_latches_the_new_top_bits(void) {
    mem_util_set_address(&s_handle, 0x05555);
    mem_util_set_address(&s_handle, 0x35555);
    assert_latched(0x35555, "A16 and A17 set");
    mem_util_set_address(&s_handle, 0x02AAA);
    assert_latched(0x02AAA, "A16 and A17 clear again");
}

/* A control write between two addresses (the /WE bracket of a command) must
 * not survive the next address write. */
void test_a_control_change_takes_the_full_path(void) {
    mem_util_set_address(&s_handle, 0x05555);
    rurp_write_to_register(CONTROL_REGISTER, rurp_read_from_register(CONTROL_REGISTER) | CTRL_READ_WRITE);
    mem_util_set_address(&s_handle, 0x02AAA);
    assert_latched(0x02AAA, "the control register follows the address again");
}

/* Other code writes the MSB latch too (command_done() clears it). The next
 * address with the same MSB must write it again. */
void test_an_msb_latch_written_elsewhere_is_written_again(void) {
    mem_util_set_address(&s_handle, 0x01234);
    rurp_write_to_register(MOST_SIGNIFICANT_BYTE, 0x00);
    mem_util_set_address(&s_handle, 0x01235);
    assert_latched(0x01235, "the MSB after another writer cleared it");
}

/* A sequential read changes the LSB, and the MSB at each 256-byte step. */
void test_sequential_addresses_latch_each_address(void) {
    for (uint32_t a = 0x0FFF0; a < 0x10010; a++) {
        mem_util_set_address(&s_handle, a);
        char msg[48];
        snprintf(msg, sizeof(msg), "address 0x%05lX", (unsigned long)a);
        assert_latched(a, msg);
    }
}

int main(int argc, char** argv) {
    (void)argc; (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_an_msb_change_latches_the_new_msb);
    RUN_TEST(test_a_top_bit_change_latches_the_new_top_bits);
    RUN_TEST(test_a_control_change_takes_the_full_path);
    RUN_TEST(test_an_msb_latch_written_elsewhere_is_written_again);
    RUN_TEST(test_sequential_addresses_latch_each_address);
    return UNITY_END();
}
