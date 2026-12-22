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

/* ─── Flip-path stream ──────────────────────────────────────────────────────
 * flash_execute_command(EEPROM_SDP_DISABLE) / FLASH_DISABLE_WRITE_PROTECTION
 * driven directly through flash_util_byte_flipping. Each command cycle takes
 * the full address path (bus remap + mem_util_set_address), so 0x5555 latches
 * as remap(0x5555)=0x9555 on DIP28_28C256: A14 moves to bus line 15 and line
 * 14 (the WE line) stays low. The strobe order is the flip's own: address
 * latches, payload, then OE->1, CE->0, CE->1.
 *
 * Write #4 (address 0x5555, payload 0xAA) emits no address latch (index 30),
 * because the cached LSB/MSB already hold 0x55/0x95 from write #3 and
 * rurp_write_to_register returns early. The shield does not see a latch
 * there. The CONTROL write is elided the same way: with a zero-seeded cache the top-address bits
 * of every write here are zero.
 */
static const sdp_strobe_t SDP_SHIPPED_DIP28_28C256[] = {
    /* write #1  addr 0x5555 -> 0x9555  payload 0xAA */
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x95}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0xAA}, {2, 4, 1}, {2, 0x20, 0}, {2, 0x20, 1},
    /* write #2  addr 0x2AAA  payload 0x55 */
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x2A}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 4, 1}, {2, 0x20, 0}, {2, 0x20, 1},
    /* write #3  addr 0x5555 -> 0x9555  payload 0x80 */
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x95}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x80}, {2, 4, 1}, {2, 0x20, 0}, {2, 0x20, 1},
    /* write #4  addr 0x5555 -> 0x9555  payload 0xAA -- ELIDED: LSB/MSB cache hit, no address latch at all */
    {1, 0, 0xAA}, {2, 4, 1}, {2, 0x20, 0}, {2, 0x20, 1},
    /* write #5  addr 0x2AAA  payload 0x55 */
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x2A}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 4, 1}, {2, 0x20, 0}, {2, 0x20, 1},
    /* write #6  addr 0x5555 -> 0x9555  payload 0x20 (SDP-disable terminal byte) */
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x95}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x20}, {2, 4, 1}, {2, 0x20, 0}, {2, 0x20, 1},
};
#define SDP_SHIPPED_DIP28_28C256_LEN (int)(sizeof(SDP_SHIPPED_DIP28_28C256) / sizeof(SDP_SHIPPED_DIP28_28C256[0]))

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

static const sdp_strobe_t SDP_FIXED_DIP28_28C64[] = {
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x15}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0xAA}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x0A}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x15}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x80}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x0A}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x15}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x20}, {2, 0x20, 0}, {2, 0x20, 1},
};
#define SDP_FIXED_DIP28_28C64_LEN (int)(sizeof(SDP_FIXED_DIP28_28C64) / sizeof(SDP_FIXED_DIP28_28C64[0]))

/* DIP24_2816 holds bus line 13 high (static_high_mask 0x2000): on a Rev 2.x shield socket
 * pin 28 has +5 V only while line 13 is high. Line 13 is bit 5 of the high address latch,
 * so each high-latch byte below carries 0x20. */
static const sdp_strobe_t SDP_FIXED_DIP24_2816[] = {
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x25}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0xAA}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x22}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x25}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x80}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x22}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x25}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x20}, {2, 0x20, 0}, {2, 0x20, 1},
};
#define SDP_FIXED_DIP24_2816_LEN (int)(sizeof(SDP_FIXED_DIP24_2816) / sizeof(SDP_FIXED_DIP24_2816[0]))

static const sdp_strobe_t SDP_FIXED_DIP32_28C512_EEPROM[] = {
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x55}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0xAA}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x2A}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x55}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x80}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x2A}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x55}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x20}, {2, 0x20, 0}, {2, 0x20, 1},
};
#define SDP_FIXED_DIP32_28C512_EEPROM_LEN (int)(sizeof(SDP_FIXED_DIP32_28C512_EEPROM) / sizeof(SDP_FIXED_DIP32_28C512_EEPROM[0]))

static const sdp_strobe_t SDP_FIXED_LOCK_DIP28_28C256[] = {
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
    /* write #3  remap(0x5555)=0x9555  (LSB,MSB)=(0x55,0x95)  payload 0xA0 -- SDP-ENABLE terminal byte, index 27 */
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x95}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0xA0}, {2, 0x20, 0}, {2, 0x20, 1},
};
#define SDP_FIXED_LOCK_DIP28_28C256_LEN (int)(sizeof(SDP_FIXED_LOCK_DIP28_28C256) / sizeof(SDP_FIXED_LOCK_DIP28_28C256[0]))

static const sdp_strobe_t SDP_FIXED_LOCK_DIP28_28C64[] = {
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x15}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0xAA}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x0A}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x15}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0xA0}, {2, 0x20, 0}, {2, 0x20, 1},
};
#define SDP_FIXED_LOCK_DIP28_28C64_LEN (int)(sizeof(SDP_FIXED_LOCK_DIP28_28C64) / sizeof(SDP_FIXED_LOCK_DIP28_28C64[0]))

/* DIP24_2816 holds bus line 13 high (static_high_mask 0x2000): on a Rev 2.x shield socket
 * pin 28 has +5 V only while line 13 is high. Line 13 is bit 5 of the high address latch,
 * so each high-latch byte below carries 0x20. */
static const sdp_strobe_t SDP_FIXED_LOCK_DIP24_2816[] = {
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x25}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0xAA}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x22}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 0x20, 0}, {2, 0x20, 1},
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x25}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0xA0}, {2, 0x20, 0}, {2, 0x20, 1},
};
#define SDP_FIXED_LOCK_DIP24_2816_LEN (int)(sizeof(SDP_FIXED_LOCK_DIP24_2816) / sizeof(SDP_FIXED_LOCK_DIP24_2816[0]))

/* DIP32_28C512_EEPROM: recorded under a stale upper-address CONTROL seed
 * (CTRL_ADDRESS_LINE_17 | CTRL_ADDRESS_LINE_18, the seed of cases 4/5 for the
 * unlock table), not the zero seed of the other three lock goldens (and of
 * SDP_FIXED_DIP32_28C512_EEPROM above). Under a zero seed,
 * mem_util_remap_address_bus returns 0x5555 unchanged for this pinout, so a
 * zero-seeded lock trace shows little beyond the OE-edge order. Under the
 * stale seed, write #1 (the first address change) emits one more
 * CONTROL_REGISTER write (DATA 0x00, pin 0x08 strobe) that clears the stale
 * bits: total length 33 (30 + 3), with the extra triple between the MSB latch
 * and the payload write on write #1 only. Writes #2/#3 need no further
 * CONTROL write. A caller must drive the production op under the same seed
 * (Case 16, test_eeprom28c_sdp.cpp). */
static const sdp_strobe_t SDP_FIXED_LOCK_DIP32_28C512_EEPROM[] = {
    /* write #1  remap(0x5555)=0x5555 (identity)  (LSB,MSB)=(0x55,0x55)  payload 0xAA --
     * PLUS the stale-bit-clearing CONTROL_REGISTER write (DATA 0x00, pin 0x08) */
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x55}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x00}, {2, 8, 1}, {2, 8, 0},
    {1, 0, 0xAA}, {2, 0x20, 0}, {2, 0x20, 1},
    /* write #2  remap(0x2AAA)=0x2AAA  (LSB,MSB)=(0xAA,0x2A)  payload 0x55 -- no further CONTROL write needed */
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x2A}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 0x20, 0}, {2, 0x20, 1},
    /* write #3  remap(0x5555)=0x5555  (LSB,MSB)=(0x55,0x55)  payload 0xA0 -- no further CONTROL write needed */
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x55}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0xA0}, {2, 0x20, 0}, {2, 0x20, 1},
};
#define SDP_FIXED_LOCK_DIP32_28C512_EEPROM_LEN (int)(sizeof(SDP_FIXED_LOCK_DIP32_28C512_EEPROM) / sizeof(SDP_FIXED_LOCK_DIP32_28C512_EEPROM[0]))

/* The 0x0D chip erase on DIP28_28C256 (eeprom28c_erase_execute): the
 * SDP-disable sequence, then the JEDEC / Atmel "Software Chip Erase"
 * six-write sequence 5555<-AA, 2AAA<-55, 5555<-80, 5555<-AA, 2AAA<-55,
 * 5555<-10. Recorded with a zero CONTROL seed and a get_data mock, so the
 * completion poll between the two sequences adds no strobe. */
static const sdp_strobe_t SDP_FIXED_ERASE_DIP28_28C256[] = {
    /* unlock write #1  remap(0x5555)=0x9555  payload 0xAA */
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x95}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0xAA}, {2, 0x20, 0}, {2, 0x20, 1},
    /* unlock write #2  0x2AAA  payload 0x55 */
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x2A}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 0x20, 0}, {2, 0x20, 1},
    /* unlock write #3  remap(0x5555)=0x9555  payload 0x80 */
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x95}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x80}, {2, 0x20, 0}, {2, 0x20, 1},
    /* unlock write #4  0x5555 -- ELIDED: same address as write #3  payload 0xAA */
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 0x20, 0}, {2, 0x20, 1},
    /* unlock write #5  0x2AAA  payload 0x55 */
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x2A}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 0x20, 0}, {2, 0x20, 1},
    /* unlock write #6  remap(0x5555)=0x9555  payload 0x20 */
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x95}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x20}, {2, 0x20, 0}, {2, 0x20, 1},
    /* erase write #1  0x5555 -- ELIDED: same address as unlock write #6  payload 0xAA */
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 0x20, 0}, {2, 0x20, 1},
    /* erase write #2  0x2AAA  payload 0x55 */
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x2A}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 0x20, 0}, {2, 0x20, 1},
    /* erase write #3  remap(0x5555)=0x9555  payload 0x80 */
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x95}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x80}, {2, 0x20, 0}, {2, 0x20, 1},
    /* erase write #4  0x5555 -- ELIDED: same address as erase write #3  payload 0xAA */
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 0x20, 0}, {2, 0x20, 1},
    /* erase write #5  0x2AAA  payload 0x55 */
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x2A}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 0x20, 0}, {2, 0x20, 1},
    /* erase write #6  remap(0x5555)=0x9555  payload 0x10 (chip-erase terminal byte) */
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x95}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x10}, {2, 0x20, 0}, {2, 0x20, 1},
};
#define SDP_FIXED_ERASE_DIP28_28C256_LEN (int)(sizeof(SDP_FIXED_ERASE_DIP28_28C256) / sizeof(SDP_FIXED_ERASE_DIP28_28C256[0]))

/* The SDP-disable sequence on a 32-pin row whose cached CONTROL value holds
 * a stale bit (CTRL_ADDRESS_LINE_17 | CTRL_ADDRESS_LINE_18 seeded directly, or
 * CTRL_READ_WRITE left by a real read). Write #1 adds one CONTROL_REGISTER
 * write (DATA 0x00, pin 0x08) that clears the stale bits; the rest is
 * SDP_FIXED_DIP32_28C512_EEPROM. */
static const sdp_strobe_t SDP_FIXED_DIP32_STALE_CONTROL[] = {
    /* write #1  0x5555 (identity)  payload 0xAA, PLUS the CONTROL write (DATA 0x00) that clears the stale bits */
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x55}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x00}, {2, 8, 1}, {2, 8, 0},
    {1, 0, 0xAA}, {2, 0x20, 0}, {2, 0x20, 1},
    /* write #2  0x2AAA  payload 0x55 */
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x2A}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 0x20, 0}, {2, 0x20, 1},
    /* write #3  0x5555  payload 0x80 */
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x55}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x80}, {2, 0x20, 0}, {2, 0x20, 1},
    /* write #4  0x5555 -- ELIDED  payload 0xAA */
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 0x20, 0}, {2, 0x20, 1},
    /* write #5  0x2AAA  payload 0x55 */
    {2, 4, 1},
    {1, 0, 0xAA}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x2A}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x55}, {2, 0x20, 0}, {2, 0x20, 1},
    /* write #6  0x5555  payload 0x20 */
    {2, 4, 1},
    {1, 0, 0x55}, {2, 1, 1}, {2, 1, 0},
    {1, 0, 0x55}, {2, 2, 1}, {2, 2, 0},
    {1, 0, 0x20}, {2, 0x20, 0}, {2, 0x20, 1},
};
#define SDP_FIXED_DIP32_STALE_CONTROL_LEN (int)(sizeof(SDP_FIXED_DIP32_STALE_CONTROL) / sizeof(SDP_FIXED_DIP32_STALE_CONTROL[0]))

#endif /* __SDP_EXPECTED_H__ */
