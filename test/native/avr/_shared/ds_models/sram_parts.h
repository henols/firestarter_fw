/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The SRAM and F-RAM parts of the datasheet tests (protocols 0x0E, 0x27,
 * 0x28, 0x29), for the model of sram.h. Each spec cites its datasheet page.
 *
 * FEATURE MATRIX. A row is a function of the part, its pages, the rule keys of
 * the model, the self-tests (test_ds_models/sram.cpp) and the firmware tests
 * (test_ds_sram). "-" in the last column: not used by the firmware.
 *
 * HM6264A (HM6264A.pdf)
 *   Function                    Pages        Keys                     Self-tests                            Firmware tests
 *   Read                        p.3, p.5     -                        hm6264a_read                          test_hm6264a_write_then_read
 *   Read follows the address    p.1, p.5 tOH -                        hm6264a_read_follows_the_address      test_hm6264a_ram_test_passes_on_a_good_part
 *   Write, /CE-controlled       p.3, p.8     address_change_in_write  hm6264a_ce_controlled_write           test_hm6264a_write_then_read
 *   Write, /WE-controlled       p.3, p.7     address_change_in_write  hm6264a_we_controlled_write           test_hm6264a_write_then_read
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
 * Faults: sram_stuck_bit and sram_open_address_line (the RAM test suite).
 * Each key has a negative self-test (sram.cpp, sram_rule_*).
 *
 * Not in the datasheet, so not a rule:
 *   HM6264A: what an address change in a write does (the model writes the
 *   first address; the rule address_change_in_write comes from tAW and tWR).
 *   FM16W08: the maximum /CE low time (p.4 names it, with no value), and a
 *   second /WE pulse in one /CE low period (the model writes the latched
 *   address again).
 *
 * Not modelled: data retention at low VCC (HM6264A p.9) and the power-up
 * times (FM16W08 p.12). The socket keeps VCC at 5 V.
 */

#pragma once

#include "sram.h"

namespace ds {

inline const SramSpec& hm6264a() {
    static SramSpec s = [] {
        SramSpec e{};
        e.part = "HM6264A";
        e.cite_write = "HM6264A.pdf p.6, p.8 notes 3-4";
        e.cite_abs = "HM6264A.pdf p.3";
        e.size = 0x2000;
        e.cs2_line = -1;              /* the suite sets the bus line of pin 26 */
        e.latch_address = false;      /* p.1: no clock or timing strobe */
        e.abs_max_mv = 7000;          /* p.3: terminal voltage */
        return e;
    }();
    return s;
}

inline const SramSpec& fm16w08() {
    static SramSpec s = [] {
        SramSpec e{};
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

}  // namespace ds
