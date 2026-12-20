/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * A pin map as the host sends it, for the native tests that build a handle
 * without the command decoder.
 */

#pragma once

#include <string.h>

#include <initializer_list>

#include "firestarter.h"

/* Derives address_mask and matching_lines from address_lines, as
 * apply_memory() in src/command_decoder.c does: matching_lines is the count of
 * leading lines that map An to bus line n, and a map with no address lines
 * passes the low 16 address bits straight through. */
inline void derive_address_fields(bus_config_t* bus) {
    bus->address_mask = 0;
    bus->matching_lines = 0;
    uint8_t count = 0;
    while (count < ADDRESS_LINES_SIZE && bus->address_lines[count] != 0xFF) {
        bus->address_mask |= (uint32_t)1 << bus->address_lines[count];
        if (bus->matching_lines == count && bus->address_lines[count] == count) {
            bus->matching_lines = count + 1;
        }
        count++;
    }
    if (count == 0) {
        bus->address_mask = 0xFFFF;
    }
}

/* A pin map (firestarter_app database.get_bus_config): `lines` lists the bus
 * line of A0, A1, ... */
inline bus_config_t pin_map(std::initializer_list<uint8_t> lines, uint8_t rw_line = 0xFF, uint8_t vpp_line = 0xFF,
                            uint32_t static_high_mask = 0) {
    bus_config_t bus;
    memset(&bus, 0, sizeof(bus));
    memset(bus.address_lines, 0xFF, sizeof(bus.address_lines));
    uint8_t count = 0;
    for (uint8_t line : lines) {
        bus.address_lines[count++] = line;
    }
    bus.rw_line = rw_line;
    bus.vpp_line = vpp_line;
    bus.static_high_mask = static_high_mask;
    derive_address_fields(&bus);
    return bus;
}
