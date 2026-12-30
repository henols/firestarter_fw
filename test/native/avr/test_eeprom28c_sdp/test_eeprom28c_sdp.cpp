/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Validation ceiling: every claim
 * this suite embodies is software-layer — code emits a sequence, code
 * asserts on it. No AT28C part was ever on the bench, and nothing here is
 * evidence about silicon state.
 */

#include <Arduino.h>
#include <ArduinoFake.h>
#include <unity.h>
#include <string.h>
#include <stdio.h>
#include <vector>

extern "C" {
#include "memory.h"
#include "eeprom_28c.h"
#include "messages.h"
}
#include "firestarter.h"
#include "flash_utils.h"
#include "operation_utils.h"
#include "../_shared/sdp_bus_config.h"
#include "../_shared/frame_capture.h"
#include "../_shared/sdp_expected.h"

using namespace fakeit;

extern "C" void reset_register_cache(uint8_t lsb, uint8_t msb, rurp_register_t ctrl);

extern const byte_flip_t EEPROM_SDP_DISABLE[6];

/* ─────────────────────────────────────────────────────────────────────────
 * setUp / tearDown
 * ───────────────────────────────────────────────────────────────────────── */

/* Address-keyed mock state, reset per case in setUp(). For cases 1-5 the
 * identity axis is irrelevant (chip_id == 0 skips eeprom28c_check_chip_id
 * entirely), and the mock's virgin 0xFF at 0x5555 makes
 * eeprom28c_wait_for_write time out without adding strobes to the recorded
 * stream (strobe_overflowed() == 0: the 2000 poll iterations add zero
 * strobes). */
static uint32_t s_mfr_addr_keyed;
static uint8_t  s_mfr_hi_keyed;
static uint8_t  s_mfr_lo_keyed;
static int      s_reads_at_mfr_addr;
static int      s_reads_at_poll_addr;
static bool     s_poll_addr_toggles;

/* The tick source is a scripted queue.
 * s_micros_script holds the scripted tick sequence; s_micros_cursor is the
 * monotonic read position (never wraps, never resets except via
 * sdp_script_micros() or setUp()'s file-static reset block below).
 * s_micros_tail is the TAIL VALUE: once the cursor reaches the end of the
 * script, every subsequent micros() call returns s_micros_tail UNCHANGED
 * and the cursor stops advancing. This is exactly the part that can
 * silently corrupt a measurement -- a case that scripts fewer ticks than
 * the code path actually calls micros() will get the tail value for every
 * read past the script's end, which reads as "a real measurement" but is
 * actually just the tail repeated. A case that needs a BOUNDED number of
 * reads (e.g. asserting an exact elapsed value) must therefore script
 * enough entries to cover every micros() call the driven path makes, and
 * must never assume the script was exhausted -- assert on the REPORTED
 * value instead. All three reset to {} / 0 / 0 in setUp() below. */
static std::vector<uint32_t> s_micros_script;
static size_t   s_micros_cursor;
static uint32_t s_micros_tail;

/* Installs `ticks` as the scripted sequence and resets the cursor to 0, so a
 * case reads as "script these ticks, then drive". `tail` defaults to 0 --
 * once the script is exhausted, subsequent micros() calls return 0, so the
 * elapsed time past the scripted ticks is 0. */
static void sdp_script_micros(const std::vector<uint32_t>& ticks, uint32_t tail = 0) {
    s_micros_script = ticks;
    s_micros_cursor = 0;
    s_micros_tail = tail;
}

/* Decodes the u32 parameter of the FIRST captured frame
 * whose id byte matches `target_id`, walking captured_frames with the SAME
 * documented wire layout captured_frame_ids uses above (4-byte magic,
 * 2-byte big-endian length, 1 id byte, params, 1 crc byte, 1 anchor byte).
 * len_value = 1 (id) + param_count + 1 (crc) (test_rurp_log_id.cpp's own
 * comment), so a *_U32 id -- exactly 4 param bytes, big-endian
 * (rurp_log_id_u32, rurp_serial_utils.cpp) -- always carries len_value == 6.
 * Returns true and writes *out_value on a match; false if the id never
 * appears. Membership alone (ids_contains) is NOT enough to prove a
 * tracker reports the right number -- a tracker that always reported zero,
 * or the LAST interval instead of the worst, would still pass a
 * membership-only check. */
static bool sdp_decode_u32_param_for_id(uint8_t target_id, uint32_t* out_value) {
    size_t offset = 0;
    while (offset + 7 <= captured_frames.size()) {
        uint16_t len_value = (uint16_t)(((uint16_t)captured_frames[offset + 4] << 8) | captured_frames[offset + 5]);
        size_t frame_size = 4 + 2 + (size_t)len_value + 1;
        if (offset + frame_size > captured_frames.size()) {
            break; /* incomplete trailing frame -- not expected in these cases */
        }
        uint8_t id = captured_frames[offset + 6];
        if (id == target_id) {
            TEST_ASSERT_EQUAL_MESSAGE(6, (int)len_value,
                "sdp_decode_u32_param_for_id: matched id's length field is not exactly "
                "1(id)+4(u32 params)+1(crc) -- this helper only decodes a single u32 parameter");
            *out_value = ((uint32_t)captured_frames[offset + 7] << 24) |
                         ((uint32_t)captured_frames[offset + 8] << 16) |
                         ((uint32_t)captured_frames[offset + 9] << 8) |
                         (uint32_t)captured_frames[offset + 10];
            return true;
        }
        offset += frame_size;
    }
    return false;
}

void setUp(void) {
    ArduinoFakeReset();
    capture_serial_writes();
    When(Method(ArduinoFake(Serial), flush)).AlwaysReturn();
    When(Method(ArduinoFake(), delayMicroseconds)).AlwaysReturn();
    When(Method(ArduinoFake(), delay)).AlwaysReturn();
    When(Method(ArduinoFake(), millis)).AlwaysReturn(0);
    When(Method(ArduinoFake(), micros)).AlwaysDo([]() -> unsigned long {
        unsigned long v;
        if (s_micros_cursor < s_micros_script.size()) {
            v = s_micros_script[s_micros_cursor];
            s_micros_cursor++;
        } else {
            v = s_micros_tail; /* script exhausted -- see the tail-value comment above */
        }
        return v;
    });

    clear_strobes();
    reset_register_cache(0x00, 0x00, 0x00);

    s_mfr_addr_keyed = 0;
    s_mfr_hi_keyed = 0xFF;
    s_mfr_lo_keyed = 0xFF;
    s_reads_at_mfr_addr = 0;
    s_reads_at_poll_addr = 0;
    s_poll_addr_toggles = false;
    s_micros_script.clear();
    s_micros_cursor = 0;
    s_micros_tail = 0;
    captured_frames.clear();
}

void tearDown(void) {}

/* ─────────────────────────────────────────────────────────────────────────
 * Handle + drive helpers
 * ───────────────────────────────────────────────────────────────────────── */

static firestarter_handle_t make_sdp_handle(const sdp_bus_config_row_t& row, uint32_t extra_flags = 0) {
    firestarter_handle_t h = {};
    h.protocol = 0x0D;
    h.cmd = CMD_WRITE;
    h.response_code = RESPONSE_CODE_OK;
    h.chip_id = 0; /* skip chip-id branch for cases 1-5 */
    h.mem_size = row.mem_size;
    h.bus_config = row.bus_config;
    h.ctrl_flags = extra_flags;
    return h;
}

static firestarter_handle_t make_sdp_handle_blank_check_enabled(const sdp_bus_config_row_t& row) {
    firestarter_handle_t h = {};
    h.protocol = 0x0D;
    h.cmd = CMD_WRITE;
    h.response_code = RESPONSE_CODE_OK;
    h.chip_id = 0;
    h.mem_size = row.mem_size;
    h.bus_config = row.bus_config;
    h.ctrl_flags = 0;
    return h;
}

static firestarter_handle_t make_identity_handle(uint16_t expected_chip_id, uint32_t ctrl_flags) {
    firestarter_handle_t h = {};
    h.protocol = 0x0D;
    h.cmd = CMD_WRITE;
    h.mem_size = 32768; /* AT28C256 -- mfr_addr = mem_size - 64 = 0x7FC0 */
    h.response_code = RESPONSE_CODE_OK;
    h.chip_id = expected_chip_id;
    h.bus_config = SDP_BUS_CONFIGS[0].bus_config;
    h.ctrl_flags = ctrl_flags;
    return h;
}

/* Dispatch on ADDRESS, not call order. Virgin 0xFF everywhere except the
 * two planted manufacturer/device identity bytes. The SDP completion-poll
 * address (0x5555) is never satisfied, so the poll adds no strobes and
 * full-stream equality is possible. */
static uint8_t mock_get_data_keyed(firestarter_handle_t*, uint32_t addr) {
    if (addr == s_mfr_addr_keyed) {
        s_reads_at_mfr_addr++;
        return s_mfr_hi_keyed;
    }
    if (addr == s_mfr_addr_keyed + 1) {
        s_reads_at_mfr_addr++;
        return s_mfr_lo_keyed;
    }
    if (addr == 0x5555) {
        s_reads_at_poll_addr++;
        if (s_poll_addr_toggles) {
            return (s_reads_at_poll_addr % 2 == 0) ? (uint8_t)0x00 : (uint8_t)0x40;
        }
        return 0xFF; /* virgin default -- never satisfies the 0x20 SDP-disable poll */
    }
    return 0xFF;
}

static void drive_write_init(firestarter_handle_t* h, rurp_register_t ctrl_seed) {
    configure_memory(h);
    h->firestarter_get_data = mock_get_data_keyed;
    reset_register_cache(0x00, 0x00, ctrl_seed);
    clear_strobes();
    h->firestarter_operation_init(h);
}

/* ─────────────────────────────────────────────────────────────────────────
 * driving the PRODUCTION lock op (CMD_SDP_LOCK)
 * ───────────────────────────────────────────────────────────────────────── */

/* Builds a handle for the lock op: CMD_SDP_LOCK, chip_id 0 (no identity
 * gate -- eeprom28c_sdp_lock_execute has none anyway, since init/end are
 * NULL for this cmd and configure_eeprom28c only ever sets `main`). */
static firestarter_handle_t make_lock_handle(const sdp_bus_config_row_t& row) {
    firestarter_handle_t h = {};
    h.protocol = 0x0D;
    h.cmd = CMD_SDP_LOCK;
    h.response_code = RESPONSE_CODE_OK;
    h.chip_id = 0;
    h.mem_size = row.mem_size;
    h.bus_config = row.bus_config;
    h.ctrl_flags = 0;
    return h;
}

static firestarter_handle_t make_erase_handle(const sdp_bus_config_row_t& row) {
    firestarter_handle_t h = {};
    h.protocol = 0x0D;
    h.cmd = CMD_ERASE;
    h.response_code = RESPONSE_CODE_OK;
    h.chip_id = 0;
    h.mem_size = row.mem_size;
    h.bus_config = row.bus_config;
    h.ctrl_flags = 0;
    return h;
}

static void drive_lock_op(firestarter_handle_t* h, rurp_register_t ctrl_seed) {
    configure_memory(h);
    reset_register_cache(0x00, 0x00, ctrl_seed);
    clear_strobes();
    h->firestarter_operation_main(h);
}

/*
 * A matching identity sets no error or warning, so eeprom28c_write_init
 * proceeds into flash_execute_command(EEPROM_SDP_DISABLE). The completion
 * poll (0x5555 == 0x20) never succeeds against the address-keyed mock's
 * virgin 0xFF and times out after 2000 iterations. The timeout must not set
 * RESPONSE_CODE_ERROR. */
void test_case6_matching_chip_id_proceeds(void) {
    s_mfr_addr_keyed = 32768 - 64; /* 0x7FC0 */
    s_mfr_hi_keyed = 0x1F;
    s_mfr_lo_keyed = 0x08;
    firestarter_handle_t h = make_identity_handle(0x1F08, 0);
    configure_memory(&h);
    h.firestarter_get_data = mock_get_data_keyed;
    reset_register_cache(0x00, 0x00, 0x00);
    clear_strobes();
    h.firestarter_operation_init(&h);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "matching identity must proceed past SDP-disable, not "
        "time out and overwrite response_code with ERROR");
}

/* The severity of a chip-ID mismatch rides in the id
 * (MSG_WARN_CHIP_ID_MISMATCH or MSG_ERR_CHIP_ID_MISMATCH), not only in the
 * response_code. The response_code legs and the id legs below are
 * complementary, not redundant: LOG_WARN_ID_BYTES
 * (include/logging_id.h:119) and LOG_ERROR_ID_BYTES
 * (include/logging_id.h:110) are the SAME alias of LOG_ID_BYTES, so a
 * transposed id ships the wrong severity on the wire even when
 * response_code still reads correctly -- neither leg can see the other's
 * transposition. */
void test_case7_mismatching_chip_id_with_force_warns(void) {
    s_mfr_addr_keyed = 32768 - 64;
    s_mfr_hi_keyed = 0xDE;
    s_mfr_lo_keyed = 0xAD;
    firestarter_handle_t h = make_identity_handle(0x1F08, FLAG_FORCE);
    configure_memory(&h);
    h.firestarter_get_data = mock_get_data_keyed;
    reset_register_cache(0x00, 0x00, 0x00);
    clear_strobes();
    h.firestarter_operation_init(&h);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_WARNING, h.response_code,
        "mismatching identity + FLAG_FORCE must WARN, not have its "
        "severity destroyed by the unconditional SDP-disable completion wait");

    /* WARN direction, by id: severity rides entirely in the id, so this leg
     * is what a transposed (MSG_WARN_CHIP_ID_MISMATCH, MSG_ERR_CHIP_ID_MISMATCH)
     * swap trips -- the response_code assertion above it structurally cannot
     * see that transposition. */
    std::vector<uint8_t> ids;
    captured_frame_ids(&ids);
    TEST_ASSERT_TRUE_MESSAGE(ids_contains(ids, (uint8_t)MSG_WARN_CHIP_ID_MISMATCH),
        "Case 7 (chip-ID severity fork, WARN direction): MSG_WARN_CHIP_ID_MISMATCH must appear in "
        "the captured frame ids under FLAG_FORCE -- severity rides entirely in the id "
        "(LOG_WARN_ID_BYTES / LOG_ERROR_ID_BYTES are the same alias of LOG_ID_BYTES), so this leg is "
        "what a transposed id would trip");
    TEST_ASSERT_FALSE_MESSAGE(ids_contains(ids, (uint8_t)MSG_ERR_CHIP_ID_MISMATCH),
        "Case 7 (chip-ID severity fork, WARN direction): MSG_ERR_CHIP_ID_MISMATCH must NOT also "
        "appear under FLAG_FORCE -- this pins the fork in both directions, not just the presence half");

    /* ERROR direction, by id (the same re-drive shape as Case 11):
     * without this second drive, the WARN-direction id assertions above
     * could pass for a reason unrelated to the flag (e.g. an id that is
     * always emitted regardless of FLAG_FORCE). Re-driving without the flag
     * is what proves the id is CONDITIONAL on FLAG_FORCE rather than always
     * emitted -- an assertion that only ever sees one direction cannot
     * detect a transposition that swaps both ids at once. */
    captured_frames.clear();
    s_mfr_addr_keyed = 32768 - 64;
    s_mfr_hi_keyed = 0xDE;
    s_mfr_lo_keyed = 0xAD;
    firestarter_handle_t h2 = make_identity_handle(0x1F08, 0); /* FLAG_FORCE absent */
    configure_memory(&h2);
    h2.firestarter_get_data = mock_get_data_keyed;
    reset_register_cache(0x00, 0x00, 0x00);
    clear_strobes();
    h2.firestarter_operation_init(&h2);

    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h2.response_code,
        "Case 7 (chip-ID severity fork, ERROR direction): mismatching identity WITHOUT FLAG_FORCE "
        "must refuse with RESPONSE_CODE_ERROR");
    std::vector<uint8_t> ids2;
    captured_frame_ids(&ids2);
    TEST_ASSERT_TRUE_MESSAGE(ids_contains(ids2, (uint8_t)MSG_ERR_CHIP_ID_MISMATCH),
        "Case 7 (chip-ID severity fork, ERROR direction): MSG_ERR_CHIP_ID_MISMATCH must appear in "
        "the captured frame ids without FLAG_FORCE -- this re-drive is what proves the id is "
        "conditional on the flag rather than always emitted");
    TEST_ASSERT_FALSE_MESSAGE(ids_contains(ids2, (uint8_t)MSG_WARN_CHIP_ID_MISMATCH),
        "Case 7 (chip-ID severity fork, ERROR direction): MSG_WARN_CHIP_ID_MISMATCH must NOT appear "
        "without FLAG_FORCE -- pins the fork in both directions inside this one case");
}

void test_case8_completion_poll_preserves_prior_severity(void) {
    firestarter_handle_t h = make_sdp_handle(SDP_BUS_CONFIGS[0]); /* AT28C256 */
    h.response_code = RESPONSE_CODE_WARNING;
    s_poll_addr_toggles = true; /* the completion poll can never conclude */
    drive_write_init(&h, 0x00);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_WARNING, h.response_code,
        "Case 8: the completion poll is advisory only and must never overwrite "
        "a prior response_code, even when it never settles");
}

void test_case9_skip_flag_suppresses_unlock_stream(void) {
    firestarter_handle_t h = make_sdp_handle(SDP_BUS_CONFIGS[0], FLAG_SKIP_SDP_UNLOCK); /* AT28C256 */
    drive_write_init(&h, 0x00);

    TEST_ASSERT_EQUAL_MESSAGE(0, strobe_overflowed(),
        "Case 9: recorded stream must not overflow");

    TEST_ASSERT_EQUAL_MESSAGE(0, sdp_first_divergence(SDP_FIXED_DIP28_28C256, SDP_FIXED_DIP28_28C256_LEN),
        "Case 9: FLAG_SKIP_SDP_UNLOCK set -- the recorded stream must diverge from the "
        "full unlock stream (SDP_FIXED_DIP28_28C256) starting at index 0");

    for (int i = 0; i < strobe_count(); i++) {
        if (strobe_kind(i) != STROBE_KIND_DATA) {
            continue;
        }
        for (size_t j = 0; j < sizeof(EEPROM_SDP_DISABLE) / sizeof(EEPROM_SDP_DISABLE[0]); j++) {
            char msg[224];
            snprintf(msg, sizeof(msg),
                "Case 9: recorded DATA entry at index %d (value 0x%02X) matches "
                "EEPROM_SDP_DISABLE[%u]'s payload byte 0x%02X -- the unlock sequence must be "
                "TOTALLY ABSENT from the stream when FLAG_SKIP_SDP_UNLOCK is set",
                i, (unsigned)strobe_value(i), (unsigned)j, (unsigned)EEPROM_SDP_DISABLE[j].byte);
            TEST_ASSERT_NOT_EQUAL_MESSAGE(EEPROM_SDP_DISABLE[j].byte, strobe_value(i), msg);
        }
    }

    TEST_ASSERT_EQUAL_MESSAGE(0, strobe_count(),
        "Case 9 (secondary corroboration ONLY -- see the index-0 divergence and the "
        "payload-byte-absence walk above for the load-bearing proof)");
}

void test_case10_flag_absent_emits_full_unlock_stream(void) {
    firestarter_handle_t h = make_sdp_handle(SDP_BUS_CONFIGS[0], 0); /* AT28C256, flag NOT set */
    drive_write_init(&h, 0x00);
    sdp_assert_stream_equals(SDP_FIXED_DIP28_28C256, SDP_FIXED_DIP28_28C256_LEN,
        "Case 10: FLAG_SKIP_SDP_UNLOCK absent -- eeprom28c_write_init's "
        "stream must match the full remap-aware target, from the SAME handle factory Case 9 "
        "used, differing only by the flag bit");
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "Case 10: the completion poll is advisory only and must never report ERROR for a "
        "write-init that emitted the correct sequence");
}

void test_case11_tblc_budget_exceeded_warns(void) {
    /* The budget is 6 writes x AT28C_TBLC_MAX_US (100 us) = 600 us. Both
     * values are private to eeprom_28c.cpp, so the test states the budget as
     * a literal: one microsecond over it. */
    const uint32_t over_budget_elapsed = 601;

    /* eeprom28c_write_init's unlock branch (via eeprom28c_emit_sdp_sequence_timed)
     * calls micros() exactly twice per drive: once immediately before
     * eeprom28c_emit_command_sequence, once immediately after. Script exactly
     * those two ticks so the difference exceeds the budget. */
    sdp_script_micros({0, over_budget_elapsed});
    firestarter_handle_t h = make_sdp_handle(SDP_BUS_CONFIGS[0]); /* flag absent -- unlock runs */
    drive_write_init(&h, 0x00);

    std::vector<uint8_t> ids;
    captured_frame_ids(&ids);

    int done_idx = -1, warn_idx = -1;
    for (size_t i = 0; i < ids.size(); i++) {
        if (ids[i] == (uint8_t)MSG_INFO_SDP_UNLOCK_DONE_US) {
            done_idx = (int)i;
        }
        if (ids[i] == (uint8_t)MSG_WARN_SDP_TBLC_EXCEEDED) {
            warn_idx = (int)i;
        }
    }
    TEST_ASSERT_TRUE_MESSAGE(warn_idx != -1,
        "Case 11: an over-budget elapsed value must make MSG_WARN_SDP_TBLC_EXCEEDED "
        "appear in the captured serial frames -- a runtime check never observed to fire is "
        "indistinguishable from a dead branch");
    TEST_ASSERT_TRUE_MESSAGE(done_idx != -1 && warn_idx > done_idx,
        "Case 11: MSG_WARN_SDP_TBLC_EXCEEDED must appear AFTER MSG_INFO_SDP_UNLOCK_DONE_US "
        "in the captured frame order -- the budget check runs after the after-line");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code,
        "Case 11: the budget WARN must never write handle->response_code -- severity "
        "lives in the message id's band alone");

    sdp_script_micros({0, 0});
    captured_frames.clear();
    firestarter_handle_t h2 = make_sdp_handle(SDP_BUS_CONFIGS[0]);
    drive_write_init(&h2, 0x00);
    std::vector<uint8_t> ids_default;
    captured_frame_ids(&ids_default);
    TEST_ASSERT_FALSE_MESSAGE(ids_contains(ids_default, (uint8_t)MSG_WARN_SDP_TBLC_EXCEEDED),
        "Case 11 (anti-hollow control): with the default elapsed value (0), MSG_WARN_SDP_TBLC_EXCEEDED "
        "must NOT appear -- proves the check is conditional on the measured duration, not a branch "
        "that always fires");
}

void test_case12_flag_absent_emits_exactly_two_report_frames(void) {
    firestarter_handle_t h = make_sdp_handle(SDP_BUS_CONFIGS[0]); /* flag absent, default ticks */
    drive_write_init(&h, 0x00);

    std::vector<uint8_t> ids;
    captured_frame_ids(&ids);
    TEST_ASSERT_EQUAL_MESSAGE(2, (int)ids.size(),
        "Case 12: the flag-absent default path must emit EXACTLY two report frames");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE((uint8_t)MSG_INFO_SDP_UNLOCK, ids.size() > 0 ? ids[0] : (uint8_t)0xFF,
        "Case 12: frame 0 must be MSG_INFO_SDP_UNLOCK");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE((uint8_t)MSG_INFO_SDP_UNLOCK_DONE_US, ids.size() > 1 ? ids[1] : (uint8_t)0xFF,
        "Case 12: frame 1 must be MSG_INFO_SDP_UNLOCK_DONE_US");
    TEST_ASSERT_FALSE_MESSAGE(ids_contains(ids, (uint8_t)MSG_WARN_SDP_UNLOCK_SKIPPED),
        "Case 12: the flag-absent path must never emit MSG_WARN_SDP_UNLOCK_SKIPPED");
    TEST_ASSERT_FALSE_MESSAGE(ids_contains(ids, (uint8_t)MSG_WARN_SDP_TBLC_EXCEEDED),
        "Case 12: the flag-absent default (elapsed 0) path must never emit MSG_WARN_SDP_TBLC_EXCEEDED");

    captured_frames.clear();
    firestarter_handle_t h_skip = make_sdp_handle(SDP_BUS_CONFIGS[0], FLAG_SKIP_SDP_UNLOCK);
    drive_write_init(&h_skip, 0x00);
    std::vector<uint8_t> ids_skip;
    captured_frame_ids(&ids_skip);
    TEST_ASSERT_EQUAL_MESSAGE(1, (int)ids_skip.size(),
        "Case 12 (skip mirror): the skip path must emit EXACTLY one frame");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE((uint8_t)MSG_WARN_SDP_UNLOCK_SKIPPED, ids_skip.size() > 0 ? ids_skip[0] : (uint8_t)0xFF,
        "Case 12 (skip mirror): the one frame must be MSG_WARN_SDP_UNLOCK_SKIPPED");
    TEST_ASSERT_FALSE_MESSAGE(ids_contains(ids_skip, (uint8_t)MSG_INFO_SDP_UNLOCK),
        "Case 12 (skip mirror): the skip path must never emit MSG_INFO_SDP_UNLOCK");
    TEST_ASSERT_FALSE_MESSAGE(ids_contains(ids_skip, (uint8_t)MSG_INFO_SDP_UNLOCK_DONE_US),
        "Case 12 (skip mirror): the skip path must never emit MSG_INFO_SDP_UNLOCK_DONE_US");
}

/* Every one of cases 13-19 below drives the PRODUCTION lock op --
 * h.cmd = CMD_SDP_LOCK, then h.firestarter_operation_main(&h) via
 * drive_lock_op -- never a transcribed table loop. The load-bearing drive
 * order (configure_memory, THEN reset_register_cache, THEN clear_strobes,
 * THEN the op call) lives in drive_lock_op itself, above. */

void test_case20_lock_report_shape_and_response_code(void) {
    firestarter_handle_t h = make_lock_handle(SDP_BUS_CONFIGS[0]); /* AT28C256, ctrl_flags = 0 */
    drive_lock_op(&h, 0x00);

    std::vector<uint8_t> ids;
    captured_frame_ids(&ids);

    int lock_idx = -1, done_idx = -1;
    for (size_t i = 0; i < ids.size(); i++) {
        if (ids[i] == (uint8_t)MSG_INFO_SDP_LOCK) {
            lock_idx = (int)i;
        }
        if (ids[i] == (uint8_t)MSG_INFO_SDP_LOCK_DONE_US) {
            done_idx = (int)i;
        }
    }
    TEST_ASSERT_TRUE_MESSAGE(lock_idx != -1,
        "Case 20: MSG_INFO_SDP_LOCK must appear in the captured frame ids, with FLAG_VERBOSE "
        "NOT set -- the lock report is unconditional");
    TEST_ASSERT_TRUE_MESSAGE(done_idx != -1,
        "Case 20: MSG_INFO_SDP_LOCK_DONE_US must also appear, also with FLAG_VERBOSE NOT set");
    TEST_ASSERT_TRUE_MESSAGE(lock_idx != -1 && done_idx != -1 && lock_idx < done_idx,
        "Case 20: MSG_INFO_SDP_LOCK must appear BEFORE MSG_INFO_SDP_LOCK_DONE_US -- the "
        "ordered positions, not just membership, so the 'starting' line cannot follow the "
        "'emitted' line");

    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code,
        "Case 20: handle->response_code must still be RESPONSE_CODE_OK after the lock op");

    TEST_ASSERT_FALSE_MESSAGE(ids_contains(ids, (uint8_t)MSG_INFO_SDP_UNLOCK),
        "Case 20: the lock path must never emit MSG_INFO_SDP_UNLOCK -- the lock and unlock report "
        "surfaces must not be conflated");
    TEST_ASSERT_FALSE_MESSAGE(ids_contains(ids, (uint8_t)MSG_INFO_SDP_UNLOCK_DONE_US),
        "Case 20: the lock path must never emit MSG_INFO_SDP_UNLOCK_DONE_US");
    TEST_ASSERT_FALSE_MESSAGE(ids_contains(ids, (uint8_t)MSG_WARN_SDP_UNLOCK_SKIPPED),
        "Case 20: the lock path must never emit MSG_WARN_SDP_UNLOCK_SKIPPED -- that id belongs "
        "only to the unlock's skip path");
}

/* Case 21: the budget WARN fires. The same shape as Case 11 (the six-write
 * unlock budget), for the three-write lock. AT28C_TBLC_MAX_US (100) is
 * private to eeprom_28c.cpp, so this test copies it into a named local
 * constant. The budget is three times that value. */
void test_case21_lock_tblc_budget_warn_fires(void) {
    const uint32_t TEST_MIRROR_AT28C_TBLC_MAX_US = 100; /* AT28C_TBLC_MAX_US in eeprom_28c.cpp */
    const uint32_t lock_seq_len = 3;                    /* EEPROM_SDP_ENABLE's length */
    uint32_t lock_budget_us = lock_seq_len * TEST_MIRROR_AT28C_TBLC_MAX_US; /* 300 us */
    uint32_t over_budget_elapsed = lock_budget_us + 1;

    /* eeprom28c_sdp_lock_execute (via eeprom28c_emit_sdp_sequence_timed) calls
     * micros() exactly twice per drive: once immediately before
     * eeprom28c_emit_command_sequence, once immediately after. Script exactly
     * those two ticks so the difference exceeds the budget. */
    sdp_script_micros({0, over_budget_elapsed});
    firestarter_handle_t h = make_lock_handle(SDP_BUS_CONFIGS[0]);
    drive_lock_op(&h, 0x00);

    std::vector<uint8_t> ids;
    captured_frame_ids(&ids);
    TEST_ASSERT_TRUE_MESSAGE(ids_contains(ids, (uint8_t)MSG_WARN_SDP_TBLC_EXCEEDED),
        "Case 21: an over-budget elapsed value must make MSG_WARN_SDP_TBLC_EXCEEDED appear "
        "in the captured frame ids");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code,
        "Case 21: the budget WARN must never write handle->response_code -- "
        "severity lives in the message id's band alone");
}

void test_case22_lock_tblc_budget_warn_does_not_fire_at_normal_elapsed(void) {
    sdp_script_micros({0, 50}); /* comfortably inside the 300 us budget */
    firestarter_handle_t h = make_lock_handle(SDP_BUS_CONFIGS[0]);
    drive_lock_op(&h, 0x00);

    std::vector<uint8_t> ids;
    captured_frame_ids(&ids);
    TEST_ASSERT_FALSE_MESSAGE(ids_contains(ids, (uint8_t)MSG_WARN_SDP_TBLC_EXCEEDED),
        "Case 22 (control): with a normal (in-budget) elapsed value, "
        "MSG_WARN_SDP_TBLC_EXCEEDED must NOT appear");
    TEST_ASSERT_TRUE_MESSAGE(ids_contains(ids, (uint8_t)MSG_INFO_SDP_LOCK),
        "Case 22: MSG_INFO_SDP_LOCK must still be present -- proves frames WERE captured, so the "
        "WARN's absence is meaningful rather than vacuous");
    TEST_ASSERT_TRUE_MESSAGE(ids_contains(ids, (uint8_t)MSG_INFO_SDP_LOCK_DONE_US),
        "Case 22: MSG_INFO_SDP_LOCK_DONE_US must also be present, for the same reason");
}

/* Case 24: a handle whose firestarter_operation_main is NULL (no dispatch
 * involved -- this proves the REFUSAL itself, not any one handler's
 * omission), driven through the REAL op_execute_stateful_operation, exactly
 * as every eprom_* entry point does
 * (`return op_execute_stateful_operation(callback, handle)`). Passing NULL
 * for the callback parameter is safe: the NULL-main guard at
 * operation_utils.cpp:63 short-circuits before the callback is ever
 * touched. */
void test_case24_null_main_refusal_emits_not_supported_and_error_response(void) {
    firestarter_handle_t h = {};
    h.protocol = 0x0D;
    h.cmd = CMD_ERASE; /* any command -- the refusal cares only about main */
    h.response_code = RESPONSE_CODE_OK;
    h.firestarter_operation_main = NULL;
    h.firestarter_operation_init = NULL;
    h.firestarter_operation_end = NULL;

    bool finished = op_execute_stateful_operation(NULL, &h);

    TEST_ASSERT_TRUE_MESSAGE(finished,
        "Case 24: op_execute_stateful_operation must return true on a NULL main -- "
        "the engine reports finished directly and the eprom_* wrappers forward that "
        "result without inverting it");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "Case 24: the NULL-main fall-through must set RESPONSE_CODE_ERROR, "
        "not a silent RESPONSE_CODE_OK");

    std::vector<uint8_t> ids;
    captured_frame_ids(&ids);
    TEST_ASSERT_TRUE_MESSAGE(ids_contains(ids, (uint8_t)MSG_ERR_NOT_SUPPORTED),
        "Case 24: MSG_ERR_NOT_SUPPORTED must appear in the captured frame ids -- the "
        "generic refusal uses the same id as eprom_erase's FLAG_CAN_ERASE refusal");
}

/* Case 25 helper: a continuous virtual "OK" byte stream that feeds
 * op_wait_for_ack's internal ACK poll (op_get_message ->
 * rurp_communication_available/peak/read, which route through the REAL
 * src/boards/rurp_serial_utils.cpp -> Serial). It is necessary because
 * this suite's setUp() mocks millis() to a constant 0 and delay() to a
 * no-op (both required elsewhere in this file, e.g. Case 8's completion
 * poll) -- so an op_wait_for_ack() call that is NOT fed an immediate ACK
 * busy-loops forever rather than timing out, because `millis() < timeout`
 * can never become false. Feeding 'O','K' resolves every ACK wait on its
 * very first poll, so that busy-loop is never entered. */
static size_t s_case25_ack_pos;
static int case25_serial_available() { return 2; }
static int case25_serial_peek() {
    static const uint8_t pattern[2] = {'O', 'K'};
    return (int)pattern[s_case25_ack_pos % 2];
}
static int case25_serial_read() {
    static const uint8_t pattern[2] = {'O', 'K'};
    int b = (int)pattern[s_case25_ack_pos % 2];
    s_case25_ack_pos++;
    return b;
}

/*
 * With main non-NULL, op_execute_stateful_operation enters the REAL
 * INIT/MAIN/END housekeeping state machine (operation_utils.cpp), which gates
 * every phase transition behind op_wait_for_ack(). Completion needs FOUR
 * calls to
 * op_execute_simple_operation (INIT-start ack, MAIN-start ack + the actual
 * erase run, END-start ack, and the final ack that flips
 * is_all_operations_done()'s message check), each consuming one ACK. The
 * loop below drives exactly that, bounded well above the deterministic
 * count so a shape change fails loudly rather than hanging. */
void test_case25_cmd_erase_on_0x0d_dispatches_and_succeeds_erase03(void) {
    firestarter_handle_t h = make_erase_handle(SDP_BUS_CONFIGS[0]); /* protocol 0x0D, ctrl_flags 0 */
    configure_memory(&h);
    TEST_ASSERT_NOT_NULL_MESSAGE(h.firestarter_operation_main,
        "Case 25 precondition: configure_eeprom28c has a case CMD_ERASE: arm "
        "assigning eeprom28c_erase_execute, so main must be non-NULL on 0x0D");
    h.firestarter_get_data = mock_get_data_keyed;
    reset_register_cache(0x00, 0x00, 0x00);
    clear_strobes();

    s_case25_ack_pos = 0;
    When(Method(ArduinoFake(Serial), available)).AlwaysDo(case25_serial_available);
    When(Method(ArduinoFake(Serial), peek)).AlwaysDo(case25_serial_peek);
    When(Method(ArduinoFake(Serial), read)).AlwaysDo(case25_serial_read);

    bool finished = false;
    int calls = 0;
    const int MAX_CALLS = 10; /* deterministic trace needs exactly 4; generous margin, not an escape hatch */
    while (!finished && calls < MAX_CALLS) {
        finished = op_execute_simple_operation(&h);
        calls++;
    }

    TEST_ASSERT_TRUE_MESSAGE(finished,
        "Case 25: op_execute_simple_operation must reach completion (true) within MAX_CALLS "
        "iterations of the real ACK-gated INIT/MAIN/END state machine");
    TEST_ASSERT_EQUAL_MESSAGE(4, calls,
        "Case 25: completion must take exactly four engine calls -- the INIT-start "
        "ack, the MAIN-start ack plus the erase run, the END-start ack, and the final ack that "
        "flips the all-operations-done message check");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code,
        "Case 25: CMD_ERASE on 0x0D must report RESPONSE_CODE_OK -- the dispatch arm routes to "
        "a real operation, not to the generic op-layer refusal");

    std::vector<uint8_t> ids;
    captured_frame_ids(&ids);
    TEST_ASSERT_FALSE_MESSAGE(ids_contains(ids, (uint8_t)MSG_ERR_NOT_SUPPORTED),
        "Case 25: MSG_ERR_NOT_SUPPORTED must NOT appear in the captured frame ids for a "
        "CMD_ERASE attempt on protocol 0x0D");
}

/* ─────────────────────────────────────────────────────────────────────────
 * These cases drive PRODUCTION eeprom28c_write_execute directly via
 * h.firestarter_operation_main(&h) after configure_memory (CMD_WRITE's main
 * on 0x0D), never a hand-rolled copy of the loop.
 * ───────────────────────────────────────────────────────────────────────── */

/* Handle factory for driving eeprom28c_write_execute. Mirrors
 * test_val_eeprom28c.cpp's make_write_handle shape (same suite family,
 * separate TU, no shared linkage -- that file's helper is static). Every
 * data_buffer byte is (0x10 + k) mod 0x40, so every byte value stays under
 * 0x80 (DQ7 clear) -- this is what makes mock_get_data_page_load_always_wrong's
 * fixed 0xFF (DQ7 set) reliably mismatch every intended byte, below. */
static firestarter_handle_t make_page_load_handle(uint32_t address, uint32_t data_size) {
    firestarter_handle_t h = {};
    h.protocol = 0x0D;
    h.cmd = CMD_WRITE;
    h.response_code = RESPONSE_CODE_OK;
    h.chip_id = 0;
    h.mem_size = SDP_BUS_CONFIGS[0].mem_size;
    h.bus_config = SDP_BUS_CONFIGS[0].bus_config;
    h.ctrl_flags = 0;
    h.address = address;
    h.data_size = data_size;
    for (uint32_t k = 0; k < data_size; k++) {
        h.data_buffer[k] = (char)(0x10 + (k % 0x40));
    }
    return h;
}

/* Always-succeeds mock: returns exactly the byte the write intended for that
 * address (derived from h->address and h->data_buffer), so both
 * eeprom28c_wait_for_page_write's DQ7-complement poll and
 * eeprom28c_verify_page_readback's whole-byte compare see the expected value
 * on the FIRST read at every flush window -- the driven write completes
 * normally, all the way to the loop's normal exit. */
static uint8_t mock_get_data_page_load_ok(firestarter_handle_t* h, uint32_t address) {
    uint32_t k = address - h->address;
    return (uint8_t)h->data_buffer[k];
}

static uint8_t mock_get_data_page_load_always_wrong(firestarter_handle_t*, uint32_t) {
    return 0xFF;
}

/* Cases 26-29 test MSG_INFO_PAGE_LOAD_WORST_US, which only a DEV_TOOLS build
 * sends. [env:native_nodevtools] runs the stable counterpart below. */
#if DEV_TOOLS
/* Case 26 -- the report line fires on a completing write, with the correct
 * worst value. Two pages (data_size 72, AT28C_PAGE_SIZE_FALLBACK 64: one flush at the
 * page-64 boundary, one at the last byte), so the flush path runs more than
 * once. The scripted tick queue is NON-MONOTONIC with its
 * largest gap at byte index 40 -- neither the first byte (0) nor the last
 * (71) -- so this case proves the tracker keeps a RUNNING MAXIMUM rather
 * than reporting the first or the last interval. Every micros() read the
 * driven path makes is scripted (1 seed + 72 in-loop = 73 entries): an
 * under-scripted case would silently measure the documented TAIL value for
 * every read past the script's end, which reads as "a real measurement" but
 * is actually just the tail repeated. */
void test_case26_write_execute_reports_worst_interval_on_completing_write(void) {
    const size_t   data_size = 72; /* > AT28C_PAGE_SIZE_FALLBACK (64): two flush windows */
    const size_t   spike_after_byte = 40; /* the (spike_after_byte+1)-th byte's load -- mid-write */
    const uint32_t spike_us = 77;

    std::vector<uint32_t> ticks;
    ticks.reserve(data_size + 1);
    uint32_t running = 0;
    ticks.push_back(running); /* seed, read immediately before the loop */
    for (size_t i = 0; i < data_size; i++) {
        running += (i == spike_after_byte) ? spike_us : 1;
        ticks.push_back(running); /* one entry per firestarter_set_data call */
    }
    sdp_script_micros(ticks);

    firestarter_handle_t h = make_page_load_handle(0, (uint32_t)data_size);
    configure_memory(&h);
    h.firestarter_get_data = mock_get_data_page_load_ok;
    reset_register_cache(0x00, 0x00, 0x00);
    clear_strobes();
    h.firestarter_operation_main(&h);

    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "Case 26: a clean two-page write with every read matching its intended byte must not "
        "report ERROR");

    std::vector<uint8_t> ids;
    captured_frame_ids(&ids);
    TEST_ASSERT_TRUE_MESSAGE(ids_contains(ids, (uint8_t)MSG_INFO_PAGE_LOAD_WORST_US),
        "Case 26: MSG_INFO_PAGE_LOAD_WORST_US must appear in the captured frame ids after a "
        "completing write");

    uint32_t decoded = 0;
    bool found = sdp_decode_u32_param_for_id((uint8_t)MSG_INFO_PAGE_LOAD_WORST_US, &decoded);
    TEST_ASSERT_TRUE_MESSAGE(found, "Case 26: MSG_INFO_PAGE_LOAD_WORST_US frame must be decodable");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(spike_us, decoded,
        "Case 26: the DECODED worst-interval parameter must equal the "
        "scripted maximum (77 us, at byte index 40 -- neither the first nor the last byte) -- "
        "membership alone would pass a tracker that reported zero or the first/last interval "
        "instead of the running maximum");
}

void test_case27_write_execute_reports_worst_interval_on_aborting_write(void) {
    const size_t   loaded_before_abort = 64; /* AT28C_PAGE_SIZE_FALLBACK -- the first page, in full */
    const size_t   spike_after_byte = 30;    /* mid-first-page, not first/last of the loaded range */
    const uint32_t spike_us = 55;
    const uint32_t never_reached_tail = 999999999u;

    std::vector<uint32_t> ticks;
    ticks.reserve(loaded_before_abort + 1);
    uint32_t running = 0;
    ticks.push_back(running);
    for (size_t i = 0; i < loaded_before_abort; i++) {
        running += (i == spike_after_byte) ? spike_us : 1;
        ticks.push_back(running);
    }
    sdp_script_micros(ticks, never_reached_tail);

    firestarter_handle_t h = make_page_load_handle(0, 72); /* two pages -- second must never be reached */
    configure_memory(&h);
    h.firestarter_get_data = mock_get_data_page_load_always_wrong;
    reset_register_cache(0x00, 0x00, 0x00);
    clear_strobes();
    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "Case 27: the first page's write poll must fail against the always-wrong mock, aborting "
        "the write");

    std::vector<uint8_t> ids;
    captured_frame_ids(&ids);
    TEST_ASSERT_TRUE_MESSAGE(ids_contains(ids, (uint8_t)MSG_INFO_PAGE_LOAD_WORST_US),
        "Case 27: MSG_INFO_PAGE_LOAD_WORST_US must still appear even though "
        "the write aborted on its first page -- the write has a single exit");
    TEST_ASSERT_TRUE_MESSAGE(ids_contains(ids, (uint8_t)MSG_ERR_EEPROM_TIMEOUT),
        "Case 27: the page-write failure's own error id (MSG_ERR_EEPROM_TIMEOUT) must also appear");

    uint32_t decoded = 0;
    bool found = sdp_decode_u32_param_for_id((uint8_t)MSG_INFO_PAGE_LOAD_WORST_US, &decoded);
    TEST_ASSERT_TRUE_MESSAGE(found, "Case 27: MSG_INFO_PAGE_LOAD_WORST_US frame must be decodable");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(spike_us, decoded,
        "Case 27: the reported worst value must correspond to the 64 bytes actually loaded before "
        "the abort (scripted max 55 us) -- never the installed 999999999 tail, which the loop must "
        "never reach because it aborts first");
}

void test_case28_write_execute_no_tblc_budget_warn(void) {
    const uint32_t over_budget_interval_us = 1000; /* >> AT28C_TBLC_MAX_US (100) */
    sdp_script_micros({0, over_budget_interval_us});

    firestarter_handle_t h = make_page_load_handle(0, 1); /* single byte -- one flush at last_byte */
    configure_memory(&h);
    h.firestarter_get_data = mock_get_data_page_load_ok;
    reset_register_cache(0x00, 0x00, 0x00);
    clear_strobes();
    h.firestarter_operation_main(&h);

    std::vector<uint8_t> ids;
    captured_frame_ids(&ids);
    TEST_ASSERT_FALSE_MESSAGE(ids_contains(ids, (uint8_t)MSG_WARN_SDP_TBLC_EXCEEDED),
        "Case 28: MSG_WARN_SDP_TBLC_EXCEEDED must NOT appear on the "
        "page-load path, even at a scripted interval (1000 us) far above AT28C_TBLC_MAX_US (100) "
        "-- the page-load path has no runtime budget compare");
    TEST_ASSERT_TRUE_MESSAGE(ids_contains(ids, (uint8_t)MSG_INFO_PAGE_LOAD_WORST_US),
        "Case 28: MSG_INFO_PAGE_LOAD_WORST_US must still be present -- proves frames WERE captured, "
        "so the WARN's absence is meaningful rather than vacuous");
}

/* Case 29 -- response_code is untouched by the report line. The same
 * invariant as test_case8_completion_poll_preserves_prior_severity: a prior
 * severity must survive a completing write's report
 * line exactly as it survives the completion poll. */
void test_case29_write_execute_report_preserves_response_code(void) {
    firestarter_handle_t h = make_page_load_handle(0, 4); /* single flush window, well inside one page */
    h.response_code = RESPONSE_CODE_WARNING;
    configure_memory(&h);
    h.firestarter_get_data = mock_get_data_page_load_ok;
    reset_register_cache(0x00, 0x00, 0x00);
    clear_strobes();
    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_WARNING, h.response_code,
        "Case 29: the page-load worst-interval report must never overwrite a prior response_code, "
        "even on a cleanly completing write");

    std::vector<uint8_t> ids;
    captured_frame_ids(&ids);
    TEST_ASSERT_TRUE_MESSAGE(ids_contains(ids, (uint8_t)MSG_INFO_PAGE_LOAD_WORST_US),
        "Case 29: MSG_INFO_PAGE_LOAD_WORST_US must still be present -- proves the report ran, so "
        "the response_code check above is meaningful rather than vacuous");
}

#else
/* Stable build: eeprom28c_write_execute writes and verifies the same pages,
 * and sends no page-load report. */
void test_case26_stable_write_execute_sends_no_page_load_report(void) {
    firestarter_handle_t h = make_page_load_handle(0, 72); /* two flush windows */
    configure_memory(&h);
    h.firestarter_get_data = mock_get_data_page_load_ok;
    reset_register_cache(0x00, 0x00, 0x00);
    clear_strobes();
    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    TEST_ASSERT_GREATER_THAN_MESSAGE(0, strobe_count(), "Case 26 (stable): the write must drive the bus");
    std::vector<uint8_t> ids;
    captured_frame_ids(&ids);
    TEST_ASSERT_FALSE_MESSAGE(ids_contains(ids, (uint8_t)MSG_INFO_PAGE_LOAD_WORST_US),
        "Case 26 (stable): a stable build must not send MSG_INFO_PAGE_LOAD_WORST_US");
}
#endif

void test_case30_write_init_no_blank_check_with_flag_clear_erase01(void) {
    firestarter_handle_t h = make_sdp_handle_blank_check_enabled(SDP_BUS_CONFIGS[0]); /* AT28C256 */
    drive_write_init(&h, 0x00);

    TEST_ASSERT_FALSE_MESSAGE(is_operation_in_progress(&h),
        "Case 30: is_operation_in_progress must be FALSE after exactly one "
        "eeprom28c_write_init call -- write-init assigns no operation-end and runs no "
        "blank check");
    sdp_assert_stream_equals(SDP_FIXED_DIP28_28C256, SDP_FIXED_DIP28_28C256_LEN,
        "Case 30: with control flag 0x08 clear, the "
        "AT28C256/DIP28_28C256 stream must be byte-identical to the golden -- "
        "write-init runs no pre-write blank check");
}

/* ─────────────────────────────────────────────────────────────────────────
 * main
 * ───────────────────────────────────────────────────────────────────────── */

int main(int argc, char** argv) {
    (void)argc; (void)argv;
    UNITY_BEGIN();

    RUN_TEST(test_case6_matching_chip_id_proceeds);
    RUN_TEST(test_case7_mismatching_chip_id_with_force_warns);
    RUN_TEST(test_case8_completion_poll_preserves_prior_severity);
    RUN_TEST(test_case9_skip_flag_suppresses_unlock_stream);
    RUN_TEST(test_case10_flag_absent_emits_full_unlock_stream);
    RUN_TEST(test_case11_tblc_budget_exceeded_warns);
    RUN_TEST(test_case12_flag_absent_emits_exactly_two_report_frames);
    RUN_TEST(test_case20_lock_report_shape_and_response_code);
    RUN_TEST(test_case21_lock_tblc_budget_warn_fires);
    RUN_TEST(test_case22_lock_tblc_budget_warn_does_not_fire_at_normal_elapsed);
    RUN_TEST(test_case24_null_main_refusal_emits_not_supported_and_error_response);
    RUN_TEST(test_case25_cmd_erase_on_0x0d_dispatches_and_succeeds_erase03);
#if DEV_TOOLS
    RUN_TEST(test_case26_write_execute_reports_worst_interval_on_completing_write);
    RUN_TEST(test_case27_write_execute_reports_worst_interval_on_aborting_write);
    RUN_TEST(test_case28_write_execute_no_tblc_budget_warn);
    RUN_TEST(test_case29_write_execute_report_preserves_response_code);
#else
    RUN_TEST(test_case26_stable_write_execute_sends_no_page_load_report);
#endif
    RUN_TEST(test_case30_write_init_no_blank_check_with_flag_clear_erase01);

    return UNITY_END();
}
