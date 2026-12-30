/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The virtual socket (see ds_socket.h). A test_ds_* suite's host_stubs.cpp
 * includes this file, and nothing else does. It defines the opt-out flags
 * that host_stubs_common.inc reads, so it includes that file itself.
 *
 * The firmware's real register code comes from real_register_utils.inc
 * (include/rurp_register_utils.h and rurp_hw_rev_utils.h). The socket
 * supplies the board functions under it: the data bus, the data direction,
 * the latch-enable pins and the CE/OE pins.
 */

#define HOST_STUBS_REAL_REGISTER_UTILS
#define HOST_STUBS_CUSTOM_CONTROL_PIN
#define HOST_STUBS_CUSTOM_DATA_BUFFER
#define HOST_STUBS_CUSTOM_READ_DATA_BUFFER
#define HOST_STUBS_CUSTOM_VOLTAGE_MV
#define HOST_STUBS_CUSTOM_DATA_DIRECTION

#include <unity.h>

#include "ds_socket.h"
#include "host_stubs_common.inc"
#include "real_register_utils.inc"
/* The real command entry points (eprom_read, eprom_erase,
 * eprom_check_chip_id) with their gates. ds::run() calls them the way
 * firestarter.cpp loop() does. */
#include "../../../../src/eprom_operations.cpp"

namespace ds {

static Chip* g_chip = nullptr;
static bus_config_t g_bus;
static const ShieldMap* g_map = &kShieldRev22;
static uint8_t g_pins = 32; /* the package of the part */
static uint8_t g_route_phys = 0;    /* the VPP route of the part, physical bit */
static uint8_t g_vpp_socket = 0;    /* the socket pin of the part's VPP pin; 0: none */
static uint8_t g_allowed_phys = 0;  /* the routes that may carry a high voltage */
/* The route bits whose rail reaches a pin of the part: A9 and /OE always,
 * the P1 node only when it is the route of the part's VPP pin (a jumper
 * route connects only where the part needs it). */
static uint8_t g_route_bits = 0;

/* The data bus and the three latches. g_phys is the physical control byte. */
static uint8_t g_data_bus = 0;
static bool g_data_driven = false;
static uint8_t g_lsb = 0;
static uint8_t g_msb = 0;
static uint8_t g_phys = 0;
static uint8_t g_latch_enable = 0;

static bool g_ce_low = false;
static bool g_oe_low = false;

static uint64_t g_now_us = 0;
static uint16_t g_reading_mv = 0;
static bool g_regulator_on = false;

/* The /CE pulse in progress (for Chip::strobe with we_low false). */
static uint64_t g_ce_fall_us = 0;
static uint32_t g_ce_address = 0;
static bool g_ce_oe_low_at_fall = false;
static bool g_ce_had_write = false;

/* The write cycle in progress: /CE and /WE low, /OE high. */
static bool g_write_active = false;
static uint64_t g_write_start_us = 0;
static uint32_t g_write_address = 0;

static bool g_vpp_on = false;

static bool g_vcc_on = true;
static Pins g_last_pins;
static bool g_have_last_pins = false;

/* The rail: +5 V through L1 and D1 while Q7 is low (LOGIC_HIGH). While Q7
 * is high, VPP with the drop divider (Q0) on, else VPE. */
Level rail() {
    if (!g_regulator_on) {
        return LOGIC_HIGH;
    }
    return (g_phys & kQ0VpeToVpp) ? VPP : VPE;
}

uint32_t bus_lines_now() {
    uint32_t lines = (uint32_t)g_lsb | ((uint32_t)g_msb << 8);
    if (g_phys & g_map->line16) {
        lines |= (uint32_t)1 << 16;
    }
    if (g_phys & g_map->line20) {
        lines |= (uint32_t)1 << 20;
    }
    if (g_phys & g_map->line21) {
        lines |= (uint32_t)1 << 21;
    }
    if (g_phys & g_map->line22) {
        lines |= (uint32_t)1 << 22;
    }
    return lines;
}

static bool line_high(uint32_t lines, uint8_t line) {
    return line < 32 && ((lines >> line) & 1u) != 0;
}

/* The part's A0..An, from the bus lines through the handle's pin map. */
static uint32_t chip_address(uint32_t lines) {
    uint32_t address = 0;
    for (int i = 0; i < ADDRESS_LINES_SIZE; i++) {
        const uint8_t line = g_bus.address_lines[i];
        if (line == 0xFF) {
            break;
        }
        if (line_high(lines, line)) {
            address |= (uint32_t)1 << i;
        }
    }
    return address;
}

static Level logic(bool high) {
    return high ? LOGIC_HIGH : LOGIC_LOW;
}

/* The level on the VCC pin of the part. Rev 2.x: a 28-pin part gets VCC from
 * P30 and a 24-pin part from P28. Each is +5 V through a MMBT3906 while its
 * bus line is high, else 0 V through a 4k7 pull-down (KiCad rev2, rev21 and
 * rev23). A 32-pin part gets the +5 V rail on socket pin 32. Rev 0/1: JP1
 * (24-pin) or JP2 (28-pin) gives the +5 V rail. */
static Level vcc_now(uint32_t lines) {
    if (g_map->switched_vcc) {
        if (g_pins == 28) {
            return logic(line_high(lines, kP30Line));
        }
        if (g_pins == 24) {
            return logic(line_high(lines, kP28Line));
        }
    }
    return LOGIC_HIGH;
}

Pins pins_now() {
    const uint32_t lines = bus_lines_now();
    const Level r = rail();
    Pins p;
    p.address = chip_address(lines);
    p.lines = lines;
    p.data = g_data_bus;
    p.data_driven = g_data_driven;
    p.ce_low = g_ce_low;
    p.oe_low = g_oe_low;
    p.we_low = g_bus.rw_line != 0xFF && !line_high(lines, g_bus.rw_line);
    p.vcc = vcc_now(lines);
    p.oe = (g_phys & kQ2VpeOe) ? r : logic(!g_oe_low);
    if (g_route_phys == kQ2VpeOe) {
        p.vpp = p.oe;
    } else if (g_route_phys == kQ3P1Vpp) {
        /* With Q3 off: the logic level of the bus line of the socket pin,
         * through its Schottky diode. On Rev 2.x line 21 is Q3 itself, so
         * socket pin 1 is LOGIC_LOW then (its pull-down). */
        p.vpp = (g_phys & kQ3P1Vpp) ? r : logic(line_high(lines, p1_pin_line(g_vpp_socket)));
    } else {
        p.vpp = LOGIC_LOW;
    }
    /* A part whose datasheet VPP is above what the drop divider gives gets
     * the rail at VPE on its VPP pin: that is its VPP. */
    if (p.vpp == VPE && g_chip && g_chip->vpp_min_mv() > kDropDividerMaxVppMv) {
        p.vpp = VPP;
        if (g_route_phys == kQ2VpeOe) {
            p.oe = VPP;
        }
    }
    const uint8_t a9_line = g_bus.address_lines[9];
    p.a9 = (g_phys & kQ1A9Vpp) ? r : logic(a9_line != 0xFF && line_high(lines, a9_line));
    return p;
}

uint8_t physical_control() {
    return g_phys;
}

/* Called after every change of a latch, the data bus, /CE or /OE. */
static void update() {
    const bool regulator = (g_phys & kQ7RegOn) != 0;
    g_regulator_on = regulator;

    /* The rail at VPP or VPE on a route that the part's datasheet does not
     * allow a high voltage (Chip::high_voltage_pins). */
    const uint8_t stray = (uint8_t)(g_phys & g_route_bits & ~g_allowed_phys);
    if (stray && is_hv(rail()) && g_chip) {
        g_chip->rule(g_now_us, FIRMWARE, "stray_hv",
                     "physical control 0x%02X puts the rail (%s) on %s, which the datasheet does not allow a "
                     "high voltage",
                     (unsigned)g_phys, level_name(rail()),
                     (stray & kQ1A9Vpp) ? "A9" : "a pin that is not the part's VPP pin");
    }

    const bool vpp = regulator && g_route_phys != 0 && (g_phys & g_route_phys) != 0;
    if (vpp != g_vpp_on) {
        g_vpp_on = vpp;
        if (g_chip) {
            g_chip->vpp(vpp, g_now_us);
        }
    }

    const Pins p = pins_now();
    if ((p.vcc == LOGIC_HIGH) != g_vcc_on) {
        g_vcc_on = p.vcc == LOGIC_HIGH;
        if (g_chip) {
            g_chip->vcc_switched(g_vcc_on, g_now_us);
        }
    }
    /* Every row of the mode table of a part has VCC at its operating level,
     * and the EPROM datasheets apply VCC before VPP. On Rev 2.x the
     * firmware switches the VCC of a 24-pin or 28-pin part with a bus line. */
    if (g_chip && p.vcc == LOGIC_LOW && (p.ce_low || ((g_phys & g_route_bits) && regulator))) {
        g_chip->rule(g_now_us, FIRMWARE, "vcc_off",
                     "%s with the VCC pin of the part at LOGIC_LOW (physical control 0x%02X, bus lines 0x%06lX); every mode "
                     "of the part's mode table has VCC at its operating level [the part's mode table; shield: P28 "
                     "follows bus line 13, P30 bus line 20]",
                     p.ce_low ? "/CE low" : "the rail on a pin of the part", (unsigned)g_phys,
                     (unsigned long)bus_lines_now());
    }
    /* Two drivers on D0..D7: the shield (DDRD output, uno_rurp_shield.cpp
     * rurp_set_data_output) and the outputs of the part. */
    if (g_chip && p.vcc == LOGIC_HIGH && p.data_driven && g_chip->outputs_enabled(p)) {
        g_chip->rule(g_now_us, FIRMWARE, "bus_contention",
                     "the shield drives D0-D7 (%02Xh) while /CE and /OE are low and the part drives them too; "
                     "in the read mode of the part's mode table the part drives the outputs, so no other driver "
                     "may drive them (fix: rurp_set_data_input() before the outputs are enabled) [the read mode "
                     "of the part's mode table]",
                     (unsigned)p.data);
    }
    if (!g_have_last_pins || p != g_last_pins) {
        g_last_pins = p;
        g_have_last_pins = true;
        if (g_chip) {
            g_chip->pins(p, g_now_us);
        }
    }

    /* The write cycle: the later fall of /CE or /WE latches the address, the
     * first rise latches the data. /OE low stops the cycle with no write. */
    const bool writing = p.ce_low && p.we_low && !p.oe_low;
    if (writing && !g_write_active) {
        g_write_active = true;
        g_write_start_us = g_now_us;
        g_write_address = p.address;
        g_ce_had_write = true;
    } else if (!writing && g_write_active) {
        g_write_active = false;
        if (g_chip && !p.oe_low && p.vcc == LOGIC_HIGH) {
            g_chip->strobe(g_write_address, p.data, true, g_write_start_us, g_now_us);
        }
    }
}

/* A transparent latch copies the data bus. */
static void follow_bus() {
    if (g_latch_enable & LEAST_SIGNIFICANT_BYTE) {
        g_lsb = g_data_bus;
    }
    if (g_latch_enable & MOST_SIGNIFICANT_BYTE) {
        g_msb = g_data_bus;
    }
    if (g_latch_enable & CONTROL_REGISTER) {
        g_phys = g_data_bus;
        /* Q0 is the drop divider on Rev 2.2, and the drop divider and A16 on
         * Rev 0/1. */
        if (g_phys & kQ0VpeToVpp) {
            shield_route_used() = true;
        }
    }
}

void attach(Chip* chip, const bus_config_t& bus, uint8_t pins, Shield board) {
    g_map = board == SHIELD_REV_1 ? &kShieldRev1 : &kShieldRev22;
    g_pins = pins;
    g_chip = chip;
    g_bus = bus;
    /* The board under the socket: the firmware reads this revision. */
    rurp_get_config()->hardware_revision = g_map->revision;
    /* The route of the VPP pin: /OE (socket pin 24, Q2), or the P1 node
     * (Q3) when the shield has a route to that socket pin. */
    const uint8_t vpp = chip ? chip->vpp_pin(pins) : 0;
    g_vpp_socket = vpp ? socket_pin(vpp, pins) : 0;
    g_route_phys = vpp_route(*g_map, g_vpp_socket);
    if (routes_differ(bus, pins, g_vpp_socket)) {
        shield_route_used() = true;
    }
    if (g_vpp_socket && !g_route_phys) {
        /* Rev 0/1: no route reaches socket pin 25 (the host jumper rules say
         * "Not supported on this revision."). */
        char text[160];
        snprintf(text, sizeof text,
                 "WARNING (HARDWARE): no route of this shield reaches socket pin %u, the VPP pin of the part. "
                 "The test does not run.",
                 (unsigned)g_vpp_socket);
        TEST_PASS_MESSAGE(text);
    }
    g_route_bits = (uint8_t)(kQ1A9Vpp | kQ2VpeOe | g_route_phys);
    if (chip) {
        chip->one_rail = true;
        /* Rev 2.x socket pin 1: line 21 is Q3, the switch bit itself. */
        chip->vpp_high_needs_rail_off = g_route_phys == kQ3P1Vpp && p1_pin_line(g_vpp_socket) == 21 &&
                                        g_map->line21 == kQ3P1Vpp;
    }
    const uint8_t hv = chip ? chip->high_voltage_pins() : 0;
    g_allowed_phys = (uint8_t)(g_route_phys | ((hv & HV_A9) ? kQ1A9Vpp : 0) |
                               ((hv & HV_OE) ? kQ2VpeOe : 0));
    g_reading_mv = 5000;
    reset_register_cache(0, 0, 0);
    regulator_off_ms = 0;
    g_data_bus = 0;
    g_data_driven = false;
    g_lsb = 0;
    g_msb = 0;
    g_phys = 0;
    g_latch_enable = 0;
    g_ce_low = false;
    g_oe_low = false;
    g_ce_had_write = false;
    g_write_active = false;
    g_now_us = 0;
    g_regulator_on = false;
    g_vpp_on = false;
    g_have_last_pins = false;
    /* VCC at attach(): with the latches at 0. */
    g_vcc_on = vcc_now(0) == LOGIC_HIGH;
    if (chip) {
        chip->vcc_on = g_vcc_on;
        chip->power_up_in_test = false;
        chip->powered_at_us = 0;
    }
    update();
}

void set_rail_reading_mv(uint16_t mv) {
    g_reading_mv = mv;
}
Chip* attached() { return g_chip; }
Shield shield() { return g_map->shield; }
uint64_t now_us() { return g_now_us; }
void elapse_us(uint64_t us) { g_now_us += us; }
bool vpp_on() { return g_vpp_on; }
bool oe_high_voltage_on() {
    return (g_phys & kQ7RegOn) != 0 && (g_phys & kQ2VpeOe) != 0;
}

}  // namespace ds

extern "C" void rurp_write_data_buffer(uint8_t data) {
    ds::g_data_bus = data;
    ds::g_data_driven = true;
    ds::follow_bus();
    ds::update();
}

extern "C" void rurp_set_data_output() {
    ds::g_data_driven = true;
    ds::update();
}

extern "C" void rurp_set_data_input() {
    ds::g_data_driven = false;
    ds::update();
}

static uint8_t read_data_bus() {
    ds::g_now_us += 1;
    /* The Uno reads PIND: with DDRD at output, that is the shield's own
     * byte (uno_rurp_shield.cpp). */
    if (ds::g_data_driven) {
        return ds::g_data_bus;
    }
    const ds::Pins p = ds::pins_now();
    if (ds::g_chip && p.vcc == ds::LOGIC_HIGH && ds::g_chip->outputs_enabled(p)) {
        return ds::g_chip->read(p.address, ds::g_now_us);
    }
    if (ds::g_chip) {
        ds::g_chip->floating_read(p, ds::g_now_us);
    }
    return 0xFF; /* a floating bus reads high through the pull-ups */
}

extern "C" uint8_t rurp_read_data_buffer() {
    const uint8_t v = read_data_bus();
    return v;
}

extern "C" void rurp_set_control_pin(uint8_t pin, uint8_t state) {
    if (pin == LEAST_SIGNIFICANT_BYTE || pin == MOST_SIGNIFICANT_BYTE || pin == CONTROL_REGISTER) {
        if (state) {
            ds::g_latch_enable |= pin;
            ds::follow_bus();
        } else {
            ds::g_latch_enable &= (uint8_t)~pin;
        }
        ds::update();
        return;
    }
    if (pin == OUTPUT_ENABLE) {
        ds::g_oe_low = (state == 0);
        ds::update();
        return;
    }
    if (pin != CHIP_ENABLE) {
        return;
    }
    if (state == 0 && !ds::g_ce_low) {
        ds::g_ce_low = true;
        ds::g_ce_had_write = false;
        ds::g_ce_fall_us = ds::g_now_us;
        ds::g_ce_address = ds::pins_now().address;
        ds::g_ce_oe_low_at_fall = ds::g_oe_low;
        ds::update();
    } else if (state != 0 && ds::g_ce_low) {
        ds::g_ce_low = false;
        ds::update();
        /* A /CE pulse with no write cycle in it: /WE was high all the time. */
        if (!ds::g_ce_had_write && !ds::g_ce_oe_low_at_fall && !ds::g_oe_low && ds::g_chip &&
            ds::pins_now().vcc == ds::LOGIC_HIGH) {
            ds::g_chip->strobe(ds::g_ce_address, ds::pins_now().data, false, ds::g_ce_fall_us, ds::g_now_us);
        }
    }
}

/* What the firmware measures on the VPP divider. The voltages are always
 * correct (set_rail_reading_mv), so the reading is the target while the
 * regulator is on, else +5 V. */
extern "C" uint16_t rurp_read_voltage_mv() {
    return ds::g_regulator_on ? ds::g_reading_mv : 5000;
}
