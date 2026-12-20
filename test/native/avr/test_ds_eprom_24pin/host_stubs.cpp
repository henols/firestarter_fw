/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The virtual socket owns the register I/O, the data bus and the CE/OE pins
 * (_shared/ds_socket.inc).
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

extern "C" {
#include "rurp_shield.h"
#include "rurp_types.h"
}

#include "../_shared/ds_socket.inc"
