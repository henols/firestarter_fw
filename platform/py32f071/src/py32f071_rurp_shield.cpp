#include "rurp_platform.h"

#include "boards/py32f071_rurp_shield.h"
#include "rurp_register_utils.h"
#include "rurp_serial_utils.h"
#include "rurp_shield.h"
#include "rurp_voltage_math.h"
#if RURP_HAS_VPP_DAC
#include "py32f071_vpp_dac.h"
#endif

#if !defined(RURP_PLATFORM_PY32F071)
#error "py32f071_rurp_shield.cpp compiled for the wrong platform"
#endif

namespace
{
struct PhysicalControlPin
{
    GPIO_TypeDef *port;
    uint16_t pin;
};

ADC_HandleTypeDef adc_handle;

constexpr uint32_t data_pin_mask()
{
    return 0xFFUL << RURP_PY32F071_DATA_SHIFT;
}

constexpr uint32_t data_mode_mask()
{
    return 0xFFFFUL << (RURP_PY32F071_DATA_SHIFT * 2U);
}

PhysicalControlPin control_pin_to_gpio(uint8_t control_pin)
{
    switch (control_pin)
    {
        case LEAST_SIGNIFICANT_BYTE:
            return {RURP_PY32F071_LSB_PORT, RURP_PY32F071_LSB_PIN};

        case MOST_SIGNIFICANT_BYTE:
            return {RURP_PY32F071_MSB_PORT, RURP_PY32F071_MSB_PIN};

        case OUTPUT_ENABLE:
            return {RURP_PY32F071_OE_PORT, RURP_PY32F071_OE_PIN};

        case CONTROL_REGISTER:
            return {RURP_PY32F071_CONTROL_PORT, RURP_PY32F071_CONTROL_PIN};

        case CHIP_ENABLE:
            return {RURP_PY32F071_CE_PORT, RURP_PY32F071_CE_PIN};

        default:
            return {nullptr, 0U};
    }
}

void configure_output(
    GPIO_TypeDef *port,
    uint16_t pin,
    GPIO_PinState initial_state)
{
    HAL_GPIO_WritePin(port, pin, initial_state);

    GPIO_InitTypeDef configuration = {};
    configuration.Pin = pin;
    configuration.Mode = GPIO_MODE_OUTPUT_PP;
    configuration.Pull = GPIO_NOPULL;
    configuration.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(port, &configuration);
}

void configure_adc()
{
    __HAL_RCC_ADC_CLK_ENABLE();

    GPIO_InitTypeDef analog_input = {};
    analog_input.Pin = RURP_PY32F071_VPP_ADC_PIN;
    analog_input.Mode = GPIO_MODE_ANALOG;
    analog_input.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(RURP_PY32F071_VPP_ADC_PORT, &analog_input);

#if RURP_PY32F071_HAS_REVISION_ADC
    analog_input.Pin = RURP_PY32F071_REV_ADC_PIN;
    HAL_GPIO_Init(RURP_PY32F071_REV_ADC_PORT, &analog_input);
#endif

    adc_handle.Instance = ADC1;
    adc_handle.Init.Resolution = ADC_RESOLUTION_12B;
    adc_handle.Init.DataAlign = ADC_DATAALIGN_RIGHT;
    adc_handle.Init.ScanConvMode = ADC_SCAN_DISABLE;
    adc_handle.Init.ContinuousConvMode = DISABLE;
    adc_handle.Init.NbrOfConversion = 1U;
    adc_handle.Init.DiscontinuousConvMode = DISABLE;
    adc_handle.Init.NbrOfDiscConversion = 1U;
    adc_handle.Init.ExternalTrigConv = ADC_SOFTWARE_START;

    if (HAL_ADC_Init(&adc_handle) != HAL_OK)
    {
        for (;;)
        {
        }
    }

    if (HAL_ADCEx_Calibration_Start(&adc_handle) != HAL_OK)
    {
        for (;;)
        {
        }
    }
}

bool read_adc_sample(uint32_t channel, uint16_t *out)
{
    ADC_ChannelConfTypeDef configuration = {};
    configuration.Channel = channel;
    configuration.Rank = ADC_REGULAR_RANK_1;
    configuration.SamplingTime = ADC_SAMPLETIME_239CYCLES_5;
    if (HAL_ADC_ConfigChannel(&adc_handle, &configuration) != HAL_OK ||
        HAL_ADC_Start(&adc_handle) != HAL_OK)
        return false;
    if (HAL_ADC_PollForConversion(&adc_handle, 10U) != HAL_OK)
    {
        HAL_ADC_Stop(&adc_handle);
        return false;
    }
    *out = static_cast<uint16_t>(HAL_ADC_GetValue(&adc_handle) & 0x0FFFU);
    HAL_ADC_Stop(&adc_handle);
    return true;
}

bool read_adc_average(uint32_t channel, uint8_t sample_count, uint16_t *out)
{
    if (sample_count == 0U) return false;
    uint32_t sum = 0U;
    for (uint8_t sample = 0U; sample < sample_count; ++sample)
    {
        uint16_t value;
        if (!read_adc_sample(channel, &value)) return false;
        sum += value;
    }
    *out = static_cast<uint16_t>(sum / sample_count);
    return true;
}

bool socket_output_allowed()
{
    return !RURP_PINMAP_PROVISIONAL;
}

/* Preload inactive levels before enabling output drivers.
 * No provisional check: safe idle must also drive these pins. */
void configure_control_outputs()
{
    configure_output(RURP_PY32F071_CE_PORT, RURP_PY32F071_CE_PIN, GPIO_PIN_SET);
    configure_output(RURP_PY32F071_OE_PORT, RURP_PY32F071_OE_PIN, GPIO_PIN_SET);
    configure_output(RURP_PY32F071_LSB_PORT, RURP_PY32F071_LSB_PIN, GPIO_PIN_RESET);
    configure_output(RURP_PY32F071_MSB_PORT, RURP_PY32F071_MSB_PIN, GPIO_PIN_RESET);
    configure_output(RURP_PY32F071_CONTROL_PORT, RURP_PY32F071_CONTROL_PIN, GPIO_PIN_RESET);
}

void configure_socket_outputs()
{
#if RURP_PY32F071_SAFE_IDLE_AT_RESET
    // safe_idle already configures these pins and clears the physical latch.
    return;
#endif
    if (!socket_output_allowed()) return;
    configure_control_outputs();
}

#if RURP_PY32F071_SAFE_IDLE_AT_RESET
/* Conservative latch setup, pulse and hold delay at any supported clock.
 * Does not use TIM3. */
void settle()
{
    for (volatile unsigned n = 0; n < 64; ++n) { __NOP(); }
}
#endif
}

#if RURP_PY32F071_HAS_REVISION_ADC
extern "C" bool rurp_read_revision_adc10(bool divider, uint16_t *out)
{
    const uint32_t channel = divider ? RURP_PY32F071_VPP_ADC_CHANNEL : RURP_PY32F071_REV_ADC_CHANNEL;
    uint16_t discard, average;
    if (!read_adc_sample(channel, &discard) || !read_adc_average(channel, 8U, &average))
        return false;
    *out = average >> 2U;
    return true;
}
#endif

/* Independent of the operation gate: high-Z latch enables are NOT safe on a
 * populated shield. Zero is the physical all-HV-off byte on every revision.
 * Do not call the guarded bus APIs here, or depend on revision ADC / USB / TIM3.
 * This cannot protect the reset/ROM-loader interval: hardware biasing is needed.
 */
extern "C" void rurp_board_safe_idle(void)
{
    RURP_PY32F071_ENABLE_GPIO_CLOCKS();
#if RURP_PY32F071_SAFE_IDLE_AT_RESET
    configure_control_outputs();

    // Preload zero before driving the data bus. Clear an already-random latch,
    // not just its enable pin; /CE and /OE stay inactive throughout.
    configure_output(RURP_PY32F071_DATA_PORT, data_pin_mask(), GPIO_PIN_RESET);
    settle();
    HAL_GPIO_WritePin(RURP_PY32F071_CONTROL_PORT, RURP_PY32F071_CONTROL_PIN, GPIO_PIN_SET);
    settle();
    HAL_GPIO_WritePin(RURP_PY32F071_CONTROL_PORT, RURP_PY32F071_CONTROL_PIN, GPIO_PIN_RESET);
    settle();
#endif
    rurp_set_data_input();
}

extern "C" void rurp_board_setup(void)
{
    // main() already called safe idle. Apply it again: it is idempotent.
    rurp_board_safe_idle();
    configure_socket_outputs();

#if RURP_PY32F071_HAS_USER_BUTTON
    GPIO_InitTypeDef button = {};
    button.Pin = RURP_PY32F071_BUTTON_PIN;
    button.Mode = GPIO_MODE_INPUT;
    button.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(RURP_PY32F071_BUTTON_PORT, &button);
#endif

    configure_adc();
#if RURP_HAS_VPP_DAC
    /* Failure leaves the regulator unusable; the seam then refuses. */
    (void)py32_vpp_dac_init();
#endif

    rurp_chip_disable();
    rurp_chip_input();
    rurp_write_to_register(LEAST_SIGNIFICANT_BYTE, 0U);
    rurp_write_to_register(MOST_SIGNIFICANT_BYTE, 0U);
    rurp_write_to_register(CONTROL_REGISTER, 0U);
    rurp_set_data_input();

    rurp_serial_begin(MONITOR_SPEED);
    RURP_DELAY_MS(50);
}

extern "C" void rurp_set_control_pin(uint8_t control_pin, uint8_t state)
{
    if (!socket_output_allowed()) return;
    const PhysicalControlPin gpio = control_pin_to_gpio(control_pin);
    if (gpio.port == nullptr)
    {
        return;
    }

    gpio.port->BSRR = state != 0U
        ? static_cast<uint32_t>(gpio.pin)
        : static_cast<uint32_t>(gpio.pin) << 16U;
}

extern "C" void rurp_set_data_output(void)
{
    if (!socket_output_allowed()) return;
    GPIO_TypeDef *const port = RURP_PY32F071_DATA_PORT;
    const uint32_t mode_mask = data_mode_mask();
    const uint32_t output_modes =
        0x5555UL << (RURP_PY32F071_DATA_SHIFT * 2U);

    port->MODER = (port->MODER & ~mode_mask) | output_modes;
    port->OTYPER &= ~data_pin_mask();
    port->PUPDR &= ~mode_mask;
}

extern "C" void rurp_set_data_input(void)
{
    GPIO_TypeDef *const port = RURP_PY32F071_DATA_PORT;
    const uint32_t mode_mask = data_mode_mask();

    port->MODER &= ~mode_mask;
    port->PUPDR &= ~mode_mask;
}

extern "C" void rurp_write_data_buffer(uint8_t data)
{
    if (!socket_output_allowed()) return;
    rurp_set_data_output();

    const uint32_t set_mask =
        static_cast<uint32_t>(data) << RURP_PY32F071_DATA_SHIFT;
    const uint32_t clear_mask =
        (static_cast<uint32_t>(~data) & 0xFFU) <<
        (RURP_PY32F071_DATA_SHIFT + 16U);

    RURP_PY32F071_DATA_PORT->BSRR = set_mask | clear_mask;
}

extern "C" uint8_t rurp_read_data_buffer(void)
{
    const uint32_t gpio_snapshot = RURP_PY32F071_DATA_PORT->IDR;
    return static_cast<uint8_t>(
        (gpio_snapshot >> RURP_PY32F071_DATA_SHIFT) & 0xFFU);
}

extern "C" uint8_t rurp_user_button_pressed(void)
{
#if RURP_PY32F071_HAS_USER_BUTTON
    return HAL_GPIO_ReadPin(
               RURP_PY32F071_BUTTON_PORT,
               RURP_PY32F071_BUTTON_PIN) == GPIO_PIN_RESET;
#else
    return 0U;
#endif
}

/* IWDG on the LSI clock (32768 Hz). Prescaler 32 gives 1024 Hz, so a
 * reload of 4000 is about 3.9 s: the same period as the AVR watchdog.
 * Once started, the IWDG cannot be stopped, so a build that can jump to the
 * factory ROM loader (RURP_MICROPETAL_ROM_TOUCH) does not start it: the ROM
 * loader would reset after the period. */
namespace {
IWDG_HandleTypeDef iwdg_handle;
}

extern "C" void rurp_watchdog_start(void)
{
#if !RURP_MICROPETAL_ROM_TOUCH
    iwdg_handle.Instance = IWDG;
    iwdg_handle.Init.Prescaler = IWDG_PRESCALER_32;
    iwdg_handle.Init.Reload = 4000U;
    (void)HAL_IWDG_Init(&iwdg_handle);
#endif
}

extern "C" void rurp_watchdog_reset(void)
{
#if !RURP_MICROPETAL_ROM_TOUCH
    (void)HAL_IWDG_Refresh(&iwdg_handle);
#endif
}

extern "C" bool rurp_serial_port_host_gone(void)
{
    return false;
}

extern "C" long rurp_get_bandgap_adc_reading(void)
{
    uint16_t value;
    return read_adc_average(ADC_CHANNEL_VREFINT, 16U, &value) ? value : 0U;
}

/* Both readers use the shared ratiometric conversions with the fixed VREFINT
 * reference. The PY32 build has no dev adc diagnostic. */
extern "C" uint16_t rurp_read_vcc_mv(void)
{
    const uint32_t reference_reading =
        static_cast<uint32_t>(rurp_get_bandgap_adc_reading());
    return rurp_scale_vcc_mv(reference_reading, RURP_FIXED_REFERENCE_MV);
}

extern "C" uint16_t rurp_read_divider_adc(void)
{
    uint16_t value;
    return read_adc_average(RURP_PY32F071_VPP_ADC_CHANNEL, 16U, &value) ? value : 0U;
}

#if RURP_HAS_VPP_DAC
/* Checked rail read for the regulator. Unlike rurp_read_voltage_mv(), an ADC
 * failure or a zero reference is an error, never a valid low rail. */
extern "C" int py32_read_vpp_mv_checked(uint16_t *out_mv)
{
    uint16_t reference;
    uint16_t divider;
    if (!read_adc_average(ADC_CHANNEL_VREFINT, 16U, &reference) || reference == 0U) return 1;
    if (!read_adc_average(RURP_PY32F071_VPP_ADC_CHANNEL, 16U, &divider)) return 1;
    const rurp_configuration_t *const configuration = rurp_get_config();
    *out_mv = rurp_scale_voltage_mv(
        divider, reference,
        static_cast<uint32_t>(configuration->r1),
        static_cast<uint32_t>(configuration->r2),
        RURP_FIXED_REFERENCE_MV);
    return 0;
}
#endif

extern "C" uint16_t rurp_read_voltage_mv(void)
{
    const uint32_t reference_reading =
        static_cast<uint32_t>(rurp_get_bandgap_adc_reading());
    const uint32_t adc_reading = rurp_read_divider_adc();
    const rurp_configuration_t *const configuration = rurp_get_config();
    return rurp_scale_voltage_mv(
        adc_reading, reference_reading,
        static_cast<uint32_t>(configuration->r1),
        static_cast<uint32_t>(configuration->r2),
        RURP_FIXED_REFERENCE_MV);
}
