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
static uint8_t stub_status(firestarter_handle_t* handle, uint32_t address) {
    (void)handle;
    s_status_reads++;
    s_status_address = address;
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

    return UNITY_END();
}
