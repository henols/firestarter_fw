/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * A pin-level driver for the self-tests of the datasheet models
 * (test_ds_models). It calls the Chip hooks directly, with its own clock. It
 * does not use the socket or the firmware, so a self-test can drive a
 * waveform exactly as a datasheet draws it, or break one rule of it.
 *
 * Each call changes one pin and gives the model the full pin set
 * (Chip::pins), as the socket does. read() calls Chip::read only with /CE
 * and /OE low, as the socket does, and returns 0xFF (a floating bus)
 * otherwise.
 *
 * For a part with VPP on /OE (G/VPP), oe() also sets the OE/VPP pin voltage
 * (0 or 5000 mV), and vpp() puts a high voltage on it.
 */

#pragma once

#include "ds_socket.h"

namespace ds {

class PinDriver {
public:
    PinDriver(Chip& chip, bool vpp_on_oe) : c(chip), g_is_vpp(vpp_on_oe) {
        p.address = 0;
        p.data = 0xFF;
        p.data_driven = false;
        p.ce_low = false;
        p.oe_low = false;
        p.we_low = false;
        p.vcc_mv = kVccMv;
        p.vpp_mv = vpp_on_oe ? kLogicHighMv : kLogicHighMv;
        p.a9_mv = 0;
        push();
    }

    uint64_t t = 0;
    Pins p;

    void wait(uint64_t us) { t += us; }

    void address(uint32_t a) {
        p.address = a;
        if (!a9_hv) {
            p.a9_mv = (a >> 9) & 1 ? kLogicHighMv : 0;
        }
        push();
    }
    void data(uint8_t d) {
        p.data = d;
        p.data_driven = true;
        push();
    }
    /* The shield stops driving D0..D7. */
    void release() {
        p.data_driven = false;
        push();
    }
    void ce(bool low) {
        p.ce_low = low;
        push();
    }
    void oe(bool low) {
        p.oe_low = low;
        if (g_is_vpp && !vpp_hv) {
            p.vpp_mv = low ? 0 : kLogicHighMv;
        }
        push();
    }
    void pgm(bool low) {
        p.we_low = low;
        push();
    }
    /* A voltage on the VPP pin. For G/VPP: mv 0 gives back the /OE logic. */
    void vpp(uint16_t mv) {
        if (g_is_vpp) {
            vpp_hv = mv > kLogicHighMv;
            p.vpp_mv = vpp_hv ? mv : (p.oe_low ? 0 : kLogicHighMv);
        } else {
            p.vpp_mv = mv;
        }
        push();
    }
    /* A voltage on A9; 0 gives back the logic level of address bit 9. */
    void a9(uint16_t mv) {
        a9_hv = mv > kLogicHighMv;
        p.a9_mv = a9_hv ? mv : ((p.address >> 9) & 1 ? kLogicHighMv : 0);
        push();
    }
    void vcc(uint16_t mv) {
        p.vcc_mv = mv;
        push();
    }
    /* A read: 1 us after the call, like rurp_read_data_buffer(). */
    uint8_t read() {
        t += 1;
        if (p.ce_low && p.oe_low) {
            return c.read(p.address, t);
        }
        return 0xFF;
    }
    /* A full read cycle: address, /CE and /OE low, wait, sample, /CE high. */
private:
    Chip& c;
    bool g_is_vpp;
    bool vpp_hv = false;
    bool a9_hv = false;

    void push() { c.pins(p, t); }
};

}  // namespace ds
