/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The virtual socket of the test_ds_* suites: it turns the shield signals that
 * the real handlers drive back into the pin levels of the part in the socket,
 * and gives them to a datasheet model of that part (_shared/ds_models/).
 *
 * The suite's host_stubs.cpp includes ds_socket.inc, which owns the register
 * I/O, the data bus and the CE/OE pins. The test file includes ds_harness.h.
 *
 * What the socket models:
 *   - The address the part sees: the LSB and MSB latches and the address bits
 *     of the control register give the shield bus lines, and the handle's
 *     bus_config gives the part's A0..An on those lines.
 *   - /WE (or /PGM): the bus line bus_config.rw_line.
 *   - /CE and /OE: rurp_set_control_pin(CHIP_ENABLE / OUTPUT_ENABLE).
 *   - The programming voltage on the part's VPP pin: the route bit that the
 *     shield wiring of the fixture names, together with the regulator bit.
 *     The control register values are the LOGICAL ones, before
 *     rurp_map_ctrl_reg_for_hardware_revision().
 *   - Time: one virtual clock. delay(), delayMicroseconds(), millis() and
 *     micros() all use it, and each data-bus read adds 1 us.
 *
 * The limit of the clock: code runs in zero time on the host, so the clock is
 * always EARLIER than the time on an AVR. A model can check a MINIMUM time
 * (a pulse width, a setup time, a write cycle before the next command). It
 * cannot check a MAXIMUM time that depends on how fast the AVR runs (for
 * example the byte-load window t_BLC of a page write).
 */

#pragma once

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>

#include <string>
#include <vector>

#include "firestarter.h"
#include "rurp_pinout.h"
#include "rurp_shield.h"

namespace ds {

/* One break of a datasheet rule, with the time and the citation. */
struct Violation {
    uint64_t t_us;
    std::string rule;
};

/* A behavioral model of one part, written from its datasheet. */
class Chip {
public:
    virtual ~Chip() {}

    /* /CE went low and then high again while /OE was high. `we_low` is the
     * level of the part's /WE or /PGM line during the pulse. The address is
     * the one on the pins at the falling edge of /CE, the data the one at the
     * rising edge. */
    virtual void strobe(uint32_t address, uint8_t data, bool we_low, uint64_t start_us, uint64_t end_us) = 0;

    /* Every /CE edge, before strobe() on a rising edge. `address` and `data`
     * are on the pins at the edge; `oe_low` is the logic level of /OE. For a
     * part whose program pulse is /CE high (the 2716). */
    virtual void ce_edge(bool ce_low, uint32_t address, uint8_t data, bool oe_low, uint64_t t_us) {
        (void)ce_low;
        (void)address;
        (void)data;
        (void)oe_low;
        (void)t_us;
    }

    /* A read with /CE and /OE low. */
    virtual uint8_t read(uint32_t address, uint64_t t_us) = 0;

    /* The programming voltage on the part's VPP pin went on or off. */
    virtual void vpp(bool on, uint64_t t_us) {
        (void)on;
        (void)t_us;
    }

    /* The high voltage on A9 (the identifier mode) went on or off. */
    virtual void a9_high_voltage(bool on, uint64_t t_us) {
        (void)on;
        (void)t_us;
    }

    void violate(uint64_t t_us, const char* fmt, ...) {
        char buf[240];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        violations.push_back(Violation{t_us, buf});
    }

    /* All violations, one per line, for an assertion message. */
    std::string violations_text() const {
        std::string out;
        for (size_t i = 0; i < violations.size() && i < 4; i++) {
            char head[32];
            snprintf(head, sizeof(head), "[t=%llu us] ", (unsigned long long)violations[i].t_us);
            out += head;
            out += violations[i].rule;
            out += "; ";
        }
        if (violations.size() > 4) {
            out += "...";
        }
        return out;
    }

    std::vector<Violation> violations;
};

/* How the shield reaches the part's high-voltage pins, for one fixture. */
struct Wiring {
    /* The LOGICAL control-register bit that puts the programming voltage on the
     * part's VPP pin: CTRL_VPE_ENABLE (the OE/VPP line), CTRL_VPP_P1_ENABLE
     * (socket pin 1, or pin 21 of a 24-pin part through JP4), or 0 for a part
     * without a VPP pin. */
    rurp_register_t vpp_route;
    /* True when the datasheet allows a high voltage on A9 (identifier mode). */
    bool a9_high_voltage_allowed;
    /* CTRL_VPE_ENABLE when the datasheet allows a high voltage on /OE as well
     * as on VPP (28F001BX.pdf p. 12 note 8: /OE at VHH for the boot block),
     * else 0. */
    rurp_register_t oe_high_voltage_route = 0;
};

/* Connects a model and the handle's pin map to the socket, and resets the
 * clock and every pin. Call it before configure_memory(). */
void attach(Chip* chip, const bus_config_t& bus, Wiring wiring);

/* The rail voltage that rurp_read_voltage_mv() reports. */
void set_rail_mv(uint16_t mv);

uint64_t now_us();
void elapse_us(uint64_t us);

/* True when the socket saw a high voltage reach a pin that the fixture does
 * not route it to. The text names the control value. */
bool stray_high_voltage(std::string* text);

/* The number of data-bus reads and of /CE strobes with /OE high. */
uint32_t read_count();
uint32_t strobe_count();

/* True when the programming voltage is on the part's VPP pin now. */
bool vpp_on();

/* The regulated rail is on the /OE line (CTRL_VPE_ENABLE). */
bool oe_high_voltage_on();

}  // namespace ds
