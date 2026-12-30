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
 *   Truth table (every row)     p.3          -                        hm6264a_truth_table                   -
 *   DIP pinout                  p.2          -                        sram_special_pins_match_the_pinouts   -
 *
 * FM16W08 (FM16W08.pdf)
 *   Function                    Pages        Keys                     Self-tests                            Firmware tests
 *   Read, address latch         p.3-5        -                        fm16w08_read_latches_the_address      test_fm16w08_write_then_read
 *   Write, /CE-controlled       p.4, p.11    -                        fm16w08_ce_controlled_write           test_fm16w08_write_then_read
 *   Write, /WE-controlled       p.4, p.12    -                        fm16w08_we_controlled_write           -
 *   Truth table (every row)     p.13         -                        fm16w08_truth_table                   -
 *   DIP pinout                  p.1, p.3     -                        - (SOIC only: no DIP pinout)          -
 *
 * THE PARTS OF Memory_Datasheets FOLDERS 01-03, 38-40 AND 46-48. <p> is each
 * part's self-test prefix (sram.cpp SRAM_PART_SELFTESTS) and its row in the
 * firmware part table (test_ds_sram kSramParts). The pages are in each spec.
 *   Function                    Keys                     Self-tests                              Firmware tests
 *   Read, write (/WE and /CE)   address_change_in_write  <p>_read_and_write, <p>_ce_write        <p>_write_read
 *   Every byte (March C-)       -                        -                                       <p>_ram_test
 *   Truth table (every row)     oe_low_in_write (FM1208) <p>_truth_table                         -
 *   DIP pinout                  -                        sram_pinouts_agree_with_the_specs       -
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
 *   M48T35AY, M48Z35AY BOK      -                        m48t35ay_bok, m48z35ay_bok              -
 *   M48T35AY CEB, CB            -                        m48t35ay_century                        m48t35ay_write_read
 *   M48Z59 RST, E2              open_drain_driven        m48z59_rst, m48z59_e2_low_deselects,    m48z59_write_read
 *                                                        sram_rule_open_drain_driven_rst
 *   W2464 CS2                   -                        w2464_cs2_low_deselects                 w2464_write
 *   M48T08 /INT                 open_drain_driven        m48t08_int                              -
 *   M48T129Y RST, watchdog,     open_drain_driven        m48t129y_power_on_reset, ..._watchdog,  m48t129y_write_read
 *     alarm (RPT5), IRQ/FT, BL                           ..._alarm, ..._ft, ..._battery_low
 *   M48Z129Y RST, BL            open_drain_driven        m48z129y_rst_and_bl,                    m48z129y_read_with_a_low_battery
 *                                                        sram_rule_open_drain_driven_bl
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
 *   typ 4.25 V only (VCC off is below it).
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
 * changes VCC in one step. The battery-backup alarm
 * (M48T59 ABE): the socket does not remove VCC. The 512 Hz calibration and
 * the calibration byte. The F-RAM endurance (10^8 to 10^10 cycles).
 *
 * Data sheet conflicts (the model takes the less strict value):
 *   M48T08, M48T35, M48T512Y, M48T35AY, M48Z35AY, M48Z08Y: "write
 *   protection continues until VCC reaches VPFD (min) plus tREC (min)" and
 *   "normal RAM operation can resume tREC after VCC exceeds VPFD (max)". The
 *   model: tREC after VPFD max.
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

/* ------------------------------------------------------ truth tables */

/* Row helpers. The arguments are in the TruthRow order (/CE, then CS2,
 * then /OE, /WE), not in the column order of the datasheet. The pins that
 * the part does not have (CS2, VPP, the high voltage on A9, D/NV) are X. */
inline TruthRow sram_row(const char* name, T ce, T oe, T we, Mode mode, Pulse pulse = Pulse::NONE) {
    return {name, ce, oe, we, T::X, T::X, T::X, T::X, T::X, mode, pulse};
}

/* A part with a second select pin (CS2, E2): cs2 is its level. */
inline TruthRow sram_row2(const char* name, T ce, T cs2, T oe, T we, Mode mode) {
    return {name, ce, oe, we, cs2, T::X, T::X, T::X, T::X, mode, Pulse::NONE};
}

/* A row with VCC off (TruthRow::vcc L) and every pin X. */
inline TruthRow sram_row_vcc_off(const char* name, Mode mode) {
    return {name, T::X, T::X, T::X, T::X, T::X, T::X, T::X, T::X, mode, Pulse::NONE, T::L};
}

/* FM16W08.pdf p.13 Functional Truth Table. The table has CE and WE only.
 * Note 10: "The OE pin controls only the DQ output buffers", and p.3 OE:
 * "When OE is LOW, the FM16W08 drives the data bus". So each row with a
 * read has an OE L row (the part drives DQ) and an OE H row (High-Z).
 * "Latch Address (and begin write if WE = LOW)" (CE falls, WE X) is the
 * fall of CE as a pulse: with WE L it is a write (p.4: a CE-controlled
 * write), with WE H the cycle is a read. */
inline TruthTable fm16w08_truth() {
    return {"FM16W08.pdf p.13 Functional Truth Table",
            {
                sram_row("Standby/Pre-charge", T::H, T::X, T::X, Mode::STANDBY),
                sram_row("Latch Address (and begin write if WE = LOW)", T::L, T::X, T::L, Mode::WRITE, Pulse::CE),
                sram_row("Latch Address (WE = HIGH, OE LOW)", T::L, T::L, T::H, Mode::READ, Pulse::CE),
                sram_row("Latch Address (WE = HIGH, OE HIGH)", T::L, T::H, T::H, Mode::OUTPUT_DISABLE, Pulse::CE),
                sram_row("Read (OE LOW)", T::L, T::L, T::H, Mode::READ),
                sram_row("Read (OE HIGH)", T::L, T::H, T::H, Mode::OUTPUT_DISABLE),
                sram_row("Write", T::L, T::X, T::L, Mode::WRITE, Pulse::WE),
            }};
}

/* Memory_Datasheets/40/BQ4010.pdf p.2, BQ4011.pdf p.2, BQ4013.pdf p.3,
 * BQ4014.pdf p.2: the Truth Table (Mode, CE, WE, OE). */
inline TruthTable bq_truth(const char* cite) {
    return {cite,
            {
                sram_row("Not selected", T::H, T::X, T::X, Mode::STANDBY),
                sram_row("Output disable", T::L, T::H, T::H, Mode::OUTPUT_DISABLE),
                sram_row("Read", T::L, T::L, T::H, Mode::READ),
                sram_row("Write", T::L, T::X, T::L, Mode::WRITE),
            }};
}

/* The Dallas DS12xx data sheets have no truth table. p.2 READ MODE: "a
 * read cycle whenever WE is inactive (high) and CE and OE are active
 * (low)". p.2 WRITE MODE: "a write cycle whenever the WE and CE signals
 * are active (low)"; OE "should be kept inactive (high)", and with OE low
 * "WE will disable the outputs": OE is X. */
inline TruthTable ds12_truth(const char* cite) {
    return {cite,
            {
                sram_row("READ MODE", T::L, T::L, T::H, Mode::READ),
                sram_row("WRITE MODE", T::L, T::X, T::L, Mode::WRITE),
            }};
}

/* The M48T Operating Modes table (Mode, VCC, E, G, W). The second READ row
 * (G VIH) has DQ0-DQ7 High Z: the outputs are off. The two last "Deselect"
 * rows have VCC from VSO to VPFD (min) and at or below VSO, all inputs X
 * and High Z. The socket has only VCC off (0 V) below the operating level,
 * so both rows are VCC off. */
inline TruthTable m48t_truth(const char* cite) {
    return {cite,
            {
                sram_row("Deselect", T::H, T::X, T::X, Mode::STANDBY),
                sram_row("WRITE", T::L, T::X, T::L, Mode::WRITE),
                sram_row("READ", T::L, T::L, T::H, Mode::READ),
                sram_row("READ (DQ High Z)", T::L, T::H, T::H, Mode::OUTPUT_DISABLE),
                sram_row_vcc_off("Deselect (VCC VSO to VPFD (min))", Mode::STANDBY),
                sram_row_vcc_off("Deselect (VCC <= VSO)", Mode::STANDBY),
            }};
}

inline const SramSpec& hm6264a() {
    static SramSpec s = [] {
        SramSpec e = sram_spec();
        e.part = "HM6264A";
        e.cite_write = "HM6264A.pdf p.6, p.8 notes 3-4";
        e.size = 0x2000;
        e.cs2_line = -1;              /* the suite sets the bus line of pin 26 */
        e.latch_address = false;      /* p.1: no clock or timing strobe */
        e.retention = true;   /* p.9: Low VCC Data Retention */
        e.cite_vdr = "HM6264A.pdf p.9";
        e.pinout = PINOUT_HM6264A();
        /* p.3 Truth Table. */
        e.truth = {"HM6264A.pdf p.3 Truth Table",
                   {
                       {"Not selected", T::H, T::X, T::X, T::X, T::H, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                       {"Not selected", T::X, T::X, T::X, T::L, T::H, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                       {"Output disabled", T::L, T::H, T::H, T::H, T::H, T::X, T::X, T::X, Mode::OUTPUT_DISABLE,
                        Pulse::NONE},
                       {"Read", T::L, T::L, T::H, T::H, T::H, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                       {"Write (cycle 1)", T::L, T::H, T::L, T::H, T::H, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                       {"Write (cycle 2)", T::L, T::L, T::L, T::H, T::H, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                   }};
        return e;
    }();
    return s;
}

inline const SramSpec& fm16w08() {
    static SramSpec s = [] {
        SramSpec e = sram_spec();
        e.part = "FM16W08";
        e.cite_write = "FM16W08.pdf p.4";
        e.size = 0x2000;
        e.cs2_line = -1;              /* p.3: pin 26 is NC */
        e.latch_address = true;       /* p.3, p.4 */
        e.truth = fm16w08_truth();
        /* No DIP pinout: p.1 "available in a 28-pin SOIC surface mount
         * package", p.3 Figure 1 is the 28-pin SOIC. */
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
        e.size = 0x800;
        e.retention = true;
        e.cite_vdr = "Memory_Datasheets/01/HM6116.pdf p.5";
        /* No pinout: in the p.1 PIN ARRANGEMENT (a 300 dpi scan) the
         * subscripts of the pins 1, 2, 4, 6, 8, 22 and 23 (address) and 9-11,
         * 13-17 (I/O) cannot be read. */
        /* p.2 Truth Table (CS, OE, WE). */
        e.truth = {"Memory_Datasheets/01/HM6116.pdf p.2 Truth Table",
                   {
                       sram_row("Not Selected", T::H, T::X, T::X, Mode::STANDBY),
                       sram_row("Read", T::L, T::L, T::H, Mode::READ),
                       sram_row("Write", T::L, T::H, T::L, Mode::WRITE),
                       sram_row("Write", T::L, T::L, T::L, Mode::WRITE),
                   }};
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
        e.size = 0x8000;
        e.retention = true;
        e.cite_vdr = "Memory_Datasheets/38/HM62256B.pdf p.12";
        e.pinout = PINOUT_HM62256B();
        /* p.5 Operation Table (WE, CS, OE). */
        e.truth = {"Memory_Datasheets/38/HM62256B.pdf p.5 Operation Table",
                   {
                       sram_row("Standby", T::H, T::X, T::X, Mode::STANDBY),
                       sram_row("Output disable", T::L, T::H, T::H, Mode::OUTPUT_DISABLE),
                       sram_row("Read", T::L, T::L, T::H, Mode::READ),
                       sram_row("Write", T::L, T::H, T::L, Mode::WRITE),
                       sram_row("Write", T::L, T::L, T::L, Mode::WRITE),
                   }};
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/W24256.pdf (Winbond, Rev. A1). p.1: 32K x 8, 28-pin
 * DIP, the 62256 pins. p.2 Truth Table: CS H not selected; CS L, OE H, WE H
 * output disable; CS L, OE L, WE H read; CS L, WE L write (OE X). p.2: VDD
 * 5 V +/-10%. p.6: the write cycle waveforms, Write Cycle 1 and Write
 * Cycle 2. p.7: data retention, VDR 2.0 V. */
inline const SramSpec& w24256() {
    static SramSpec s = [] {
        SramSpec e = sram_spec();
        e.part = "W24256";
        e.cite_write = "Memory_Datasheets/47/W24256.pdf p.6";
        e.size = 0x8000;
        e.retention = true;
        e.cite_vdr = "Memory_Datasheets/47/W24256.pdf p.7";
        e.pinout = PINOUT_W24256();
        e.truth = {"Memory_Datasheets/47/W24256.pdf p.2 Truth Table",
                   {
                       sram_row("Not Selected", T::H, T::X, T::X, Mode::STANDBY),
                       sram_row("Output Disable", T::L, T::H, T::H, Mode::OUTPUT_DISABLE),
                       sram_row("Read", T::L, T::L, T::H, Mode::READ),
                       sram_row("Write", T::L, T::X, T::L, Mode::WRITE),
                   }};
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/W2464.pdf (Winbond, September 1990, a scan without a text
 * layer). p.1: 8K x 8, 28-pin DIP, pin 1 NC, CS1 on pin 20, CS2 (active
 * high) on pin 26. p.2 Truth Table: CS1 H or CS2 L not selected; CS1 L, CS2
 * H, OE H, WE H output disable; OE L, WE H read; WE L write (OE X). p.2: VDD
 * 5 V +/-10%. p.6: Write Cycle 1 and Write Cycle 2. p.7: data retention, VDR
 * 2.0 V. The suite sets the bus line of CS2. */
inline const SramSpec& w2464() {
    static SramSpec s = [] {
        SramSpec e = sram_spec();
        e.part = "W2464";
        e.cite_write = "Memory_Datasheets/47/W2464.pdf p.6";
        e.size = 0x2000;
        e.retention = true;
        e.cite_vdr = "Memory_Datasheets/47/W2464.pdf p.7";
        e.pinout = PINOUT_W2464();
        e.truth = {"Memory_Datasheets/47/W2464.pdf p.2 Truth Table",
                   {
                       sram_row2("Not Selected", T::H, T::X, T::X, T::X, Mode::STANDBY),
                       sram_row2("Not Selected", T::X, T::L, T::X, T::X, Mode::STANDBY),
                       sram_row2("Output Disable", T::L, T::H, T::H, T::H, Mode::OUTPUT_DISABLE),
                       sram_row2("Read", T::L, T::H, T::L, T::H, Mode::READ),
                       sram_row2("Write", T::L, T::H, T::X, T::L, Mode::WRITE),
                   }};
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
        e.size = 0x20000;
        e.retention = true;
        e.cite_vdr = "Memory_Datasheets/03/HM628128D.pdf p.12";
        e.pinout = PINOUT_HM628128D();
        /* p.5 Operation Table (CS1, CS2, WE, OE), as printed: the second
         * and the third Standby rows are both CS1 L, CS2 L. */
        e.truth = {"Memory_Datasheets/03/HM628128D.pdf p.5 Operation Table",
                   {
                       sram_row2("Standby", T::H, T::H, T::X, T::X, Mode::STANDBY),
                       sram_row2("Standby", T::L, T::L, T::X, T::X, Mode::STANDBY),
                       sram_row2("Standby", T::L, T::L, T::X, T::X, Mode::STANDBY),
                       sram_row2("Read", T::L, T::H, T::L, T::H, Mode::READ),
                       sram_row2("Write", T::L, T::H, T::H, T::L, Mode::WRITE),
                       sram_row2("Write", T::L, T::H, T::L, T::L, Mode::WRITE),
                       sram_row2("Output disable", T::L, T::H, T::H, T::H, Mode::OUTPUT_DISABLE),
                   }};
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/W24010.pdf (Winbond, Revision A6). p.1: 32-pin DIP,
 * CS2 (active high) on pin 30. p.2: the truth table, VDD -0.5 to +7.0 V
 * absolute. p.4: VDD 5 V or 3 V +-10 %, tWP 50 ns at 5 V. p.6: the write
 * is the overlap of a low CS1, a high CS2 and a low WE. p.7: VDR 2.0 V. */
inline const SramSpec& w24010() {
    static SramSpec s = [] {
        SramSpec e = sram_spec();
        e.part = "W24010";
        e.cite_write = "Memory_Datasheets/48/W24010.pdf p.6 Write Cycle 1";
        e.size = 0x20000;
        e.retention = true;
        e.cite_vdr = "Memory_Datasheets/48/W24010.pdf p.7";
        e.pinout = PINOUT_W24010();
        /* p.2 Truth Table (CS1, CS2, OE, WE), as printed. */
        e.truth = {"Memory_Datasheets/48/W24010.pdf p.2 Truth Table",
                   {
                       sram_row2("Not selected", T::H, T::X, T::X, T::X, Mode::STANDBY),
                       sram_row2("Not selected", T::X, T::L, T::X, T::X, Mode::STANDBY),
                       sram_row2("Output disable", T::L, T::H, T::H, T::H, Mode::OUTPUT_DISABLE),
                       sram_row2("Read", T::L, T::H, T::L, T::H, Mode::READ),
                       sram_row2("Write", T::L, T::H, T::X, T::L, Mode::WRITE),
                   }};
        return e;
    }();
    return s;
}

/* -------------------------------------------- Dallas NV SRAM (DS12xx) */

/* An NV SRAM spec: the write and the power-fail pages. */
inline SramSpec nv_sram(const char* part, uint32_t size, uint32_t trec_us, const char* cite_write,
                        const char* cite_pf) {
    SramSpec e = sram_spec();
    e.part = part;
    e.size = size;
    e.cite_write = cite_write;
    e.power_fail = true;
    e.trec_us = trec_us;
    e.cite_pf = cite_pf;
    return e;
}

#define DS_NV(fn, part, size, trec, cw, cp, pins)               \
    inline const SramSpec& fn() {                               \
        static SramSpec s = [] {                                \
            SramSpec e = nv_sram(part, size, trec, cw, cp);     \
            e.truth = ds12_truth(cw " READ MODE, WRITE MODE"); \
            e.pinout = pins();                                  \
            return e;                                           \
        }();                                                    \
        return s;                                               \
    }

/* Memory_Datasheets/02/DS1245Y-AB.pdf (111899). p.2: 131,072 x 8; the
 * write starts at the later fall of CE or WE; "All address inputs must be
 * kept valid throughout the write cycle"; AB "write protects by 4.5
 * volts", Y "by 4.25 volts". p.3: AB VCC 4.75-5.25 V, VTP 4.50-4.75 V; Y
 * VCC 4.5-5.5 V, VTP 4.25-4.5 V. p.8: tREC 2-125
 * ms. p.1: pin 30 is NC (no CS2). */
DS_NV(ds1245ab, "DS1245AB", 0x20000, 125000, "Memory_Datasheets/02/DS1245Y-AB.pdf p.2",
      "Memory_Datasheets/02/DS1245Y-AB.pdf p.2, p.3, p.8", PINOUT_DS1245AB)
DS_NV(ds1245y, "DS1245Y", 0x20000, 125000, "Memory_Datasheets/02/DS1245Y-AB.pdf p.2",
      "Memory_Datasheets/02/DS1245Y-AB.pdf p.2, p.3, p.8", PINOUT_DS1245AB)

/* Memory_Datasheets/40/DS1220AB.pdf (DS1220AB/AD, 111899). p.1: 2048 x 8.
 * p.2: write at the later fall of CE or WE; "write protects by 4.5V". p.3:
 * VCC 4.75-5.25 V (AB), VTP 4.5-4.75 V; any pin -0.3 to +7.0 V. p.7: tREC
 * 2-125 ms. */
DS_NV(ds1220ab, "DS1220AB", 0x800, 125000, "Memory_Datasheets/40/DS1220AB.pdf p.2",
      "Memory_Datasheets/40/DS1220AB.pdf p.2, p.3, p.7", PINOUT_DS1220AB)
/* Memory_Datasheets/40/DS1220Y.pdf (111899). p.2: "write protects at 4.25
 * nominal". p.3: VCC 4.5-5.5 V, VTP typ 4.25 V; any pin -0.3 to +7.0 V.
 * p.6: tREC max 2 ms. */
DS_NV(ds1220y, "DS1220Y", 0x800, 2000, "Memory_Datasheets/40/DS1220Y.pdf p.2",
      "Memory_Datasheets/40/DS1220Y.pdf p.2, p.3, p.6", PINOUT_DS1220Y)
/* Memory_Datasheets/40/DS1225AB.pdf (111899). p.1: 8192 x 8. p.2: "write
 * protects by 4.5 volts". p.3: VCC 4.75-5.25 V, VTP 4.50-4.75 V; any pin
 * -0.3 to +7.0 V. p.7: tREC 2-125 ms. */
DS_NV(ds1225ab, "DS1225AB", 0x2000, 125000, "Memory_Datasheets/40/DS1225AB.pdf p.2",
      "Memory_Datasheets/40/DS1225AB.pdf p.2, p.3, p.7", PINOUT_DS1225AB)
/* Memory_Datasheets/40/DS1225Y.pdf (021998). p.2: "write protects at
 * 4.25 nominal". p.3: VCC 4.5-5.5 V, VTP typ 4.25 V; any pin -0.3 to +7.0
 * V. p.6: tREC max 2 ms. */
DS_NV(ds1225y, "DS1225Y", 0x2000, 2000, "Memory_Datasheets/40/DS1225Y.pdf p.2",
      "Memory_Datasheets/40/DS1225Y.pdf p.2, p.3, p.6", PINOUT_DS1225Y)
/* Memory_Datasheets/40/DS1230AB.pdf (DS1230Y/AB, 111899). p.2: 32,768 x
 * 8; "write protects by 4.5 volts". p.3: AB VCC 4.75-5.25 V, VTP 4.50-4.75
 * V; Y VCC 4.5-5.5 V, VTP 4.25-4.5 V; any pin -0.3 to +7.0 V. p.8: tREC
 * 2-125 ms. */
DS_NV(ds1230ab, "DS1230AB", 0x8000, 125000, "Memory_Datasheets/40/DS1230AB.pdf p.2",
      "Memory_Datasheets/40/DS1230AB.pdf p.2, p.3, p.8", PINOUT_DS1230AB)
DS_NV(ds1230y, "DS1230Y", 0x8000, 125000, "Memory_Datasheets/40/DS1230AB.pdf p.2",
      "Memory_Datasheets/40/DS1230AB.pdf p.2, p.3, p.8", PINOUT_DS1230AB)
/* Memory_Datasheets/46/DS1249Y-AB.pdf (021998). p.1: 262,144 x 8; pin 1
 * NC. p.2: the write starts at the later fall of CE or WE; AB "write
 * protects by 4.5 volts", Y "by 4.25 volts". p.3: VTP 4.50-4.75 V (AB),
 * 4.25-4.50 V (Y); any pin -0.3 to +7.0 V. p.7: tREC 125 ms. */
DS_NV(ds1249ab, "DS1249AB", 0x40000, 125000, "Memory_Datasheets/46/DS1249Y-AB.pdf p.2",
      "Memory_Datasheets/46/DS1249Y-AB.pdf p.2, p.3, p.7", PINOUT_DS1249AB)
DS_NV(ds1249y, "DS1249Y", 0x40000, 125000, "Memory_Datasheets/46/DS1249Y-AB.pdf p.2",
      "Memory_Datasheets/46/DS1249Y-AB.pdf p.2, p.3, p.7", PINOUT_DS1249AB)
/* Memory_Datasheets/46/DS1250Y-AB.pdf. p.1: A18 on pin 1. p.2: 524,288 x
 * 8; the write starts at the later fall of CE or WE; AB "write protects by
 * 4.5 volts", Y by 4.25 volts. p.3: VTP 4.50-4.75 V (AB), 4.25-4.5 V (Y);
 * any pin -0.3 to +7.0 V. p.7: tREC 2-125 ms. */
DS_NV(ds1250ab, "DS1250AB", 0x80000, 125000, "Memory_Datasheets/46/DS1250Y-AB.pdf p.2",
      "Memory_Datasheets/46/DS1250Y-AB.pdf p.2, p.3, p.7", PINOUT_DS1250AB)
DS_NV(ds1250y, "DS1250Y", 0x80000, 125000, "Memory_Datasheets/46/DS1250Y-AB.pdf p.2",
      "Memory_Datasheets/46/DS1250Y-AB.pdf p.2, p.3, p.7", PINOUT_DS1250AB)

/* Memory_Datasheets/40/DS1230W.pdf (3.3 V, 111899). p.2: "write protects
 * by 2.8 volts". p.3: VCC 3.0-3.6 V, VTP 2.8-3.0 V; any pin -0.3 to +4.6
 * V. p.7: tREC max 125 ms. */
inline const SramSpec& ds1230w() {
    static SramSpec s = [] {
        SramSpec e = nv_sram("DS1230W", 0x8000, 125000, "Memory_Datasheets/40/DS1230W.pdf p.2",
                             "Memory_Datasheets/40/DS1230W.pdf p.2, p.3, p.7");
        e.truth = ds12_truth("Memory_Datasheets/40/DS1230W.pdf p.2 READ MODE, WRITE MODE");
        e.pinout = PINOUT_DS1230W();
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
#define BQ_NV(fn, part, size, path, pw, po, pv, pt, pins)                                            \
    inline const SramSpec& fn() {                                                                    \
        static SramSpec s = [] {                                                                     \
            SramSpec e = nv_sram(part, size, 120000, path " " pw ", " po, path " p.2, " pv ", " pt); \
            e.wpt_us = 150;                                                                          \
            e.truth = bq_truth(path " " pw " Truth Table");                                          \
            e.pinout = pins();                                                                       \
            return e;                                                                                \
        }();                                                                                         \
        return s;                                                                                    \
    }

BQ_NV(bq4010, "BQ4010", 0x2000, "Memory_Datasheets/40/BQ4010.pdf", "p.2", "p.6", "p.3", "p.8", PINOUT_BQ4010)
BQ_NV(bq4010y, "BQ4010Y", 0x2000, "Memory_Datasheets/40/BQ4010.pdf", "p.2", "p.6", "p.3", "p.8", PINOUT_BQ4010)
BQ_NV(bq4011, "BQ4011", 0x8000, "Memory_Datasheets/40/BQ4011.pdf", "p.2", "p.6", "p.3", "p.8", PINOUT_BQ4011)
BQ_NV(bq4011y, "BQ4011Y", 0x8000, "Memory_Datasheets/40/BQ4011.pdf", "p.2", "p.6", "p.3", "p.8", PINOUT_BQ4011)
BQ_NV(bq4013, "BQ4013", 0x20000, "Memory_Datasheets/40/BQ4013.pdf", "p.3", "p.7", "p.4", "p.9", PINOUT_BQ4013)
BQ_NV(bq4013y, "BQ4013Y", 0x20000, "Memory_Datasheets/40/BQ4013.pdf", "p.3", "p.7", "p.4", "p.9", PINOUT_BQ4013)
BQ_NV(bq4014, "BQ4014", 0x40000, "Memory_Datasheets/40/BQ4014.pdf", "p.2", "p.6", "p.3", "p.8", PINOUT_BQ4014)
BQ_NV(bq4014y, "BQ4014Y", 0x40000, "Memory_Datasheets/40/BQ4014.pdf", "p.2", "p.6", "p.3", "p.8", PINOUT_BQ4014)
/* Memory_Datasheets/46/BQ4015.pdf. p.1: 524,288 x 8; A18 on pin 1. p.2:
 * the power-fail text, tCER 120 ms max. p.3: the truth table; VCC -0.3 to
 * 7.0 V. p.4: VPFD 4.55-4.75 V (bq4015), 4.30-4.50 V (bq4015Y). p.7: a
 * write begins at the later fall of CE or WE. p.9: tCER 40-120 ms, tWPT
 * 40-150 us. */
BQ_NV(bq4015y, "BQ4015Y", 0x80000, "Memory_Datasheets/46/BQ4015.pdf", "p.3", "p.7", "p.4", "p.9", PINOUT_BQ4015)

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

inline SramSpec m48t(const char* part, uint32_t size, uint32_t trec_us, const char* cite_write, const char* cite_pf,
                     const char* cite_clock, ClockSpec clock, const TruthTable& truth, const Pinout& pinout) {
    SramSpec e = sram_spec();
    e.part = part;
    e.size = size;
    e.cite_write = cite_write;
    e.power_fail = true;
    e.trec_us = trec_us;
    e.cite_pf = cite_pf;
    e.clock = clock;
    e.cite_clock = cite_clock;
    e.truth = truth;
    e.pinout = pinout;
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
    static SramSpec s = m48t("M48T02", 0x800, 2000, "Memory_Datasheets/39/M48T02.pdf p.8",
                             "Memory_Datasheets/39/M48T02.pdf p.6, p.11", "Memory_Datasheets/39/M48T02.pdf p.12-13",
                             m48t_clock(ClockSpec::FT_DQ0, 0xB8, false, false, true, 8),
                             m48t_truth("Memory_Datasheets/39/M48T02.pdf p.6 Table 6. Operating Modes"),
                             PINOUT_M48T02());
    return s;
}
inline const SramSpec& m48t12() {
    static SramSpec s = m48t("M48T12", 0x800, 2000, "Memory_Datasheets/39/M48T02.pdf p.8",
                             "Memory_Datasheets/39/M48T02.pdf p.6, p.11", "Memory_Datasheets/39/M48T02.pdf p.12-13",
                             m48t_clock(ClockSpec::FT_DQ0, 0xB8, false, false, true, 8),
                             m48t_truth("Memory_Datasheets/39/M48T02.pdf p.6 Table 6. Operating Modes"),
                             PINOUT_M48T02());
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
/* p.8 Table 6. Operating Modes (Mode, VCC, E1, E2, G, W). The second READ
 * row (G VIH) has DQ0-DQ7 High Z. The two last "Deselect" rows (VCC from
 * VSO to VPFD (min), and at or below VSO) are VCC off, as in m48t_truth. */
inline TruthTable m48t08_truth() {
    return {"Memory_Datasheets/39/M48T08.pdf p.8 Table 6. Operating Modes",
            {
                sram_row2("Deselect", T::H, T::X, T::X, T::X, Mode::STANDBY),
                sram_row2("Deselect", T::X, T::L, T::X, T::X, Mode::STANDBY),
                sram_row2("WRITE", T::L, T::H, T::X, T::L, Mode::WRITE),
                sram_row2("READ", T::L, T::H, T::L, T::H, Mode::READ),
                sram_row2("READ (DQ High Z)", T::L, T::H, T::H, T::H, Mode::OUTPUT_DISABLE),
                sram_row_vcc_off("Deselect (VCC VSO to VPFD (min))", Mode::STANDBY),
                sram_row_vcc_off("Deselect (VCC <= VSO)", Mode::STANDBY),
            }};
}

inline SramSpec m48t08_spec(const char* part) {
    SramSpec e = m48t(part, 0x2000, 1000, "Memory_Datasheets/39/M48T08.pdf p.11",
                      "Memory_Datasheets/39/M48T08.pdf p.14, p.15", "Memory_Datasheets/39/M48T08.pdf p.16-17",
                      m48t_clock(ClockSpec::FT_DQ0, 0xB8, false, false, false, 8), m48t08_truth(), PINOUT_M48T08());
    e.wpt_us = 40;
    e.cite_od = "Memory_Datasheets/39/M48T08.pdf p.4, p.14";
    return e;
}
inline const SramSpec& m48t08() {
    static SramSpec s = m48t08_spec("M48T08");
    return s;
}
inline const SramSpec& m48t18() {
    static SramSpec s = m48t08_spec("M48T18");
    return s;
}

/* Memory_Datasheets/39/M48T35.pdf (M48T35, M48T35Y; October 1998). p.4:
 * the clock at 7FF8h-7FFFh; VPFD 4.5-4.75 V (M48T35), 4.2-4.5 V (35Y).
 * p.5: tREC 40-200 ms. p.9: Table 11, FT "Must be set to '0' upon power".
 * p.11: FT toggles DQ0 at 512 Hz; "The FT bit is automatically Reset on
 * power-up". p.13: VCC 4.75-5.5 V (M48T35), 4.5-5.5 V (35Y). p.2: -0.3 to
 * 7 V. */
inline SramSpec m48t35_spec(const char* part) {
    return m48t(part, 0x8000, 200000, "Memory_Datasheets/39/M48T35.pdf p.9",
                "Memory_Datasheets/39/M48T35.pdf p.4, p.5", "Memory_Datasheets/39/M48T35.pdf p.9, p.11",
                m48t_clock(ClockSpec::FT_DQ0, 0xB8, false, true, false, 8),
                m48t_truth("Memory_Datasheets/39/M48T35.pdf p.2 Table 3. Operating Modes"), PINOUT_M48T35());
}
inline const SramSpec& m48t35() {
    static SramSpec s = m48t35_spec("M48T35");
    return s;
}
inline const SramSpec& m48t35y() {
    static SramSpec s = m48t35_spec("M48T35Y");
    return s;
}

/* Memory_Datasheets/47/M48T35AY.pdf (M48T35AY, M48T35AV). p.5 Figure 4:
 * the DIP pinout. p.7: VCC 4.5-5.5 V (AY). p.9 Table 6: the operating
 * modes. p.11: the write starts at the later fall of W or E. p.13: with a
 * battery below about 2.5 V the BOK flag blocks the first write after
 * power-up; write protection continues until VPFD (min) plus tREC (min),
 * and RAM operation resumes tREC after VCC exceeds VPFD (max). p.14 Table
 * 10: VPFD 4.2-4.5 V (AY), tREC 40-200 ms. p.15 Table 11: the clock at
 * 7FF8h-7FFFh, day D7 and D3 "0", FT, CEB and CB; CB toggles at the turn
 * of the century when CEB = 1; "The WRITE Bit does not need to be set to
 * write to CEB". p.16: FT toggles DQ0 at 512 Hz; "Reset on power-down". */
inline const SramSpec& m48t35ay() {
    static SramSpec s = [] {
        ClockSpec c = m48t_clock(ClockSpec::FT_DQ0, 0x88, false, true, true, 8);
        c.century = true;
        return m48t("M48T35AY", 0x8000, 200000, "Memory_Datasheets/47/M48T35AY.pdf p.11",
                    "Memory_Datasheets/47/M48T35AY.pdf p.13, p.14", "Memory_Datasheets/47/M48T35AY.pdf p.13, p.15-16",
                    c, m48t_truth("Memory_Datasheets/47/M48T35AY.pdf p.9 Table 6. Operating Modes"),
                    PINOUT_M48T35AY());
    }();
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
inline SramSpec m48t59_spec(const char* part) {
    SramSpec e = m48t(part, 0x2000, 200000, "Memory_Datasheets/39/M48T59.pdf p.9",
                      "Memory_Datasheets/39/M48T59.pdf p.4, p.5", "Memory_Datasheets/39/M48T59.pdf p.9, p.12-13",
                      m48t_clock(ClockSpec::FT_PIN, 0xB8, true, true, false, 16),
                      m48t_truth("Memory_Datasheets/39/M48T59.pdf p.2 Table 3. Operating Modes"), PINOUT_M48T59());
    e.cite_od = "Memory_Datasheets/39/M48T59.pdf p.2, p.12";
    e.rst_out = true;
    e.rst_pulse_us = 40000;
    return e;
}
inline const SramSpec& m48t59() {
    static SramSpec s = m48t59_spec("M48T59");
    return s;
}
inline const SramSpec& m48t59y() {
    static SramSpec s = m48t59_spec("M48T59Y");
    return s;
}

/* Memory_Datasheets/39/M48T128Y.pdf (M48T128Y, M48T128V; Rev. 3.0). p.4:
 * VIO -0.3 to 7 V; VCC -0.3 to 7 V (Y), -0.3 to 4.6 V (V). p.5: VCC
 * 4.5-5.5 V (Y), 3.0-3.6 V (V). p.6: the clock control register is
 * 1FFF8h. p.10: tREC 40-200 ms. p.11: VPFD 4.1-4.5 V (Y), 2.7-3.0 V (V);
 * ST at D7 of 1FFF9h. p.12: Table 11 (FT is in the map; no page describes
 * it). */
inline SramSpec m48t128_spec(const char* part) {
    SramSpec e = m48t(part, 0x20000, 200000, "Memory_Datasheets/39/M48T128Y.pdf p.8",
                      "Memory_Datasheets/39/M48T128Y.pdf p.10, p.11",
                      "Memory_Datasheets/39/M48T128Y.pdf p.6, p.11-12",
                      m48t_clock(ClockSpec::FT_NO_FUNCTION, 0xB8, false, false, false, 8),
                      m48t_truth("Memory_Datasheets/39/M48T128Y.pdf p.6 Table 6. Operating Modes"),
                      PINOUT_M48T128Y());
    return e;
}
inline const SramSpec& m48t128y() {
    static SramSpec s = m48t128_spec("M48T128Y");
    return s;
}
inline const SramSpec& m48t128v() {
    static SramSpec s = m48t128_spec("M48T128V");
    return s;
}

/* Memory_Datasheets/47/M48T129Y.pdf (M48T129Y, M48T129V; Doc ID 5710 Rev
 * 5). p.5 Table 1: RST and IRQ/FT are open-drain outputs. p.6 Figure 2:
 * RST on pin 1, IRQ/FT on pin 30. p.7 Table 2: the operating modes. p.10:
 * the write starts at the later fall of W or E. p.11: deselect continues
 * for tREC after VCC reaches VPFD (max). p.12: 16 registers; W to 0
 * transfers the time registers; upon power-up W and R are reset to '0'.
 * p.13 Table 5: the register map (1FFF0h-1FFFFh; RPT5 is D6 of the alarm
 * date, the alarm month is in 1FFF6h). p.14: the FT output on IRQ/FT. p.16
 * Table 6: the alarm repeat modes; AF and IRQ/FT are cleared by a read of
 * the flags register. p.17-18: the watchdog (the RST pulse is 40-200 ms),
 * the power-on reset (RST low for tREC after VCC passes VPFD (max)), BL
 * below 2.5 V and the power-on defaults (WDS, BMB, RB, AFE, ABE, W, R,
 * FT). p.20: VCC -0.3 to 7.0 V (Y). p.23: tREC 40-200 ms. The model keeps
 * the century register (1FFF1h) as a byte that does not count. The 32-pin
 * module has no WDI pin (p.6 Figure 2). */
inline SramSpec m48t129_spec(const char* part) {
    ClockSpec c = m48t_clock(ClockSpec::FT_PIN, 0xB8, true, true, false, 16);
    c.alarm_month = true;
    SramSpec e = m48t(part, 0x20000, 200000, "Memory_Datasheets/47/M48T129Y.pdf p.10",
                      "Memory_Datasheets/47/M48T129Y.pdf p.11, p.18, p.23",
                      "Memory_Datasheets/47/M48T129Y.pdf p.12-14, p.16-18", c,
                      m48t_truth("Memory_Datasheets/47/M48T129Y.pdf p.7 Table 2. Operating modes"),
                      PINOUT_M48T129Y());
    e.cite_od = "Memory_Datasheets/47/M48T129Y.pdf p.5 Table 1, p.14, p.18";
    e.rst_out = true;
    e.rst_pulse_us = 40000;
    return e;
}
inline const SramSpec& m48t129y() {
    static SramSpec s = m48t129_spec("M48T129Y");
    return s;
}

/* Memory_Datasheets/39/M48T512Y.pdf (M48T512Y, M48T512V; May 2002). p.3:
 * A18 on pin 1, A17 on pin 30. p.4: VIO -0.3 to VCC +0.3 V; VCC -0.3 to
 * 7.0 V (Y), -0.3 to 4.6 V (V). p.5: VCC 4.5-5.5 V (Y), 3.0-3.6 V (V). p.6:
 * the clock at 7FFF8h. p.10: tREC 40-200 ms. p.11: VPFD 4.2-4.5 V (Y),
 * 2.7-3.0 V (V); "Upon power-up, both the WRITE Bit and the READ Bit will
 * be reset to '0'". p.12: Table 11, the day register has no FT bit. */
inline SramSpec m48t512_spec(const char* part) {
    SramSpec e = m48t(part, 0x80000, 200000, "Memory_Datasheets/39/M48T512Y.pdf p.8",
                      "Memory_Datasheets/39/M48T512Y.pdf p.10, p.11",
                      "Memory_Datasheets/39/M48T512Y.pdf p.6, p.11-12",
                      m48t_clock(ClockSpec::FT_NONE, 0xF8, true, false, false, 8),
                      m48t_truth("Memory_Datasheets/39/M48T512Y.pdf p.6 Table 6. Operating Modes"),
                      PINOUT_M48T512Y());
    return e;
}
inline const SramSpec& m48t512y() {
    static SramSpec s = m48t512_spec("M48T512Y");
    return s;
}
inline const SramSpec& m48t512v() {
    static SramSpec s = m48t512_spec("M48T512V");
    return s;
}

/* ------------------------------------------------- M48Z ZEROPOWER */

/* A ZEROPOWER NV SRAM: no clock. The part write-protects tWP (tWPT) after
 * VCC falls below VPFD and stays deselected for tER (tREC) after VCC is
 * back. The model protects at the tWP max and recovers at the tER max. */
inline SramSpec m48z(const char* part, uint32_t size, uint32_t wpt_us, uint32_t trec_us, const char* cite_write,
                     const char* cite_pf, const TruthTable& truth, const Pinout& pinout) {
    SramSpec e = nv_sram(part, size, trec_us, cite_write, cite_pf);
    e.wpt_us = wpt_us;
    e.truth = truth;
    e.pinout = pinout;
    return e;
}

/* Memory_Datasheets/47/M48Z128.pdf (M48Z128, M48Z128Y; Doc ID 2426 Rev
 * 6). p.6 Figure 2: pins 1 and 30 NC. p.7 Table 2: the operating modes.
 * p.9: the write starts at the later fall of W or E. p.10: write protection
 * tWP after VCC falls below VPFD; it continues for tER after VCC reaches
 * VPFD. p.12: VCC -0.3 to 7.0 V. p.15: tWP 40-150 us, tER 40-120 ms;
 * VPFD 4.5-4.75 V (M48Z128), 4.2-4.5 V (Y). */
inline const SramSpec& m48z128y() {
    static SramSpec s = m48z("M48Z128Y", 0x20000, 150, 120000, "Memory_Datasheets/47/M48Z128.pdf p.9",
                             "Memory_Datasheets/47/M48Z128.pdf p.10, p.15",
                             m48t_truth("Memory_Datasheets/47/M48Z128.pdf p.7 Table 2. Operating modes"),
                             PINOUT_M48Z128());
    return s;
}

/* Memory_Datasheets/47/M48Z129Y.pdf (M48Z129Y, M48Z129V). p.4 Table 1:
 * RST and BL are open-drain outputs; Figure 3: RST on pin 1, BL on pin 30.
 * p.5 Table 2: the operating modes. p.7: the write starts at the later fall
 * of W or E. p.9: write protection when VCC falls between VPFD (max) and
 * VPFD (min); deselect continues for tREC after VCC reaches VPFD (max).
 * p.10: VCC -0.3 to 7 V. p.12: tWPT 40-150 us (Y); tREC (VPFD (max) to
 * RST high) 40-200 ms; VPFD 4.2-4.5 V (Y). The model holds BL low at a
 * power-up with a low battery. */
inline const SramSpec& m48z129y() {
    static SramSpec s = [] {
        SramSpec e = m48z("M48Z129Y", 0x20000, 150, 200000, "Memory_Datasheets/47/M48Z129Y.pdf p.7",
                          "Memory_Datasheets/47/M48Z129Y.pdf p.9, p.12",
                          m48t_truth("Memory_Datasheets/47/M48Z129Y.pdf p.5 Table 2. Operating Modes"),
                          PINOUT_M48Z129Y());
        e.cite_od = "Memory_Datasheets/47/M48Z129Y.pdf p.4 Table 1";
        e.rst_out = true;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/M48Z512.pdf (M48Z512, M48Z512Y; SGS-Thomson July
 * 1994, a scan). p.2: Figure 2, A18 on pin 1, A17 on pin 30; Table 2, VCC
 * -0.3 to 7 V; Table 3, the operating modes. p.3: the write starts at the
 * later fall of W or E. p.4: VPFD 4.5-4.75 V (M48Z512), 4.2-4.5 V (Y).
 * p.5: tWP 40-150 us, tER 40-120 ms. p.7: write protection tWP after VCC
 * falls below VPFD; it continues for tER after VCC reaches VPFD. */
inline const SramSpec& m48z512y() {
    static SramSpec s = m48z("M48Z512Y", 0x80000, 150, 120000, "Memory_Datasheets/47/M48Z512.pdf p.3",
                             "Memory_Datasheets/47/M48Z512.pdf p.5, p.7",
                             m48t_truth("Memory_Datasheets/47/M48Z512.pdf p.2 Table 3. Operating Modes"),
                             PINOUT_M48Z512());
    return s;
}

/* Memory_Datasheets/47/M48Z35AY.pdf (M48Z35AY, M48Z35AV). p.4 Figure 4:
 * the DIP pinout. p.6: VCC 4.5-5.5 V (AY). p.7 Table 6: the operating
 * modes. p.10: the write starts at the later fall of W or E. p.12: with a
 * battery below about 2.5 V the BOK flag blocks the first write after
 * power-up; write protection continues until VPFD (min) plus tREC (min),
 * and RAM operation resumes tREC after VCC exceeds VPFD (max). p.13 Table
 * 10: VPFD 4.2-4.5 V (AY), tREC 40-200 ms. The data sheet gives no delay
 * from VPFD to the write protection. */
inline const SramSpec& m48z35ay() {
    static SramSpec s = [] {
        SramSpec e = m48z("M48Z35AY", 0x8000, 0, 200000, "Memory_Datasheets/47/M48Z35AY.pdf p.10",
                          "Memory_Datasheets/47/M48Z35AY.pdf p.12, p.13",
                          m48t_truth("Memory_Datasheets/47/M48Z35AY.pdf p.7 Table 6. Operating Modes"),
                          PINOUT_M48Z35AY());
        e.clock.bok = true;
        e.cite_clock = "Memory_Datasheets/47/M48Z35AY.pdf p.12";
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/M48Z35V.pdf (M48Z35, M48Z35Y, M48Z35V). p.2 Figure
 * 2A: the DIP pinout; Table 2: VCC -0.3 to 7 V. p.3 Table 3: the operating
 * modes; VCC 3.0-3.6 V (M48Z35V). p.4: the write starts at the later fall
 * of W or E. p.5 Table 7: VPFD 2.7-3.0 V (M48Z35V). p.6 Table 8: tREC
 * 40-200 ms. p.8: write protection continues until VPFD (min) plus tREC
 * (min), and RAM operation resumes tREC after VCC exceeds VPFD (max). The
 * data sheet gives no delay from VPFD to the write protection. */
inline const SramSpec& m48z35v() {
    static SramSpec s = m48z("M48Z35V", 0x8000, 0, 200000, "Memory_Datasheets/47/M48Z35V.pdf p.4",
                             "Memory_Datasheets/47/M48Z35V.pdf p.6, p.8",
                             m48t_truth("Memory_Datasheets/47/M48Z35V.pdf p.3 Table 3. Operating Modes"),
                             PINOUT_M48Z35V());
    return s;
}

/* Memory_Datasheets/47/M48Z08Y.pdf (M48Z08, M48Z18, M48Z08Y). p.4 Figure
 * 4: pins 1 and 26 NC. p.5: VCC -0.3 to 7 V. p.6: VCC 4.5-5.5 V (Z08Y).
 * p.7 Table 6: the operating modes. p.9: the write starts at the later fall
 * of W or E. p.11: write protection continues until VPFD (min) plus tREC
 * (min), and RAM operation resumes tREC after VCC exceeds VPFD (max).
 * p.12 Table 9: tREC 2 ms (min); VPFD 4.2-4.5 V (Z08Y). The data sheet gives
 * no delay from VPFD to the write protection. */
inline const SramSpec& m48z08y() {
    static SramSpec s = m48z("M48Z08Y", 0x2000, 0, 2000, "Memory_Datasheets/47/M48Z08Y.pdf p.9",
                             "Memory_Datasheets/47/M48Z08Y.pdf p.11, p.12",
                             m48t_truth("Memory_Datasheets/47/M48Z08Y.pdf p.7 Table 6. Operating Modes"),
                             PINOUT_M48Z08Y());
    return s;
}

/* Memory_Datasheets/47/M48Z59.pdf (M48Z59, M48Z59Y). p.1: RST is an open
 * drain output. p.2 Figure 2A: RST on pin 1, E2 (active high) on pin 26;
 * Table 3, the operating modes (Mode, VCC, E1, E2, G, W). p.4 Table 7: VPFD
 * 4.5-4.75 V (M48Z59), 4.2-4.5 V (59Y). p.5 Table 8: tREC (VPFD (max) to
 * RST high) 40-200 ms. p.9: the write starts at the later fall of W or E1,
 * or the rise of E2; RST is low for 40 to 200 ms after VCC passes VPFD; the
 * part is write protected below VPFD (min). The data sheet gives no delay
 * from VPFD to the write protection. The suite sets the bus lines of E2 and
 * RST. */
inline TruthTable m48z59_truth() {
    return {"Memory_Datasheets/47/M48Z59.pdf p.2 Table 3. Operating Modes",
            {
                sram_row2("Deselect", T::H, T::X, T::X, T::X, Mode::STANDBY),
                sram_row2("Deselect", T::X, T::L, T::X, T::X, Mode::STANDBY),
                sram_row2("Write", T::L, T::H, T::X, T::L, Mode::WRITE),
                sram_row2("Read", T::L, T::H, T::L, T::H, Mode::READ),
                sram_row2("Read (DQ High Z)", T::L, T::H, T::H, T::H, Mode::OUTPUT_DISABLE),
                sram_row_vcc_off("Deselect (VCC VSO to VPFD (min))", Mode::STANDBY),
                sram_row_vcc_off("Deselect (VCC <= VSO)", Mode::STANDBY),
            }};
}
inline SramSpec m48z59_spec(const char* part) {
    SramSpec e = m48z(part, 0x2000, 0, 200000, "Memory_Datasheets/47/M48Z59.pdf p.9",
                      "Memory_Datasheets/47/M48Z59.pdf p.5, p.9", m48z59_truth(), PINOUT_M48Z59());
    e.cite_od = "Memory_Datasheets/47/M48Z59.pdf p.1, p.9";
    e.rst_out = true;
    return e;
}
inline const SramSpec& m48z59() {
    static SramSpec s = m48z59_spec("M48Z59");
    return s;
}
inline const SramSpec& m48z59y() {
    static SramSpec s = m48z59_spec("M48Z59Y");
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
        e.size = 0x200;
        e.latch_address = true;
        e.inhibit = true;
        e.ce_low_max_us = 10;
        e.cite_ce_low = "Memory_Datasheets/40/FM1208.pdf p.6";
        e.oe_low_write_not_allowed = true;
        e.cite_oe_write = "Memory_Datasheets/40/FM1208.pdf p.3";
        e.refresh_us = 1000;
        e.cite_dnv = "Memory_Datasheets/40/FM1208.pdf p.3, p.7-8";
        e.pinout = PINOUT_FM1208();
        /* p.3 Mode Selection (CE, D/NV, WE, OE, Status). D/NV is the aux
         * column. */
        e.truth = {"Memory_Datasheets/40/FM1208.pdf p.3 Mode Selection",
                   {
                       {"Chip Not Selected", T::H, T::X, T::X, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY,
                        Pulse::NONE},
                       {"Not Allowed", T::L, T::L, T::L, T::X, T::X, T::X, T::X, T::X, Mode::NOT_ALLOWED,
                        Pulse::NONE},
                       {"Nonvolatile Write", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::L, Mode::WRITE, Pulse::NONE},
                       {"Nonvolatile Read/Conversion", T::L, T::L, T::H, T::X, T::X, T::X, T::X, T::L, Mode::READ,
                        Pulse::NONE},
                       {"Nonvolatile Conversion", T::L, T::H, T::H, T::X, T::X, T::X, T::X, T::L,
                        Mode::OUTPUT_DISABLE, Pulse::NONE},
                       {"Dynamic Write", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::H, Mode::WRITE, Pulse::NONE},
                       {"Dynamic Read/Refresh", T::L, T::L, T::H, T::X, T::X, T::X, T::X, T::H, Mode::READ,
                        Pulse::NONE},
                       {"Dynamic Refresh", T::L, T::H, T::H, T::X, T::X, T::X, T::X, T::H, Mode::OUTPUT_DISABLE,
                        Pulse::NONE},
                   }};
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
/* FM1608.pdf p.2 and FM1808.pdf p.2 Functional Truth Table (/CE, /WE,
 * /OE). "Latch Address" is the fall of /CE ("!") with /WE and /OE X. The
 * cycle after the fall is the one that the other rows give: a write with
 * /WE L (Write: L L X), a read with /WE H and /OE L (Read: L H L), and with
 * /OE H the DQ pins are tri-stated (p.2 /OE pin description). The printed
 * row (X on /WE and /OE) has no single mode. Also the Read and Write rows
 * cover its levels and take precedence (truth_table.h), and they do not
 * pulse /CE: the cycles that start at the fall of /CE would not run. */
inline TruthTable fram_truth(const char* cite) {
    return {cite,
            {
                sram_row("Standby/Precharge", T::H, T::X, T::X, Mode::STANDBY),
                sram_row("Latch Address (/WE L)", T::L, T::X, T::L, Mode::WRITE, Pulse::CE),
                sram_row("Latch Address (/WE H, /OE L)", T::L, T::L, T::H, Mode::READ, Pulse::CE),
                sram_row("Latch Address (/WE H, /OE H)", T::L, T::H, T::H, Mode::OUTPUT_DISABLE, Pulse::CE),
                sram_row("Read", T::L, T::L, T::H, Mode::READ),
                sram_row("Write", T::L, T::X, T::L, Mode::WRITE),
            }};
}

inline SramSpec fram(const char* part, uint32_t size) {
    SramSpec e = sram_spec();
    e.part = part;
    e.size = size;
    e.latch_address = true;
    e.ce_low_max_us = 10;
    e.power_off_us = 1;
    return e;
}
inline const SramSpec& fm1608() {
    static SramSpec s = [] {
        SramSpec e = fram("FM1608", 0x2000);
        e.cite_write = "Memory_Datasheets/40/FM1608.pdf p.2-3";
        e.cite_ce_low = "Memory_Datasheets/40/FM1608.pdf p.4, p.8";
        e.cite_power_cycle = "Memory_Datasheets/40/FM1608.pdf p.8";
        e.truth = fram_truth("Memory_Datasheets/40/FM1608.pdf p.2 Functional Truth Table");
        e.pinout = PINOUT_FM1608();
        return e;
    }();
    return s;
}
inline const SramSpec& fm1808() {
    static SramSpec s = [] {
        SramSpec e = fram("FM1808", 0x8000);
        e.cite_write = "Memory_Datasheets/40/FM1808.pdf p.2-3";
        e.cite_ce_low = "Memory_Datasheets/40/FM1808.pdf p.4, p.8";
        e.cite_power_cycle = "Memory_Datasheets/40/FM1808.pdf p.8";
        e.truth = fram_truth("Memory_Datasheets/40/FM1808.pdf p.2 Functional Truth Table");
        e.pinout = PINOUT_FM1808();
        return e;
    }();
    return s;
}

}  // namespace ds
