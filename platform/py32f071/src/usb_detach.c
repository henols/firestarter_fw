#include "boards/py32f071_rurp_shield.h"
#include "boards/py32f071_usb.h"

/* The USB detach signal for the fixed D+ pull-up (boards/py32f071_usb.h).
 * Separate from usb_cdc.c, which the host tests compile with fake headers. */

static void py32_usb_dp_mode(uint32_t mode)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    GPIO_InitTypeDef dp = {0};
    dp.Pin = GPIO_PIN_12;
    dp.Mode = mode;
    dp.Pull = GPIO_NOPULL;
    dp.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOA, &dp);
}

void py32_usb_detach_hold(void)
{
    NVIC_DisableIRQ(USB_IRQn);
    __HAL_RCC_USB_FORCE_RESET();
    __HAL_RCC_USB_RELEASE_RESET();
    __HAL_RCC_USB_CLK_DISABLE();

    __HAL_RCC_GPIOA_CLK_ENABLE();
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_12, GPIO_PIN_RESET);
    py32_usb_dp_mode(GPIO_MODE_OUTPUT_OD);
    HAL_Delay(100U);
}

void py32_usb_detach_release(void)
{
    py32_usb_dp_mode(GPIO_MODE_INPUT);
}
