/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 */

#ifndef __FLASH_INTEL_H__
#define __FLASH_INTEL_H__

#ifdef __cplusplus
extern "C" {
#endif
#include "firestarter.h"

    /* The bound of the erase poll: the 28F001BX datasheet gives a main block
     * erase of at most 20.9 s, plus 1.1 s for the start of the poll. The poll
     * sends the keep-alive line (ERASE_KEEP_ALIVE_MS), so the host keeps
     * waiting for the reply. */
    #define FLASH_INTEL_ERASE_TIMEOUT_MS 22000U

    void configure_flash_intel(firestarter_handle_t* handle);

#ifdef __cplusplus
}
#endif

#endif // __FLASH_INTEL_H__
