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
 * (Chip::pins), as the socket does. read() calls Chip::read only when
 * Chip::outputs_enabled() is true, as the socket does. Otherwise it calls
 * Chip::floating_read and returns 0xFF (a floating bus).
 *
 * The pins have the four levels of the socket (ds_socket.h, Level). For a
 * part with VPP on /OE (G/VPP), oe() also sets the OE/VPP pin level
 * (LOGIC_LOW or LOGIC_HIGH), and vpp() puts VPP or VPE on it. oe_hv() puts
 * VPP or VPE on /OE of a part whose VPP is not on /OE.
 *
 * Writes are as in the socket: a write cycle is /CE and /WE low with /OE
 * high. The later fall latches the address, the first rise latches the data
 * (Chip::strobe with we_low true). /OE low stops the cycle with no write. A
 * /CE pulse with /WE high all the time is Chip::strobe with we_low false.
 * we() is pgm() under the name of a /WE pin.
 */

#pragma once

#include "ds_filter.h"
#include "ds_socket.h"

namespace ds {

class PinDriver {
public:
    PinDriver(Chip& chip, bool vpp_on_oe) : c(chip), vpp_on_oe_(vpp_on_oe) {
        p.address = 0;
        p.data = 0xFF;
        p.data_driven = false;
        p.ce_low = false;
        p.oe_low = false;
        p.we_low = false;
        p.vcc = LOGIC_HIGH;
        p.vpp = LOGIC_HIGH;
        p.a9 = LOGIC_LOW;
        p.oe = LOGIC_HIGH;
        p.lines = 0;
        push();
    }

    uint64_t t = 0;
    Pins p;

    void wait(uint64_t us) { t += us; }

    void address(uint32_t a) {
        p.address = a;
        if (!a9_hv) {
            p.a9 = (a >> 9) & 1 ? LOGIC_HIGH : LOGIC_LOW;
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
        if (!oe_hv_on) {
            p.oe = low ? LOGIC_LOW : LOGIC_HIGH;
        }
        if (vpp_on_oe_ && !vpp_hv) {
            p.vpp = low ? LOGIC_LOW : LOGIC_HIGH;
        }
        push();
    }
    /* VPP or VPE on /OE; a logic level gives back the /OE logic level. */
    void oe_hv(Level l) {
        oe_hv_on = is_hv(l);
        p.oe = oe_hv_on ? l : (p.oe_low ? LOGIC_LOW : LOGIC_HIGH);
        push();
    }
    void pgm(bool low) {
        p.we_low = low;
        push();
    }
    void we(bool low) { pgm(low); }
    /* Bus lines that are not address pins of the part (Pins::lines). */
    void lines(uint32_t l) {
        p.lines = l;
        push();
    }
    /* One write cycle as the datasheet draws it (/CE-controlled: /WE low
     * first, a /CE pulse of 1 us): address, data, /CE low, /CE high. /OE
     * stays high. */
    void write(uint32_t a, uint8_t d) {
        address(a);
        data(d);
        we(true);
        ce(true);
        wait(1);
        ce(false);
        we(false);
    }
    /* A level on the VPP pin. For G/VPP: a logic level gives back the /OE
     * logic level. */
    void vpp(Level l) {
        if (vpp_on_oe_) {
            vpp_hv = is_hv(l);
            p.vpp = vpp_hv ? l : (p.oe_low ? LOGIC_LOW : LOGIC_HIGH);
        } else {
            p.vpp = l;
        }
        push();
    }
    /* VPP or VPE on A9; a logic level gives back the level of address bit 9. */
    void a9(Level l) {
        a9_hv = is_hv(l);
        p.a9 = a9_hv ? l : ((p.address >> 9) & 1 ? LOGIC_HIGH : LOGIC_LOW);
        push();
    }
    /* VCC on (LOGIC_HIGH) or off (LOGIC_LOW). */
    void vcc(Level l) {
        p.vcc = l;
        push();
    }
    /* A read: 1 us after the call, like rurp_read_data_buffer(). */
    uint8_t read() {
        t += 1;
        if (c.outputs_enabled(p)) {
            return c.read(p.address, t);
        }
        c.floating_read(p, t);
        return 0xFF;
    }

private:
    Chip& c;
    bool vpp_on_oe_;
    bool vpp_hv = false;
    bool a9_hv = false;
    bool oe_hv_on = false;
    /* The write cycle and the /CE pulse in progress (as in ds_socket.inc). */
    bool writing = false;
    uint64_t write_start = 0;
    uint32_t write_address = 0;
    bool ce_was_low = false;
    bool ce_had_write = false;
    bool ce_oe_low_at_fall = false;
    uint64_t ce_fall = 0;
    uint32_t ce_address = 0;

    void push() {
        if (p.ce_low && !ce_was_low) {
            ce_had_write = false;
            ce_fall = t;
            ce_address = p.address;
            ce_oe_low_at_fall = p.oe_low;
        }
        c.pins(p, t);
        const bool w = p.ce_low && p.we_low && !p.oe_low;
        if (w && !writing) {
            writing = true;
            write_start = t;
            write_address = p.address;
            ce_had_write = true;
        } else if (!w && writing) {
            writing = false;
            if (!p.oe_low) {
                c.strobe(write_address, p.data, true, write_start, t);
            }
        }
        if (!p.ce_low && ce_was_low && !ce_had_write && !ce_oe_low_at_fall && !p.oe_low) {
            c.strobe(ce_address, p.data, false, ce_fall, t);
        }
        ce_was_low = p.ce_low;
    }
};

}  // namespace ds
