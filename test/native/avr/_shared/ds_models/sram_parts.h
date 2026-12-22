/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The SRAM, NV SRAM and F-RAM parts of the datasheet tests (protocols 0x0E,
 * 0x27, 0x28, 0x29), for the model of sram.h. Each spec cites its datasheet
 * page. A path below datasheets/ starts with Memory_Datasheets/.
 *
 * FEATURE MATRIX. A row is a function of the part, its pages, the rule keys of
 * the model, the self-tests (test_ds_models/sram.cpp) and the firmware tests
 * (test_ds_sram). "-" in the last column: not used by the firmware.
 *
 * HM6264A (HM6264A.pdf)
 *   Function                    Pages        Keys                     Self-tests                            Firmware tests
 *   Read                        p.3, p.5     -                        hm6264a_read                          test_hm6264a_ram_test_passes_on_a_good_part
 *   Read follows the address    p.1, p.5 tOH -                        hm6264a_read_follows_the_address      test_hm6264a_ram_test_passes_on_a_good_part
 *   Write, /CE-controlled       p.3, p.8     address_change_in_write  hm6264a_ce_controlled_write           test_hm6264a_ram_test_passes_on_a_good_part
 *   Write, /WE-controlled       p.3, p.7     address_change_in_write  hm6264a_we_controlled_write           test_hm6264a_ram_test_passes_on_a_good_part
 *   Data retention (VDR 2.0 V)  p.9          -                        hm6264a_retention                     -
 *   Write with /OE low          p.3, p.8     -                        hm6264a_write_with_oe_low             -
 *   CS2 low: not selected       p.2-3        -                        hm6264a_cs2_low_deselects             (the suite holds CS2 high)
 *   Absolute maximum            p.3          hv_abs                   -                                     -
 *
 * FM16W08 (FM16W08.pdf)
 *   Function                    Pages        Keys                     Self-tests                            Firmware tests
 *   Read, address latch         p.3-5        -                        fm16w08_read_latches_the_address      test_fm16w08_write_then_read
 *   Write, /CE-controlled       p.4, p.11    -                        fm16w08_ce_controlled_write           test_fm16w08_write_then_read
 *   Write, /WE-controlled       p.4, p.12    -                        fm16w08_we_controlled_write           -
 *   Absolute maximum            p.7          hv_abs                   -                                     -
 *
 * THE PARTS OF Memory_Datasheets FOLDERS 01-03 AND 38-40. <p> is each
 * part's self-test prefix (sram.cpp SRAM_PART_SELFTESTS) and its row in the
 * firmware part table (test_ds_sram kSramParts). The pages are in each spec.
 *   Function                    Keys                     Self-tests                              Firmware tests
 *   Read, write (/WE and /CE)   address_change_in_write  <p>_read_and_write, <p>_ce_write        <p>_write_read
 *   Every byte (March C-)       -                        -                                       <p>_ram_test
 *   VCC range, absolute maximum vcc_range vcc_abs        <p>_vcc_range                           (5 V parts: all tests)
 *   Data retention (VDR)        -                        <p>_retention                           -
 *   Power-fail protection       -                        <p>_power_fail                          -
 *   Recovery after power-up     -                        <p>_recovery                            -
 *   Clock registers (M48T)      clock_reserved_bit       <p>_clock_*                             <p>_write_read, <p>_ram_test
 *   F-RAM /CE low time          ce_low_max               <p>_ce_low_max                          <p>_write_read
 *   F-RAM power cycle           power_cycle              fm1608_power_cycle, fm1808_...          -
 *   FM1208 D/NV modes, refresh  dynamic_refresh          fm1208_dynamic_*                        fm1208_write_read
 *   FM1208 /OE low in a write   oe_low_in_write          fm1208_oe_low_in_write                  fm1208_write_read
 *   M48T59 watchdog, alarm, IRQ open_drain_driven        m48t59_watchdog, m48t59_alarm, ..._ft   m48t59_write_read
 *   M48T02 BOK, M48T59 BL       -                        m48t02_bok, m48t59_battery_low          -
 *   M48T08 /INT                 open_drain_driven        m48t08_int                              -
 * The specs with no database row (the 3.3 V parts: the host refuses them
 * without --force, and the M48T35, which the database does not name) have
 * self-tests only.
 *
 * Faults: sram_stuck_bit and sram_open_address_line (the RAM test suite).
 * Each key has a negative self-test (sram.cpp, sram_rule_*).
 *
 * Not in the datasheet, so not a rule:
 *   HM6264A: what an address change in a write does (the model writes the
 *   first address; the rule address_change_in_write comes from tAW and tWR).
 *   FM16W08: the maximum /CE low time (p.4 names it, with no value), and a
 *   second /WE pulse in one /CE low period (the model writes the latched
 *   address again).
 *   DS12xx: the time from VTP to the write protection (the model: none),
 *   and what a write in progress at VTP does. DS1220Y and DS1225Y give VTP
 *   typ 4.25 V only: the model protects below 4.25 V.
 *   M48T: whether W, R and the "0" bits read back (the model keeps what was
 *   written), the effect of a value that is not BCD (the model counts it as
 *   the next BCD value), and what the M48T128Y FT bit does (p.12 shows it,
 *   no page describes it: the model keeps the bit and gives it no effect).
 *   M48T59: how WDF is cleared (the model clears it with AF when the flags
 *   are read), which flag bits a write changes (the model ignores a write to
 *   1FF0h), and a watchdog value with BMB = 0 and RB not 0 (the model: off).
 *   The /RST pulse is 40 to 200 ms (p.13): the model takes 40 ms.
 *   FM1208: the dynamic store at power-up (the model: every row is in the
 *   nonvolatile store).
 *
 * Not modelled: the VCC slew rates (tF, tR, tFB, tRB, tPF): the socket
 * changes VCC in one step and keeps it at 5 V. The battery-backup alarm
 * (M48T59 ABE): the socket does not remove VCC. The 512 Hz calibration and
 * the calibration byte. The F-RAM endurance (10^8 to 10^10 cycles).
 *
 * Data sheet conflicts (the model takes the less strict value):
 *   M48T08, M48T35, M48T512Y: "write protection continues until VCC reaches
 *   VPFD (min) plus tREC (min)" and "normal RAM operation can resume tREC
 *   after VCC exceeds VPFD (max)". The model: tREC after VPFD max.
 *   M48T59 p.4: the clock is "the upper eight memory locations"; Table 11
 *   (p.9) has 16 registers. The model: 16.
 *   M48T59 p.12: alarm code 0000 is "a specific day of the month", and
 *   "codes not listed default to the once per second mode". The model: the
 *   date match.
 *   M48T02 p.13: "The FT Bit must be set using the same method used to set
 *   the clock" and "It is not necessary to set the WRITE Bit when setting
 *   or resetting the FT". The model: FT acts with or without W.
 *   FM1208 p.9: tREC is printed as a maximum; the text uses it as a
 *   minimum. Not used: the socket does not change VCC.
 */

#pragma once

#include "sram.h"

namespace ds {

inline const SramSpec& hm6264a() {
    static SramSpec s = [] {
        SramSpec e = sram_spec();
        e.part = "HM6264A";
        e.cite_write = "HM6264A.pdf p.6, p.8 notes 3-4";
        e.cite_abs = "HM6264A.pdf p.3";
        e.size = 0x2000;
        e.cs2_line = -1;              /* the suite sets the bus line of pin 26 */
        e.latch_address = false;      /* p.1: no clock or timing strobe */
        e.abs_max_mv = 7000;          /* p.3: terminal voltage */
        e.vdr_mv = 2000;              /* p.9: Low VCC Data Retention */
        e.cite_vdr = "HM6264A.pdf p.9";
        return e;
    }();
    return s;
}

inline const SramSpec& fm16w08() {
    static SramSpec s = [] {
        SramSpec e = sram_spec();
        e.part = "FM16W08";
        e.cite_write = "FM16W08.pdf p.4";
        e.cite_abs = "FM16W08.pdf p.7";
        e.size = 0x2000;
        e.cs2_line = -1;              /* p.3: pin 26 is NC */
        e.latch_address = true;       /* p.3, p.4 */
        e.abs_max_mv = 7000;          /* p.7: input voltage */
        return e;
    }();
    return s;
}

/* ---------------------------------------------------- volatile SRAM */

/* Memory_Datasheets/01/HM6116.pdf (Hitachi databook pp.64-68, a scan).
 * p.1: 2048 x 8, 24-pin DIP, pins as the 6116. p.2 Truth Table: CS H not
 * selected; CS L, OE L, WE H read; CS L, WE L write with OE H or L.
 * Absolute maximum: any pin -0.5 to +7.0 V. VCC 4.5-5.5 V. p.3, p.5: the
 * write cycle (tAS 20 ns, tWR) and "a write occurs during the overlap (tWP)
 * of a low CS and a low WE". p.5: data retention VDR 2.0 V (L version). */
inline const SramSpec& hm6116() {
    static SramSpec s = [] {
        SramSpec e = sram_spec();
        e.part = "HM6116";
        e.cite_write = "Memory_Datasheets/01/HM6116.pdf p.5";
        e.cite_abs = "Memory_Datasheets/01/HM6116.pdf p.2";
        e.size = 0x800;
        e.abs_max_mv = 7000;
        e.vcc = {4500, 5500};
        e.vcc_abs_mv = 7000;
        e.cite_vcc = "Memory_Datasheets/01/HM6116.pdf p.2";
        e.vdr_mv = 2000;
        e.cite_vdr = "Memory_Datasheets/01/HM6116.pdf p.5";
        return e;
    }();
    return s;
}

/* Memory_Datasheets/38/HM62256B.pdf (ADE-203-135F Rev. 6.0). p.2: 28-pin
 * DIP, the 62256 pins. p.5: the function table (CS H standby; WE L, CS L
 * write with OE H or L), VCC -0.5 to +7.0 V absolute, VCC 4.5-5.5 V. p.8
 * note 3: "Address must be valid prior to or simultaneously with CS going
 * low"; note 4: the write is the overlap of a low CS and a low WE. p.12:
 * VDR 2.0 V. */
inline const SramSpec& hm62256b() {
    static SramSpec s = [] {
        SramSpec e = sram_spec();
        e.part = "HM62256B";
        e.cite_write = "Memory_Datasheets/38/HM62256B.pdf p.8 notes 3-4";
        e.cite_abs = "Memory_Datasheets/38/HM62256B.pdf p.5";
        e.size = 0x8000;
        e.abs_max_mv = 7000;
        e.vcc = {4500, 5500};
        e.vcc_abs_mv = 7000;
        e.cite_vcc = "Memory_Datasheets/38/HM62256B.pdf p.5";
        e.vdr_mv = 2000;
        e.cite_vdr = "Memory_Datasheets/38/HM62256B.pdf p.12";
        return e;
    }();
    return s;
}

/* Memory_Datasheets/03/HM628128D.pdf (ADE-203-996 Rev. 0.0). p.3: 32-pin
 * DIP, CS2 (active high) on pin 30. p.5: the operation table, VCC -0.5 to
 * +7.0 V absolute, VCC 4.5-5.5 V. p.8 note 4: the write is the overlap of
 * a low CS1, a high CS2 and a low WE. p.12: VDR 2.0 V. */
inline const SramSpec& hm628128d() {
    static SramSpec s = [] {
        SramSpec e = sram_spec();
        e.part = "HM628128D";
        e.cite_write = "Memory_Datasheets/03/HM628128D.pdf p.8 note 4";
        e.cite_abs = "Memory_Datasheets/03/HM628128D.pdf p.5";
        e.size = 0x20000;
        e.abs_max_mv = 7000;
        e.vcc = {4500, 5500};
        e.vcc_abs_mv = 7000;
        e.cite_vcc = "Memory_Datasheets/03/HM628128D.pdf p.5";
        e.vdr_mv = 2000;
        e.cite_vdr = "Memory_Datasheets/03/HM628128D.pdf p.12";
        return e;
    }();
    return s;
}

/* -------------------------------------------- Dallas NV SRAM (DS12xx) */

/* An NV SRAM spec: the write and the power-fail pages, any pin -0.3 to
 * +7.0 V (no separate VCC rating). */
inline SramSpec nv_sram(const char* part, const char* path, uint32_t size, Band vcc, Band vtp, uint32_t trec_us,
                        const char* cite_write, const char* cite_abs, const char* cite_vcc, const char* cite_pf) {
    SramSpec e = sram_spec();
    e.part = part;
    e.size = size;
    e.cite_write = cite_write;
    e.cite_abs = cite_abs;
    e.abs_max_mv = 7000;
    e.vcc = vcc;
    e.vcc_abs_mv = 7000;
    e.cite_vcc = cite_vcc;
    e.vpfd = vtp;
    e.trec_us = trec_us;
    e.cite_pf = cite_pf;
    (void)path;
    return e;
}

#define DS_NV(fn, part, size, vmin, vmax, tmin, tmax, trec, cw, ca, cv, cp)                                     \
    inline const SramSpec& fn() {                                                                               \
        static SramSpec s = nv_sram(part, "", size, Band{vmin, vmax}, Band{tmin, tmax}, trec, cw, ca, cv, cp); \
        return s;                                                                                               \
    }

/* Memory_Datasheets/02/DS1245Y-AB.pdf (111899). p.2: 131,072 x 8; the
 * write starts at the later fall of CE or WE; "All address inputs must be
 * kept valid throughout the write cycle"; AB "write protects by 4.5
 * volts", Y "by 4.25 volts". p.3: AB VCC 4.75-5.25 V, VTP 4.50-4.75 V; Y
 * VCC 4.5-5.5 V, VTP 4.25-4.5 V; any pin -0.3 to +7.0 V. p.8: tREC 2-125
 * ms. p.1: pin 30 is NC (no CS2). */
DS_NV(ds1245ab, "DS1245AB", 0x20000, 4750, 5250, 4500, 4750, 125000, "Memory_Datasheets/02/DS1245Y-AB.pdf p.2",
      "Memory_Datasheets/02/DS1245Y-AB.pdf p.3", "Memory_Datasheets/02/DS1245Y-AB.pdf p.3",
      "Memory_Datasheets/02/DS1245Y-AB.pdf p.2, p.3, p.8")
DS_NV(ds1245y, "DS1245Y", 0x20000, 4500, 5500, 4250, 4500, 125000, "Memory_Datasheets/02/DS1245Y-AB.pdf p.2",
      "Memory_Datasheets/02/DS1245Y-AB.pdf p.3", "Memory_Datasheets/02/DS1245Y-AB.pdf p.3",
      "Memory_Datasheets/02/DS1245Y-AB.pdf p.2, p.3, p.8")

/* Memory_Datasheets/40/DS1220AB.pdf (DS1220AB/AD, 111899). p.1: 2048 x 8.
 * p.2: write at the later fall of CE or WE; "write protects by 4.5V". p.3:
 * VCC 4.75-5.25 V (AB), VTP 4.5-4.75 V; any pin -0.3 to +7.0 V. p.7: tREC
 * 2-125 ms. */
DS_NV(ds1220ab, "DS1220AB", 0x800, 4750, 5250, 4500, 4750, 125000, "Memory_Datasheets/40/DS1220AB.pdf p.2",
      "Memory_Datasheets/40/DS1220AB.pdf p.3", "Memory_Datasheets/40/DS1220AB.pdf p.3",
      "Memory_Datasheets/40/DS1220AB.pdf p.2, p.3, p.7")
/* Memory_Datasheets/40/DS1220Y.pdf (111899). p.2: "write protects at 4.25
 * nominal". p.3: VCC 4.5-5.5 V, VTP typ 4.25 V; any pin -0.3 to +7.0 V.
 * p.6: tREC max 2 ms. */
DS_NV(ds1220y, "DS1220Y", 0x800, 4500, 5500, 4250, 4250, 2000, "Memory_Datasheets/40/DS1220Y.pdf p.2",
      "Memory_Datasheets/40/DS1220Y.pdf p.3", "Memory_Datasheets/40/DS1220Y.pdf p.3",
      "Memory_Datasheets/40/DS1220Y.pdf p.2, p.3, p.6")
/* Memory_Datasheets/40/DS1225AB.pdf (111899). p.1: 8192 x 8. p.2: "write
 * protects by 4.5 volts". p.3: VCC 4.75-5.25 V, VTP 4.50-4.75 V; any pin
 * -0.3 to +7.0 V. p.7: tREC 2-125 ms. */
DS_NV(ds1225ab, "DS1225AB", 0x2000, 4750, 5250, 4500, 4750, 125000, "Memory_Datasheets/40/DS1225AB.pdf p.2",
      "Memory_Datasheets/40/DS1225AB.pdf p.3", "Memory_Datasheets/40/DS1225AB.pdf p.3",
      "Memory_Datasheets/40/DS1225AB.pdf p.2, p.3, p.7")
/* Memory_Datasheets/40/DS1225Y.pdf (021998). p.2: "write protects at
 * 4.25 nominal". p.3: VCC 4.5-5.5 V, VTP typ 4.25 V; any pin -0.3 to +7.0
 * V. p.6: tREC max 2 ms. */
DS_NV(ds1225y, "DS1225Y", 0x2000, 4500, 5500, 4250, 4250, 2000, "Memory_Datasheets/40/DS1225Y.pdf p.2",
      "Memory_Datasheets/40/DS1225Y.pdf p.3", "Memory_Datasheets/40/DS1225Y.pdf p.3",
      "Memory_Datasheets/40/DS1225Y.pdf p.2, p.3, p.6")
/* Memory_Datasheets/40/DS1230AB.pdf (DS1230Y/AB, 111899). p.2: 32,768 x
 * 8; "write protects by 4.5 volts". p.3: AB VCC 4.75-5.25 V, VTP 4.50-4.75
 * V; Y VCC 4.5-5.5 V, VTP 4.25-4.5 V; any pin -0.3 to +7.0 V. p.8: tREC
 * 2-125 ms. */
DS_NV(ds1230ab, "DS1230AB", 0x8000, 4750, 5250, 4500, 4750, 125000, "Memory_Datasheets/40/DS1230AB.pdf p.2",
      "Memory_Datasheets/40/DS1230AB.pdf p.3", "Memory_Datasheets/40/DS1230AB.pdf p.3",
      "Memory_Datasheets/40/DS1230AB.pdf p.2, p.3, p.8")
DS_NV(ds1230y, "DS1230Y", 0x8000, 4500, 5500, 4250, 4500, 125000, "Memory_Datasheets/40/DS1230AB.pdf p.2",
      "Memory_Datasheets/40/DS1230AB.pdf p.3", "Memory_Datasheets/40/DS1230AB.pdf p.3",
      "Memory_Datasheets/40/DS1230AB.pdf p.2, p.3, p.8")

/* Memory_Datasheets/40/DS1230W.pdf (3.3 V, 111899). p.2: "write protects
 * by 2.8 volts". p.3: VCC 3.0-3.6 V, VTP 2.8-3.0 V; any pin -0.3 to +4.6
 * V. p.7: tREC max 125 ms. */
inline const SramSpec& ds1230w() {
    static SramSpec s = [] {
        SramSpec e = nv_sram("DS1230W", "", 0x8000, Band{3000, 3600}, Band{2800, 3000}, 125000,
                             "Memory_Datasheets/40/DS1230W.pdf p.2", "Memory_Datasheets/40/DS1230W.pdf p.3",
                             "Memory_Datasheets/40/DS1230W.pdf p.3",
                             "Memory_Datasheets/40/DS1230W.pdf p.2, p.3, p.7");
        e.abs_max_mv = 4600;
        e.vcc_abs_mv = 4600;
        return e;
    }();
    return s;
}

/* ------------------------------------------ Benchmarq NV SRAM (BQ401x) */

/* p.2 (BQ4013: p.2-3): "When VCC falls below the VPFD threshold, the SRAM
 * automatically write-protects the data"; an access in progress continues
 * to completion; "If the memory cycle fails to terminate within time tWPT,
 * write-protection takes place". The truth table: CE H not selected; CE L,
 * WE L write (OE X). The model protects at tWPT max (150 us). tCER max 120
 * ms. Non-Y: VCC 4.75-5.5 V, VPFD 4.55-4.75 V; Y: VCC 4.5-5.5 V, VPFD
 * 4.30-4.50 V. Absolute maximum -0.3 to 7.0 V. */
#define BQ_NV(fn, part, size, vmin, tmin, tmax, path, pw, po, pa, pv, pt)                                        \
    inline const SramSpec& fn() {                                                                               \
        static SramSpec s = [] {                                                                                \
            SramSpec e = nv_sram(part, "", size, Band{vmin, 5500}, Band{tmin, tmax}, 120000, path " " pw ", " po, \
                                 path " " pa, path " " pv, path " p.2, " pv ", " pt);                           \
            e.wpt_us = 150;                                                                                     \
            return e;                                                                                           \
        }();                                                                                                    \
        return s;                                                                                               \
    }

BQ_NV(bq4010, "BQ4010", 0x2000, 4750, 4550, 4750, "Memory_Datasheets/40/BQ4010.pdf", "p.2", "p.6", "p.2", "p.3", "p.8")
BQ_NV(bq4010y, "BQ4010Y", 0x2000, 4500, 4300, 4500, "Memory_Datasheets/40/BQ4010.pdf", "p.2", "p.6", "p.2", "p.3", "p.8")
BQ_NV(bq4011, "BQ4011", 0x8000, 4750, 4550, 4750, "Memory_Datasheets/40/BQ4011.pdf", "p.2", "p.6", "p.2", "p.3", "p.8")
BQ_NV(bq4011y, "BQ4011Y", 0x8000, 4500, 4300, 4500, "Memory_Datasheets/40/BQ4011.pdf", "p.2", "p.6", "p.2", "p.3", "p.8")
BQ_NV(bq4013, "BQ4013", 0x20000, 4750, 4550, 4750, "Memory_Datasheets/40/BQ4013.pdf", "p.3", "p.7", "p.3", "p.4", "p.9")
BQ_NV(bq4013y, "BQ4013Y", 0x20000, 4500, 4300, 4500, "Memory_Datasheets/40/BQ4013.pdf", "p.3", "p.7", "p.3", "p.4", "p.9")
BQ_NV(bq4014, "BQ4014", 0x40000, 4750, 4550, 4750, "Memory_Datasheets/40/BQ4014.pdf", "p.2", "p.6", "p.2", "p.3", "p.8")
BQ_NV(bq4014y, "BQ4014Y", 0x40000, 4500, 4300, 4500, "Memory_Datasheets/40/BQ4014.pdf", "p.2", "p.6", "p.2", "p.3", "p.8")

#undef DS_NV
#undef BQ_NV

/* ------------------------------------------------- M48T TIMEKEEPER */

/* The time registers of Table 11, control first: minutes D7, hours D7-D6,
 * day D7 and D5-D3, date D7-D6, month D7-D5 are "0 = Must be set to '0'". */
inline ClockSpec m48t_clock(ClockSpec::Ft ft, uint8_t day_reserved, bool clears_wr, bool clears_ft, bool bok,
                            uint8_t regs) {
    ClockSpec c{};
    c.regs = regs;
    const uint8_t r[8] = {0x00, 0x00, 0x80, 0xC0, day_reserved, 0xC0, 0xE0, 0x00};
    for (int i = 0; i < 8; i++) {
        c.reserved[i] = r[i];
    }
    c.ft = ft;
    c.power_up_clears_wr = clears_wr;
    c.power_up_clears_ft = clears_ft;
    c.bok = bok;
    return c;
}

inline SramSpec m48t(const char* part, uint32_t size, Band vcc, Band vpfd, uint32_t trec_us, const char* cite_write,
                     const char* cite_abs, const char* cite_vcc, const char* cite_pf, const char* cite_clock,
                     ClockSpec clock) {
    SramSpec e = sram_spec();
    e.part = part;
    e.size = size;
    e.cite_write = cite_write;
    e.cite_abs = cite_abs;
    e.abs_max_mv = 7000;
    e.vcc = vcc;
    e.vcc_abs_mv = 7000;
    e.cite_vcc = cite_vcc;
    e.vpfd = vpfd;
    e.trec_us = trec_us;
    e.cite_pf = cite_pf;
    e.clock = clock;
    e.cite_clock = cite_clock;
    return e;
}

/* Memory_Datasheets/39/M48T02.pdf (M48T02, M48T12; May 2002). p.6: the
 * clock is at 7F8h-7FFh; Table 6 Deselect. p.8: the write starts at the
 * later fall of W or E; the addresses must be held valid throughout the
 * cycle. p.10: a low battery sets BOK, and "the first WRITE attempted will
 * be blocked"; "The flag is automatically cleared after the first WRITE".
 * p.11: VPFD 4.5-4.75 V (M48T02), 4.2-4.5 V (M48T12); tREC min 2 ms (no
 * max). p.12: Table 11, "Updating is halted when a '1' is written to the
 * READ Bit", W to 0 transfers the time registers, the "0" bits "must be
 * written to '0'"; the clock bytes are not the counters. p.13: ST = 1 stops
 * the oscillator; FT = 1 toggles DQ0 at 512 Hz. p.4: -0.3 to 7 V. p.5: VCC
 * 4.75-5.5 V (M48T02), 4.5-5.5 V (M48T12). */
inline const SramSpec& m48t02() {
    static SramSpec s = m48t("M48T02", 0x800, Band{4750, 5500}, Band{4500, 4750}, 2000,
                             "Memory_Datasheets/39/M48T02.pdf p.8", "Memory_Datasheets/39/M48T02.pdf p.4",
                             "Memory_Datasheets/39/M48T02.pdf p.4, p.5", "Memory_Datasheets/39/M48T02.pdf p.6, p.11",
                             "Memory_Datasheets/39/M48T02.pdf p.12-13",
                             m48t_clock(ClockSpec::FT_DQ0, 0xB8, false, false, true, 8));
    return s;
}
inline const SramSpec& m48t12() {
    static SramSpec s = m48t("M48T12", 0x800, Band{4500, 5500}, Band{4200, 4500}, 2000,
                             "Memory_Datasheets/39/M48T02.pdf p.8", "Memory_Datasheets/39/M48T02.pdf p.4",
                             "Memory_Datasheets/39/M48T02.pdf p.4, p.5", "Memory_Datasheets/39/M48T02.pdf p.6, p.11",
                             "Memory_Datasheets/39/M48T02.pdf p.12-13",
                             m48t_clock(ClockSpec::FT_DQ0, 0xB8, false, false, true, 8));
    return s;
}

/* Memory_Datasheets/39/M48T08.pdf (M48T08, M48T18, M48T08Y; Rev. 4.0).
 * p.4: E2 (active high) on pin 26, /INT (open drain) on pin 1. p.6: VCC
 * 4.75-5.5 V (M48T08). p.8: the clock at 1FF8h-1FFFh. p.14: the power-fail
 * interrupt; "Write protection continues until VCC reaches VPFD (min) plus
 * tREC (min)". p.15: VPFD 4.5-4.75 V (M48T08), 4.2-4.5 V (M48T18); tPFX
 * 10-40 us (INT low to auto deselect); tREC min 1 ms. p.16: Table 11 and
 * the "0" bits. p.17: ST, FT (DQ0 at 512 Hz). p.5: -0.3 to 7 V. The suite
 * sets the bus lines of E2 and /INT. */
inline SramSpec m48t08_spec(const char* part, Band vcc, Band vpfd) {
    SramSpec e = m48t(part, 0x2000, vcc, vpfd, 1000, "Memory_Datasheets/39/M48T08.pdf p.11",
                      "Memory_Datasheets/39/M48T08.pdf p.5", "Memory_Datasheets/39/M48T08.pdf p.5, p.6",
                      "Memory_Datasheets/39/M48T08.pdf p.14, p.15", "Memory_Datasheets/39/M48T08.pdf p.16-17",
                      m48t_clock(ClockSpec::FT_DQ0, 0xB8, false, false, false, 8));
    e.wpt_us = 40;
    e.cite_od = "Memory_Datasheets/39/M48T08.pdf p.4, p.14";
    return e;
}
inline const SramSpec& m48t08() {
    static SramSpec s = m48t08_spec("M48T08", Band{4750, 5500}, Band{4500, 4750});
    return s;
}
inline const SramSpec& m48t18() {
    static SramSpec s = m48t08_spec("M48T18", Band{4500, 5500}, Band{4200, 4500});
    return s;
}

/* Memory_Datasheets/39/M48T35.pdf (M48T35, M48T35Y; October 1998). p.4:
 * the clock at 7FF8h-7FFFh; VPFD 4.5-4.75 V (M48T35), 4.2-4.5 V (35Y).
 * p.5: tREC 40-200 ms. p.9: Table 11, FT "Must be set to '0' upon power".
 * p.11: FT toggles DQ0 at 512 Hz; "The FT bit is automatically Reset on
 * power-up". p.13: VCC 4.75-5.5 V (M48T35), 4.5-5.5 V (35Y). p.2: -0.3 to
 * 7 V. */
inline SramSpec m48t35_spec(const char* part, Band vcc, Band vpfd) {
    return m48t(part, 0x8000, vcc, vpfd, 200000, "Memory_Datasheets/39/M48T35.pdf p.9",
                "Memory_Datasheets/39/M48T35.pdf p.2", "Memory_Datasheets/39/M48T35.pdf p.2, p.13",
                "Memory_Datasheets/39/M48T35.pdf p.4, p.5", "Memory_Datasheets/39/M48T35.pdf p.9, p.11",
                m48t_clock(ClockSpec::FT_DQ0, 0xB8, false, true, false, 8));
}
inline const SramSpec& m48t35() {
    static SramSpec s = m48t35_spec("M48T35", Band{4750, 5500}, Band{4500, 4750});
    return s;
}
inline const SramSpec& m48t35y() {
    static SramSpec s = m48t35_spec("M48T35Y", Band{4500, 5500}, Band{4200, 4500});
    return s;
}

/* Memory_Datasheets/39/M48T59.pdf (M48T59, M48T59Y; October 1998). p.2:
 * /RST on pin 1, /IRQ/FT on pin 26 (open drain). p.4: VPFD 4.5-4.75 V
 * (M48T59), 4.2-4.5 V (59Y). p.5: tREC 40-200 ms. p.9: Table 11 (16
 * registers, 1FF0h-1FFFh; Z = '0' and read only). p.12: the FT output on
 * IRQ/FT; the alarm and Table 12; "The alarm flag and the IRQ/FT output are
 * cleared by a read to the Flags register"; "The IRQ/FT pin is an open
 * drain output which requires a pull-up resistor". p.13: the watchdog (a
 * re-write restarts it, 00000000 disables it, the /RST pulse is 40 ms to
 * 200 ms), BL below 2.5 V, the power-on defaults. p.15: VCC 4.75-5.5 V
 * (M48T59), 4.5-5.5 V (59Y). p.2: -0.3 to 7 V. The suite sets the bus
 * lines of /IRQ/FT and /RST. */
inline SramSpec m48t59_spec(const char* part, Band vcc, Band vpfd) {
    SramSpec e = m48t(part, 0x2000, vcc, vpfd, 200000, "Memory_Datasheets/39/M48T59.pdf p.9",
                      "Memory_Datasheets/39/M48T59.pdf p.2", "Memory_Datasheets/39/M48T59.pdf p.2, p.15",
                      "Memory_Datasheets/39/M48T59.pdf p.4, p.5", "Memory_Datasheets/39/M48T59.pdf p.9, p.12-13",
                      m48t_clock(ClockSpec::FT_PIN, 0xB8, true, true, false, 16));
    e.cite_od = "Memory_Datasheets/39/M48T59.pdf p.2, p.12";
    e.rst_pulse_us = 40000;
    return e;
}
inline const SramSpec& m48t59() {
    static SramSpec s = m48t59_spec("M48T59", Band{4750, 5500}, Band{4500, 4750});
    return s;
}
inline const SramSpec& m48t59y() {
    static SramSpec s = m48t59_spec("M48T59Y", Band{4500, 5500}, Band{4200, 4500});
    return s;
}

/* Memory_Datasheets/39/M48T128Y.pdf (M48T128Y, M48T128V; Rev. 3.0). p.4:
 * VIO -0.3 to 7 V; VCC -0.3 to 7 V (Y), -0.3 to 4.6 V (V). p.5: VCC
 * 4.5-5.5 V (Y), 3.0-3.6 V (V). p.6: the clock control register is
 * 1FFF8h. p.10: tREC 40-200 ms. p.11: VPFD 4.1-4.5 V (Y), 2.7-3.0 V (V);
 * ST at D7 of 1FFF9h. p.12: Table 11 (FT is in the map; no page describes
 * it). */
inline SramSpec m48t128_spec(const char* part, Band vcc, Band vpfd, uint16_t vcc_abs) {
    SramSpec e = m48t(part, 0x20000, vcc, vpfd, 200000, "Memory_Datasheets/39/M48T128Y.pdf p.8",
                      "Memory_Datasheets/39/M48T128Y.pdf p.4", "Memory_Datasheets/39/M48T128Y.pdf p.4, p.5",
                      "Memory_Datasheets/39/M48T128Y.pdf p.10, p.11",
                      "Memory_Datasheets/39/M48T128Y.pdf p.6, p.11-12",
                      m48t_clock(ClockSpec::FT_NO_FUNCTION, 0xB8, false, false, false, 8));
    e.vcc_abs_mv = vcc_abs;
    return e;
}
inline const SramSpec& m48t128y() {
    static SramSpec s = m48t128_spec("M48T128Y", Band{4500, 5500}, Band{4100, 4500}, 7000);
    return s;
}
inline const SramSpec& m48t128v() {
    static SramSpec s = m48t128_spec("M48T128V", Band{3000, 3600}, Band{2700, 3000}, 4600);
    return s;
}

/* Memory_Datasheets/39/M48T512Y.pdf (M48T512Y, M48T512V; May 2002). p.3:
 * A18 on pin 1, A17 on pin 30. p.4: VIO -0.3 to VCC +0.3 V; VCC -0.3 to
 * 7.0 V (Y), -0.3 to 4.6 V (V). p.5: VCC 4.5-5.5 V (Y), 3.0-3.6 V (V). p.6:
 * the clock at 7FFF8h. p.10: tREC 40-200 ms. p.11: VPFD 4.2-4.5 V (Y),
 * 2.7-3.0 V (V); "Upon power-up, both the WRITE Bit and the READ Bit will
 * be reset to '0'". p.12: Table 11, the day register has no FT bit. */
inline SramSpec m48t512_spec(const char* part, Band vcc, Band vpfd, uint16_t vcc_abs) {
    SramSpec e = m48t(part, 0x80000, vcc, vpfd, 200000, "Memory_Datasheets/39/M48T512Y.pdf p.8",
                      "Memory_Datasheets/39/M48T512Y.pdf p.4", "Memory_Datasheets/39/M48T512Y.pdf p.4, p.5",
                      "Memory_Datasheets/39/M48T512Y.pdf p.10, p.11",
                      "Memory_Datasheets/39/M48T512Y.pdf p.6, p.11-12",
                      m48t_clock(ClockSpec::FT_NONE, 0xF8, true, false, false, 8));
    e.abs_max_mv = 5300; /* VCC + 0.3 V at the 5 V of the socket */
    e.vcc_abs_mv = vcc_abs;
    return e;
}
inline const SramSpec& m48t512y() {
    static SramSpec s = m48t512_spec("M48T512Y", Band{4500, 5500}, Band{4200, 4500}, 7000);
    return s;
}
inline const SramSpec& m48t512v() {
    static SramSpec s = m48t512_spec("M48T512V", Band{3000, 3600}, Band{2700, 3000}, 4600);
    return s;
}

/* -------------------------------------------------------- Ramtron F-RAM */

/* Memory_Datasheets/40/FM1208.pdf (Ramtron "Product Preview", a scan).
 * p.1: 512 x 8; pin 19 NC, pin 22 D/NV. p.2: VCC 4.5-5.5 V; any pin -1.0
 * to +7.0 V. p.3: Mode Selection: CE L, WE L, OE L "Not Allowed"; D/NV L
 * nonvolatile, D/NV H dynamic. p.4: the dynamic data is lost at a power
 * loss unless it is converted; D/NV has a pull-down. p.6: the address is
 * latched at the fall of CE; tCA max 10,000 ns. p.7: D/NV is captured at
 * the fall of CE; a mode change converts each row. p.8: "Refresh
 * operations must be performed at all row addresses every 1msec". p.9: no
 * operation below 2.5 V. The suite sets the bus line of D/NV. */
inline const SramSpec& fm1208() {
    static SramSpec s = [] {
        SramSpec e = sram_spec();
        e.part = "FM1208";
        e.cite_write = "Memory_Datasheets/40/FM1208.pdf p.6";
        e.cite_abs = "Memory_Datasheets/40/FM1208.pdf p.2";
        e.size = 0x200;
        e.latch_address = true;
        e.abs_max_mv = 7000;
        e.vcc = {4500, 5500};
        e.vcc_abs_mv = 7000;
        e.cite_vcc = "Memory_Datasheets/40/FM1208.pdf p.2";
        e.inhibit_mv = 2500;
        e.ce_low_max_us = 10;
        e.cite_ce_low = "Memory_Datasheets/40/FM1208.pdf p.6";
        e.oe_low_write_not_allowed = true;
        e.cite_oe_write = "Memory_Datasheets/40/FM1208.pdf p.3";
        e.refresh_us = 1000;
        e.cite_dnv = "Memory_Datasheets/40/FM1208.pdf p.3, p.7-8";
        return e;
    }();
    return s;
}

/* Memory_Datasheets/40/FM1608.pdf (28 June 2001) and
 * Memory_Datasheets/40/FM1808.pdf (Nov. 2001). p.2: "Address changes that occur after /CE goes low will be
 * ignored until the next falling edge occurs". p.3: the /CE- and
 * /WE-controlled writes (as the FM16W08). p.4: "a maximum /CE low time".
 * p.6 (FM1608): "The memory will not block access at any VDD level". p.7:
 * VDD 4.5-5.5 V; FM1608 any pin -0.5 V to VDD+0.5 (no VDD rating); FM1808
 * VDD -1.0 to +7.0 V, VIN -1.0 V to VDD+1.0 V. p.8: tCA max 10,000 ns;
 * note 1: below 4.0 V, VDD must go to 0 V (+0.1 V) for 1.0 us. */
inline SramSpec fram(const char* part, const char* path, uint32_t size, uint16_t abs_mv, uint16_t vcc_abs) {
    SramSpec e = sram_spec();
    e.part = part;
    e.size = size;
    e.latch_address = true;
    e.abs_max_mv = abs_mv;
    e.vcc = {4500, 5500};
    e.vcc_abs_mv = vcc_abs;
    (void)path;
    e.ce_low_max_us = 10;
    e.power_cycle_mv = 4000;
    e.power_off_us = 1;
    return e;
}
inline const SramSpec& fm1608() {
    static SramSpec s = [] {
        SramSpec e = fram("FM1608", "", 0x2000, 5500, 0); /* VDD + 0.5 V at the 5 V of the socket */
        e.cite_write = "Memory_Datasheets/40/FM1608.pdf p.2-3";
        e.cite_abs = "Memory_Datasheets/40/FM1608.pdf p.7";
        e.cite_vcc = "Memory_Datasheets/40/FM1608.pdf p.7";
        e.cite_ce_low = "Memory_Datasheets/40/FM1608.pdf p.4, p.8";
        e.cite_power_cycle = "Memory_Datasheets/40/FM1608.pdf p.8";
        return e;
    }();
    return s;
}
inline const SramSpec& fm1808() {
    static SramSpec s = [] {
        SramSpec e = fram("FM1808", "", 0x8000, 6000, 7000); /* VDD + 1.0 V at the 5 V of the socket */
        e.cite_write = "Memory_Datasheets/40/FM1808.pdf p.2-3";
        e.cite_abs = "Memory_Datasheets/40/FM1808.pdf p.7";
        e.cite_vcc = "Memory_Datasheets/40/FM1808.pdf p.7";
        e.cite_ce_low = "Memory_Datasheets/40/FM1808.pdf p.4, p.8";
        e.cite_power_cycle = "Memory_Datasheets/40/FM1808.pdf p.8";
        return e;
    }();
    return s;
}

}  // namespace ds
