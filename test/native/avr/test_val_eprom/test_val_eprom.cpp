/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Proves configure_eprom behavior BY SIDE-EFFECT via the recording bus stub:
 *
 *   POSITIVE tests (CMD_WRITE): configure_memory() + firestarter_operation_init()
 *     → eprom_write_init → eprom_generic_init → eprom_check_vpp
 *     → rurp_write_to_register(CONTROL_REGISTER, value | CTRL_VPP_REGULATOR_ENABLE)
 *     The recording must contain at least one CONTROL_REGISTER write with
 *     CTRL_VPP_REGULATOR_ENABLE set.
 *
 * Protocols covered: 0x07 (EPROM_STD), 0x08 (EPROM_QUICK), 0x0B (EPROM_LEGACY).
 *
 * VPP mechanism (from eprom.cpp source — not guessed):
 *   0x07/0x08: CTRL_VPP_REGULATOR_ENABLE | CTRL_VPP_VPE_DROP_ENABLE
 *   0x0B:      CTRL_VPP_REGULATOR_ENABLE only (direct VPE path)
 * Both paths set CTRL_VPP_REGULATOR_ENABLE — we assert the common bit.
 *
 * NOTE: delay() must be mocked; eprom_check_vpp calls delay(100).
 * Hardware revision stub returns 1 (non-REVISION_0) via host_stubs.cpp so
 * eprom_check_vpp does not take the REV0 early-return path.
 */

#include <Arduino.h>
#include <ArduinoFake.h>
#include <unity.h>
#include <cstdio>

extern "C" {
#include "memory.h"
#include "eprom.h"
#include "operation_utils.h"
#include "memory_utils.h"
}
#include "firestarter.h"
#include "rurp_pinout.h"

using namespace fakeit;

#include "../_shared/bus_recording.h"
#include "../_shared/dispatch_expect.h"
#include "../_shared/pin_map.h"
#include "../_shared/frame_capture.h"

#include <string>
#include "messages.h"
#include "eprom_rows.h"

/* Read-back model + saturation reporter, compiled because host_stubs.cpp
 * defines HOST_STUBS_CUSTOM_READ_DATA_BUFFER. See that file for the
 * byte-index derivation. */
extern "C" void val_readback_reset();
extern "C" void val_readback_seed(uint8_t idx, uint8_t target, uint8_t converge_after);
extern "C" uint8_t val_readback_read_count(uint8_t idx);
extern "C" int  val_recording_saturated();

/* Address-keyed shadow model. See host_stubs.cpp for the
 * byte-index derivation and the recorder-saturation fallback. */
extern "C" void val_shadow_reset();
extern "C" void val_shadow_enable();
extern "C" void val_shadow_seed(uint32_t address, uint8_t value);

/* Puts each delayMicroseconds() call in the pin event log (host_stubs.cpp). */
extern "C" void val_pin_event_record_delay(unsigned int us);

void setUp(void) {
    ArduinoFakeReset();
    When(OverloadedMethod(ArduinoFake(Serial), write, size_t(uint8_t))).AlwaysReturn(1);
    When(OverloadedMethod(ArduinoFake(Serial), write, size_t(const uint8_t*, size_t))).AlwaysReturn(1);
    When(Method(ArduinoFake(Serial), flush)).AlwaysReturn();
    /* delay() is called by eprom_check_vpp (delay(100)) and eprom_write_execute
     * (delay(500)). Must be stubbed before any ArduinoFake virtual is called. */
    When(Method(ArduinoFake(), delay)).AlwaysReturn();
    /* The write-cadence cases below drive eprom_write_execute itself.
     * delayMicroseconds() is called per route settle and per program pulse;
     * millis() feeds the MSG_DATA_PROGRESS emit, which IS compiled on native
     * (only uno/uno328pb define SERIAL_ON_IO). millis() is pinned to a
     * constant so the time-keyed emit never fires -- it writes no register, so
     * it cannot perturb the counts, but a frozen clock keeps the recording
     * minimal and the cases deterministic. Each delayMicroseconds() call goes
     * to the pin event log, so the erase cases can check the delay between a
     * data-bus write and a pin edge. */
    When(Method(ArduinoFake(), delayMicroseconds)).AlwaysDo([](unsigned int us) { val_pin_event_record_delay(us); });
    When(Method(ArduinoFake(), millis)).AlwaysReturn(0);
    clear_bus_recording();
    val_readback_reset();
    val_shadow_reset();
}

void tearDown(void) {}

/* Build a zero-initialized handle with protocol, cmd, and a 12000 mV VPP
 * setpoint, which the suite's voltage stub measures. A VPP of 0 is a chip
 * with no VPP: eprom_check_vpp refuses it. */
static firestarter_handle_t make_handle(uint32_t protocol, uint8_t cmd) {
    firestarter_handle_t h = {};
    h.protocol   = protocol;
    h.cmd        = cmd;
    h.response_code = RESPONSE_CODE_OK;
    h.vpp_mv     = 12000;  /* matches the stub rail: no warn/error */
    h.chip_id    = 0;  /* skip chip-ID branch */
    h.mem_size   = 65536; /* 64 KB — keeps blank_check from NULL-ptr in mock */
    h.ctrl_flags = FLAG_SKIP_ERASE;
    return h;
}

/* Exercise the remap directly. This suite's register stub keeps the Rev 0/1
 * layout, where line 21 is the A18 latch bit, so a 32-pin read drives it high.
 * test_vpp_read_level checks Rev 2.x, where line 21 is the pin-1 VPP switch,
 * and the P1 route being on: this suite's rurp_read_from_register reads 0. */
static void assert_p1_read_bit(uint8_t pins, uint8_t vpp_line,
                               uint8_t read_write, bool expected_high) {
    firestarter_handle_t h = {};
    h.pins = pins;
    h.bus_config.address_lines[0] = 0xFF;
    h.bus_config.rw_line = 0xFF;
    h.bus_config.vpp_line = vpp_line;
    mem_util_set_read_high_mask(&h);
    const uint32_t mapped = mem_util_remap_address_bus(&h, 0, read_write);
    TEST_ASSERT_EQUAL_UINT32(expected_high ? (1UL << vpp_line) : 0, mapped);
}

void test_p1_vpp_remap_only_drives_logic_outputs_high_during_safe_reads(void) {
    assert_p1_read_bit(28, VPP_P1_28_DIP, READ_FLAG, true);
    assert_p1_read_bit(28, VPP_P1_28_DIP, WRITE_FLAG, false);
    assert_p1_read_bit(24, VPP_P21_24_DIP, READ_FLAG, true);
    assert_p1_read_bit(32, VPP_P1_32_DIP, READ_FLAG, true);
    assert_p1_read_bit(32, VPP_P1_32_DIP, WRITE_FLAG, false);
}

/* ─── The remap against a plain line map ─────────────────────────────────────
 * The remap caches the bus bits of the address bits above the straight-through
 * lines. These cases compare it with the line map itself, address by address,
 * across the points where the cached bits change, and across a new command. */

/* Set the address lines as the command decoder does: address_mask and the
 * count of leading straight-through lines (_shared/pin_map.h). */
static void set_address_lines(firestarter_handle_t* h, const uint8_t* lines, uint8_t count) {
    bus_config_t* bus = &h->bus_config;
    memset(bus->address_lines, 0xFF, sizeof(bus->address_lines));
    for (uint8_t n = 0; n < count; n++) {
        bus->address_lines[n] = lines[n];
    }
    bus->rw_line = 0xFF;
    bus->vpp_line = 0xFF;
    derive_address_fields(bus);
}

/* Address bit n drives bus line lines[n]; static-high lines are always high. */
static uint32_t line_map(const uint8_t* lines, uint8_t count, uint32_t address, uint32_t static_high) {
    uint32_t bus = static_high;
    for (uint8_t n = 0; n < count; n++) {
        if (address & (1UL << n)) {
            bus |= 1UL << lines[n];
        }
    }
    return bus;
}

static void assert_remap_follows_line_map(const uint8_t* lines, uint8_t count, uint32_t static_high,
                                          const uint32_t* addresses, int n_addresses) {
    firestarter_handle_t h = {};
    h.pins = 32;
    set_address_lines(&h, lines, count);
    h.bus_config.static_high_mask = static_high;
    mem_util_set_read_high_mask(&h);
    for (int i = 0; i < n_addresses; i++) {
        char msg[48];
        snprintf(msg, sizeof(msg), "address 0x%06lx", (unsigned long)addresses[i]);
        TEST_ASSERT_EQUAL_HEX32_MESSAGE(line_map(lines, count, addresses[i], static_high),
                                        mem_util_remap_address_bus(&h, addresses[i], WRITE_FLAG), msg);
    }
}

// Visits each address range twice, so a cached entry is both made and reused.
static const uint32_t REMAP_SWEEP[] = {
    0x00000, 0x00001, 0x1FFFF, 0x20000, 0x20001, 0x3FFFF, 0x00005, 0x20003, 0x3FFFE, 0x00000,
};
#define REMAP_SWEEP_N (int)(sizeof(REMAP_SWEEP) / sizeof(REMAP_SWEEP[0]))

void test_remap_follows_the_line_map_where_a17_moves_to_line_20(void) {
    // W27C020: A0-A16 straight through, A17 on bus line 20.
    const uint8_t lines[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20};
    assert_remap_follows_line_map(lines, sizeof(lines), 0, REMAP_SWEEP, REMAP_SWEEP_N);
}

void test_remap_follows_the_line_map_with_no_straight_line(void) {
    // A0 and A1 swapped: no line is straight through, so every bit is remapped.
    const uint8_t lines[] = {1, 0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17};
    assert_remap_follows_line_map(lines, sizeof(lines), 0, REMAP_SWEEP, REMAP_SWEEP_N);
}

void test_remap_follows_the_line_map_with_a_static_high_line(void) {
    // FM1608: A0-A12 straight through, line 13 held high.
    const uint8_t lines[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    const uint32_t addresses[] = {0x0000, 0x0001, 0x1FFF, 0x0FFF, 0x0000};
    assert_remap_follows_line_map(lines, sizeof(lines), 1UL << 13, addresses, 5);
}

void test_remap_keeps_a_static_high_line_high_where_an_address_line_lands_on_it(void) {
    // A13 moved to bus line 14, and line 14 is also static high: the static
    // line wins, whatever A13 is.
    const uint8_t lines[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14};
    const uint32_t addresses[] = {0x0000, 0x2000, 0x1FFF, 0x0000};
    assert_remap_follows_line_map(lines, sizeof(lines), 1UL << 14, addresses, 4);
}

void test_remap_passes_16_bits_through_without_address_lines(void) {
    firestarter_handle_t h = {};
    h.pins = 28;
    set_address_lines(&h, NULL, 0);  // the decoder's mask for a frame with no lines: 0xFFFF
    mem_util_set_read_high_mask(&h);
    TEST_ASSERT_EQUAL_HEX32(0x1234, mem_util_remap_address_bus(&h, 0x1234, WRITE_FLAG));
    TEST_ASSERT_EQUAL_HEX32(0xFFFF, mem_util_remap_address_bus(&h, 0x3FFFF, WRITE_FLAG));
}

void test_remap_of_a_new_command_does_not_reuse_the_last_commands_lines(void) {
    // The same address under two line maps that differ only in where A17
    // goes: the second command must not get the first command's bus bits.
    const uint8_t to_line_20[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20};
    const uint8_t to_line_19[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 19};
    firestarter_handle_t h = {};
    h.pins = 32;
    set_address_lines(&h, to_line_20, sizeof(to_line_20));
    mem_util_set_read_high_mask(&h);
    TEST_ASSERT_EQUAL_HEX32(1UL << 20, mem_util_remap_address_bus(&h, 0x20000, WRITE_FLAG));

    set_address_lines(&h, to_line_19, sizeof(to_line_19));
    mem_util_set_read_high_mask(&h);
    TEST_ASSERT_EQUAL_HEX32(1UL << 19, mem_util_remap_address_bus(&h, 0x20000, WRITE_FLAG));
}

/* ─── POSITIVE tests: CMD_WRITE + init → VPP regulator must fire ─────────── */

/* ─── configure_memory sends 0x07, 0x08 and 0x0B to configure_eprom ─────── */

/* Compares the operation pointers that configure_memory sets for `protocol`
 * with the pointers of configure_eprom, for CMD_READ, CMD_WRITE, CMD_ERASE
 * and CMD_CHECK_CHIP_ID. */
static void check_dispatches_to_eprom(uint32_t protocol) {
    static const uint8_t cmds[] = {CMD_READ, CMD_WRITE, CMD_ERASE, CMD_CHECK_CHIP_ID};
    for (size_t c = 0; c < sizeof(cmds); c++) {
        char ctx[80];
        snprintf(ctx, sizeof(ctx), "protocol 0x%02X cmd %u -> configure_eprom", (unsigned)protocol,
                 (unsigned)cmds[c]);
        assert_dispatches_to(make_handle(protocol, cmds[c]), configure_eprom, ctx);
    }
}

void test_eprom_0x07_dispatches_to_eprom(void) {
    check_dispatches_to_eprom(0x07);
}

void test_eprom_0x08_dispatches_to_eprom(void) {
    check_dispatches_to_eprom(0x08);
}

void test_eprom_0x0B_dispatches_to_eprom(void) {
    check_dispatches_to_eprom(0x0B);
}

/* ═════════════════════════════════════════════════════════════════════════
 * WRITE-CADENCE INVARIANT
 *
 * WHAT IS PINNED: the number of times eprom_write_execute ASSERTS the
 * program-voltage route over one block scales with the PASS count, never
 * with the programmed-byte count.
 *
 * WHY ROUTE ASSERTS AND NOT TIMING: this suite's recorder (HOST_STUBS_RECORD_
 * BUS) sees rurp_write_to_register calls only -- no data strobes, no pins, no
 * time. That is exactly enough. delayMicroseconds is mocked away, so settle
 * duration is not observable here, but each settle is emitted immediately
 * after a route assert, so counting rising edges of the route bit counts the
 * settles one-for-one. Counting RISING EDGES rather than values-with-the-bit-
 * set matters: mem_util_set_address writes CONTROL_REGISTER once per byte, so
 * values carrying the bit are plentiful in both cadences and would not
 * discriminate.
 *
 * The mask is CTRL_VPE_ENABLE | CTRL_VPP_P1_ENABLE, not CTRL_VPE_ENABLE
 * alone: eprom_internal_set_control_register substitutes P1 for VPE whenever
 * using_p1_as_vpp(handle) holds. It does not hold for the 28-pin config here
 * (vpp_line 0xFF), so only 0x04 is seen here -- but masking both keeps
 * the count correct for a P1-routed chip. Both bits fit in the recorder's
 * uint8_t data field (0x04, 0x08), unlike CTRL_VPP_VPE_DROP_ENABLE (0x100).
 * ═════════════════════════════════════════════════════════════════════════ */

/* Mirrors host_stubs_common.inc's HOST_STUBS_MAX_RECORDING, restated because
 * a #define inside host_stubs.cpp's TU is not visible in this, a SEPARATE
 * translation unit. val_recording_saturated() is the authoritative
 * check; this literal only makes the failure message legible. */
#define VAL_EPROM_MAX_RECORDING 256

/* An identity bus_config for 0x07. A zeroed bus_config is DEGENERATE, not
 * an identity remap --
 * mem_util_remap_address_bus starts from `config.address_mask & address`, and
 * address_mask == 0 collapses every address to 0, which would send every byte
 * of the block to the same read-back slot. */
static const bus_config_t VAL_EPROM_BUS_CONFIG_0x07 = {
    { 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0xFF },
    0x0000FFFFUL,
    16,
    0xFF,
    0xFF,
    0x00000000UL
};

/* Rising edges of the program-route bit across recorded CONTROL_REGISTER
 * writes == the number of times the loop asserted the route. */
static int route_assert_count(void) {
    const uint8_t route = (uint8_t)(CTRL_VPE_ENABLE | CTRL_VPP_P1_ENABLE);
    int asserts = 0;
    bool up = false;
    for (int i = 0; i < bus_recording_count(); i++) {
        if (recorded_reg(i) != CONTROL_REGISTER) continue;
        bool now = (recorded_data(i) & route) != 0;
        if (now && !up) asserts++;
        up = now;
    }
    return asserts;
}

/* Drives eprom_write_execute directly -- configure_memory then _main, never
 * _init. _init would run eprom_generic_init/eprom_check_vpp and add register
 * writes that have nothing to do with the loop's cadence, and on a 256-entry
 * recorder every avoidable write is budget. */
static void drive_val_write(firestarter_handle_t* h, const uint8_t* block, uint8_t n) {
    configure_memory(h);
    clear_bus_recording();
    h->address = 0;
    h->data_size = n;
    for (uint8_t i = 0; i < n; i++) {
        h->data_buffer[i] = (char)block[i];
    }
    h->firestarter_operation_main(h);
}

static firestarter_handle_t make_write_handle(void) {
    firestarter_handle_t h = {};
    h.protocol = 0x07;
    h.pins = 28;
    h.mem_size = 65536;
    h.pulse_delay = 100;
    h.bus_config = VAL_EPROM_BUS_CONFIG_0x07;
    h.cmd = CMD_WRITE;
    h.response_code = RESPONSE_CODE_OK;
    h.vpp_mv = 12000;
    h.chip_id = 0;
    h.ctrl_flags = FLAG_SKIP_ERASE;
    return h;
}

/* Eight distinct non-0xFF targets, each mismatching on its first read and
 * converging after exactly one pulse. One pass suffices, so a per-PASS
 * cadence asserts the route ONCE and a per-BYTE cadence asserts it EIGHT
 * times. */
void test_writeperf_route_is_asserted_once_per_pass_not_once_per_byte(void) {
    const uint8_t block[8] = { 0x3C, 0x55, 0xAA, 0x0F, 0x11, 0x22, 0x44, 0x88 };
    firestarter_handle_t h = make_write_handle();
    val_readback_reset();
    for (uint8_t i = 0; i < 8; i++) {
        val_readback_seed(i, block[i], 1);
    }
    drive_val_write(&h, block, 8);

    TEST_ASSERT_FALSE_MESSAGE(val_recording_saturated(),
        "recorder saturated at " "256" " entries -- every count below would be silently wrong; shrink the block");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code,
        "non-vacuity: the block must actually CONVERGE, otherwise no pulse was ever verified and the counts below describe nothing");

    int asserts = route_assert_count();
    /* Non-vacuity floor: a loop that never asserted the route at all would
     * score 0 and satisfy any upper bound trivially. */
    TEST_ASSERT_GREATER_OR_EQUAL_MESSAGE(1, asserts,
        "non-vacuity: the program route must be asserted at least once -- 0 would make the bound below vacuous");
    /* The invariant, as an EXACT count: one pass, therefore one assert. */
    TEST_ASSERT_EQUAL_MESSAGE(1, asserts,
        "one pass must cost exactly ONE program-route assert -- 8 means the per-byte cadence (and its 1100us-per-byte settle) is back");
}

/* Same eight bytes, but byte 3 needs TWO pulses, forcing a second pass. The
 * discriminator: a per-PASS cadence goes 1 -> 2 (it tracks passes), while a
 * per-BYTE cadence goes 8 -> 9 (it tracks pulses). Asserting the exact value
 * pins the scaling law itself, not merely "fewer than the block length". */
void test_writeperf_route_assert_count_tracks_passes_not_pulses(void) {
    const uint8_t block[8] = { 0x3C, 0x55, 0xAA, 0x0F, 0x11, 0x22, 0x44, 0x88 };
    firestarter_handle_t h = make_write_handle();
    val_readback_reset();
    for (uint8_t i = 0; i < 8; i++) {
        val_readback_seed(i, block[i], (uint8_t)(i == 3 ? 2 : 1));
    }
    drive_val_write(&h, block, 8);

    TEST_ASSERT_FALSE_MESSAGE(val_recording_saturated(),
        "recorder saturated at " "256" " entries -- every count below would be silently wrong; shrink the block");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code,
        "non-vacuity: the block must actually CONVERGE, including the two-pulse byte");

    int asserts = route_assert_count();
    TEST_ASSERT_GREATER_OR_EQUAL_MESSAGE(1, asserts,
        "non-vacuity: the program route must be asserted at least once");
    TEST_ASSERT_EQUAL_MESSAGE(2, asserts,
        "two passes must cost exactly TWO program-route asserts -- 9 means the cadence tracks pulses (per-byte) instead of passes");
    /* Stated as a scaling law as well as an exact value, so the intent
     * survives someone re-tuning the fixture's block length. */
    TEST_ASSERT_LESS_THAN_MESSAGE(8, asserts,
        "route asserts must never scale with the programmed-byte count");
}

/* FLAG_SKIP_FINAL_VERIFY drops exactly the final full-block pass on 0x07
 * (VERIFY_PER_PULSE_PLUS_FINAL): every byte is read once less, and the
 * per-pulse verify still runs, so the block still converges. */
static uint8_t reads_of_byte0_after_write(uint16_t extra_flags) {
    const uint8_t block[8] = { 0x3C, 0x55, 0xAA, 0x0F, 0x11, 0x22, 0x44, 0x88 };
    firestarter_handle_t h = make_write_handle();
    h.ctrl_flags |= extra_flags;
    val_readback_reset();
    for (uint8_t i = 0; i < 8; i++) {
        val_readback_seed(i, block[i], 1);
    }
    drive_val_write(&h, block, 8);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code,
        "the block must converge with and without the final pass");
    return val_readback_read_count(0);
}

void test_skip_final_verify_drops_only_the_final_pass(void) {
    const uint8_t with_final = reads_of_byte0_after_write(0);
    const uint8_t without_final = reads_of_byte0_after_write(FLAG_SKIP_FINAL_VERIFY);
    TEST_ASSERT_GREATER_OR_EQUAL_MESSAGE(2, without_final,
        "non-vacuity: the per-pulse loop must still read the byte (skip-check and verify)");
    TEST_ASSERT_EQUAL_MESSAGE(with_final - 1, without_final,
        "FLAG_SKIP_FINAL_VERIFY must remove exactly one read per byte: the final pass");
}

/* ═══════════════════════════════════════════════════════════════════════
 * PROGRAM GROUPS. The native envs set EPROM_PROGRAM_GROUP to 8, so a 16-byte
 * block is two groups. Each group runs its own passes, so the route-assert
 * count is the SUM of the per-group pass counts, and every pulse goes to the
 * group's own addresses.
 * ═══════════════════════════════════════════════════════════════════════ */

/* LSB values written inside a pulse pass. mem_util_set_address writes LSB,
 * MSB, then CONTROL_REGISTER, and that CONTROL_REGISTER write does not carry
 * the route bit here (the stub register read-back is 0). So a pulse pass is
 * bounded by STANDALONE CONTROL_REGISTER writes, the ones not directly after
 * an MSB write: the route switched up, then down. The fixture's bus config
 * maps address bits 0-7 one to one, so the LSB is the address. */
static int pulsed_addresses(uint8_t* out, int max) {
    const uint8_t route = (uint8_t)(CTRL_VPE_ENABLE | CTRL_VPP_P1_ENABLE);
    int n = 0;
    bool up = false;
    for (int i = 0; i < bus_recording_count(); i++) {
        if (recorded_reg(i) == CONTROL_REGISTER) {
            bool standalone = i == 0 || recorded_reg(i - 1) != MOST_SIGNIFICANT_BYTE;
            if (standalone) {
                up = (recorded_data(i) & route) != 0;
            }
        } else if (up && recorded_reg(i) == LEAST_SIGNIFICANT_BYTE && n < max) {
            out[n++] = recorded_data(i);
        }
    }
    return n;
}

void test_write_programs_a_block_one_group_at_a_time(void) {
    TEST_ASSERT_EQUAL_MESSAGE(8, EPROM_PROGRAM_GROUP,
        "fixture assumes the native EPROM_PROGRAM_GROUP of 8 (platformio.ini native_base)");
    const uint8_t block[16] = { 0x3C, 0x55, 0xAA, 0x0F, 0x11, 0x22, 0x44, 0x88,
                                0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80 };
    firestarter_handle_t h = make_write_handle();
    val_readback_reset();
    for (uint8_t i = 0; i < 16; i++) {
        val_readback_seed(i, block[i], (uint8_t)(i == 11 ? 2 : 1));
    }
    configure_memory(&h);
    clear_bus_recording();
    h.address = 0;
    h.data_size = 16;
    for (uint8_t i = 0; i < 16; i++) {
        h.data_buffer[i] = (char)block[i];
    }
    h.firestarter_operation_main(&h);

    TEST_ASSERT_FALSE_MESSAGE(val_recording_saturated(),
        "recorder saturated -- every count below would be silently wrong; shrink the block");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code,
        "both groups must converge -- a group that reads data_buffer at the wrong offset never does");

    /* Group 0 needs one pass, group 1 two (byte 11). One group over the whole
     * block would need only two passes in total. */
    TEST_ASSERT_EQUAL_MESSAGE(3, route_assert_count(),
        "route asserts must be the sum of the per-group passes: 1 (group 0) + 2 (group 1)");

    const uint8_t expected[17] = { 0, 1, 2, 3, 4, 5, 6, 7,
                                   8, 9, 10, 11, 12, 13, 14, 15,
                                   11 };
    uint8_t pulsed[32];
    int n = pulsed_addresses(pulsed, 32);
    TEST_ASSERT_EQUAL_MESSAGE(17, n,
        "16 first pulses and one second pulse for byte 11");
    TEST_ASSERT_EQUAL_UINT8_ARRAY_MESSAGE(expected, pulsed, 17,
        "group 0's pass, then group 1's two passes, each at the group's own addresses");
}

/* ═══════════════════════════════════════════════════════════════════════
 * The erase pulse and the erase verify, at pin level.
 *
 * Erase Mode row (W27C512 p.2, W27C020 p.2): VPE on A9 and on the VPP pin,
 * all address pins low, the data pins high, data stable tDS before the
 * pulse. Smart Erase (W27C512 p.12, W27C020 p.11): after each pulse an erase
 * verify of every byte; a failed byte gives one more pulse, up to 20 pulses.
 *
 * The /PGM fixture is the DIP28_2764 pin map: A0-A12 on bus lines 0-12,
 * /PGM on line 14 (bit 6 of the MSB register), VPP on line 15
 * (VPP_P1_28_DIP).
 * ═══════════════════════════════════════════════════════════════════════ */

extern "C" void val_pin_events_clear();
extern "C" int val_pin_event_count();
extern "C" int val_pin_events_saturated();
extern "C" uint8_t val_pin_event_pin(int i);
extern "C" uint8_t val_pin_event_state(int i);
extern "C" int val_pin_event_reg_index(int i);
extern "C" uint8_t val_pin_event_lsb(int i);
extern "C" uint8_t val_pin_event_msb(int i);
extern "C" rurp_register_t val_pin_event_control(int i);
extern "C" unsigned int val_pin_event_us(int i);

/* The pin values of a data-bus write and of a delay in the pin event log
 * (host_stubs.cpp). */
#define VAL_DATA_BUS_EVENT 0xFE
#define VAL_DELAY_EVENT 0xFD

/* Data setup time before the erase pulse: tDS, W27C512 p.7, W27C020 p.7. */
#define VAL_ERASE_T_DS_US 2u

#define VAL_PGM_LINE 14
#define VAL_PGM_MSB_BIT ((uint8_t)(1u << (VAL_PGM_LINE - 8)))

/* The shared stub's rurp_read_from_register returns 0, so a set_address()
 * after a route switch records a control register without the route bits.
 * The route state therefore comes from the set_control_register calls, which
 * the erase cases wrap. s_route holds the bits as the eprom code sets them,
 * before the P1 remap of CTRL_VPE_ENABLE. */
static void (*s_set_control_register)(firestarter_handle_t*, rurp_register_t, bool);
static rurp_register_t s_route = 0;

/* Erase model. An erase pulse is a /CE fall while A9 is at VPE. A byte reads
 * FFh, except s_unerased_address, which reads 00h until the part has had
 * s_pulses_to_erase pulses. The model reads no pin, so the pin event log
 * holds only the erase pulses. */
static int s_pin_seen = 0;
static int s_erase_pulses = 0;
static int s_pulses_to_erase = 1;
static uint32_t s_unerased_address = 0;
static uint32_t s_reads_after_pulse = 0;
static int s_reads_with_a9 = 0;
static int s_reads_with_vpe = 0;
static int s_reads = 0;

static void val_count_erase_pulses(void) {
    const int n = val_pin_event_count();
    for (int i = s_pin_seen; i < n; i++) {
        if (val_pin_event_pin(i) == CHIP_ENABLE && val_pin_event_state(i) == 0 &&
            (s_route & CTRL_VPP_A9_ENABLE)) {
            s_erase_pulses++;
            s_reads_after_pulse = 0;
        }
    }
    s_pin_seen = n;
}

static void val_erase_set_control_register(firestarter_handle_t* h, rurp_register_t bits, bool state) {
    val_count_erase_pulses();
    s_route = state ? (rurp_register_t)(s_route | bits) : (rurp_register_t)(s_route & ~bits);
    s_set_control_register(h, bits, state);
}

static uint8_t val_erase_get_data(firestarter_handle_t* h, uint32_t address) {
    (void)h;
    val_count_erase_pulses();
    s_reads++;
    s_reads_after_pulse++;
    if (s_route & CTRL_VPP_A9_ENABLE) s_reads_with_a9++;
    if (s_route & CTRL_VPE_ENABLE) s_reads_with_vpe++;
    if (address == s_unerased_address && s_erase_pulses < s_pulses_to_erase) {
        return 0x00;
    }
    return 0xFF;
}

static const bus_config_t VAL_EPROM_BUS_CONFIG_PGM_28 = {
    { 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0xFF },
    0x00001FFFUL,
    13,
    VAL_PGM_LINE,
    VPP_P1_28_DIP,
    0x00,
    0x00000000UL
};

static const bus_config_t VAL_EPROM_BUS_CONFIG_PGM_32 = {
    { 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0xFF },
    0x0000FFFFUL,
    16,
    0x16,
    VPP_P1_32_DIP,
    0x00,
    0x00000000UL
};

static firestarter_handle_t make_erase_handle(uint32_t protocol, uint8_t pins, const bus_config_t* config,
                                              uint32_t mem_size, int pulses_to_erase, uint32_t unerased) {
    firestarter_handle_t h = {};
    h.protocol      = protocol;
    h.cmd           = CMD_ERASE;
    h.pins          = pins;
    h.response_code = RESPONSE_CODE_OK;
    h.vpp_mv        = 12000;
    h.mem_size      = mem_size;
    h.ctrl_flags    = FLAG_CAN_ERASE;
    h.bus_config    = *config;
    s_route = 0;
    s_pin_seen = 0;
    s_erase_pulses = 0;
    s_pulses_to_erase = pulses_to_erase;
    s_unerased_address = unerased;
    s_reads_after_pulse = 0;
    s_reads_with_a9 = 0;
    s_reads_with_vpe = 0;
    s_reads = 0;
    return h;
}

/* configure_memory, then the erase model in place of the bus reads and the
 * route wrapper in front of the control register. */
static void configure_erase(firestarter_handle_t* h) {
    configure_memory(h);
    s_set_control_register = h->firestarter_set_control_register;
    h->firestarter_set_control_register = val_erase_set_control_register;
    h->firestarter_get_data = val_erase_get_data;
    val_pin_events_clear();
    clear_bus_recording();
}

/* Index of the n-th /CE fall with A9 at VPE in the pin event log, or -1. */
static int val_nth_erase_ce_fall(int n) {
    /* The erase pulse function raises A9 once per pulse and the model reads
     * no pin, so every /CE fall in the log is an erase pulse. */
    int seen = 0;
    for (int i = 0; i < val_pin_event_count(); i++) {
        if (val_pin_event_pin(i) == CHIP_ENABLE && val_pin_event_state(i) == 0) {
            if (seen == n) return i;
            seen++;
        }
    }
    return -1;
}

/* Index of the data-bus write just before event `at`, with only delays
 * between them, or -1. `setup_us`, when not NULL, gets the sum of those
 * delays. */
static int val_data_write_before(int at, unsigned int* setup_us) {
    unsigned int us = 0;
    for (int i = at - 1; i >= 0; i--) {
        if (val_pin_event_pin(i) == VAL_DELAY_EVENT) {
            us += val_pin_event_us(i);
            continue;
        }
        if (val_pin_event_pin(i) != VAL_DATA_BUS_EVENT) {
            return -1;
        }
        if (setup_us) {
            *setup_us = us;
        }
        return i;
    }
    return -1;
}

/* A row with no /PGM line (W27C512: pulse on /CE, VPP on /OE): the data bus
 * is FFh after the last latch write, before /CE falls, with every address
 * line low. */
void test_erase_pulse_on_ce_has_data_high_and_address_low(void) {
    firestarter_handle_t h = make_erase_handle(0x07, 28, &VAL_EPROM_BUS_CONFIG_0x07, 64, 1, 0);
    configure_erase(&h);
    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL_INT_MESSAGE(RESPONSE_CODE_OK, h.response_code, "an erased part must end the erase OK");
    TEST_ASSERT_EQUAL_INT_MESSAGE(1, s_erase_pulses, "an erased part needs one erase pulse");
    TEST_ASSERT_FALSE(val_pin_events_saturated());

    const int fall = val_nth_erase_ce_fall(0);
    TEST_ASSERT_TRUE_MESSAGE(fall > 0, "the erase pulse must be a /CE fall");
    unsigned int setup_us = 0;
    const int data = val_data_write_before(fall, &setup_us);
    TEST_ASSERT_TRUE_MESSAGE(data >= 0, "the data bus must be driven just before /CE falls");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, val_pin_event_state(data), "the data pins must be high");
    TEST_ASSERT_EQUAL_INT_MESSAGE(val_pin_event_reg_index(data), val_pin_event_reg_index(fall),
        "no latch write may change the data bus between the FFh write and the pulse");
    TEST_ASSERT_TRUE_MESSAGE(setup_us >= VAL_ERASE_T_DS_US,
        "the data pins must be stable for tDS before /CE falls");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, val_pin_event_lsb(fall), "A0-A7 must be low during the pulse");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, val_pin_event_msb(fall), "A8-A15 must be low during the pulse");

    for (int i = fall + 1; i < val_pin_event_count(); i++) {
        if (val_pin_event_pin(i) == CHIP_ENABLE) {
            TEST_ASSERT_EQUAL_INT_MESSAGE(val_pin_event_reg_index(fall), val_pin_event_reg_index(i),
                "no latch write may happen inside the /CE pulse");
            break;
        }
    }
}

/* A row with a /PGM line: /PGM is a latch output, and a latch write puts
 * its byte on the data pins. So /PGM is low before the pulse, the data bus is
 * FFh after the last latch write, and the pulse is on /CE: no latch write
 * inside it. */
void test_erase_pulse_on_a_pgm_row_is_on_ce_with_pgm_low(void) {
    firestarter_handle_t h = make_erase_handle(0x07, 28, &VAL_EPROM_BUS_CONFIG_PGM_28, 64, 1, 0);
    configure_erase(&h);
    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL_INT(RESPONSE_CODE_OK, h.response_code);
    TEST_ASSERT_EQUAL_INT(1, s_erase_pulses);
    TEST_ASSERT_FALSE(val_pin_events_saturated());
    const int fall = val_nth_erase_ce_fall(0);
    TEST_ASSERT_TRUE(fall > 0);
    TEST_ASSERT_FALSE_MESSAGE(val_pin_event_msb(fall) & VAL_PGM_MSB_BIT, "/PGM must be low when /CE falls");
    unsigned int setup_us = 0;
    const int data = val_data_write_before(fall, &setup_us);
    TEST_ASSERT_TRUE_MESSAGE(data >= 0, "the data bus must be driven just before /CE falls");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, val_pin_event_state(data), "the data pins must be high");
    TEST_ASSERT_EQUAL_INT_MESSAGE(val_pin_event_reg_index(data), val_pin_event_reg_index(fall),
        "no latch write may change the data bus between the FFh write and the pulse");
    TEST_ASSERT_TRUE_MESSAGE(setup_us >= VAL_ERASE_T_DS_US,
        "the data pins must be stable for tDS before /CE falls");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, val_pin_event_lsb(fall), "A0-A7 must be low during the pulse");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, (uint8_t)(val_pin_event_msb(fall) & 0x1F), "A8-A12 must be low");

    int rise = -1;
    for (int i = fall + 1; i < val_pin_event_count(); i++) {
        if (val_pin_event_pin(i) == CHIP_ENABLE) {
            rise = i;
            break;
        }
    }
    TEST_ASSERT_TRUE(rise > fall);
    TEST_ASSERT_EQUAL_INT_MESSAGE(1, val_pin_event_state(rise), "the pulse ends when /CE rises");
    TEST_ASSERT_EQUAL_INT_MESSAGE(val_pin_event_reg_index(fall), val_pin_event_reg_index(rise),
        "no latch write may happen inside the /CE pulse");
}

/* A part that is erased after the first pulse: one pulse and one erase verify
 * of every byte, then all high-voltage routes off. */
void test_erase_verify_reads_every_byte_after_the_pulse(void) {
    firestarter_handle_t h = make_erase_handle(0x07, 28, &VAL_EPROM_BUS_CONFIG_0x07, 512, 1, 0);
    configure_erase(&h);
    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL_INT(RESPONSE_CODE_OK, h.response_code);
    TEST_ASSERT_EQUAL_INT(1, s_erase_pulses);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(512, s_reads_after_pulse, "the erase verify must read every byte");
    TEST_ASSERT_EQUAL_HEX16_MESSAGE(0, s_route & EPROM_HV_ALL_OFF_MASK, "all high-voltage routes must end off");
}

/* A byte that is not erased after the first pulse gives a second pulse; the
 * erase verify after the last pulse reads every byte. */
void test_erase_gives_one_more_pulse_for_a_failed_byte(void) {
    firestarter_handle_t h = make_erase_handle(0x07, 28, &VAL_EPROM_BUS_CONFIG_0x07, 512, 2, 300);
    configure_erase(&h);
    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL_INT(RESPONSE_CODE_OK, h.response_code);
    TEST_ASSERT_EQUAL_INT_MESSAGE(2, s_erase_pulses, "a failed erase verify must give one more pulse");
    TEST_ASSERT_EQUAL_UINT32(512, s_reads_after_pulse);
    TEST_ASSERT_EQUAL_INT_MESSAGE(301 + 512, s_reads, "the first verify must stop at the failed byte");
}

/* A part that does not erase in 20 pulses: MSG_ERR_MAX_PULSES with the first
 * failed address and the pulse count, an error response, and all
 * high-voltage routes off. */
void test_erase_fails_after_twenty_pulses(void) {
    capture_serial_writes();
    When(Method(ArduinoFake(Serial), flush)).AlwaysReturn();
    captured_frames.clear();

    firestarter_handle_t h = make_erase_handle(0x07, 28, &VAL_EPROM_BUS_CONFIG_0x07, 512, 99, 0x123);
    configure_erase(&h);
    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL_INT(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_EQUAL_INT(EPROM_MAX_ERASE_PULSES, s_erase_pulses);
    TEST_ASSERT_EQUAL_HEX16(0, s_route & EPROM_HV_ALL_OFF_MASK);

    std::vector<uint8_t> ids;
    std::vector<std::vector<uint8_t>> params;
    captured_frame_ids(&ids);
    captured_frame_params(&params);
    int found = -1;
    for (size_t i = 0; i < ids.size(); i++) {
        if (ids[i] == (uint8_t)MSG_ERR_MAX_PULSES) found = (int)i;
    }
    TEST_ASSERT_TRUE_MESSAGE(found >= 0, "a part that does not erase must raise MSG_ERR_MAX_PULSES");
    TEST_ASSERT_EQUAL_size_t(4, params[found].size());
    TEST_ASSERT_EQUAL_HEX8(0x00, params[found][0]);
    TEST_ASSERT_EQUAL_HEX8(0x01, params[found][1]);
    TEST_ASSERT_EQUAL_HEX8(0x23, params[found][2]);
    TEST_ASSERT_EQUAL_UINT8(EPROM_MAX_ERASE_PULSES, params[found][3]);
}

/* Erase Verify row. A part with its own VPP pin (W27C020) reads with VPP at
 * VPE and A9 at logic level; a part with VPP on /OE (W27C512) reads with VPE
 * off. */
void test_erase_verify_keeps_vpp_only_on_a_part_with_its_own_vpp_pin(void) {
    firestarter_handle_t own = make_erase_handle(0x08, 32, &VAL_EPROM_BUS_CONFIG_PGM_32, 256, 1, 0);
    configure_erase(&own);
    own.firestarter_operation_main(&own);
    TEST_ASSERT_EQUAL_INT(RESPONSE_CODE_OK, own.response_code);
    TEST_ASSERT_EQUAL_INT(256, s_reads);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, s_reads_with_a9, "A9 must be at logic level during the erase verify");
    TEST_ASSERT_EQUAL_INT_MESSAGE(256, s_reads_with_vpe, "VPP must stay at VPE during the erase verify");
    TEST_ASSERT_EQUAL_HEX16(0, s_route & EPROM_HV_ALL_OFF_MASK);

    firestarter_handle_t oe = make_erase_handle(0x07, 28, &VAL_EPROM_BUS_CONFIG_0x07, 256, 1, 0);
    configure_erase(&oe);
    oe.firestarter_operation_main(&oe);
    TEST_ASSERT_EQUAL_INT(RESPONSE_CODE_OK, oe.response_code);
    TEST_ASSERT_EQUAL_INT(256, s_reads);
    TEST_ASSERT_EQUAL_INT(0, s_reads_with_a9);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, s_reads_with_vpe, "/OE carries no VPE during the erase verify");
}

/* A write whose erase fails stops in its init: the error stays, so the write
 * programs nothing. */
void test_write_init_stops_when_the_erase_fails(void) {
    capture_serial_writes();
    When(Method(ArduinoFake(Serial), flush)).AlwaysReturn();
    captured_frames.clear();

    firestarter_handle_t h = make_erase_handle(0x07, 28, &VAL_EPROM_BUS_CONFIG_0x07, 256, 99, 0);
    h.cmd = CMD_WRITE;
    configure_erase(&h);
    h.firestarter_operation_init(&h);

    TEST_ASSERT_EQUAL_INT(EPROM_MAX_ERASE_PULSES, s_erase_pulses);
    TEST_ASSERT_EQUAL_INT_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "a failed erase must fail the write init");
    TEST_ASSERT_EQUAL_HEX16(0, s_route & EPROM_HV_ALL_OFF_MASK);
}

/* The host stops an operation after 10 s without a line. During an erase the
 * firmware sends a "DEBUG:" line once per ERASE_KEEP_ALIVE_MS, and only
 * with /CE high. The clock moves ERASE_KEEP_ALIVE_MS on each read of
 * it, so each check in the erase verify (one per 256 bytes) sends a line. */
static unsigned long s_clock_ms = 0;
static std::vector<uint8_t> s_serial_out;
static int s_writes_with_ce_low = 0;

static bool val_ce_is_low(void) {
    for (int i = val_pin_event_count() - 1; i >= 0; i--) {
        if (val_pin_event_pin(i) == CHIP_ENABLE) {
            return val_pin_event_state(i) == 0;
        }
    }
    return false;
}

void test_erase_sends_a_keep_alive_line_with_ce_high(void) {
    s_clock_ms = 0;
    s_serial_out.clear();
    s_writes_with_ce_low = 0;
    When(Method(ArduinoFake(), millis)).AlwaysDo([]() -> unsigned long {
        s_clock_ms += ERASE_KEEP_ALIVE_MS;
        return s_clock_ms;
    });
    When(OverloadedMethod(ArduinoFake(Serial), write, size_t(const uint8_t*, size_t)))
        .AlwaysDo([](const uint8_t* data, size_t count) -> size_t {
            if (val_ce_is_low()) s_writes_with_ce_low++;
            s_serial_out.insert(s_serial_out.end(), data, data + count);
            return count;
        });
    When(Method(ArduinoFake(Serial), flush)).AlwaysReturn();

    firestarter_handle_t h = make_erase_handle(0x07, 28, &VAL_EPROM_BUS_CONFIG_0x07, 512, 1, 0);
    configure_erase(&h);
    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL_INT(RESPONSE_CODE_OK, h.response_code);
    TEST_ASSERT_EQUAL_INT(1, s_erase_pulses);
    const std::string line = "DEBUG: Erasing\r\n";
    TEST_ASSERT_EQUAL_STRING_MESSAGE((line + line).c_str(),
        std::string(s_serial_out.begin(), s_serial_out.end()).c_str(),
        "the erase verify of 512 bytes must send two keep-alive lines");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, s_writes_with_ce_low, "a keep-alive line must be sent with /CE high");
    When(Method(ArduinoFake(), millis)).AlwaysReturn(0);
}

/* With the clock still, the erase sends nothing. */
void test_erase_sends_no_keep_alive_line_inside_the_interval(void) {
    s_serial_out.clear();
    When(OverloadedMethod(ArduinoFake(Serial), write, size_t(const uint8_t*, size_t)))
        .AlwaysDo([](const uint8_t* data, size_t count) -> size_t {
            s_serial_out.insert(s_serial_out.end(), data, data + count);
            return count;
        });
    When(Method(ArduinoFake(Serial), flush)).AlwaysReturn();

    firestarter_handle_t h = make_erase_handle(0x07, 28, &VAL_EPROM_BUS_CONFIG_0x07, 512, 1, 0);
    configure_erase(&h);
    h.firestarter_operation_main(&h);

    TEST_ASSERT_EQUAL_INT(RESPONSE_CODE_OK, h.response_code);
    TEST_ASSERT_EQUAL_UINT32(0, s_serial_out.size());
}

/* ═══════════════════════════════════════════════════════════════════════
 * Positive control for the address-keyed shadow model.
 * ═══════════════════════════════════════════════════════════════════════ */

/* Proves the shadow model recovers a full absolute address and does not
 * alias modulo 16 like the 16-slot model above. 0x20, 0x30 and 0x1010 are
 * all congruent to the seeded 0x10 modulo 16 -- under the 16-slot model all
 * three would incorrectly read back 0x00 too. */
void test_shadow_seed_is_address_keyed_not_modulo_aliased(void) {
    firestarter_handle_t h = {};
    h.protocol      = 0x07;
    /* cmd is never dispatched here -- this fixture only calls
     * configure_memory(&h) and then drives h.firestarter_get_data directly,
     * never h.firestarter_operation_main/init. The value has no bearing on
     * this test's outcome. */
    h.cmd           = CMD_READ;
    h.mem_size      = 16384;
    h.ctrl_flags    = 0;
    h.chip_id       = 0;
    h.vpp_mv        = 12000;
    h.response_code = RESPONSE_CODE_OK;
    /* Identity address mapping. A zeroed bus_config is DEGENERATE, not an
     * identity remap -- see VAL_EPROM_BUS_CONFIG_0x07's own comment above.
     * Without it mem_util_remap_address_bus collapses every address passed
     * below to the same physical line, and the control could not tell 0x10
     * from 0x20/0x30/0x1010. */
    h.bus_config = VAL_EPROM_BUS_CONFIG_0x07;
    configure_memory(&h);

    val_shadow_seed(0x10, 0x00);

    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, h.firestarter_get_data(&h, 0x10),
        "the seeded address must read back the seeded value");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, h.firestarter_get_data(&h, 0x20),
        "0x20 is congruent to 0x10 modulo 16 -- a modulo-16-aliased model would wrongly read 0x00 here");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, h.firestarter_get_data(&h, 0x30),
        "0x30 is congruent to 0x10 modulo 16 -- same aliasing failure mode");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, h.firestarter_get_data(&h, 0x1010),
        "0x1010 is congruent to 0x10 modulo 16 -- same aliasing failure mode, at a larger address");

    TEST_ASSERT_FALSE_MESSAGE(val_recording_saturated(),
        "recorder saturated -- the addresses composed above would be unreliable");
}

/* ═══════════════════════════════════════════════════════════════════════
 * Write-init and a non-blank region.
 * ═══════════════════════════════════════════════════════════════════════ */

/* Region-check handle factory: unlike make_handle / make_write_handle above,
 * this clears ctrl_flags entirely (FLAG_SKIP_ERASE and FLAG_CAN_ERASE both
 * clear too). Write-init performs no blank check, whatever ctrl_flags is.
 *
 * bus_config = VAL_EPROM_BUS_CONFIG_0x07 for the same reason as the shadow
 * control above: an omitted (zeroed) one is degenerate, not an identity
 * remap. */
static firestarter_handle_t make_region_handle(uint32_t protocol, uint8_t cmd, uint32_t mem_size) {
    firestarter_handle_t h = {};
    h.protocol      = protocol;
    h.cmd           = cmd;
    h.response_code = RESPONSE_CODE_OK;
    h.vpp_mv        = 12000;
    h.chip_id       = 0;
    h.mem_size      = mem_size;
    h.address       = 0;
    h.ctrl_flags    = 0;
    h.bus_config    = VAL_EPROM_BUS_CONFIG_0x07;
    return h;
}

/* unity_capped_iterations drives firestarter_operation_init to completion
 * or to an error, with a hard cap so a fixture that never converges fails
 * loudly instead of hanging the suite. Both cases below converge in a
 * single iteration.
 *
 * clear_bus_recording() is called before EVERY iteration, not just once
 * before the loop, so the recording cannot pass HOST_STUBS_MAX_RECORDING
 * (4096) across iterations.
 * val_shadow's address-keyed read-back model (host_stubs.cpp) recovers the
 * current absolute address by scanning the recorder backward; once it
 * saturates, rurp_read_data_buffer() falls back to the last address it
 * recovered BEFORE saturation and repeats that byte for the rest of the
 * call, so any target address more than ~1365 entries into an uncleared
 * recording silently reads the wrong (stale) shadow slot instead of its
 * own. Both targets below (offset 16 and offset 0x2400) sit well inside
 * that 1365-entry window from a freshly cleared recording. */
static void unity_capped_iterations(firestarter_handle_t* h, const char* case_name) {
    /* do-while: before the FIRST call, the operation has not
     * started yet, so is_operation_in_progress(h) reads false. A while-loop
     * on that condition would never call firestarter_operation_init at all
     * and both cases would spuriously read RESPONSE_CODE_OK, unchanged from
     * make_region_handle's default -- a silent false pass, not a real
     * exercise of the blank check. */
    int iterations = 0;
    do {
        iterations++;
        if (iterations > 8) {
            char msg[96];
            snprintf(msg, sizeof(msg),
                "%s: firestarter_operation_init did not converge within 8 calls -- "
                "fixture is hung, not just slow", case_name);
            TEST_FAIL_MESSAGE(msg);
            return;
        }
        clear_bus_recording();
        h->firestarter_operation_init(h);
    } while (is_operation_in_progress(h) && h->response_code != RESPONSE_CODE_ERROR);
}

/* Write-init performs no blank check, so a non-blank byte anywhere on the
 * device -- here at 0x10, outside the write's target region [8192, 12288)
 * -- never refuses the write. region_end is an ABSOLUTE EXCLUSIVE end
 * address, never a length: h.address = 8192, h.region_end = 12288.
 *
 * configure_eprom(&h) is NOT called explicitly here. configure_memory() already dispatches to it for
 * protocol 0x07 (memory.cpp: `if (handle->protocol == PROTO_EPROM_28PIN ||
 * ...) { configure_eprom(handle); return; }`), and configure_eprom's own
 * body does `ep_set_control_register = handle->firestarter_set_control_register;
 * handle->firestarter_set_control_register = eprom_internal_set_control_register;`
 * -- a second, explicit call reads back the WRAPPER it just installed and
 * assigns it to ep_set_control_register, making eprom_internal_set_control_register
 * call itself. Every path this test exercises (eprom_write_init ->
 * eprom_generic_init -> eprom_check_vpp) calls
 * handle->firestarter_set_control_register, so the corrupted pointer
 * recurses until the stack overflows -- measured as a SIGSEGV. */
void test_write_init_performs_no_blank_check_at_all(void) {
    firestarter_handle_t h = make_region_handle(0x07, CMD_WRITE, 16384);
    configure_memory(&h);
    TEST_ASSERT_NOT_NULL_MESSAGE(h.firestarter_operation_init,
        "CMD_WRITE must assign firestarter_operation_init -- a null pointer here means the "
        "fixture, not the production code, is wrong");

    h.address = 8192;
    h.region_end = 12288;

    val_shadow_enable();
    val_shadow_seed(0x10, 0x00);

    unity_capped_iterations(&h, "test_write_init_performs_no_blank_check_at_all");

    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "write-init performs no blank check at all, so a non-blank byte outside "
        "the write's own target region [8192, 12288) must not refuse the write. The host "
        "owns this refusal.");
    TEST_ASSERT_FALSE_MESSAGE(val_recording_saturated(),
        "recorder saturated -- the addresses composed during this run would be unreliable");
}

/* A non-blank byte INSIDE the write's own target region [8192, 12288) does
 * not refuse the write: write-init performs no blank check.
 *
 * As in the case above: no explicit configure_eprom(&h) call, for the same
 * self-recursion reason. */
void test_write_init_no_longer_refuses_when_target_region_is_non_blank(void) {
    firestarter_handle_t h = make_region_handle(0x07, CMD_WRITE, 16384);
    configure_memory(&h);
    TEST_ASSERT_NOT_NULL_MESSAGE(h.firestarter_operation_init,
        "CMD_WRITE must assign firestarter_operation_init -- a null pointer here means the "
        "fixture, not the production code, is wrong");

    h.address = 8192;
    h.region_end = 12288;

    val_shadow_enable();
    val_shadow_seed(0x2400, 0x00);

    unity_capped_iterations(&h, "test_write_init_no_longer_refuses_when_target_region_is_non_blank");

    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "a non-blank byte INSIDE the write's own target region [8192, 12288) must "
        "not refuse the write -- the firmware has no blank-check pre-flight; the host "
        "owns this refusal.");
    TEST_ASSERT_FALSE_MESSAGE(val_recording_saturated(),
        "recorder saturated -- the addresses composed during this run would be unreliable");
}

/* ═══════════════════════════════════════════════════════════════════════
 * MARGIN MODE (FLAG_MARGIN_MODE, protocols 0x07 and 0x08).
 *
 * SET and RESET (M27C512 p.14 Tables 11-12 and p.15 Figure 8, M27C801 p.7
 * Tables 9-10 and p.8 Figure 6): VID on A9, then VPP (tA9HVPH 2 us), /CE low
 * after VPP (tVPHEL 2 us), A8 high, A10 high (SET) or low (RESET) through
 * the pulse, VPP held after /CE rises (tEXVPX 2 us), A9 held after VPP falls
 * (tVPXA9X 2 us). SET comes before the first program pulse, RESET after the
 * last one, and a program pulse has A9 at a logic level.
 *
 * The cases wrap the control register like the erase cases, and replay the
 * wrapper calls and the pin event log in order. The time is the sum of the
 * recorded delays.
 * ═══════════════════════════════════════════════════════════════════════ */

extern "C" void val_set_voltage_mv(uint16_t mv);

#define VAL_MARGIN_T_STEP_US 2u
#define VAL_MARGIN_MAX_CTRL 512
#define VAL_MSB_A8  0x01
#define VAL_MSB_A10 0x04

struct val_ctrl_call_t {
    rurp_register_t bits;
    bool state;
    int pin_index;
};
static val_ctrl_call_t s_ctrl_calls[VAL_MARGIN_MAX_CTRL];
static int s_ctrl_call_count = 0;

static void val_margin_set_control_register(firestarter_handle_t* h, rurp_register_t bits, bool state) {
    if (s_ctrl_call_count < VAL_MARGIN_MAX_CTRL) {
        s_ctrl_calls[s_ctrl_call_count].bits = bits;
        s_ctrl_calls[s_ctrl_call_count].state = state;
        s_ctrl_calls[s_ctrl_call_count].pin_index = val_pin_event_count();
    }
    s_ctrl_call_count++;
    s_set_control_register(h, bits, state);
}

/* The chip ID of M27C512: manufacturer 20h, device 3Dh. A margin-mode write
 * needs a chip ID. */
#define VAL_MARGIN_CHIP_ID 0x203D

static firestarter_handle_t make_margin_write_handle(uint32_t protocol, uint8_t pins) {
    firestarter_handle_t h = make_write_handle();
    h.protocol = protocol;
    h.pins = pins;
    h.vpp_mv = 12500;
    h.chip_id = VAL_MARGIN_CHIP_ID;
    h.ctrl_flags |= FLAG_MARGIN_MODE;
    return h;
}

/* The part in the socket answers the chip-ID read (A9 at VID, addresses 0
 * and 1) with this ID. The 16-slot read-back model keys on the low address
 * byte only, so the A9 route bit in the control register does not move the
 * read. */
static void val_seed_chip_id(uint16_t chip_id) {
    val_readback_seed(0, (uint8_t)(chip_id >> 8), 0);
    val_readback_seed(1, (uint8_t)(chip_id & 0xFF), 0);
}

/* configure_memory, then the wrapper in front of the control register. */
static void configure_margin(firestarter_handle_t* h) {
    configure_memory(h);
    s_set_control_register = h->firestarter_set_control_register;
    h->firestarter_set_control_register = val_margin_set_control_register;
    s_ctrl_call_count = 0;
    val_pin_events_clear();
    clear_bus_recording();
}

static void drive_margin_write(firestarter_handle_t* h, const uint8_t* block, uint8_t n,
                               uint8_t slow_byte) {
    val_readback_reset();
    for (uint8_t i = 0; i < n; i++) {
        val_readback_seed(i, block[i], (uint8_t)(i == slow_byte ? 2 : 1));
    }
    configure_margin(h);
    h->address = 0;
    h->data_size = n;
    for (uint8_t i = 0; i < n; i++) {
        h->data_buffer[i] = (char)block[i];
    }
    h->firestarter_operation_main(h);
    TEST_ASSERT_FALSE_MESSAGE(val_pin_events_saturated(), "pin event log saturated");
    TEST_ASSERT_LESS_OR_EQUAL_MESSAGE(VAL_MARGIN_MAX_CTRL, s_ctrl_call_count, "control call log saturated");
}

/* Replays the control calls and the pin events in log order. on_ctrl(bits,
 * state, before, route, t) runs for each control call, with the route before
 * and after it. on_pin(p, pin, route, t) runs for each pin event that is not
 * a delay. t is the sum of the delays before the event. Returns the route at
 * the end of the log. */
template <typename OnCtrl, typename OnPin>
static rurp_register_t val_replay(OnCtrl on_ctrl, OnPin on_pin) {
    rurp_register_t route = 0;
    unsigned long t = 0;
    int call = 0;
    const int pins = val_pin_event_count();
    for (int p = 0; p <= pins; p++) {
        for (; call < s_ctrl_call_count && s_ctrl_calls[call].pin_index <= p; call++) {
            const rurp_register_t bits = s_ctrl_calls[call].bits;
            const bool state = s_ctrl_calls[call].state;
            const rurp_register_t before = route;
            route = state ? (rurp_register_t)(route | bits) : (rurp_register_t)(route & ~bits);
            on_ctrl(bits, state, before, route, t);
        }
        if (p == pins) break;
        const uint8_t pin = val_pin_event_pin(p);
        if (pin == VAL_DELAY_EVENT) {
            t += val_pin_event_us(p);
        } else {
            on_pin(p, pin, route, t);
        }
    }
    return route;
}

/* Replays the control calls and the pin events. Each /CE fall with VPP on is
 * one letter in `out`: 'S' a SET pulse, 'R' a RESET pulse, 'P' a program
 * pulse. Asserts the order and the waits of the MARGIN MODE steps. */
static int val_margin_pulse_sequence(char* out, int max) {
    unsigned long t_a9_on = 0, t_vpe_on = 0, t_vpe_off = 0, t_ce_rise = 0;
    bool in_margin_pulse = false, after_margin_pulse = false;
    uint8_t margin_msb = 0;
    int n = 0;
    const rurp_register_t end_route = val_replay(
        [&](rurp_register_t bits, bool state, rurp_register_t before, rurp_register_t route, unsigned long t) {
            if ((bits & CTRL_VPP_A9_ENABLE) && state && !(before & CTRL_VPP_A9_ENABLE)) {
                TEST_ASSERT_FALSE_MESSAGE(before & CTRL_VPE_ENABLE, "A9 gets VID before VPP rises");
                t_a9_on = t;
            }
            if ((bits & CTRL_VPE_ENABLE) && state && !(before & CTRL_VPE_ENABLE)) {
                if (route & CTRL_VPP_A9_ENABLE) {
                    TEST_ASSERT_GREATER_OR_EQUAL_MESSAGE(VAL_MARGIN_T_STEP_US, t - t_a9_on, "tA9HVPH");
                }
                t_vpe_on = t;
            }
            if ((bits & CTRL_VPE_ENABLE) && !state && (before & CTRL_VPE_ENABLE)) {
                if ((route & CTRL_VPP_A9_ENABLE) && after_margin_pulse) {
                    TEST_ASSERT_GREATER_OR_EQUAL_MESSAGE(VAL_MARGIN_T_STEP_US, t - t_ce_rise, "tEXVPX");
                }
                t_vpe_off = t;
            }
            if ((bits & CTRL_VPP_A9_ENABLE) && !state && (before & CTRL_VPP_A9_ENABLE)) {
                TEST_ASSERT_FALSE_MESSAGE(route & CTRL_VPE_ENABLE, "VPP falls before A9 leaves VID");
                TEST_ASSERT_GREATER_OR_EQUAL_MESSAGE(VAL_MARGIN_T_STEP_US, t - t_vpe_off, "tVPXA9X");
                after_margin_pulse = false;
            }
        },
        [&](int p, uint8_t pin, rurp_register_t route, unsigned long t) {
            if (pin == CHIP_ENABLE && val_pin_event_state(p) == 0 && (route & CTRL_VPE_ENABLE)) {
                char kind = 'P';
                if (route & CTRL_VPP_A9_ENABLE) {
                    margin_msb = val_pin_event_msb(p);
                    TEST_ASSERT_TRUE_MESSAGE(margin_msb & VAL_MSB_A8, "A8 is high in the SET and RESET pulses");
                    TEST_ASSERT_GREATER_OR_EQUAL_MESSAGE(VAL_MARGIN_T_STEP_US, t - t_vpe_on, "tVPHEL");
                    kind = (margin_msb & VAL_MSB_A10) ? 'S' : 'R';
                    in_margin_pulse = true;
                }
                if (n < max) out[n] = kind;
                n++;
            } else if (pin == CHIP_ENABLE && val_pin_event_state(p) != 0 && in_margin_pulse) {
                TEST_ASSERT_EQUAL_HEX8_MESSAGE(margin_msb, val_pin_event_msb(p),
                                               "A8 and A10 hold until /CE rises (tA10HEH, tA10LEH)");
                in_margin_pulse = false;
                after_margin_pulse = true;
                t_ce_rise = t;
            }
        });
    TEST_ASSERT_EQUAL_HEX16_MESSAGE(0, end_route & (CTRL_VPP_A9_ENABLE | CTRL_VPE_ENABLE),
                                    "A9 and VPP end at logic level");
    return n;
}

static const uint8_t VAL_MARGIN_BLOCK[8] = { 0x3C, 0x55, 0xAA, 0x0F, 0x11, 0x22, 0x44, 0x88 };

void test_margin_mode_is_set_before_the_first_pulse_and_reset_after_the_last(void) {
    firestarter_handle_t h = make_margin_write_handle(0x07, 28);
    drive_margin_write(&h, VAL_MARGIN_BLOCK, 8, 0xFF);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code, "the block must converge");

    char seq[32] = {};
    const int n = val_margin_pulse_sequence(seq, 31);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("SPPPPPPPPR", seq,
        "one SET pulse, the eight program pulses with A9 at logic level, one RESET pulse");
    TEST_ASSERT_EQUAL(10, n);
}

void test_margin_mode_is_set_once_for_a_block_of_two_passes(void) {
    firestarter_handle_t h = make_margin_write_handle(0x08, 32);
    drive_margin_write(&h, VAL_MARGIN_BLOCK, 8, 3);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code, "the block must converge");

    char seq[32] = {};
    val_margin_pulse_sequence(seq, 31);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("SPPPPPPPPPR", seq,
        "the second pass of byte 3 is in the same MARGIN MODE: one SET, nine pulses, one RESET");
}

void test_margin_mode_flag_has_no_effect_on_the_0x0B_row(void) {
    firestarter_handle_t h = make_margin_write_handle(0x0B, 24);
    drive_margin_write(&h, VAL_MARGIN_BLOCK, 8, 0xFF);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code, "the block must converge");

    char seq[32] = {};
    val_margin_pulse_sequence(seq, 31);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("PPPPPPPP", seq, "no SET and no RESET pulse on 0x0B");
}

void test_write_without_margin_flag_sends_no_margin_pulse(void) {
    firestarter_handle_t h = make_margin_write_handle(0x07, 28);
    h.ctrl_flags &= (uint16_t)~FLAG_MARGIN_MODE;
    drive_margin_write(&h, VAL_MARGIN_BLOCK, 8, 0xFF);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code, "the block must converge");

    char seq[32] = {};
    val_margin_pulse_sequence(seq, 31);
    TEST_ASSERT_EQUAL_STRING("PPPPPPPP", seq);
}

/* ═══════════════════════════════════════════════════════════════════════
 * FLAG_CE_PULSE_HIGH on 0x0B (2716.pdf p.2 Table 1, p.6 A.C. Programming):
 * CE/PGM is low between the pulses (Program Inhibit with /OE high) and while
 * VPP switches. Each pulse is CE/PGM high for the pulse width with /OE high.
 * ═══════════════════════════════════════════════════════════════════════ */

/* Under MEM_UTIL_DELAY_US_MAX: the pin log records a delay in us, not in ms. */
#define VAL_CE_PULSE_US 10000u

struct val_ce_pulse_result_t {
    int pulses;          /* /CE rises with VPP on */
    int vpp_switches;    /* VPE route changes */
    int ce_high_switch;  /* VPE route changes with /CE high */
    int oe_low_pulse;    /* pulses with /OE low at any time */
    unsigned long min_width, max_width;
};

static firestarter_handle_t make_ce_pulse_handle(uint32_t protocol, uint8_t pins, uint16_t flags) {
    firestarter_handle_t h = make_write_handle();
    h.protocol = protocol;
    h.pins = pins;
    h.pulse_delay = VAL_CE_PULSE_US;
    h.ctrl_flags |= flags;
    return h;
}

/* Replays the log. A /CE rise with VPP on starts a pulse, the next /CE fall
 * ends it. /CE and /OE start high, as memory_get_data leaves them. */
static val_ce_pulse_result_t val_ce_pulse_replay(void) {
    val_ce_pulse_result_t r = {0, 0, 0, 0, ~0UL, 0};
    bool ce_high = true, oe_high = true, in_pulse = false, oe_fell = false;
    unsigned long t_rise = 0;
    val_replay(
        [&](rurp_register_t bits, bool, rurp_register_t before, rurp_register_t route, unsigned long) {
            if ((bits & CTRL_VPE_ENABLE) && ((before ^ route) & CTRL_VPE_ENABLE)) {
                r.vpp_switches++;
                if (ce_high) r.ce_high_switch++;
            }
        },
        [&](int p, uint8_t pin, rurp_register_t route, unsigned long t) {
            const bool high = val_pin_event_state(p) != 0;
            if (pin == OUTPUT_ENABLE) {
                oe_high = high;
                if (in_pulse && !high) oe_fell = true;
            } else if (pin == CHIP_ENABLE) {
                if (high && !ce_high && (route & CTRL_VPE_ENABLE)) {
                    in_pulse = true;
                    oe_fell = !oe_high;
                    t_rise = t;
                    r.pulses++;
                } else if (!high && ce_high && in_pulse) {
                    const unsigned long w = t - t_rise;
                    if (w < r.min_width) r.min_width = w;
                    if (w > r.max_width) r.max_width = w;
                    if (oe_fell) r.oe_low_pulse++;
                    in_pulse = false;
                }
                ce_high = high;
            }
        });
    return r;
}

void test_ce_pulse_high_pulses_ce_high_with_oe_high_and_switches_vpp_with_ce_low(void) {
    firestarter_handle_t h = make_ce_pulse_handle(0x0B, 24, FLAG_CE_PULSE_HIGH);
    drive_margin_write(&h, VAL_MARGIN_BLOCK, 8, 0xFF);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code, "the block must converge");

    const val_ce_pulse_result_t r = val_ce_pulse_replay();
    TEST_ASSERT_EQUAL_MESSAGE(8, r.pulses, "one CE/PGM high pulse per byte");
    TEST_ASSERT_GREATER_THAN_MESSAGE(0, r.vpp_switches, "the route goes up and down");
    TEST_ASSERT_EQUAL_MESSAGE(0, r.ce_high_switch, "VPP switches only with CE/PGM low");
    TEST_ASSERT_EQUAL_MESSAGE(0, r.oe_low_pulse, "/OE stays high during each pulse");
    TEST_ASSERT_GREATER_OR_EQUAL_MESSAGE(VAL_CE_PULSE_US, r.min_width, "each pulse is the pulse width");
    TEST_ASSERT_LESS_THAN_MESSAGE(VAL_CE_PULSE_US + 20u, r.max_width, "no pulse is longer");
}

/* Without an active-high pulse the write gives eight /CE low pulses with VPP
 * on, and VPP switches with /CE high. */
static void assert_active_low_pulses(uint32_t protocol, uint8_t pins, uint16_t flags) {
    firestarter_handle_t h = make_ce_pulse_handle(protocol, pins, flags);
    drive_margin_write(&h, VAL_MARGIN_BLOCK, 8, 0xFF);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code, "the block must converge");

    char seq[32] = {};
    val_margin_pulse_sequence(seq, 31);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("PPPPPPPP", seq, "eight /CE low pulses with VPP on");
    TEST_ASSERT_GREATER_THAN_MESSAGE(0, val_ce_pulse_replay().ce_high_switch, "VPP switches with /CE high");
}

void test_0x0B_without_ce_pulse_high_keeps_the_active_low_pulse(void) {
    assert_active_low_pulses(0x0B, 24, 0);
}

void test_ce_pulse_high_has_no_effect_on_0x07(void) {
    assert_active_low_pulses(0x07, 28, FLAG_CE_PULSE_HIGH);
}

void test_margin_mode_is_not_reset_after_a_failed_byte(void) {
    firestarter_handle_t h = make_margin_write_handle(0x07, 28);
    /* Byte 2 never converges: the write stops at max_pulses (FAIL exit of the
     * flowchart, no RESET). */
    val_readback_reset();
    configure_margin(&h);
    for (uint8_t i = 0; i < 4; i++) {
        val_readback_seed(i, VAL_MARGIN_BLOCK[i], (uint8_t)(i == 2 ? 255 : 1));
    }
    h.address = 0;
    h.data_size = 4;
    for (uint8_t i = 0; i < 4; i++) {
        h.data_buffer[i] = (char)VAL_MARGIN_BLOCK[i];
    }
    h.firestarter_operation_main(&h);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code, "byte 2 exhausts max_pulses");
    TEST_ASSERT_FALSE_MESSAGE(val_pin_events_saturated(), "pin event log saturated");

    rurp_register_t route = 0;
    int resets = 0, sets = 0;
    for (int c = 0; c < s_ctrl_call_count && c < VAL_MARGIN_MAX_CTRL; c++) {
        route = s_ctrl_calls[c].state ? (rurp_register_t)(route | s_ctrl_calls[c].bits)
                                      : (rurp_register_t)(route & ~s_ctrl_calls[c].bits);
    }
    for (int p = 0; p < val_pin_event_count(); p++) {
        if (val_pin_event_pin(p) == CHIP_ENABLE && val_pin_event_state(p) == 0) {
            const uint8_t msb = val_pin_event_msb(p);
            if ((msb & VAL_MSB_A8) && (msb & VAL_MSB_A10)) sets++;
            else if (msb & VAL_MSB_A8) resets++;
        }
    }
    TEST_ASSERT_EQUAL_MESSAGE(1, sets, "one SET pulse before the first program pulse");
    TEST_ASSERT_EQUAL_MESSAGE(0, resets, "no RESET pulse after a failed byte");
    TEST_ASSERT_EQUAL_HEX16_MESSAGE(0, route & (CTRL_VPP_A9_ENABLE | CTRL_VPE_ENABLE),
                                    "the write wrapper turns A9 and VPP off on the error exit");
}

/* Pre-flight rail check of a MARGIN MODE write: refused above
 * EPROM_MARGIN_RAIL_MV (12.50 V), also with FLAG_FORCE, before A9 gets the
 * rail. Warned below it. After the rail check, the chip-ID read puts the rail
 * on A9; the part answers with socket_id. */
static firestarter_handle_t margin_preflight(uint16_t rail_mv, uint16_t extra_flags, bool margin,
                                             uint16_t target_mv = 12500,
                                             uint16_t socket_id = VAL_MARGIN_CHIP_ID) {
    firestarter_handle_t h = make_margin_write_handle(0x07, 28);
    h.ctrl_flags |= extra_flags;
    h.vpp_mv = target_mv;
    if (!margin) {
        h.ctrl_flags &= (uint16_t)~FLAG_MARGIN_MODE;
    }
    val_set_voltage_mv(rail_mv);
    configure_margin(&h);
    val_seed_chip_id(socket_id);
    h.firestarter_operation_init(&h);
    val_set_voltage_mv(12000);
    if (h.response_code == RESPONSE_CODE_ERROR && socket_id == VAL_MARGIN_CHIP_ID) {
        for (int c = 0; c < s_ctrl_call_count && c < VAL_MARGIN_MAX_CTRL; c++) {
            TEST_ASSERT_FALSE_MESSAGE((s_ctrl_calls[c].bits & CTRL_VPP_A9_ENABLE) && s_ctrl_calls[c].state,
                                      "a refused rail never gets onto A9");
        }
    }
    return h;
}

/* True when the operation sent a frame with this ID. */
static bool val_frame_sent(uint8_t id) {
    std::vector<uint8_t> ids;
    captured_frame_ids(&ids);
    return ids_contains(ids, id);
}

static void val_capture_frames(void) {
    capture_serial_writes();
    captured_frames.clear();
}

/* On a part without MARGIN MODE, SET and RESET are program pulses. A wrong
 * part in the socket stops a margin-mode write also with FLAG_FORCE. */
void test_margin_write_stops_on_a_chip_id_mismatch_also_with_force(void) {
    val_capture_frames();
    firestarter_handle_t h = margin_preflight(12500, FLAG_FORCE, true, 12500, 0x208D);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_TRUE(val_frame_sent((uint8_t)MSG_ERR_CHIP_ID_MISMATCH));
    TEST_ASSERT_FALSE(val_frame_sent((uint8_t)MSG_WARN_CHIP_ID_MISMATCH));
}

void test_write_without_margin_mode_warns_on_a_chip_id_mismatch_with_force(void) {
    val_capture_frames();
    firestarter_handle_t h = margin_preflight(12500, FLAG_FORCE, false, 12500, 0x208D);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_WARNING, h.response_code);
    TEST_ASSERT_TRUE(val_frame_sent((uint8_t)MSG_WARN_CHIP_ID_MISMATCH));
}

void test_margin_write_runs_after_a_matching_chip_id(void) {
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, margin_preflight(12500, FLAG_FORCE, true).response_code);
}

void test_margin_write_without_a_chip_id_is_refused(void) {
    firestarter_handle_t h = make_margin_write_handle(0x07, 28);
    h.chip_id = 0;
    configure_memory(&h);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_NULL(h.firestarter_operation_init);
    TEST_ASSERT_NULL(h.firestarter_operation_main);

    firestarter_handle_t r = make_margin_write_handle(0x07, 28);
    r.chip_id = 0;
    r.cmd = CMD_READ;
    configure_memory(&r);
    TEST_ASSERT_NOT_EQUAL(RESPONSE_CODE_ERROR, r.response_code);
}

void test_margin_preflight_refuses_a_rail_above_12500_without_force(void) {
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, margin_preflight(12510, 0, true).response_code);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, margin_preflight(12501, 0, true).response_code);
}

void test_margin_preflight_warns_on_a_rail_above_12500_with_force(void) {
    val_capture_frames();
    firestarter_handle_t h = margin_preflight(12510, FLAG_FORCE, true);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_WARNING, h.response_code);
    TEST_ASSERT_TRUE(val_frame_sent((uint8_t)MSG_WARN_VPP_HIGH_MV));
    TEST_ASSERT_FALSE(val_frame_sent((uint8_t)MSG_ERR_VPP_HIGH_MV));
}

void test_margin_preflight_accepts_12500_and_warns_below_it(void) {
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, margin_preflight(12500, 0, true).response_code);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_WARNING, margin_preflight(12490, 0, true).response_code);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_WARNING, margin_preflight(12499, 0, true).response_code);
}

void test_margin_preflight_edge_does_not_follow_the_host_target(void) {
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, margin_preflight(13000, 0, true, 13000).response_code);
}

void test_preflight_without_margin_flag_keeps_the_normal_window(void) {
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, margin_preflight(12900, 0, false).response_code);
}

/* ═══════════════════════════════════════════════════════════════════════
 * The waits around the program pulse. tDH 2 us: the data and the address
 * hold after /CE rises (2764A p.8, M27C512 p.16 Table 13). tVR 2 us: /CE
 * falls for a read 2 us after VPP falls (M27C512 p.16 tVPLEL, W27C512 p.7).
 * tVS 2 us: VPP rises 2 us after /CE rises (W27C512 p.7).
 * ═══════════════════════════════════════════════════════════════════════ */

#define VAL_T_DH_US 2u
#define VAL_T_VR_US 2u
#define VAL_T_VS_US 2u

/* The delay after event `rise` before the next data-bus write or latch
 * write. */
static unsigned long val_bus_quiet_us(int rise) {
    unsigned long us = 0;
    const int reg = val_pin_event_reg_index(rise);
    for (int i = rise + 1; i < val_pin_event_count(); i++) {
        if (val_pin_event_reg_index(i) != reg || val_pin_event_pin(i) == VAL_DATA_BUS_EVENT) {
            return us;
        }
        if (val_pin_event_pin(i) == VAL_DELAY_EVENT) {
            us += val_pin_event_us(i);
        }
    }
    return us;
}

void test_write_keeps_tdh_tvr_and_tvs_around_each_pulse(void) {
    firestarter_handle_t h = make_write_handle();
    drive_margin_write(&h, VAL_MARGIN_BLOCK, 8, 3);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code, "the block must converge");

    unsigned long t_ce_rise = 0, t_vpe_off = 0;
    bool vpe_fell = false;
    int dh = 0, vr = 0, vs = 0;
    val_replay(
        [&](rurp_register_t bits, bool state, rurp_register_t before, rurp_register_t, unsigned long t) {
            if ((bits & CTRL_VPE_ENABLE) && state && !(before & CTRL_VPE_ENABLE)) {
                TEST_ASSERT_GREATER_OR_EQUAL_MESSAGE(VAL_T_VS_US, t - t_ce_rise, "tVS: VPP rose too soon after /CE rose");
                vs++;
            }
            if ((bits & CTRL_VPE_ENABLE) && !state && (before & CTRL_VPE_ENABLE)) {
                t_vpe_off = t;
                vpe_fell = true;
            }
        },
        [&](int p, uint8_t pin, rurp_register_t route, unsigned long t) {
            if (pin == CHIP_ENABLE && val_pin_event_state(p) == 0) {
                if (vpe_fell) {
                    TEST_ASSERT_GREATER_OR_EQUAL_MESSAGE(VAL_T_VR_US, t - t_vpe_off, "tVR: /CE fell too soon after VPP fell");
                    vr++;
                    vpe_fell = false;
                }
            } else if (pin == CHIP_ENABLE) {
                t_ce_rise = t;
                if (route & CTRL_VPE_ENABLE) {
                    TEST_ASSERT_GREATER_OR_EQUAL_MESSAGE(VAL_T_DH_US, val_bus_quiet_us(p),
                        "tDH: the bus changed too soon after the program pulse");
                    dh++;
                }
            }
        });
    TEST_ASSERT_EQUAL_MESSAGE(9, dh, "non-vacuity: eight pulses, then one more for byte 3");
    TEST_ASSERT_EQUAL_MESSAGE(2, vs, "non-vacuity: two pulse passes");
    TEST_ASSERT_GREATER_OR_EQUAL_MESSAGE(2, vr, "non-vacuity: a read after each pulse pass");
}


/* ---- The datasheet programming algorithms (FLAG_ALGORITHM_MASK) -------- */

/* The program pulses (/CE low with /OE high and VPP on): their widths in us,
 * in order, and the shortest time from the end of a program pulse to the
 * next /OE fall. A /CE low with /OE low is a read. delay() goes to the event
 * log too, as a delay of ms * 1000 us. */
static int val_program_pulses(uint32_t* widths, int max, unsigned long* min_to_oe) {
    unsigned long t_start = 0, t_end = 0;
    bool in_pulse = false, after_pulse = false, oe_low = false;
    int n = 0;
    *min_to_oe = ~0UL;
    val_replay(
        [](rurp_register_t, bool, rurp_register_t, rurp_register_t, unsigned long) {},
        [&](int p, uint8_t pin, rurp_register_t route, unsigned long t) {
            if (pin == CHIP_ENABLE && val_pin_event_state(p) == 0) {
                in_pulse = !oe_low && (route & (CTRL_VPE_ENABLE | CTRL_VPP_P1_ENABLE));
                t_start = t;
            } else if (pin == CHIP_ENABLE) {
                if (in_pulse) {
                    in_pulse = false;
                    if (n < max) widths[n] = (uint32_t)(t - t_start);
                    n++;
                    t_end = t;
                    after_pulse = true;
                }
            } else if (pin == OUTPUT_ENABLE && val_pin_event_state(p) == 0) {
                oe_low = true;
                in_pulse = false; /* a read */
                if (after_pulse) {
                    if (t - t_end < *min_to_oe) *min_to_oe = t - t_end;
                    after_pulse = false;
                }
            } else if (pin == OUTPUT_ENABLE) {
                oe_low = false;
            }
        });
    return n;
}

static firestarter_handle_t make_algorithm_write_handle(uint16_t code) {
    firestarter_handle_t h = make_write_handle();
    h.pulse_delay = 1000;
    h.ctrl_flags |= (uint16_t)(code << FLAG_ALGORITHM_SHIFT);
    return h;
}

/* Writes n bytes of VAL_MARGIN_BLOCK. Byte i verifies after pulses[i]
 * program pulses: the stub counts reads, and the first read is the skip
 * check before any pulse. */
static void drive_algorithm_write(firestarter_handle_t* h, uint8_t n, const uint8_t* pulses) {
    val_readback_reset();
    for (uint8_t i = 0; i < n; i++) {
        val_readback_seed(i, VAL_MARGIN_BLOCK[i], pulses[i]);
    }
    configure_margin(h);
    When(Method(ArduinoFake(), delay)).AlwaysDo([](unsigned long ms) { val_pin_event_record_delay((unsigned int)(ms * 1000UL)); });
    h->address = 0;
    h->data_size = n;
    for (uint8_t i = 0; i < n; i++) {
        h->data_buffer[i] = (char)VAL_MARGIN_BLOCK[i];
    }
    h->firestarter_operation_main(h);
    TEST_ASSERT_FALSE_MESSAGE(val_pin_events_saturated(), "pin event log saturated");
    TEST_ASSERT_LESS_OR_EQUAL_MESSAGE(VAL_MARGIN_MAX_CTRL, s_ctrl_call_count, "control call log saturated");
}

/* 2764A p.5: a byte that verifies after X pulses gets one pulse of 3X ms. */
void test_algorithm_x25_3x_overprograms_3x_after_the_verify(void) {
    firestarter_handle_t h = make_algorithm_write_handle(EPROM_ALGORITHM_X25_3X);
    const uint8_t pulses[2] = {1, 2};
    drive_algorithm_write(&h, 2, pulses);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    uint32_t w[8];
    unsigned long to_oe;
    const int n = val_program_pulses(w, 8, &to_oe);
    /* pass 1: both; byte 0 verifies -> 3 ms; pass 2: byte 1; verifies -> 6 ms */
    TEST_ASSERT_EQUAL_INT(5, n);
    TEST_ASSERT_EQUAL_UINT32(1000, w[0]);
    TEST_ASSERT_EQUAL_UINT32(1000, w[1]);
    TEST_ASSERT_EQUAL_UINT32(3000, w[2]);
    TEST_ASSERT_EQUAL_UINT32(1000, w[3]);
    TEST_ASSERT_EQUAL_UINT32(6000, w[4]);
}

/* MBM27128 Quick Pro: one pulse of 1X ms. */
void test_algorithm_x20_1x_overprograms_1x_after_the_verify(void) {
    firestarter_handle_t h = make_algorithm_write_handle(EPROM_ALGORITHM_X20_1X);
    const uint8_t pulses[1] = {3};
    drive_algorithm_write(&h, 1, pulses);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    uint32_t w[8];
    unsigned long to_oe;
    TEST_ASSERT_EQUAL_INT(4, val_program_pulses(w, 8, &to_oe));
    TEST_ASSERT_EQUAL_UINT32(3000, w[3]);
}

/* M5L2764K p.7: at X = 15 one pulse of 4 x 15 ms, then a verify that passes. */
void test_algorithm_x15_4x_overprograms_at_the_limit_then_verifies(void) {
    firestarter_handle_t h = make_algorithm_write_handle(EPROM_ALGORITHM_X15_4X);
    const uint8_t pulses[1] = {16}; /* verifies after the overprogram pulse */
    drive_algorithm_write(&h, 1, pulses);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    uint32_t w[20];
    unsigned long to_oe;
    TEST_ASSERT_EQUAL_INT(16, val_program_pulses(w, 20, &to_oe));
    TEST_ASSERT_EQUAL_UINT32(1000, w[14]);
    TEST_ASSERT_EQUAL_UINT32(60000, w[15]);
}

/* M5L2764K p.7: a byte that fails the verify after the overprogram pulse at
 * X = 15 ends the write. */
void test_algorithm_x15_4x_fails_after_the_limit_pulse(void) {
    firestarter_handle_t h = make_algorithm_write_handle(EPROM_ALGORITHM_X15_4X);
    const uint8_t pulses[1] = {255};
    drive_algorithm_write(&h, 1, pulses);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    uint32_t w[20];
    unsigned long to_oe;
    TEST_ASSERT_EQUAL_INT(16, val_program_pulses(w, 20, &to_oe));
    TEST_ASSERT_EQUAL_UINT32(60000, w[15]);
    TEST_ASSERT_EQUAL_UINT8(17, val_readback_read_count(0)); /* the skip check, 15 verifies, one after the limit pulse */
}

/* Code 0: the row default, 25 pulses and no overprogram pulse. */
void test_algorithm_code_0_keeps_the_row_default(void) {
    firestarter_handle_t h = make_algorithm_write_handle(0);
    const uint8_t pulses[2] = {1, 2};
    drive_algorithm_write(&h, 2, pulses);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    uint32_t w[8];
    unsigned long to_oe;
    TEST_ASSERT_EQUAL_INT(3, val_program_pulses(w, 8, &to_oe));
    TEST_ASSERT_EQUAL_UINT32(1000, w[2]);
}

/* M5L2764K p.5 tOES 20 us; MBM27128 p.4-21 TPHDZ + TDZGL 50 us. A part with
 * its own VPP pin verifies with VPP still on, so no route settle comes
 * between the pulse and the read. */
void test_verify_read_waits_after_the_pulse(void) {
    firestarter_handle_t h = make_algorithm_write_handle(EPROM_ALGORITHM_X25_3X);
    h.bus_config.vpp_line = VPP_P1_28_DIP;
    const uint8_t pulses[2] = {1, 2};
    drive_algorithm_write(&h, 2, pulses);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    uint32_t w[8];
    unsigned long to_oe;
    TEST_ASSERT_EQUAL_INT(5, val_program_pulses(w, 8, &to_oe));
    TEST_ASSERT_TRUE_MESSAGE(to_oe != ~0UL, "non-vacuity: a read after a pulse");
    TEST_ASSERT_GREATER_OR_EQUAL_MESSAGE(50, to_oe, "pulse end to /OE low");
}

/* Other protocols ignore the algorithm flags. */
void test_algorithm_flags_are_ignored_on_0x0b(void) {
    firestarter_handle_t h = make_algorithm_write_handle(EPROM_ALGORITHM_X15_4X);
    h.protocol = 0x0B;
    h.pins = 24;
    const uint8_t pulses[1] = {1};
    drive_algorithm_write(&h, 1, pulses);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    uint32_t w[8];
    unsigned long to_oe;
    TEST_ASSERT_EQUAL_INT(1, val_program_pulses(w, 8, &to_oe));
}

int main(int argc, char** argv) {
    (void)argc; (void)argv;
    UNITY_BEGIN();

    RUN_TEST(test_p1_vpp_remap_only_drives_logic_outputs_high_during_safe_reads);
    RUN_TEST(test_remap_follows_the_line_map_where_a17_moves_to_line_20);
    RUN_TEST(test_remap_follows_the_line_map_with_no_straight_line);
    RUN_TEST(test_remap_follows_the_line_map_with_a_static_high_line);
    RUN_TEST(test_remap_keeps_a_static_high_line_high_where_an_address_line_lands_on_it);
    RUN_TEST(test_remap_passes_16_bits_through_without_address_lines);
    RUN_TEST(test_remap_of_a_new_command_does_not_reuse_the_last_commands_lines);

    /* POSITIVE: write + init path enables VPP regulator, one test per protocol */

    /* NEGATIVE CONTROL: configure-only (CMD_READ, no init) — no VPP bits set */
    RUN_TEST(test_eprom_0x07_dispatches_to_eprom);
    RUN_TEST(test_eprom_0x08_dispatches_to_eprom);
    RUN_TEST(test_eprom_0x0B_dispatches_to_eprom);

    /* WRITE-CADENCE INVARIANT -- the per-pass route-assert law. See the
     * block comment above these two cases. */
    RUN_TEST(test_writeperf_route_is_asserted_once_per_pass_not_once_per_byte);
    RUN_TEST(test_writeperf_route_assert_count_tracks_passes_not_pulses);
    RUN_TEST(test_skip_final_verify_drops_only_the_final_pass);
    RUN_TEST(test_write_programs_a_block_one_group_at_a_time);

    /* Control: the address-keyed shadow model is not aliased modulo 16 like
     * the 16-slot model. */
    RUN_TEST(test_shadow_seed_is_address_keyed_not_modulo_aliased);

    /* Write-init performs no blank check. */
    RUN_TEST(test_write_init_performs_no_blank_check_at_all);
    RUN_TEST(test_write_init_no_longer_refuses_when_target_region_is_non_blank);

    /* Erase pulse pins and Smart Erase verify. */
    RUN_TEST(test_erase_pulse_on_ce_has_data_high_and_address_low);
    RUN_TEST(test_erase_pulse_on_a_pgm_row_is_on_ce_with_pgm_low);
    RUN_TEST(test_erase_verify_reads_every_byte_after_the_pulse);
    RUN_TEST(test_erase_gives_one_more_pulse_for_a_failed_byte);
    RUN_TEST(test_erase_fails_after_twenty_pulses);
    RUN_TEST(test_erase_verify_keeps_vpp_only_on_a_part_with_its_own_vpp_pin);
    RUN_TEST(test_write_init_stops_when_the_erase_fails);
    RUN_TEST(test_erase_sends_a_keep_alive_line_with_ce_high);
    RUN_TEST(test_erase_sends_no_keep_alive_line_inside_the_interval);

    /* MARGIN MODE SET and RESET around the program pulses of a block. */
    RUN_TEST(test_margin_mode_is_set_before_the_first_pulse_and_reset_after_the_last);
    RUN_TEST(test_margin_mode_is_set_once_for_a_block_of_two_passes);
    RUN_TEST(test_margin_mode_flag_has_no_effect_on_the_0x0B_row);
    RUN_TEST(test_ce_pulse_high_pulses_ce_high_with_oe_high_and_switches_vpp_with_ce_low);
    RUN_TEST(test_0x0B_without_ce_pulse_high_keeps_the_active_low_pulse);
    RUN_TEST(test_ce_pulse_high_has_no_effect_on_0x07);
    RUN_TEST(test_write_without_margin_flag_sends_no_margin_pulse);
    RUN_TEST(test_margin_mode_is_not_reset_after_a_failed_byte);
    RUN_TEST(test_margin_preflight_refuses_a_rail_above_12500_without_force);
    RUN_TEST(test_margin_preflight_warns_on_a_rail_above_12500_with_force);
    RUN_TEST(test_margin_preflight_accepts_12500_and_warns_below_it);
    RUN_TEST(test_margin_preflight_edge_does_not_follow_the_host_target);
    RUN_TEST(test_margin_write_stops_on_a_chip_id_mismatch_also_with_force);
    RUN_TEST(test_write_without_margin_mode_warns_on_a_chip_id_mismatch_with_force);
    RUN_TEST(test_margin_write_runs_after_a_matching_chip_id);
    RUN_TEST(test_margin_write_without_a_chip_id_is_refused);
    RUN_TEST(test_write_keeps_tdh_tvr_and_tvs_around_each_pulse);
    RUN_TEST(test_preflight_without_margin_flag_keeps_the_normal_window);
    RUN_TEST(test_algorithm_x25_3x_overprograms_3x_after_the_verify);
    RUN_TEST(test_algorithm_x20_1x_overprograms_1x_after_the_verify);
    RUN_TEST(test_algorithm_x15_4x_overprograms_at_the_limit_then_verifies);
    RUN_TEST(test_algorithm_x15_4x_fails_after_the_limit_pulse);
    RUN_TEST(test_algorithm_code_0_keeps_the_row_default);
    RUN_TEST(test_verify_read_waits_after_the_pulse);
    RUN_TEST(test_algorithm_flags_are_ignored_on_0x0b);

    return UNITY_END();
}
