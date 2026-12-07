/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Suite-specific extensions: a fake VPP seam that behaves as a DAC board.
 */

#include <stdint.h>
#include <stddef.h>
#include <string.h>

extern "C" {
#include "rurp_shield.h"
#include "rurp_types.h"
}
#include "rurp_vpp.h"

#define HOST_STUBS_RECORD_BUS
#define HOST_STUBS_CUSTOM_VOLTAGE_MV
#define HOST_STUBS_CUSTOM_VPP_SEAM
#define HOST_STUBS_CUSTOM_HW_REVISION

#include "../_shared/host_stubs_common.inc"

static uint16_t s_mock_vpp_mv = 0;
extern "C" void set_mock_vpp_mv(uint16_t mv) { s_mock_vpp_mv = mv; }
extern "C" uint16_t rurp_read_voltage_mv() { return s_mock_vpp_mv; }

static rurp_vpp_result_t s_result = RURP_VPP_OK;
static int s_target_calls = 0;
static int s_disable_calls = 0;
static uint16_t s_last_target = 0;
extern "C" void fake_vpp_reset(rurp_vpp_result_t r) {
    s_result = r;
    s_target_calls = 0;
    s_disable_calls = 0;
    s_last_target = 0;
}
extern "C" int fake_vpp_target_calls(void) { return s_target_calls; }
extern "C" int fake_vpp_disable_calls(void) { return s_disable_calls; }
extern "C" uint16_t fake_vpp_last_target(void) { return s_last_target; }

extern "C" rurp_vpp_control_mode_t rurp_vpp_control_mode(void) { return RURP_VPP_CONTROL_DAC; }
extern "C" rurp_vpp_result_t rurp_set_vpp_target_mv(uint16_t target_mv, uint16_t, uint16_t) {
    s_target_calls++;
    s_last_target = target_mv;
    return s_result;
}
extern "C" void rurp_disable_vpp_control(void) { s_disable_calls++; }

#ifdef HARDWARE_REVISION
static uint8_t s_mock_hw_rev = 1;
extern "C" void set_mock_hw_rev(uint8_t r) { s_mock_hw_rev = r; }
extern "C" uint8_t rurp_get_hardware_revision() { return s_mock_hw_rev; }
#else
extern "C" void set_mock_hw_rev(uint8_t) {}
#endif
