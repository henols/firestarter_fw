/*
 * Project Name: Firestarter
 * Copyright (c) 2026 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 */

/* PY32 implementation of the VPP seam (include/rurp_vpp.h) for a MicroPetal
 * Uno with the one-resistor DAC modification. It replaces src/rurp_vpp.cpp
 * and drives the HAL-independent core in src/rurp_vpp_regulator.c. */

#include "boards/py32f071_rurp_shield.h"
#include "py32f071_vpp_dac.h"
#include "rurp_pinout.h"
#include "rurp_platform.h"
#include "rurp_shield.h"
#include "rurp_vpp.h"
#include "rurp_vpp_regulator.h"

#if !RURP_HAS_VPP_DAC
#error "py32f071_vpp_dac.cpp requires RURP_HAS_VPP_DAC=1"
#endif

namespace
{
DAC_HandleTypeDef dac_handle;
bool dac_ready = false;

/* Conservative bench defaults, to be tuned on hardware (issue #194). */
constexpr rurp_vpp_regulator_config_t regulator_config = {
    0U,      /* dac_code_min */
    PY32_VPP_DAC_SAFE_CODE,
    14000U,  /* max_rail_mv */
    16000U,  /* overvoltage_mv */
    10U,     /* min_settle_ms */
    3U,      /* required_good */
    200U,    /* max_step_codes */
    100U,    /* codes_per_volt */
};

int ops_adc(void *, uint16_t *mv)
{
    return py32_read_vpp_mv_checked(mv);
}

int ops_dac(void *, uint16_t code)
{
    return py32_vpp_dac_write(code);
}

/* The drop branch stays off in DAC operation. */
void ops_boost(void *, int on)
{
    uint32_t reg = rurp_read_from_register(CONTROL_REGISTER);
    reg &= ~static_cast<uint32_t>(CTRL_VPP_VPE_DROP_ENABLE);
    if (on) reg |= CTRL_VPP_REGULATOR_ENABLE;
    else reg &= ~static_cast<uint32_t>(CTRL_VPP_REGULATOR_ENABLE);
    rurp_write_to_register(CONTROL_REGISTER, static_cast<rurp_register_t>(reg));
}

uint32_t ops_now(void *)
{
    return RURP_MILLIS();
}

void ops_delay(void *, uint16_t ms)
{
    RURP_DELAY_MS(ms);
}

const rurp_vpp_regulator_ops_t regulator_ops = {
    nullptr, ops_adc, ops_dac, ops_boost, ops_now, ops_delay, nullptr,
};
}  // namespace

extern "C" int py32_vpp_dac_init(void)
{
    dac_ready = false;

    __HAL_RCC_DAC1_CLK_ENABLE();

    GPIO_InitTypeDef analog = {};
    analog.Pin = RURP_PY32F071_VPP_DAC_PIN;
    analog.Mode = GPIO_MODE_ANALOG;
    analog.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(RURP_PY32F071_VPP_DAC_PORT, &analog);

    dac_handle.Instance = DAC1;
    if (HAL_DAC_Init(&dac_handle) != HAL_OK) return 1;

    DAC_ChannelConfTypeDef channel = {};
    channel.DAC_Trigger = DAC_TRIGGER_NONE;
    channel.DAC_OutputBuffer = DAC_OUTPUTBUFFER_ENABLE;
    if (HAL_DAC_ConfigChannel(&dac_handle, &channel, DAC_CHANNEL_1) != HAL_OK) return 1;

    /* Load the safe code before the output is enabled. */
    if (HAL_DAC_SetValue(&dac_handle, DAC_CHANNEL_1, DAC_ALIGN_12B_R, PY32_VPP_DAC_SAFE_CODE) != HAL_OK) return 1;
    if (HAL_DAC_Start(&dac_handle, DAC_CHANNEL_1) != HAL_OK) return 1;

    dac_ready = true;
    return 0;
}

extern "C" int py32_vpp_dac_write(uint16_t code)
{
    if (!dac_ready || code > 4095U) return 1;
    if (HAL_DAC_SetValue(&dac_handle, DAC_CHANNEL_1, DAC_ALIGN_12B_R, code) != HAL_OK) return 1;
    /* Read the holding register, not DOR1: DOR1 only follows after the transfer. */
    return (dac_handle.Instance->DHR12R1 & 0xFFFU) == code ? 0 : 1;
}

extern "C" rurp_vpp_control_mode_t rurp_vpp_control_mode(void)
{
    return dac_ready ? RURP_VPP_CONTROL_DAC : RURP_VPP_CONTROL_MANUAL;
}

extern "C" rurp_vpp_result_t rurp_set_vpp_target_mv(uint16_t target_mv, uint16_t tolerance_mv, uint16_t timeout_ms)
{
    if (!dac_ready) return RURP_VPP_MANUAL_ADJUSTMENT_REQUIRED;
    return rurp_vpp_regulate(&regulator_ops, &regulator_config, target_mv, tolerance_mv, timeout_ms);
}

extern "C" void rurp_disable_vpp_control(void)
{
    if (!dac_ready) return;
    rurp_vpp_regulator_disable(&regulator_ops, &regulator_config);
}
