#pragma once

/*
 * The start decision of platform/py32f071/src/main.cpp after the ROM loader
 * GO command.
 */

#include <stdbool.h>
#include <stdint.h>

/* The ROM loader starts the application with GO and leaves system memory
 * mapped at address 0 (SYSCFG MEM_MODE not 0). Such a start keeps the
 * loader's clocks, USB controller, interrupt state and stack. A system reset
 * after main flash is mapped at 0 gives the cold-start state. With BOOT0 high
 * a reset boots the loader, so the application starts without the reset. */
static inline bool py32_go_start_needs_reset(uint32_t mem_mode, bool boot0_high) {
    return mem_mode != 0U && !boot0_high;
}
