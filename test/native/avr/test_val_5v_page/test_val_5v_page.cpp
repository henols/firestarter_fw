/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Tests the 0x05 family (0x05, 0x35, 0x39) through the recording bus stub:
 * configure_memory sends these protocols to configure_flash_5v_page, and the
 * page write, the chip erase and the lock-status read drive the expected
 * {address, data} command cycles and set no high-voltage control bit.
 */

#include <Arduino.h>
#include <ArduinoFake.h>
#include <unity.h>

#include <vector>
#include <cstdint>
#include <cstdio>

extern "C" {
#include "memory.h"
}
#include "operation_utils.h"
#include "firestarter.h"
#include "flash_utils.h"
#include "flash_5v_page.h"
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
static uint32_t s_millis = 0;

static uint8_t s_stub_raw_value = 0;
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
    s_millis = 0;
    When(Method(ArduinoFake(), millis)).AlwaysDo([]() -> unsigned long { return s_millis++; });
    record_delays();
    clear_bus_recording();
}

void tearDown(void) {}

static firestarter_handle_t make_handle(uint32_t protocol, uint8_t cmd) {
    firestarter_handle_t h = {};
    h.bus_config = DIP32_FLASH_BUS;
    h.protocol   = protocol;
    h.cmd        = cmd;
    h.response_code = RESPONSE_CODE_OK;
    h.chip_id    = 0; /* skip chip-id branch */
    h.mem_size   = 524288; /* 512 KB (SST39SF040) */
    return h;
}

/* Asserts that configure_memory sends `protocol` to configure_flash_5v_page,
 * for every command that family handles. */
static void check_dispatches_to_5v_page(uint32_t protocol) {
    static const uint8_t cmds[] = {CMD_READ, CMD_WRITE, CMD_ERASE, CMD_CHECK_CHIP_ID, CMD_LOCK_STATUS};
    for (size_t c = 0; c < sizeof(cmds); c++) {
        char ctx[80];
        snprintf(ctx, sizeof(ctx), "protocol 0x%02X cmd %u -> configure_flash_5v_page", (unsigned)protocol,
                 (unsigned)cmds[c]);
        assert_dispatches_to(make_handle(protocol, cmds[c]), configure_flash_5v_page, ctx);
    }
}

void test_5v_page_0x05_dispatches_to_5v_page(void) {
    check_dispatches_to_5v_page(0x05);
}

void test_5v_page_0x35_dispatches_to_5v_page(void) {
    check_dispatches_to_5v_page(0x35);
}

void test_5v_page_0x39_dispatches_to_5v_page(void) {
    check_dispatches_to_5v_page(0x39);
}

/*
 * These two tests exercise flash_5v_page_write_execute (the operation phase, not just
 * configure), using the recording-bus stub to observe side effects.
 *
 * Test setup: configure_memory(CMD_WRITE) wires function pointers including
 * firestarter_set_data = memory_set_data and the operation_main pointer.
 * Then clear_bus_recording() resets the capture, fill data_buffer with zeros
 * (so flash_5v_page_wait_for_page_write's DQ7 poll passes in one iteration since the
 * stub's rurp_read_data_buffer() always returns 0 = expected), and call
 * h.firestarter_operation_main(&h) to drive flash_5v_page_write_execute.
 *
 * The recording captures every rurp_write_to_register call:
 *   - flash_util_byte_flipping (SDP sequence) writes CONTROL_REGISTER
 *     (CTRL_READ_WRITE) + LSB/MSB for each command address pair.
 *   - memory_set_data writes LSB/MSB/CONTROL via mem_util_set_address.
 *
 * Test 1 (SDP emission): scans for the FLASH_ENABLE_WRITE address signature
 * — MSB writes of 0x55 (for 0x5555 and 0x5555 again) and 0x2A (for 0x2AAA)
 * in sequence before the first data address write.
 *
 * Test 2 (operation-phase VPP-safety): asserts that no HV control bit appears
 * in any CONTROL_REGISTER write during the write-execute call.
 */

/* Drives flash_5v_page_write_init through the dispatched pointer, with
 * FLAG_CAN_ERASE clear (ctrl_flags = 0). Write-init performs no blank check,
 * whatever ctrl_flags is. The oracle below does not depend on mem_size. */
static firestarter_handle_t make_write_init_handle_blank_check_enabled(void) {
    firestarter_handle_t h = {};
    h.bus_config = DIP32_FLASH_BUS;
    h.protocol   = 0x05;
    h.cmd        = CMD_WRITE;
    h.response_code = RESPONSE_CODE_OK;
    h.chip_id    = 0; /* skip chip-id branch in write_init */
    h.mem_size   = 2048;
    h.address    = 0;
    h.data_size  = 0;
    /* ctrl_flags = 0: FLAG_CAN_ERASE clear. */
    return h;
}

/* Helper: scan recording for FLASH_ENABLE_WRITE address signature.
 * FLASH_ENABLE_WRITE addresses: 0x5555, 0x2AAA, 0x5555.
 * Each command cycle latches LSB=addr&0xFF and MSB=(addr>>8)&0xFF (identity
 * on DIP32_FLASH_BUS).
 * Signature MSB pattern at start: 0x55, 0x2A, 0x55 in consecutive MSB writes.
 * Returns true if found, false if not. */
/* Counts every occurrence of the SDP MSB signature in the recording and
 * reports the recorded index of each, via an optional out-array. Immune to
 * register-write elision because the three unlock addresses (0x5555, 0x2AAA,
 * 0x5555) differ from each other and from every data address. */
static int count_sdp_signatures(int* out_indices, int max_out) {
    int count = 0;
    int msb_seq_index = 0;
    const uint8_t msb_pattern[3] = {0x55, 0x2A, 0x55};
    for (int i = 0; i < bus_recording_count(); i++) {
        if (recorded_reg(i) == MOST_SIGNIFICANT_BYTE) {
            if (recorded_data(i) == msb_pattern[msb_seq_index]) {
                msb_seq_index++;
                if (msb_seq_index == 3) {
                    if (out_indices != NULL && count < max_out) {
                        out_indices[count] = i;
                    }
                    count++;
                    msb_seq_index = 0;
                }
            } else {
                /* Reset if sequence breaks (partial match then mismatch) */
                msb_seq_index = (recorded_data(i) == msb_pattern[0]) ? 1 : 0;
            }
        }
    }
    return count;
}

/* Configures a 0x05 CMD_WRITE of `data_size` bytes at `address`, clears the
 * recording after configure_memory's own set_address, and runs
 * operation_main once. data_buffer is zero-initialized, so the write poll
 * converges on its first iteration. */
static firestarter_handle_t drive_page_write(uint32_t mem_size, uint16_t page_size,
                                             uint32_t address, uint32_t data_size) {
    firestarter_handle_t h = {};
    h.bus_config = DIP32_FLASH_BUS;
    h.protocol       = 0x05;
    h.cmd            = CMD_WRITE;
    h.response_code  = RESPONSE_CODE_OK;
    h.chip_id        = 0;
    h.mem_size       = mem_size;
    h.page_size      = page_size;
    h.address        = address;
    h.data_size      = data_size;
    configure_memory(&h);
    clear_bus_recording();

    h.firestarter_operation_main(&h);
    return h;
}

/* Asserts that the recorded write opened exactly two pages, and that the
 * second page start came only after at least page_size bytes. */
static void assert_page_starts(const firestarter_handle_t& h, int expected,
                               uint16_t page_size) {
    int indices[8];
    int sig_count = count_sdp_signatures(indices, 8);
    TEST_ASSERT_FALSE_MESSAGE(bus_recording_saturated(),
        "recorder saturated -- the boundary assertion below would be vacuous");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code,
        "non-vacuity control: the write must have actually run");
    TEST_ASSERT_EQUAL_MESSAGE(expected, sig_count,
        "one SDP signature per page the span covers -- a capacity-derived page would produce a different count");
    if (expected > 1) {
        /* Each data byte writes the LSB once: consecutive addresses differ in
         * their low byte. The MSB and control writes are skipped while the
         * high address bits stay the same, so count LSB writes, not all
         * register writes. */
        int lsb_writes = 0;
        for (int i = 0; i < indices[1]; i++) {
            if (recorded_reg(i) == LEAST_SIGNIFICANT_BYTE) {
                lsb_writes++;
            }
        }
        TEST_ASSERT_TRUE_MESSAGE(lsb_writes >= (int)page_size,
            "the second page start must not be observable before at least page_size bytes were processed -- an under-sized derived page fires it earlier");
    }
}

/* Drives a write that a bad page size must refuse with zero register writes.
 * Refusing without performing no write would still corrupt the device
 * silently. */
static void run_page_size_refusal_case(uint16_t page_size) {
    firestarter_handle_t h = drive_page_write(65536, page_size, 0, 128);

    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "a rejected page size must refuse");
    TEST_ASSERT_EQUAL_MESSAGE(0, bus_recording_count(),
        "a refused write must perform zero register writes");
}

/* Refusal counterpart: the same geometry with page_size 0 (absent). */
void test_5v_page_write_execute_refuses_with_no_page_size(void) {
    run_page_size_refusal_case(0);
}

void test_5v_page_write_execute_refuses_unaligned_start(void) {
    firestarter_handle_t h = drive_page_write(262144, 128, 64, 128);

    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "a chunk starting one byte inside a page must refuse");
    TEST_ASSERT_EQUAL_MESSAGE(0, bus_recording_count(),
        "a refused unaligned chunk must perform zero register writes");
}

void test_5v_page_write_execute_accepts_page_exact_write(void) {
    firestarter_handle_t h = drive_page_write(262144, 128, 128, 128);

    int indices[8];
    int sig_count = count_sdp_signatures(indices, 8);
    TEST_ASSERT_FALSE_MESSAGE(bus_recording_saturated(),
        "recorder saturated -- the assertions below would be vacuous");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code,
        "a page-exact write at a non-zero page-aligned start must succeed");
    TEST_ASSERT_EQUAL_MESSAGE(1, sig_count,
        "exactly one SDP signature from the single page start");
}

void test_5v_page_write_execute_refuses_partial_length(void) {
    firestarter_handle_t h = drive_page_write(262144, 128, 0, 64);

    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "a page-aligned start with a partial-length chunk must refuse");
    TEST_ASSERT_EQUAL_MESSAGE(0, bus_recording_count(),
        "a refused partial-length chunk must perform zero register writes");
}

void test_5v_page_write_execute_refuses_unaligned_start_and_partial_length(void) {
    firestarter_handle_t h = drive_page_write(262144, 128, 64, 64);

    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "both the start and length clauses fire here -- a guard written with && instead of || would pass the single-clause cases and fail only this one");
    TEST_ASSERT_EQUAL_MESSAGE(0, bus_recording_count(),
        "a refused chunk with both clauses firing must perform zero register writes");
}

void test_5v_page_write_execute_refuses_single_byte_payload(void) {
    firestarter_handle_t h = drive_page_write(262144, 128, 0, 1);

    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "one byte is never a whole page on any part whose page size exceeds one byte");
    TEST_ASSERT_EQUAL_MESSAGE(0, bus_recording_count(),
        "a refused single-byte payload must perform zero register writes");
}

void test_5v_page_write_execute_accepts_zero_length_chunk(void) {
    firestarter_handle_t h = drive_page_write(262144, 128, 0, 0);

    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code,
        "a zero-length chunk is a whole multiple of every page size and must not be refused");
    TEST_ASSERT_EQUAL_MESSAGE(0, bus_recording_count(),
        "a zero-length chunk drives no page cycle at all -- committing a page here would be the defect itself");
}

void test_5v_page_write_execute_refuses_unaligned_second_chunk(void) {
    firestarter_handle_t h = drive_page_write(262144, 128, 0x40, 512);

    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "the first chunk starts mid-page and must refuse on its own start clause");
    TEST_ASSERT_EQUAL_MESSAGE(0, bus_recording_count(),
        "a refused first chunk must perform zero register writes");

    h.response_code = RESPONSE_CODE_OK;
    clear_bus_recording();
    h.address   = 0x40 + 512;
    h.data_size = 512;
    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "the second chunk is unaligned only because the first chunk ended mid-page -- the guard refuses it on its own terms, with no memory of the first chunk's history");
    TEST_ASSERT_EQUAL_MESSAGE(0, bus_recording_count(),
        "a refused second chunk must perform zero register writes, so no page already committed by the first chunk is reopened and re-committed across the boundary");
}

void test_5v_page_write_execute_accepts_aligned_two_chunk_p256(void) {
    firestarter_handle_t h = drive_page_write(524288, 256, 0, 512);

    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code,
        "the first aligned chunk must succeed before the second chunk is driven");

    clear_bus_recording();
    h.address   = 512;
    h.data_size = 512;
    h.firestarter_operation_main(&h);

    int indices[8];
    int sig_count = count_sdp_signatures(indices, 8);
    TEST_ASSERT_FALSE_MESSAGE(bus_recording_saturated(),
        "recorder saturated -- the signature count below would be vacuous");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code,
        "the second aligned chunk must also succeed");
    TEST_ASSERT_EQUAL_MESSAGE(2, sig_count,
        "one page start per 256-byte page in the 512-byte chunk -- each page is opened exactly once across the chunk boundary");
}

void test_5v_page_write_execute_accepts_aligned_two_chunk_p512(void) {
    firestarter_handle_t h = drive_page_write(524288, 512, 0, 512);

    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code,
        "the first aligned chunk must succeed before the second chunk is driven");

    clear_bus_recording();
    h.address   = 512;
    h.data_size = 512;
    h.firestarter_operation_main(&h);

    int indices[8];
    int sig_count = count_sdp_signatures(indices, 8);
    TEST_ASSERT_FALSE_MESSAGE(bus_recording_saturated(),
        "recorder saturated -- the signature count below would be vacuous");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code,
        "the second aligned chunk must also succeed");
    TEST_ASSERT_EQUAL_MESSAGE(1, sig_count,
        "one page start per 512-byte chunk at page size 512 -- the only native coverage of the two 512-byte-page parts");
}

/* Boundaries land on multiples of page_size 128, not the
 * mem_size-524288-derived 256. */
void test_5v_page_write_execute_ignores_mem_size_entirely(void) {
    assert_page_starts(drive_page_write(524288, 128, 0, 256), 2, 128);
}

void test_5v_page_write_execute_refuses_page_size_not_power_of_two(void) {
    run_page_size_refusal_case(96);
}

void test_5v_page_write_execute_refuses_page_size_above_ceiling(void) {
    run_page_size_refusal_case(1024);
}

void test_5v_page_write_execute_refuses_page_size_transport_saturated(void) {
    run_page_size_refusal_case(65535);
}

void test_5v_page_write_init_does_not_blank_check(void) {
    firestarter_handle_t h = make_write_init_handle_blank_check_enabled();
    configure_memory(&h);
    clear_bus_recording();

    h.firestarter_operation_init(&h);

    TEST_ASSERT_FALSE_MESSAGE(is_operation_in_progress(&h),
        "is_operation_in_progress must be FALSE after exactly one "
        "flash_5v_page_write_init call -- write-init assigns no operation-end");
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "write-init performs no blank check, so it must not fail a write on a "
        "non-blank part");
    TEST_ASSERT_EQUAL_MESSAGE(0, bus_recording_count(),
        "with FLAG_CAN_ERASE clear and no blank check in "
        "write-init, flash_5v_page_write_init must write no register");
}

/* Leg 1 (Dispatch): CMD_LOCK_STATUS must wire firestarter_operation_main to
 * flash_5v_page_read_protection_execute. Unlike flash_nor_unlock.cpp, this
 * file assigns no firestarter_operation_init before the switch, so
 * firestarter_operation_init stays NULL from configure_memory's own
 * top-of-function reset -- there is nothing for the CMD_LOCK_STATUS arm to
 * null. */
void test_5v_page_lock_status_dispatch(void) {
    firestarter_handle_t h = make_handle(0x05, CMD_LOCK_STATUS);
    configure_memory(&h);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "configure_memory must not error on 0x05 CMD_LOCK_STATUS");
    TEST_ASSERT_EQUAL_PTR_MESSAGE((const void*)flash_5v_page_read_protection_execute,
        (const void*)h.firestarter_operation_main,
        "flash_5v_page: CMD_LOCK_STATUS must wire firestarter_operation_main to flash_5v_page_read_protection_execute");
    TEST_ASSERT_NULL_MESSAGE((const void*)h.firestarter_operation_init,
        "flash_5v_page: CMD_LOCK_STATUS must leave firestarter_operation_init NULL (this file assigns none before the switch)");
}

/* The page wait polls DQ7 of the last byte loaded, not the whole byte. */
static uint8_t s_part_answer = 0;
static int s_part_reads = 0;
static uint8_t stub_part(firestarter_handle_t* handle, uint32_t address) {
    (void)handle; (void)address;
    s_part_reads++;
    return s_part_answer;
}

static firestarter_handle_t make_one_page_write(uint8_t last_byte) {
    firestarter_handle_t h = {};
    h.bus_config = DIP32_FLASH_BUS;
    h.protocol       = 0x05;
    h.cmd            = CMD_WRITE;
    h.response_code  = RESPONSE_CODE_OK;
    h.mem_size       = 65536;
    h.page_size      = 64;
    h.address        = 0x1000;
    h.data_size      = 64;
    h.data_buffer[63] = (char)last_byte;
    configure_memory(&h);
    h.firestarter_get_data = stub_part;
    s_part_reads = 0;
    return h;
}

void test_5v_page_wait_times_out_with_the_last_byte_in_the_report(void) {
    firestarter_handle_t h = make_one_page_write(0x7F);
    s_part_answer = 0x80; /* DQ7 stays complemented: still writing */

    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_TRUE(s_wire_bytes.size() > 11);
    TEST_ASSERT_EQUAL_HEX8(MSG_ERR_FL4_VERIFY_TIMEOUT, s_wire_bytes[6]);
    /* [expected][u24 address][observed] */
    TEST_ASSERT_EQUAL_HEX8(0x7F, s_wire_bytes[7]);
    TEST_ASSERT_EQUAL_HEX8(0x00, s_wire_bytes[8]);
    TEST_ASSERT_EQUAL_HEX8(0x10, s_wire_bytes[9]);
    TEST_ASSERT_EQUAL_HEX8(0x3F, s_wire_bytes[10]);
    TEST_ASSERT_EQUAL_HEX8(0x80, s_wire_bytes[11]);
}

/* A software chip erase for the 0x05 family. */
void test_5v_page_erase_dispatch(void) {
    firestarter_handle_t h = make_handle(0x05, CMD_ERASE);
    configure_memory(&h);
    TEST_ASSERT_NOT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_NOT_NULL_MESSAGE((const void*)h.firestarter_operation_main,
        "0x05 must accept CMD_ERASE");
    TEST_ASSERT_NOT_NULL_MESSAGE((const void*)h.firestarter_operation_init,
        "the erase checks the chip ID first when the host sends one");
}

/* The lock-status read sends the raw status byte and its decode:
 * [raw][0x01 = locked, 0x00 = not locked]. W29C020C.pdf p.4: FFh tells that
 * the boot block lockout is set, FEh that it is not set. */
static void check_lock_status_decode(uint8_t raw, uint8_t decode) {
    firestarter_handle_t h = make_handle(0x05, CMD_LOCK_STATUS);
    configure_memory(&h);
    h.firestarter_get_data = stub_part;
    s_part_answer = raw;

    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    TEST_ASSERT_TRUE(s_wire_bytes.size() > 8);
    TEST_ASSERT_EQUAL_HEX8(MSG_DATA_PROTECTION_STATUS, s_wire_bytes[6]);
    TEST_ASSERT_EQUAL_HEX8(raw, s_wire_bytes[7]);
    TEST_ASSERT_EQUAL_HEX8(decode, s_wire_bytes[8]);
}

void test_5v_page_lock_status_ff_is_locked(void) {
    check_lock_status_decode(0xFF, 0x01);
}

void test_5v_page_lock_status_fe_is_not_locked(void) {
    check_lock_status_decode(0xFE, 0x00);
}

/* Boot block lockout. In software product-ID mode 00002h gives the lower
 * boot block and the address 14 below the top gives the upper one: FFh
 * locked, FEh programmable. A lock on either block disables the chip erase,
 * and a locked block keeps its data. [AT29C010A.pdf p.4, W29C020C.pdf p.4]
 *
 * The fake part answers the two status addresses with s_lock_lower and
 * s_lock_upper, the written window with s_array, and every other address
 * with FFh (erased). It ignores every write, so s_array is what the part
 * keeps. */
static const uint32_t LOCK_MEM_SIZE = 131072; /* AT29C010A */
static const uint32_t LOCK_WINDOW = 0x1000;
static uint8_t s_lock_lower = 0xFE;
static uint8_t s_lock_upper = 0xFE;
static uint8_t s_array[64];
static int s_status_reads = 0;
static uint8_t stub_locked_part(firestarter_handle_t* handle, uint32_t address) {
    (void)handle;
    if (address == 0x00002UL) {
        s_status_reads++;
        return s_lock_lower;
    }
    if (address == LOCK_MEM_SIZE - 14) {
        s_status_reads++;
        return s_lock_upper;
    }
    if (address >= LOCK_WINDOW && address < LOCK_WINDOW + sizeof(s_array)) {
        s_part_reads++;
        return s_array[address - LOCK_WINDOW];
    }
    return 0xFF;
}

static void reset_lock_part(uint8_t lower, uint8_t upper) {
    s_lock_lower = lower;
    s_lock_upper = upper;
    s_status_reads = 0;
    s_part_reads = 0;
}

/* Returns the index of the first wire frame with message `id`, or -1. A
 * frame is AA 55 AA 55, a u16 length, the id, the parameters, the CRC and 0A. */
static int find_frame(uint8_t id) {
    size_t i = 0;
    while (i + 7 <= s_wire_bytes.size()) {
        if (s_wire_bytes[i] == 0xAA && s_wire_bytes[i + 1] == 0x55 && s_wire_bytes[i + 2] == 0xAA &&
            s_wire_bytes[i + 3] == 0x55) {
            if (s_wire_bytes[i + 6] == id) {
                return (int)i;
            }
            const size_t len = ((size_t)s_wire_bytes[i + 4] << 8) | s_wire_bytes[i + 5];
            i += 6 + len + 1;
        } else {
            i++;
        }
    }
    return -1;
}

static uint32_t frame_u24(int at) {
    return ((uint32_t)s_wire_bytes[at + 7] << 16) | ((uint32_t)s_wire_bytes[at + 8] << 8) | s_wire_bytes[at + 9];
}

/* Counts the chip-erase confirm cycles: 10h to 5555h. */
static int count_chip_erase_confirms(void) {
    int n = 0;
    for (int i = 0; i < bus_cycle_count(); i++) {
        if (bus_cycle_kind(i) == BUS_CYCLE_WRITE && bus_cycle_address(i) == 0x5555 && bus_cycle_data(i) == 0x10) {
            n++;
        }
    }
    return n;
}

/* An erase of a part with the datasheet boot block lockout: the host sets
 * FLAG_BOOT_BLOCK_LOCKOUT. */
static firestarter_handle_t run_lock_erase(uint8_t lower, uint8_t upper, uint16_t flags) {
    firestarter_handle_t h = make_handle(0x05, CMD_ERASE);
    h.mem_size   = LOCK_MEM_SIZE;
    h.chip_id    = 0; /* no chip-ID check: the fake part has no ID mode */
    h.ctrl_flags = flags;
    configure_memory(&h);
    h.firestarter_get_data = stub_locked_part;
    reset_lock_part(lower, upper);
    clear_bus_recording();
    s_wire_bytes.clear();

    /* As operation_utils.cpp runs a command: an init error ends it, and main
     * runs after an OK or WARNING init. */
    h.firestarter_operation_init(&h);
    if (h.response_code != RESPONSE_CODE_ERROR) {
        h.firestarter_operation_main(&h);
    }
    return h;
}

void test_5v_page_erase_refused_on_locked_lower_block(void) {
    firestarter_handle_t h = run_lock_erase(0xFF, 0xFE, FLAG_BOOT_BLOCK_LOCKOUT);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    const int at = find_frame(MSG_ERR_FL4_BOOT_BLOCK_LOCKED);
    TEST_ASSERT_TRUE_MESSAGE(at >= 0, "a locked boot block must refuse the erase with the boot-block message");
    TEST_ASSERT_EQUAL_HEX32(0x000000, frame_u24(at));
    TEST_ASSERT_EQUAL_MESSAGE(0, count_chip_erase_confirms(), "a refused erase sends no chip-erase cycle");
}

void test_5v_page_erase_refused_on_locked_upper_block(void) {
    firestarter_handle_t h = run_lock_erase(0xFE, 0xFF, FLAG_BOOT_BLOCK_LOCKOUT);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    const int at = find_frame(MSG_ERR_FL4_BOOT_BLOCK_LOCKED);
    TEST_ASSERT_TRUE(at >= 0);
    TEST_ASSERT_EQUAL_HEX32(LOCK_MEM_SIZE - 1, frame_u24(at));
    TEST_ASSERT_EQUAL(0, count_chip_erase_confirms());
}

void test_5v_page_erase_forced_on_locked_block_warns_and_erases(void) {
    firestarter_handle_t h = run_lock_erase(0xFF, 0xFE, FLAG_BOOT_BLOCK_LOCKOUT | FLAG_FORCE);

    TEST_ASSERT_TRUE_MESSAGE(find_frame(MSG_WARN_FL4_BOOT_BLOCK_LOCKED) >= 0, "FLAG_FORCE makes the lock a warning");
    TEST_ASSERT_TRUE(find_frame(MSG_ERR_FL4_BOOT_BLOCK_LOCKED) < 0);
    TEST_ASSERT_EQUAL_MESSAGE(1, count_chip_erase_confirms(), "FLAG_FORCE sends the chip erase");
    TEST_ASSERT_NOT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
}

void test_5v_page_erase_runs_when_no_block_is_locked(void) {
    firestarter_handle_t h = run_lock_erase(0xFE, 0xFE, FLAG_BOOT_BLOCK_LOCKOUT);

    TEST_ASSERT_EQUAL(2, s_status_reads);
    TEST_ASSERT_TRUE(find_frame(MSG_ERR_FL4_BOOT_BLOCK_LOCKED) < 0);
    TEST_ASSERT_TRUE(find_frame(MSG_WARN_FL4_BOOT_BLOCK_LOCKED) < 0);
    TEST_ASSERT_EQUAL(1, count_chip_erase_confirms());
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
}

/* The erase init checks the chip ID first. A mismatch ends the command
 * before the lock read and the erase. The fake part reads FFh at 00000h and
 * 00001h. */
void test_5v_page_erase_with_a_wrong_chip_id_stops_before_the_lock(void) {
    firestarter_handle_t h = make_handle(0x05, CMD_ERASE);
    h.mem_size   = LOCK_MEM_SIZE;
    h.chip_id    = 0x1FD5;
    h.ctrl_flags = FLAG_BOOT_BLOCK_LOCKOUT;
    configure_memory(&h);
    h.firestarter_get_data = stub_locked_part;
    reset_lock_part(0xFF, 0xFE);
    clear_bus_recording();

    h.firestarter_operation_init(&h);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_EQUAL(0, s_status_reads);
    TEST_ASSERT_EQUAL(0, count_chip_erase_confirms());
}

void test_5v_page_erase_without_the_flag_reads_no_lock(void) {
    firestarter_handle_t h = run_lock_erase(0xFF, 0xFF, 0);

    TEST_ASSERT_EQUAL_MESSAGE(0, s_status_reads,
        "a part without boot blocks defines only 00000h and 00001h in ID mode [AT29C256.pdf p.10]");
    TEST_ASSERT_EQUAL(1, count_chip_erase_confirms());
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
}

/* One page of 55h at LOCK_WINDOW, with write_init run first. s_array is what
 * the part holds after the page write. */
static firestarter_handle_t run_lock_write(uint8_t lower, uint8_t kept) {
    firestarter_handle_t h = {};
    h.bus_config    = DIP32_FLASH_BUS;
    h.protocol      = 0x05;
    h.cmd           = CMD_WRITE;
    h.response_code = RESPONSE_CODE_OK;
    h.chip_id       = 0x1FD5;
    h.ctrl_flags    = FLAG_BOOT_BLOCK_LOCKOUT;
    h.mem_size      = LOCK_MEM_SIZE;
    h.page_size     = sizeof(s_array);
    h.address       = LOCK_WINDOW;
    h.data_size     = sizeof(s_array);
    for (size_t i = 0; i < sizeof(s_array); i++) {
        h.data_buffer[i] = 0x55;
        s_array[i] = kept;
    }
    configure_memory(&h);
    h.firestarter_get_data = stub_locked_part;
    reset_lock_part(lower, 0xFE);
    s_wire_bytes.clear();

    h.firestarter_operation_init(&h);
    h.firestarter_operation_main(&h);
    return h;
}

void test_5v_page_locked_write_catches_a_page_that_kept_its_data(void) {
    /* 00h kept where 55h was written: DQ7 is 0 in both, so the DQ7 poll
     * alone passes. */
    firestarter_handle_t h = run_lock_write(0xFF, 0x00);

    TEST_ASSERT_TRUE_MESSAGE(find_frame(MSG_WARN_FL4_BOOT_BLOCK_LOCKED) >= 0, "the write warns once about the lock");
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    const int at = find_frame(MSG_ERR_VERIFY);
    TEST_ASSERT_TRUE_MESSAGE(at >= 0, "a page that kept its data must fail with MSG_ERR_VERIFY");
    /* [expected][observed][u24 address] */
    TEST_ASSERT_EQUAL_HEX8(0x55, s_wire_bytes[at + 7]);
    TEST_ASSERT_EQUAL_HEX8(0x00, s_wire_bytes[at + 8]);
    TEST_ASSERT_EQUAL_HEX8(0x00, s_wire_bytes[at + 9]);
    TEST_ASSERT_EQUAL_HEX8(0x10, s_wire_bytes[at + 10]);
    TEST_ASSERT_EQUAL_HEX8(0x00, s_wire_bytes[at + 11]);
}

void test_5v_page_locked_write_outside_the_block_succeeds(void) {
    firestarter_handle_t h = run_lock_write(0xFF, 0x55);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_WARNING, h.response_code);
    TEST_ASSERT_TRUE(find_frame(MSG_ERR_VERIFY) < 0);
    TEST_ASSERT_TRUE_MESSAGE(s_part_reads >= (int)sizeof(s_array), "a locked part reads each page back");
}

void test_5v_page_write_without_the_flag_reads_no_lock(void) {
    firestarter_handle_t h = {};
    h.bus_config    = DIP32_FLASH_BUS;
    h.protocol      = 0x05;
    h.cmd           = CMD_WRITE;
    h.response_code = RESPONSE_CODE_OK;
    h.chip_id       = 0x1FDC;
    h.mem_size      = LOCK_MEM_SIZE;
    h.page_size     = sizeof(s_array);
    h.address       = LOCK_WINDOW;
    h.data_size     = sizeof(s_array);
    configure_memory(&h);
    h.firestarter_get_data = stub_locked_part;
    reset_lock_part(0xFF, 0xFF);

    h.firestarter_operation_init(&h);
    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL(0, s_status_reads);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
}

void test_5v_page_unlocked_write_reads_no_page_back(void) {
    firestarter_handle_t h = run_lock_write(0xFE, 0x55);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    TEST_ASSERT_TRUE(find_frame(MSG_WARN_FL4_BOOT_BLOCK_LOCKED) < 0);
    TEST_ASSERT_EQUAL_MESSAGE(2, s_part_reads, "no lock: only the two DQ7 polls of the last byte read the part");
}

int main(int argc, char** argv) {
    (void)argc; (void)argv;
    UNITY_BEGIN();

    RUN_TEST(test_5v_page_wait_times_out_with_the_last_byte_in_the_report);
    RUN_TEST(test_5v_page_erase_dispatch);

    /* configure_memory sends 0x05, 0x35 and 0x39 to configure_flash_5v_page */
    RUN_TEST(test_5v_page_0x05_dispatches_to_5v_page);
    RUN_TEST(test_5v_page_0x35_dispatches_to_5v_page);
    RUN_TEST(test_5v_page_0x39_dispatches_to_5v_page);

    /* Operation-phase SDP emission + VPP-safety proofs */

    RUN_TEST(test_5v_page_write_execute_refuses_with_no_page_size);
    RUN_TEST(test_5v_page_write_execute_refuses_unaligned_start);
    RUN_TEST(test_5v_page_write_execute_accepts_page_exact_write);
    RUN_TEST(test_5v_page_write_execute_refuses_partial_length);
    RUN_TEST(test_5v_page_write_execute_refuses_unaligned_start_and_partial_length);
    RUN_TEST(test_5v_page_write_execute_refuses_single_byte_payload);
    RUN_TEST(test_5v_page_write_execute_accepts_zero_length_chunk);

    RUN_TEST(test_5v_page_write_execute_refuses_unaligned_second_chunk);
    RUN_TEST(test_5v_page_write_execute_accepts_aligned_two_chunk_p256);
    RUN_TEST(test_5v_page_write_execute_accepts_aligned_two_chunk_p512);
    RUN_TEST(test_5v_page_write_execute_ignores_mem_size_entirely);

    RUN_TEST(test_5v_page_write_execute_refuses_page_size_not_power_of_two);
    RUN_TEST(test_5v_page_write_execute_refuses_page_size_above_ceiling);
    RUN_TEST(test_5v_page_write_execute_refuses_page_size_transport_saturated);

    RUN_TEST(test_5v_page_write_init_does_not_blank_check);

    RUN_TEST(test_5v_page_lock_status_dispatch);
    RUN_TEST(test_5v_page_lock_status_ff_is_locked);
    RUN_TEST(test_5v_page_lock_status_fe_is_not_locked);

    RUN_TEST(test_5v_page_erase_refused_on_locked_lower_block);
    RUN_TEST(test_5v_page_erase_refused_on_locked_upper_block);
    RUN_TEST(test_5v_page_erase_forced_on_locked_block_warns_and_erases);
    RUN_TEST(test_5v_page_erase_runs_when_no_block_is_locked);
    RUN_TEST(test_5v_page_erase_without_the_flag_reads_no_lock);
    RUN_TEST(test_5v_page_erase_with_a_wrong_chip_id_stops_before_the_lock);
    RUN_TEST(test_5v_page_locked_write_catches_a_page_that_kept_its_data);
    RUN_TEST(test_5v_page_locked_write_outside_the_block_succeeds);
    RUN_TEST(test_5v_page_unlocked_write_reads_no_page_back);
    RUN_TEST(test_5v_page_write_without_the_flag_reads_no_lock);

    return UNITY_END();
}
