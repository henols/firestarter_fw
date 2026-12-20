/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The specs of the 5 V page-write flash model (page_flash.h), one for each
 * part, and the feature matrix of each part. The firmware suite
 * (test_ds_flash_5v_page) and the self-tests (test_ds_models/page_flash.cpp)
 * use the same specs.
 *
 * The PDFs are in firestarter_app/datasheets/. A value is the datasheet
 * value. No value is chosen to match the firmware.
 *
 * FEATURE MATRIX. A row is a function of the part, its pages, the rule keys of
 * the model (page_flash.h), the reference self-test (test_ds_models/
 * page_flash.cpp, without "test_") and the firmware test
 * (test_ds_flash_5v_page, without "test_"). "-" means: the firmware does not
 * use the function. Each rule key also has a negative self-test.
 *
 * AT29C010A (Atmel 0394F-FLASH-02/03, 128 KB, 128-byte sector)
 *   Read (CE L, OE L, WE H)    p.2, p.5            socket      at29c010a_read          all writes (verify)
 *   Byte load, WE or CE controlled; sector program (A7-A16, t_BLC 150 us from
 *   each rise, t_WC 10 ms)     p.2, p.8-9          t_wc_write page_leave
 *                                                              at29c010a_sector_write_we_controlled
 *                                                              at29c010a_sector_write_ce_controlled
 *                                                                                      at29c010a_write_of_four_sectors
 *   Bytes not loaded are indeterminate
 *                              p.2, p.9 note 3     sector_not_full
 *                                                              at29c010a_sector_write_ce_controlled
 *                                                                                      at29c010a_write_that_is_not_whole_sectors_is_refused
 *   Program inhibit (OE L, CE H or WE H)
 *                              p.3, p.5            socket      at29c010a_write_inhibit_with_oe_low -
 *   DATA polling (I/O7) once the program cycle starts; a read during the load
 *   gives the array            p.3, p.11           -           at29c010a_data_polling  all writes
 *   Toggle bit (I/O6, on OE or CE)
 *                              p.4, p.11 note 1    -           at29c010a_toggle_bit    -
 *   SDP enable + sector (AA/55/A0); shipped with SDP off
 *                              p.3, p.10 notes 2, 4
 *                                                  sector_not_full
 *                                                              at29c010a_sdp_enable_with_a_sector
 *                                                                                      at29c010a_write_of_four_sectors
 *   Write with SDP on, no code: timers run for t_WC, no data
 *                              p.3                 -           at29c010a_protected_write_stores_nothing -
 *   SDP disable + sector (AA/55/80/AA/55/20)
 *                              p.10 notes 3, 4     sector_not_full
 *                                                              at29c010a_sdp_disable_with_a_sector -
 *   Sequence addresses written as data (SDP off)
 *                              p.2                 -           at29c010a_unfinished_prefix_is_a_write -
 *   Boot block lockout (7 bytes, PAUSE 20 mS), lockout disables the chip
 *   erase                      p.4, p.12           lockout_pause
 *                                                              at29c010a_boot_block_lockout -
 *   Lockout detection (00002, 1FFF2: FE or FF)
 *                              p.4                 -           at29c010a_lockout_detection -
 *   Software product ID (AA/55/90, AA/55/F0, PAUSE 10 mS, A1-A15 low, 1F/D5)
 *                              p.12 notes 2, 5     id_pause id_address id_mode_data
 *                                                              at29c010a_software_product_id
 *                                                                                      at29c010a_chip_id_waits_after_entry_and_exit
 *   Hardware product ID (A9 at VH 12 V +-0.5 V, A1-A16 low)
 *                              p.5 notes 3, 4      vh_level hw_id_address
 *                                                              at29c010a_hardware_product_id -
 *   Absolute maximum           p.4: inputs 6.25 V, OE 13.5 V. A9 has no own
 *                              rating, but p.5 uses it at VH: the model takes VH max (12.5 V).
 *                                                  hv_abs      -                       -
 *   Optional chip erase        p.4: "see Software Chip Erase application note". The note is
 *                              not in the repository: not modelled. The 6-byte code is data.
 *   VCC sense, power-on delay, noise filter
 *                              p.3                 (VCC is fixed at 5 V; times in ns are not checked)
 *
 * W29C020C (Winbond Revision A4, 2002-02-18, 256 KB, 128-byte page)
 *   Read, page write (A7-A17, TBLC 200 us, TWC 10 ms), write inhibit
 *                              p.3, p.4, p.5, p.12 t_wc_write page_leave
 *                                                              w29c020c_page_write     w29c020c_write_with_sdp_enabled_at_the_top_of_the_part
 *   Bytes not loaded are erased to FF
 *                              p.3                 -           w29c020c_page_write     -
 *   DATA polling, toggle bit in the internal write cycle
 *                              p.4, p.5            -           w29c020c_page_write     all writes
 *   SDP: shipped on; the 3-byte code begins each load (optional data);
 *   without it no write starts p.3, p.6            -           w29c020c_protected_write_starts_nothing
 *                                                                                      w29c020c_write_with_sdp_enabled_at_the_top_of_the_part
 *   SDP disable (6 bytes, Pause 10 mS, no data)
 *                              p.6                 disable_data
 *                                                              w29c020c_sdp_disable    -
 *   Software chip erase (6 bytes, Pause 50 mS)
 *                              p.4, p.7            t_wc_write  w29c020c_chip_erase     w29c020c_chip_erase
 *   Boot block lockout (7 bytes, the last at 00000 or 3FFFF), lockout
 *   disables the chip erase    p.4, p.9            lockout_pause
 *                                                              w29c020c_boot_block_lockout_disables_the_chip_erase
 *                                                                                      w29c020c_chip_erase_with_a_locked_boot_block_fails
 *   Software product ID, 3-byte or 6-byte entry, exit, Pause 10 uS (A1-A16
 *   low, DA/45); lockout detection at 00002 and 3FFF2
 *                              p.5, p.8            id_pause id_address
 *                                                              w29c020c_six_byte_product_id_entry
 *                                                                                      w29c020c_chip_id_waits_after_entry
 *                                                                                      w29c020c_lock_status_reports_a_locked_boot_block
 *   Hardware product ID (A9 at VHH 12 V, A1-A17 low; "not included in all
 *   parts")                    p.5                 vh_level hw_id_address
 *                                                              w29c020c_hardware_product_id -
 *   Absolute maximum (A9 and OE 12.5 V)
 *                              p.10                hv_abs      -                       -
 *
 * SST29EE010 (SST S71061 304-5 12/00, 128 KB, 128-byte page)
 *   Read, page write (TBLC 100 us max, the load ends TBLCO 200 us after the
 *   last rise, TWC 10 ms), write inhibit
 *                              p.2, p.3, p.6 T3, p.11 T13
 *                                                  t_wc_write t_blc
 *                                                              sst29ee010_page_write   sst29ee010_write
 *   The page is the page of the last byte loaded; bytes not loaded become FFH
 *                              p.2                 -           sst29ee010_page_from_the_last_byte -
 *   DATA polling, toggle bit during the load and the cycle
 *                              p.2, p.3            -           sst29ee010_page_write   all writes
 *   SDP: shipped off; AA/55/A0 + 0 to 128 bytes; a write without the code
 *   with SDP on: not accessible for about 300 us
 *                              p.2, p.3, p.20 F16  -           sst29ee010_protected_write_stores_nothing
 *                                                                                      sst29ee010_write
 *   SDP disable (6 bytes, wait TBLCO and TWC, no data)
 *                              p.6 T4, p.20 F16    disable_data
 *                                                              sst29ee010_sdp_disable  -
 *   Software chip erase (6 bytes, TSCE 20 ms; only the toggle bit is valid)
 *                              p.3, p.6 T4, p.11 T13
 *                                                  t_wc_write  sst29ee010_chip_erase   sst29ee010_chip_erase
 *   Software product ID, 3-byte or 6-byte entry, exit, TIDA 10 us (A14-A1
 *   low, BF/07)                p.4 T1, p.6 T4, p.11 T13, p.21 F17
 *                                                  id_pause id_address
 *                                                              sst29ee010_software_product_id -
 *   No hardware product ID, no boot blocks, A9 14.0 V and other pins VDD +
 *   0.5 V absolute maximum     p.4, p.7            stray_hv (socket)
 *                                                              sst29ee010_has_no_hardware_product_id -
 *   VDD sense, noise filter    p.3                 (VCC is fixed at 5 V; times in ns are not checked)
 */

#pragma once

#include "page_flash.h"

namespace ds {

/* AT29C010A.pdf: Atmel 0394F-FLASH-02/03. */
inline const PageFlashSpec& at29c010a() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "AT29C010A";
        e.cite_page = "AT29C010A.pdf p.2 Program, p.9";
        e.cite_sdp = "AT29C010A.pdf p.10 note 4";
        e.cite_id = "AT29C010A.pdf p.12";
        e.cite_erase = "AT29C010A.pdf p.4";
        e.cite_lockout = "AT29C010A.pdf p.12 Boot Block Lockout";
        e.cite_hw_id = "AT29C010A.pdf p.5 Operating Modes";
        e.cite_abs = "AT29C010A.pdf p.4, p.5 note 3";
        e.size = 0x20000;
        e.page_size = 128;             /* p.2: A7-A16 */
        e.t_wc_us = 10000;             /* p.9 */
        e.t_blc_us = 150;              /* p.2, p.9: from the previous rise */
        e.t_load_end_us = 150;
        e.full_sector_required = true; /* p.2, p.9 note 3, p.10 note 4 */
        e.t_protected_us = 10000;      /* p.3: the timers run, polling for t_WC */
        e.disable_takes_data = true;   /* p.10: LOAD DATA TO PAGE after the code */
        e.t_ida_us = 10000;            /* p.12: PAUSE 10 mS */
        e.id_mask = 0xFFFE;            /* p.12 note 2: A1-A15 = VIL */
        e.manufacturer_id = 0x1F;      /* p.5 note 4, p.12 note 5 */
        e.device_id = 0xD5;
        e.has_boot_blocks = true;      /* p.4 */
        e.t_lockout_us = 20000;        /* p.12: PAUSE 20 mS */
        e.vh = {11500, 12500};         /* p.5 note 3: 12.0 V +-0.5 V */
        e.a9_abs_max_mv = 12500;       /* p.4 and p.5 note 3 */
        return e;
    }();
    return s;
}

/* W29C020C.pdf: Winbond Revision A4, 2002-02-18. */
inline const PageFlashSpec& w29c020c() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "W29C020C";
        e.cite_page = "W29C020C.pdf p.3 Page Write Mode";
        e.cite_sdp = "W29C020C.pdf p.6";
        e.cite_id = "W29C020C.pdf p.8";
        e.cite_erase = "W29C020C.pdf p.7";
        e.cite_lockout = "W29C020C.pdf p.9";
        e.cite_hw_id = "W29C020C.pdf p.5";
        e.cite_abs = "W29C020C.pdf p.10";
        e.size = 0x40000;
        e.page_size = 128;             /* p.3: A7-A17 */
        e.t_wc_us = 10000;             /* p.12 */
        e.t_blc_us = 200;              /* p.3, p.12 */
        e.t_load_end_us = 200;
        e.shipped_with_sdp = true;     /* p.3 */
        e.t_protected_us = 0;          /* p.3: "the write operation will not be activated" */
        e.t_ida_us = 10;               /* p.8: Pause 10 uS */
        e.alt_id_entry = true;         /* p.8 note (7) */
        e.id_mask = 0x1FFFE;           /* p.8 note (2): A1-A16 = VIL */
        e.manufacturer_id = 0xDA;      /* p.5, p.8 */
        e.device_id = 0x45;
        e.t_erase_us = 50000;          /* p.7: Pause 50 mS */
        e.has_boot_blocks = true;      /* p.4 */
        /* p.9: the table gives "Pause 10 uS", the flow "Pause 10 mS". The
         * model takes the longer pause. */
        e.t_lockout_us = 10000;
        /* p.5: VHH = 12 V, with no tolerance. The model takes +-0.5 V, and
         * the top is the absolute maximum of p.10. */
        e.vh = {11500, 12500};
        e.a9_abs_max_mv = 12500;       /* p.10: A9 and OE */
        return e;
    }();
    return s;
}

/* SST29EE010.pdf: SST S71061 304-5 12/00. */
inline const PageFlashSpec& sst29ee010() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "SST29EE010";
        e.cite_page = "SST29EE010.pdf p.2 Write, p.11 Table 13";
        e.cite_sdp = "SST29EE010.pdf p.20 Figure 16";
        e.cite_id = "SST29EE010.pdf p.6 Table 4, p.11 Table 13";
        e.cite_erase = "SST29EE010.pdf p.3, p.11 Table 13";
        e.cite_abs = "SST29EE010.pdf p.7";
        e.size = 0x20000;
        e.page_size = 128;             /* p.2: A7-A16 */
        e.t_wc_us = 10000;             /* p.11 Table 13 */
        e.t_blc_us = 100;              /* p.2, p.11: TBLC max */
        e.t_load_end_us = 200;         /* p.2, p.11: TBLCO */
        e.page_from_last_byte = true;  /* p.2 */
        e.polls_during_load = true;    /* p.2: during the write operation (load and cycle) */
        e.t_protected_us = 300;        /* p.3: "non-accessible state for ~300 us" */
        e.t_ida_us = 10;               /* p.11 Table 13 TIDA, p.21 Figure 17 */
        e.alt_id_entry = true;         /* p.6 Table 4 note 3 */
        e.id_mask = 0x7FFE;            /* p.6 Table 4 note 1: A14-A1 = 0 */
        e.manufacturer_id = 0xBF;      /* p.4 Table 1 */
        e.device_id = 0x07;
        e.t_erase_us = 20000;          /* p.11 Table 13 TSCE */
        e.a9_abs_max_mv = 14000;       /* p.7 */
        return e;
    }();
    return s;
}

}  // namespace ds
