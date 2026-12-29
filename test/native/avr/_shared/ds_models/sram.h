/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * A static RAM, a battery-backed NV SRAM, a TIMEKEEPER SRAM or a parallel
 * F-RAM (protocols 0x0E, 0x27, 0x28, 0x29), from:
 *
 *   HM6264A.pdf  Hitachi HM6264A
 *     p. 2  pins: CS2 is pin 26 (active high)
 *     p. 3  Truth Table: WE L, CS1 L, CS2 H is a write with OE H (write
 *           cycle 1) and with OE L (write cycle 2); WE H, CS1 L, CS2 H, OE L
 *           is a read; CS1 H or CS2 L: not selected
 *     p. 6  tAW (address valid to the end of write), tWR (from the end of
 *           write to the next address change)
 *     p. 8  note 1: a write is the overlap of a low CS1, a high CS2 and a
 *           low WE; notes 3 and 4: tAS and tWR
 *   FM16W08.pdf  Cypress FM16W08, 001-86210 Rev. *F
 *     p. 3  CE: the address is latched at the fall; later address changes
 *           are ignored until the next fall. WE: writes to the latched
 *           address
 *     p. 4  "Memory Operation": CE- and WE-controlled writes, both with the
 *           address latched at the fall of CE; a write ends at the first
 *           rise of WE or CE; with WE low before CE falls the part does not
 *           drive the bus, whatever OE is
 *     p. 5  every access needs its own fall of CE (Figure 2)
 *     p. 13 Functional Truth Table, note 10: OE controls only the outputs
 *
 * The parts of Memory_Datasheets folders 01-03 and 38-40 (the pages are in
 * the specs and the feature matrix of sram_parts.h) add these functions:
 *
 *   VCC        on (LOGIC_HIGH) or off (LOGIC_LOW). On, it has the datasheet
 *              value of the part (ds_socket.h, Level). Off, it is 0 V: below
 *              VDR, VPFD and each other threshold of the part.
 *   Retention  a volatile SRAM keeps its data down to VDR. With VCC off the
 *              data is not defined: the model inverts every bit, so that a
 *              test sees the loss.
 *   Power fail an NV SRAM (DS12xx, BQ401x, M48T, M48Z) is write-protected
 *              and deselected when VCC is below VPFD (VTP): "all outputs
 *              become high impedance, and all inputs are treated as don't
 *              care". The model protects while VCC is off, after the delay
 *              wpt_us (BQ401x tWPT max, M48Z tWP max, M48T08 tPFX max).
 *              After VCC comes on, the part stays deselected for trec_us
 *              (tREC, tCER, tER). The battery keeps the data. /CE low in
 *              that time breaks "tREC" (FIRMWARE).
 *   Clock      the M48T TIMEKEEPER registers at the top of the address
 *              space: 8 bytes (control, seconds .. year), 16 on the M48T59
 *              and the M48T129Y (plus flags, alarm, interrupts, watchdog).
 *              The registers are memory cells; while the oscillator runs
 *              (ST = 0) and W and R are 0, the part copies the counters into
 *              them once per second. W = 1 halts the copy; W back to 0 loads
 *              the counters from the registers. R = 1 halts the copy. FT = 1
 *              makes DQ0 of the seconds register toggle at 512 Hz (or the
 *              IRQ/FT pin of the M48T59 and the M48T129Y). A write of 1 to a
 *              bit that the register map marks "0 = Must be set to '0'"
 *              breaks "clock_reserved_bit".
 *   M48T59     the watchdog (a write of a nonzero value arms it), the alarm
 *              (with the repeat modes; the M48T129Y adds RPT5 and the
 *              month), the flags (a read clears AF and the IRQ/FT output)
 *              and the open-drain /IRQ/FT and /RST pins. The M48T129Y has
 *              the same functions.
 *   /RST       M48T59, M48T129Y and M48Z129Y: low for tREC after the
 *              power-up.
 *   Open drain an output of the part (M48T59 and M48T129Y /IRQ/FT and
 *              /RST, M48Z129Y /RST and BL, M48T08 /INT) that pulls low
 *              while the shield drives its bus line high breaks
 *              "open_drain_driven": the pin needs a pull-up resistor.
 *   M48T02 BOK a low battery at power-up blocks the first write.
 *   F-RAM      /CE low longer than tCA max breaks "ce_low_max". FM1608 and
 *              FM1808: VDD below 4.0 V must go to 0 V for 1 us before it
 *              comes back. VCC off is 0 V, so VCC off for less than 1 us
 *              breaks "power_cycle" (FIRMWARE: the firmware sets the time).
 *   FM1208     D/NV (pin 22), latched at the fall of /CE, selects the
 *              nonvolatile (low) or the dynamic (high) store of a row. The
 *              first access to a row in the other mode converts the row.
 *              A row in the dynamic store must be accessed every 1 ms
 *              ("dynamic_refresh"); else its data is lost. A write with /OE
 *              low is "Not Allowed" ("oe_low_in_write"). No operation below
 *              2.5 V (VCC off). At power down, the dynamic data that was not
 *              converted is lost.
 *
 * The write and read pulse times are in nanoseconds. The virtual clock does
 * not measure code time, so they are not checked. The virtual clock is
 * always earlier than the AVR clock, so "ce_low_max" fires only when the
 * real /CE low time is longer too.
 *
 * Faults: a stuck bit (a bit of one byte that always reads 0 or 1), an
 * address line that is open, so two addresses select one cell, and a low
 * battery (battery_low: the TIMEKEEPER BL flag, the M48Z129Y BL pin).
 *
 * The feature matrix is in sram_parts.h.
 */

#pragma once

#include <vector>

#include "../ds_socket.h"
#include "pinout.h"
#include "truth_table.h"

namespace ds {

/* The TIMEKEEPER registers of an M48T part. */
struct ClockSpec {
    uint8_t regs;          /* 0: no clock; 8: the time registers; 16: M48T59, M48T129Y */
    uint8_t reserved[8];   /* "0 = Must be set to '0'", control .. year */
    enum Ft { FT_NONE, FT_DQ0, FT_PIN, FT_NO_FUNCTION } ft;
    bool power_up_clears_wr;
    bool power_up_clears_ft;
    bool bok;              /* M48T02, M48T35AY, M48Z35AY: a low battery blocks the first write */
    bool alarm_month;      /* M48T129Y: RPT5 (D6 of the alarm date) and the alarm month */
    bool century;          /* M48T35AY: CEB (D5) and CB (D4) of the day register */
};

struct SramSpec {
    const char* part;
    const char* cite_write;
    uint32_t size;
    /* The bus line of CS2 (HM6264A pin 26), or -1: the part has no CS2. The
     * line depends on the socket pin, so the spec has -1 and the user sets
     * it (socket_lines() below, or a self-test bench). */
    int cs2_line;
    /* FM16W08: the address is latched at the fall of /CE (p.3, p.4). */
    bool latch_address;
    /* The truth table of the datasheet (truth_table.h). */
    TruthTable truth;
    /* The DIP pinout of the datasheet (pinout.h). */
    Pinout pinout;

    /* The functions below are zero (or -1) when the part does not have
     * them. */
    bool retention;         /* volatile: the data is kept down to VDR (lost with VCC off) */
    const char* cite_vdr;
    bool power_fail;        /* NV SRAM: deselected below VPFD (VCC off) */
    uint32_t wpt_us;        /* from VPFD to the write protection */
    uint32_t trec_us;       /* deselected after VCC is back above VPFD */
    const char* cite_pf;
    bool inhibit;           /* FM1208: no operation below 2.5 V (VCC off) */
    uint32_t ce_low_max_us; /* F-RAM: tCA max */
    const char* cite_ce_low;
    uint32_t power_off_us;   /* FM1608/FM1808: tPOFF, VDD at 0 V (0: no such rule) */
    const char* cite_power_cycle;
    bool oe_low_write_not_allowed; /* FM1208: "Not Allowed" */
    const char* cite_oe_write;
    int dnv_line;           /* FM1208: the bus line of D/NV (pin 22), or -1 */
    uint32_t refresh_us;    /* FM1208: each dynamic row every 1 ms */
    const char* cite_dnv;
    ClockSpec clock;
    const char* cite_clock;
    int irq_line;           /* /IRQ/FT (M48T59 pin 26, M48T129Y pin 30), or -1 */
    int rst_line;           /* /RST (M48T59, M48T129Y, M48Z129Y pin 1), or -1 */
    bool rst_out;           /* /RST is low for tREC after the power-up */
    int int_line;           /* M48T08 /INT (pin 1), or -1 */
    int bl_line;            /* M48Z129Y BL (pin 30), or -1 */
    const char* cite_od;
    uint32_t rst_pulse_us;  /* M48T59, M48T129Y: the watchdog reset pulse */
};

/* A spec with every optional function off. */
inline SramSpec sram_spec() {
    SramSpec e{};
    e.cs2_line = -1;
    e.dnv_line = -1;
    e.irq_line = -1;
    e.rst_line = -1;
    e.int_line = -1;
    e.bl_line = -1;
    return e;
}

/* The bus line of the DIP pin with the token, as the shield socket gives it
 * (pinout.h kSocketLine), or -1. */
inline int socket_line(const Pinout& p, const char* token) {
    const uint8_t line = line_of(p, token);
    return line == kNoLine ? -1 : (int)line;
}

/* The spec with the bus line of each pin that the model reads from the bus:
 * CS2 (CS2, E2), D/NV (FM1208), IRQ/FT and RST (M48T59, M48T129Y), BL
 * (M48Z129Y), INT (M48T08). The
 * lines are those of the DIP pins of the pinout in the shield socket. A spec
 * with no DIP pinout keeps -1. */
inline SramSpec socket_lines(SramSpec e) {
    e.cs2_line = socket_line(e.pinout, "CS2");
    e.dnv_line = socket_line(e.pinout, "DNV");
    e.irq_line = socket_line(e.pinout, "IRQ");
    e.rst_line = socket_line(e.pinout, "RST");
    e.int_line = socket_line(e.pinout, "INT");
    e.bl_line = socket_line(e.pinout, "BL");
    return e;
}

class Sram : public Chip {
public:
    explicit Sram(const SramSpec& spec)
        : s(spec), cells(spec.size, 0x00), dyn(spec.dnv_line >= 0 ? spec.size : 0, 0x00),
          row_dynamic(spec.dnv_line >= 0 ? spec.size / 8 : 0, false),
          row_time(spec.dnv_line >= 0 ? spec.size / 8 : 0, 0) {
        if (s.clock.regs) {
            cells[tb() + 1] = 0x80; /* shipped with the STOP bit set */
        }
    }

    std::vector<uint8_t> cells;
    const std::vector<uint8_t>* memory() const override { return &cells; }
    uint32_t stuck_address = 0xFFFFFFFF;
    uint8_t stuck_mask = 0;     /* the bits that are stuck */
    uint8_t stuck_value = 0;    /* their value */
    uint32_t open_address_bit = 0; /* fault: this address bit is not decoded */
    bool battery_low = false;   /* fault: the battery is low */
    uint32_t writes = 0;
    /* A volatile part: a copy of the cells when VCC last went off, before
     * the data was lost. */
    std::vector<uint8_t> at_vcc_off;

    /* The data that the part held: the copy at VCC off when VCC went off
     * since the last power-up, else the cells. A write test checks this. */
    const std::vector<uint8_t>& held() const { return retention_lost ? at_vcc_off : cells; }

    /* FM1208: the dynamic store and the mode of each row (8 bytes). */
    std::vector<uint8_t> dyn;
    std::vector<bool> row_dynamic;

    /* M48T: the counters (BCD), index 1 seconds .. 7 year as the
     * registers. */
    uint8_t counter[8] = {0, 0, 0, 0, 1, 1, 1, 0};
    /* M48T35AY: the century bit CB (0x10 of the day register). */
    uint8_t century_bit = 0;
    /* M48T59 1FF0h, M48T129Y 1FFF0h: the flags are the last 16-byte block's
     * first cell, so held() gives what a read gives. */
    uint8_t& flags() { return cells[s.size - 16]; }

    uint8_t at(uint32_t address) const {
        uint32_t a = cell(address);
        uint8_t v = cells[a];
        if (a == stuck_address) {
            v = (uint8_t)((v & ~stuck_mask) | (stuck_value & stuck_mask));
        }
        return v;
    }

    /* The base of the 8 time registers (control first). */
    uint32_t tb() const { return s.size - 8; }
    bool oscillator_running() const { return s.clock.regs && !(cells[tb() + 1] & 0x80); }

    /* /IRQ/FT, /RST, /INT and BL: true while the pin pulls low. */
    bool irq_low(uint64_t t) const {
        if (s.clock.regs != 16) {
            return false;
        }
        if (irq_watchdog || irq_alarm) {
            return true;
        }
        const uint32_t b = s.size - 16;
        const uint8_t wd = cells[b + 7];
        const bool ft = (cells[tb() + 4] & 0x40) && oscillator_running() && !(cells[b + 6] & 0x80) &&
                        ((wd & 0x80) || wd == 0);
        return ft && ((t * 1024 / 1000000) & 1); /* p.12: 512 Hz */
    }
    bool rst_low(uint64_t t) const { return s.rst_out && t < rst_until; }
    bool int_low() const { return s.int_line >= 0 && failing; }
    /* M48Z129Y p.1: the BL pin gives a warning of the battery end-of-life.
     * The datasheet gives no check interval, so BL follows the battery. */
    bool bl_low() const { return s.bl_line >= 0 && battery_low; }

    /* HM6264A p.3: a read is WE H, CS1 L, CS2 H, OE L. FM16W08 p.4: with WE
     * low at the fall of CE the cycle is a write, and the part does not
     * drive the bus. */
    bool outputs_enabled(const Pins& p) const override {
        if (!selected(p) || blocked || p.we_low || !p.oe_low) {
            return false;
        }
        return !(s.latch_address && ce_write);
    }

    void pins(const Pins& p, uint64_t t) override {
        power(p.vcc != LOGIC_LOW, t);
        advance(t);
        open_drain(p, t);

        const bool sel = selected(p);
        /* NV SRAM: "CE at VIH after power-up" for tREC (DS12xx, BQ401x tCER,
         * M48T tREC). The part ignores the access. */
        if (sel && s.trec_us && t < recover_until) {
            rule(t, FIRMWARE, "tREC", "%s: /CE low %llu us before the end of tREC (%u us) after VCC rose above VPFD [%s]",
                 s.part, ull(recover_until - t), s.trec_us, s.cite_pf);
        }
        const bool ce_fall = p.ce_low && !was_ce_low;
        if (ce_fall) {
            ce_fall_t = t;
            ce_long = false;
        }
        /* The check also runs at the rise of /CE (was_ce_low). */
        if (s.ce_low_max_us && (p.ce_low || was_ce_low) && !ce_long && t - ce_fall_t > s.ce_low_max_us) {
            ce_long = true;
            rule(t, FIRMWARE, "ce_low_max", "%s: /CE low for %llu us; the maximum is %u us [%s]", s.part,
                 ull(t - ce_fall_t), s.ce_low_max_us, s.cite_ce_low);
        }

        if (s.latch_address && ce_fall) {
            latched = p.address; /* FM16W08 p.3, p.4 */
            ce_write = p.we_low;
            if (s.dnv_line >= 0 && sel && !blocked) {
                /* FM1208 p.7: D/NV is captured at the falling edge of CE. */
                access_row(latched, ((p.lines >> s.dnv_line) & 1) != 0, t);
            }
        }
        was_ce_low = p.ce_low;

        if (s.oe_low_write_not_allowed && sel && !blocked && p.we_low && p.oe_low) {
            rule(t, FIRMWARE, "oe_low_in_write", "%s: /CE, /WE and /OE low together are \"Not Allowed\" [%s]",
                 s.part, s.cite_oe_write);
        }

        /* HM6264A p.8 note 1: the overlap of a low CS1, a high CS2 and a low
         * WE, whatever OE is (p.3). FM16W08 p.13: CE low and WE low. */
        const bool w = sel && !blocked && p.we_low;
        if (w && !writing) {
            writing = true;
            write_address = s.latch_address ? latched : p.address;
        } else if (w && !s.latch_address && p.address != write_address) {
            rule(t, FIRMWARE, "address_change_in_write",
                 "%s: the address changes from 0x%04X to 0x%04X during the write; it must be valid from tAS before "
                 "the start to tWR after the end of the write [%s]",
                 s.part, (unsigned)write_address, (unsigned)p.address, s.cite_write);
        }
        if (w) {
            write_data = p.data_driven ? p.data : 0xFF;
        }
        if (!w && writing) {
            /* The data is latched at the end of the write (HM6264A p.7-8
             * tDW, tDH; FM16W08 p.4). A write that the protection cut is
             * lost. */
            writing = false;
            if (!blocked) {
                store(write_address, write_data, t);
            }
        }
    }

    uint8_t read(uint32_t address, uint64_t t_us) override {
        advance(t_us);
        /* FM16W08 p.4: "changing address values will have no effect on the
         * memory operation after the address is latched". */
        const uint32_t a = cell(s.latch_address ? latched : address);
        if (s.dnv_line >= 0 && latched_dynamic) {
            return dyn[a];
        }
        if (s.clock.regs) {
            if (s.clock.regs == 16 && a == s.size - 16) {
                /* p.12: a read of the flags clears AF and IRQ/FT. */
                const uint8_t v = flags();
                flags() &= (uint8_t)~0xC0;
                irq_alarm = false;
                irq_watchdog = false;
                return v;
            }
            if (s.clock.ft == ClockSpec::FT_DQ0 && a == tb() + 1 && (cells[tb() + 4] & 0x40) && oscillator_running()) {
                /* M48T02 p.13: DQ0 toggles at 512 Hz. */
                return (uint8_t)((at(a) & 0xFE) | ((t_us * 1024 / 1000000) & 1));
            }
        }
        return at(a);
    }

private:
    const SramSpec& s;
    bool was_ce_low = false;
    bool ce_write = false;
    uint32_t latched = 0;
    bool latched_dynamic = false;
    bool writing = false;
    uint32_t write_address = 0;
    uint8_t write_data = 0xFF;
    uint64_t ce_fall_t = 0;
    bool ce_long = false;

    /* Power. */
    bool blocked = false;       /* deselected: protection or no operation */
    bool failing = false;       /* VCC is below VPFD max */
    uint64_t fail_t = 0;
    uint64_t recover_until = 0;
    bool retention_lost = false;
    uint64_t off_since = 0; /* the time VCC went off, +1 (0: VCC is on) */
    bool was_on = false;    /* VCC was on before: a part in a new socket is at 0 V */
    bool bok_block = false;

    /* FM1208 */
    std::vector<uint64_t> row_time;

    /* M48T */
    uint64_t next_tick = 0;
    uint64_t wd_deadline = 0;
    uint64_t rst_until = 0;
    bool irq_alarm = false;
    bool irq_watchdog = false;

    static unsigned long long ull(uint64_t v) { return (unsigned long long)v; }

    bool selected(const Pins& p) const {
        return p.ce_low && (s.cs2_line < 0 || ((p.lines >> s.cs2_line) & 1));
    }

    uint32_t cell(uint32_t address) const {
        return (address % cells.size()) & ~open_address_bit;
    }

    /* ------------------------------------------------------------ power */

    void power(bool on, uint64_t t) {
        if (s.retention) {
            if (!on && !retention_lost) {
                retention_lost = true; /* below VDR the data is not defined */
                at_vcc_off = cells;
                for (uint8_t& c : cells) {
                    c = (uint8_t)~c;
                }
            } else if (on) {
                retention_lost = false;
            }
        }
        if (s.power_off_us) {
            power_cycle(on, t);
        }
        bool off = false;
        if (s.inhibit && !on) {
            off = true;
            if (s.dnv_line >= 0) {
                /* FM1208 p.4: dynamic data that is not converted before the
                 * power loss is lost; the cells keep their nonvolatile data. */
                for (size_t r = 0; r < row_dynamic.size(); r++) {
                    row_dynamic[r] = false;
                }
            }
        }
        if (s.power_fail) {
            if (!on) {
                if (!failing) {
                    failing = true;
                    fail_t = t;
                }
                off = off || t >= fail_t + s.wpt_us;
            } else if (failing) {
                failing = false;
                recover_until = t + s.trec_us;
                power_up(t);
            }
            off = off || t < recover_until;
        }
        blocked = off;
    }

    /* FM1608 p.8 note 1: below 4.0 V, VDD must go to 0 V (+0.1 V) for
     * tPOFF before it comes back. VCC off is 0 V. The first power-up is not
     * a power cycle: before it, the part was at 0 V for longer than tPOFF. */
    void power_cycle(bool on, uint64_t t) {
        if (!on) {
            if (!off_since) {
                off_since = t + 1; /* +1: a time of 0 is "not set" */
            }
        } else {
            const bool cycle = was_on && off_since != 0;
            const uint64_t off_us = cycle ? t + 1 - off_since : 0;
            off_since = 0;
            was_on = true;
            if (cycle && off_us < s.power_off_us) {
                rule(t, FIRMWARE, "power_cycle", "%s: VDD off for %llu us; it must stay at 0 V for %u us [%s]",
                     s.part, ull(off_us), s.power_off_us, s.cite_power_cycle);
            }
        }
    }

    /* The power-up of an M48T part: the register defaults and the battery
     * check. */
    void power_up(uint64_t t) {
        if (s.rst_out) {
            rst_until = t + s.trec_us; /* M48T59 p.10, M48Z129Y p.12: /RST is low for tREC */
        }
        bok_block = s.clock.bok && battery_low;
        if (!s.clock.regs) {
            return;
        }
        if (s.clock.power_up_clears_wr) {
            cells[tb()] &= 0x3F;
        }
        if (s.clock.power_up_clears_ft) {
            cells[tb() + 4] &= (uint8_t)~0x40;
        }
        if (s.clock.regs == 16) {
            /* M48T59 p.13: WDS, BMB, RB, AFE, ABE go to 0; the watchdog is
             * off. */
            const uint32_t b = s.size - 16;
            cells[b + 7] = 0;
            cells[b + 6] &= (uint8_t)~0xA0;
            wd_deadline = 0;
            if (battery_low) {
                flags() |= 0x10; /* BL */
            }
        }
    }

    /* ----------------------------------------------------------- stores */

    void store(uint32_t address, uint8_t v, uint64_t t) {
        if (bok_block) {
            bok_block = false; /* M48T02 p.10: the first write is blocked */
            return;
        }
        writes++;
        const uint32_t a = cell(address);
        if (s.dnv_line >= 0 && latched_dynamic) {
            dyn[a] = v;
            return;
        }
        if (s.clock.regs && a >= s.size - s.clock.regs) {
            clock_write(a, v, t);
            return;
        }
        cells[a] = v;
    }

    /* FM1208: an access to the row of address a in the mode of D/NV. */
    void access_row(uint32_t address, bool dynamic, uint64_t t) {
        const uint32_t a = cell(address);
        const uint32_t r = a / 8;
        latched_dynamic = dynamic;
        if (dynamic && !row_dynamic[r]) {
            /* p.7: the first access in the dynamic mode converts the row. */
            for (uint32_t i = 0; i < 8; i++) {
                dyn[r * 8 + i] = cells[r * 8 + i];
            }
            row_dynamic[r] = true;
        } else if (!dynamic && row_dynamic[r]) {
            /* p.7: the nonvolatile store cycle of the row. */
            for (uint32_t i = 0; i < 8; i++) {
                cells[r * 8 + i] = dyn[r * 8 + i];
            }
            row_dynamic[r] = false;
        }
        row_time[r] = t;
    }

    /* FM1208 p.8: "Refresh operations must be performed at all row
     * addresses every 1msec". A row that misses it loses its data. */
    void refresh(uint64_t t) {
        for (size_t r = 0; r < row_dynamic.size(); r++) {
            if (row_dynamic[r] && t - row_time[r] > s.refresh_us) {
                rule(t, FIRMWARE, "dynamic_refresh", "%s: row %u in the dynamic mode was not accessed for %llu us; "
                     "each row needs a refresh every %u us [%s]", s.part, (unsigned)r, ull(t - row_time[r]),
                     s.refresh_us, s.cite_dnv);
                for (uint32_t i = 0; i < 8; i++) {
                    dyn[r * 8 + i] = (uint8_t)~dyn[r * 8 + i];
                }
                row_time[r] = t;
            }
        }
    }

    /* ------------------------------------------------------------ clock */

    void clock_write(uint32_t a, uint8_t v, uint64_t t) {
        const uint32_t base = s.size - s.clock.regs;
        if (a >= tb()) {
            const uint32_t k = a - tb();
            if (v & s.clock.reserved[k]) {
                rule(t, FIRMWARE, "clock_reserved_bit",
                     "%s: 0x%02X written to the clock register 0x%05X; the bits 0x%02X must be set to 0 [%s]",
                     s.part, v, (unsigned)a, (unsigned)(v & s.clock.reserved[k]), s.cite_clock);
            }
            const bool w_was = cells[tb()] & 0x80;
            const bool st_was = cells[tb() + 1] & 0x80;
            cells[a] = v;
            if (k == 0 && w_was && !(v & 0x80)) {
                /* W to 0: the registers load the counters; the next update
                 * is one second later. */
                counter[1] = cells[tb() + 1] & 0x7F;
                counter[2] = cells[tb() + 2] & 0x7F;
                counter[3] = cells[tb() + 3] & 0x3F;
                counter[4] = cells[tb() + 4] & 0x07;
                counter[5] = cells[tb() + 5] & 0x3F;
                counter[6] = cells[tb() + 6] & 0x1F;
                counter[7] = cells[tb() + 7];
                century_bit = s.clock.century ? (uint8_t)(cells[tb() + 4] & 0x10) : 0;
                next_tick = oscillator_running() ? t + 1000000 : 0;
            }
            if (k == 1 && st_was && !(v & 0x80)) {
                next_tick = t + 1000000; /* the oscillator starts within one second */
            }
            if (k == 1 && (v & 0x80)) {
                next_tick = 0;
            }
            return;
        }
        /* M48T59 1FF0h-1FF7h */
        const uint32_t k = a - base;
        if (k == 0) {
            return; /* the flags: no writable bit is documented */
        }
        cells[a] = v;
        if (k == 7) {
            /* p.13: a nonzero value arms the watchdog; a re-write restarts
             * it; 00000000 disables it. */
            static const uint32_t kRes[4] = {62500, 250000, 1000000, 4000000};
            const uint32_t mult = (v >> 2) & 0x1F;
            wd_deadline = (v && mult) ? t + (uint64_t)mult * kRes[v & 3] : 0;
        }
    }

    /* The once-per-second update and the watchdog, up to time t. */
    void advance(uint64_t t) {
        if (s.dnv_line >= 0) {
            refresh(t);
        }
        if (!s.clock.regs) {
            return;
        }
        if (s.clock.regs == 16 && wd_deadline && t >= wd_deadline) {
            const uint32_t b = s.size - 16;
            flags() |= 0x80; /* WDF */
            if (cells[b + 7] & 0x80) {
                rst_until = wd_deadline + s.rst_pulse_us;
                cells[b + 7] = 0;
                cells[tb() + 4] &= (uint8_t)~0x40;
            } else {
                irq_watchdog = true;
            }
            wd_deadline = 0;
        }
        while (next_tick && t >= next_tick && oscillator_running()) {
            tick();
            next_tick += 1000000;
        }
    }

    static bool bcd_step(uint8_t& v, uint8_t max, uint8_t min) {
        if (v >= max) {
            v = min;
            return true;
        }
        v = (uint8_t)((v & 0x0F) >= 9 ? ((v & 0xF0) + 0x10) : v + 1);
        return false;
    }

    static uint8_t month_days(uint8_t month, uint8_t year) {
        static const uint8_t kDays[13] = {0, 0x31, 0x28, 0x31, 0x30, 0x31, 0x30, 0x31, 0x31, 0x30, 0x31, 0x30, 0x31};
        const int m = (month >> 4) * 10 + (month & 0x0F);
        const int y = (year >> 4) * 10 + (year & 0x0F);
        if (m == 2 && y % 4 == 0) {
            return 0x29;
        }
        return (m >= 1 && m <= 12) ? kDays[m] : 0x31;
    }

    void tick() {
        if (bcd_step(counter[1], 0x59, 0x00) && bcd_step(counter[2], 0x59, 0x00) &&
            bcd_step(counter[3], 0x23, 0x00)) {
            bcd_step(counter[4], 0x07, 0x01);
            if (bcd_step(counter[5], month_days(counter[6], counter[7]), 0x01) &&
                bcd_step(counter[6], 0x12, 0x01)) {
                /* M48T35AY p.15 Table 11: with CEB = 1, CB toggles at the
                 * turn of the century. */
                if (bcd_step(counter[7], 0x99, 0x00) && s.clock.century && (cells[tb() + 4] & 0x20)) {
                    century_bit ^= 0x10;
                }
            }
        }
        if (!(cells[tb()] & 0xC0)) {
            const uint8_t ft = s.clock.ft == ClockSpec::FT_NONE ? 0 : (uint8_t)(cells[tb() + 4] & 0x40);
            cells[tb() + 1] = (uint8_t)((cells[tb() + 1] & 0x80) | counter[1]);
            cells[tb() + 2] = counter[2];
            cells[tb() + 3] = counter[3];
            /* CEB is a register bit: a write sets it without W. */
            const uint8_t cen = s.clock.century ? (uint8_t)((cells[tb() + 4] & 0x20) | century_bit) : 0;
            cells[tb() + 4] = (uint8_t)(ft | cen | counter[4]);
            cells[tb() + 5] = counter[5];
            cells[tb() + 6] = counter[6];
            cells[tb() + 7] = counter[7];
        }
        if (s.clock.regs == 16) {
            alarm();
        }
    }

    /* M48T59 p.12 Table 12: the repeat modes. A code that is not in the
     * table is once per second. 0000: the date, hours, minutes and seconds
     * match (p.12: "a prescribed time on a specific day of the month"). */
    void alarm() {
        const uint32_t b = s.size - 16;
        const unsigned rpt = ((cells[b + 5] >> 7) << 3) | ((cells[b + 4] >> 7) << 2) | ((cells[b + 3] >> 7) << 1) |
                             (cells[b + 2] >> 7);
        const bool sec = (cells[b + 2] & 0x7F) == counter[1];
        const bool min = (cells[b + 3] & 0x7F) == counter[2];
        const bool hour = (cells[b + 4] & 0x3F) == counter[3];
        const bool date = (cells[b + 5] & 0x3F) == counter[5];
        bool match;
        if (s.clock.alarm_month) {
            /* M48T129Y p.13 Table 5, p.16 Table 6: RPT5 is D6 of the alarm
             * date, the alarm month is D4-D0 of 1FFF6h. */
            const unsigned rpt5 = ((cells[b + 5] >> 6) & 1) << 4 | rpt;
            const bool month = (cells[b + 6] & 0x1F) == counter[6];
            switch (rpt5) {
                case 0x1E: match = sec; break;
                case 0x1C: match = sec && min; break;
                case 0x18: match = sec && min && hour; break;
                case 0x10: match = sec && min && hour && date; break;
                case 0x00: match = sec && min && hour && date && month; break;
                default: match = true; break;
            }
        } else {
            switch (rpt) {
                case 0xE: match = sec; break;
                case 0xC: match = sec && min; break;
                case 0x8: match = sec && min && hour; break;
                case 0x0: match = sec && min && hour && date; break;
                default: match = true; break;
            }
        }
        if (match) {
            flags() |= 0x40; /* AF */
            if (cells[b + 6] & 0x80) {
                irq_alarm = true; /* AFE */
            }
        }
    }

    /* An open-drain output that pulls low while the shield drives its line
     * high. */
    void open_drain(const Pins& p, uint64_t t) {
        struct Od {
            int line;
            bool low;
            const char* name;
        };
        const Od ods[4] = {{s.irq_line, irq_low(t), "/IRQ/FT"}, {s.rst_line, rst_low(t), "/RST"},
                           {s.int_line, int_low(), "/INT"}, {s.bl_line, bl_low(), "BL"}};
        for (const Od& o : ods) {
            if (o.line >= 0 && o.low && ((p.lines >> o.line) & 1)) {
                rule(t, FIRMWARE, "open_drain_driven",
                     "%s: the open-drain %s output pulls low while the shield drives bus line %d high; the pin "
                     "needs a pull-up resistor [%s]",
                     s.part, o.name, o.line, s.cite_od);
            }
        }
    }
};

}  // namespace ds
