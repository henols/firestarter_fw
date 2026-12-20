/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The virtual socket (see ds_socket.h). A test_ds_* suite's host_stubs.cpp
 * includes this file, and nothing else does. It must come BEFORE
 * host_stubs_common.inc, because it defines the opt-out flags that the
 * common file reads.
 */

#define HOST_STUBS_CUSTOM_REGISTER_IO
#define HOST_STUBS_CUSTOM_DATA_BUFFER
#define HOST_STUBS_CUSTOM_READ_DATA_BUFFER
#define HOST_STUBS_CUSTOM_CONTROL_PIN
#define HOST_STUBS_CUSTOM_VOLTAGE_MV
#define HOST_STUBS_CUSTOM_HW_REVISION

#include "ds_socket.h"
#include "host_stubs_common.inc"

namespace ds {

static Chip* g_chip = nullptr;
static bus_config_t g_bus;
static Wiring g_wiring;

static uint8_t g_lsb = 0;
static uint8_t g_msb = 0;
static rurp_register_t g_ctrl = 0;
static uint8_t g_data_out = 0;
static bool g_ce_low = false;
static bool g_oe_low = false;

static uint64_t g_now_us = 0;
static uint32_t g_regulator_off_ms = 0;
static uint16_t g_rail_mv = 12000;

/* The /CE pulse in progress. */
static uint64_t g_ce_fall_us = 0;
static uint32_t g_ce_address = 0;
static bool g_ce_we_low = false;
static bool g_ce_oe_low_at_fall = false;

static bool g_vpp_on = false;
static bool g_a9_on = false;
static bool g_stray_hv = false;
static std::string g_stray_text;

static uint32_t g_reads = 0;
static uint32_t g_strobes = 0;

static const rurp_register_t kBusCtrlBits =
    (rurp_register_t)(CTRL_ADDRESS_LINE_16 | CTRL_ADDRESS_LINE_17 | CTRL_ADDRESS_LINE_18 | CTRL_READ_WRITE);

/* The shield bus lines 0..23: the LSB latch, the MSB latch, then the address
 * bits of the control register at RURP_CTRL_ADDRESS_SHIFT. */
static uint32_t bus_lines() {
    return (uint32_t)g_lsb | ((uint32_t)g_msb << 8) |
           ((uint32_t)(g_ctrl & kBusCtrlBits) << RURP_CTRL_ADDRESS_SHIFT);
}

static bool line_high(uint32_t lines, uint8_t line) {
    return line < 32 && ((lines >> line) & 1u) != 0;
}

/* The part's A0..An, from the bus lines through the handle's pin map. */
static uint32_t chip_address() {
    const uint32_t lines = bus_lines();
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

static bool we_low() {
    if (g_bus.rw_line == 0xFF) {
        return false;
    }
    return !line_high(bus_lines(), g_bus.rw_line);
}

static void update_high_voltage() {
    const bool regulator = (g_ctrl & CTRL_VPP_REGULATOR_ENABLE) != 0;
    const bool vpp = regulator && g_wiring.vpp_route != 0 && (g_ctrl & g_wiring.vpp_route) != 0;
    const bool a9 = regulator && (g_ctrl & CTRL_VPP_A9_ENABLE) != 0;

    /* A route bit other than the fixture's own puts the regulated rail on a
     * pin that is not the part's VPP pin. */
    const rurp_register_t stray =
        (rurp_register_t)(g_ctrl & RURP_SOCKET_VPP_ROUTE_BITS &
                          ~(g_wiring.vpp_route | g_wiring.oe_high_voltage_route | CTRL_VPP_A9_ENABLE));
    if (regulator && stray && !g_stray_hv) {
        char buf[120];
        snprintf(buf, sizeof(buf), "control 0x%03X routes the regulated rail to a pin that is not VPP",
                 (unsigned)g_ctrl);
        g_stray_hv = true;
        g_stray_text = buf;
    }
    if (a9 && !g_wiring.a9_high_voltage_allowed && !g_stray_hv) {
        char buf[120];
        snprintf(buf, sizeof(buf), "control 0x%03X puts the regulated rail on A9", (unsigned)g_ctrl);
        g_stray_hv = true;
        g_stray_text = buf;
    }

    if (vpp != g_vpp_on) {
        g_vpp_on = vpp;
        if (g_chip) {
            g_chip->vpp(vpp, g_now_us);
        }
    }
    if (a9 != g_a9_on) {
        g_a9_on = a9;
        if (g_chip) {
            g_chip->a9_high_voltage(a9, g_now_us);
        }
    }
}

void attach(Chip* chip, const bus_config_t& bus, Wiring wiring) {
    g_chip = chip;
    g_bus = bus;
    g_wiring = wiring;
    g_lsb = 0;
    g_msb = 0;
    g_ctrl = 0;
    g_data_out = 0;
    g_ce_low = false;
    g_oe_low = false;
    g_now_us = 0;
    g_regulator_off_ms = 0;
    g_vpp_on = false;
    g_a9_on = false;
    g_stray_hv = false;
    g_stray_text.clear();
    g_reads = 0;
    g_strobes = 0;
}

void set_rail_mv(uint16_t mv) { g_rail_mv = mv; }
uint64_t now_us() { return g_now_us; }
void elapse_us(uint64_t us) { g_now_us += us; }
uint32_t read_count() { return g_reads; }
uint32_t strobe_count() { return g_strobes; }
bool vpp_on() { return g_vpp_on; }
bool oe_high_voltage_on() { return (g_ctrl & CTRL_VPP_REGULATOR_ENABLE) != 0 && (g_ctrl & CTRL_VPE_ENABLE) != 0; }

bool stray_high_voltage(std::string* text) {
    if (text) {
        *text = g_stray_text;
    }
    return g_stray_hv;
}

}  // namespace ds

extern "C" void rurp_write_to_register(uint8_t reg, rurp_register_t data) {
    switch (reg) {
    case LEAST_SIGNIFICANT_BYTE:
        ds::g_lsb = (uint8_t)data;
        break;
    case MOST_SIGNIFICANT_BYTE:
        ds::g_msb = (uint8_t)data;
        break;
    case CONTROL_REGISTER:
        if ((ds::g_ctrl & CTRL_VPP_REGULATOR_ENABLE) && !(data & CTRL_VPP_REGULATOR_ENABLE)) {
            ds::g_regulator_off_ms = (uint32_t)(ds::g_now_us / 1000);
        }
        ds::g_ctrl = data;
        ds::update_high_voltage();
        break;
    default:
        break;
    }
}

extern "C" rurp_register_t rurp_read_from_register(uint8_t reg) {
    switch (reg) {
    case LEAST_SIGNIFICANT_BYTE:
        return ds::g_lsb;
    case MOST_SIGNIFICANT_BYTE:
        return ds::g_msb;
    case CONTROL_REGISTER:
        return ds::g_ctrl;
    default:
        return 0;
    }
}

extern "C" uint32_t rurp_get_regulator_off_ms() {
    return ds::g_regulator_off_ms;
}

extern "C" void rurp_write_data_buffer(uint8_t data) {
    ds::g_data_out = data;
}

extern "C" uint8_t rurp_read_data_buffer() {
    ds::g_now_us += 1;
    ds::g_reads++;
    if (ds::g_chip && ds::g_ce_low && ds::g_oe_low) {
        return ds::g_chip->read(ds::chip_address(), ds::g_now_us);
    }
    return 0xFF; /* a floating bus reads high through the pull-ups */
}

extern "C" void rurp_set_control_pin(uint8_t pin, uint8_t state) {
    if (pin == OUTPUT_ENABLE) {
        ds::g_oe_low = (state == 0);
        return;
    }
    if (pin != CHIP_ENABLE) {
        return;
    }
    if (state == 0 && !ds::g_ce_low) {
        ds::g_ce_low = true;
        ds::g_ce_fall_us = ds::g_now_us;
        ds::g_ce_address = ds::chip_address();
        ds::g_ce_we_low = ds::we_low();
        ds::g_ce_oe_low_at_fall = ds::g_oe_low;
        if (ds::g_chip) {
            ds::g_chip->ce_edge(true, ds::g_ce_address, ds::g_data_out, ds::g_oe_low, ds::g_now_us);
        }
    } else if (state != 0 && ds::g_ce_low) {
        ds::g_ce_low = false;
        if (ds::g_chip) {
            ds::g_chip->ce_edge(false, ds::chip_address(), ds::g_data_out, ds::g_oe_low, ds::g_now_us);
        }
        if (!ds::g_ce_oe_low_at_fall && !ds::g_oe_low) {
            ds::g_strobes++;
            if (ds::g_chip) {
                ds::g_chip->strobe(ds::g_ce_address, ds::g_data_out, ds::g_ce_we_low, ds::g_ce_fall_us, ds::g_now_us);
            }
        }
    }
}

extern "C" uint16_t rurp_read_voltage_mv() {
    return ds::g_rail_mv;
}

#ifdef HARDWARE_REVISION
/* The current shield: Rev 2.x. */
extern "C" uint8_t rurp_get_hardware_revision() {
    return REVISION_2_2;
}
#endif
