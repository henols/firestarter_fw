/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Suite-specific extensions:
 *   - HOST_STUBS_REAL_REGISTER_UTILS: the real register cache and latch
 *     writes, recorded as strobes (data byte, then LE pin high and low).
 *   - HOST_STUBS_CUSTOM_READ_DATA_BUFFER: a data read can simulate a strobe
 *     glitch, so that the control latch captures the byte the chip drives.
 */

#include <stdint.h>
#include <stddef.h>
#include <string.h>

extern "C" {
#include "rurp_shield.h"
#include "rurp_types.h"
}

#define HOST_STUBS_REAL_REGISTER_UTILS
#define HOST_STUBS_CUSTOM_READ_DATA_BUFFER

#include "../_shared/host_stubs_common.inc"
#include "../_shared/real_register_utils.inc"

static int s_glitch_on_read = -1;
static uint8_t s_chip_byte = 0xFF;
static int s_read_count = 0;

extern "C" void set_read_glitch(int read_index, uint8_t chip_byte) {
    s_glitch_on_read = read_index;
    s_chip_byte = chip_byte;
    s_read_count = 0;
}

extern "C" uint8_t rurp_read_data_buffer() {
    if (s_read_count == s_glitch_on_read) {
        /* The control latch enable glitches while the chip drives the bus. */
        strobe_push(STROBE_KIND_DATA, 0, s_chip_byte);
        strobe_push(STROBE_KIND_PIN, CONTROL_REGISTER, 1);
        strobe_push(STROBE_KIND_PIN, CONTROL_REGISTER, 0);
    }
    s_read_count++;
    return s_chip_byte;
}

/* The byte that the physical control latch holds: the data byte on the bus
 * at the last rising edge of its LE pin. Returns -1 if no strobe set it. */
extern "C" int control_latch_value() {
    int value = -1;
    int bus = -1;
    for (int i = 0; i < s_strobe_count; i++) {
        if (s_strobes[i].kind == STROBE_KIND_DATA) {
            bus = s_strobes[i].value;
        } else if (s_strobes[i].pin == CONTROL_REGISTER && s_strobes[i].value == 1) {
            value = bus;
        }
    }
    return value;
}
