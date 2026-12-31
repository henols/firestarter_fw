/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * 27C EPROM operations on a board whose VPP seam is DAC-controlled:
 *   - the check regulates to the row target before it routes the rail;
 *   - a regulation failure is an ERROR, FLAG_FORCE cannot override it, and
 *     the DAC control is disabled;
 *   - erase, chip-ID check and a write that needs a pre-erase are refused
 *     before any high-voltage bit is written.
 */

#include <Arduino.h>
#include <ArduinoFake.h>
#include <unity.h>

extern "C" {
#include "memory.h"
#include "messages.h"
}
#include "firestarter.h"
#include "rurp_pinout.h"
#include "rurp_shield.h"
#include "rurp_vpp.h"
#include "rurp_voltage_math.h"

using namespace fakeit;

extern "C" void set_mock_vpp_mv(uint16_t mv);
extern "C" void fake_vpp_reset(rurp_vpp_result_t r);
extern "C" int fake_vpp_target_calls(void);
extern "C" int fake_vpp_disable_calls(void);
extern "C" uint16_t fake_vpp_last_target(void);

#include "../_shared/bus_recording.h"

extern "C" void set_mock_hw_rev(uint8_t rev);

void setUp(void) {
    ArduinoFakeReset();
    When(Method(ArduinoFake(), delay)).AlwaysReturn();
    When(Method(ArduinoFake(), delayMicroseconds)).AlwaysReturn();
    When(Method(ArduinoFake(), millis)).AlwaysReturn(0);
    When(OverloadedMethod(ArduinoFake(Serial), write, size_t(uint8_t))).AlwaysReturn((size_t)1);
    When(OverloadedMethod(ArduinoFake(Serial), write, size_t(const uint8_t*, size_t))).AlwaysDo([](const uint8_t*, size_t n) -> size_t { return n; });
    When(Method(ArduinoFake(Serial), flush)).AlwaysReturn();
    clear_bus_recording();
    set_mock_vpp_mv(0);
    set_mock_hw_rev(1);
    fake_vpp_reset(RURP_VPP_OK);
    rurp_get_config()->r1 = VALUE_R1;
    rurp_get_config()->r2 = VALUE_R2;
    rurp_get_config()->bandgap_mv = 1019;
}

void tearDown(void) {}

static firestarter_handle_t make_handle(uint8_t cmd, uint32_t flags) {
    firestarter_handle_t h = {};
    h.protocol = 0x07;
    h.cmd = cmd;
    h.response_code = RESPONSE_CODE_OK;
    h.vpp_mv = 13000;
    h.chip_id = 0;
    h.mem_size = 65536;
    h.ctrl_flags = flags;
    return h;
}

static bool any_hv_write(void) {
    for (int i = 0; i < bus_recording_count(); i++) {
        if (recorded_reg(i) == CONTROL_REGISTER && (recorded_data(i) & EPROM_HV_ALL_OFF_MASK)) {
            return true;
        }
    }
    return false;
}

void test_write_check_regulates_to_the_row_target(void) {
    firestarter_handle_t h = make_handle(CMD_WRITE, FLAG_SKIP_ERASE);
    set_mock_vpp_mv(13000);
    configure_memory(&h);
    TEST_ASSERT_NOT_NULL(h.firestarter_operation_init);
    h.firestarter_operation_init(&h);
    h.data_size = 0;
    h.firestarter_operation_main(&h);
    TEST_ASSERT_NOT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    // The init-time VPP check and the first block each regulate to the target.
    TEST_ASSERT_TRUE(fake_vpp_target_calls() >= 1);
    TEST_ASSERT_EQUAL_UINT16(13000, fake_vpp_last_target());
}

void test_regulation_failure_is_an_error_even_with_force(void) {
    fake_vpp_reset(RURP_VPP_TIMEOUT);
    firestarter_handle_t h = make_handle(CMD_WRITE, FLAG_SKIP_ERASE | FLAG_FORCE);
    set_mock_vpp_mv(13000);
    configure_memory(&h);
    h.firestarter_operation_init(&h);
    h.data_size = 0;
    h.firestarter_operation_main(&h);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_TRUE(fake_vpp_disable_calls() >= 1);
}

void test_erase_is_refused_before_any_hv_write(void) {
    firestarter_handle_t h = make_handle(CMD_ERASE, FLAG_FORCE);
    configure_memory(&h);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_NULL(h.firestarter_operation_main);
    TEST_ASSERT_EQUAL(0, fake_vpp_target_calls());
    TEST_ASSERT_FALSE(any_hv_write());
}

void test_chip_id_check_is_refused(void) {
    firestarter_handle_t h = make_handle(CMD_CHECK_CHIP_ID, FLAG_FORCE);
    h.chip_id = 0x1234;
    configure_memory(&h);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_NULL(h.firestarter_operation_main);
    TEST_ASSERT_FALSE(any_hv_write());
}

void test_write_that_pre_erases_is_refused(void) {
    firestarter_handle_t h = make_handle(CMD_WRITE, FLAG_CAN_ERASE);
    configure_memory(&h);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_NULL(h.firestarter_operation_main);
    TEST_ASSERT_FALSE(any_hv_write());
}

void test_write_with_chip_id_needs_force(void) {
    firestarter_handle_t h = make_handle(CMD_WRITE, FLAG_SKIP_ERASE);
    h.chip_id = 0x1234;
    configure_memory(&h);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    firestarter_handle_t f = make_handle(CMD_WRITE, FLAG_SKIP_ERASE | FLAG_FORCE);
    f.chip_id = 0x1234;
    configure_memory(&f);
    TEST_ASSERT_NOT_EQUAL(RESPONSE_CODE_ERROR, f.response_code);
}

/* A margin-mode write needs the chip-ID read, which a DAC board does not do
 * during a write: refused also with FLAG_FORCE. */
void test_margin_mode_write_is_refused_also_with_force(void) {
    firestarter_handle_t h = make_handle(CMD_WRITE, FLAG_SKIP_ERASE | FLAG_FORCE | FLAG_MARGIN_MODE);
    h.chip_id = 0x203D;
    configure_memory(&h);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_NULL(h.firestarter_operation_main);
    TEST_ASSERT_FALSE(any_hv_write());
}

void test_erase_and_chip_id_run_at_the_host_operation_voltage(void) {
    set_mock_vpp_mv(11500);
    firestarter_handle_t e = make_handle(CMD_ERASE, FLAG_OP_VOLTAGE);
    e.vpp_mv = 11500;
    configure_memory(&e);
    TEST_ASSERT_NOT_EQUAL(RESPONSE_CODE_ERROR, e.response_code);
    TEST_ASSERT_NOT_NULL(e.firestarter_operation_init);
    e.firestarter_operation_init(&e);
    TEST_ASSERT_EQUAL(1, fake_vpp_target_calls());
    TEST_ASSERT_EQUAL(11500, fake_vpp_last_target());

    fake_vpp_reset(RURP_VPP_OK);
    firestarter_handle_t c = make_handle(CMD_CHECK_CHIP_ID, FLAG_OP_VOLTAGE);
    c.vpp_mv = 9000;
    configure_memory(&c);
    TEST_ASSERT_NOT_EQUAL(RESPONSE_CODE_ERROR, c.response_code);
    TEST_ASSERT_NOT_NULL(c.firestarter_operation_init);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_write_check_regulates_to_the_row_target);
    RUN_TEST(test_regulation_failure_is_an_error_even_with_force);
    RUN_TEST(test_erase_is_refused_before_any_hv_write);
    RUN_TEST(test_chip_id_check_is_refused);
    RUN_TEST(test_write_that_pre_erases_is_refused);
    RUN_TEST(test_write_with_chip_id_needs_force);
    RUN_TEST(test_margin_mode_write_is_refused_also_with_force);
    RUN_TEST(test_erase_and_chip_id_run_at_the_host_operation_voltage);
    return UNITY_END();
}
