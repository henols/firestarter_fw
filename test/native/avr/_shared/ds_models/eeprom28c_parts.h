/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The specs of the 28C EEPROM model (eeprom28c.h), one for each part, and the
 * feature matrix of each part. The firmware suite (test_ds_eeprom28c) and the
 * self-tests (test_ds_models/eeprom28c.cpp) use the same specs.
 *
 * The PDFs are in firestarter_app/datasheets/. A value is the datasheet
 * value. No value is chosen to match the firmware.
 *
 * FEATURE MATRIX. A row is a function of the part, its pages, the rule keys of
 * the model (eeprom28c.h), the reference self-test (test_ds_models/
 * eeprom28c.cpp, without "test_") and the firmware test (test_ds_eeprom28c,
 * without "test_"). "-" means: the firmware does not use the function. Each
 * rule key also has a negative self-test.
 *
 * AT28C256 (Microchip DS20006386B, 32 KB, 64-byte page)
 *   Read (CE L, OE L, WE H)    p.10, p.11 T6-1     socket      at28c256_read           all writes (verify)
 *   Byte write, WE or CE controlled
 *                              p.10, p.13-14       t_wc_write  at28c256_byte_write_we_controlled
 *                                                              at28c256_byte_write_ce_controlled
 *                                                                                      all writes
 *   Page write (1-64 bytes, A6-A14, t_BLC 150 us, t_WC 10 ms)
 *                              p.10, p.14 T6-4, p.15 page_leave at28c256_page_write    at28c256_*write*
 *   Write inhibit (OE L, CE H or WE H)
 *                              p.10, p.11 T6-1     socket      at28c256_write_inhibit_with_oe_low -
 *   DATA polling (I/O7)        p.10, p.19          -           at28c256_data_polling   all writes
 *   Toggle bit (I/O6, on OE or CE)
 *                              p.10, p.19-20       -           at28c256_toggle_bit     sdp_unlock_disables_protection
 *   SDP enable + data (AA/55/A0)
 *                              p.10, p.16          -           at28c256_sdp_enable_with_data
 *                                                                                      sdp_lock_enables_protection
 *   SDP enable with no data    p.16 note 2         -           at28c256_sdp_enable_without_data
 *                                                                                      sdp_lock_enables_protection
 *   Write with SDP on, no prefix: timers, no data
 *                              p.11                -           at28c256_protected_write_stores_nothing -
 *   Write with SDP on and the prefix
 *                              p.10, p.18          -           at28c256_protected_write_with_the_prefix -
 *   SDP disable + data         p.17 note 4         -           at28c256_sdp_disable_with_data
 *                                                                                      write_disables_sdp_and_writes_two_pages
 *   SDP disable with no data   p.17 note 2         -           at28c256_sdp_disable_without_data
 *                                                                                      sdp_unlock_disables_protection
 *   Sequence addresses written as data (SDP off)
 *                              p.10                -           at28c256_unfinished_prefix_is_a_write -
 *   Software chip erase (t_EC 20 ms; SDP stays)
 *                              Note p.1            t_wc_write  at28c256_software_chip_erase
 *                                                                                      software_chip_erase
 *   Device identification (A9 at VH, 7FC0H-7FFFH)
 *                              p.11                id_address vh_level
 *                                                              at28c256_identification_bytes -
 *   Chip erase (CE L, OE at VH, WE L; tS tH 5 us, tW 10 ms)
 *                              p.11 T6-1, p.15     erase_ts erase_tw erase_th vh_level
 *                                                              at28c256_chip_erase_with_oe_at_vh -
 *   Absolute maximum (OE, A9 13.5 V)
 *                              p.7                 hv_abs      -                       -
 *   VCC sense, power-on delay  p.10                (VCC is fixed at 5 V in the socket)
 *   Noise filter (< 15 ns)     p.10                (times in ns are not checked)
 *
 * AT28C64B (Atmel 0270L, 8 KB, 64-byte page)
 *   Read, byte write, write inhibit
 *                              p.3 4.1-4.2, p.4 4.6.1, p.5 T6
 *                                                  t_wc_write  at28c64b_read_and_byte_write all writes
 *   Page write (A6-A12, t_BLC 150 us, t_WC 10 ms)
 *                              p.3 4.3, p.9 T16    page_leave  at28c64b_page_write     at28c64b_*
 *   DATA polling, toggle bit   p.4 4.4-4.5, p.11   -           at28c64b_page_write     all writes
 *   SDP enable, disable (1555H/0AAAH, + data)
 *                              p.4 4.6.2, p.10     -           at28c64b_sdp_on_13_address_bits
 *                                                                                      at28c64b_write_disables_sdp_on_13_address_bits
 *   Device identification (A9 at VH, 1FC0H-1FFFH)
 *                              p.4 4.7             id_address vh_level
 *                                                              at28c64b_identification_bytes -
 *   Chip erase (OE at VH; tS tH 1 us, tW 10 ms)
 *                              p.5 T6, p.9 18      erase_ts erase_tw erase_th vh_level
 *                                                              at28c64b_chip_erase_with_oe_at_vh -
 *   No software chip erase     (not in the datasheet)
 *                                                  -           at28c64b_has_no_software_chip_erase -
 *   Absolute maximum (OE, A9 13.5 V)
 *                              p.5 7               hv_abs      -                       -
 *
 * CAT28C64B (Catalyst Doc. 1011 Rev. F, 8 KB, 32-byte page)
 *   Read, byte write (WE or CE controlled), write inhibit
 *                              p.3, p.7, p.10      t_wc_write  cat28c64b_byte_write    all writes
 *   Page write (1-32 bytes, page address at the last WE fall, t_BLC 100 us
 *   from each WE rise, t_WC 5 ms)
 *                              p.6 note 3, p.8     -           cat28c64b_page_address_from_the_last_byte
 *                                                              cat28c64b_t_blc_from_the_rise
 *                                                                                      cat28c64b_write_with_32_byte_pages
 *   DATA polling, toggle bit   p.9                 -           cat28c64b_byte_write    all writes
 *   SDP enable, disable + data (1555/0AAA)
 *                              p.10-11 F9-F12      -           cat28c64b_sdp_disable_with_data
 *                                                                                      cat28c64b_write_with_32_byte_pages
 *   No identification bytes, no chip erase, no high voltage (any pin
 *   VCC + 2 V max)             p.3                 stray_hv (socket)
 *                                                              cat28c64b_allows_no_high_voltage -
 *   VCC sense, tINIT           p.6, p.10           (VCC is fixed at 5 V in the socket)
 *
 * X2864A (Xicor, May 1985, 8 KB, 16-byte page)
 *   Read, byte write (WE or CE controlled), write inhibit
 *                              p.2, p.4, p.7       t_wc_write  x2864a_byte_write       all writes
 *   Page write (2-16 bytes, A4-A12, t_BLC 3-20 us from each WE fall,
 *   tPLW 150 us, t_WC 10 ms)   p.6, p.7            page_leave t_blc_min t_plw
 *                                                              x2864a_page_write
 *                                                              x2864a_t_blc_from_the_fall
 *                                                                                      x2864a_write_with_16_byte_pages
 *   DATA polling (I/O7 only, no toggle bit)
 *                              p.7                 -           x2864a_has_no_toggle_bit
 *                                                                                      x2864a_write_with_16_byte_pages
 *   No SDP, no command decoder p.7                 -           x2864a_has_no_command_decoder
 *                                                                                      x2864a_erase_leaves_the_part_blank_or_fails
 *   No high voltage (any pin 7 V max)
 *                              p.2                 stray_hv (socket)
 *                                                              x2864a_allows_no_high_voltage -
 *   Mass program and erase modes
 *                              p.7                 (the datasheet gives no data: "available from Xicor")
 */

#pragma once

#include "eeprom28c.h"

namespace ds {

/* AT28C256.pdf: Microchip DS20006386B (2020-2022). */
inline const Eeprom28Spec& at28c256() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "AT28C256";
        e.cite = "AT28C256.pdf p.10 Device Operation";
        e.cite_poll = "AT28C256.pdf p.10, p.19-20";
        e.cite_sdp = "AT28C256.pdf p.16-17";
        e.size = 0x8000;
        e.page_size = 64;              /* p.6, p.10: A6-A14 */
        e.t_wc_us = 10000;             /* p.14 Table 6-4 */
        e.t_blc_us = 150;              /* p.10, p.14 Table 6-4 */
        e.has_toggle_bit = true;       /* p.10 */
        e.has_sdp = true;              /* p.10 */
        e.has_software_erase = true;   /* p.11 "Optional Chip Erase Mode" */
        e.t_ec_us = 20000;             /* AT28C_Software_Chip_Erase.pdf p.1 */
        e.cite_erase = "AT28C_Software_Chip_Erase.pdf p.1 note 2";
        e.id_base = 0x7FC0;            /* p.11 Device Identification */
        e.cite_id = "AT28C256.pdf p.11 Device Identification";
        e.hv_erase_ts_us = 5;          /* p.15 6.10 note 1 */
        e.hv_erase_th_us = 5;
        e.hv_erase_tw_us = 10000;      /* p.15 6.10 note 2 */
        e.cite_hv_erase = "AT28C256.pdf p.15 6.10";
        e.vh = {11500, 12500};         /* p.11 Table 6-1 note 3, p.15 note 3 */
        e.hv_abs_max_mv = 13500;       /* p.7 4.1: OE and A9 */
        e.cite_abs = "AT28C256.pdf p.7 4.1";
        return e;
    }();
    return s;
}

/* AT28C64B.pdf: Atmel 0270L-PEEPR-2/09. */
inline const Eeprom28Spec& at28c64b() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "AT28C64B";
        e.cite = "AT28C64B.pdf p.3 4.3 Page Write";
        e.cite_poll = "AT28C64B.pdf p.4 4.4-4.5";
        e.cite_sdp = "AT28C64B.pdf p.10";
        e.size = 0x2000;
        e.page_size = 64;              /* p.3: A6-A12 */
        e.t_wc_us = 10000;             /* p.9 16 */
        e.t_blc_us = 150;
        e.has_toggle_bit = true;       /* p.4 4.5 */
        e.has_sdp = true;              /* p.4 4.6.2, p.10: 1555H/0AAAH */
        e.id_base = 0x1FC0;            /* p.4 4.7 */
        e.cite_id = "AT28C64B.pdf p.4 4.7";
        e.hv_erase_ts_us = 1;          /* p.9 18 */
        e.hv_erase_th_us = 1;
        e.hv_erase_tw_us = 10000;
        e.cite_hv_erase = "AT28C64B.pdf p.9 18";
        e.vh = {11500, 12500};         /* p.5 6 note 3 */
        e.hv_abs_max_mv = 13500;       /* p.5 7: OE and A9 */
        e.cite_abs = "AT28C64B.pdf p.5 7";
        return e;
    }();
    return s;
}

/* CAT28C64B.pdf: Catalyst Doc. No. 1011, Rev. F. */
inline const Eeprom28Spec& cat28c64b() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "CAT28C64B";
        e.cite = "CAT28C64B.pdf p.8 Page Write";
        e.cite_poll = "CAT28C64B.pdf p.9";
        e.cite_sdp = "CAT28C64B.pdf p.10-11";
        e.size = 0x2000;
        e.page_size = 32;              /* p.8: A5-A12 */
        e.t_wc_us = 5000;              /* p.6 */
        e.t_blc_us = 100;              /* p.6; note 3: from each WE rise */
        e.page_from_last_byte = true;  /* p.8: "latched on the last falling edge of WE" */
        e.has_toggle_bit = true;       /* p.9 */
        e.has_sdp = true;              /* p.10-11: 1555/0AAA */
        return e;
    }();
    return s;
}

/* X2864A.pdf: Xicor, May 1985. */
inline const Eeprom28Spec& x2864a() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "X2864A";
        e.cite = "X2864A.pdf p.6-7 Page Write Operation";
        e.cite_poll = "X2864A.pdf p.7 DATA Polling";
        e.size = 0x2000;
        e.page_size = 16;              /* p.7: A4-A12 */
        e.t_wc_us = 10000;             /* p.4, p.6 */
        e.t_blc_us = 20;               /* p.6 */
        e.t_blc_min_us = 3;            /* p.6 */
        e.blc_from_fall = true;        /* p.7: "within 20 us of the falling edge of WE of the preceding cycle" */
        e.t_plw_us = 150;              /* p.6 tPLW */
        return e;
    }();
    return s;
}

}  // namespace ds
