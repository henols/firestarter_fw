/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Suite-specific extensions:
 *   - HOST_STUBS_REAL_REGISTER_UTILS: the real register cache, so a test
 *     reads the latched LSB, MSB and control bytes after an address write.
 */

#include <stdint.h>
#include <stddef.h>
#include <string.h>

extern "C" {
#include "rurp_shield.h"
#include "rurp_types.h"
}

#define HOST_STUBS_REAL_REGISTER_UTILS

#include "../_shared/host_stubs_common.inc"
#include "../_shared/real_register_utils.inc"

extern "C" uint8_t latched_lsb() { return lsb_address; }
extern "C" uint8_t latched_msb() { return msb_address; }
extern "C" rurp_register_t latched_control() { return control_register; }
