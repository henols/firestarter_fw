/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The DIP pinout of a part, as its datasheet draws it, and the socket of the
 * shield, as its schematic draws it. Together they give the bus line of each
 * pin of the part. part_bus() gives the bus that wires a model to the
 * socket as its datasheet shows. A suite attaches the model with it and gives
 * the firmware the row: a wrong row then gives wrong data in the read and
 * write tests.
 *
 * The pinouts (PINOUT_<id>()) and the socket table (kSocketLine, kSocketNet)
 * are in ds_pinouts.h, generated in the meta repository from
 * tools/pinmap/pinouts.toml. The app test that checks the pin map of each
 * chip database row against these pinouts uses the same source.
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

}  // namespace ds

#include "../ds_pinouts.h"

namespace ds {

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

inline std::string joined(const std::vector<std::string>& v) {
    std::string s;
    for (const std::string& e : v) s += (s.empty() ? "" : "; ") + e;
    return s;
}

}  // namespace ds
