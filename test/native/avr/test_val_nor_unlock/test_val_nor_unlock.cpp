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
static uint8_t stub_get_data_return_fixed(firestarter_handle_t* handle, uint32_t address) {
    (void)handle; (void)address;
    return s_stub_raw_value;
}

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

/* The first frame's message id: 4 magic + 2 length bytes come before it. */
static uint8_t first_frame_id(void) {
    return s_wire_bytes.size() > 6 ? s_wire_bytes[6] : 0;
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

/* Leg 2 (Sequence pinning): asserts every {address, byte} pair and every
 * named constant of the lock-status read, by symbol. This is a CHANGE
 * DETECTOR, NOT A CORRECTNESS PROOF -- infoic.xml's `config` field is the
 * literal string "NULL" on every 0x06 entry, so there is no machine-readable
 * upstream to diff this pinning against. */
void test_nor_unlock_lock_status_pinned_sequence(void) {
    TEST_ASSERT_EQUAL_HEX32(0x0002UL, (uint32_t)FLASH_NOR_UNLOCK_PROTECT_VERIFY_ADDR);
    TEST_ASSERT_EQUAL_HEX8(0x00, FLASH_NOR_UNLOCK_PROTECT_UNPROTECTED);
    TEST_ASSERT_EQUAL_HEX8(0x01, FLASH_NOR_UNLOCK_PROTECT_PROTECTED);

    /* Mode entry/exit reuse FLASH_ENABLE_ID / FLASH_DISABLE_ID byte for
     * byte -- pin every
     * {address, byte} pair, not just presence. */
    TEST_ASSERT_EQUAL_UINT32(0x5555UL, FLASH_ENABLE_ID[0].address);
    TEST_ASSERT_EQUAL_HEX8(0xAA, FLASH_ENABLE_ID[0].byte);
    TEST_ASSERT_EQUAL_UINT32(0x2AAAUL, FLASH_ENABLE_ID[1].address);
    TEST_ASSERT_EQUAL_HEX8(0x55, FLASH_ENABLE_ID[1].byte);
    TEST_ASSERT_EQUAL_UINT32(0x5555UL, FLASH_ENABLE_ID[2].address);
    TEST_ASSERT_EQUAL_HEX8(0x90, FLASH_ENABLE_ID[2].byte);

    TEST_ASSERT_EQUAL_UINT32(0x5555UL, FLASH_DISABLE_ID[0].address);
    TEST_ASSERT_EQUAL_HEX8(0xAA, FLASH_DISABLE_ID[0].byte);
    TEST_ASSERT_EQUAL_UINT32(0x2AAAUL, FLASH_DISABLE_ID[1].address);
    TEST_ASSERT_EQUAL_HEX8(0x55, FLASH_DISABLE_ID[1].byte);
    TEST_ASSERT_EQUAL_UINT32(0x5555UL, FLASH_DISABLE_ID[2].address);
    TEST_ASSERT_EQUAL_HEX8(0xF0, FLASH_DISABLE_ID[2].byte);
}

/* Leg 3 (5 V only): mirrors this suite's own central claim -- no VPP-enable
 * CTL bit may appear in any CONTROL_REGISTER write, this time for the
 * actual CMD_LOCK_STATUS operation, not just its configure phase. */
void test_nor_unlock_lock_status_no_vpp(void) {
    firestarter_handle_t h = make_handle(CMD_LOCK_STATUS);
    configure_memory(&h);
    clear_bus_recording();

    flash_nor_unlock_read_protection_execute(&h);

    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "flash_nor_unlock_read_protection_execute must not error");
    assert_no_vpp_in_recording(
        "flash_nor_unlock_read_protection_execute must NOT set any VPP-enable CTL bit -- this is a 5V read");
}

void test_nor_unlock_lock_status_raw_byte_fidelity(void) {
    firestarter_handle_t h = make_handle(CMD_LOCK_STATUS);
    configure_memory(&h);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "configure_memory must not error on 0x06 CMD_LOCK_STATUS");

    s_stub_raw_value = 0x37; /* matches neither _UNPROTECTED (0x00) nor _PROTECTED (0x01) */
    h.firestarter_get_data = stub_get_data_return_fixed;
    s_wire_bytes.clear();

    flash_nor_unlock_read_protection_execute(&h);

    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_WARNING, h.response_code,
        "an unrecognised raw value must set RESPONSE_CODE_WARNING, never ERROR");
    /* Frame shape: 4 magic + 2 len + 1 id + 2 params + 1 crc + 1 anchor = 11 bytes. */
    TEST_ASSERT_EQUAL_size_t_MESSAGE((size_t)11, s_wire_bytes.size(),
        "expected exactly one 2-param MSG_DATA_PROTECTION_STATUS id-frame");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE((uint8_t)MSG_DATA_PROTECTION_STATUS, s_wire_bytes[6],
        "frame id must be MSG_DATA_PROTECTION_STATUS");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x37, s_wire_bytes[7],
        "byte 0 must equal the stubbed raw value EXACTLY -- never coerced to 0x00 or 0x01");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, s_wire_bytes[8],
        "byte 1 must be the 0xFF indeterminate sentinel");
}

/* Leg 5 (Mode bracketing): this suite's host_stubs.cpp activates
 * HOST_STUBS_RECORD_BUS, whose rurp_write_to_register override
 * (_shared/host_stubs_common.inc's `#elif defined(HOST_STUBS_RECORD_BUS)`
 * arm) records every call unconditionally -- it does NOT compose with
 * rurp_register_utils.h's cache-compare elision, which lives behind the
 * separate, independent HOST_STUBS_REAL_REGISTER_UTILS opt-in used by
 * other suites (e.g. test_vpp_eprom_v131). Measured: no register write is
 * elided here, so an exact-count/position assertion over the recorded
 * MOST_SIGNIFICANT_BYTE writes is valid for this suite. flash_util_read_
 * in_id_mode's call shape is exactly: 3 MSB writes (FLASH_ENABLE_ID's
 * three byte_flip_t entries) + 1 MSB write (the read's own
 * mem_util_set_address call, via handle->firestarter_get_data) + 3 MSB
 * writes (FLASH_DISABLE_ID) = 7 total, deterministically -- this leg
 * asserts that exact shape, proving entry precedes the read and exit
 * follows it, without needing to know the read's own (address-remap-
 * dependent) MSB value. */
void test_nor_unlock_lock_status_mode_bracketing(void) {
    firestarter_handle_t h = make_handle(CMD_LOCK_STATUS);
    configure_memory(&h);
    clear_bus_recording();

    flash_nor_unlock_read_protection_execute(&h);

    static const expected_cycle_t want[] = {
        {BUS_CYCLE_WRITE, 0x5555, 0xAA}, {BUS_CYCLE_WRITE, 0x2AAA, 0x55}, {BUS_CYCLE_WRITE, 0x5555, 0x90},
        {BUS_CYCLE_READ, 0x0002, 0},
        {BUS_CYCLE_WRITE, 0x5555, 0xAA}, {BUS_CYCLE_WRITE, 0x2AAA, 0x55}, {BUS_CYCLE_WRITE, 0x5555, 0xF0},
    };
    assert_bus_cycles(want, 7, "ID entry (AA/55/90), the status read at 0x0002, then ID exit (AA/55/F0)");
}

/* W39F010 p.13 and W49F002U p.10: Pause 10 us after the product ID entry and
 * after the exit. A pause of 1 ms or more meets it. */
static const unsigned long kIdPauseMs = 1UL;

void test_nor_unlock_lock_status_pauses_after_id_entry_and_exit(void) {
    firestarter_handle_t h = make_handle(CMD_LOCK_STATUS);
    configure_memory(&h);
    clear_bus_recording();

    flash_nor_unlock_read_protection_execute(&h);

    TEST_ASSERT_EQUAL_INT(7, bus_cycle_count());
    assert_pause_after_cycles(3, kIdPauseMs, "ID entry, then the status read");
    assert_pause_after_cycles(7, kIdPauseMs, "ID exit, then the next command");
}

void test_nor_unlock_chip_id_init_pauses_after_id_entry_and_exit(void) {
    firestarter_handle_t h = make_handle(CMD_READ);
    h.chip_id = 0xDA31; /* W39F010 */
    configure_memory(&h);
    clear_bus_recording();

    h.firestarter_operation_init(&h);

    TEST_ASSERT_EQUAL_INT(8, bus_cycle_count());
    assert_pause_after_cycles(3, kIdPauseMs, "ID entry, then the ID read");
    assert_pause_after_cycles(8, kIdPauseMs, "ID exit, then the next command");
}

/* The sector-select cycle of a sector erase must drive A16+.
 * Each command cycle latches LSB, MSB and then CONTROL, which carries A16
 * (CTRL_ADDRESS_LINE_16), A17 and A18 on DIP32_FLASH_BUS. The recorder keeps
 * every register write, so the record after the last MSB write is the
 * sector-select cycle's CONTROL write. */
static void assert_sector_select_latches(uint32_t sector, uint8_t lsb, uint8_t msb, uint8_t top) {
    firestarter_handle_t h = make_handle(CMD_ERASE);
    h.address = sector;
    configure_memory(&h);
    h.firestarter_get_data = stub_status; /* erased at once; records no register */
    clear_bus_recording();

    h.firestarter_operation_main(&h);

    int last_msb = -1;
    for (int i = 0; i < bus_recording_count(); i++) {
        if (recorded_reg(i) == MOST_SIGNIFICANT_BYTE) {
            last_msb = i;
        }
    }
    TEST_ASSERT_TRUE_MESSAGE(last_msb > 0 && last_msb + 1 < bus_recording_count(),
        "the sector erase must latch an address and then a CONTROL value");
    TEST_ASSERT_EQUAL_HEX8(LEAST_SIGNIFICANT_BYTE, recorded_reg(last_msb - 1));
    TEST_ASSERT_EQUAL_HEX8(lsb, recorded_data(last_msb - 1));
    TEST_ASSERT_EQUAL_HEX8(msb, recorded_data(last_msb));
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(CONTROL_REGISTER, recorded_reg(last_msb + 1),
        "the sector-select cycle must write the upper address lines");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(top,
        recorded_data(last_msb + 1) & (CTRL_ADDRESS_LINE_16 | CTRL_ADDRESS_LINE_17 | CTRL_ADDRESS_LINE_18),
        "A16-A18 of the sector-select cycle must come from the sector address");

    const expected_cycle_t want[] = {
        {BUS_CYCLE_WRITE, 0x5555, 0xAA}, {BUS_CYCLE_WRITE, 0x2AAA, 0x55}, {BUS_CYCLE_WRITE, 0x5555, 0x80},
        {BUS_CYCLE_WRITE, 0x5555, 0xAA}, {BUS_CYCLE_WRITE, 0x2AAA, 0x55},
        {BUS_CYCLE_WRITE, (uint16_t)(((uint16_t)msb << 8) | lsb), 0x30},
    };
    assert_bus_cycles(want, 6, "the sector erase AA/55/80/AA/55, then 0x30 at the sector");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(top,
        bus_cycle_control(5) & (CTRL_ADDRESS_LINE_16 | CTRL_ADDRESS_LINE_17 | CTRL_ADDRESS_LINE_18),
        "the 0x30 cycle must strobe with A16-A18 of the sector address latched");
}

void test_nor_unlock_sector_erase_drives_a16(void) {
    assert_sector_select_latches(0x10000UL, 0x00, 0x00, CTRL_ADDRESS_LINE_16);
}

void test_nor_unlock_sector_erase_drives_a17(void) {
    assert_sector_select_latches(0x20000UL, 0x00, 0x00, CTRL_ADDRESS_LINE_17);
}

void test_nor_unlock_sector_erase_drives_a18(void) {
    assert_sector_select_latches(0x40000UL, 0x00, 0x00, CTRL_ADDRESS_LINE_18);
}

void test_nor_unlock_sector_erase_top_sector(void) {
    assert_sector_select_latches(0x7F000UL, 0x00, 0xF0,
        CTRL_ADDRESS_LINE_16 | CTRL_ADDRESS_LINE_17 | CTRL_ADDRESS_LINE_18);
}

/* An erase waits for the part, and reports the outcome. */
void test_nor_unlock_chip_erase_waits_at_address_zero(void) {
    firestarter_handle_t h = make_handle(CMD_ERASE);
    configure_memory(&h);
    h.firestarter_get_data = stub_status;

    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    TEST_ASSERT_EQUAL_MESSAGE(3, s_status_reads,
        "two matching DQ7 reads end the wait, and one more read checks the byte is erased");
    TEST_ASSERT_EQUAL_HEX32(0, s_status_address);
    TEST_ASSERT_EQUAL_size_t_MESSAGE(0, s_wire_bytes.size(), "a good erase sends no frame");
}

void test_nor_unlock_sector_erase_waits_at_the_sector(void) {
    firestarter_handle_t h = make_handle(CMD_ERASE);
    h.address = 0x30000UL;
    configure_memory(&h);
    h.firestarter_get_data = stub_status;

    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    TEST_ASSERT_EQUAL_HEX32(0x30000UL, s_status_address);
}

void test_nor_unlock_erase_that_never_ends_times_out(void) {
    firestarter_handle_t h = make_handle(CMD_ERASE);
    configure_memory(&h);
    h.firestarter_get_data = stub_status;
    s_status_value = 0x00; /* DQ7 low: still erasing */

    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_EQUAL_HEX8(MSG_ERR_OP_TIMEOUT, first_frame_id());
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(FLASH_ERASE_TIMEOUT_MS, s_millis);
}

void test_nor_unlock_erase_that_leaves_data_is_not_blank(void) {
    firestarter_handle_t h = make_handle(CMD_ERASE);
    h.address = 0x12000UL;
    configure_memory(&h);
    h.firestarter_get_data = stub_status;
    s_status_value = 0xA5; /* DQ7 high, so the wait ends, but the byte is not erased */

    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_EQUAL_HEX8(MSG_ERR_NOT_BLANK, first_frame_id());
    /* [u24 address][u8 value] */
    TEST_ASSERT_TRUE(s_wire_bytes.size() > 10);
    TEST_ASSERT_EQUAL_HEX8(0x01, s_wire_bytes[7]);
    TEST_ASSERT_EQUAL_HEX8(0x20, s_wire_bytes[8]);
    TEST_ASSERT_EQUAL_HEX8(0x00, s_wire_bytes[9]);
    TEST_ASSERT_EQUAL_HEX8(0xA5, s_wire_bytes[10]);
}

/* The failure path returns the part to read mode with AA/55/F0. */
void test_nor_unlock_failed_erase_resets_the_part(void) {
    firestarter_handle_t h = make_handle(CMD_ERASE);
    configure_memory(&h);
    h.firestarter_get_data = stub_status;
    s_status_value = 0x00;
    clear_bus_recording();

    h.firestarter_operation_main(&h);

    static const expected_cycle_t want[] = {
        {BUS_CYCLE_WRITE, 0x5555, 0xAA}, {BUS_CYCLE_WRITE, 0x2AAA, 0x55}, {BUS_CYCLE_WRITE, 0x5555, 0x80},
        {BUS_CYCLE_WRITE, 0x5555, 0xAA}, {BUS_CYCLE_WRITE, 0x2AAA, 0x55}, {BUS_CYCLE_WRITE, 0x5555, 0x10},
        {BUS_CYCLE_WRITE, 0x5555, 0xAA}, {BUS_CYCLE_WRITE, 0x2AAA, 0x55}, {BUS_CYCLE_WRITE, 0x5555, 0xF0},
    };
    assert_bus_cycles(want, 9, "the chip erase, then the AA/55/F0 reset");
}

void test_nor_unlock_write_init_erases_and_waits(void) {
    firestarter_handle_t h = make_handle(CMD_WRITE);
    h.ctrl_flags = FLAG_CAN_ERASE;
    configure_memory(&h);
    h.firestarter_get_data = stub_status;

    h.firestarter_operation_init(&h);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    TEST_ASSERT_EQUAL_MESSAGE(3, s_status_reads, "write init must wait for its chip erase");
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

/* A part that is still programming answers with DQ7 complemented, then the
 * true byte. */
static int s_program_busy_reads = 0;
static uint8_t stub_program_status(firestarter_handle_t* handle, uint32_t address) {
    s_status_reads++;
    s_status_address = address;
    if (s_program_busy_reads > 0) {
        s_program_busy_reads--;
        return (uint8_t)(handle->data_buffer[0] ^ 0x80);
    }
    return (uint8_t)handle->data_buffer[0];
}

void test_nor_unlock_program_waits_at_the_written_address(void) {
    firestarter_handle_t h = make_handle(CMD_WRITE);
    h.address = 0x4321UL;
    h.data_size = 1;
    h.data_buffer[0] = (char)0x3C;
    configure_memory(&h);
    h.firestarter_get_data = stub_program_status;
    s_program_busy_reads = 5;

    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    TEST_ASSERT_EQUAL_MESSAGE(7, s_status_reads, "five busy reads, then two matching reads");
    TEST_ASSERT_EQUAL_HEX32(0x4321UL, s_status_address);
}

void test_nor_unlock_program_that_never_ends_times_out(void) {
    firestarter_handle_t h = make_handle(CMD_WRITE);
    h.data_size = 1;
    h.data_buffer[0] = (char)0x3C;
    configure_memory(&h);
    h.firestarter_get_data = stub_program_status;
    s_program_busy_reads = 1000000;

    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_EQUAL_HEX8(MSG_ERR_OP_TIMEOUT, first_frame_id());
}

/* FLAG_UNLOCK_555: the command cycles go to 555h and 2AAh. The program data
 * cycle stays at the written address. */
void test_nor_unlock_555_program_cycles(void) {
    firestarter_handle_t h = make_handle(CMD_WRITE);
    h.ctrl_flags = FLAG_UNLOCK_555;
    h.address = 0x5555UL;
    h.data_size = 1;
    h.data_buffer[0] = (char)0x3C;
    configure_memory(&h);
    h.firestarter_get_data = stub_program_status;
    s_program_busy_reads = 0;
    clear_bus_recording();

    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    static const expected_cycle_t want[] = {
        {BUS_CYCLE_WRITE, 0x0555, 0xAA}, {BUS_CYCLE_WRITE, 0x02AA, 0x55}, {BUS_CYCLE_WRITE, 0x0555, 0xA0},
        {BUS_CYCLE_WRITE, 0x5555, 0x3C},
    };
    assert_bus_cycles_from(0, want, 4, "AA/55/A0 at 555h/2AAh, then the data at 5555h");
}

/* FLAG_UNLOCK_555: the sector erase sends its five command cycles at
 * 555h/2AAh and its 30h cycle at the sector address. */
void test_nor_unlock_555_sector_erase_cycles(void) {
    firestarter_handle_t h = make_handle(CMD_ERASE);
    h.ctrl_flags = FLAG_UNLOCK_555;
    h.address = 0x7F000UL;
    configure_memory(&h);
    h.firestarter_get_data = stub_status;
    clear_bus_recording();

    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    static const expected_cycle_t want[] = {
        {BUS_CYCLE_WRITE, 0x0555, 0xAA}, {BUS_CYCLE_WRITE, 0x02AA, 0x55}, {BUS_CYCLE_WRITE, 0x0555, 0x80},
        {BUS_CYCLE_WRITE, 0x0555, 0xAA}, {BUS_CYCLE_WRITE, 0x02AA, 0x55}, {BUS_CYCLE_WRITE, 0xF000, 0x30},
    };
    assert_bus_cycles(want, 6, "AA/55/80/AA/55 at 555h/2AAh, then 30h at the sector");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(CTRL_ADDRESS_LINE_16 | CTRL_ADDRESS_LINE_17 | CTRL_ADDRESS_LINE_18,
        bus_cycle_control(5) & (CTRL_ADDRESS_LINE_16 | CTRL_ADDRESS_LINE_17 | CTRL_ADDRESS_LINE_18),
        "the 30h cycle must strobe with A16-A18 of the sector address latched");
    TEST_ASSERT_EQUAL_MESSAGE(0, bus_cycle_control(0) & (CTRL_ADDRESS_LINE_16 | CTRL_ADDRESS_LINE_17 | CTRL_ADDRESS_LINE_18),
        "a 555h cycle drives A16-A18 low");
}

/* FLAG_UNLOCK_555: the chip erase and the AA/55/F0 reset of the failure path
 * go to 555h/2AAh. */
void test_nor_unlock_555_failed_chip_erase_cycles(void) {
    firestarter_handle_t h = make_handle(CMD_ERASE);
    h.ctrl_flags = FLAG_UNLOCK_555;
    configure_memory(&h);
    h.firestarter_get_data = stub_status;
    s_status_value = 0x00;
    clear_bus_recording();

    h.firestarter_operation_main(&h);

    static const expected_cycle_t want[] = {
        {BUS_CYCLE_WRITE, 0x0555, 0xAA}, {BUS_CYCLE_WRITE, 0x02AA, 0x55}, {BUS_CYCLE_WRITE, 0x0555, 0x80},
        {BUS_CYCLE_WRITE, 0x0555, 0xAA}, {BUS_CYCLE_WRITE, 0x02AA, 0x55}, {BUS_CYCLE_WRITE, 0x0555, 0x10},
        {BUS_CYCLE_WRITE, 0x0555, 0xAA}, {BUS_CYCLE_WRITE, 0x02AA, 0x55}, {BUS_CYCLE_WRITE, 0x0555, 0xF0},
    };
    assert_bus_cycles(want, 9, "the chip erase, then the AA/55/F0 reset, at 555h/2AAh");
}

/* FLAG_UNLOCK_555: the ID entry and exit around the lock-status read go to
 * 555h/2AAh. */
void test_nor_unlock_555_lock_status_cycles(void) {
    firestarter_handle_t h = make_handle(CMD_LOCK_STATUS);
    h.ctrl_flags = FLAG_UNLOCK_555;
    configure_memory(&h);
    clear_bus_recording();

    flash_nor_unlock_read_protection_execute(&h);

    static const expected_cycle_t want[] = {
        {BUS_CYCLE_WRITE, 0x0555, 0xAA}, {BUS_CYCLE_WRITE, 0x02AA, 0x55}, {BUS_CYCLE_WRITE, 0x0555, 0x90},
        {BUS_CYCLE_READ, 0x0002, 0},
        {BUS_CYCLE_WRITE, 0x0555, 0xAA}, {BUS_CYCLE_WRITE, 0x02AA, 0x55}, {BUS_CYCLE_WRITE, 0x0555, 0xF0},
    };
    assert_bus_cycles(want, 7, "ID entry, the status read at 0x0002, then ID exit, at 555h/2AAh");
}

/* FLAG_UNLOCK_555: the chip-ID read sends its ID entry and exit at
 * 555h/2AAh. */
void test_nor_unlock_555_chip_id_cycles(void) {
    firestarter_handle_t h = make_handle(CMD_CHECK_CHIP_ID);
    h.ctrl_flags = FLAG_UNLOCK_555;
    configure_memory(&h);
    clear_bus_recording();

    (void)flash_util_get_chip_id(&h);

    static const expected_cycle_t want[] = {
        {BUS_CYCLE_WRITE, 0x0555, 0xAA}, {BUS_CYCLE_WRITE, 0x02AA, 0x55}, {BUS_CYCLE_WRITE, 0x0555, 0x90},
    };
    assert_bus_cycles_from(0, want, 3, "the chip-ID entry at 555h/2AAh");
    const int n = bus_cycle_count();
    static const expected_cycle_t exit_want[] = {
        {BUS_CYCLE_WRITE, 0x0555, 0xAA}, {BUS_CYCLE_WRITE, 0x02AA, 0x55}, {BUS_CYCLE_WRITE, 0x0555, 0xF0},
    };
    assert_bus_cycles_from(n - 3, exit_want, 3, "the chip-ID exit at 555h/2AAh");
}

/* Protocol 0x05 ignores FLAG_UNLOCK_555: its command cycles stay at
 * 5555h/2AAAh. */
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

/* The unlock-flash program path is a 5 V operation. */
void test_nor_unlock_write_execute_no_vpp(void) {
    firestarter_handle_t h = make_handle(CMD_WRITE);
    h.address = 0x100;
    h.data_size = 4; /* zero bytes; stub_program_status answers with the expected byte */
    configure_memory(&h);
    h.firestarter_get_data = stub_program_status;
    s_program_busy_reads = 0;
    clear_bus_recording();

    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    assert_no_vpp_in_recording("the 0x06 program path must set no HV control bit");
}

/* The unlock-flash chip erase and sector erase are 5 V operations. */
void test_nor_unlock_erase_execute_no_vpp(void) {
    const uint32_t addresses[] = {0, 0x30000UL};
    for (uint32_t address : addresses) {
        firestarter_handle_t h = make_handle(CMD_ERASE);
        h.address = address;
        configure_memory(&h);
        h.firestarter_get_data = stub_status;
        clear_bus_recording();

        h.firestarter_operation_main(&h);

        TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
        assert_no_vpp_in_recording("the 0x06 chip and sector erase must set no HV control bit");
    }
}

int main(int argc, char** argv) {
    (void)argc; (void)argv;
    UNITY_BEGIN();

    /* configure_memory sends 0x06 to configure_flash_nor_unlock */
    RUN_TEST(test_nor_unlock_read_dispatches_to_nor_unlock);
    RUN_TEST(test_nor_unlock_write_dispatches_to_nor_unlock);
    RUN_TEST(test_nor_unlock_erase_dispatches_to_nor_unlock);

    RUN_TEST(test_nor_unlock_lock_status_dispatch);
    RUN_TEST(test_nor_unlock_lock_status_pinned_sequence);
    RUN_TEST(test_nor_unlock_lock_status_no_vpp);
    RUN_TEST(test_nor_unlock_lock_status_raw_byte_fidelity);
    RUN_TEST(test_nor_unlock_lock_status_mode_bracketing);
    RUN_TEST(test_nor_unlock_lock_status_pauses_after_id_entry_and_exit);
    RUN_TEST(test_nor_unlock_chip_id_init_pauses_after_id_entry_and_exit);

    RUN_TEST(test_nor_unlock_sector_erase_drives_a16);
    RUN_TEST(test_nor_unlock_sector_erase_drives_a17);
    RUN_TEST(test_nor_unlock_sector_erase_drives_a18);
    RUN_TEST(test_nor_unlock_sector_erase_top_sector);

    RUN_TEST(test_nor_unlock_chip_erase_waits_at_address_zero);
    RUN_TEST(test_nor_unlock_sector_erase_waits_at_the_sector);
    RUN_TEST(test_nor_unlock_erase_that_never_ends_times_out);
    RUN_TEST(test_nor_unlock_erase_that_leaves_data_is_not_blank);
    RUN_TEST(test_nor_unlock_failed_erase_resets_the_part);
    RUN_TEST(test_nor_unlock_write_init_erases_and_waits);
    RUN_TEST(test_nor_unlock_offset_write_init_does_not_erase);
    RUN_TEST(test_nor_unlock_program_waits_at_the_written_address);
    RUN_TEST(test_nor_unlock_program_that_never_ends_times_out);
    RUN_TEST(test_nor_unlock_555_program_cycles);
    RUN_TEST(test_nor_unlock_555_sector_erase_cycles);
    RUN_TEST(test_nor_unlock_555_failed_chip_erase_cycles);
    RUN_TEST(test_nor_unlock_555_lock_status_cycles);
    RUN_TEST(test_nor_unlock_555_chip_id_cycles);
    RUN_TEST(test_5v_page_ignores_unlock_555);
    RUN_TEST(test_nor_unlock_write_execute_no_vpp);
    RUN_TEST(test_nor_unlock_erase_execute_no_vpp);

    return UNITY_END();
}
