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
 *   - The KiCad files of AndersBNielsen/Relatively-Universal-ROM-Programmer
 *     (rev0 486f3d12, rev1 b84e9e0e, rev2 28e0239f, rev21 50a6ea4b, rev23
 *     c2bd1116), traced net by net:
 *       Rev 2.x: socket pin 30 (P30, VCC of a 28-pin part) is +5 V through
 *       Q9/Q10 while A17 (line 20) is high, else 0 V (R18 4k7). Socket pin
 *       28 (P28, VCC of a 24-pin part) is +5 V through Q11/Q12 while A13
 *       (line 13) is high, else 0 V (R27 4k7). Socket pin 32 is +5 V.
 *       Rev 0/1: U4 Q0 = A16 and the VPE drop (line 16), Q4 = A17 (line
 *       20), Q5 = A18 (line 21, through D33 to socket pin 1), Q6 = /RW
 *       (line 22). Q3 (P1_VPP_ENABLE) reaches only JP3: "32pin" to socket
 *       pin 1, "28pin" to socket pin 3, no jumper for any other part, and
 *       "Adapter required." for VPP on socket pin 25 (jumper_table.py).
 *       JP1 and JP2 give socket pins 28 and 30 the +5 V rail.
 *     The repository has gerbers only for Rev 2.2. The socket takes the Rev
 *     2.x nets for Rev 2.2.
 *
 * The shield is a Rev 2.2 board (kShieldRev22), or a Rev 0/1 board
 * (kShieldRev1) in [env:native_ds_rev01] (-D DS_SHIELD_REV01). Rev 0 and Rev
 * 1 differ only in the voltage ladder of the VPP measurement, which the
 * socket does not model. attach() takes the shield (default kBuildShield).
 * The socket models:
 *   - The data bus D0..D7: the last byte that the shield drove (a latch byte
 *     or a data byte), and whether the shield drives it.
 *     rurp_write_data_buffer() starts the drive, rurp_set_data_input() stops
 *     it (src/boards/uno_rurp_shield.cpp).
 *   - The three 74HC573 latches: a latch copies the data bus while its
 *     latch-enable pin is high. The control latch holds the PHYSICAL byte.
 *   - The bus lines 0..23: the LSB latch (0-7), the MSB latch (8-15), and the
 *     address bits of the physical control byte (ShieldMap). Rev 2.2: line
 *     16 = bit 5, line 20 = bit 4, line 21 = bit 3 (also the pin-1 VPP
 *     switch), line 22 = bit 6. Rev 0/1: line 16 = bit 0, line 20 = bit 4,
 *     line 21 = bit 5, line 22 = bit 6.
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
 *       VCC: socket pin 32 is always 5000. On Rev 2.2 the VCC pin of a
 *       28-pin part is 5000 while line 20 is high, and of a 24-pin part
 *       while line 13 is high, else 0. On Rev 0/1 it is always 5000. The
 *       drop of the MMBT3906 is not given, so the level is 5000. A change
 *       calls Chip::vcc_switched(). /CE low, or VPE on a route of the part,
 *       while its VCC pin is at 0 V breaks the FIRMWARE rule "vcc_off":
 *       every mode in the mode table of a part has VCC at its operating
 *       level. With VCC at 0 V the part does not drive D0..D7.
 *       VPE (the regulated rail) is the value of set_rail_mv() while Q7 is
 *       high. While Q7 is low, VPE is 5000 mV at once: +5 V through L1 and
 *       D1. No datasheet or schematic value gives the fall time of the rail
 *       or the drop of D1, so the socket does not model them. The drop
 *       resistor bit (Q0) does not change the value: no value for the drop
 *       is given, so set_rail_mv() is the level on every routed pin.
 *       The OE/VPP pin of a part with VPP on /OE: VPE when bit 2 is on, else
 *       the /OE logic level (0 or 5000).
 *       The pin-1 VPP pin of a part wired to P1 (socket pin 1, or socket pin
 *       3 or 25 through JP4; Rev 0/1: through JP3): VPE when the P1 bit is
 *       on, else the logic level of bus_config.vpp_line (through a Schottky
 *       diode), else 0 (the shield does not drive it).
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

    /* VCC of the part switched (Rev 2.x: P28 or P30). The socket calls this
     * before pins(). A part with VCC on at attach() was powered before the
     * test, so it has no power-up time in the test. */
    void vcc_switched(bool on, uint64_t t_us) {
        vcc_on = on;
        if (on) {
            powered_at_us = t_us;
            power_up_in_test = true;
        }
    }

    /* The time since VCC rose: 0 with VCC off, UINT64_MAX when VCC was on
     * from attach(). */
    uint64_t powered_for(uint64_t t_us) const {
        if (!vcc_on) {
            return 0;
        }
        return power_up_in_test ? t_us - powered_at_us : UINT64_MAX;
    }

    /* A power-up time of the datasheet (for example tPUR, tPUW): records the
     * FIRMWARE rule `key` when an access comes less than need_us after VCC
     * rose. Returns true then. need_us 0: the part has no such time. */
    bool before_power_up(uint64_t t_us, uint64_t need_us, const char* key, const char* access, const char* part,
                         const char* cite) {
        if (need_us == 0 || powered_for(t_us) >= need_us) {
            return false;
        }
        rule(t_us, FIRMWARE, key, "%s: %s %llu us after VCC rose; %s is %llu us [%s]", part, access,
             (unsigned long long)powered_for(t_us), key, (unsigned long long)need_us, cite);
        return true;
    }

    bool vcc_on = true;
    bool power_up_in_test = false;
    uint64_t powered_at_us = 0;
    /* Set by attach(): the VPP pin of the part is the P1 switch output and
     * nothing else. It is VPE with the switch on and 0 V with it off, and no
     * setting gives a logic high (Rev 2.x: the pin-1 node of a 32-pin part,
     * where bus line 21 is the switch bit). A model makes a rule that needs
     * VPP at VCC on this pin a HARDWARE rule: only a shield change can meet
     * it. */
    bool vpp_pin_has_no_logic_high = false;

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

/* The PHYSICAL bits of the control latch U4 (74HC573). Q1, Q2, Q3, Q6 and
 * Q7 are the same on every revision. The names give the Rev 2.x function
 * (document/rurp_ctrl_reg_rev2.png); kShieldRev1 gives the Rev 0/1 one. */
static const uint8_t kQ0VpeToVpp = 0x01; /* VPE_TO_VPP: the drop resistor (Rev 0/1: also A16) */
static const uint8_t kQ1A9Vpp = 0x02;    /* A9_VPP_ENABLE: VPE onto A9 */
static const uint8_t kQ2VpeOe = 0x04;    /* VPE_ENABLE: VPE onto the OE/VPP line */
static const uint8_t kQ3P1Vpp = 0x08;    /* P1_VPP_ENABLE: VPE onto the pin-1 node (Rev 2.x: also the A18 net) */
static const uint8_t kQ4A17 = 0x10;      /* A17: socket pin 30, bus line 20 */
static const uint8_t kQ5A16 = 0x20;      /* Rev 2.x A16: socket pin 2, bus line 16 (Rev 0/1: A18) */
static const uint8_t kQ6Rw = 0x40;       /* /RW: socket pin 31, bus line 22 */
static const uint8_t kQ7RegOn = 0x80;    /* ~REG_DISABLE: high = the regulator is on */

/* The shield revision under the socket. Rev 0 and Rev 1 have the same
 * socket nets (KiCad rev0 486f3d12 and rev1 b84e9e0e). They differ only in
 * the revision voltage ladder. */
enum Shield { SHIELD_REV_2_2, SHIELD_REV_1 };

/* The physical control bit of each latch-driven bus line, for one revision. */
struct ShieldMap {
    Shield shield;
    uint8_t revision; /* the value that the firmware reads (rurp_shield.h) */
    uint8_t line16;   /* socket pin 2 */
    uint8_t line20;   /* socket pin 30 */
    uint8_t line21;   /* socket pin 1 */
    uint8_t line22;   /* socket pin 31 */
};

/* Rev 2.x: document/rurp_ctrl_reg_rev2.png, and KiCad rev23 c2bd1116 (U4.14
 * Q5 = A16 = U5.2, U4.16 Q3 = P1_VPP_ENABLE = D33 anode). */
static const ShieldMap kShieldRev22 = {SHIELD_REV_2_2, REVISION_2_2, kQ5A16, kQ4A17, kQ3P1Vpp, kQ6Rw};
/* Rev 0/1: KiCad rev0 486f3d12 and rev1 b84e9e0e. U4.19 Q0 = A16 and
 * VPE_TO_VPP = U5.2. U4.14 Q5 = A18 = D33 anode, D33 cathode = U5.1. Q3
 * drives only Q8, whose collector goes to JP3. */
static const ShieldMap kShieldRev1 = {SHIELD_REV_1, REVISION_1, kQ0VpeToVpp, kQ4A17, 0x20, kQ6Rw};

#ifdef DS_SHIELD_REV01
static const Shield kBuildShield = SHIELD_REV_1;
#else
static const Shield kBuildShield = SHIELD_REV_2_2;
#endif

/* The bus line of socket pin 1 (the A18 net and the pin-1 VPP node). */
static const uint8_t kSocketPin1Line = 21;
/* Rev 2.x: the first address line that JP5 must not carry ("Cut JP5."). */
static const uint8_t kJp5CutAddressBit = 19;
/* Rev 2.x: the bus line that switches VCC onto socket pin 28 (P28: Q11 and
 * Q12 from A13, U3.14), the VCC pin of a 24-pin part. Socket pin 30 (P30, the
 * VCC pin of a 28-pin part) is switched by line 20 (Q9 and Q10 from A17). */
static const uint8_t kP28Line = 13;
static const uint8_t kP30Line = 20;

/* The route of the part's VPP pin: the physical control bit that puts the
 * programming voltage on it, with the jumpers set for the pin map. */
typedef uint8_t VppRoute;
static const VppRoute NO_VPP = 0;              /* no VPP pin */
static const VppRoute VPP_ON_OE = kQ2VpeOe;    /* the OE/VPP line */
static const VppRoute VPP_ON_PIN_1 = kQ3P1Vpp; /* the pin-1 node: socket pin 1, or socket pin 3
                                                * or 25 through JP4 */

/* The +5 V rail of the Arduino: socket pin 32 on every revision, and JP1/JP2
 * at "VCC" on Rev 0/1. */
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
 * before ds::run(). pins: the package (24, 28 or 32), for the VCC pin and the
 * jumpers. shield: the board under the socket (the build default is
 * kBuildShield). On Rev 0/1 a 24-pin part with VPP on pin 21 needs an
 * adapter: attach() then ignores the test. */
void attach(Chip* chip, const bus_config_t& bus, VppRoute vpp_route, uint8_t pins, Shield shield = kBuildShield);

/* The shield that attach() set. */
Shield shield();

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
