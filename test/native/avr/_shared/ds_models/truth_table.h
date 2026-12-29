/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The truth table (mode table, operating modes, bus operations) of a part, as
 * its datasheet prints it, and one self-test that drives each row through the
 * model of the part.
 *
 * The truth table is the ground truth of the datasheet suites. A firmware
 * test checks the data in both directions: after a write the part holds the
 * bytes that the host sent, and after a read the host has the bytes that the
 * part holds. These two checks find a wrong pin map, a wrong select line or a
 * wrong mode only when the model decodes its pins as the datasheet does. So:
 *   - Each row is copied from the datasheet table, with its page and table in
 *     TruthTable::cite. No row comes from the model or from the firmware.
 *   - When the model and the table differ, the model gets the fix.
 *
 * A row gives the level of each pin and the mode of the part:
 *   L, H      VIL, VIH
 *   VPP, VPE  the high voltages of the socket (ds_socket.h, Level): VPP is the
 *             program voltage, VPE the other high voltages (VID, VHH, VH)
 *   X         don't care: the check runs the row with L and with H
 *   pulse     the pin that the datasheet draws as a pulse. The check holds it
 *             at the other logic level, gives the pulse (TruthAdapter::
 *             pulse_us), and puts the other level back.
 *   vcc       H (the default) or L: VCC off, for a row that the datasheet gives
 *             with VCC below its operating level.
 *
 * An X of a row covers each level, so it can also cover the levels of a more
 * specific row of the same table (for example "Program Inhibit: X X VIH"
 * covers the Read row). A combination that a row with fewer X also covers is
 * checked as that row, not as the general one.
 *
 * check_truth_table() runs each row (each X as L and as H) on a new model:
 *   0. At the idle levels it calls TruthAdapter::before (if set), for a row
 *      that the datasheet gives after a command sequence.
 *   1. From the idle levels (TruthAdapter::idle) it sets the address, the
 *      data (only for a row whose part does not drive D0..D7), A0, VPP, A9,
 *      the select lines, /OE, /CE and /WE, in that order, step_us apart.
 *   2. It holds the row (or gives the pulse). In a READ, VERIFY or ID row it
 *      reads D0..D7 there.
 *   3. It puts the idle levels back in the opposite order. An ERASE row
 *      with TruthAdapter::erase_oe_low_us first puts /OE low.
 * It checks:
 *   - outputs_enabled() is true only for READ, VERIFY and ID (not checked
 *     for WRITE_INHIBIT, a row whose I/O the datasheet does not give);
 *   - READ and VERIFY return the cell, ID returns TruthAdapter::id;
 *   - TruthAdapter::did is true for WRITE, PROGRAM and ERASE, and false for
 *     all other modes (a row that is not a write stores nothing);
 *   - an ERASE row turns the cell from 00h to FFh;
 *   - the model records no rule for a row that the datasheet allows, and at
 *     least one rule for a NOT_ALLOWED row.
 */

#pragma once

#include <unity.h>

#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../ds_pins.h"
#include "../ds_socket.h"

namespace ds {

/* The level of a pin in a truth-table row. */
enum class T : uint8_t { L, H, VPP, VPE, X };

enum class Mode : uint8_t {
    READ,            /* the part drives the cell on D0..D7 */
    OUTPUT_DISABLE,  /* selected, outputs off */
    STANDBY,         /* not selected */
    WRITE,           /* a bus write cycle: a stored byte or a command write */
    PROGRAM,         /* a program pulse */
    PROGRAM_INHIBIT, /* program voltage on, no pulse reaches the part */
    VERIFY,          /* program-verify: the part drives the cell */
    ID,              /* the identifier: the part drives the ID code */
    ERASE,           /* an erase by pin levels (for example /OE at VH) */
    NOT_ALLOWED,     /* the datasheet forbids the row: the model records a rule */
    WRITE_INHIBIT,   /* no write; the datasheet gives no I/O state ("-"), so the
                        outputs are not checked */
};

/* The pin that the datasheet draws as a pulse in a row. */
enum class Pulse : uint8_t { NONE, CE, OE, WE };

struct TruthRow {
    const char* name; /* the mode name as the datasheet prints it */
    T ce;             /* /CE (or CS1, /E, CE/PGM) */
    T oe;             /* /OE (or /G, OE/VPP: then VPP is the high level) */
    T we;             /* /WE or /PGM; X for a part without one */
    T cs2;            /* the second select pin (CS2, E2) on TruthAdapter::cs2_line */
    T vpp;            /* the VPP pin; for VPP on /OE use the oe column */
    T a9;             /* A9: L, H, or VPE for the identifier (VID, VH) */
    T a0;             /* A0, for the identifier rows */
    T aux;            /* one other pin of the part on TruthAdapter::aux_line (D/NV) */
    Mode mode;
    Pulse pulse;
    T vcc = T::H; /* L: VCC off (below VPFD or VDR) */
};

struct TruthTable {
    const char* cite; /* "file p.N Table name" */
    std::vector<TruthRow> rows;
};

/* How one model family is driven and observed. */
struct TruthAdapter {
    /* A new model in its state after power-up. */
    std::function<std::unique_ptr<Chip>()> make;
    bool vpp_on_oe = false;
    int cs2_line = -1;
    int aux_line = -1;
    /* The levels at rest, between two rows: /CE, /OE and /WE high, VPP at
     * its read level, A9 logic, the select lines active. */
    TruthRow idle = {"idle", T::H, T::H, T::H, T::H, T::H, T::L, T::L, T::L, Mode::STANDBY, Pulse::NONE};
    /* The time between two pin changes: longer than every setup and hold
     * minimum of the part. */
    uint64_t step_us = 10;
    /* The time at the row levels, or the pulse width. */
    uint64_t pulse_us = 1;
    /* For an ERASE row: /OE goes low this long before the pins go back to
     * the idle levels (/WE rises first). 0: /OE stays at its row level
     * until the idle levels. */
    uint64_t erase_oe_low_us = 0;
    /* For a row with VCC off: the time from VCC off to the row (for example
     * the power-fail detect time), and from VCC on to the next row. */
    uint64_t vcc_off_us = 0;
    /* The address of the cycle (A0 comes from the row) and the data that the
     * shield drives. */
    uint32_t address = 0x1554;
    uint8_t data = 0x00;
    /* Puts v in the cell, and reads the cell. */
    std::function<void(Chip&, uint32_t, uint8_t)> seed;
    std::function<uint8_t(Chip&, uint32_t)> cell;
    /* True when the write, program or erase of the row reached the part (a
     * stored byte, a counted pulse, a command write, an erase). */
    std::function<bool(Chip&)> did;
    /* The ID code at an address of an ID row. Empty: the part has no ID row. */
    std::function<uint8_t(uint32_t)> id;
    /* Called for each row at the idle levels, before the row: the bus cycles
     * that the datasheet gives before the row (for example a command
     * sequence). It ends at the idle levels and leaves the cell of the row
     * as it is. `did` reports only what the row does after it. Empty: no
     * cycles. */
    std::function<void(Chip&, PinDriver&, const TruthRow&)> before;
};

namespace truth_detail {

inline Level level_of(T t) {
    switch (t) {
        case T::L:
            return LOGIC_LOW;
        case T::VPP:
            return VPP;
        case T::VPE:
            return VPE;
        default:
            return LOGIC_HIGH;
    }
}

inline const char* t_name(T t) {
    switch (t) {
        case T::L:
            return "L";
        case T::H:
            return "H";
        case T::VPP:
            return "VPP";
        case T::VPE:
            return "VPE";
        default:
            return "X";
    }
}

inline const char* mode_name(Mode m) {
    static const char* const names[] = {"READ",    "OUTPUT_DISABLE", "STANDBY", "WRITE", "PROGRAM",
                                        "PROGRAM_INHIBIT", "VERIFY", "ID", "ERASE", "NOT_ALLOWED",
                                        "WRITE_INHIBIT"};
    return names[(int)m];
}

inline bool drives_data(Mode m) {
    return m == Mode::READ || m == Mode::VERIFY || m == Mode::ID;
}

inline bool acts(Mode m) {
    return m == Mode::WRITE || m == Mode::PROGRAM || m == Mode::ERASE;
}

/* The level columns of a row. */
static T TruthRow::*const kColumns[] = {&TruthRow::ce,  &TruthRow::oe, &TruthRow::we, &TruthRow::cs2, &TruthRow::vpp,
                                        &TruthRow::a9,  &TruthRow::a0, &TruthRow::aux, &TruthRow::vcc};
static const int kColumnCount = 9;

inline int x_count(const TruthRow& r) {
    int n = 0;
    for (int c = 0; c < kColumnCount; c++) {
        n += r.*kColumns[c] == T::X ? 1 : 0;
    }
    return n;
}

/* True when row `r` (with its X) covers the levels of `x` (with no X). */
inline bool covers(const TruthRow& r, const TruthRow& x) {
    for (int c = 0; c < kColumnCount; c++) {
        if (r.*kColumns[c] != T::X && r.*kColumns[c] != x.*kColumns[c]) {
            return false;
        }
    }
    return true;
}

/* Each X of the row as L and as H. */
inline void expand(const TruthRow& r, std::vector<TruthRow>* out) {
    std::vector<TruthRow> rows{r};
    for (int c = 0; c < kColumnCount; c++) {
        std::vector<TruthRow> next;
        for (const TruthRow& x : rows) {
            T TruthRow::*const* m = kColumns;
            if (x.*m[c] == T::X) {
                TruthRow lo = x, hi = x;
                lo.*m[c] = T::L;
                hi.*m[c] = T::H;
                next.push_back(lo);
                next.push_back(hi);
            } else {
                next.push_back(x);
            }
        }
        rows.swap(next);
    }
    out->insert(out->end(), rows.begin(), rows.end());
}

inline std::string row_text(const TruthTable& t, const TruthRow& r) {
    char b[256];
    snprintf(b, sizeof(b), "%s, row \"%s\" (%s): CE %s OE %s WE %s CS2 %s VPP %s A9 %s A0 %s AUX %s VCC %s", t.cite,
             r.name, mode_name(r.mode), t_name(r.ce), t_name(r.oe), t_name(r.we), t_name(r.cs2), t_name(r.vpp),
             t_name(r.a9), t_name(r.a0), t_name(r.aux), t_name(r.vcc));
    return b;
}

inline bool low(T t) {
    return t == T::L;
}

inline T other(T t) {
    return t == T::L ? T::H : T::L;
}

/* Sets one control pin of the driver. A high voltage on /OE goes through
 * vpp() on a part with VPP on /OE, else through oe_hv(). */
inline void set_pin(PinDriver& d, bool vpp_on_oe, Pulse pin, T t) {
    switch (pin) {
        case Pulse::CE:
            d.ce(low(t));
            break;
        case Pulse::OE:
            if (t == T::VPP || t == T::VPE) {
                if (d.p.oe_low) d.oe(false);
                if (vpp_on_oe) {
                    d.vpp(level_of(t));
                } else {
                    d.oe_hv(level_of(t));
                }
            } else {
                /* A logic level gives back the /OE logic level. */
                if (vpp_on_oe) {
                    d.vpp(level_of(t));
                } else {
                    d.oe_hv(level_of(t));
                }
                d.oe(low(t));
            }
            break;
        case Pulse::WE:
            d.we(low(t));
            break;
        default:
            break;
    }
}

inline uint32_t lines_of(const TruthAdapter& a, const TruthRow& r) {
    uint32_t l = 0;
    if (a.cs2_line >= 0 && r.cs2 == T::H) l |= 1u << a.cs2_line;
    if (a.aux_line >= 0 && r.aux == T::H) l |= 1u << a.aux_line;
    return l;
}

}  // namespace truth_detail

/* Drives each row of the table through a new model (see the file header). */
inline void check_truth_table(const TruthTable& table, const TruthAdapter& a) {
    using namespace truth_detail;
    TEST_ASSERT_FALSE_MESSAGE(table.rows.empty(), "the truth table has no rows");
    std::vector<TruthRow> rows;
    for (const TruthRow& r : table.rows) {
        std::vector<TruthRow> mine;
        expand(r, &mine);
        for (const TruthRow& x : mine) {
            bool other = false;
            for (const TruthRow& s : table.rows) {
                other = other || (x_count(s) < x_count(r) && covers(s, x));
            }
            if (!other) {
                rows.push_back(x);
            }
        }
    }
    for (const TruthRow& r : rows) {
        const std::string where = row_text(table, r);
        std::unique_ptr<Chip> chip = a.make();
        PinDriver d(*chip, a.vpp_on_oe);
        uint32_t addr = a.address;
        if (r.a0 != T::X) {
            addr = (addr & ~1u) | (r.a0 == T::H ? 1u : 0u);
        }
        const uint8_t seeded = drives_data(r.mode) ? 0xA5 : r.mode == Mode::ERASE ? 0x00 : 0xFF;
        a.seed(*chip, addr, seeded);
        if (r.vcc == T::L) {
            d.vcc(LOGIC_LOW);
            d.wait(a.vcc_off_us);
        }

        /* The idle levels. */
        d.lines(lines_of(a, a.idle));
        set_pin(d, a.vpp_on_oe, Pulse::WE, a.idle.we);
        set_pin(d, a.vpp_on_oe, Pulse::CE, a.idle.ce);
        set_pin(d, a.vpp_on_oe, Pulse::OE, a.idle.oe);
        d.vpp(level_of(a.idle.vpp));
        d.wait(a.step_us);

        /* 0. The cycles before the row. */
        if (a.before) {
            a.before(*chip, d, r);
            d.wait(a.step_us);
        }

        /* 1. Into the row. */
        d.address(addr);
        d.wait(a.step_us);
        if (!drives_data(r.mode)) {
            d.data(a.data);
            d.wait(a.step_us);
        }
        if (!a.vpp_on_oe && r.vpp != a.idle.vpp) {
            d.vpp(level_of(r.vpp));
            d.wait(a.step_us);
        }
        if (r.a9 == T::VPP || r.a9 == T::VPE) {
            d.a9(level_of(r.a9));
            d.wait(a.step_us);
        } else if (r.a9 != T::X && ((addr >> 9) & 1) != (r.a9 == T::H ? 1u : 0u)) {
            addr ^= 1u << 9;
            a.seed(*chip, addr, seeded);
            d.address(addr);
            d.wait(a.step_us);
        }
        d.lines(lines_of(a, r));
        d.wait(a.step_us);
        const T oe = r.pulse == Pulse::OE ? other(r.oe) : r.oe;
        const T ce = r.pulse == Pulse::CE ? other(r.ce) : r.ce;
        const T we = r.pulse == Pulse::WE ? other(r.we) : r.we;
        set_pin(d, a.vpp_on_oe, Pulse::OE, oe);
        d.wait(a.step_us);
        set_pin(d, a.vpp_on_oe, Pulse::CE, ce);
        d.wait(a.step_us);
        set_pin(d, a.vpp_on_oe, Pulse::WE, we);
        d.wait(a.step_us);

        /* 2. The row, or its pulse. */
        if (r.pulse != Pulse::NONE) {
            const T at = r.pulse == Pulse::CE ? r.ce : r.pulse == Pulse::OE ? r.oe : r.we;
            set_pin(d, a.vpp_on_oe, r.pulse, at);
        }
        /* A read cycle only in a row where the part drives D0..D7: a read in
         * another row (for example in a program pulse) is not a cycle of the
         * row. */
        const bool en = chip->outputs_enabled(d.p);
        const uint8_t got = drives_data(r.mode) ? d.read() : 0xFF;
        d.wait(a.pulse_us);
        if (r.mode == Mode::ERASE && a.erase_oe_low_us) {
            set_pin(d, a.vpp_on_oe, Pulse::OE, T::L);
            d.wait(a.erase_oe_low_us);
        }
        if (r.pulse != Pulse::NONE) {
            const T at = r.pulse == Pulse::CE ? r.ce : r.pulse == Pulse::OE ? r.oe : r.we;
            set_pin(d, a.vpp_on_oe, r.pulse, other(at));
            d.wait(a.step_us);
        }

        /* 3. Back to the idle levels. */
        set_pin(d, a.vpp_on_oe, Pulse::WE, a.idle.we);
        d.wait(a.step_us);
        set_pin(d, a.vpp_on_oe, Pulse::CE, a.idle.ce);
        d.wait(a.step_us);
        set_pin(d, a.vpp_on_oe, Pulse::OE, a.idle.oe);
        d.wait(a.step_us);
        d.lines(lines_of(a, a.idle));
        if (r.a9 == T::VPP || r.a9 == T::VPE) {
            d.a9(LOGIC_LOW);
        }
        if (!a.vpp_on_oe && r.vpp != a.idle.vpp) {
            d.vpp(level_of(a.idle.vpp));
        }
        d.wait(a.step_us);
        d.release();
        if (r.vcc == T::L) {
            d.vcc(LOGIC_HIGH);
            d.wait(a.vcc_off_us);
        }
        chip->finish(d.t);

        if (r.mode == Mode::NOT_ALLOWED) {
            TEST_ASSERT_FALSE_MESSAGE(chip->violations.empty(),
                                      (where + ": the datasheet forbids the row, and the model records no rule").c_str());
            continue;
        }
        TEST_ASSERT_TRUE_MESSAGE(chip->violations.empty(), (where + ": " + chip->keys_text()).c_str());
        if (r.mode != Mode::WRITE_INHIBIT) {
            TEST_ASSERT_EQUAL_MESSAGE(drives_data(r.mode), en, (where + ": the part drives D0..D7").c_str());
        }
        if (r.mode == Mode::READ || r.mode == Mode::VERIFY) {
            TEST_ASSERT_EQUAL_HEX8_MESSAGE(seeded, got, (where + ": the read returns the cell").c_str());
        } else if (r.mode == Mode::ID) {
            TEST_ASSERT_TRUE_MESSAGE((bool)a.id, (where + ": the adapter has no ID codes").c_str());
            TEST_ASSERT_EQUAL_HEX8_MESSAGE(a.id(addr), got, (where + ": the ID code").c_str());
        }
        TEST_ASSERT_EQUAL_MESSAGE(acts(r.mode), a.did(*chip),
                                  (where + (acts(r.mode) ? ": the write, program or erase did not reach the part"
                                                         : ": the row is not a write, and the part changed"))
                                      .c_str());
        if (!acts(r.mode)) {
            TEST_ASSERT_EQUAL_HEX8_MESSAGE(seeded, a.cell(*chip, addr), (where + ": the cell changed").c_str());
        } else if (r.mode == Mode::ERASE) {
            TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, a.cell(*chip, addr), (where + ": the erase leaves FFh").c_str());
        }
    }
}

}  // namespace ds
