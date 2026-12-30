/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 */

#ifndef __SDP_EXPECTED_H__
#define __SDP_EXPECTED_H__

#include <stdint.h>
#include <unity.h>
#include "firestarter.h"  /* LEAST_SIGNIFICANT_BYTE / MOST_SIGNIFICANT_BYTE / OUTPUT_ENABLE / CHIP_ENABLE (via rurp_shield.h) */

/* Recorder accessors. host_stubs.cpp compiles them when it defines
 * HOST_STUBS_REAL_REGISTER_UTILS. */
extern "C" void    clear_strobes();
extern "C" int     strobe_count();
extern "C" int     strobe_overflowed();
extern "C" uint8_t strobe_kind(int i);
extern "C" uint8_t strobe_pin(int i);
extern "C" uint8_t strobe_value(int i);

/* Matches host_stubs_common.inc's strobe_entry_t exactly (kind/pin/value),
 * given its own name here since the recorder's own struct is TU-local
 * (defined inside the host_stubs.cpp .inc-include, not exported). */
typedef struct {
    uint8_t kind;
    uint8_t pin;
    uint8_t value;
} sdp_strobe_t;

/* The values of host_stubs_common.inc's `enum { STROBE_KIND_DATA = 1, STROBE_KIND_PIN = 2 };`
 * (that enum is TU-local to host_stubs.cpp, not exported). */
#define STROBE_KIND_DATA 1
#define STROBE_KIND_PIN  2

static int sdp_first_divergence(const sdp_strobe_t* expected, int expected_len) {
    int recorded_len = strobe_count();
    int n = (recorded_len < expected_len) ? recorded_len : expected_len;
    for (int i = 0; i < n; i++) {
        if (strobe_kind(i) != expected[i].kind ||
            strobe_pin(i)  != expected[i].pin  ||
            strobe_value(i) != expected[i].value) {
            return i;
        }
    }
    if (recorded_len != expected_len) {
        return n; /* length mismatch, no earlier element difference: diverge at the shorter length */
    }
    return -1;
}

static void sdp_assert_stream_equals(const sdp_strobe_t* expected, int expected_len, const char* ctx) {
    TEST_ASSERT_EQUAL_MESSAGE(0, strobe_overflowed(), ctx);
    TEST_ASSERT_EQUAL_MESSAGE(expected_len, strobe_count(), ctx);

    int div = sdp_first_divergence(expected, expected_len);
    if (div != -1) {
        char msg[320];
        int rec_len = strobe_count();
        if (div < rec_len && div < expected_len) {
            snprintf(msg, sizeof(msg),
                "%s: diverges at index %d -- expected {kind=%u pin=%u value=0x%02X}, recorded {kind=%u pin=%u value=0x%02X}",
                ctx, div,
                (unsigned)expected[div].kind, (unsigned)expected[div].pin, (unsigned)expected[div].value,
                (unsigned)strobe_kind(div), (unsigned)strobe_pin(div), (unsigned)strobe_value(div));
        } else {
            snprintf(msg, sizeof(msg),
                "%s: diverges at index %d (length mismatch -- expected_len=%d recorded_len=%d)",
                ctx, div, expected_len, rec_len);
        }
        TEST_FAIL_MESSAGE(msg);
    }
}

/* Snapshot the LIVE recorded stream into caller-provided storage (used when a
 * test must drive a SECOND table and compare its stream against the FIRST
 * one, since clear_strobes() wipes the recorder between drives). Returns the
 * number of entries copied (capped at max_len). */
static int sdp_snapshot(sdp_strobe_t* out, int max_len) {
    int n = strobe_count();
    if (n > max_len) n = max_len;
    for (int i = 0; i < n; i++) {
        out[i].kind = strobe_kind(i);
        out[i].pin = strobe_pin(i);
        out[i].value = strobe_value(i);
    }
    return n;
}

/* ─── memory_set_data streams ───────────────────────────────────────────────
 * For every pinout, memory_set_data calls rurp_chip_input() (OUTPUT_ENABLE->1)
 * BEFORE the address write, while fu_flash_flip_data calls it AFTER. The
 * per-write shape here is OE->1, DATA(lsb), LSB^, LSBv, DATA(msb), MSB^, MSBv,
 * DATA(payload), CE->0, CE->1. The flip-path shape is DATA(lsb) LSB^ LSBv
 * DATA(msb) MSB^ MSBv DATA(payload) OE->1 CE->0 CE->1. Both are 10 entries per
 * un-elided write and 4 for the elided one, so the lengths are equal (54=54).
 * Only this order and the MSB values (except DIP32) tell the two streams
 * apart. A CONTROL_REGISTER write is
 * never observed here either: with a zero-seeded cache the top-address bits
 * this handle computes are always zero for these five rows, so the CONTROL
 * write is cache-elided the same way LSB/MSB elide on a repeated address.
 */
static const sdp_strobe_t SDP_FIXED_DIP28_28C256[] = {
    /* write #1  remap(0x5555)=0x9555  (LSB,MSB)=(0x55,0x95)  payload 0xAA */
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x95}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0xAA}, {2, 0x20, 0}, {2, 0x20, 1},
    /* write #2  remap(0x2AAA)=0x2AAA  (LSB,MSB)=(0xAA,0x2A)  payload 0x55 */
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x2A}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 0x20, 0}, {2, 0x20, 1},
    /* write #3  remap(0x5555)=0x9555  (LSB,MSB)=(0x55,0x95)  payload 0x80 */
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x95}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x80}, {2, 0x20, 0}, {2, 0x20, 1},
    /* write #4  remap(0x5555)=0x9555 -- ELIDED: same address as write #3 */
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 0x20, 0}, {2, 0x20, 1},
    /* write #5  remap(0x2AAA)=0x2AAA  (LSB,MSB)=(0xAA,0x2A)  payload 0x55 */
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x2A}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 0x20, 0}, {2, 0x20, 1},
    /* write #6  remap(0x5555)=0x9555  (LSB,MSB)=(0x55,0x95)  payload 0x20 */
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x95}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x20}, {2, 0x20, 0}, {2, 0x20, 1},
};
#define SDP_FIXED_DIP28_28C256_LEN (int)(sizeof(SDP_FIXED_DIP28_28C256) / sizeof(SDP_FIXED_DIP28_28C256[0]))

#endif /* __SDP_EXPECTED_H__ */
