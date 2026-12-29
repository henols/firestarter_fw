/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The truth-table self-test of the EPROM parts (eprom27.cpp, eprom27c.cpp,
 * eprom27e.cpp, eprom24.cpp): each row of EpromSpec::truth through a new
 * Eprom27 model (truth_table.h, check_truth_table).
 */

#pragma once

#include <unity.h>

#include <algorithm>
#include <map>
#include <set>
#include <string>

#include "../_shared/ds_models/eprom27_parts.h"
#include "../_shared/ds_models/truth_table.h"

namespace ds {
namespace t27 {

/* One row of the table is one operation, not a programming algorithm. The
 * rules at the end of an algorithm (final_check, margin_reset, overprogram,
 * erase_verify, erase_final) are not rules of a row. Their self-tests are the
 * algorithm tests of each part. */
class RowEprom : public Eprom27 {
public:
    explicit RowEprom(const EpromSpec& spec) : Eprom27(spec) {}
    void finish(uint64_t t_us) override { (void)t_us; }
};

/* The pulse widths of one part, from its datasheet. */
struct Widths {
    uint64_t program_us = 0;               /* the program pulse */
    uint64_t erase_us = 0;                 /* the erase pulse (ERASE rows) */
    std::map<std::string, uint64_t> named; /* the width of a row by its name (2764: the standard "Program" row) */
};

/* The adapter of one row of the part. */
inline TruthAdapter adapter(const EpromSpec& s, const TruthRow& r, const Widths& w) {
    TruthAdapter a;
    const EpromSpec* sp = &s;
    const bool preprogrammed = r.mode == Mode::ERASE && s.erase_preprogram;
    /* W27C020 p.2: the Erase Verify row (VPP at VPE) reads after an erase
     * pulse. The row runs in that state. */
    const bool after_erase = s.erase_verify_vpe && r.name == std::string("Erase Verify");
    a.make = [sp, preprogrammed, after_erase] {
        RowEprom* c = new RowEprom(*sp);
        /* M27C512 Figure 4, M27C801 Figure 8: SET MARGIN MODE comes before
         * the first program pulse. The rows run in that state. */
        c->margin = sp->margin_mode;
        /* MX26C1000A p.6 Figure 3: PROGRAM ALL 0 comes before the erase. */
        if (preprogrammed) {
            std::fill(c->mem.begin(), c->mem.end(), 0x00);
        }
        if (after_erase) {
            c->after_erase_pulse();
        }
        return std::unique_ptr<Chip>(c);
    };
    a.vpp_on_oe = s.vpp_on_oe;
    /* The 2716 kind (CE_HIGH): CE/PGM high with VPP at the program level is
     * the program pulse (2716.pdf p.2 Table 1), so CE/PGM is low at rest. */
    if (s.kind == CE_HIGH) {
        a.idle.ce = T::L;
    }
    /* Longer than every setup and hold time of the specs (2 us or less). */
    a.step_us = 10;
    a.pulse_us = 1;
    auto it = w.named.find(r.name);
    if (it != w.named.end()) {
        a.pulse_us = it->second;
    } else if (r.mode == Mode::ERASE) {
        a.pulse_us = w.erase_us;
    } else if (r.pulse != Pulse::NONE) {
        a.pulse_us = w.program_us;
    }
    /* The identifier rows need every address line other than A0 at VIL. */
    a.address = 0;
    /* PROGRAM: 00h programs every bit. ERASE: the data pins high (W27C512
     * p.2). WRITE: the page-select write selects page 3 on D2-D0 (27011 p.8
     * Table 2, AT27C011 p.2). */
    a.data = r.mode == Mode::ERASE ? 0xFF : (r.mode == Mode::WRITE ? 0x03 : 0x00);
    /* TMS2532: pin 18 is A11 and the /CE line of the shield. The row gives
     * no level for it, so the cell is at both A11 levels. */
    a.seed = [sp](Chip& c, uint32_t at, uint8_t v) {
        Eprom27& m = static_cast<Eprom27&>(c);
        m.mem[at % sp->size] = v;
        if (sp->a11_on_ce_line) {
            m.mem[(at & 0x7FFu) | 0x800u] = v;
        }
    };
    a.cell = [sp](Chip& c, uint32_t at) { return static_cast<Eprom27&>(c).mem[at % sp->size]; };
    /* A programmed byte (a counted pulse that changed the byte), a valid
     * erase, or a new page in the page register. */
    a.did = [](Chip& c) {
        Eprom27& m = static_cast<Eprom27&>(c);
        if (m.erases > 0 || m.page != 0) {
            return true;
        }
        for (const auto& kv : m.pulses) {
            if (kv.second > 0 && m.mem[kv.first] != 0xFF) {
                return true;
            }
        }
        return false;
    };
    if (s.has_vid) {
        const uint8_t man = s.manufacturer_id, dev = s.device_id;
        a.id = [man, dev](uint32_t at) { return (at & 1) ? dev : man; };
    }
    return a;
}

/* Drives each row of the part's truth table through the model. The pulse
 * width and the data differ from row to row, so each level combination of a
 * row (each X as L and as H) runs alone with the adapter of its row. A
 * combination that a row with fewer X also covers runs as that row, as in
 * check_truth_table(). skip: the rows that the checker cannot express. The
 * caller gives the reason. */
inline void check(const EpromSpec& s, const Widths& w, const std::set<std::string>& skip = {}) {
    using namespace truth_detail;
    const std::vector<TruthRow>& all = s.truth.rows;
    TEST_ASSERT_FALSE_MESSAGE(all.empty(), (std::string(s.part) + ": no truth table").c_str());
    size_t found = 0;
    for (const TruthRow& r : all) {
        if (skip.count(r.name)) {
            found++;
            continue;
        }
        const TruthAdapter a = adapter(s, r, w);
        std::vector<TruthRow> mine;
        expand(r, &mine);
        for (const TruthRow& x : mine) {
            bool other = false;
            for (const TruthRow& o : all) {
                other = other || (x_count(o) < x_count(r) && covers(o, x));
            }
            if (!other) {
                check_truth_table(TruthTable{s.truth.cite, {x}}, a);
            }
        }
    }
    TEST_ASSERT_EQUAL_MESSAGE(skip.size(), found, "a skipped row is not in the table");
}

}  // namespace t27
}  // namespace ds
