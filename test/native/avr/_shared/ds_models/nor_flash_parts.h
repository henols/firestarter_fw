/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The specs of the NOR flash model (nor_flash.h), one for each part, and the
 * feature matrix of each part. The firmware suite (test_ds_flash_nor_unlock)
 * and the self-tests (test_ds_models/nor_flash.cpp) use the same specs.
 *
 * The PDFs are in firestarter_app/datasheets/. A value is the datasheet
 * value. No value is chosen to match the firmware. "p." is the PDF page (on
 * the AM29F002B.pdf the printed page is one less).
 *
 * FEATURE MATRIX. A row is a function of the part, its pages, the rule keys of
 * the model (nor_flash.h), the reference self-test (test_ds_models/
 * nor_flash.cpp, without "test_") and the firmware test
 * (test_ds_flash_nor_unlock, without "test_"). "-" means: the firmware does
 * not use the function. Each rule key also has a negative self-test.
 *
 * Am29F040B (AMD 21445 Rev. B+2, 512 KB, eight 64 KB sectors)
 *   Read, write inhibit        p.6 T1, p.8         socket      am29f040b_read          all writes (verify)
 *   Program AA/55/A0/PA-PD (A10-A0 decoded; 300 us max)
 *                              p.9, p.12 T4 note 4, p.25
 *                                                  -           am29f040b_program       am29f040b_write_from_0_erases_the_chip_and_programs
 *   0 to 1 program: DQ5 = 1, the reset returns to read mode
 *                              p.9, p.15           -           am29f040b_zero_to_one_sets_dq5
 *                                                                                      am29f040b_byte_that_does_not_program_fails_and_resets_the_part
 *   Chip erase (64 s max, typ 8 s)
 *                              p.10, p.12 T4, p.25 -           am29f040b_chip_erase    am29f040b_write_from_0_erases_the_chip_and_programs
 *   Sector erase, 50 us window, more sectors, other command ends it
 *                              p.10, p.15 DQ3      -           am29f040b_sector_erase_window_adds_sectors
 *                                                              am29f040b_command_in_the_window_cancels_the_erase
 *                                                                                      am29f040b_sector_erase_erases_only_that_sector
 *   Erase Suspend B0 (20 us max), read and program in other sectors, Erase
 *   Resume 30; ignored in a chip erase or a program
 *                              p.11, p.12 notes 9-10, p.16 T5
 *                                                  suspended_sector_program
 *                                                              am29f040b_erase_suspend_and_resume
 *                                                              am29f040b_erase_suspend_ignored_in_a_chip_erase -
 *   Status: DQ7, DQ6 (on /OE or /CE), DQ5, DQ3, DQ2
 *                              p.13-16, p.23 F12   -           am29f040b_status_bits
 *                                                              am29f040b_status_at_another_address
 *                                                                                      all writes and erases
 *   Reset F0 (ignored while the algorithm runs)
 *                              p.9                 -           am29f040b_reset_is_ignored_during_a_program -
 *   Autoselect, software (XX00, XX01, SA X02), exit by reset
 *                              p.9, p.12 notes 7-8 id_address  am29f040b_software_autoselect
 *                                                                                      am29f040b_lock_status_reads_sector_protect_verify
 *   Autoselect, hardware (A9 at VID 11.5-12.5 V, A6 low, A1-A0)
 *                              p.7, p.8 T3         vh_level hw_id_address
 *                                                              am29f040b_hardware_autoselect -
 *   Protected sector: program busy about 2 us, erase skips it or busy
 *   about 100 us               p.13                -           am29f040b_protected_sectors -
 *   Absolute maximum (A9 and /OE 12.5 V)
 *                              p.17                hv_abs      -                       -
 *   Sector protect and unprotect: "supplement 19957" (p.8), not in the
 *   repository: not modelled. /OE at a high voltage is allowed (p.17).
 *
 * Am29F002BT (AMD 21527 Rev. D, 256 KB, top boot sectors)
 *   The functions of the Am29F040B, with A17-A11 don't care (p.17 note 4),
 *   the top boot sector map (p.10 T2), IDs 01/B0, chip erase max blank (p.35:
 *   the model takes the typical 7 s).
 *                              p.10-21, p.35       as Am29F040B
 *                                                              am29f002bt_boot_sector_map
 *                                                                                      am29f002bt_sector_erase_of_an_8k_boot_sector
 *                                                                                      am29f002bt_write_in_the_boot_block
 *   RESET# pin and the temporary sector unprotect (RESET# at VID)
 *                              p.10, p.12          (the socket has no RESET# level: not modelled)
 *
 * HY29F040A (Hyundai Rev. 03, 512 KB, eight 64 KB sectors)
 *   Units: this PDF prints us as "ms" in many places (p.24 tWHWH1 "Typ 7 ms,
 *   Max 1.0 ms"; Fig 13 p.30 "Time Out 100 us" against p.24 tWPP1 "100 ms").
 *   The model reads them as us.
 *   Program (1000 us max), chip erase, sector erase with an 80-120 us window
 *                              p.7 T4, p.8-9, p.36 -           hy29f040a_sector_erase_window
 *                                                                                      hy29f040a_write
 *                                                                                      hy29f040a_sector_erase_that_takes_the_datasheet_maximum_succeeds
 *   A command during the running sector erase resets the part, data
 *   undefined (p.9-10; p.12 says ignored)
 *                              p.9, p.10, p.12     command_during_erase
 *                                                              hy29f040a_sector_erase_window -
 *   Erase Suspend (15 us max) and Resume; SA/30 after a suspend is a resume
 *                              p.10, p.11 T5       suspended_sector_program
 *                                                              hy29f040a_erase_suspend_and_resume -
 *   Status: DQ7, DQ6, DQ5, DQ3 (DQ2 is reserved)
 *                              p.11-12             -           hy29f040a_sector_erase_window all writes
 *   Electronic ID: software and hardware (A9 at VID 11.5-12.5 V)
 *                              p.4-5, p.8          id_address vh_level hw_id_address
 *                                                              hy29f040a_electronic_id -
 *   Sector protect: A9 and /OE at VID, /CE low, /WE pulse 100 us (Fig 13).
 *   p.18 gives /OE no high-voltage rating: the model takes VID max.
 *                              p.6, p.30 F13       vh_level    hy29f040a_sector_protect -
 *   Sector unprotect: /CE at VID (p.32 Fig 15). The socket has no high
 *   voltage on /CE: not modelled.
 *   Absolute maximum (A9 13.5 V DC)
 *                              p.18                hv_abs      -                       -
 *
 * SST39SF040 (Microchip DS20005022D, 512 KB, 4 KB sectors)
 *   Byte program (A14-A0 decoded; TBP 10 us, "within 20 us" p.1, p.5: the
 *   model takes 20 us); the byte must be erased first
 *                              p.5, p.8 T4-2, p.11 program_not_erased
 *                                                              sst39sf040_program      sst39sf040_write_at_the_top_of_the_part
 *   Sector erase (4 KB, TSE 25 ms), chip erase (TSCE 100 ms), no window
 *                              p.5, p.8, p.11      -           sst39sf040_sector_erase sst39sf040_sector_erase_erases_one_4k_sector
 *                                                                                      sst39sf040_write_from_0_erases_the_chip_and_programs
 *   Status: DQ7 and DQ6 only (no DQ5, DQ3, DQ2, no VA rule); DQ0-DQ6
 *   valid 1 us after DQ7       p.6 3.6-3.7         -           sst39sf040_status_bits  all writes
 *   Software ID entry AA/55/90, exit F0 or AA/55/F0 (TIDA 150 ns)
 *                              p.6-8, p.11         id_address  sst39sf040_software_id  -
 *   No erase suspend, no sector protect, no hardware ID (A9 13.2 V max)
 *                              p.8, p.9            stray_hv (socket)
 *                                                              sst39sf040_has_no_erase_suspend -
 */

#pragma once

#include <vector>

#include "nor_flash.h"

namespace ds {

/* AM29F040B.pdf p.7 Table 2: eight 64 KB sectors, A18-A16. */
static const uint32_t kNorSectors8x64K[] = {0x00000, 0x10000, 0x20000, 0x30000,
                                            0x40000, 0x50000, 0x60000, 0x70000};

/* AM29F002B.pdf p.10 Table 2, top boot block: SA0-SA2 64 KB, SA3 32 KB, SA4
 * and SA5 8 KB, SA6 16 KB. */
static const uint32_t kNorSectors002BT[] = {0x00000, 0x10000, 0x20000, 0x30000, 0x38000, 0x3A000, 0x3C000};

/* SST39SF0x0A.pdf p.5: uniform 4 KB sectors (AMS-A12). */
inline const std::vector<uint32_t>& nor_sectors_sst_4k() {
    static const std::vector<uint32_t> starts = [] {
        std::vector<uint32_t> v(128);
        for (uint32_t i = 0; i < v.size(); i++) {
            v[i] = i * 0x1000;
        }
        return v;
    }();
    return starts;
}

/* AM29F040B.pdf: AMD 21445 Rev. B+2, April 1998. */
inline const NorSpec& am29f040b() {
    static NorSpec s = [] {
        NorSpec e{};
        e.part = "Am29F040B";
        e.cite_cmd = "AM29F040B.pdf p.12 Table 4";
        e.cite_status = "AM29F040B.pdf p.13 Figure 3";
        e.cite_erase = "AM29F040B.pdf p.10-11";
        e.cite_program = "AM29F040B.pdf p.9";
        e.cite_id = "AM29F040B.pdf p.7-9";
        e.cite_abs = "AM29F040B.pdf p.17";
        e.size = 0x80000;
        e.cmd_mask = 0x7FF;            /* p.12 note 4: A18-A11 don't care */
        e.unlock1 = 0x555;
        e.unlock2 = 0x2AA;
        e.sector_starts = kNorSectors8x64K;
        e.sector_count = 8;
        e.manufacturer_id = 0x01;      /* p.8 Table 3 */
        e.device_id = 0xA4;
        e.has_dq5 = true;
        e.has_dq3 = true;
        e.has_dq2 = true;
        e.va_status = true;            /* p.13 Figure 3 note 1, p.16 Table 5 note 1, p.23 Figure 12 */
        e.program_us = 300;            /* p.25: byte program max */
        e.program_max_us = 300;
        e.sector_erase_us = 8000000ULL;   /* p.25: max 8 s */
        e.chip_erase_us = 8000000ULL;     /* p.25: typ 8 s (max 64 s) */
        e.erase_window_us = 50;        /* p.10 */
        e.suspend_us = 20;             /* p.11 */
        e.protected_program_us = 2;    /* p.13 */
        e.protected_erase_us = 100;
        e.vid = {11500, 12500};        /* p.7 (p.6 12.0 +-0.5 V; p.18 10.5-12.5 V) */
        e.a9_abs_max_mv = 12500;       /* p.17: A9 and /OE */
        e.oe_abs_max_mv = 12500;
        return e;
    }();
    return s;
}

/* AM29F002B.pdf: AMD 21527 Rev. D, November 2000 (PDF p.1 is a cover page). */
inline const NorSpec& am29f002bt() {
    static NorSpec s = [] {
        NorSpec e = am29f040b();
        e.part = "Am29F002BT";
        e.cite_cmd = "AM29F002B.pdf p.17 Table 5";
        e.cite_status = "AM29F002B.pdf p.18 Figure 4";
        e.cite_erase = "AM29F002B.pdf p.14-16";
        e.cite_program = "AM29F002B.pdf p.14";
        e.cite_id = "AM29F002B.pdf p.11-13";
        e.cite_abs = "AM29F002B.pdf p.22";
        e.size = 0x40000;
        e.cmd_mask = 0x7FF;            /* p.17 note 4: A17-A11 don't care */
        e.sector_starts = kNorSectors002BT;
        e.sector_count = 7;
        e.device_id = 0xB0;            /* p.11 Table 4: top boot */
        e.sector_erase_us = 8000000ULL;   /* p.35: max 8 s */
        e.chip_erase_us = 7000000ULL;     /* p.35: typ 7 s, the max is blank */
        e.vid = {11500, 12500};        /* p.23-24 */
        e.a9_abs_max_mv = 12500;       /* p.22: A9, /OE and RESET# */
        e.oe_abs_max_mv = 12500;
        return e;
    }();
    return s;
}

/* HY29F040A.pdf: Hyundai Rev. 03, August 1997. */
inline const NorSpec& hy29f040a() {
    static NorSpec s = [] {
        NorSpec e{};
        e.part = "HY29F040A";
        e.cite_cmd = "HY29F040A.pdf p.7 Table 4";
        e.cite_status = "HY29F040A.pdf p.16 Figure 3";
        e.cite_erase = "HY29F040A.pdf p.9-10";
        e.cite_program = "HY29F040A.pdf p.8";
        e.cite_id = "HY29F040A.pdf p.4-6";
        e.cite_abs = "HY29F040A.pdf p.18";
        e.size = 0x80000;
        e.cmd_mask = 0x7FF;            /* p.7 note 2 */
        e.unlock1 = 0x555;
        e.unlock2 = 0x2AA;
        e.sector_starts = kNorSectors8x64K;
        e.sector_count = 8;
        e.manufacturer_id = 0xAD;      /* p.4, p.7 */
        e.device_id = 0xA4;
        e.has_dq5 = true;
        e.has_dq3 = true;
        e.va_status = true;            /* p.9, p.11, p.16 Figure 3 */
        e.command_during_erase_rule = true;
        e.program_us = 1000;           /* p.36: 7 / 1000 (us, see the units note) */
        e.program_max_us = 1000;
        e.sector_erase_us = 15000000ULL;  /* p.36: max 15 s */
        e.chip_erase_us = 8000000ULL;     /* p.36: typ 8 s (max 120 s) */
        e.erase_window_us = 80;        /* p.9: 80 to 120; "less than 80 ... to guarantee acceptance" */
        e.suspend_us = 15;             /* p.10 */
        e.protected_program_us = 2;    /* p.12 */
        e.protected_erase_us = 100;
        e.vid = {11500, 12500};        /* p.5, p.20 */
        e.a9_abs_max_mv = 13500;       /* p.18 note 2 */
        e.oe_abs_max_mv = 12500;       /* no rating; the protect uses VID on /OE (p.6) */
        e.protect_pulse_us = 100;      /* p.30 Figure 13 */
        return e;
    }();
    return s;
}

/* SST39SF0x0A.pdf: Microchip DS20005022D. */
inline const NorSpec& sst39sf040() {
    static NorSpec s = [] {
        NorSpec e{};
        e.part = "SST39SF040";
        e.cite_cmd = "SST39SF0x0A.pdf p.8 Table 4-2";
        e.cite_status = "SST39SF0x0A.pdf p.6 3.6";
        e.cite_erase = "SST39SF0x0A.pdf p.5";
        e.cite_program = "SST39SF0x0A.pdf p.5";
        e.cite_id = "SST39SF0x0A.pdf p.8 Table 4-2 note 5";
        e.cite_abs = "SST39SF0x0A.pdf p.9";
        e.size = 0x80000;
        e.cmd_mask = 0x7FFF;           /* p.8 note 1: A14-A0 */
        e.unlock1 = 0x5555;
        e.unlock2 = 0x2AAA;
        e.sector_starts = nor_sectors_sst_4k().data();
        e.sector_count = 128;
        e.manufacturer_id = 0xBF;      /* p.6 Table 3-1 */
        e.device_id = 0xB7;
        e.sst_id = true;
        e.must_be_erased = true;       /* p.5 */
        e.program_us = 20;             /* p.1, p.5 (p.11 TBP 10 us) */
        e.program_max_us = 20;
        e.sector_erase_us = 25000;     /* p.11 TSE */
        e.chip_erase_us = 100000;      /* p.11 TSCE */
        e.outputs_settle_us = 1;       /* p.6 3.6 */
        e.a9_abs_max_mv = 13200;       /* p.9 */
        return e;
    }();
    return s;
}

}  // namespace ds
