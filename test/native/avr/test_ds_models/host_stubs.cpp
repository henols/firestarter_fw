/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The virtual socket owns the register I/O, the data bus and the CE/OE pins
 * (_shared/ds_socket.inc). Each test_* directory is its own program, so each
 * suite includes the socket once, here.
 */

#include "../_shared/ds_socket.inc"
