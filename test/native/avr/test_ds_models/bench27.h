/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The bench of the self-tests of the 27C parts from Memory_Datasheets/
 * (eprom27c.cpp, eprom27e.cpp): an EPROM model (_shared/ds_models/eprom27.h)
 * and a pin driver (_shared/ds_pins.h). The driver takes every level and
 * time from the spec, so one driver serves every pulse kind.
 */

#pragma once

#include <unity.h>

#include <string>

#include "../_shared/ds_models/eprom27_parts.h"
#include "../_shared/ds_pins.h"
#include "selftest.h"

namespace ds {
namespace b27 {

struct Bench {
    explicit Bench(const EpromSpec& spec) : s(spec), c(spec), d(c, spec.vpp_on_oe) {}
    const EpromSpec& s;
    Eprom27 c;
    PinDriver d;
};

static const uint8_t DATA[8] = {0x12, 0x34, 0x00, 0xA5, 0x5A, 0x80, 0x01, 0xFE};

/* ASSERT_RULE with a page that is not a literal (the part-list helpers). */
inline void assert_rule(const Chip& c, const char* key, const char* page) {
    TEST_ASSERT_TRUE_MESSAGE(c.has(key), (std::string("rule ") + key + " did not fire; " + all_text(c)).c_str());
    TEST_ASSERT_TRUE_MESSAGE(c.text_of(key).find(page) != std::string::npos,
                             (c.text_of(key) + " does not cite " + page).c_str());
}

inline uint16_t mid(Band b) { return (uint16_t)((b.min_mv + b.max_mv) / 2); }

/* The nominal pulse: the middle of tPW, or 100 us where the datasheet gives
 * only "100 us" (AMD Flashrite). */
inline uint64_t nominal_pw(const EpromSpec& s) { return s.tpw_max_us == kNoMaxUs ? 100 : (s.tpw_min_us + s.tpw_max_us) / 2; }

inline bool g_part(const EpromSpec& s) { return s.kind == CE_LOW && s.vpp_on_oe; }

/* One program pulse of width w as the datasheet draws it:
 *   G/VPP (M27C801, AM27C080): G/VPP to VPP, /CE low pulse, VPP off.
 *   27256 kind (AM27C256, M27C256B, MX27C4000A): /OE high, /CE low pulse.
 *   /PGM parts: /OE high, /CE low, then /PGM low pulse.
 * VPP of a separate VPP pin is already on. */
inline void pulse(Bench& b, uint32_t a, uint8_t v, uint64_t w) {
    const EpromSpec& s = b.s;
    PinDriver& d = b.d;
    d.oe(false);
    d.address(a);
    d.data(v);
    d.wait(2);
    if (g_part(s)) {
        d.vpp(mid(s.vpp));
        d.wait(2);
        d.ce(true);
        d.wait(w);
        d.ce(false);
        d.wait(2);
        d.vpp(0);
    } else if (s.kind == CE_LOW) {
        d.ce(true);
        d.wait(w);
        d.ce(false);
        d.wait(2);
    } else {
        d.ce(true);
        d.wait(2);
        d.pgm(true);
        d.wait(w);
        d.pgm(false);
        d.wait(2);
    }
}

/* The program verify of the part (its verify row). */
inline uint8_t verify(Bench& b) {
    const EpromSpec& s = b.s;
    PinDriver& d = b.d;
    d.release();
    d.wait(2);
    uint8_t v;
    if (g_part(s)) {
        d.oe(true); /* G at VIL, tVR after VPP left it */
        d.wait(2);
        d.ce(true);
        d.wait(1);
        v = d.read();
        d.ce(false);
        d.oe(false);
    } else if (s.kind == CE_LOW) {
        d.oe(true); /* /CE at VIH, /OE at VIL, VPP on */
        d.wait(1);
        v = d.read();
        d.oe(false);
    } else {
        d.oe(true); /* /CE and /OE at VIL, /PGM at VIH, VPP on */
        d.ce(true);
        d.wait(1);
        v = d.read();
        d.oe(false);
        d.ce(false);
    }
    return v;
}

/* A read cycle: /CE and /OE (G) at VIL. */
inline uint8_t read_at(Bench& b, uint32_t a) {
    PinDriver& d = b.d;
    d.release();
    d.address(a);
    d.oe(true);
    d.wait(2);
    d.ce(true);
    d.wait(1);
    uint8_t v = d.read();
    d.ce(false);
    d.oe(false);
    d.wait(2);
    return v;
}

/* MARGIN MODE (Memory_Datasheets/23/M27C801.pdf p.8 Figure 6): A8 high, A9 at VID, G/VPP at VPP,
 * an /E pulse with A10 high (SET) or low (RESET). */
inline void margin(Bench& b, bool set) {
    PinDriver& d = b.d;
    d.ce(false);
    d.oe(false);
    d.address(0x0100u | (set ? 0x0400u : 0u));
    d.wait(2);
    d.a9(12000);
    d.wait(2);
    d.vpp(12750);
    d.wait(2);
    d.ce(true);
    d.wait(2);
    d.ce(false);
    d.wait(2);
    d.vpp(0);
    d.wait(2);
    d.a9(0);
    d.wait(2);
}

/* The steps of an algorithm. A self-test changes one. */
struct Algo {
    uint16_t vcc_mv = 0;       /* 0: the middle of the program VCC */
    uint64_t width_us = 0;     /* 0: nominal */
    bool final_check = true;
    bool overprogram = true;
    uint64_t limit_opw_us = 0; /* the pulse after the limit (2764 kind); 0: the datasheet width */
    bool on_board = false;     /* MX26C1000A: the On-Board algorithm (alt_vcc) */
};

/* The algorithm of the part: per byte, pulses with a verify after each, up
 * to the limit; an overprogram pulse where the part has one; then the
 * final check at the VCC levels of the flowchart. Returns false at FAIL. */
inline bool algorithm(Bench& b, uint32_t start, size_t n, const Algo& o = Algo()) {
    const EpromSpec& s = b.s;
    PinDriver& d = b.d;
    d.vcc(o.vcc_mv ? o.vcc_mv : mid(o.on_board ? s.alt_vcc : s.vcc_prog));
    d.wait(2);
    if (s.margin_mode) {
        margin(b, true);
    }
    if (!s.vpp_on_oe) {
        d.vpp(mid(s.vpp));
        d.wait(2);
    }
    const uint64_t w = o.width_us ? o.width_us : (o.on_board ? 25 : nominal_pw(s));
    const uint8_t max = o.on_board ? s.alt_max_pulses : s.max_pulses;
    const int limit = max == kNoPulseLimit ? 25 : max;
    bool ok = true;
    for (size_t i = 0; i < n; i++) {
        const uint32_t a = start + (uint32_t)i;
        int x = 0;
        bool good = false;
        if (s.no_byte_verify) {
            /* SST27SF: one pulse, no verify; the final compare decides. */
            pulse(b, a, DATA[i], w);
            continue;
        }
        for (;;) {
            pulse(b, a, DATA[i], w);
            x++;
            good = verify(b) == DATA[i];
            if (good || x == limit) {
                break;
            }
        }
        if (!good && s.overprogram_at_limit) {
            /* 2764 p.7 Figure 3: X = 15, overprogram, verify. */
            uint64_t opw = o.limit_opw_us;
            if (!opw) {
                opw = s.overprogram_factor ? (uint64_t)s.overprogram_factor * limit * w : 60000;
            }
            pulse(b, a, DATA[i], opw);
            good = verify(b) == DATA[i];
        } else if (good && o.overprogram && o.on_board) {
            pulse(b, a, DATA[i], 25); /* MX26C1000A p.4: one 25 us pulse */
        } else if (good && o.overprogram && (s.overprogram_factor || s.topw_max_us)) {
            pulse(b, a, DATA[i], s.overprogram_factor ? (uint64_t)s.overprogram_factor * x * w : 4000ull * x);
        }
        if (!good) {
            ok = false;
            break;
        }
    }
    if (s.margin_mode) {
        margin(b, false);
    }
    if (o.final_check && ok && s.final_vcc1_mv) {
        const uint16_t levels[2] = {o.on_board ? s.alt_final_vcc_mv : s.final_vcc1_mv,
                                    o.on_board ? (uint16_t)0 : s.final_vcc2_mv};
        for (uint16_t vcc : levels) {
            if (!vcc) {
                continue;
            }
            d.vcc(vcc);
            if (!s.vpp_on_oe) {
                /* VCC = VPP (AMD, Macronix, Intel, and the M27C256B read
                 * row). */
                d.vpp(s.vpp_read.contains(vcc) || s.vpp_read_at_vcc ? vcc : 5000);
            }
            d.wait(2);
            for (size_t i = 0; i < n; i++) {
                read_at(b, start + (uint32_t)i);
            }
        }
    }
    d.vcc(5000);
    if (!s.vpp_on_oe) {
        d.vpp(5000);
    }
    d.wait(2);
    return ok;
}

/* The identifier: A9 at VID, A0 low and high. */
inline void identifier(Bench& b, uint32_t extra_address = 0) {
    PinDriver& d = b.d;
    d.address(extra_address);
    d.a9(12000);
    d.wait(2);
    TEST_ASSERT_EQUAL_HEX8(b.s.manufacturer_id, read_at(b, extra_address));
    TEST_ASSERT_EQUAL_HEX8(b.s.device_id, read_at(b, extra_address | 1));
    d.a9(0);
}

/* ---- Reference and negative tests of every part ----------------------- */

inline void part_algorithm(const EpromSpec& s) {
    Bench b(s);
    b.c.pulses_needed[0x101] = 3;
    TEST_ASSERT_TRUE(algorithm(b, 0x100, 8));
    b.c.finish(b.d.t);
    ASSERT_CLEAN(b.c);
    assert_mem(b.c, 0x100, DATA, 8);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(3, b.c.pulses[0x101], "a verify after each pulse");
}

inline void part_read(const EpromSpec& s) {
    Bench b(s);
    b.c.mem[0x123] = 0x5A;
    TEST_ASSERT_EQUAL_HEX8(0x5A, read_at(b, 0x123));
    ASSERT_CLEAN(b.c);
}

/* The program inhibit row: /CE at VIH with VPP on. Nothing programs. */
inline void part_program_inhibit(const EpromSpec& s) {
    Bench b(s);
    PinDriver& d = b.d;
    d.vcc(mid(s.vcc_prog));
    d.wait(2);
    d.oe(false);
    d.address(0x40);
    d.data(0x00);
    d.wait(2);
    d.vpp(mid(s.vpp));
    d.wait(2);
    if (s.kind == PGM_LOW) {
        d.pgm(true);
        d.wait(nominal_pw(s));
        d.pgm(false);
    } else {
        d.wait(nominal_pw(s));
    }
    d.wait(2);
    d.vpp(s.vpp_on_oe ? 0 : 5000);
    d.vcc(5000);
    ASSERT_CLEAN(b.c);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x40]);
}

/* The algorithm at VCC 5 V: a HARDWARE rule (the shield gives 5 V). */
inline void part_program_at_5v(const EpromSpec& s, const char* page) {
    Bench b(s);
    Algo o;
    o.vcc_mv = 5000;
    algorithm(b, 0x100, 2, o);
    b.c.finish(b.d.t);
    assert_rule(b.c, "vcc_prog", page);
    TEST_ASSERT_TRUE_MESSAGE(b.c.violations_text(FIRMWARE).empty(), all_text(b.c).c_str());
}

inline void part_vpp_above_abs(const EpromSpec& s, const char* page) {
    Bench b(s);
    b.d.vpp(s.vpp_abs_max_mv + 500);
    assert_rule(b.c, "vpp_abs", page);
}

inline void part_no_final_check(const EpromSpec& s, const char* page) {
    Bench b(s);
    Algo o;
    o.final_check = false;
    algorithm(b, 0x100, 2, o);
    b.c.finish(b.d.t);
    assert_rule(b.c, "final_check", page);
}

/* A byte that never programs: FAIL at the pulse limit, and one pulse more
 * breaks max_pulses. */
inline void part_pulse_limit(const EpromSpec& s, const char* page) {
    Bench b(s);
    b.c.pulses_needed[0x100] = 1000;
    TEST_ASSERT_FALSE(algorithm(b, 0x100, 1));
    b.c.finish(b.d.t);
    TEST_ASSERT_TRUE_MESSAGE(b.c.violations_text(FIRMWARE).empty(), all_text(b.c).c_str());
    b.d.vcc(mid(s.vcc_prog));
    if (!s.vpp_on_oe) {
        b.d.vpp(mid(s.vpp));
    }
    b.d.wait(2);
    pulse(b, 0x100, DATA[0], nominal_pw(s));
    assert_rule(b.c, "max_pulses", page);
}

inline void part_two_pulses_without_a_verify(const EpromSpec& s, const char* page) {
    Bench b(s);
    b.d.vcc(mid(s.vcc_prog));
    if (!s.vpp_on_oe) {
        b.d.vpp(mid(s.vpp));
    }
    b.d.wait(2);
    b.c.pulses_needed[0x100] = 3;
    pulse(b, 0x100, 0x00, nominal_pw(s));
    pulse(b, 0x100, 0x00, nominal_pw(s));
    assert_rule(b.c, "verify_between", page);
}

}  // namespace b27
}  // namespace ds
