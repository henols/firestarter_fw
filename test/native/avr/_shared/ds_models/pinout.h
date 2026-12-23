/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The DIP pinout of a part, as its datasheet draws it, and the socket of the
 * shield, as its schematic draws it. Together they give the bus line of each
 * pin of the part. Two uses:
 *   - check_pinout(): a host row (the pin map that the host sends) puts each
 *     address line, /WE, VPP and each line that it holds high on the pin that
 *     the datasheet gives.
 *   - part_bus(): the bus that wires a model to the socket as its datasheet
 *     shows. A suite attaches the model with it and gives the firmware the
 *     row: a wrong row then gives wrong data in the read and write tests.
 *
 * Pinout::pin[n - 1] is DIP pin n. A name holds one or more tokens joined by
 * "/", as the datasheet prints the pin (for example "OE/VPP" or "CE/PGM"):
 *   A<n>   address input n          DQ<n>  data I/O n
 *   CE     the active-low chip enable (also /CS, /CS1, /E)
 *   OE     the active-low output enable (also /G)
 *   PD     the TI power-down input (PD/PGM of the TMS2516): high powers the
 *          part down, so it selects the part as /CE does (TMS2516.pdf p.2)
 *   CS     the TI /CS of the TMS2516: VIH disables the outputs, as /OE
 *          does (TMS2516.pdf p.2 mode table, "Output Disable")
 *   WE     the active-low write enable (also /W, /RW)
 *   PGM    the active-low program input of an EPROM (also /P)
 *   VPP    the program voltage input
 *   CS2    an active-high chip select (also CE2, E2)
 *   RESET  the active-low reset (RESET#, /RP of a NOR part)
 *   RP     the active-low power-down input of an Intel flash (RP#, PWD)
 *   VCC    the supply (also VDD when it is the only supply, as on the
 *          SST and Winbond parts), GND (also VSS), NC, DU (do not use)
 *   Other tokens (RDY, BUSY, IRQ, FT, VBB, VDD, ...) as the datasheet names
 *   them. The check does not drive them. VBB and VDD (when the part has a
 *   VCC too) are supplies that the shield does not have.
 *
 * The socket (RURP_Rev2.3.kicad_sch in firestarter_app
 * datasheets/Memory_Datasheets/07, the socket U5, the latches U2, U3 and U4,
 * net by net). A part sits at the bottom of the 32-pin socket: pin n of a
 * part with `pins` pins is socket pin n + (32 - pins) / 2 (socket_pin() in
 * ds_socket.h).
 *   socket 12..5               net A0..A7   U2 Q0..Q7            line 0..7
 *   socket 27                  net A8       U3 Q0                line 8
 *   socket 26                  net A9       U3 Q1 through D10    line 9
 *   socket 23                  net A10      U3 Q2                line 10
 *   socket 25                  net A11      U3 Q3 through D34    line 11
 *   socket 4                   net A12      U3 Q4                line 12
 *   socket 28                  net P28      Q11/Q12 from A13     line 13
 *   socket 29                  net A14      U3 Q6                line 14
 *   socket 3                   net A15      U3 Q7 through D11    line 15
 *   socket 2                   net P2       U4 Q5                line 16
 *   socket 30                  net P30      Q9/Q10 from A17      line 20
 *   socket 1                   net P1_VPP_ENABLE, U4 Q3, D33     line 21
 *   socket 31                  net P31 (~RW) U4 Q6               line 22
 *   socket 22                  net ~ROM_CE (Arduino D13)         /CE
 *   socket 24                  net ~ROM_OE (Arduino D10)         /OE
 *   socket 13..15, 17..21      net D0..D7                        data
 *   socket 32, 16              +5V, GND
 * The bus line of a latch output is its bit in the latch byte: U2 holds
 * lines 0..7, U3 lines 8..15. Lines 16, 20, 21 and 22 are the control latch
 * bits that ds_socket.h (ShieldMap) takes from the same schematic. Socket
 * pins 28 and 30 are also the VCC pin of a 24-pin and a 28-pin part: P28 and
 * P30 are +5 V while their line is high.
 */

#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "../ds_socket.h"
#include "../pin_map.h"

namespace ds {

/* The DIP pinout of a part. cite: "file p.N figure". A datasheet with no DIP
 * drawing has cite == nullptr and no pins. */
struct Pinout {
    const char* cite = nullptr;
    uint8_t pins = 0;
    std::vector<std::string> pin; /* pin[n - 1]: the name of DIP pin n */
    /* The bytes that the address pins reach, when a page register selects
     * the rest of the part (27011: 16 KB pages). 0: the size of the row. */
    uint32_t window = 0;
};

static const uint8_t kNoLine = 0xFF;

/* The bus line of each socket pin (index 1..32), kNoLine for a fixed net. */
static const uint8_t kSocketLine[33] = {
    kNoLine,
    21, 16, 15, 12, 7, 6, 5, 4,                                       /* socket 1..8 */
    3, 2, 1, 0, kNoLine, kNoLine, kNoLine, kNoLine,                   /* socket 9..16 */
    kNoLine, kNoLine, kNoLine, kNoLine, kNoLine, kNoLine, 10, kNoLine, /* socket 17..24 */
    11, 9, 8, 13, 14, 20, 22, kNoLine,                                 /* socket 25..32 */
};

/* The fixed net of each socket pin (index 1..32), nullptr for a bus line. */
static const char* const kSocketNet[33] = {
    nullptr,
    nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, /* 1..8 */
    nullptr, nullptr, nullptr, nullptr, "DQ0", "DQ1", "DQ2", "GND",          /* 9..16 */
    "DQ3", "DQ4", "DQ5", "DQ6", "DQ7", "CE", nullptr, "OE",                  /* 17..24 */
    nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, "VCC",    /* 25..32 */
};

/* The socket pin of the VCC pin of a part: socket 32, or the switched VCC net
 * P30 (28-pin) or P28 (24-pin). */
inline uint8_t vcc_socket(uint8_t pins) {
    return pins == 28 ? 30 : (pins == 24 ? 28 : 32);
}

/* True when the pin name has the token. */
inline bool has_token(const std::string& name, const char* token) {
    size_t start = 0;
    while (start <= name.size()) {
        size_t end = name.find('/', start);
        if (end == std::string::npos) end = name.size();
        if (name.compare(start, end - start, token) == 0) return true;
        start = end + 1;
    }
    return false;
}

/* The number n of a token "<prefix><n>" in the pin name, or -1. */
inline int numbered_token(const std::string& name, const char* prefix) {
    const size_t len = strlen(prefix);
    size_t start = 0;
    while (start <= name.size()) {
        size_t end = name.find('/', start);
        if (end == std::string::npos) end = name.size();
        if (end - start > len && name.compare(start, len, prefix) == 0) {
            int n = 0;
            bool digits = true;
            for (size_t i = start + len; i < end; i++) {
                if (name[i] < '0' || name[i] > '9') digits = false;
                n = n * 10 + (name[i] - '0');
            }
            if (digits) return n;
        }
        start = end + 1;
    }
    return -1;
}

/* The tokens that a pin on a fixed net can have: the /CE net also takes
 * the TI PD, and the /OE net the TI CS. */
inline bool on_net(const std::string& name, const char* net) {
    if (strcmp(net, "CE") == 0) return has_token(name, "CE") || has_token(name, "PD");
    if (strcmp(net, "OE") == 0) return has_token(name, "OE") || has_token(name, "CS");
    return has_token(name, net);
}

/* True when no row can serve DIP pin n as the datasheet names it: the pin
 * sits on a fixed net of the socket that is not its function, or it is a
 * supply that the shield does not have (VBB, or VDD next to VCC). A row
 * difference at such a pin is a limit of the shield, not of the row. */
inline bool shield_cannot_serve(const std::string& name, uint8_t socket) {
    const char* net = kSocketNet[socket];
    if (net && !on_net(name, net)) return true;
    return has_token(name, "VBB") || (has_token(name, "VDD") && !has_token(name, "VCC"));
}

inline int address_bit(const std::string& name) {
    return numbered_token(name, "A");
}

/* The DIP pin that has the token, or 0. */
inline uint8_t pin_with(const Pinout& p, const char* token) {
    for (size_t i = 0; i < p.pin.size(); i++) {
        if (has_token(p.pin[i], token)) return (uint8_t)(i + 1);
    }
    return 0;
}

/* The bus line of DIP pin n, or kNoLine (a fixed net). */
inline uint8_t line_of_pin(const Pinout& p, uint8_t n) {
    return n ? kSocketLine[socket_pin(n, p.pins)] : kNoLine;
}

/* The bus line of the pin that has the token, or kNoLine. */
inline uint8_t line_of(const Pinout& p, const char* token) {
    return line_of_pin(p, pin_with(p, token));
}

/* The DIP pin of a part with `pins` pins on bus line `line`, or 0. */
inline uint8_t pin_of_line(uint8_t line, uint8_t pins) {
    const uint8_t offset = (uint8_t)((32 - pins) / 2);
    for (uint8_t s = (uint8_t)(offset + 1); s <= 32 - offset; s++) {
        if (kSocketLine[s] == line) return (uint8_t)(s - offset);
    }
    return 0;
}

/* The bus that wires the part to the socket as its datasheet shows: A<n> on
 * the line of its pin, /WE or /PGM on rw_line, VPP on vpp_line (each only
 * when its pin is on a bus line). It holds no line high: that is the row. */
inline bus_config_t part_bus(const Pinout& p) {
    bus_config_t bus = pin_map({});
    for (size_t i = 0; i < p.pin.size(); i++) {
        const int a = address_bit(p.pin[i]);
        if (a >= 0 && a < ADDRESS_LINES_SIZE) {
            bus.address_lines[a] = line_of_pin(p, (uint8_t)(i + 1));
        }
    }
    const uint8_t we = line_of(p, "WE");
    bus.rw_line = we != kNoLine ? we : line_of(p, "PGM");
    bus.vpp_line = line_of(p, "VPP");
    derive_address_fields(&bus);
    return bus;
}

/* Each difference between a host row (package, size, bus) and the datasheet
 * pinout, as "pin N (socket S, line L): datasheet X, row Y". Empty: the row
 * agrees with the datasheet. With `hardware`, a difference at a pin that no
 * row can serve (shield_cannot_serve) goes there and not in the result. */
inline std::vector<std::string> check_pinout(const Pinout& p, uint8_t pins, uint32_t size, const bus_config_t& bus,
                                             std::vector<std::string>* hardware = nullptr) {
    std::vector<std::string> out;
    char b[200];
    if (pins != p.pins) {
        snprintf(b, sizeof(b), "package: datasheet DIP%u, row DIP%u", p.pins, pins);
        out.push_back(b);
        return out;
    }
    auto name = [&](uint8_t n) { return n >= 1 && n <= p.pin.size() ? p.pin[n - 1] : std::string("?"); };
    auto bad = [&](uint8_t n, const std::string& row) {
        const uint8_t s = socket_pin(n, pins);
        if (kSocketLine[s] != kNoLine) {
            snprintf(b, sizeof(b), "pin %u (socket %u, line %u): datasheet %s, row %s", n, s, kSocketLine[s],
                     name(n).c_str(), row.c_str());
        } else {
            snprintf(b, sizeof(b), "pin %u (socket %u): datasheet %s, row %s", n, s, name(n).c_str(), row.c_str());
        }
        (hardware && n && shield_cannot_serve(name(n), s) ? *hardware : out).push_back(b);
    };
    auto held_high = [&](uint8_t line) { return line != kNoLine && ((bus.static_high_mask >> line) & 1u); };

    /* The address lines of the row. */
    uint8_t mapped = 0;
    while (mapped < ADDRESS_LINES_SIZE && bus.address_lines[mapped] != kNoLine) {
        const uint8_t line = bus.address_lines[mapped];
        const uint8_t n = pin_of_line(line, pins);
        const std::string use = "A" + std::to_string(mapped);
        if (n == 0) {
            snprintf(b, sizeof(b), "row %s on line %u: no pin of a DIP%u part", use.c_str(), line, pins);
            out.push_back(b);
        } else if (address_bit(name(n)) != (int)mapped) {
            bad(n, use);
        }
        mapped++;
    }
    const uint32_t reach = p.window && p.window < size ? p.window : size;
    uint8_t bits = 0;
    while (bits < 32 && ((uint64_t)1 << bits) < reach) bits++;
    if (mapped < bits) {
        snprintf(b, sizeof(b), "row: %u address lines for %lu bytes", mapped, (unsigned long)size);
        out.push_back(b);
    }
    /* Each address pin of the datasheet has its line. */
    for (uint8_t n = 1; n <= pins; n++) {
        const int a = address_bit(name(n));
        if (a >= (int)mapped) bad(n, "no address line (the row maps A0-A" + std::to_string(mapped - 1) + ")");
    }

    /* The fixed nets of the socket and the VCC pin. */
    for (uint8_t n = 1; n <= pins; n++) {
        const char* net = kSocketNet[socket_pin(n, pins)];
        if (net && !on_net(name(n), net)) bad(n, std::string("socket net ") + net);
    }
    const uint8_t vcc = (uint8_t)(vcc_socket(pins) - (32 - pins) / 2);
    if (!has_token(name(vcc), "VCC")) bad(vcc, "VCC (the socket VCC of a DIP" + std::to_string(pins) + " part)");

    /* /WE or /PGM. */
    if (bus.rw_line != kNoLine) {
        const uint8_t n = pin_of_line(bus.rw_line, pins);
        if (n == 0 || !(has_token(name(n), "WE") || has_token(name(n), "PGM"))) bad(n, "rw (/WE or /PGM)");
    }
    for (uint8_t n = 1; n <= pins; n++) {
        const uint8_t line = line_of_pin(p, n);
        if (line != kNoLine && (has_token(name(n), "WE") || has_token(name(n), "PGM")) && bus.rw_line != line &&
            !held_high(line)) {
            bad(n, "not the rw line and not held high");
        }
    }

    /* VPP. */
    if (bus.vpp_line != kNoLine) {
        const uint8_t n = pin_of_line(bus.vpp_line, pins);
        if (n == 0 || !has_token(name(n), "VPP")) bad(n, "vpp");
    }
    for (uint8_t n = 1; n <= pins; n++) {
        const uint8_t line = line_of_pin(p, n);
        if (line != kNoLine && has_token(name(n), "VPP") && bus.vpp_line != line) bad(n, "not the vpp line");
    }

    /* The lines that the row holds high, and the select inputs that must be. */
    static const char* const kMayBeHigh[] = {"VCC", "RESET", "RP", "CS2", "CE2", "WE", "PGM", "VPP", "NC", "DU"};
    for (uint8_t line = 0; line < 32; line++) {
        if (!held_high(line)) continue;
        const uint8_t n = pin_of_line(line, pins);
        bool ok = false;
        for (const char* t : kMayBeHigh) ok = ok || (n && has_token(name(n), t));
        if (!ok) {
            if (n) {
                bad(n, "held high");
            } else {
                snprintf(b, sizeof(b), "row holds line %u high: no pin of a DIP%u part", line, pins);
                out.push_back(b);
            }
        }
    }
    static const char* const kMustBeHigh[] = {"RESET", "RP", "CS2", "CE2"};
    for (uint8_t n = 1; n <= pins; n++) {
        for (const char* t : kMustBeHigh) {
            const uint8_t line = line_of_pin(p, n);
            if (has_token(name(n), t) && line != kNoLine && !held_high(line) && bus.rw_line != line &&
                bus.vpp_line != line) {
                bad(n, "not held high");
            }
        }
    }
    return out;
}

/* check_pinout() for a host row (HostRow in host_pin_maps.h). */
template <class Row>
inline std::vector<std::string> check_row_pinout(const Pinout& p, const Row& row,
                                                 std::vector<std::string>* hardware = nullptr) {
    return check_pinout(p, row.pins, row.size, row.bus, hardware);
}

inline std::string joined(const std::vector<std::string>& v) {
    std::string s;
    for (const std::string& e : v) s += (s.empty() ? "" : "; ") + e;
    return s;
}

}  // namespace ds
