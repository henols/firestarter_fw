/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * host stub TU for the test_data_input suite.
 *
 * This suite uses the include-as-source pattern (the test cpp #includes
 * leonardo_rurp_shield.cpp directly per RESEARCH.md Q2 Option D) and defines
 * PORTx/DDRx/PINx as test-local globals. The shared host stubs include file
 * under _shared/ is INTENTIONALLY NOT INCLUDED because:
 *   1. test_data_input does not link src/proms/*.cpp (it doesn't need the
 *      dispatch surface).
 *   2. The included leonardo_rurp_shield.cpp provides real implementations
 *      of rurp_set_data_input, rurp_read_data_buffer, rurp_set_data_output,
 *      rurp_write_data_buffer, rurp_set_control_pin, rurp_board_setup, and
 *      rurp_user_button_pressed — which would multiple-define against the
 *      shared stubs.
 *
 * The only host stub content needed is the Serial bool-cast operator (a
 * link-only stub referenced indirectly through ArduinoFake's USB-CDC
 * surface — used inside leonardo_rurp_shield.cpp's rurp_board_setup, which
 * the tests never call but the linker still resolves).
 */
#include <stdint.h>

#include <Arduino.h>
#include <ArduinoFake.h>

extern "C" {
#include "rurp_shield.h"
#include "rurp_types.h"
}

/* Link-only stub for ArduinoFake's USB-CDC bool-cast — referenced by
 * rurp_serial_port_ready() in rurp_serial_port_arduino.cpp. */
Serial_::operator bool() {
    return true;
}

/* minimum link-time stubs.
 *
 * `[env:native].build_src_filter = +<proms/> +<boards/rurp_serial_utils.cpp>`
 * links src/proms/*.cpp into the test binary. Those TUs reference a handful
 * of `rurp_*` symbols that the shared host_stubs_common.inc usually supplies.
 * Since we cannot include the shared inc (would multiple-define
 * rurp_set_data_input / rurp_read_data_buffer against the real Leonardo
 * implementations pulled into the test cpp via #include-as-source), we
 * inline the minimum required stubs here.
 *
 * Each stub is intentionally a no-op — the data_input tests never assert on
 * voltage / hardware-revision / config behavior. They only exist so the
 * binary links. */

/* rurp_read_voltage_mv: referenced by eprom.cpp::eprom_check_vpp and
 * flash_intel.cpp::flash_intel_check_vpp. Neither is called by the tests. */
extern "C" uint16_t rurp_read_voltage_mv() {
    return 0;
}

/* rurp_get_config: referenced by the header-defined
 * rurp_get_hardware_revision() (include/rurp_hw_rev_utils.h), which the
 * included leonardo_rurp_shield.cpp transitively pulls into the test TU.
 * rurp_board_setup() runs before setup() loads the config, so the stub holds
 * the production state before the load: hardware_revision 0xFF, no override. */
static rurp_configuration_t s_host_config = {"", 0, 0, 0xFF, 0};
extern "C" rurp_configuration_t* rurp_get_config() {
    return &s_host_config;
}

extern "C" void op_reset_timeout() {
}

extern "C" void rurp_watchdog_start() {
}

extern "C" void rurp_watchdog_reset() {
}

extern "C" bool rurp_serial_port_host_gone() {
    return false;
}
/* VPP seam: manual board. memory.cpp references it. */
#include "rurp_vpp.h"
extern "C" rurp_vpp_control_mode_t rurp_vpp_control_mode(void) { return RURP_VPP_CONTROL_MANUAL; }
extern "C" rurp_vpp_result_t rurp_set_vpp_target_mv(uint16_t, uint16_t, uint16_t) {
    return RURP_VPP_MANUAL_ADJUSTMENT_REQUIRED;
}
extern "C" void rurp_disable_vpp_control(void) {}
