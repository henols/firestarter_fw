/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Tests the 0x06 family through the recording bus stub: configure_memory
 * sends 0x06 to configure_flash_nor_unlock, and the program, chip erase,
 * sector erase and lock-status paths drive the expected {address, data}
 * command cycles and set no high-voltage control bit.
 */

#include <Arduino.h>
#include <ArduinoFake.h>
#include <unity.h>

#include <vector>
#include <cstdint>

extern "C" {
#include "memory.h"
}
#include "firestarter.h"
#include "flash_utils.h"
#include "flash_nor_unlock.h"
#include "messages.h"
#include "rurp_pinout.h"

using namespace fakeit;

/* DIP32_SST39SF040, the pin map of every 32-pin 0x05/0x06 row, as the host
 * sends it: A0-A16 on bus lines 0-16, A17 on line 20, A18 on line 21, and WE
 * (pin 31) on line 22, the CTRL_READ_WRITE bit. Command cycles take the full
 * remap path, and a zeroed bus_config is not an identity map: it folds every
 * address onto bus line 0. */
static const bus_config_t DIP32_FLASH_BUS = {
    { 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F,
      0x10, 0x14, 0x15, 0xFF },
    0x0031FFFFUL,
    17,
    22,
    0xFF,
    0x00000000UL
};

#include "../_shared/bus_recording.h"
#include "../_shared/delay_recording.h"
#include "../_shared/dispatch_expect.h"

static std::vector<uint8_t> s_wire_bytes;

static uint8_t s_stub_raw_value = 0;
/* A part that answers every status read with s_status_value, and counts the
 * reads and the address of the last one. */
static uint8_t s_status_value = 0xFF;
static int s_status_reads = 0;
static uint32_t s_status_address = 0;
/* The first status read gives s_first_status when it is set (0-255), and
 * every other read gives s_status_value. */
static int s_first_status = -1;
static uint8_t stub_status(firestarter_handle_t* handle, uint32_t address) {
    (void)handle;
    s_status_reads++;
    s_status_address = address;
    if (s_status_reads == 1 && s_first_status >= 0) {
        return (uint8_t)s_first_status;
    }
    return s_status_value;
}

static uint32_t s_millis = 0;

void setUp(void) {
    ArduinoFakeReset();
    s_wire_bytes.clear();
    When(OverloadedMethod(ArduinoFake(Serial), write, size_t(uint8_t)))
        .AlwaysDo([](uint8_t b) -> size_t {
            s_wire_bytes.push_back(b);
            return (size_t)1;
        });
    When(OverloadedMethod(ArduinoFake(Serial), write, size_t(const uint8_t*, size_t)))
        .AlwaysDo([](const uint8_t* data, size_t count) -> size_t {
            s_wire_bytes.insert(s_wire_bytes.end(), data, data + count);
            return count;
        });
    When(Method(ArduinoFake(Serial), flush)).AlwaysReturn();
    When(Method(ArduinoFake(), delayMicroseconds)).AlwaysReturn();
    record_delays();
    s_millis = 0;
    When(Method(ArduinoFake(), millis)).AlwaysDo([]() -> unsigned long { return s_millis++; });
    s_status_value = 0xFF;
    s_status_reads = 0;
    s_status_address = 0xFFFFFFFFUL;
    s_first_status = -1;
    clear_bus_recording();
}

void tearDown(void) {}

static firestarter_handle_t make_handle(uint8_t cmd) {
    firestarter_handle_t h = {};
    h.bus_config = DIP32_FLASH_BUS;
    h.protocol   = 0x06;
    h.cmd        = cmd;
    h.response_code = RESPONSE_CODE_OK;
    h.chip_id    = 0; /* skip chip-id branch */
    h.mem_size   = 524288; /* 512 KB (AM29F040) */
    return h;
}

/* configure_memory must send 0x06 to configure_flash_nor_unlock: the
 * operation pointers must be that function's own. */
void test_nor_unlock_read_dispatches_to_nor_unlock(void) {
    assert_dispatches_to(make_handle(CMD_READ), configure_flash_nor_unlock, "0x06 CMD_READ");
}

void test_nor_unlock_write_dispatches_to_nor_unlock(void) {
    assert_dispatches_to(make_handle(CMD_WRITE), configure_flash_nor_unlock, "0x06 CMD_WRITE");
}

void test_nor_unlock_erase_dispatches_to_nor_unlock(void) {
    assert_dispatches_to(make_handle(CMD_ERASE), configure_flash_nor_unlock, "0x06 CMD_ERASE");
}

/* Leg 1 (Dispatch): CMD_LOCK_STATUS must wire firestarter_operation_main to
 * flash_nor_unlock_read_protection_execute and null firestarter_operation_init
 * -- this file assigns flash_util_check_chip_id_init before the switch, so
 * the CMD_LOCK_STATUS arm has to null it explicitly (unlike flash_5v_page,
 * which never assigns one). */
void test_nor_unlock_lock_status_dispatch(void) {
    firestarter_handle_t h = make_handle(CMD_LOCK_STATUS);
    configure_memory(&h);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "configure_memory must not error on 0x06 CMD_LOCK_STATUS");
    TEST_ASSERT_EQUAL_PTR_MESSAGE((const void*)flash_nor_unlock_read_protection_execute,
        (const void*)h.firestarter_operation_main,
        "flash_nor_unlock: CMD_LOCK_STATUS must wire firestarter_operation_main to flash_nor_unlock_read_protection_execute");
    TEST_ASSERT_NULL_MESSAGE((const void*)h.firestarter_operation_init,
        "flash_nor_unlock: CMD_LOCK_STATUS must null firestarter_operation_init (this file assigns one before the switch)");
}

/* A write at a non-zero offset must not sector-erase: one sector erase left
 * the rest of the region unerased and destroyed the bytes below the start in
 * the first sector. */
void test_nor_unlock_offset_write_init_does_not_erase(void) {
    firestarter_handle_t h = make_handle(CMD_WRITE);
    h.ctrl_flags = FLAG_CAN_ERASE;
    h.address = 0x11000UL;
    configure_memory(&h);
    h.firestarter_get_data = stub_status;
    clear_bus_recording();

    h.firestarter_operation_init(&h);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    TEST_ASSERT_EQUAL_MESSAGE(0, s_status_reads, "no erase, so no erase wait");
    TEST_ASSERT_EQUAL_MESSAGE(0, bus_recording_count(), "no erase command cycle at all");
}

/* On protocol 0x05 bit 0x800 is FLAG_BOOT_BLOCK_LOCKOUT, not
 * FLAG_UNLOCK_555: the command cycles stay at 5555h/2AAAh. */
void test_5v_page_ignores_unlock_555(void) {
    firestarter_handle_t h = make_handle(CMD_WRITE);
    h.protocol = 0x05;
    h.ctrl_flags = FLAG_UNLOCK_555;
    configure_memory(&h);
    clear_bus_recording();

    flash_util_byte_flipping_P(&h, FLASH_ENABLE_WRITE, 3);

    static const expected_cycle_t want[] = {
        {BUS_CYCLE_WRITE, 0x5555, 0xAA}, {BUS_CYCLE_WRITE, 0x2AAA, 0x55}, {BUS_CYCLE_WRITE, 0x5555, 0xA0},
    };
    assert_bus_cycles(want, 3, "0x05 sends AA/55/A0 at 5555h/2AAAh");
}

/* A write of two bytes: each byte gets the whole Byte-Program command
 * (AA/55/A0, then the data at its address). The status reads return
 * `status`: 0x80 is DQ7 of both bytes, so the program is done. */
static const expected_cycle_t k_program_two_bytes[] = {
    {BUS_CYCLE_WRITE, 0x5555, 0xAA}, {BUS_CYCLE_WRITE, 0x2AAA, 0x55}, {BUS_CYCLE_WRITE, 0x5555, 0xA0},
    {BUS_CYCLE_WRITE, 0x1234, 0xA5},
    {BUS_CYCLE_WRITE, 0x5555, 0xAA}, {BUS_CYCLE_WRITE, 0x2AAA, 0x55}, {BUS_CYCLE_WRITE, 0x5555, 0xA0},
    {BUS_CYCLE_WRITE, 0x1235, 0x81},
};

static firestarter_handle_t program_two_bytes(uint32_t ctrl_flags, uint32_t pulse_delay, uint8_t status) {
    firestarter_handle_t h = make_handle(CMD_WRITE);
    h.ctrl_flags = ctrl_flags;
    h.pulse_delay = pulse_delay;
    h.address = 0x1234;
    h.data_size = 2;
    h.data_buffer[0] = (char)0xA5;
    h.data_buffer[1] = (char)0x81;
    configure_memory(&h);
    h.firestarter_get_data = stub_status;
    s_status_value = status;
    clear_bus_recording();
    record_delays();
    h.firestarter_operation_main(&h);
    return h;
}

void test_nor_unlock_write_programs_each_byte(void) {
    firestarter_handle_t h = program_two_bytes(0, 0, 0x80);
    assert_bus_cycles(k_program_two_bytes, 8, "0x06 Byte-Program");
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    TEST_ASSERT_EQUAL_MESSAGE(4, s_status_reads, "two matching DQ7 reads per byte");
    TEST_ASSERT_EQUAL_HEX32(0x1235, s_status_address);
    assert_no_vpp_in_recording("0x06 Byte-Program");
}

void test_nor_unlock_write_with_unlock_555(void) {
    firestarter_handle_t h = program_two_bytes(FLAG_UNLOCK_555, 0, 0x80);
    static const expected_cycle_t want[] = {
        {BUS_CYCLE_WRITE, 0x0555, 0xAA}, {BUS_CYCLE_WRITE, 0x02AA, 0x55}, {BUS_CYCLE_WRITE, 0x0555, 0xA0},
        {BUS_CYCLE_WRITE, 0x1234, 0xA5},
        {BUS_CYCLE_WRITE, 0x0555, 0xAA}, {BUS_CYCLE_WRITE, 0x02AA, 0x55}, {BUS_CYCLE_WRITE, 0x0555, 0xA0},
        {BUS_CYCLE_WRITE, 0x1235, 0x81},
    };
    assert_bus_cycles(want, 8, "0x06 Byte-Program at 555h/2AAh");
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
}

/* A pulse width from the host holds /CE low on the data cycle. 20000 us is
 * above the delayMicroseconds() ceiling, so it is a delay() of 20 ms. */
void test_nor_unlock_write_with_a_pulse_width(void) {
    firestarter_handle_t h = program_two_bytes(0, 20000, 0x80);
    assert_bus_cycles(k_program_two_bytes, 8, "0x06 Byte-Program with a pulse width");
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    assert_pause_after_cycles(4, 20, "the first data cycle");
    assert_pause_after_cycles(8, 20, "the second data cycle");
}

/* FLAG_DQ5_FAIL: DQ7 wrong and DQ5 = 1 gives one more read. DQ7 is still
 * wrong, so the program failed: no timeout, and the reset follows. */
void test_nor_unlock_write_stops_at_dq5(void) {
    firestarter_handle_t h = program_two_bytes(FLAG_DQ5_FAIL, 0, 0x20);
    static const expected_cycle_t want[] = {
        {BUS_CYCLE_WRITE, 0x5555, 0xAA}, {BUS_CYCLE_WRITE, 0x2AAA, 0x55}, {BUS_CYCLE_WRITE, 0x5555, 0xA0},
        {BUS_CYCLE_WRITE, 0x1234, 0xA5},
        {BUS_CYCLE_WRITE, 0x5555, 0xAA}, {BUS_CYCLE_WRITE, 0x2AAA, 0x55}, {BUS_CYCLE_WRITE, 0x5555, 0xF0},
    };
    assert_bus_cycles(want, 7, "0x06 program failure at DQ5");
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_EQUAL_MESSAGE(2, s_status_reads, "the DQ5 read and one more DQ7 read");
}

/* DQ7 can change at the same time as DQ5: a datum on the next read continues
 * the poll, and the program succeeds. */
void test_nor_unlock_write_dq5_then_datum(void) {
    s_first_status = 0x20;
    firestarter_handle_t h = program_two_bytes(FLAG_DQ5_FAIL, 0, 0x80);
    assert_bus_cycles(k_program_two_bytes, 8, "0x06 Byte-Program after DQ5");
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    TEST_ASSERT_EQUAL_MESSAGE(5, s_status_reads, "one DQ5 read, then two matching reads per byte");
}

/* Without FLAG_DQ5_FAIL the poll does not read DQ5: it runs to the timeout. */
void test_nor_unlock_write_ignores_dq5_without_the_flag(void) {
    firestarter_handle_t h = program_two_bytes(0, 0, 0x20);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_TRUE_MESSAGE(s_status_reads > 2, "the poll ran past the DQ5 reads");
}

/* On protocol 0x05 bit 0x1000 has no DQ5 meaning: the poll runs to the
 * timeout. */
void test_5v_page_ignores_dq5(void) {
    firestarter_handle_t h = make_handle(CMD_WRITE);
    h.protocol = 0x05;
    h.ctrl_flags = FLAG_DQ5_FAIL;
    h.firestarter_get_data = stub_status;
    s_status_value = 0x20;
    TEST_ASSERT_FALSE(flash_util_wait_ready(&h, 0x1234, 0xA5, 10));
    TEST_ASSERT_TRUE_MESSAGE(s_status_reads > 2, "the poll ran past the DQ5 reads");
}

/* A byte whose DQ7 never matches ends the chunk: the next byte gets no
 * command, and the reset (AA/55/F0) returns the part to read mode. */
void test_nor_unlock_write_stops_at_a_program_timeout(void) {
    firestarter_handle_t h = program_two_bytes(0, 0, 0x00); /* DQ7 stays the complement of A5h */
    static const expected_cycle_t want[] = {
        {BUS_CYCLE_WRITE, 0x5555, 0xAA}, {BUS_CYCLE_WRITE, 0x2AAA, 0x55}, {BUS_CYCLE_WRITE, 0x5555, 0xA0},
        {BUS_CYCLE_WRITE, 0x1234, 0xA5},
        {BUS_CYCLE_WRITE, 0x5555, 0xAA}, {BUS_CYCLE_WRITE, 0x2AAA, 0x55}, {BUS_CYCLE_WRITE, 0x5555, 0xF0},
    };
    assert_bus_cycles(want, 7, "0x06 program timeout");
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_EQUAL_HEX32(0x1234, s_status_address);
}

int main(int argc, char** argv) {
    (void)argc; (void)argv;
    UNITY_BEGIN();

    /* configure_memory sends 0x06 to configure_flash_nor_unlock */
    RUN_TEST(test_nor_unlock_read_dispatches_to_nor_unlock);
    RUN_TEST(test_nor_unlock_write_dispatches_to_nor_unlock);
    RUN_TEST(test_nor_unlock_erase_dispatches_to_nor_unlock);

    RUN_TEST(test_nor_unlock_lock_status_dispatch);


    RUN_TEST(test_nor_unlock_offset_write_init_does_not_erase);
    RUN_TEST(test_5v_page_ignores_unlock_555);
    RUN_TEST(test_nor_unlock_write_programs_each_byte);
    RUN_TEST(test_nor_unlock_write_with_unlock_555);
    RUN_TEST(test_nor_unlock_write_with_a_pulse_width);
    RUN_TEST(test_nor_unlock_write_stops_at_a_program_timeout);
    RUN_TEST(test_nor_unlock_write_stops_at_dq5);
    RUN_TEST(test_nor_unlock_write_dq5_then_datum);
    RUN_TEST(test_nor_unlock_write_ignores_dq5_without_the_flag);
    RUN_TEST(test_5v_page_ignores_dq5);

    return UNITY_END();
}
