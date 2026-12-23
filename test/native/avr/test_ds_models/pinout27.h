/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The pinout self-test of the EPROM parts (eprom27.cpp, eprom27c.cpp,
 * eprom27e.cpp, eprom24.cpp): each spec field and model function that names
 * a pin of the part agrees with the DIP pinout of its datasheet
 * (EpromSpec::pinout, pinout.h):
 *   - Eprom27::vpp_pin() is the VPP pin of the drawing, and vpp_on_oe is true
 *     when that pin is also /OE (G/VPP, OE/VPP).
 *   - the program pulse pin of the pulse kind: /CE (CE_LOW); the pin on the
 *     /CE socket net with CE or PGM (CE_HIGH: CE/PGM, PD/PGM); a /PGM pin on
 *     a bus line with /CE on the /CE net (PGM_LOW); PD/PGM on the /OE net
 *     (PD_LOW). Only a PGM_LOW part has a /PGM pin on a bus line.
 *   - a11_on_ce_line: A11 is on the /CE socket net.
 *   - page_size: the VPP pin is also the page reset (VPP/RST).
 *   - the address pins are A0..An-1, one pin each, for size (or page_size)
 *     bytes.
 */

#pragma once

#include <unity.h>

#include <string>
#include <vector>

#include "../_shared/ds_models/eprom27_parts.h"

namespace ds {
namespace p27 {

/* The DIP pin of a part with `pins` pins on socket pin `socket`, or 0. */
inline uint8_t pin_on_socket(uint8_t socket, uint8_t pins) {
    const uint8_t offset = (uint8_t)((32 - pins) / 2);
    return (socket > offset && socket <= 32 - offset) ? (uint8_t)(socket - offset) : 0;
}

inline std::string name_of(const Pinout& p, uint8_t n) {
    return (n >= 1 && n <= p.pin.size()) ? p.pin[n - 1] : std::string("?");
}

/* Each difference between the spec and its pinout. */
inline std::vector<std::string> spec_pin_faults(const EpromSpec& s) {
    std::vector<std::string> out;
    const Pinout& p = s.pinout;
    char b[200];
    if (!p.cite) {
        out.push_back("no DIP pinout");
        return out;
    }
    if (p.pin.size() != p.pins) {
        snprintf(b, sizeof(b), "the pinout has %u names for %u pins", (unsigned)p.pin.size(), p.pins);
        out.push_back(b);
        return out;
    }

    /* VPP. */
    const Eprom27 chip(s);
    const uint8_t vpp = pin_with(p, "VPP");
    if (chip.vpp_pin(p.pins) != vpp) {
        snprintf(b, sizeof(b), "vpp_pin() is pin %u, the drawing has VPP on pin %u", chip.vpp_pin(p.pins), vpp);
        out.push_back(b);
    }
    const bool vpp_is_oe = vpp && has_token(name_of(p, vpp), "OE");
    if (s.vpp_on_oe != vpp_is_oe) {
        snprintf(b, sizeof(b), "vpp_on_oe is %s, the drawing has %s on pin %u", s.vpp_on_oe ? "true" : "false",
                 name_of(p, vpp).c_str(), vpp);
        out.push_back(b);
    }

    /* The program pulse pin. */
    const uint8_t ce = pin_on_socket(22, p.pins);
    const uint8_t oe = pin_on_socket(24, p.pins);
    const std::string ce_name = name_of(p, ce);
    const std::string oe_name = name_of(p, oe);
    if (s.kind != PGM_LOW && line_of(p, "PGM") != kNoLine) {
        snprintf(b, sizeof(b), "kind %d (not PGM_LOW), the drawing has PGM on pin %u", (int)s.kind, pin_with(p, "PGM"));
        out.push_back(b);
    }
    switch (s.kind) {
    case CE_LOW:
        if (!has_token(ce_name, "CE")) {
            snprintf(b, sizeof(b), "kind CE_LOW, the /CE net is pin %u %s", ce, ce_name.c_str());
            out.push_back(b);
        }
        break;
    case CE_HIGH:
        if (!has_token(ce_name, "CE") && !has_token(ce_name, "PGM")) {
            snprintf(b, sizeof(b), "kind CE_HIGH, the /CE net is pin %u %s", ce, ce_name.c_str());
            out.push_back(b);
        }
        break;
    case PGM_LOW:
        if (line_of(p, "PGM") == kNoLine) {
            out.push_back("kind PGM_LOW, the drawing has no PGM pin on a bus line");
        }
        if (!has_token(ce_name, "CE")) {
            snprintf(b, sizeof(b), "kind PGM_LOW, the /CE net is pin %u %s", ce, ce_name.c_str());
            out.push_back(b);
        }
        break;
    case PD_LOW:
        if (!has_token(oe_name, "PGM")) {
            snprintf(b, sizeof(b), "kind PD_LOW, the /OE net is pin %u %s", oe, oe_name.c_str());
            out.push_back(b);
        }
        break;
    }
    if (s.a11_on_ce_line != (address_bit(ce_name) == 11)) {
        snprintf(b, sizeof(b), "a11_on_ce_line is %s, the /CE net is pin %u %s", s.a11_on_ce_line ? "true" : "false",
                 ce, ce_name.c_str());
        out.push_back(b);
    }

    /* The page register. */
    const bool vpp_is_reset = vpp && has_token(name_of(p, vpp), "RESET");
    if ((s.page_size != 0) != vpp_is_reset) {
        snprintf(b, sizeof(b), "page_size is %lu, the drawing has %s on pin %u", (unsigned long)s.page_size,
                 name_of(p, vpp).c_str(), vpp);
        out.push_back(b);
    }

    /* The address pins. */
    uint32_t seen = 0;
    for (uint8_t n = 1; n <= p.pins; n++) {
        const int a = address_bit(name_of(p, n));
        if (a < 0) continue;
        if (a >= 32 || (seen >> a) & 1u) {
            snprintf(b, sizeof(b), "A%d twice or out of range (pin %u)", a, n);
            out.push_back(b);
            continue;
        }
        seen |= 1u << a;
    }
    const uint32_t bytes = s.page_size ? s.page_size : s.size;
    if (seen + 1 != bytes) {
        snprintf(b, sizeof(b), "address pins %lXh for %lu bytes", (unsigned long)seen, (unsigned long)bytes);
        out.push_back(b);
    }
    return out;
}

/* Every spec of the list agrees with its pinout. */
inline void assert_spec_pins(const std::vector<const EpromSpec*>& specs) {
    std::string all;
    for (const EpromSpec* s : specs) {
        const std::vector<std::string> v = spec_pin_faults(*s);
        if (!v.empty()) all += std::string(all.empty() ? "" : " | ") + s->part + " (" +
                               (s->pinout.cite ? s->pinout.cite : "-") + "): " + joined(v);
    }
    TEST_ASSERT_TRUE_MESSAGE(all.empty(), all.c_str());
}

}  // namespace p27
}  // namespace ds
