/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * A static RAM or parallel F-RAM (protocols 0x0E, 0x27, 0x28, 0x29), from:
 *
 *   HM6264A.pdf  Hitachi HM6264A: p. 3 Truth Table. WE L, CS1 L, CS2 H is a
 *     write (with OE H or L); WE H, CS1 L, CS2 H, OE L is a read.
 *   FM16W08.pdf  Cypress FM16W08, 001-86210 Rev. *F: p. 4 "Memory
 *     Operation": the address is latched on the falling edge of CE, and a
 *     write with WE low before CE falls is a CE-controlled write; p. 13
 *     Functional Truth Table.
 *
 * The write and read pulse times are in nanoseconds. The virtual clock does
 * not measure code time, so they are not checked.
 *
 * Faults: a stuck bit (a bit of one byte that always reads 0 or 1), and an
 * address line that is open, so two addresses select one cell.
 */

#pragma once

#include <vector>

#include "../ds_socket.h"

namespace ds {

class Sram : public Chip {
public:
    Sram(const char* part, uint32_t size) : name(part), cells(size, 0x00) {}

    const char* name;
    std::vector<uint8_t> cells;
    uint32_t stuck_address = 0xFFFFFFFF;
    uint8_t stuck_mask = 0;     /* the bits that are stuck */
    uint8_t stuck_value = 0;    /* their value */
    uint32_t open_address_bit = 0; /* fault: this address bit is not decoded */
    uint32_t writes = 0;

    uint8_t at(uint32_t address) const {
        uint32_t a = cell(address);
        uint8_t v = cells[a];
        if (a == stuck_address) {
            v = (uint8_t)((v & ~stuck_mask) | (stuck_value & stuck_mask));
        }
        return v;
    }

    void strobe(uint32_t address, uint8_t data, bool we_low, uint64_t start_us, uint64_t end_us) override {
        (void)start_us;
        (void)end_us;
        if (!we_low) {
            return;
        }
        writes++;
        cells[cell(address)] = data;
    }

    uint8_t read(uint32_t address, uint64_t t_us) override {
        (void)t_us;
        return at(address);
    }

private:
    uint32_t cell(uint32_t address) const {
        return (address % cells.size()) & ~open_address_bit;
    }
};

}  // namespace ds
