/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * A control latch that captured a data byte during a read.
 *
 * The control latch shares the data bus with the chip. On a 328PB board a
 * strobe glitch while the chip drove the bus made the latch capture a data
 * byte. A byte with the regulator and the A9 and VPE bits set puts VPP on a
 * W27C512, and the read pulses then erase it. The register cache still held
 * the correct value, so rurp_write_to_register skipped every later write.
 *
 * This suite checks that memory_get_data() writes the cached control value
 * to the latch again before it returns, so the latch never keeps a captured
 * byte past one read cycle.
 */

#include <Arduino.h>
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
extern "C" void clear_strobes();
extern "C" int strobe_overflowed();
extern "C" void set_read_glitch(int read_index, uint8_t chip_byte);
extern "C" int control_latch_value();
extern "C" rurp_configuration_t* rurp_get_config();

void setUp(void) {
    ArduinoFakeReset();
    When(OverloadedMethod(ArduinoFake(Serial), write, size_t(uint8_t))).AlwaysReturn(1);
    When(OverloadedMethod(ArduinoFake(Serial), write, size_t(const uint8_t*, size_t))).AlwaysReturn(1);
    When(Method(ArduinoFake(Serial), flush)).AlwaysReturn();
    When(Method(ArduinoFake(), delay)).AlwaysReturn();
    When(Method(ArduinoFake(), delayMicroseconds)).AlwaysReturn();
    When(Method(ArduinoFake(), millis)).AlwaysReturn(0);
    rurp_get_config()->hardware_revision = REVISION_2_0;
    reset_register_cache(0, 0, 0);
    set_read_glitch(-1, 0xFF);
}

void tearDown(void) {
    rurp_get_config()->hardware_revision = 0;
}

/* A 28-pin 27C512-class read: protocol 0x07, no per-line remap. */
static firestarter_handle_t make_read_handle(void) {
    firestarter_handle_t h = {};
    h.protocol = 0x07;
    h.pins = 28;
    h.mem_size = 0x10000;
    h.cmd = CMD_READ;
    h.response_code = RESPONSE_CODE_OK;
    memset(h.bus_config.address_lines, 0xFF, sizeof(h.bus_config.address_lines));
    h.bus_config.address_mask = 0xFFFF;
    h.bus_config.rw_line = 0xFF;
    h.bus_config.vpp_line = 0xFF;
    configure_memory(&h);
    reset_register_cache(0, 0, 0);
    return h;
}

static uint8_t physical_control(void) {
    return rurp_map_ctrl_reg_for_hardware_revision(rurp_read_from_register(CONTROL_REGISTER));
}

/* The latch captures 0xFF (regulator, A9 and VPE bits set) during a byte
 * read. After memory_get_data returns, the latch holds the cached value. */
void test_captured_byte_is_overwritten_before_the_read_returns(void) {
    firestarter_handle_t h = make_read_handle();
    h.firestarter_get_data(&h, 0x1233);  // sets the address and control latches
    clear_strobes();
    set_read_glitch(0, 0xFF);

    h.firestarter_get_data(&h, 0x1234);

    TEST_ASSERT_FALSE(strobe_overflowed());
    TEST_ASSERT_EQUAL_HEX8(0, physical_control() & (CTRL_VPP_REGULATOR_ENABLE_REV2 | CTRL_VPP_A9_ENABLE_REV2 |
                                                    CTRL_VPE_ENABLE_REV2));
    TEST_ASSERT_EQUAL_INT_MESSAGE(physical_control(), control_latch_value(),
                                  "the control latch keeps the captured data byte");
}

/* In a run of reads, a glitch in the middle does not carry over to the next
 * byte: each byte ends with the cached value in the latch. */
void test_each_byte_ends_with_the_cached_control_value(void) {
    firestarter_handle_t h = make_read_handle();
    clear_strobes();
    h.firestarter_get_data(&h, 0);
    for (uint32_t a = 1; a < 8; a++) {
        set_read_glitch(a == 4 ? 0 : -1, 0x86);
        h.firestarter_get_data(&h, a);
        TEST_ASSERT_FALSE(strobe_overflowed());
        TEST_ASSERT_EQUAL_INT_MESSAGE(physical_control(), control_latch_value(),
                                      "a byte read left the control latch with another value");
    }
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_captured_byte_is_overwritten_before_the_read_returns);
    RUN_TEST(test_each_byte_ends_with_the_cached_control_value);
    return UNITY_END();
}
