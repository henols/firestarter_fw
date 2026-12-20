/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Shared host-stub implementations for the [env:native] test suites.
 *
 * Inclusion model: this file is `.inc`, not `.cpp` — each suite's
 * `host_stubs.cpp` `#include`s it once with a relative path. There is no
 * shared-TU link step, so multiple test binaries compile their own copy
 * (which is exactly what we want: each binary is a single statically-linked
 * artifact and never sees a sibling suite's stubs).
 *
 * Per-suite opt-outs (define BEFORE including this file):
 *   - HOST_STUBS_CUSTOM_VOLTAGE_MV   — suite provides its own
 *                                      rurp_read_voltage_mv (e.g.,
 *                                      test_flash_intel_vpp mocks it).
 *   - HOST_STUBS_CUSTOM_HW_REVISION  — suite provides its own
 *                                      rurp_get_hardware_revision (e.g.,
 *                                      test_flash_intel_vpp mocks it).
 *   - HOST_STUBS_CUSTOM_VPP_SEAM     — suite provides its own VPP seam
 *                                      (rurp_vpp.h) to model a DAC board.
 *                                      The default is the manual-pot seam.
 *   - HOST_STUBS_CUSTOM_READ_DATA_BUFFER — suite provides its own stateful
 *                                      rurp_read_data_buffer that models chip
 *                                      read-back.
 *   - HOST_STUBS_CUSTOM_REGISTER_IO  — suite provides rurp_write_to_register,
 *                                      rurp_read_from_register and
 *                                      rurp_get_regulator_off_ms (the virtual
 *                                      socket of the test_ds_* suites,
 *                                      _shared/ds_socket.inc).
 *
 * Scope: only compiled into [env:native] via PIO's automatic discovery of
 * files under test/. Production builds (env:uno, env:leonardo) never see
 * this file because their src_filter excludes test/.
 *
 * Behavioural contract: most stubs are no-ops that return 0. The register,
 * bus and timing stubs record calls for suites that assert on hardware side
 * effects. The dispatch suites only verify that configure_memory() routes to
 * the correct configure_*() function.
 */

/* rurp_shield register I/O — the dispatch path's only direct hardware use
 * is mem_util_set_address(handle, 0) -> rurp_write_to_register(...). Stub it
 * so the call resolves and returns.
 * guards above). */

/*
 * (a) Opt-IN: the defining suite's host_stubs.cpp must `#define
 *     HOST_STUBS_REAL_REGISTER_UTILS` BEFORE `#include`-ing this file.
 * (b) Why: it exists so a suite can additionally `#include
 *     "rurp_register_utils.h"` (AFTER this file) and drive production's
 *     real cache-compare elision + latch-strobe sequencing directly,
 *     instead of a hand-maintained replica that can silently drift from
 *     `rurp_write_to_register` / `rurp_internal_write_to_register`.
 * (c) It therefore suppresses exactly the six symbols the real
 *     `rurp_register_utils.h` / `rurp_hw_rev_utils.h` header pair supplies,
 *     so the suite TU does not fail to compile with a redefinition error:
 *     `rurp_write_to_register`, `rurp_read_from_register`,
 *     `rurp_map_ctrl_reg_for_hardware_revision`,
 *     `rurp_get_physical_hardware_revision`,
 *     `rurp_detect_hardware_revision`, `rurp_get_hardware_revision`.
 * (d) The `HARDWARE_REVISION` collision only exists because `[env:native]`
 *     inherits `-D HARDWARE_REVISION` from `[env]`'s `build_flags` — every
 *     native suite TU sees that macro whether or not it cares about
 *     hardware-revision behavior.
 * (e) No existing suite may define this flag — flag off is byte-exact. */

#ifdef HOST_STUBS_REAL_REGISTER_UTILS
/* rurp_write_to_register and rurp_read_from_register come from the REAL
 * include/rurp_register_utils.h, which the suite's host_stubs.cpp includes
 * AFTER this file — so neither may be defined here, and neither may the
 * four HARDWARE_REVISION stubs that rurp_hw_rev_utils.h (pulled in by that
 * header under the inherited -D HARDWARE_REVISION) already defines. */
#define HOST_STUBS_CUSTOM_HW_REVISION_BLOCK
#ifndef HOST_STUBS_REAL_REGISTER_UTILS_OWN_PINS
/* HOST_STUBS_REAL_REGISTER_UTILS_OWN_PINS: the suite supplies
 * rurp_write_data_buffer and rurp_set_control_pin itself (the virtual socket
 * of the test_ds_* suites, _shared/ds_socket.inc), so the strobe recorder
 * below is left out. */
#define HOST_STUBS_MAX_STROBES 512
#define HOST_STUBS_CUSTOM_CONTROL_PIN
#define HOST_STUBS_CUSTOM_DATA_BUFFER

enum { STROBE_KIND_DATA = 1, STROBE_KIND_PIN = 2 };
struct strobe_entry_t {
    uint8_t kind;
    uint8_t pin;
    uint8_t value;
};
static strobe_entry_t s_strobes[HOST_STUBS_MAX_STROBES];
static int s_strobe_count = 0;
static int s_strobe_overflow = 0;

extern "C" void clear_strobes()     { s_strobe_count = 0; s_strobe_overflow = 0; }
extern "C" int  strobe_count()      { return s_strobe_count; }
extern "C" int  strobe_overflowed() { return s_strobe_overflow; }
extern "C" uint8_t strobe_kind(int i)  { return s_strobes[i].kind; }
extern "C" uint8_t strobe_pin(int i)   { return s_strobes[i].pin; }
extern "C" uint8_t strobe_value(int i) { return s_strobes[i].value; }

static void strobe_push(uint8_t kind, uint8_t pin, uint8_t value) {
    if (s_strobe_count < HOST_STUBS_MAX_STROBES) {
        s_strobes[s_strobe_count].kind  = kind;
        s_strobes[s_strobe_count].pin   = pin;
        s_strobes[s_strobe_count].value = value;
        s_strobe_count++;
    } else {
        s_strobe_overflow = 1;  /* tail dropped; prefix stays valid — Pitfall 2 */
    }
}

extern "C" void rurp_write_data_buffer(uint8_t data) {
    strobe_push(STROBE_KIND_DATA, 0, data);
}
extern "C" void rurp_set_control_pin(uint8_t pin, uint8_t state) {
    strobe_push(STROBE_KIND_PIN, pin, state);
}
#endif /* HOST_STUBS_REAL_REGISTER_UTILS_OWN_PINS */
#elif defined(HOST_STUBS_RECORD_BUS)
#include "bus_recording.h"
#ifndef HOST_STUBS_MAX_RECORDING
#define HOST_STUBS_MAX_RECORDING 4096
#endif

struct bus_record_entry_t {
    uint8_t reg;
    rurp_register_t data;
};
static bus_record_entry_t s_bus_recording[HOST_STUBS_MAX_RECORDING];
static int s_bus_recording_count = 0;

/* Data-bus cycles, in a log of their own so the register recording above
 * keeps its meaning. Each entry holds the address and control value that the
 * register writes latched before the cycle. */
struct bus_cycle_entry_t {
    uint8_t kind;
    uint16_t address;
    rurp_register_t control;
    uint8_t data;
};
static bus_cycle_entry_t s_bus_cycles[HOST_STUBS_MAX_RECORDING];
static int s_bus_cycle_count = 0;
static uint8_t s_latched_lsb = 0;
static uint8_t s_latched_msb = 0;
static rurp_register_t s_latched_control = 0;

extern "C" void clear_bus_recording() {
    s_bus_recording_count = 0;
    s_bus_cycle_count = 0;
}
extern "C" int  bus_recording_count() { return s_bus_recording_count; }
extern "C" uint8_t recorded_reg(int i)  { return s_bus_recording[i].reg; }
extern "C" rurp_register_t recorded_data(int i) { return s_bus_recording[i].data; }
extern "C" bool bus_recording_saturated() { return s_bus_recording_count >= HOST_STUBS_MAX_RECORDING; }

extern "C" int bus_cycle_count() { return s_bus_cycle_count; }
extern "C" uint8_t bus_cycle_kind(int i) { return s_bus_cycles[i].kind; }
extern "C" uint16_t bus_cycle_address(int i) { return s_bus_cycles[i].address; }
extern "C" rurp_register_t bus_cycle_control(int i) { return s_bus_cycles[i].control; }
extern "C" uint8_t bus_cycle_data(int i) { return s_bus_cycles[i].data; }

static void bus_cycle_push(uint8_t kind, uint8_t data) {
    if (s_bus_cycle_count < HOST_STUBS_MAX_RECORDING) {
        s_bus_cycles[s_bus_cycle_count].kind = kind;
        s_bus_cycles[s_bus_cycle_count].address = (uint16_t)(((uint16_t)s_latched_msb << 8) | s_latched_lsb);
        s_bus_cycles[s_bus_cycle_count].control = s_latched_control;
        s_bus_cycles[s_bus_cycle_count].data = data;
        s_bus_cycle_count++;
    }
}

extern "C" void rurp_write_to_register(uint8_t reg, rurp_register_t data) {
    if (s_bus_recording_count < HOST_STUBS_MAX_RECORDING) {
        s_bus_recording[s_bus_recording_count].reg  = reg;
        s_bus_recording[s_bus_recording_count].data = data;
        s_bus_recording_count++;
    }
    if (reg == LEAST_SIGNIFICANT_BYTE) {
        s_latched_lsb = (uint8_t)data;
    } else if (reg == MOST_SIGNIFICANT_BYTE) {
        s_latched_msb = (uint8_t)data;
    } else if (reg == CONTROL_REGISTER) {
        s_latched_control = data;
    }
}

/* A suite that models the data bus itself (test_ram_test_march) defines
 * HOST_STUBS_CUSTOM_DATA_BUFFER and supplies rurp_write_data_buffer. */
#ifndef HOST_STUBS_CUSTOM_DATA_BUFFER
#define HOST_STUBS_CUSTOM_DATA_BUFFER
extern "C" void rurp_write_data_buffer(uint8_t data) {
    bus_cycle_push(BUS_CYCLE_WRITE, data);
}
#endif
#elif !defined(HOST_STUBS_CUSTOM_REGISTER_IO)
extern "C" void rurp_write_to_register(uint8_t reg, rurp_register_t data) {
    (void)reg; (void)data;
}
#endif

#if !defined(HOST_STUBS_REAL_REGISTER_UTILS) && !defined(HOST_STUBS_CUSTOM_REGISTER_IO)
extern "C" rurp_register_t rurp_read_from_register(uint8_t reg) {
    (void)reg;
    return 0;
}
extern "C" uint32_t rurp_get_regulator_off_ms() {
    return 0;
}
#endif

/* Chip / data bus helpers — referenced (transitively) by the proms TUs that
 * the [env:native] build links in. None are invoked by the dispatch test's
 * call path, but they must resolve at link time. */
#ifndef HOST_STUBS_CUSTOM_CONTROL_PIN
extern "C" void rurp_set_control_pin(uint8_t pin, uint8_t state) {
    (void)pin;
    (void)state;
}
#endif

/* HOST_STUBS_CUSTOM_DATA_DIRECTION: the suite models the direction of the
 * data bus (the virtual socket of the test_ds_* suites). */
#ifndef HOST_STUBS_CUSTOM_DATA_DIRECTION
extern "C" void rurp_set_data_output() {}
extern "C" void rurp_set_data_input() {}
#endif

#ifndef HOST_STUBS_CUSTOM_DATA_BUFFER
extern "C" void rurp_write_data_buffer(uint8_t data) {
    (void)data;
}
#endif

#ifndef HOST_STUBS_CUSTOM_READ_DATA_BUFFER
extern "C" uint8_t rurp_read_data_buffer() {
#ifdef HOST_STUBS_RECORD_BUS
    bus_cycle_push(BUS_CYCLE_READ, 0);
#endif
    return 0;
}
#endif

extern "C" uint16_t rurp_read_vcc_mv() {
    return 5000;
}

#ifndef HOST_STUBS_CUSTOM_VOLTAGE_MV
extern "C" uint16_t rurp_read_voltage_mv() {
    return 0;
}
#endif

#ifndef HOST_STUBS_CUSTOM_VPP_SEAM
#include "rurp_vpp.h"
extern "C" rurp_vpp_control_mode_t rurp_vpp_control_mode(void) {
    return RURP_VPP_CONTROL_MANUAL;
}
extern "C" rurp_vpp_result_t rurp_set_vpp_target_mv(uint16_t, uint16_t, uint16_t) {
    return RURP_VPP_MANUAL_ADJUSTMENT_REQUIRED;
}
extern "C" void rurp_disable_vpp_control(void) {}
#endif

extern "C" long rurp_get_bandgap_adc_reading() {
    return 0;
}

extern "C" uint8_t rurp_user_button_pressed() {
    return 0;
}

extern "C" void rurp_watchdog_start() {}
extern "C" void rurp_watchdog_reset() {}
bool test_host_gone = false;
extern "C" bool rurp_serial_port_host_gone() { return test_host_gone; }

/* Hardware revision / config — referenced by some proms; return safe defaults. */
#if defined(HARDWARE_REVISION) && !defined(HOST_STUBS_CUSTOM_HW_REVISION_BLOCK)
extern "C" void rurp_detect_hardware_revision() {}

#ifndef HOST_STUBS_CUSTOM_HW_REVISION
extern "C" uint8_t rurp_get_hardware_revision() {
    return 0;
}
#endif

extern "C" uint8_t rurp_get_physical_hardware_revision() {
    return 0;
}

extern "C" uint8_t rurp_map_ctrl_reg_for_hardware_revision(rurp_register_t data) {
    return (uint8_t)data;
}
#endif

extern "C" void rurp_board_setup() {}
extern "C" void rurp_load_config() {}

// The shipped defaults, not zeros. A zero-initialised config means r2 == 0,
// which is an unusable divider calibration -- mem_util_refuse_bad_calibration
// correctly refuses every voltage-gated operation against it, so the whole HV
// path would be untestable. A real board always carries a calibration.
// The fourth member stays 0 so the modelled hardware revision is unchanged.
extern "C" {
#include "rurp_voltage_math.h"
}

// A CALIBRATED board: bandgap_mv deliberately differs from the nominal.
//
// At the nominal, mem_util_warn_if_uncalibrated fires on every voltage-gated
// operation and sets RESPONSE_CODE_WARNING by itself -- which made every
// "this voltage warns" assertion pass even with the VPP window check entirely
// removed. Modelling a calibrated board puts the
// response code back under the control of the thing being tested.
//
// 1019 is a plausible calibrated value, not the nominal 1100.
static rurp_configuration_t s_host_config = {CONFIG_VERSION, VALUE_R1, VALUE_R2, 0, 1019};
extern "C" rurp_configuration_t* rurp_get_config() {
    return &s_host_config;
}

extern "C" void rurp_save_config(rurp_configuration_t* config) {
    (void)config;
}

extern "C" void rurp_validate_config(rurp_configuration_t* config) {
    (void)config;
}

extern "C" void op_reset_timeout() {}

/* Communication API — the [env:native] src_filter pulls
 * src/boards/rurp_serial_utils.cpp into the test binary (so test_messages
 * can exercise the real frame emitter end-to-end). That TU provides the
 * production rurp_communication_* implementations, so the dispatch suite no
 * longer needs to stub them. Intentionally NOT defined here. */

/* ArduinoFake declares Serial_::operator bool() in its USB-CDC header but
 * does not define it in SerialFake.cpp. rurp_serial_port_ready() in
 * rurp_serial_port_arduino.cpp references the operator, and the test binary
 * pulls that file into the link, so we
 * provide a host-side definition that returns true (matches production
 * HardwareSerial::operator bool() behaviour). The dispatch tests never call
 * rurp_serial_begin — this is link-only. */
#include <Arduino.h>
Serial_::operator bool() {
    return true;
}
