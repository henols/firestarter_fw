/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * A static RAM or parallel F-RAM (protocols 0x0E, 0x27, 0x28, 0x29), from:
 *
 *   HM6264A.pdf  Hitachi HM6264A
 *     p. 2  pins: CS2 is pin 26 (active high)
 *     p. 3  Truth Table: WE L, CS1 L, CS2 H is a write with OE H (write
 *           cycle 1) and with OE L (write cycle 2); WE H, CS1 L, CS2 H, OE L
 *           is a read; CS1 H or CS2 L: not selected. Absolute maximum:
 *           terminal voltage 7.0 V
 *     p. 6  tAW (address valid to the end of write), tWR (from the end of
 *           write to the next address change)
 *     p. 8  note 1: a write is the overlap of a low CS1, a high CS2 and a
 *           low WE; notes 3 and 4: tAS and tWR
 *   FM16W08.pdf  Cypress FM16W08, 001-86210 Rev. *F
 *     p. 3  CE: the address is latched at the fall; later address changes
 *           are ignored until the next fall. WE: writes to the latched
 *           address
 *     p. 4  "Memory Operation": CE- and WE-controlled writes, both with the
 *           address latched at the fall of CE; a write ends at the first
 *           rise of WE or CE; with WE low before CE falls the part does not
 *           drive the bus, whatever OE is
 *     p. 5  every access needs its own fall of CE (Figure 2)
 *     p. 7  absolute maximum: input voltage 7.0 V
 *     p. 13 Functional Truth Table, note 10: OE controls only the outputs
 *
 * The write and read pulse times are in nanoseconds. The virtual clock does
 * not measure code time, so they are not checked.
 *
 * Faults: a stuck bit (a bit of one byte that always reads 0 or 1), and an
 * address line that is open, so two addresses select one cell.
 *
 * The feature matrix is in sram_parts.h.
 */

#pragma once

#include <vector>

#include "../ds_socket.h"

namespace ds {

struct SramSpec {
    const char* part;
    const char* cite_write;
    const char* cite_abs;
    uint32_t size;
    /* The bus line of CS2 (HM6264A pin 26), or -1: the part has no CS2. The
     * line depends on the pin map, so the suite sets it. */
    int cs2_line;
    /* FM16W08: the address is latched at the fall of /CE (p.3, p.4). */
    bool latch_address;
    uint16_t abs_max_mv;
};

class Sram : public Chip {
public:
    explicit Sram(const SramSpec& spec) : s(spec), cells(spec.size, 0x00) {}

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

    /* HM6264A p.3: a read is WE H, CS1 L, CS2 H, OE L. FM16W08 p.4: with WE
     * low at the fall of CE the cycle is a write, and the part does not
     * drive the bus. */
    bool outputs_enabled(const Pins& p) const override {
        if (!selected(p) || p.we_low || !p.oe_low) {
            return false;
        }
        return !(s.latch_address && ce_write);
    }

    void pins(const Pins& p, uint64_t t) override {
        uint16_t hv = p.oe_mv;
        hv = p.a9_mv > hv ? p.a9_mv : hv;
        hv = p.vpp_mv > hv ? p.vpp_mv : hv;
        if (hv > s.abs_max_mv) {
            rule(t, FIRMWARE, "hv_abs", "%s: a pin at %u mV; the absolute maximum is %u mV [%s]", s.part, hv,
                 s.abs_max_mv, s.cite_abs);
        }

        if (s.latch_address && p.ce_low && !was_ce_low) {
            latched = p.address; /* FM16W08 p.3, p.4 */
            ce_write = p.we_low;
        }
        was_ce_low = p.ce_low;

        /* HM6264A p.8 note 1: the overlap of a low CS1, a high CS2 and a low
         * WE, whatever OE is (p.3). FM16W08 p.13: CE low and WE low. */
        const bool w = selected(p) && p.we_low;
        if (w && !writing) {
            writing = true;
            write_address = s.latch_address ? latched : p.address;
        } else if (w && !s.latch_address && p.address != write_address) {
            rule(t, FIRMWARE, "address_change_in_write",
                 "%s: the address changes from 0x%04X to 0x%04X during the write; it must be valid from tAS before "
                 "the start to tWR after the end of the write [%s]",
                 s.part, (unsigned)write_address, (unsigned)p.address, s.cite_write);
        }
        if (w) {
            write_data = p.data_driven ? p.data : 0xFF;
        }
        if (!w && writing) {
            /* The data is latched at the end of the write (HM6264A p.7-8
             * tDW, tDH; FM16W08 p.4). */
            writing = false;
            writes++;
            cells[cell(write_address)] = write_data;
        }
    }

    uint8_t read(uint32_t address, uint64_t t_us) override {
        (void)t_us;
        /* FM16W08 p.4: "changing address values will have no effect on the
         * memory operation after the address is latched". */
        return at(s.latch_address ? latched : address);
    }

private:
    const SramSpec& s;
    bool was_ce_low = false;
    bool ce_write = false;
    uint32_t latched = 0;
    bool writing = false;
    uint32_t write_address = 0;
    uint8_t write_data = 0xFF;

    bool selected(const Pins& p) const {
        return p.ce_low && (s.cs2_line < 0 || ((p.lines >> s.cs2_line) & 1));
    }

    uint32_t cell(uint32_t address) const {
        return (address % cells.size()) & ~open_address_bit;
    }
};

}  // namespace ds
