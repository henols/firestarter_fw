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

#include <math.h>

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
static uint8_t g_route_phys = 0;    /* the VPP route of the part, physical bit */
static uint8_t g_allowed_phys = 0;  /* the routes that may carry a high voltage */

/* The physical route bits: VPE on A9, on the OE/VPP line, and on pin 1. */
static const uint8_t kRouteBits = CTRL_VPP_A9_ENABLE_REV2 | CTRL_VPE_ENABLE_REV2 | CTRL_VPP_P1_ENABLE_REV2;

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
static uint16_t g_rail_mv = kVpeIdleMv;
static bool g_regulator_on = false;
static uint64_t g_regulator_off_us = 0;
static uint16_t g_regulator_off_mv = kVpeIdleMv;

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
static bool g_end_hv = false;

static Pins g_last_pins;
static bool g_have_last_pins = false;

/* VPE falls from the last regulated level to the idle level with tau 27 ms
 * (rurp_pinout.h at RURP_VPE_DISCHARGE_MS). */
static const double kVpeTauUs = 27000.0;

uint16_t vpe_mv() {
    if (g_regulator_on) {
        return g_rail_mv;
    }
    if (g_regulator_off_mv <= kVpeIdleMv) {
        return kVpeIdleMv;
    }
    const double dt = (double)(g_now_us - g_regulator_off_us);
    const double mv = kVpeIdleMv + (double)(g_regulator_off_mv - kVpeIdleMv) * exp(-dt / kVpeTauUs);
    return (uint16_t)(mv + 0.5);
}

uint32_t bus_lines_now() {
    uint32_t lines = (uint32_t)g_lsb | ((uint32_t)g_msb << 8);
    if (g_phys & CTRL_ADDRESS_LINE_16_REV2) {
        lines |= (uint32_t)1 << 16;
    }
    if (g_phys & CTRL_ADDRESS_LINE_17_REV2) {
        lines |= (uint32_t)1 << 20;
    }
    if (g_phys & CTRL_ADDRESS_LINE_18_REV2) {
        lines |= (uint32_t)1 << 21;
    }
    if (g_phys & CTRL_READ_WRITE_REV2) {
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

Pins pins_now() {
    const uint32_t lines = bus_lines_now();
    const uint16_t vpe = vpe_mv();
    Pins p;
    p.address = chip_address(lines);
    p.lines = lines;
    p.data = g_data_bus;
    p.data_driven = g_data_driven;
    p.ce_low = g_ce_low;
    p.oe_low = g_oe_low;
    p.we_low = g_bus.rw_line != 0xFF && !line_high(lines, g_bus.rw_line);
    p.vcc_mv = kVccMv;
    p.oe_mv = (g_phys & CTRL_VPE_ENABLE_REV2) ? vpe : (g_oe_low ? 0 : kLogicHighMv);
    if (g_route_phys == CTRL_VPE_ENABLE_REV2) {
        p.vpp_mv = p.oe_mv;
    } else if (g_route_phys == CTRL_VPP_P1_ENABLE_REV2) {
        if (g_phys & CTRL_VPP_P1_ENABLE_REV2) {
            p.vpp_mv = vpe;
        } else if (g_bus.vpp_line < 16) {
            p.vpp_mv = line_high(lines, g_bus.vpp_line) ? kLogicHighMv : 0;
        } else {
            p.vpp_mv = 0;
        }
    } else {
        p.vpp_mv = 0;
    }
    const uint8_t a9_line = g_bus.address_lines[9];
    if (g_phys & CTRL_VPP_A9_ENABLE_REV2) {
        p.a9_mv = vpe;
    } else {
        p.a9_mv = (a9_line != 0xFF && line_high(lines, a9_line)) ? kLogicHighMv : 0;
    }
    return p;
}

uint8_t physical_control() {
    return g_phys;
}

/* Called after every change of a latch, the data bus, /CE or /OE. */
static void update() {
    const bool regulator = (g_phys & CTRL_VPP_REGULATOR_ENABLE_REV2) != 0;
    if (g_regulator_on && !regulator) {
        g_regulator_off_us = g_now_us;
        g_regulator_off_mv = g_rail_mv;
    }
    g_regulator_on = regulator;
    const uint16_t vpe = vpe_mv();

    /* VPE above VCC + 0.5 V on a route that the part's datasheet does not
     * allow (Chip::high_voltage_pins). */
    const uint8_t stray = (uint8_t)(g_phys & kRouteBits & ~g_allowed_phys);
    if (stray && vpe > kHighVoltageMv && g_chip) {
        g_chip->rule(g_now_us, FIRMWARE, "stray_hv",
                     "physical control 0x%02X puts VPE (%u mV) on %s, which the datasheet does not allow a "
                     "high voltage",
                     (unsigned)g_phys, (unsigned)vpe,
                     (stray & CTRL_VPP_A9_ENABLE_REV2) ? "A9" : "a pin that is not the part's VPP pin");
    }

    const bool vpp = regulator && g_route_phys != 0 && (g_phys & g_route_phys) != 0;
    if (vpp != g_vpp_on) {
        g_vpp_on = vpp;
        if (g_chip) {
            g_chip->vpp(vpp, g_now_us);
        }
    }

    const Pins p = pins_now();
    /* Two drivers on D0..D7: the shield (DDRD output, uno_rurp_shield.cpp
     * rurp_set_data_output) and the outputs of the part. */
    if (g_chip && p.data_driven && g_chip->outputs_enabled(p)) {
        g_chip->rule(g_now_us, FIRMWARE, "bus_contention",
                     "the shield drives D0-D7 (%02Xh) while /CE and /OE are low and the part drives them too; "
                     "rurp_set_data_input() must come before the outputs are enabled [the read mode of the part's "
                     "mode table; src/boards/uno_rurp_shield.cpp]",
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
        if (g_chip && !p.oe_low) {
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
    }
}

void attach(Chip* chip, const bus_config_t& bus, rurp_register_t vpp_route) {
    g_chip = chip;
    g_bus = bus;
    rurp_get_config()->hardware_revision = REVISION_2_2;
    g_route_phys = rurp_map_ctrl_reg_for_hardware_revision(vpp_route);
    const uint8_t hv = chip ? chip->high_voltage_pins() : 0;
    g_allowed_phys = (uint8_t)(g_route_phys | ((hv & HV_A9) ? CTRL_VPP_A9_ENABLE_REV2 : 0) |
                               ((hv & HV_OE) ? CTRL_VPE_ENABLE_REV2 : 0));
    g_rail_mv = kVpeIdleMv;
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
    g_regulator_off_us = 0;
    g_regulator_off_mv = kVpeIdleMv;
    g_vpp_on = false;
    g_end_hv = false;
    g_have_last_pins = false;
    update();
}

void set_rail_mv(uint16_t mv) {
    g_rail_mv = mv;
    update();
}
Chip* attached() { return g_chip; }
uint64_t now_us() { return g_now_us; }
void elapse_us(uint64_t us) { g_now_us += us; }
bool vpp_on() { return g_vpp_on; }
bool oe_high_voltage_on() {
    return (g_phys & CTRL_VPP_REGULATOR_ENABLE_REV2) != 0 && (g_phys & CTRL_VPE_ENABLE_REV2) != 0;
}

void record_end_state() {
    const bool routed = (g_phys & kRouteBits) != 0;
    g_end_hv = g_regulator_on || (routed && vpe_mv() > kHighVoltageMv);
}

bool hv_on_at_end() { return g_end_hv; }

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

extern "C" uint8_t rurp_read_data_buffer() {
    ds::g_now_us += 1;
    /* The Uno reads PIND: with DDRD at output, that is the shield's own
     * byte (uno_rurp_shield.cpp). */
    if (ds::g_data_driven) {
        return ds::g_data_bus;
    }
    const ds::Pins p = ds::pins_now();
    if (ds::g_chip && ds::g_chip->outputs_enabled(p)) {
        return ds::g_chip->read(p.address, ds::g_now_us);
    }
    if (ds::g_chip) {
        ds::g_chip->floating_read(p, ds::g_now_us);
    }
    return 0xFF; /* a floating bus reads high through the pull-ups */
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
        if (!ds::g_ce_had_write && !ds::g_ce_oe_low_at_fall && !ds::g_oe_low && ds::g_chip) {
            ds::g_chip->strobe(ds::g_ce_address, ds::pins_now().data, false, ds::g_ce_fall_us, ds::g_now_us);
        }
    }
}

/* What the firmware measures on the VPP divider: the VPE level now. */
extern "C" uint16_t rurp_read_voltage_mv() {
    return ds::vpe_mv();
}
