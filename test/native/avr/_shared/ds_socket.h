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
 *   - The routes on the board, not the jumper settings. A socket pin
 *     gets a level when the board has a route to it, with or without a
 *     jumper. A jumper route connects only to the pin of the part that
 *     needs it (Chip::vpp_pin). Every other jumper is open. The tests do
 *     not use the host jumper rules (firestarter_app jumper_table.py).
 *   - The KiCad files of AndersBNielsen/Relatively-Universal-ROM-Programmer
 *     (rev0 486f3d12, rev1 b84e9e0e, rev2 28e0239f, rev21 50a6ea4b, rev23
 *     c2bd1116), traced net by net:
 *       Rev 2.x: socket pin 30 (P30, VCC of a 28-pin part) is +5 V through
 *       Q9/Q10 while A17 (line 20) is high, else 0 V (R18 4k7). Socket pin
 *       28 (P28, VCC of a 24-pin part) is +5 V through Q11/Q12 while A13
 *       (line 13) is high, else 0 V (R27 4k7). Socket pin 32 is +5 V.
 *       Rev 2.x: P1_VPP_ENABLE (Q3) pulls socket pin 1 high through D33,
 *       and through Q5 and Q8 it switches the rail onto the P1 node. JP5
 *       joins the P1 node to socket pin 1. JP4 joins it to socket pin 3 or
 *       (Rev 2.3 nets) socket pin 25. Socket pin 1 has a pull-down.
 *       Rev 0/1: U4 Q0 = A16 and the VPE drop (line 16), Q4 = A17 (line
 *       20), Q5 = A18 (line 21, through D33 to socket pin 1), Q6 = /RW
 *       (line 22). Q3 (P1_VPP_ENABLE) drives only Q8, whose collector goes
 *       to JP3: to socket pin 1 or socket pin 3. No route goes to socket
 *       pin 25. JP1 and JP2 can give socket pins 28 and 30 the +5 V rail.
 *     Both: Q1 (A9_VPP_ENABLE) switches the rail onto socket pin 26 (A9)
 *     through Q4 and Q7, and Q2 (VPE_ENABLE) onto socket pin 24 (/OE)
 *     through Q3 and Q6.
 *     The repository has gerbers only for Rev 2.2. The socket takes the Rev
 *     2.3 nets for Rev 2.2. Rev 2.0 and Rev 2.1 have no route to socket pin
 *     25 (JP4 has no pole to it). The socket does not model them.
 *
 * The shield is a Rev 2.2 board (kShieldRev22) or a Rev 0/1 board
 * (kShieldRev1). A firmware suite runs each test on Rev 2.2, and on Rev 0/1
 * when the test used a route that differs (_shared/ds_shields.h). Rev 0 and Rev 1 differ only in the voltage ladder
 * of the VPP measurement, which the socket does not model. attach() takes the
 * shield (default current_shield()).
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
 *   - Voltages: four levels only (enum Level). Each level always has the
 *     datasheet value for the pin and the mode: LOGIC_LOW, LOGIC_HIGH, VPP
 *     (the program voltage) and VPE (VID, VHH and the erase voltage).
 *     Diode drops, rail settle and fall times, the VPP measurement and the
 *     voltage values are not modelled.
 *       The rail: Q7 low (regulator off) gives LOGIC_HIGH (+5 V through L1
 *       and D1). Q7 high gives VPP with Q0 (VPE_TO_VPP, the drop divider)
 *       high, else VPE. Rev 0/1: Q0 is also A16. The drop divider gives at
 *       most kDropDividerMaxVppMv. For a part whose datasheet VPP is
 *       higher (Chip::vpp_min_mv), the rail at VPE on the VPP pin is VPP.
 *       A9 and every other pin keep VPE.
 *       VCC: socket pin 32 is always LOGIC_HIGH. On Rev 2.2 the VCC pin of
 *       a 28-pin part is LOGIC_HIGH while line 20 is high, and of a 24-pin
 *       part while line 13 is high, else LOGIC_LOW. On Rev 0/1 JP1 and JP2
 *       give it +5 V. A change calls Chip::vcc_switched(). /CE low, or the
 *       rail on a route of the part, while its VCC pin is LOGIC_LOW breaks
 *       the FIRMWARE rule "vcc_off": every mode in the mode table of a part
 *       has VCC at its operating level. With VCC off the part does not
 *       drive D0..D7.
 *       /OE (socket pin 24): the rail while Q2 is high, else the /OE logic
 *       level.
 *       A9 (socket pin 26): the rail while Q1 is high, else the logic level
 *       of the part's A9.
 *       The VPP pin of the part (Chip::vpp_pin): on socket pin 24 it is the
 *       /OE level. On a pin that the P1 node reaches (ShieldMap::p1_route):
 *       the rail while Q3 is high, else the logic level of the bus line of
 *       that socket pin (socket pin 1: line 21, 3: line 15, 25: line 11).
 *       A VPP pin that no route reaches cannot get VPP: attach() reports a
 *       HARDWARE warning and the test does not run.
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
#include "proto_constants.h"
#include "rurp_pinout.h"
#include "rurp_shield.h"

namespace ds {

/* Who can correct a broken rule.
 *   FIRMWARE: the firmware or the data that the host sends (the chip
 *             database). A change in software makes the rule pass.
 *   HARDWARE: the shield cannot do what the datasheet requires: a level that
 *             is not one of the four, or a level with no route to the pin.
 *             Only a new shield can make the rule pass. A test prints it as
 *             a warning (DS_WARN_HARDWARE_LIMITS). */
enum Category { FIRMWARE, HARDWARE };

/* One break of a datasheet rule: the time, a short key that names the rule,
 * the text with the citation, and the category. */
struct Violation {
    uint64_t t_us;
    std::string key;
    std::string rule;
    Category category;
};

/* The four voltage levels. In the tests each level always has the datasheet
 * value for the pin and the mode (DATASHEET_TESTS.md, "Voltages"):
 *   LOGIC_LOW   VIL, VSS, 0 V
 *   LOGIC_HIGH  VIH, VCC (+5 V)
 *   VPP         the program voltage (VPP, VPPH)
 *   VPE         the other high voltages: VID, VHH, the erase voltage */
enum Level : uint8_t { LOGIC_LOW, LOGIC_HIGH, VPP, VPE };

/* The highest VPP that the shield gives through the drop divider (Q0
 * VPE_TO_VPP): RURP_VPP_DROP_PATH_MAX_DELIVERABLE_MV (17.38 V). The boost
 * converter cannot make more on that path. A part whose VPP is higher gets
 * the rail without the divider, at the VPE level. For such a part
 * (Chip::vpp_min_mv above this value) the socket reports the rail at VPE on
 * the VPP pin as VPP. The socket and the firmware route selection use the
 * same limit. */
constexpr uint16_t kDropDividerMaxVppMv = RURP_VPP_DROP_PATH_MAX_DELIVERABLE_MV;

/* VPP or VPE: a high voltage. */
inline bool is_hv(Level l) {
    return l == VPP || l == VPE;
}

inline const char* level_name(Level l) {
    switch (l) {
        case LOGIC_LOW:
            return "LOGIC_LOW";
        case LOGIC_HIGH:
            return "LOGIC_HIGH";
        case VPP:
            return "VPP";
        default:
            return "VPE";
    }
}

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
    Level vcc;         /* LOGIC_HIGH: VCC on; LOGIC_LOW: VCC off */
    Level vpp;         /* the part's VPP pin; for VPP on /OE, the OE/VPP pin */
    Level a9;          /* the part's A9 pin */
    Level oe;          /* the part's /OE pin: the rail while Q2 is on, else the /OE logic level */
};

inline bool operator==(const Pins& a, const Pins& b) {
    return a.address == b.address && a.lines == b.lines && a.data == b.data && a.data_driven == b.data_driven && a.ce_low == b.ce_low &&
           a.oe_low == b.oe_low && a.we_low == b.we_low && a.vcc == b.vcc && a.vpp == b.vpp && a.a9 == b.a9 &&
           a.oe == b.oe;
}
inline bool operator!=(const Pins& a, const Pins& b) {
    return !(a == b);
}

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

    /* The rail (VPP or VPE) on the part's VPP pin went on or off. */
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

    /* The memory array of the part, or nullptr. ds::run() keeps a copy at the
     * start of a write, so a test can check that the write changed no byte
     * outside its range. */
    virtual const std::vector<uint8_t>* memory() const { return nullptr; }

    /* The memory array, for a test that fills it before a command. nullptr
     * when the part has no memory() array. */
    std::vector<uint8_t>* mutable_memory() { return const_cast<std::vector<uint8_t>*>(memory()); }

    /* The datasheet pin number of the VPP pin of the part in the package
     * with `pins` pins. 0: the part has no VPP pin. A part with VPP on /OE
     * gives the /OE pin. attach() finds the route on the shield for it. */
    virtual uint8_t vpp_pin(uint8_t pins) const {
        (void)pins;
        return 0;
    }

    /* The lowest program voltage (VPP) that the datasheet gives on the VPP
     * pin, in mV. 0: not given. Above kDropDividerMaxVppMv the socket
     * reports the rail at VPE on the VPP pin as VPP. */
    virtual uint16_t vpp_min_mv() const { return 0; }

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
    /* Set by attach(): the only logic source of the VPP pin is the P1
     * switch bit itself (Rev 2.x: socket pin 1, where bus line 21 is Q3).
     * The pin is LOGIC_HIGH only with the switch on and the regulator off,
     * so it cannot be LOGIC_HIGH while the rail is VPP or VPE on another pin
     * (for example A9 at VPE for the identifier). A model makes a rule that
     * needs both a HARDWARE rule: only a shield change can meet it. */
    bool vpp_high_needs_rail_off = false;
    /* Set by attach(): the shield has one rail, so VPP and VPE cannot be on
     * two pins at the same time. A model makes a mode that needs both a
     * HARDWARE rule. The self-test driver can drive both. */
    bool one_rail = false;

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

    /* The violations of one category, for an assertion message. Each
     * violation starts with its rule key in braces. After six violations,
     * only the keys of the others follow "... more:". */
    std::string violations_text(Category category = FIRMWARE) const {
        std::string out;
        size_t shown = 0;
        for (const Violation& v : violations) {
            if (v.category != category) {
                continue;
            }
            const std::string key = "{" + (v.key.empty() ? std::string("?") : v.key) + "}";
            if (shown == 6) {
                out += "... more:";
            }
            if (shown >= 6) {
                out += " " + key;
                shown++;
                continue;
            }
            char head[48];
            snprintf(head, sizeof(head), "[t=%llu us] ", (unsigned long long)v.t_us);
            out += head;
            out += key + " ";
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
    /* DS_WARN_HARDWARE_LIMITS ran for this chip: its HARDWARE rules are
     * printed as warnings. */
    mutable bool hardware_warned = false;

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
static const uint8_t kQ1A9Vpp = 0x02;    /* A9_VPP_ENABLE: the rail onto A9 (socket pin 26) */
static const uint8_t kQ2VpeOe = 0x04;    /* VPE_ENABLE: the rail onto /OE (socket pin 24) */
static const uint8_t kQ3P1Vpp = 0x08;    /* P1_VPP_ENABLE: the rail onto the P1 node (Rev 2.x: also the A18 net) */
static const uint8_t kQ4A17 = 0x10;      /* A17: socket pin 30, bus line 20 */
static const uint8_t kQ5A16 = 0x20;      /* Rev 2.x A16: socket pin 2, bus line 16 (Rev 0/1: A18) */
static const uint8_t kQ6Rw = 0x40;       /* /RW: socket pin 31, bus line 22 */
static const uint8_t kQ7RegOn = 0x80;    /* ~REG_DISABLE: high = the regulator is on */

/* The shield revision under the socket. Rev 0 and Rev 1 have the same
 * socket nets (KiCad rev0 486f3d12 and rev1 b84e9e0e). They differ only in
 * the revision voltage ladder. */
enum Shield { SHIELD_REV_2_2, SHIELD_REV_1 };

/* A set of socket pins: bit n is socket pin n. */
inline uint32_t socket_pins(uint8_t a, uint8_t b = 0, uint8_t c = 0) {
    return ((uint32_t)1 << a) | (b ? (uint32_t)1 << b : 0) | (c ? (uint32_t)1 << c : 0);
}

/* The routes of one revision (the schematic), without the jumper settings. */
struct ShieldMap {
    Shield shield;
    uint8_t revision; /* the value that the firmware reads (rurp_shield.h) */
    /* The physical control bit of each latch-driven bus line. */
    uint8_t line16;   /* socket pin 2 */
    uint8_t line20;   /* socket pin 30 */
    uint8_t line21;   /* socket pin 1 */
    uint8_t line22;   /* socket pin 31 */
    /* The socket pins that the P1 node (Q8, switched by Q3) can reach. */
    uint32_t p1_route;
    /* True: the VCC pin of a 24-pin or 28-pin part follows a bus line (P28,
     * P30). False: a jumper can give it the +5 V rail. */
    bool switched_vcc;
};

/* Rev 2.x: document/rurp_ctrl_reg_rev2.png, and KiCad rev23 c2bd1116 (U4.14
 * Q5 = A16 = U5.2, U4.16 Q3 = P1_VPP_ENABLE = D33 anode). The P1 node: JP5
 * to socket pin 1, JP4 to socket pin 3 or 25. */
static const ShieldMap kShieldRev22 = {SHIELD_REV_2_2, REVISION_2_2, kQ5A16, kQ4A17, kQ3P1Vpp, kQ6Rw,
                                       socket_pins(1, 3, 25), true};
/* Rev 0/1: KiCad rev0 486f3d12 and rev1 b84e9e0e. U4.19 Q0 = A16 and
 * VPE_TO_VPP = U5.2. U4.14 Q5 = A18 = D33 anode, D33 cathode = U5.1. Q3
 * drives only Q8, whose collector goes to JP3: socket pin 1 or 3. JP1 and
 * JP2 give socket pins 28 and 30 the +5 V rail. */
static const ShieldMap kShieldRev1 = {SHIELD_REV_1, REVISION_1, kQ0VpeToVpp, kQ4A17, 0x20, kQ6Rw,
                                      socket_pins(1, 3), false};

/* The bus line of a socket pin that the P1 node can reach, through its
 * Schottky diode (D33, D11, D34): the logic level of the pin while Q3 is
 * off (pin_conversions in firestarter_app database.py). */
inline uint8_t p1_pin_line(uint8_t socket) {
    return socket == 1 ? 21 : (socket == 3 ? 15 : 11);
}

/* The latch bit that routes the rail to a socket pin on a shield: Q2 for
 * socket pin 24 (/OE, through Q6), Q3 for a pin in ShieldMap::p1_route (the
 * P1 node). 0: no route reaches that socket pin. */
inline uint8_t vpp_route(const ShieldMap& map, uint8_t socket) {
    if (socket == 24) return kQ2VpeOe;
    if (socket && (map.p1_route >> socket) & 1u) return kQ3P1Vpp;
    return 0;
}

/* The shield of the test that runs now. ds::run_on_shields() sets it
 * (_shared/ds_shields.h). attach() uses it when the test gives no shield. */
inline Shield& current_shield() {
    static Shield s = SHIELD_REV_2_2;
    return s;
}

/* True when the test that runs now used a route that is not the same on
 * Rev 2.2 and Rev 0/1, so the result on the two shields can differ.
 * attach() and the control latch set it. ds::run_on_shields() clears it. */
inline bool& shield_route_used() {
    static bool used = false;
    return used;
}

/* True when the bus line has another latch bit on Rev 0/1 than on Rev 2.2.
 * Lines 0 to 15 come from the address latches on both shields. */
inline bool line_differs(uint8_t line) {
    switch (line) {
        case 16: return kShieldRev22.line16 != kShieldRev1.line16;
        case 20: return kShieldRev22.line20 != kShieldRev1.line20;
        case 21: return kShieldRev22.line21 != kShieldRev1.line21;
        case 22: return kShieldRev22.line22 != kShieldRev1.line22;
        default: return false;
    }
}

/* True when a route of the part differs between the shields: the VCC pin of
 * a 24-pin or 28-pin part (ShieldMap::switched_vcc), a bus line of the pin
 * map (an address line, the /WE or VPP line, a line held high), or the route
 * of the VPP pin (`vpp_socket`, 0: none). */
inline bool routes_differ(const bus_config_t& bus, uint8_t pins, uint8_t vpp_socket) {
    if (pins < 32 && kShieldRev22.switched_vcc != kShieldRev1.switched_vcc) return true;
    for (int i = 0; i < ADDRESS_LINES_SIZE && bus.address_lines[i] != 0xFF; i++) {
        if (line_differs(bus.address_lines[i])) return true;
    }
    if (line_differs(bus.rw_line) || line_differs(bus.vpp_line)) return true;
    for (uint8_t line = 16; line < 32; line++) {
        if (((bus.static_high_mask >> line) & 1u) && line_differs(line)) return true;
    }
    return vpp_route(kShieldRev22, vpp_socket) != vpp_route(kShieldRev1, vpp_socket);
}

/* Rev 2.x: the bus line that switches VCC onto socket pin 28 (P28: Q11 and
 * Q12 from A13, U3.14), the VCC pin of a 24-pin part. Socket pin 30 (P30, the
 * VCC pin of a 28-pin part) is switched by line 20 (Q9 and Q10 from A17). */
static const uint8_t kP28Line = 13;
static const uint8_t kP30Line = 20;

/* The socket pin of a pin of the part: the part sits at the bottom of the
 * 32-pin socket, so pin n is socket pin n + (32 - pins) / 2 on both sides. */
inline uint8_t socket_pin(uint8_t chip_pin, uint8_t pins) {
    return (uint8_t)(chip_pin + (32 - pins) / 2);
}

/* Connects a model and the handle's pin map to the socket, and resets the
 * clock, the register cache and every pin. Call it before ds::run(). pins:
 * the package (24, 28 or 32), for the VCC pin and the routes. shield: the
 * board under the socket (default: current_shield()).
 * The route of the VPP pin of the part (Chip::vpp_pin) comes from the
 * shield: socket pin 24 is the /OE route (Q2), a pin in ShieldMap::p1_route
 * is the P1 route (Q3). A VPP pin that no route reaches cannot get VPP:
 * attach() then reports a HARDWARE warning and ends the test as passed. */
void attach(Chip* chip, const bus_config_t& bus, uint8_t pins, Shield shield = current_shield());

/* The shield that attach() set. */
Shield shield();

/* What the firmware's VPP measurement (rurp_read_voltage_mv) reads while
 * the regulator is on: the voltages are always correct, so ds::run() sets
 * it to the handle's vpp_mv. No model sees this value. */
void set_rail_reading_mv(uint16_t mv);

/* The model that attach() connected, or nullptr. */
Chip* attached();

uint64_t now_us();
void elapse_us(uint64_t us);

/* The rail level now: LOGIC_HIGH (regulator off), VPP or VPE. */
Level rail();

/* The pin levels now. */
Pins pins_now();

/* The physical control byte in the latch now. */
uint8_t physical_control();

/* The bus lines 0..23 now. */
uint32_t bus_lines_now();

/* True when the rail is on the part's VPP pin now: the route bit and the
 * regulator bit are on (physical byte). */
bool vpp_on();

/* The regulated rail is on the /OE line (physical bit 2 and the regulator). */
bool oe_high_voltage_on();

}  // namespace ds
