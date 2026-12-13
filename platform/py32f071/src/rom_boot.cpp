#include "boards/py32f071_rurp_shield.h"
#include "rurp_rom_touch.h"
#include "rurp_vpp.h"

#if RURP_MICROPETAL_ROM_TOUCH
namespace {
constexpr uint32_t rom_base = 0x1FFF0000UL;

/* No C/C++ stack accesses after replacing MSP. Interrupts are re-enabled only
 * after all peripheral sources and pending NVIC/SysTick state have been cleared.
 */
__attribute__((naked, noreturn)) void enter_rom(uint32_t, uint32_t) {
    __asm volatile("msr msp, r0\n"
                   "cpsie i\n"
                   "bx r1\n");
}

/* A ROM touch resets the chip first, because the IWDG cannot be stopped and
 * would reset the ROM loader. A system reset stops it. This word, in RAM that
 * the startup code does not clear, tells the next start to enter the loader
 * before the IWDG is started. A power-up leaves random RAM, so the word and
 * its complement must both match. */
constexpr uint32_t rom_request_magic = 0x524F4D31UL; // "ROM1"
struct rom_request_word {
    uint32_t magic;
    uint32_t check;
};
__attribute__((section(".noinit"))) volatile rom_request_word rom_request;

bool rom_entry_allowed() {
    // Software entry only: with BOOT0 high, a reset is a strapped hardware boot.
    __HAL_RCC_GPIOF_CLK_ENABLE();
    if (HAL_GPIO_ReadPin(GPIOF, GPIO_PIN_8) != GPIO_PIN_RESET) return false;
    const uint32_t stack = *reinterpret_cast<volatile uint32_t *>(rom_base);
    const uint32_t reset = *reinterpret_cast<volatile uint32_t *>(rom_base + 4U);
    // Refuse a corrupt/unexpected ROM vector before touching USB or clocks.
    return !(stack <= 0x20000000UL || stack > 0x20004000UL || (stack & 7U) ||
             !(reset & 1U) || reset < rom_base || reset >= rom_base + 0x3000UL);
}

/* Runs only at start, from rurp_rom_boot_early(): the IWDG and the VPP
 * driver are not started, and main has put the shield in safe idle. */
void jump_to_rom() {
    const uint32_t stack = *reinterpret_cast<volatile uint32_t *>(rom_base);
    const uint32_t reset = *reinterpret_cast<volatile uint32_t *>(rom_base + 4U);
    NVIC_DisableIRQ(USB_IRQn);
    __HAL_RCC_USB_FORCE_RESET();
    __HAL_RCC_USB_RELEASE_RESET();
    __HAL_RCC_USB_CLK_DISABLE();

    // Fixed 1.5k D+ pull-up: stopping USB alone does not signal detach.
    // Sink it briefly as open-drain GPIO (~2.2mA), D- stays high impedance.
    __HAL_RCC_GPIOA_CLK_ENABLE();
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_12, GPIO_PIN_RESET);
    GPIO_InitTypeDef dp = {};
    dp.Pin = GPIO_PIN_12;
    dp.Mode = GPIO_MODE_OUTPUT_OD;
    dp.Pull = GPIO_NOPULL;
    dp.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOA, &dp);
    HAL_Delay(100U);

    __HAL_RCC_TIM3_FORCE_RESET();
    __HAL_RCC_TIM3_RELEASE_RESET();
    __HAL_RCC_TIM3_CLK_DISABLE();
    if (HAL_RCC_DeInit() != HAL_OK) {
        // Recover through the known application startup; BOOT0 must be low.
        NVIC_SystemReset();
    }
    __disable_irq();
    SysTick->CTRL = 0U;
    SysTick->LOAD = 0U;
    SysTick->VAL = 0U;
    NVIC->ICER[0] = 0xFFFFFFFFUL;
    NVIC->ICPR[0] = 0xFFFFFFFFUL;
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk | SCB_ICSR_PENDSVCLR_Msk;
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    MODIFY_REG(SYSCFG->CFGR1, SYSCFG_CFGR1_MEM_MODE, 1U);
    SCB->VTOR = rom_base;
    __set_CONTROL(0U);
    __DSB();
    __ISB();

    // Release D+ immediately before the ROM initializes its USB controller.
    // Shield control pins remain actively safe until ROM takes ownership.
    __HAL_RCC_GPIOA_CLK_ENABLE();
    dp.Mode = GPIO_MODE_INPUT;
    HAL_GPIO_Init(GPIOA, &dp);
    enter_rom(stack, reset);
}
}
#endif

extern "C" void rurp_rom_boot_poll(void) {
#if RURP_MICROPETAL_ROM_TOUCH
    if (!py32_usb_take_rom_request() || !rom_entry_allowed()) return;
    // Boost off and the DAC at its safe code before the reset.
    rurp_disable_vpp_control();
    rurp_board_safe_idle();
    rom_request.magic = rom_request_magic;
    rom_request.check = ~rom_request_magic;
    __DSB();
    NVIC_SystemReset();
#endif
}

extern "C" void rurp_rom_boot_early(void) {
#if RURP_MICROPETAL_ROM_TOUCH
    const bool requested = rom_request.magic == rom_request_magic &&
                           rom_request.check == ~rom_request_magic;
    // Clear first, so a refused or failed entry never repeats at the next start.
    rom_request.magic = 0U;
    rom_request.check = 0U;
    if (requested && rom_entry_allowed()) jump_to_rom();
#endif
}
