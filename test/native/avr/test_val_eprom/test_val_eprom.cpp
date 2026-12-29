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
     * minimal and the cases deterministic. */
    When(Method(ArduinoFake(), delayMicroseconds)).AlwaysReturn();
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

/* ─── Helper: scan recording for CONTROL_REGISTER writes with VPP bit set ─── */
static bool recording_has_vpp_enable(uint8_t vpp_bit) {
    for (int i = 0; i < bus_recording_count(); i++) {
        if (recorded_reg(i) == CONTROL_REGISTER &&
            (recorded_data(i) & vpp_bit)) {
            return true;
        }
    }
    return false;
}

/* ─── POSITIVE tests: CMD_WRITE + init → VPP regulator must fire ─────────── */

/* Configures a CMD_WRITE for `protocol`, runs its init, and asserts that the
 * init records CTRL_VPP_REGULATOR_ENABLE in the CTL register. */
static void check_write_enables_vpp(uint32_t protocol) {
    char msg[96];
    firestarter_handle_t h = make_handle(protocol, CMD_WRITE);
    configure_memory(&h);
    snprintf(msg, sizeof(msg), "configure_memory must not error on protocol 0x%02X CMD_WRITE",
             (unsigned)protocol);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code, msg);
    if (h.firestarter_operation_init) {
        h.firestarter_operation_init(&h);
    }
    snprintf(msg, sizeof(msg),
             "configure_eprom 0x%02X write must record CTRL_VPP_REGULATOR_ENABLE in CTL register",
             (unsigned)protocol);
    TEST_ASSERT_TRUE_MESSAGE(recording_has_vpp_enable(CTRL_VPP_REGULATOR_ENABLE), msg);
}

/* Protocol 0x07 (EPROM_STD): write init must enable CTRL_VPP_REGULATOR_ENABLE. */
void test_eprom_0x07_write_enables_vpp_regulator(void) {
    check_write_enables_vpp(0x07);
}

/* Protocol 0x08 (EPROM_QUICK): same mechanism as 0x07. */
void test_eprom_0x08_write_enables_vpp_regulator(void) {
    check_write_enables_vpp(0x08);
}

/* Protocol 0x0B (EPROM_LEGACY): direct VPE path — CTRL_VPP_REGULATOR_ENABLE only. */
void test_eprom_0x0B_write_enables_vpp_regulator(void) {
    check_write_enables_vpp(0x0B);
}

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
 * The erase pulse and the verify read, at pin level.
 *
 * The erase pulse of a row with a /PGM line (rw_line) is on /PGM, inside a
 * window where /CE is already low (SST27SF010: TCES, TCEH). A row with its
 * own VPP pin reads the per-pulse verify with VPP at the program level
 * (M27C1001 p.9 §2.5, 2764A p.5: Program Verify row).
 *
 * The fixture is the DIP28_2764 pin map: A0-A12 on bus lines 0-12, /PGM on
 * line 14 (bit 6 of the MSB register), VPP on line 15 (VPP_P1_28_DIP).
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

#define VAL_PGM_LINE 14
#define VAL_PGM_MSB_BIT ((uint8_t)(1u << (VAL_PGM_LINE - 8)))

static firestarter_handle_t make_pgm_write_handle(uint8_t rw_line) {
    firestarter_handle_t h = make_write_handle();
    h.bus_config = pin_map({ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 }, rw_line, VPP_P1_28_DIP);
    h.mem_size = 0x2000;
    return h;
}

/* The shared stub's rurp_read_from_register returns 0, so a set_address()
 * after a route switch records a control register without the route bits.
 * The route state therefore comes from the set_control_register calls: each
 * call that switches CTRL_VPE_ENABLE is logged with the number of register
 * writes recorded before it. */
#define VAL_MAX_ROUTE_EVENTS 64
static void (*s_set_control_register)(firestarter_handle_t*, rurp_register_t, bool);
static int s_route_event_count = 0;
static int s_route_event_index[VAL_MAX_ROUTE_EVENTS];
static bool s_route_event_state[VAL_MAX_ROUTE_EVENTS];

static void logging_set_control_register(firestarter_handle_t* h, rurp_register_t bit, bool state) {
    if ((bit & CTRL_VPE_ENABLE) && s_route_event_count < VAL_MAX_ROUTE_EVENTS) {
        s_route_event_index[s_route_event_count] = bus_recording_count();
        s_route_event_state[s_route_event_count] = state;
        s_route_event_count++;
    }
    s_set_control_register(h, bit, state);
}

static bool route_on_before(int reg_index) {
    bool on = false;
    for (int k = 0; k < s_route_event_count && s_route_event_index[k] < reg_index; k++) {
        on = s_route_event_state[k];
    }
    return on;
}

static void start_pgm_recording(firestarter_handle_t* h) {
    configure_memory(h);
    s_set_control_register = h->firestarter_set_control_register;
    h->firestarter_set_control_register = logging_set_control_register;
    s_route_event_count = 0;
    clear_bus_recording();
    val_pin_events_clear();
}

static void drive_pgm_write(firestarter_handle_t* h, const uint8_t* block, uint8_t n) {
    start_pgm_recording(h);
    h->address = 0;
    h->data_size = n;
    for (uint8_t i = 0; i < n; i++) {
        h->data_buffer[i] = (char)block[i];
    }
    h->firestarter_operation_main(h);
}

struct ce_windows_t {
    int program;    // windows in which /PGM is low at some time
    int read;       // all other windows
    int read_vpp;   // read windows with the program route on
};

/* Walks every /CE-low window and checks the rules that apply to all of them:
 * the address and the control register do not change in a window. With a
 * /PGM line (has_pgm), a window with /PGM low is a program window, and /OE is
 * high in it. With pulse_on_pgm the window also opens and closes with /PGM
 * high. Without a /PGM line, bit 6 of the MSB register is not /PGM, so every
 * window counts as a read. */
static ce_windows_t check_ce_windows(bool has_pgm, bool pulse_on_pgm) {
    TEST_ASSERT_FALSE_MESSAGE(val_recording_saturated(), "register recorder saturated");
    TEST_ASSERT_FALSE_MESSAGE(val_pin_events_saturated(), "pin event recorder saturated");
    TEST_ASSERT_LESS_THAN_MESSAGE(VAL_MAX_ROUTE_EVENTS, s_route_event_count, "route event log saturated");
    ce_windows_t w = { 0, 0, 0 };
    int oe = -1;
    for (int i = 0; i < val_pin_event_count(); i++) {
        if (val_pin_event_pin(i) == OUTPUT_ENABLE) {
            oe = val_pin_event_state(i);
            continue;
        }
        if (val_pin_event_pin(i) != CHIP_ENABLE || val_pin_event_state(i) != 0) {
            continue;
        }
        int j = i + 1;
        while (j < val_pin_event_count() &&
               !(val_pin_event_pin(j) == CHIP_ENABLE && val_pin_event_state(j) == 1)) {
            j++;
        }
        TEST_ASSERT_LESS_THAN_MESSAGE(val_pin_event_count(), j, "/CE went low and never came back high");

        const uint8_t lsb = val_pin_event_lsb(i);
        const uint8_t msb = val_pin_event_msb(i);
        const rurp_register_t ctrl = val_pin_event_control(i);
        bool pgm_low = has_pgm && (msb & VAL_PGM_MSB_BIT) == 0;
        for (int r = val_pin_event_reg_index(i); r < val_pin_event_reg_index(j); r++) {
            const rurp_register_t d = recorded_data(r);
            if (recorded_reg(r) == LEAST_SIGNIFICANT_BYTE) {
                TEST_ASSERT_EQUAL_HEX8_MESSAGE(lsb, (uint8_t)d, "the address changed while /CE was low");
            } else if (recorded_reg(r) == MOST_SIGNIFICANT_BYTE) {
                TEST_ASSERT_EQUAL_HEX8_MESSAGE(msb & ~VAL_PGM_MSB_BIT, (uint8_t)d & ~VAL_PGM_MSB_BIT,
                    "the address changed while /CE was low");
                if (has_pgm && (d & VAL_PGM_MSB_BIT) == 0) {
                    pgm_low = true;
                }
            } else if (recorded_reg(r) == CONTROL_REGISTER) {
                TEST_ASSERT_EQUAL_HEX32_MESSAGE(ctrl, d, "the control register changed while /CE was low");
            }
        }

        if (pgm_low) {
            w.program++;
            TEST_ASSERT_EQUAL_MESSAGE(1, oe, "/OE must be high for the program pulse");
            if (pulse_on_pgm) {
                TEST_ASSERT_TRUE_MESSAGE(msb & VAL_PGM_MSB_BIT,
                    "/CE fell with /PGM already low: the pulse began on /CE, not on /PGM");
                TEST_ASSERT_TRUE_MESSAGE(val_pin_event_msb(j) & VAL_PGM_MSB_BIT,
                    "/CE rose before /PGM: the pulse ended on /CE, not on /PGM");
            }
        } else {
            w.read++;
            if (route_on_before(val_pin_event_reg_index(i))) {
                w.read_vpp++;
            }
        }
        i = j;
    }
    return w;
}

/* A row without a /PGM line programs on /CE: each pulse is one /CE window,
 * and the address does not change in a window. */
void test_row_without_pgm_line_pulses_on_ce(void) {
    const uint8_t block[2] = { 0x3C, 0x55 };
    firestarter_handle_t h = make_pgm_write_handle(0xFF);
    val_readback_reset();
    val_readback_seed(0, block[0], 1);
    val_readback_seed(1, block[1], 1);
    drive_pgm_write(&h, block, 2);

    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code, "the block must converge");
    ce_windows_t w = check_ce_windows(false, false);
    /* 2 first reads, 2 pulses, 2 verify reads, 2 final verify reads. */
    TEST_ASSERT_EQUAL_MESSAGE(8, w.read, "every read and every /CE program pulse is one window");
}

/* VPP on its own pin (VPP_P1_28_DIP): the route goes up once for the group
 * and stays up through every per-pulse verify read. Byte 3 needs two pulses:
 * 8 verify reads after pass 1 and 1 after pass 2 have VPP on. The first scan
 * and the final verify read with the route off. */
void test_own_vpp_pin_row_verifies_each_pulse_with_vpp_on(void) {
    const uint8_t block[8] = { 0x3C, 0x55, 0xAA, 0x0F, 0x11, 0x22, 0x44, 0x88 };
    firestarter_handle_t h = make_pgm_write_handle(VAL_PGM_LINE);
    val_readback_reset();
    for (uint8_t i = 0; i < 8; i++) {
        val_readback_seed(i, block[i], (uint8_t)(i == 3 ? 2 : 1));
    }
    drive_pgm_write(&h, block, 8);

    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code, "the block must converge");
    TEST_ASSERT_EQUAL_MESSAGE(1, route_assert_count(),
        "the route goes up once for the group, not once for each pulse pass");
    ce_windows_t w = check_ce_windows(true, false);
    TEST_ASSERT_EQUAL_MESSAGE(9, w.program, "8 first pulses and one second pulse for byte 3");
    TEST_ASSERT_EQUAL_MESSAGE(9, w.read_vpp, "each per-pulse verify read has VPP on");
    TEST_ASSERT_EQUAL_MESSAGE(25, w.read, "8 first reads, 9 verify reads, 8 final verify reads");

    TEST_ASSERT_FALSE_MESSAGE(route_on_before(bus_recording_count() + 1), "the route is off at the end of the group");
}

/* The erase pulse of a row with a /PGM line is on /PGM too. */
void test_pgm_row_erase_pulse_is_on_pgm(void) {
    firestarter_handle_t h = make_pgm_write_handle(VAL_PGM_LINE);
    h.ctrl_flags = FLAG_CAN_ERASE;
    start_pgm_recording(&h);
    h.firestarter_operation_init(&h);

    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_OK, h.response_code, "the write init must succeed");
    ce_windows_t w = check_ce_windows(true, true);
    TEST_ASSERT_EQUAL_MESSAGE(1, w.program, "one erase pulse");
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

/* Composes the FIRST absolute address seen in the current recording -- the
 * mirror image of rurp_read_data_buffer's backward (latest-write) scan in
 * host_stubs.cpp. Walking forward and taking the EARLIEST occurrence of each
 * register gives the address the very first mem_util_set_address call in
 * this recording targeted. See host_stubs.cpp for why CONTROL_REGISTER
 * holds the top address bits -- no TOP_ADDRESS register exists. */
static uint32_t first_recorded_address(void) {
    uint32_t lsb = 0, msb = 0, top = 0;
    bool have_lsb = false, have_msb = false, have_top = false;
    for (int i = 0; i < bus_recording_count() && !(have_lsb && have_msb && have_top); i++) {
        uint8_t reg = recorded_reg(i);
        if (!have_lsb && reg == LEAST_SIGNIFICANT_BYTE) {
            lsb = recorded_data(i);
            have_lsb = true;
        } else if (!have_msb && reg == MOST_SIGNIFICANT_BYTE) {
            msb = recorded_data(i);
            have_msb = true;
        } else if (!have_top && reg == CONTROL_REGISTER) {
            top = recorded_data(i);
            have_top = true;
        }
    }
    return lsb | (msb << 8) | ((top & 0x07) << 16);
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
    RUN_TEST(test_eprom_0x07_write_enables_vpp_regulator);
    RUN_TEST(test_eprom_0x08_write_enables_vpp_regulator);
    RUN_TEST(test_eprom_0x0B_write_enables_vpp_regulator);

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
    RUN_TEST(test_row_without_pgm_line_pulses_on_ce);
    RUN_TEST(test_own_vpp_pin_row_verifies_each_pulse_with_vpp_on);
    RUN_TEST(test_pgm_row_erase_pulse_is_on_pgm);

    /* Control: the address-keyed shadow model is not aliased modulo 16 like
     * the 16-slot model. */
    RUN_TEST(test_shadow_seed_is_address_keyed_not_modulo_aliased);

    /* Write-init performs no blank check. */
    RUN_TEST(test_write_init_performs_no_blank_check_at_all);
    RUN_TEST(test_write_init_no_longer_refuses_when_target_region_is_non_blank);

    return UNITY_END();
}
