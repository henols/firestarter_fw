#include "boards/py32f071_rurp_shield.h"
#include "boards/py32f071_go_start.h"
#include "boards/py32f071_usb.h"
#include "rurp_rom_touch.h"

extern void setup(void);
extern void loop(void);

/* newlib's __libc_init_array calls _init. This image has no crti, so supply
 * an empty one. */
extern "C" void _init(void)
{
}

namespace
{
[[noreturn]] void error_handler()
{
    for (;;)
    {
    }
}

void configure_system_clock()
{
    RCC_OscInitTypeDef oscillator = {};
    RCC_ClkInitTypeDef clocks = {};

    oscillator.OscillatorType =
        RCC_OSCILLATORTYPE_HSE |
        RCC_OSCILLATORTYPE_HSI |
        RCC_OSCILLATORTYPE_LSI |
        RCC_OSCILLATORTYPE_LSE;
    oscillator.HSIState = RCC_HSI_ON;
    oscillator.HSIDiv = RCC_HSI_DIV1;
    oscillator.HSICalibrationValue = RCC_HSICALIBRATION_24MHz;
    oscillator.HSEState = RCC_HSE_OFF;
    oscillator.LSIState = RCC_LSI_OFF;
    oscillator.LSEState = RCC_LSE_OFF;
    oscillator.PLL.PLLState = RCC_PLL_ON;
    oscillator.PLL.PLLSource = RCC_PLLSOURCE_HSI;
    oscillator.PLL.PLLMUL = RCC_PLL_MUL2;

    if (HAL_RCC_OscConfig(&oscillator) != HAL_OK)
    {
        error_handler();
    }

    clocks.ClockType =
        RCC_CLOCKTYPE_HCLK |
        RCC_CLOCKTYPE_SYSCLK |
        RCC_CLOCKTYPE_PCLK1;
    clocks.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clocks.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clocks.APB1CLKDivider = RCC_HCLK_DIV1;

    /* The 48 MHz clock requires FLASH_LATENCY_1 (one wait state).
 * FLASH_ACR_LATENCY_1 is a register mask equaling FLASH_LATENCY_2, not
 * the HAL one-wait-state constant; keep the assertion against that mixup. */
    static_assert(FLASH_LATENCY_1 != FLASH_ACR_LATENCY_1, "the ACR mask equals FLASH_LATENCY_2 (two wait states) - do not reintroduce it");

    if (HAL_RCC_ClockConfig(&clocks, FLASH_LATENCY_1) != HAL_OK)
    {
        error_handler();
    }
}

}

extern "C" int main(void)
{
    /* The ROM loader starts the application with GO and leaves system memory
     * mapped at address 0 (SYSCFG MEM_MODE). A system reset keeps that
     * mapping, so a later reset (a ROM touch, the IWDG) would boot the ROM
     * loader and not this application. Map main flash at 0 first.
     * A start through GO also keeps the loader's clocks, USB controller,
     * interrupt state and stack. With BOOT0 low, reset once so that the
     * application starts from the reset state; the next start reads
     * MEM_MODE 0. With BOOT0 high a reset boots the loader, so start now. */
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    const uint32_t mem_mode = READ_BIT(SYSCFG->CFGR1, SYSCFG_CFGR1_MEM_MODE);
    MODIFY_REG(SYSCFG->CFGR1, SYSCFG_CFGR1_MEM_MODE, 0U);
    __HAL_RCC_GPIOF_CLK_ENABLE();
    const bool boot0_high = HAL_GPIO_ReadPin(GPIOF, GPIO_PIN_8) != GPIO_PIN_RESET;
    if (py32_go_start_needs_reset(mem_mode, boot0_high))
    {
        __DSB();
        NVIC_SystemReset();
    }

    HAL_Init();
    // Establish shield idle before clock/ADC/USB paths can fail or wait.
    rurp_board_safe_idle();
    // A ROM touch reset the chip to stop the IWDG; enter the loader now.
    rurp_rom_boot_early();
    configure_system_clock();
    rurp_timing_init();
    /* Nothing else tells the host that the device changed when the
     * application starts from the ROM loader (GO after an install, or a
     * ROM-touch round trip): the host keeps the loader's enumeration and the
     * CDC port never appears. Every start therefore signals a detach before
     * USB starts. The loader leaves its USB controller running; the hold
     * stops it. Without an external pull-up, D+ is low here anyway. */
    py32_usb_detach_hold();
    py32_usb_detach_release();

    setup();

    for (;;)
    {
        loop();
        rurp_rom_boot_poll();
    }
}
