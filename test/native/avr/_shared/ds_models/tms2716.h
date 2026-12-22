/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The TI TMS2716, from firestarter_app/datasheets/Memory_Datasheets/28/
 * Memory_Datasheets/28/TMS2716.pdf (TI, December 1979, revised May 1982). It is not the Intel
 * 2716: it has three supplies and no VPP pin.
 *
 *   p.1 pins: 18 /CS (program), 19 VDD, 20 A10, 21 VBB, 24 VCC (PE)
 *   p.2 program: VCC (PE) to +12 V or 0 V, then +26 V pulses of 0.1-1 ms on
 *       pin 18, N loops over the array with N x tw(PR) >= 100 ms
 *   p.3 VBB -4.75 to -5.25 V, VDD 11.4-12.6 V, VCC 4.75-5.25 V, VIH(PR)
 *       25-27 V; note 1: every absolute maximum rating is "with respect to
 *       the most-negative supply voltage, VBB (substrate)"
 *
 * On the shield, with the DIP24_2716 pin map of the database row: pin 18 is
 * the /CE line, pin 19 is the A10 line, pin 20 is the /OE line, pin 21 gets
 * the VPP rail (JP4) or 0 V, and pin 24 is VCC 5 V. The model reads them so:
 * VBB = the VPP pin (Pins::vpp_mv), A10 = the /OE line, VDD = the A10 line.
 *
 * The keys:
 *   supplies        (HARDWARE) the shield has no -5 V for VBB and drives VDD
 *                   (pin 19) as a logic address line, not at +12 V
 *   program_levels  (HARDWARE) the firmware drives the data pins: a program
 *                   needs VCC (PE) at +12 V or 0 V and +26 V pulses on pin 18
 *   vbb_positive    (HARDWARE) pin 21 (VBB) above 0 V. VBB is the substrate
 *                   and the most negative supply. The database row puts the
 *                   VPP rail on it.
 *
 * Every key is HARDWARE: the shield cannot supply the part, so it cannot do
 * any operation of the part. A test prints the rules as a warning (#272).
 *
 * Not in the model, with the reason:
 *   - the program loop (p.2): Pins carries no voltage for pin 18, and the
 *     shield can drive neither +26 V on pin 18 nor +12 V on pin 24.
 *   - a reference read with the datasheet supplies: Pins carries no negative
 *     voltage, so a test cannot show a correct VBB. A read gives the array
 *     and the model records "supplies".
 */

#pragma once

#include <string.h>

#include <vector>

#include "../ds_socket.h"

namespace ds {

class Tms2716 : public Chip {
public:
    Tms2716() : mem(0x800, 0xFF) {}

    std::vector<uint8_t> mem;

    void pins(const Pins& p, uint64_t t) override {
        cur = p;
        if (!have) {
            have = true;
            rule(t, HARDWARE, "supplies", "TMS2716: VBB must be -5 V on pin 21 and VDD +12 V on pin 19; the shield has "
                 "no negative supply and drives pin 19 as an address line [Memory_Datasheets/28/TMS2716.pdf p.1, "
                 "p.3]");
        }
        if (p.vpp_mv > 0) {
            rule(t, HARDWARE, "vbb_positive", "TMS2716: %u mV on pin 21 (VBB); VBB is -5 V, the most negative supply, "
                 "and every rating refers to it [Memory_Datasheets/28/TMS2716.pdf p.3 note 1]", p.vpp_mv);
        }
        if (p.data_driven) {
            rule(t, HARDWARE, "program_levels", "TMS2716: data driven into the part; a program needs VCC (PE) at "
                 "+12 V or 0 V and +26 V pulses on pin 18 [Memory_Datasheets/28/TMS2716.pdf p.2, p.3]");
        }
    }

    /* p.1: with chip select low the outputs are on. */
    bool outputs_enabled(const Pins& p) const override { return p.ce_low && !p.data_driven; }

    uint8_t read(uint32_t address, uint64_t t) override {
        (void)t;
        /* A10 is pin 20, the /OE line of the shield. */
        const uint32_t a = (address & 0x3FFu) | (cur.oe_low ? 0u : 0x400u);
        return mem[a];
    }

private:
    Pins cur{};
    bool have = false;
};

}  // namespace ds
