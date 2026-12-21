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
 * The suite's host_stubs.cpp includes ds_socket.inc. The socket owns the data
 * bus, the latch-enable pins and the CE/OE pins. The firmware's REAL register
 * code runs on top of it (include/rurp_register_utils.h: the register cache,
 * the latch strobe, the P1 settle delay and the control-bit map). That code
 * is under test. The test file includes ds_harness.h.
 *
 * Sources. The ground truth of every test is the datasheet of each part. The
 * socket only gives the part the levels that the shield puts on its pins.
 * It takes the shield from its schematics, never from the firmware, and never
 * from a bench result:
 *   - document/rurp_ctrl_reg_rev2.png: the Rev 2.x control latch U4
 *     (74HC573). Q0 VPE_TO_VPP, Q1 A9_VPP_ENABLE, Q2 VPE_ENABLE, Q3
 *     P1_VPP_ENABLE and the A18 net (socket pin 1), Q4 A17 (socket pin 30),
 *     Q5 A16 (socket pin 2), Q6 /RW (socket pin 31), Q7 REG_DISABLE.
 *   - document/rurp_schematics_rev1.pdf: ~REG_DISABLE is the ~SHDN input of
 *     the MIC2288 regulator U1, so a high Q7 switches the regulator on. With
 *     the regulator off, +5 V feeds VPE through L1 and D1.
 *   - The bus-line number of each socket pin: pin_conversions[32] in
 *     firestarter_app firestarter/database.py, the host side of the pin-map
 *     contract (socket pin 1 = line 21, 2 = 16, 30 = 20, 31 = 22).
 *   - The jumpers are set as the host jumper rules say for the pin map
 *     (firestarter_app firestarter/jumper_table.py, the "2.2 and later"
 *     block). JP4 joins socket pin 1 to socket pin 3 when VPP is pin 1 of a
 *     28-pin part, to socket pin 25 when VPP is pin 21 of a 24-pin part, and
 *     has no jumper for any other part. JP5 is bridged, and is cut when chip
 *     pin 1 carries A19 or higher ("Cut JP5.").
 *
 * The shield is a Rev 2.2 board. The socket models:
 *   - The data bus D0..D7: the last byte that the shield drove (a latch byte
 *     or a data byte), and whether the shield drives it.
 *     rurp_write_data_buffer() starts the drive, rurp_set_data_input() stops
 *     it (src/boards/uno_rurp_shield.cpp).
 *   - The three 74HC573 latches: a latch copies the data bus while its
 *     latch-enable pin is high. The control latch holds the PHYSICAL byte.
 *   - The bus lines 0..23: the LSB latch (0-7), the MSB latch (8-15), and the
 *     address bits of the physical control byte: line 16 = bit 5, line 20 =
 *     bit 4, line 21 = bit 3 (also the pin-1 VPP switch), line 22 = bit 6.
 *   - The part's A0..An: the bus lines through the handle's bus_config.
 *   - /WE or /PGM: the bus line bus_config.rw_line.
 *   - /CE and /OE: rurp_set_control_pin(CHIP_ENABLE / OUTPUT_ENABLE).
 *   - Write cycles: a write is the overlap of /CE low and /WE low with /OE
 *     high. The address is latched at the later falling edge of /CE or /WE,
 *     the data at the first rising edge (the /WE-controlled and the
 *     /CE-controlled write cycle of each part's datasheet). The data is the
 *     byte on D0..D7 at that edge. When a latch write raises /WE, that byte is
 *     the latch byte, as on the shield (one data bus for the latches and the
 *     part).
 *   - Reads: the part drives D0..D7 only at the levels of
 *     Chip::outputs_enabled(). Else the bus floats and reads FFh.
 *   - Voltages, in mV:
 *       VCC is always 5000. The shield has no VCC control.
 *       VPE (the regulated rail) is the value of set_rail_mv() while Q7 is
 *       high. While Q7 is low, VPE is 5000 mV at once: +5 V through L1 and
 *       D1. No datasheet or schematic value gives the fall time of the rail
 *       or the drop of D1, so the socket does not model them. The drop
 *       resistor bit (Q0) does not change the value: no value for the drop
 *       is given, so set_rail_mv() is the level on every routed pin.
 *       The OE/VPP pin of a part with VPP on /OE: VPE when bit 2 is on, else
 *       the /OE logic level (0 or 5000).
 *       The pin-1 VPP pin of a part wired to P1 (socket pin 1, or socket pin
 *       3 or 25 through JP4): VPE when bit 3 is on, else
 *       the logic level of bus_config.vpp_line when it is a latch line (0-15,
 *       through a Schottky diode), else 0 (the shield does not drive it).
 *       A9: VPE when bit 1 is on, else the logic level of the part's A9.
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

#include <set>
#include <string>
#include <vector>

#include "firestarter.h"
#include "rurp_pinout.h"
#include "rurp_shield.h"

namespace ds {

/* Who can correct a broken rule.
 *   FIRMWARE: the firmware or the data that the host sends (the chip
 *             database). A change in software makes the rule pass.
 *   HARDWARE: the shield cannot do what the datasheet requires (for example
 *             VCC 6.25 V: the shield supplies 5 V). Only a new shield can make
 *             the rule pass. Each one is a known failure with its own issue. */
enum Category { FIRMWARE, HARDWARE };

/* One break of a datasheet rule: the time, a short key that names the rule,
 * the text with the citation, and the category. */
struct Violation {
    uint64_t t_us;
    std::string key;
    std::string rule;
    Category category;
};

/* The pin levels of the part, as the socket sees them. A model gets the full
 * set each time one of them changes (Chip::pins). */
struct Pins {
    uint32_t address;  /* A0..An, logic levels from the bus lines */
    uint32_t lines;    /* bus lines 0..23, for a select pin that is not an address pin (CS2) */
    uint8_t data;      /* the byte that the shield drives on D0..D7 */
    bool data_driven;  /* the shield drives D0..D7 */
    bool ce_low;       /* /CE */
    bool oe_low;       /* the /OE logic signal of the shield */
    bool we_low;       /* /WE or /PGM (bus_config.rw_line); false if none */
    uint16_t vcc_mv;
    uint16_t vpp_mv;   /* the part's VPP pin; for VPP on /OE, the OE/VPP pin */
    uint16_t a9_mv;    /* the part's A9 pin */
    uint16_t oe_mv;    /* the part's /OE pin: VPE while the VPE bit is on, else the /OE logic level */
};

inline bool operator==(const Pins& a, const Pins& b) {
    return a.address == b.address && a.lines == b.lines && a.data == b.data && a.data_driven == b.data_driven && a.ce_low == b.ce_low &&
           a.oe_low == b.oe_low && a.we_low == b.we_low && a.vcc_mv == b.vcc_mv && a.vpp_mv == b.vpp_mv &&
           a.a9_mv == b.a9_mv && a.oe_mv == b.oe_mv;
}
inline bool operator!=(const Pins& a, const Pins& b) {
    return !(a == b);
}

/* A voltage range in mV. max_mv == 0: the part has no such range. */
struct Band {
    uint16_t min_mv;
    uint16_t max_mv;
    bool has() const { return max_mv != 0; }
    bool contains(uint16_t mv) const { return max_mv != 0 && mv >= min_mv && mv <= max_mv; }
};

/* A behavioral model of one part, written from its datasheet. */
class Chip {
public:
    virtual ~Chip() {}

    /* All pin levels, each time one of them changes. A model that implements
     * this hook gets every edge and every voltage change in order. */
    virtual void pins(const Pins& p, uint64_t t_us) {
        (void)p;
        (void)t_us;
    }

    /* A bus cycle with /OE high ended.
     *   we_low true: a write cycle (/CE and /WE low at the same time) ended.
     *     The address is the one at the later falling edge of /CE or /WE, the
     *     data the one at the first rising edge. start_us and end_us are the
     *     times of those two edges.
     *   we_low false: a /CE pulse with /WE high all the time (no write). The
     *     address is the one at the falling edge of /CE, the data the one at
     *     the rising edge. */
    virtual void strobe(uint32_t address, uint8_t data, bool we_low, uint64_t start_us, uint64_t end_us) {
        (void)address;
        (void)data;
        (void)we_low;
        (void)start_us;
        (void)end_us;
    }

    /* A read of D0..D7 while outputs_enabled() is true. */
    virtual uint8_t read(uint32_t address, uint64_t t_us) = 0;

    /* A read of D0..D7 while outputs_enabled() is false: the bus floats and
     * the shield reads FFh. A model records here a rule for a read at the
     * wrong levels (for example a verify with G/VPP still at VPP). */
    virtual void floating_read(const Pins& p, uint64_t t_us) {
        (void)p;
        (void)t_us;
    }

    /* The programming voltage on the part's VPP pin went on or off. */
    virtual void vpp(bool on, uint64_t t_us) {
        (void)on;
        (void)t_us;
    }

    /* The command ended: ds::run() calls this after the handler returned.
     * A model checks here the rules of the end of an algorithm. */
    virtual void finish(uint64_t t_us) { (void)t_us; }

    /* The part drives D0..D7 at these pin levels (the read rows of its mode
     * or truth table). The default: /CE and /OE low, /WE high. The socket
     * records "bus_contention" when the shield drives D0..D7 at the same
     * time. */
    virtual bool outputs_enabled(const Pins& p) const { return p.ce_low && p.oe_low && !p.we_low; }

    /* The pins other than the VPP pin on which the datasheet allows a high
     * voltage (HV_A9, HV_OE). The socket records a "stray_hv" violation for
     * a high voltage on any other pin. */
    virtual uint8_t high_voltage_pins() const { return 0; }

    /* Records a violation with a key and a category, once for each key: a
     * rule that breaks again adds nothing new. */
    void rule(uint64_t t_us, Category category, const char* key, const char* fmt, ...) {
        if (!reported.insert(key).second) {
            return;
        }
        char buf[360];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        record(t_us, category, key, buf);
    }

    /* Records a violation with a key and a category. */
    void record(uint64_t t_us, Category category, const char* key, const char* text) {
        violations.push_back(Violation{t_us, key, text, category});
    }

    size_t count(Category category) const {
        size_t n = 0;
        for (const Violation& v : violations) {
            n += v.category == category ? 1 : 0;
        }
        return n;
    }

    /* True when a violation with this key was recorded. */
    bool has(const char* key) const {
        for (const Violation& v : violations) {
            if (v.key == key) {
                return true;
            }
        }
        return false;
    }

    /* The text of the first violation with this key, or "". */
    std::string text_of(const char* key) const {
        for (const Violation& v : violations) {
            if (v.key == key) {
                return v.rule;
            }
        }
        return "";
    }

    /* The violations of one category, for an assertion message. */
    std::string violations_text(Category category = FIRMWARE) const {
        std::string out;
        size_t shown = 0;
        for (const Violation& v : violations) {
            if (v.category != category) {
                continue;
            }
            if (shown == 6) {
                out += "...";
                break;
            }
            char head[48];
            snprintf(head, sizeof(head), "[t=%llu us] ", (unsigned long long)v.t_us);
            out += head;
            out += v.rule;
            out += "; ";
            shown++;
        }
        return out;
    }

    /* Every key, for a message: "rules broken: k1 k2 ...". */
    std::string keys_text() const {
        std::string out = "rules broken:";
        for (const Violation& v : violations) {
            out += " ";
            out += v.key.empty() ? "?" : v.key;
        }
        return out;
    }

    std::vector<Violation> violations;

private:
    std::set<std::string> reported;
};

/* Chip::high_voltage_pins(). */
static const uint8_t HV_A9 = 0x01; /* A9 at VID (identifier, margin mode, erase) */
static const uint8_t HV_OE = 0x02; /* /OE at VHH, on a part whose VPP is not on /OE */

/* The PHYSICAL bits of the Rev 2.x control latch U4
 * (document/rurp_ctrl_reg_rev2.png). */
static const uint8_t kQ0VpeToVpp = 0x01; /* VPE_TO_VPP: the drop resistor */
static const uint8_t kQ1A9Vpp = 0x02;    /* A9_VPP_ENABLE: VPE onto A9 */
static const uint8_t kQ2VpeOe = 0x04;    /* VPE_ENABLE: VPE onto the OE/VPP line */
static const uint8_t kQ3P1Vpp = 0x08;    /* P1_VPP_ENABLE: VPE onto the pin-1 node; the A18 net */
static const uint8_t kQ4A17 = 0x10;      /* A17: socket pin 30, bus line 20 */
static const uint8_t kQ5A16 = 0x20;      /* A16: socket pin 2, bus line 16 */
static const uint8_t kQ6Rw = 0x40;       /* /RW: socket pin 31, bus line 22 */
static const uint8_t kQ7RegOn = 0x80;    /* ~REG_DISABLE: high = the regulator is on */

/* The bus line of socket pin 1 (the A18 net and the pin-1 VPP node). */
static const uint8_t kSocketPin1Line = 21;
/* The first address line that JP5 must not carry ("Cut JP5."). */
static const uint8_t kJp5CutAddressBit = 19;

/* The route of the part's VPP pin: the physical control bit that puts the
 * programming voltage on it, with the jumpers set for the pin map. */
typedef uint8_t VppRoute;
static const VppRoute NO_VPP = 0;              /* no VPP pin */
static const VppRoute VPP_ON_OE = kQ2VpeOe;    /* the OE/VPP line */
static const VppRoute VPP_ON_PIN_1 = kQ3P1Vpp; /* the pin-1 node: socket pin 1, or socket pin 3
                                                * or 25 through JP4 */

/* The shield supplies VCC from the Arduino 5 V rail. */
static const uint16_t kVccMv = 5000;
/* VPE with the regulator off: +5 V through L1 and D1
 * (document/rurp_schematics_rev1.pdf). No value for the D1 drop is given. */
static const uint16_t kVpeIdleMv = 5000;
/* A logic high on a socket pin. */
static const uint16_t kLogicHighMv = 5000;
/* A pin above this level carries a high voltage (VCC + 0.5 V). */
static const uint16_t kHighVoltageMv = 5500;

/* Connects a model and the handle's pin map to the socket, and resets the
 * clock, the register cache, every pin and the rail (to kVpeIdleMv). Call it
 * before ds::run(). */
void attach(Chip* chip, const bus_config_t& bus, VppRoute vpp_route);

/* The rail voltage: the VPE level while the regulator is on, and the value
 * that rurp_read_voltage_mv() reports. ds::run() sets it to the handle's
 * vpp_mv: the operator sets the regulator to the database VPP. */
void set_rail_mv(uint16_t mv);

/* The model that attach() connected, or nullptr. */
Chip* attached();

uint64_t now_us();
void elapse_us(uint64_t us);

/* The VPE level now, in mV. */
uint16_t vpe_mv();

/* The pin levels now. */
Pins pins_now();

/* The physical control byte in the latch now. */
uint8_t physical_control();

/* The bus lines 0..23 now. */
uint32_t bus_lines_now();

/* True when the programming voltage is on the part's VPP pin now: the route
 * bit and the regulator bit are on (physical byte). */
bool vpp_on();

/* The regulated rail is on the /OE line (physical bit 2 and the regulator). */
bool oe_high_voltage_on();

/* Called by ds::run() just before command_done(): stores whether the
 * regulator or a high-voltage route was still on when the handler returned. */
void record_end_state();

/* The regulator bit or a route bit (VPE, P1, A9) was on when the handler
 * returned, before command_done() cleared the register. */
bool hv_on_at_end();

}  // namespace ds
