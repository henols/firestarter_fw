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
 *                                                                                      am29f002nbt_sector_erase_of_an_8k_boot_sector
 *                                                                                      am29f002nbt_write_in_the_boot_block
 *   RESET# on pin 1 (the Am29F002NBT has none, p.6): low stops the part
 *                              p.10                reset_low   (the part table)        am29f002bt_* (#279)
 *   The temporary sector unprotect (RESET# at VID): the socket has no high
 *   voltage on pin 1, so it is not modelled.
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
 *
 * THE PARTS OF Memory_Datasheets FOLDERS 12-17 (the specs below). "<p>" is
 * the part name. Each part has the eight reference self-tests
 * NOR_PART_SELFTESTS (<p>_program, _toggle_bit, _chip_erase, _sector_erase,
 * _software_id, _lock_query, _hardware_id, _reset_pin). Each part with a
 * database row has the part table of the firmware suite (<p>_write,
 * _chip_erase, _slow_chip_erase, _sector_erase, _chip_id, _lock_status). The
 * pages are in the cite_* fields of each spec.
 *   Program, status (DQ7, DQ6; DQ5, DQ3, DQ2 where the part has them)
 *                              cite_program, cite_status
 *                                                  program_not_erased (S29C51002, V29C51002)
 *                                                              <p>_program <p>_toggle_bit
 *                                                                                      <p>_write
 *   Chip erase, sector or block erase with the group of each block
 *                              cite_erase, cite_cmd
 *                                                  no_sector_erase (AT49F040)
 *                                                              <p>_chip_erase <p>_sector_erase
 *                                                              w49f002u_mmb1_erase_takes_the_parameter_blocks
 *                                                              at49f002_boot_block_sector_erase_does_nothing
 *                                                              sst29sf040_sector_erase_code_20 pm39f040_block_erase
 *                                                                                      <p>_chip_erase <p>_slow_chip_erase
 *                                                                                      <p>_sector_erase (#265, #281)
 *   Unlock decode (cmd_mask) and the time between cycles (A29010, A29512)
 *                              cite_cmd, cite_cycle
 *                                                  cycle_gap   a29010_unlock_decodes_a11
 *                                                                                      all (#280)
 *   Unlock bypass and the reset that ends an erase (M29F040B, M29F010B,
 *   M29F002)                   cite_cmd, cite_erase
 *                                                  reset_wait  m29f040b_unlock_bypass m29f040b_reset_ends_an_erase
 *                                                                                      <p>_slow_chip_erase (#265)
 *   Software ID (ids, id_mask; the EN29F A8 select; the ID pause of the
 *   Winbond parts)             cite_id             id_address id_pause
 *                                                              <p>_software_id en29f040_configuration_code
 *                                                              at49f002a_additional_device_code
 *                                                                                      <p>_chip_id (#282, #284)
 *   Lock query: per sector, per chip, or one or two boot block addresses
 *   with the defined bits (lock_bits)
 *                              cite_id, cite_lockout
 *                                                  id_address  <p>_lock_query
 *                                                                                      <p>_lock_status (#283)
 *   Boot block lockout 40h (AT49F, PM29F002: lockout_enters_id) or 70h
 *   with a write in the block (W39F010, two blocks)
 *                              cite_lockout        lockout_pause
 *                                                              at49f002_boot_block_lockout pm29f002_boot_block_lockout
 *                                                              w39f010_top_boot_block_lockout -
 *   Sector or chip protect with A9 and /OE at VID, the unprotect with A6
 *   high, the protect without 12 V (Macronix), the boot block lock
 *   (S29C51002, V29C51002)     cite_id             vh_level hw_id_address
 *                                                              mx29f001_chip_protect_and_unprotect_12v
 *                                                              mx29f001_chip_protect_without_12v
 *                                                              mx29f002_sector_protect s29c51002t_boot_block_lock -
 *   Hardware ID (A9 at VID; the low bits of each part; A10 on the
 *   EN29F)                     cite_id             vh_level hw_id_address
 *                                                              <p>_hardware_id -
 *   Absolute maximum           cite_abs            hv_abs      -                       -
 *   /RESET on pin 1 (reset_line 21): low stops the part, outputs high
 *   impedance                  cite_reset          reset_low   <p>_reset_pin           all (#279)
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
        e.cite_reset = "AM29F002B.pdf p.10";
        e.reset_line = 21;             /* p.6: RESET# is pin 1 (NC on the Am29F002NB) */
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
        e.lock_query = NOR_LQ_NONE;    /* p.8 Table 4-2: no protect query */
        e.must_be_erased = true;       /* p.5 */
        e.program_us = 20;             /* p.1, p.5 (p.11 TBP 10 us) */
        e.program_max_us = 20;
        e.sector_erase_us = 25000;     /* p.11 TSE */
        e.chip_erase_us = 100000;      /* p.11 TSCE */
        e.outputs_settle_us = 1;       /* p.6 3.6 */
        e.a9_abs_max_mv = 13200;       /* p.9 */
        e.t_pur_us = 100;
        e.t_puw_us = 100;
        e.cite_pu = "SST39SF0x0A.pdf p.10 TPU-READ, TPU-WRITE";
        return e;
    }();
    return s;
}

/* ------------------------------------------------------------------------
 * The parts of Memory_Datasheets folders 12-17. A part with /RESET on pin 1
 * has reset_line 21: DIP32_SST39SF040 puts A18 on bus line 21, and that line
 * is pin 1.
 * ---------------------------------------------------------------------- */

/* The standard 2 Mbit boot maps (top: AM29F002B.pdf p.11 Table 2; bottom:
 * p.12 Table 3, and the maps of MBM29F002, MX29F002, MX29F022, A29002,
 * AS29F002, M29F002B, AT49F002A). */
static const uint32_t kNorSectors002B[] = {0x00000, 0x04000, 0x06000, 0x08000, 0x10000, 0x20000, 0x30000};

/* Memory_Datasheets/12/AT49F002.pdf p.5 note 4 and
 * Memory_Datasheets/13/W49F002U.pdf p.6 note 3: five blocks. A sector erase
 * in MMB1 also erases PB1 and PB2, in the boot block it does nothing.
 * Bottom: boot, PB1, PB2, MMB1, MMB2. Top: MMB2, MMB1, PB2, PB1, boot. */
static const uint32_t kNorSectors5B[] = {0x00000, 0x04000, 0x06000, 0x08000, 0x20000};
static const uint32_t kNorGroups5B[] = {0x00, 0x02, 0x04, 0x0E, 0x10};
static const uint32_t kNorSectors5T[] = {0x00000, 0x20000, 0x38000, 0x3A000, 0x3C000};
static const uint32_t kNorGroups5T[] = {0x01, 0x0E, 0x04, 0x08, 0x00};

/* Memory_Datasheets/16/MX29F001.pdf p.2: T 64K, 32K, 8K, 8K, 4K, 4K, 8K boot; B the mirror. */
static const uint32_t kNorSectorsMx001T[] = {0x00000, 0x10000, 0x18000, 0x1A000, 0x1C000, 0x1D000, 0x1E000};
static const uint32_t kNorSectorsMx001B[] = {0x00000, 0x02000, 0x03000, 0x04000, 0x06000, 0x08000, 0x10000};

/* Memory_Datasheets/16/MX29F004.pdf p.3: T 64K x 7, 32K, 8K, 8K, 16K; B the mirror. */
static const uint32_t kNorSectors004T[] = {0x00000, 0x10000, 0x20000, 0x30000, 0x40000, 0x50000,
                                           0x60000, 0x70000, 0x78000, 0x7A000, 0x7C000};
static const uint32_t kNorSectors004B[] = {0x00000, 0x04000, 0x06000, 0x08000, 0x10000, 0x20000,
                                           0x30000, 0x40000, 0x50000, 0x60000, 0x70000};

/* Memory_Datasheets/12/AT49F040.pdf p.2: one array with an optional 16K boot block at 0. */
static const uint32_t kNorSectorsAt49f040[] = {0x00000, 0x04000};

/* -------------------------------------------------------------- folder 12 */

/* Memory_Datasheets/12/AT49F002.pdf: Atmel 1017C-06/98. Bottom boot with /RESET (AT49F002). */
inline const NorSpec& at49f002() {
    static NorSpec s = [] {
        NorSpec e{};
        e.part = "AT49F002";
        e.cite_cmd = "Memory_Datasheets/12/AT49F002.pdf p.5";
        e.cite_status = "Memory_Datasheets/12/AT49F002.pdf p.4";
        e.cite_erase = "Memory_Datasheets/12/AT49F002.pdf p.5";
        e.cite_program = "Memory_Datasheets/12/AT49F002.pdf p.3";
        e.cite_id = "Memory_Datasheets/12/AT49F002.pdf p.6";
        e.cite_abs = "Memory_Datasheets/12/AT49F002.pdf p.5";
        e.cite_reset = "Memory_Datasheets/12/AT49F002.pdf p.3";
        e.cite_lockout = "Memory_Datasheets/12/AT49F002.pdf p.11";
        e.size = 0x40000;
        e.cmd_mask = 0x7FFF;           /* p.11: address format A14-A0 */
        e.unlock1 = 0x5555;
        e.unlock2 = 0x2AAA;
        e.sector_starts = kNorSectors5B;
        e.sector_count = 5;
        e.erase_groups = kNorGroups5B; /* p.5 note 4 */
        e.manufacturer_id = 0x1F;      /* p.6 note 4 */
        e.device_id = 0x07;
        e.id_mask = 0x3FFFF;           /* p.6: A1-A17 = VIL */
        e.va_status = true;            /* p.4: the last byte loaded */
        e.program_us = 50;             /* p.9: tBP max */
        e.program_max_us = 50;
        e.sector_erase_us = 10000000ULL;  /* p.9: tEC max 10 s */
        e.chip_erase_us = 10000000ULL;    /* p.9: tEC max, no typical value */
        e.lock_query = NOR_LQ_BOOT;    /* p.4: 00002H, I/O0 */
        e.lock_address = 0x00002;
        e.lock_bits = 0x01;
        e.boot_start = 0x00000;
        e.boot_size = 0x4000;
        e.lockout = NOR_LOCKOUT_40;    /* p.5, p.11 */
        e.lockout_us = 1000000ULL;     /* p.11: PAUSE 1 second */
        e.reset_line = 21;             /* p.1: pin 1 /RESET; p.3 */
        e.vid = {11500, 12500};        /* p.6 note 3: 12.0 +- 0.5 V */
        e.hw_id_low_mask = 0x3FFFC;    /* p.6: A1-A17 = VIL */
        return e;
    }();
    return s;
}

/* AT49F002N: pin 1 is "DC" (p.1, p.2). */
inline const NorSpec& at49f002n() {
    static NorSpec s = [] {
        NorSpec e = at49f002();
        e.part = "AT49F002N";
        e.reset_line = 0;
        return e;
    }();
    return s;
}

/* AT49F002T: top boot (p.5 note 4), device 08 (p.6 note 4), lock query at
 * 3C002H (p.4). */
inline const NorSpec& at49f002t() {
    static NorSpec s = [] {
        NorSpec e = at49f002();
        e.part = "AT49F002T";
        e.sector_starts = kNorSectors5T;
        e.erase_groups = kNorGroups5T;
        e.device_id = 0x08;
        e.lock_address = 0x3C002;
        e.boot_start = 0x3C000;
        return e;
    }();
    return s;
}

inline const NorSpec& at49f002nt() {
    static NorSpec s = [] {
        NorSpec e = at49f002t();
        e.part = "AT49F002NT";
        e.reset_line = 0;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/12/AT49F002A.pdf: Atmel 3354F-FLASH-2/05. Seven blocks, each erasable on its
 * own (p.4). The document has no DIP package (p.15). */
inline const NorSpec& at49f002a() {
    static NorSpec s = [] {
        NorSpec e = at49f002();
        e.part = "AT49F002A";
        e.cite_cmd = "Memory_Datasheets/12/AT49F002A.pdf p.7";
        e.cite_status = "Memory_Datasheets/12/AT49F002A.pdf p.6";
        e.cite_erase = "Memory_Datasheets/12/AT49F002A.pdf p.4";
        e.cite_program = "Memory_Datasheets/12/AT49F002A.pdf p.5";
        e.cite_id = "Memory_Datasheets/12/AT49F002A.pdf p.14";
        e.cite_abs = "Memory_Datasheets/12/AT49F002A.pdf p.7";
        e.cite_reset = "Memory_Datasheets/12/AT49F002A.pdf p.4";
        e.cite_lockout = "Memory_Datasheets/12/AT49F002A.pdf p.14";
        /* p.7 note 1: A11-A0 decoded; note 2: "Since A11 is don't care, AAA
         * can be replaced with 2AA". The model takes the permissive A10-A0. */
        e.cmd_mask = 0x7FF;
        e.unlock1 = 0x555;
        e.unlock2 = 0x2AA;
        e.sector_starts = kNorSectors002B;
        e.sector_count = 7;
        e.erase_groups = nullptr;      /* p.4: independently erased */
        static const NorId ids[] = {{0x0, 0x1F}, {0x1, 0x07}, {0x3, 0x0F}}; /* p.14 notes 2, 5 */
        e.ids = ids;
        e.id_count = 3;
        e.program_us = 50;             /* p.12: tBP max */
        e.program_max_us = 50;
        e.sector_erase_us = 8000000ULL;   /* p.12: tEC max 8 s */
        e.chip_erase_us = 4000000ULL;     /* p.12: tEC typ 4 s */
        e.vid = {11500, 12500};        /* p.8 note 3 */
        return e;
    }();
    return s;
}

inline const NorSpec& at49f002an() {
    static NorSpec s = [] {
        NorSpec e = at49f002a();
        e.part = "AT49F002AN";
        e.reset_line = 0;
        return e;
    }();
    return s;
}

inline const NorSpec& at49f002at() {
    static NorSpec s = [] {
        NorSpec e = at49f002a();
        e.part = "AT49F002AT";
        e.sector_starts = kNorSectors002BT;
        static const NorId ids[] = {{0x0, 0x1F}, {0x1, 0x08}, {0x3, 0x0F}};
        e.ids = ids;
        e.device_id = 0x08;
        e.lock_address = 0x3C002;      /* p.5 4.6.1 */
        e.boot_start = 0x3C000;
        return e;
    }();
    return s;
}

inline const NorSpec& at49f002ant() {
    static NorSpec s = [] {
        NorSpec e = at49f002at();
        e.part = "AT49F002ANT";
        e.reset_line = 0;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/12/AT49F040.pdf: Atmel 0359C, preliminary. No sector erase (p.3), an optional
 * 16K boot block at 0 (p.2). */
inline const NorSpec& at49f040() {
    static NorSpec s = [] {
        NorSpec e = at49f002();
        e.part = "AT49F040";
        e.cite_cmd = "Memory_Datasheets/12/AT49F040.pdf p.3";
        e.cite_status = "Memory_Datasheets/12/AT49F040.pdf p.3";
        e.cite_erase = "Memory_Datasheets/12/AT49F040.pdf p.2";
        e.cite_program = "Memory_Datasheets/12/AT49F040.pdf p.2";
        e.cite_id = "Memory_Datasheets/12/AT49F040.pdf p.4";
        e.cite_abs = "Memory_Datasheets/12/AT49F040.pdf p.3";
        e.cite_lockout = "Memory_Datasheets/12/AT49F040.pdf p.9";
        e.size = 0x80000;
        e.sector_starts = kNorSectorsAt49f040;
        e.sector_count = 2;
        e.erase_groups = nullptr;
        e.no_sector_erase = true;      /* p.3: no sector erase command */
        e.device_id = 0x13;            /* p.4 note 4 */
        e.id_mask = 0x7FFFF;           /* p.4: A1-A18 = VIL */
        e.program_us = 50;             /* p.7: tBP max */
        e.program_max_us = 50;
        e.chip_erase_us = 10000000ULL;    /* p.7: tEC max 10 s, no typical value */
        e.lock_address = 0x00002;      /* p.2 */
        e.reset_line = 0;              /* p.1: no /RESET pin */
        e.hw_id_low_mask = 0x7FFFC;    /* p.4: A1-A18 = VIL */
        return e;
    }();
    return s;
}

/* -------------------------------------------------------------- folder 13 */

/* Memory_Datasheets/13/W49F002U.pdf: Winbond preliminary Rev A1, June 1999. Top boot, /RESET. */
inline const NorSpec& w49f002u() {
    static NorSpec s = [] {
        NorSpec e = at49f002t();
        e.part = "W49F002U";
        e.cite_cmd = "Memory_Datasheets/13/W49F002U.pdf p.6";
        e.cite_status = "Memory_Datasheets/13/W49F002U.pdf p.5";
        e.cite_erase = "Memory_Datasheets/13/W49F002U.pdf p.6";
        e.cite_program = "Memory_Datasheets/13/W49F002U.pdf p.4";
        e.cite_id = "Memory_Datasheets/13/W49F002U.pdf p.10";
        e.cite_abs = "Memory_Datasheets/13/W49F002U.pdf p.12";
        e.cite_reset = "Memory_Datasheets/13/W49F002U.pdf p.3";
        e.cite_lockout = "Memory_Datasheets/13/W49F002U.pdf p.11";
        e.manufacturer_id = 0xDA;      /* p.5, p.10 */
        e.device_id = 0x0B;
        e.program_us = 50;             /* p.14: TBP max */
        e.program_max_us = 50;
        e.sector_erase_us = 1000000ULL;   /* p.14: TEC max 1 s */
        e.chip_erase_us = 100000ULL;      /* p.14: TEC typ 0.1 s */
        e.lock_address = 0x00002;      /* p.3, p.10: 0002, DQ0 */
        e.id_pause_us = 10;            /* p.10: Pause 10 us */
        e.lockout_us = 1000000ULL;     /* p.11: Pause 1 Sec. */
        e.vid = {11400, 12600};        /* p.5: VHH 12 V +- 5 % */
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/13/W49F002U.pdf p.13 TPU.READ, TPU.WRITE";
        return e;
    }();
    return s;
}

/* -------------------------------------------------------------- folder 14 */

/* Memory_Datasheets/14/SST29SF512-010-020-040.pdf: SST S71160-05, 5/01. 555H/2AAH on A14-A0
 * (p.7 note 1), 128-byte sectors erased with 20H (p.7). */
inline NorSpec sst29sf_base(const char* part, uint32_t size, uint8_t device) {
    NorSpec e{};
    e.part = part;
    e.cite_cmd = "Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.7";
    e.cite_status = "Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.3";
    e.cite_erase = "Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.2";
    e.cite_program = "Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.2";
    e.cite_id = "Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.7";
    e.cite_abs = "Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.8";
    e.size = size;
    e.cmd_mask = 0x7FFF;
    e.unlock1 = 0x555;
    e.unlock2 = 0x2AA;
    e.sector_starts = nor_uniform_sectors(size, 128);
    e.sector_count = (int)(size / 128);
    e.sector_erase_cmd = 0x20;
    e.manufacturer_id = 0xBF;          /* p.3 Table 1 */
    e.device_id = device;
    e.sst_id = true;                   /* p.7 note 5: AMS-A1 = 0 */
    e.lock_query = NOR_LQ_NONE;
    e.program_us = 20;                 /* p.10: TBP max */
    e.program_max_us = 20;
    e.sector_erase_us = 25000;         /* p.10: TSE max */
    e.chip_erase_us = 70000;           /* p.1: typ 70 ms (p.10 TSCE max 100 ms) */
    e.a9_abs_max_mv = 13200;           /* p.8 */
    e.t_pur_us = 100;
    e.t_puw_us = 100;
    e.cite_pu = "Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.9 TPU-READ, TPU-WRITE";
    return e;
}

inline const NorSpec& sst29sf512() {
    static NorSpec s = sst29sf_base("SST29SF512", 0x10000, 0x20);
    return s;
}
inline const NorSpec& sst29sf010() {
    static NorSpec s = sst29sf_base("SST29SF010", 0x20000, 0x22);
    return s;
}
inline const NorSpec& sst29sf020() {
    static NorSpec s = sst29sf_base("SST29SF020", 0x40000, 0x24);
    return s;
}
inline const NorSpec& sst29sf040() {
    static NorSpec s = sst29sf_base("SST29SF040", 0x80000, 0x13);
    return s;
}

/* -------------------------------------------------------------- folder 15 */

/* Memory_Datasheets/15/AM29F010B.pdf: AMD 22336 Rev C+1. "p." is the PDF page (the printed page
 * is one less). Eight 16 KB sectors (p.11 Table 2), no DQ2 (p.19 Table 5). */
inline const NorSpec& am29f010b() {
    static NorSpec s = [] {
        NorSpec e{};
        e.part = "Am29F010B";
        e.cite_cmd = "Memory_Datasheets/15/AM29F010B.pdf p.16";
        e.cite_status = "Memory_Datasheets/15/AM29F010B.pdf p.17";
        e.cite_erase = "Memory_Datasheets/15/AM29F010B.pdf p.14";
        e.cite_program = "Memory_Datasheets/15/AM29F010B.pdf p.13";
        e.cite_id = "Memory_Datasheets/15/AM29F010B.pdf p.12";
        e.cite_abs = "Memory_Datasheets/15/AM29F010B.pdf p.20";
        e.size = 0x20000;
        /* p.16: 555/2AA; the decoded bits are not given. The model takes the
         * permissive A10-A0. */
        e.cmd_mask = 0x7FF;
        e.unlock1 = 0x555;
        e.unlock2 = 0x2AA;
        e.sector_starts = nor_uniform_sectors(0x20000, 0x4000);
        e.sector_count = 8;
        e.manufacturer_id = 0x01;      /* p.12 Table 3 */
        e.device_id = 0x20;
        e.has_dq5 = true;
        e.has_dq3 = true;
        e.va_status = true;            /* p.17 */
        e.program_us = 300;            /* p.29: max */
        e.program_max_us = 300;
        e.sector_erase_us = 15000000ULL;  /* p.29: max 15 s */
        e.chip_erase_us = 1000000ULL;     /* p.29: typ 1 s (max 15 s) */
        e.erase_window_us = 50;        /* p.14 */
        e.suspend_us = 20;             /* p.15 */
        e.protected_program_us = 2;    /* p.17 */
        e.protected_erase_us = 100;
        e.vid = {10500, 12500};        /* p.21 (p.10 12.0 +- 0.5 V) */
        e.a9_abs_max_mv = 13000;       /* p.20 (note 2: 12.5 V DC) */
        return e;
    }();
    return s;
}

/* -------------------------------------------------------------- folder 16 */

/* Memory_Datasheets/16/A29002.pdf: AMIC Feb 2002 V1.0. 555/2AA with A11-A0 decoded (p.11 note 4),
 * continuation 7F at X03 (p.11). A29002T top boot, /RESET on pin 1 (p.2). */
inline const NorSpec& a29002t() {
    static NorSpec s = [] {
        NorSpec e{};
        e.part = "A29002T";
        e.cite_cmd = "Memory_Datasheets/16/A29002.pdf p.11";
        e.cite_status = "Memory_Datasheets/16/A29002.pdf p.12";
        e.cite_erase = "Memory_Datasheets/16/A29002.pdf p.9";
        e.cite_program = "Memory_Datasheets/16/A29002.pdf p.9";
        e.cite_id = "Memory_Datasheets/16/A29002.pdf p.11";
        e.cite_abs = "Memory_Datasheets/16/A29002.pdf p.4";
        e.cite_reset = "Memory_Datasheets/16/A29002.pdf p.5";
        e.size = 0x40000;
        e.cmd_mask = 0xFFF;
        e.unlock1 = 0x555;
        e.unlock2 = 0x2AA;
        e.sector_starts = kNorSectors002BT;
        e.sector_count = 7;
        e.manufacturer_id = 0x37;
        e.device_id = 0x8C;
        static const NorId ids[] = {{0x0, 0x37}, {0x1, 0x8C}, {0x3, 0x7F}};
        e.ids = ids;
        e.id_count = 3;
        e.has_dq5 = true;
        e.has_dq3 = true;
        e.has_dq2 = true;
        e.va_status = true;
        e.program_us = 300;            /* p.25: max */
        e.program_max_us = 300;
        e.sector_erase_us = 8000000ULL;   /* p.25: max 8 s */
        e.chip_erase_us = 8000000ULL;     /* p.25: typ 8 s (max 64 s) */
        e.erase_window_us = 50;        /* p.9 */
        e.suspend_us = 20;             /* p.10 */
        e.protected_program_us = 2;
        e.protected_erase_us = 100;
        e.reset_line = 21;
        e.vid = {10500, 12500};        /* p.16: VID 10.5-12.5 V */
        e.a9_abs_max_mv = 12500;       /* p.4: A9, /OE, /RESET 12.5 V */
        e.oe_abs_max_mv = 12500;
        return e;
    }();
    return s;
}

inline const NorSpec& a29002u() {
    static NorSpec s = [] {
        NorSpec e = a29002t();
        e.part = "A29002U";
        e.sector_starts = kNorSectors002B;
        static const NorId ids[] = {{0x0, 0x37}, {0x1, 0x0D}, {0x3, 0x7F}};
        e.ids = ids;
        e.device_id = 0x0D;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/16/A290021.pdf: the same document; pin 1 is NC (p.2). */
inline const NorSpec& a290021t() {
    static NorSpec s = [] {
        NorSpec e = a29002t();
        e.part = "A290021T";
        e.reset_line = 0;
        return e;
    }();
    return s;
}

inline const NorSpec& a290021u() {
    static NorSpec s = [] {
        NorSpec e = a29002u();
        e.part = "A290021U";
        e.reset_line = 0;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/16/AS29F002.pdf: Alliance preliminary 4/26/99. 5555/2AAA on A14-A0 (p.8),
 * /RESET on pin 1 (p.1, p.5). */
inline const NorSpec& as29f002t() {
    static NorSpec s = [] {
        NorSpec e = a29002t();
        e.part = "AS29F002T";
        e.cite_cmd = "Memory_Datasheets/16/AS29F002.pdf p.8";
        e.cite_status = "Memory_Datasheets/16/AS29F002.pdf p.5";
        e.cite_erase = "Memory_Datasheets/16/AS29F002.pdf p.6";
        e.cite_program = "Memory_Datasheets/16/AS29F002.pdf p.6";
        e.cite_id = "Memory_Datasheets/16/AS29F002.pdf p.4";
        e.cite_abs = "Memory_Datasheets/16/AS29F002.pdf p.17";
        e.cite_reset = "Memory_Datasheets/16/AS29F002.pdf p.5";
        e.cmd_mask = 0x7FFF;
        e.unlock1 = 0x5555;
        e.unlock2 = 0x2AAA;
        e.ids = nullptr;
        e.id_count = 0;
        e.manufacturer_id = 0x52;      /* p.4 */
        e.device_id = 0xB0;
        e.program_us = 300;            /* p.16: max */
        e.program_max_us = 300;
        e.sector_erase_us = 8000000ULL;   /* p.16: max 8 s */
        e.chip_erase_us = 8000000ULL;     /* not given: the model takes the sector erase maximum */
        e.erase_window_us = 80;        /* p.6 */
        e.suspend_us = 15;             /* p.7: 0.2-15 us */
        e.vid = {11500, 12500};        /* p.3: 12.0 +- 0.5 V */
        e.a9_abs_max_mv = 13000;       /* p.17: A9, /OE, /RESET */
        e.oe_abs_max_mv = 13000;
        return e;
    }();
    return s;
}

inline const NorSpec& as29f002b() {
    static NorSpec s = [] {
        NorSpec e = as29f002t();
        e.part = "AS29F002B";
        e.sector_starts = kNorSectors002B;
        e.device_id = 0x34;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/16/F49B002UA.pdf: EFST Rev 1.4, Sep 2006. Top boot, five blocks erased one at
 * a time (p.5), boot block lock 40 (p.6), DQ7 and DQ6 only (p.9). */
inline const NorSpec& f49b002ua() {
    static NorSpec s = [] {
        NorSpec e{};
        e.part = "F49B002UA";
        e.cite_cmd = "Memory_Datasheets/16/F49B002UA.pdf p.6";
        e.cite_status = "Memory_Datasheets/16/F49B002UA.pdf p.9";
        e.cite_erase = "Memory_Datasheets/16/F49B002UA.pdf p.5";
        e.cite_program = "Memory_Datasheets/16/F49B002UA.pdf p.5";
        e.cite_id = "Memory_Datasheets/16/F49B002UA.pdf p.7";
        e.cite_abs = "Memory_Datasheets/16/F49B002UA.pdf p.11";
        e.cite_lockout = "Memory_Datasheets/16/F49B002UA.pdf p.6";
        e.size = 0x40000;
        e.cmd_mask = 0xFFFF;           /* p.6 note 3: A17-A16 don't care */
        e.unlock1 = 0x5555;
        e.unlock2 = 0x2AAA;
        e.sector_starts = kNorSectors5T;
        e.sector_count = 5;
        e.manufacturer_id = 0x8C;
        e.device_id = 0x00;
        static const NorId ids[] = {{0x00, 0x8C}, {0x01, 0x00}, {0x04, 0x7F}, {0x08, 0x7F}, {0x0C, 0x7F}};
        e.ids = ids;                   /* p.7 Table 5 */
        e.id_count = 5;
        e.va_status = true;
        e.program_us = 200;            /* p.21: max */
        e.program_max_us = 200;
        e.sector_erase_us = 5000000ULL;   /* p.21: max 5 s */
        e.chip_erase_us = 3000000ULL;     /* p.21: typ 3 s (max 35 s) */
        e.lock_query = NOR_LQ_NONE;    /* p.5 names a query; no table gives it */
        e.boot_start = 0x3C000;
        e.boot_size = 0x4000;
        e.lockout = NOR_LOCKOUT_40;
        e.vid = {11500, 12500};        /* p.4 */
        e.hw_id_low_mask = kNorNoLowBits;  /* p.4 Table 3: A8-A4 = X */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/16/HY29F002T.pdf: Hynix Rev 4.1, May 2001. 555/2AA on A10-A0 (p.11), top
 * boot, RESET# on pin 1. */
inline const NorSpec& hy29f002t() {
    static NorSpec s = [] {
        NorSpec e = a29002t();
        e.part = "HY29F002T";
        e.cite_cmd = "Memory_Datasheets/16/HY29F002T.pdf p.11";
        e.cite_status = "Memory_Datasheets/16/HY29F002T.pdf p.15";
        e.cite_erase = "Memory_Datasheets/16/HY29F002T.pdf p.12";
        e.cite_program = "Memory_Datasheets/16/HY29F002T.pdf p.12";
        e.cite_id = "Memory_Datasheets/16/HY29F002T.pdf p.11";
        e.cite_abs = "Memory_Datasheets/16/HY29F002T.pdf p.19";
        e.cite_reset = "Memory_Datasheets/16/HY29F002T.pdf p.7";
        e.cmd_mask = 0x7FF;
        e.ids = nullptr;
        e.id_count = 0;
        e.manufacturer_id = 0xAD;
        e.device_id = 0xB0;
        e.program_us = 300;            /* p.25: max */
        e.program_max_us = 300;
        e.sector_erase_us = 8000000ULL;   /* p.25: max 8 s */
        e.chip_erase_us = 7000000ULL;     /* p.25: typ 7 s (max 55 s) */
        e.suspend_us = 20;             /* p.14 */
        e.vid = {11500, 12500};
        e.a9_abs_max_mv = 12500;       /* p.19: A[9], OE#, RESET# */
        e.oe_abs_max_mv = 12500;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/16/M29F002B.pdf: ST July 2000. 555/AAA with A11-A0 decoded (p.8), RPNC on
 * pin 1 of T and B (p.5), a reset from an erase needs 10 us (p.10). */
inline const NorSpec& m29f002t() {
    static NorSpec s = [] {
        NorSpec e = a29002t();
        e.part = "M29F002T";
        e.cite_cmd = "Memory_Datasheets/16/M29F002B.pdf p.8";
        e.cite_status = "Memory_Datasheets/16/M29F002B.pdf p.10";
        e.cite_erase = "Memory_Datasheets/16/M29F002B.pdf p.10";
        e.cite_program = "Memory_Datasheets/16/M29F002B.pdf p.9";
        e.cite_id = "Memory_Datasheets/16/M29F002B.pdf p.6";
        e.cite_abs = "Memory_Datasheets/16/M29F002B.pdf p.3";
        e.cite_reset = "Memory_Datasheets/16/M29F002B.pdf p.5";
        e.cmd_mask = 0xFFF;
        e.unlock1 = 0x555;
        e.unlock2 = 0xAAA;
        e.ids = nullptr;
        e.id_count = 0;
        e.manufacturer_id = 0x20;
        e.device_id = 0xB0;
        e.dq2_one_in_program = true;   /* p.10 Table 10 */
        e.program_us = 2400;           /* p.19: tWHQ7V program max */
        e.program_max_us = 2400;
        e.sector_erase_us = 1000000ULL;   /* p.21: 64 KB typ 1 s; the max is not given */
        e.chip_erase_us = 2400000ULL;     /* p.21: typ 2.4 s (p.19 max 30 s) */
        e.erase_window_us = 50;        /* p.10: 50 to 120 us */
        e.suspend_us = 15;             /* p.10 */
        e.reset_abort_us = 10;         /* p.10 */
        e.vid = {11500, 12500};
        e.a9_abs_max_mv = 13500;
        e.oe_abs_max_mv = 13500;
        e.hw_id_low_mask = kNorNoLowBits;  /* p.6 Table 5: A1 only */
        e.protect_pulse_us = 100;      /* p.23 Figure 14 */
        return e;
    }();
    return s;
}

inline const NorSpec& m29f002b() {
    static NorSpec s = [] {
        NorSpec e = m29f002t();
        e.part = "M29F002B";
        e.sector_starts = kNorSectors002B;
        e.device_id = 0x34;
        return e;
    }();
    return s;
}

inline const NorSpec& m29f002nt() {
    static NorSpec s = [] {
        NorSpec e = m29f002t();
        e.part = "M29F002NT";
        e.reset_line = 0;              /* p.2: pin 1 NC on the NT */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/16/MBM29F002.pdf: Fujitsu DS05-20818-2E. 5555/2AAA on A14-A0 (p.15), /RESET
 * on pin 1, no DIP package. */
inline const NorSpec& mbm29f002t() {
    static NorSpec s = [] {
        NorSpec e = a29002t();
        e.part = "MBM29F002T";
        e.cite_cmd = "Memory_Datasheets/16/MBM29F002.pdf p.15";
        e.cite_status = "Memory_Datasheets/16/MBM29F002.pdf p.18";
        e.cite_erase = "Memory_Datasheets/16/MBM29F002.pdf p.17";
        e.cite_program = "Memory_Datasheets/16/MBM29F002.pdf p.16";
        e.cite_id = "Memory_Datasheets/16/MBM29F002.pdf p.12";
        e.cite_abs = "Memory_Datasheets/16/MBM29F002.pdf p.22";
        e.cite_reset = "Memory_Datasheets/16/MBM29F002.pdf p.20";
        e.cmd_mask = 0x7FFF;
        e.unlock1 = 0x5555;
        e.unlock2 = 0x2AAA;
        e.ids = nullptr;
        e.id_count = 0;
        e.manufacturer_id = 0x04;
        e.device_id = 0xB0;
        e.dq2_one_in_program = true;   /* p.18 Table 5 */
        e.program_us = 500;            /* p.45: max */
        e.program_max_us = 500;
        e.sector_erase_us = 15000000ULL;  /* p.45: max 15 s */
        e.chip_erase_us = 1000000ULL;     /* not given: the model takes the sector erase typical 1 s */
        e.suspend_us = 15;             /* p.17 */
        e.vid = {11500, 12500};        /* p.11 */
        e.a9_abs_max_mv = 13500;       /* p.22 */
        e.oe_abs_max_mv = 13500;
        e.hw_id_low_mask = 0x440;      /* p.10: A6 and A10 low */
        e.protect_pulse_us = 100;      /* p.27: tWPP */
        return e;
    }();
    return s;
}

inline const NorSpec& mbm29f002b() {
    static NorSpec s = [] {
        NorSpec e = mbm29f002t();
        e.part = "MBM29F002B";
        e.sector_starts = kNorSectors002B;
        e.device_id = 0x34;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/16/MX29F001.pdf: Macronix Rev 2.5. 555/2AA on A10-A0 (p.5), chip protect
 * (p.12), no Q2 (p.9), no /RESET. */
inline NorSpec mx_base() {
    NorSpec e{};
    e.cmd_mask = 0x7FF;
    e.unlock1 = 0x555;
    e.unlock2 = 0x2AA;
    e.manufacturer_id = 0xC2;
    e.has_dq5 = true;
    e.has_dq3 = true;
    e.has_dq2 = true;
    e.va_status = true;
    e.program_us = 210;
    e.program_max_us = 210;
    e.sector_erase_us = 8000000ULL;
    e.chip_erase_us = 3000000ULL;
    e.erase_window_us = 30;
    e.suspend_us = 1;                  /* not given: the model suspends in 1 us */
    e.protected_program_us = 2;
    e.protected_erase_us = 100;
    e.vid = {11500, 12500};
    e.a9_abs_max_mv = 13500;
    /* The MX29F002 table gives only A9 13.5 V, but the chip unprotect puts
     * VID on /OE. The model takes 13.5 V on /OE too (the permissive value). */
    e.oe_abs_max_mv = 13500;
    e.hw_id_low_mask = kNorNoLowBits;  /* A6 = X */
    e.protect_pulse_us = 10;           /* tWPP1 */
    e.unprotect_pulse_us = 12000;      /* tWPP2 */
    e.protect_command = true;          /* the protect without 12 V */
    return e;
}

inline const NorSpec& mx29f001t() {
    static NorSpec s = [] {
        NorSpec e = mx_base();
        e.part = "MX29F001T";
        e.cite_cmd = "Memory_Datasheets/16/MX29F001.pdf p.5";
        e.cite_status = "Memory_Datasheets/16/MX29F001.pdf p.9";
        e.cite_erase = "Memory_Datasheets/16/MX29F001.pdf p.8";
        e.cite_program = "Memory_Datasheets/16/MX29F001.pdf p.7";
        e.cite_id = "Memory_Datasheets/16/MX29F001.pdf p.6";
        e.cite_abs = "Memory_Datasheets/16/MX29F001.pdf p.13";
        e.size = 0x20000;
        e.sector_starts = kNorSectorsMx001T;
        e.sector_count = 7;
        e.device_id = 0x18;            /* p.7 Table 3 */
        e.has_dq2 = false;             /* p.9 Table 4 */
        e.chip_erase_us = 3000000ULL;  /* p.37: typ 3 s (max 24 s) */
        e.lock_query = NOR_LQ_CHIP;    /* p.12 */
        e.protect_unit = NOR_PROTECT_CHIP;
        return e;
    }();
    return s;
}

inline const NorSpec& mx29f001b() {
    static NorSpec s = [] {
        NorSpec e = mx29f001t();
        e.part = "MX29F001B";
        e.sector_starts = kNorSectorsMx001B;
        e.device_id = 0x19;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/16/MX29F002-002N.pdf: Macronix PM0547 Rev 1.1. Sector protect, chip
 * unprotect (p.12-13); /RESET on pin 1 of T and B (p.2). */
inline const NorSpec& mx29f002t() {
    static NorSpec s = [] {
        NorSpec e = mx_base();
        e.part = "MX29F002T";
        e.cite_cmd = "Memory_Datasheets/16/MX29F002-002N.pdf p.5";
        e.cite_status = "Memory_Datasheets/16/MX29F002-002N.pdf p.9";
        e.cite_erase = "Memory_Datasheets/16/MX29F002-002N.pdf p.8";
        e.cite_program = "Memory_Datasheets/16/MX29F002-002N.pdf p.7";
        e.cite_id = "Memory_Datasheets/16/MX29F002-002N.pdf p.6";
        e.cite_abs = "Memory_Datasheets/16/MX29F002-002N.pdf p.16";
        e.cite_reset = "Memory_Datasheets/16/MX29F002-002N.pdf p.6";
        e.size = 0x40000;
        e.sector_starts = kNorSectors002BT;
        e.sector_count = 7;
        e.device_id = 0xB0;
        e.reset_line = 21;
        return e;
    }();
    return s;
}

inline const NorSpec& mx29f002b() {
    static NorSpec s = [] {
        NorSpec e = mx29f002t();
        e.part = "MX29F002B";
        e.sector_starts = kNorSectors002B;
        e.device_id = 0x34;
        return e;
    }();
    return s;
}

inline const NorSpec& mx29f002nt() {
    static NorSpec s = [] {
        NorSpec e = mx29f002t();
        e.part = "MX29F002NT";
        e.reset_line = 0;
        return e;
    }();
    return s;
}

inline const NorSpec& mx29f002nb() {
    static NorSpec s = [] {
        NorSpec e = mx29f002b();
        e.part = "MX29F002NB";
        e.reset_line = 0;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/16/MX29F004.pdf: Macronix PM0554 Rev 1.4. 512 KB, no /RESET. */
inline const NorSpec& mx29f004t() {
    static NorSpec s = [] {
        NorSpec e = mx_base();
        e.part = "MX29F004T";
        e.cite_cmd = "Memory_Datasheets/16/MX29F004.pdf p.6";
        e.cite_status = "Memory_Datasheets/16/MX29F004.pdf p.9";
        e.cite_erase = "Memory_Datasheets/16/MX29F004.pdf p.8";
        e.cite_program = "Memory_Datasheets/16/MX29F004.pdf p.8";
        e.cite_id = "Memory_Datasheets/16/MX29F004.pdf p.7";
        e.cite_abs = "Memory_Datasheets/16/MX29F004.pdf p.15";
        e.size = 0x80000;
        e.sector_starts = kNorSectors004T;
        e.sector_count = 11;
        e.device_id = 0x45;
        e.sector_erase_us = 10400000ULL;  /* p.34: max 10.4 s */
        e.chip_erase_us = 4000000ULL;     /* p.34: typ 4 s (max 32 s) */
        return e;
    }();
    return s;
}

inline const NorSpec& mx29f004b() {
    static NorSpec s = [] {
        NorSpec e = mx29f004t();
        e.part = "MX29F004B";
        e.sector_starts = kNorSectors004B;
        e.device_id = 0x46;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/16/MX29F022.pdf: Macronix PM0556 Rev 1.1. /RESET on pin 1 of T and B. */
inline const NorSpec& mx29f022t() {
    static NorSpec s = [] {
        NorSpec e = mx29f002t();
        e.part = "MX29F022T";
        e.cite_cmd = "Memory_Datasheets/16/MX29F022.pdf p.5";
        e.cite_status = "Memory_Datasheets/16/MX29F022.pdf p.9";
        e.cite_erase = "Memory_Datasheets/16/MX29F022.pdf p.8";
        e.cite_program = "Memory_Datasheets/16/MX29F022.pdf p.7";
        e.cite_id = "Memory_Datasheets/16/MX29F022.pdf p.6";
        e.cite_abs = "Memory_Datasheets/16/MX29F022.pdf p.13";
        e.cite_reset = "Memory_Datasheets/16/MX29F022.pdf p.6";
        e.device_id = 0x36;
        e.chip_erase_us = 3000000ULL;  /* p.41: typ 3 s (max 24 s) */
        return e;
    }();
    return s;
}

inline const NorSpec& mx29f022b() {
    static NorSpec s = [] {
        NorSpec e = mx29f022t();
        e.part = "MX29F022B";
        e.sector_starts = kNorSectors002B;
        e.device_id = 0x37;
        return e;
    }();
    return s;
}

inline const NorSpec& mx29f022nt() {
    static NorSpec s = [] {
        NorSpec e = mx29f022t();
        e.part = "MX29F022NT";
        e.reset_line = 0;
        return e;
    }();
    return s;
}

inline const NorSpec& mx29f022nb() {
    static NorSpec s = [] {
        NorSpec e = mx29f022b();
        e.part = "MX29F022NB";
        e.reset_line = 0;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/16/PM29F002.pdf: PMC preliminary Rev 1.1. Five blocks erased one at a time
 * (p.9), a permanent boot block lockout (p.11), DQ7 and DQ6 only (p.5). */
inline const NorSpec& pm29f002t() {
    static NorSpec s = [] {
        NorSpec e{};
        e.part = "PM29F002T";
        e.cite_cmd = "Memory_Datasheets/16/PM29F002.pdf p.7";
        e.cite_status = "Memory_Datasheets/16/PM29F002.pdf p.5";
        e.cite_erase = "Memory_Datasheets/16/PM29F002.pdf p.9";
        e.cite_program = "Memory_Datasheets/16/PM29F002.pdf p.8";
        e.cite_id = "Memory_Datasheets/16/PM29F002.pdf p.7";
        e.cite_abs = "Memory_Datasheets/16/PM29F002.pdf p.12";
        e.cite_lockout = "Memory_Datasheets/16/PM29F002.pdf p.11";
        e.size = 0x40000;
        /* p.7: 555/2AA; the decoded bits are not given. The model takes the
         * permissive A10-A0. */
        e.cmd_mask = 0x7FF;
        e.unlock1 = 0x555;
        e.unlock2 = 0x2AA;
        e.sector_starts = kNorSectors5T;
        e.sector_count = 5;
        e.manufacturer_id = 0x9D;
        e.device_id = 0x1D;
        e.va_status = true;
        e.program_us = 50;             /* p.17: max */
        e.program_max_us = 50;
        e.sector_erase_us = 500000;    /* p.17: max 500 ms */
        e.chip_erase_us = 380000;      /* p.17: typ 380 ms (max 500 ms) */
        e.lock_query = NOR_LQ_BOOT;    /* p.7: BA with A1 = 1, A0 = 0 */
        e.lock_address = 0x3C002;
        e.lock_dont_care = 0x3FFC;
        e.boot_start = 0x3C000;
        e.boot_size = 0x4000;
        e.lockout = NOR_LOCKOUT_40;
        e.lockout_us = 500000;         /* p.11: Pause 500 ms */
        e.lockout_enters_id = true;    /* p.7 note 3 */
        e.vid = {11500, 12500};        /* p.6: 12.0 +- 0.5 V */
        e.a9_abs_max_mv = 13000;       /* p.12 */
        e.hw_id_low_mask = kNorNoLowBits;  /* p.6: A2-A17 = X */
        return e;
    }();
    return s;
}

inline const NorSpec& pm29f002b() {
    static NorSpec s = [] {
        NorSpec e = pm29f002t();
        e.part = "PM29F002B";
        e.sector_starts = kNorSectors5B;
        e.device_id = 0x2D;
        e.lock_address = 0x00002;
        e.boot_start = 0x00000;
        return e;
    }();
    return s;
}

/* -------------------------------------------------------------- folder 17 */

/* Memory_Datasheets/17/A29010.pdf: AMIC v0.3. 555/2AA with A11-A0 decoded (p.11 note 4), command
 * cycles less than 50 us apart (p.11 note 11), four 32 KB sectors. */
inline const NorSpec& a29010() {
    static NorSpec s = [] {
        NorSpec e = a29002u();
        e.part = "A29010";
        e.cite_cmd = "Memory_Datasheets/17/A29010.pdf p.11";
        e.cite_status = "Memory_Datasheets/17/A29010.pdf p.12";
        e.cite_erase = "Memory_Datasheets/17/A29010.pdf p.10";
        e.cite_program = "Memory_Datasheets/17/A29010.pdf p.9";
        e.cite_id = "Memory_Datasheets/17/A29010.pdf p.6";
        e.cite_abs = "Memory_Datasheets/17/A29010.pdf p.4";
        e.cite_cycle = "Memory_Datasheets/17/A29010.pdf p.11";
        e.size = 0x20000;
        e.sector_starts = nor_uniform_sectors(0x20000, 0x8000);
        e.sector_count = 4;
        static const NorId ids[] = {{0x0, 0x37}, {0x1, 0xA4}, {0x3, 0x7F}};
        e.ids = ids;
        e.device_id = 0xA4;
        e.max_cycle_gap_us = 50;
        e.reset_line = 0;
        e.vid = {10500, 12500};        /* p.16 (p.4 12.0 +- 0.5 V) */
        e.a9_abs_max_mv = 12500;
        e.oe_abs_max_mv = 12500;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/17/A29512.pdf: AMIC v0.0. "p." is the PDF page (the printed page is one
 * less). Two 32 KB sectors (p.7), the same device code as the A29010. */
inline const NorSpec& a29512() {
    static NorSpec s = [] {
        NorSpec e = a29010();
        e.part = "A29512";
        e.cite_cmd = "Memory_Datasheets/17/A29512.pdf p.12";
        e.cite_status = "Memory_Datasheets/17/A29512.pdf p.13";
        e.cite_erase = "Memory_Datasheets/17/A29512.pdf p.11";
        e.cite_program = "Memory_Datasheets/17/A29512.pdf p.10";
        e.cite_id = "Memory_Datasheets/17/A29512.pdf p.7";
        e.cite_abs = "Memory_Datasheets/17/A29512.pdf p.5";
        e.cite_cycle = "Memory_Datasheets/17/A29512.pdf p.12";
        e.size = 0x10000;
        e.sector_starts = nor_uniform_sectors(0x10000, 0x8000);
        e.sector_count = 2;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/17/A29040.pdf: AMIC v0.5. 555/2AA with A10-A0 decoded (p.10 note 4). */
inline const NorSpec& a29040() {
    static NorSpec s = [] {
        NorSpec e = a29010();
        e.part = "A29040";
        e.cite_cmd = "Memory_Datasheets/17/A29040.pdf p.10";
        e.cite_status = "Memory_Datasheets/17/A29040.pdf p.11";
        e.cite_erase = "Memory_Datasheets/17/A29040.pdf p.9";
        e.cite_program = "Memory_Datasheets/17/A29040.pdf p.8";
        e.cite_id = "Memory_Datasheets/17/A29040.pdf p.6";
        e.cite_abs = "Memory_Datasheets/17/A29040.pdf p.4";
        e.cite_cycle = "Memory_Datasheets/17/A29040.pdf p.10";
        e.size = 0x80000;
        e.cmd_mask = 0x7FF;
        e.sector_starts = kNorSectors8x64K;
        e.sector_count = 8;
        static const NorId ids[] = {{0x0, 0x37}, {0x1, 0x86}, {0x3, 0x7F}};
        e.ids = ids;
        e.device_id = 0x86;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/17/EN29F010.pdf: Eon Rev. A. 555/2AA, the decoded bits are not given. The
 * manufacturer code 1Ch is at 100h; 000h gives 7Fh (p.8 Table 5). No window
 * and no DQ3 (p.9, p.13). */
inline NorSpec en29f_base() {
    NorSpec e{};
    e.cmd_mask = 0x7FF;                /* not given: the permissive A10-A0 */
    e.unlock1 = 0x555;
    e.unlock2 = 0x2AA;
    e.manufacturer_id = 0x1C;
    e.has_dq5 = true;
    e.has_dq2 = true;
    e.va_status = true;
    e.id_mask = 0x1FF;
    e.hw_id_select = 0x100;            /* p.5: A8 selects 1Ch or 7Fh */
    e.program_us = 200;
    e.program_max_us = 200;
    e.sector_erase_us = 5000000ULL;
    e.chip_erase_us = 3000000ULL;
    e.suspend_us = 20;
    e.protected_program_us = 2;
    e.protected_erase_us = 100;
    e.vid = {10500, 11500};
    e.a9_abs_max_mv = 11500;
    return e;
}

inline const NorSpec& en29f010() {
    static NorSpec s = [] {
        NorSpec e = en29f_base();
        e.part = "EN29F010";
        e.cite_cmd = "Memory_Datasheets/17/EN29F010.pdf p.8";
        e.cite_status = "Memory_Datasheets/17/EN29F010.pdf p.11";
        e.cite_erase = "Memory_Datasheets/17/EN29F010.pdf p.9";
        e.cite_program = "Memory_Datasheets/17/EN29F010.pdf p.9";
        e.cite_id = "Memory_Datasheets/17/EN29F010.pdf p.8";
        e.cite_abs = "Memory_Datasheets/17/EN29F010.pdf p.20";
        e.size = 0x20000;
        e.sector_starts = nor_uniform_sectors(0x20000, 0x4000);
        e.sector_count = 8;
        e.device_id = 0x20;
        static const NorId ids[] = {{0x000, 0x7F}, {0x100, 0x1C}, {0x001, 0x20}};
        e.ids = ids;
        e.id_count = 3;
        return e;
    }();
    return s;
}

inline const NorSpec& en29f512() {
    static NorSpec s = [] {
        NorSpec e = en29f010();
        e.part = "EN29F512";
        e.cite_cmd = "Memory_Datasheets/17/EN29F512.pdf p.8";
        e.cite_status = "Memory_Datasheets/17/EN29F512.pdf p.11";
        e.cite_erase = "Memory_Datasheets/17/EN29F512.pdf p.9";
        e.cite_program = "Memory_Datasheets/17/EN29F512.pdf p.9";
        e.cite_id = "Memory_Datasheets/17/EN29F512.pdf p.8";
        e.cite_abs = "Memory_Datasheets/17/EN29F512.pdf p.20";
        e.size = 0x10000;
        e.sector_starts = nor_uniform_sectors(0x10000, 0x4000);
        e.sector_count = 4;
        e.device_id = 0x21;
        static const NorId ids[] = {{0x000, 0x7F}, {0x100, 0x1C}, {0x001, 0x21}};
        e.ids = ids;
        e.chip_erase_us = 1500000ULL;  /* p.23: typ 1.5 s (max 17.5 s) */
        return e;
    }();
    return s;
}

inline const NorSpec& en29f040() {
    static NorSpec s = [] {
        NorSpec e = en29f_base();
        e.part = "EN29F040";
        e.cite_cmd = "Memory_Datasheets/17/EN29F040.pdf p.8";
        e.cite_status = "Memory_Datasheets/17/EN29F040.pdf p.11";
        e.cite_erase = "Memory_Datasheets/17/EN29F040.pdf p.9";
        e.cite_program = "Memory_Datasheets/17/EN29F040.pdf p.9";
        e.cite_id = "Memory_Datasheets/17/EN29F040.pdf p.8";
        e.cite_abs = "Memory_Datasheets/17/EN29F040.pdf p.20";
        e.size = 0x80000;
        e.sector_starts = kNorSectors8x64K;
        e.sector_count = 8;
        e.device_id = 0x04;
        static const NorId ids[] = {{0x000, 0x7F}, {0x100, 0x1C}, {0x001, 0x7F}, {0x101, 0x04}};
        e.ids = ids;
        e.id_count = 4;
        e.oe_abs_max_mv = 11500;       /* p.20: A9 and OE# */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/17/M29F040B.pdf: ST Apr 2002. 555/2AA on A10-A0 (p.7), Unlock Bypass (p.7),
 * a reset from an erase aborts it in 10 us (p.6). */
inline const NorSpec& m29f040b() {
    static NorSpec s = [] {
        NorSpec e{};
        e.part = "M29F040B";
        e.cite_cmd = "Memory_Datasheets/17/M29F040B.pdf p.7";
        e.cite_status = "Memory_Datasheets/17/M29F040B.pdf p.9";
        e.cite_erase = "Memory_Datasheets/17/M29F040B.pdf p.6";
        e.cite_program = "Memory_Datasheets/17/M29F040B.pdf p.6";
        e.cite_id = "Memory_Datasheets/17/M29F040B.pdf p.5";
        e.cite_abs = "Memory_Datasheets/17/M29F040B.pdf p.3";
        e.size = 0x80000;
        e.cmd_mask = 0x7FF;
        e.unlock1 = 0x555;
        e.unlock2 = 0x2AA;
        e.sector_starts = kNorSectors8x64K;
        e.sector_count = 8;
        e.manufacturer_id = 0x20;
        e.device_id = 0xE2;
        e.has_dq5 = true;
        e.has_dq3 = true;
        e.has_dq2 = true;
        e.va_status = true;            /* p.9 */
        e.unlock_bypass = true;
        e.program_us = 150;            /* p.8: max */
        e.program_max_us = 150;
        e.sector_erase_us = 4000000ULL;   /* p.8: block max 4 s */
        e.chip_erase_us = 5000000ULL;     /* p.8: typ 5 s (max 20 s) */
        e.erase_window_us = 50;        /* p.8 */
        e.suspend_us = 15;             /* p.8 */
        e.reset_abort_us = 10;         /* p.6 */
        e.vid = {11500, 12500};        /* p.12 */
        e.a9_abs_max_mv = 13500;       /* p.3: VID */
        e.hw_id_low_mask = kNorNoLowBits;  /* p.5: others VIL or VIH */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/17/M29F010B.pdf: ST Apr 2002. Eight 16 KB blocks; the same functions. */
inline const NorSpec& m29f010b() {
    static NorSpec s = [] {
        NorSpec e = m29f040b();
        e.part = "M29F010B";
        e.cite_cmd = "Memory_Datasheets/17/M29F010B.pdf p.7";
        e.cite_status = "Memory_Datasheets/17/M29F010B.pdf p.9";
        e.cite_erase = "Memory_Datasheets/17/M29F010B.pdf p.6";
        e.cite_program = "Memory_Datasheets/17/M29F010B.pdf p.6";
        e.cite_id = "Memory_Datasheets/17/M29F010B.pdf p.5";
        e.cite_abs = "Memory_Datasheets/17/M29F010B.pdf p.3";
        e.size = 0x20000;
        e.sector_starts = nor_uniform_sectors(0x20000, 0x4000);
        e.sector_count = 8;
        e.device_id = 0x20;
        e.sector_erase_us = 2000000ULL;   /* p.8: block max 2 s */
        e.chip_erase_us = 1300000ULL;     /* p.8: typ 1.3 s (max 6 s) */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/17/NX29F010.pdf: NexFlash June 2000. 5555/2AAA on A14-A0 (p.7 note 10), no
 * erase suspend, no DQ2. */
inline const NorSpec& nx29f010() {
    static NorSpec s = [] {
        NorSpec e = am29f010b();
        e.part = "NX29F010";
        e.cite_cmd = "Memory_Datasheets/17/NX29F010.pdf p.7";
        e.cite_status = "Memory_Datasheets/17/NX29F010.pdf p.10";
        e.cite_erase = "Memory_Datasheets/17/NX29F010.pdf p.9";
        e.cite_program = "Memory_Datasheets/17/NX29F010.pdf p.8";
        e.cite_id = "Memory_Datasheets/17/NX29F010.pdf p.5";
        e.cite_abs = "Memory_Datasheets/17/NX29F010.pdf p.13";
        e.cmd_mask = 0x7FFF;
        e.unlock1 = 0x5555;
        e.unlock2 = 0x2AAA;
        e.suspend_us = 0;              /* p.7: no erase suspend */
        e.program_us = 300;            /* p.20: max (commercial) */
        e.program_max_us = 300;
        e.vid = {11500, 12500};        /* p.14 */
        e.a9_abs_max_mv = 12500;       /* p.13 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/17/PM39F010-020-040.pdf: PMC Rev 1.2. 555/2AA, the decoded bits are not
 * given (p.9). 4 KB sectors SA/30, 64 KB blocks BA/50 (p.9 Table 3). */
inline NorSpec pm39f_base(const char* part, uint32_t size, uint8_t device) {
    NorSpec e{};
    e.part = part;
    e.cite_cmd = "Memory_Datasheets/17/PM39F010-020-040.pdf p.9";
    e.cite_status = "Memory_Datasheets/17/PM39F010-020-040.pdf p.7";
    e.cite_erase = "Memory_Datasheets/17/PM39F010-020-040.pdf p.7";
    e.cite_program = "Memory_Datasheets/17/PM39F010-020-040.pdf p.6";
    e.cite_id = "Memory_Datasheets/17/PM39F010-020-040.pdf p.9";
    e.cite_abs = "Memory_Datasheets/17/PM39F010-020-040.pdf p.13";
    e.size = size;
    e.cmd_mask = 0x7FF;
    e.unlock1 = 0x555;
    e.unlock2 = 0x2AA;
    e.sector_starts = nor_uniform_sectors(size, 0x1000);
    e.sector_count = (int)(size / 0x1000);
    e.block_erase_cmd = 0x50;
    e.block_size = 0x10000;
    e.manufacturer_id = 0x9D;
    e.device_id = device;
    e.sst_id = true;
    e.lock_query = NOR_LQ_NONE;
    e.program_us = 30;                 /* p.19: max */
    e.program_max_us = 30;
    e.sector_erase_us = 100000;        /* p.19: max 100 ms */
    e.block_erase_us = 100000;
    e.chip_erase_us = 55000;           /* p.19: typ 55 ms (max 100 ms) */
    e.vid = {11500, 12500};            /* p.9 Table 2: VH */
    e.a9_abs_max_mv = 13000;           /* p.13 */
    e.hw_id_low_mask = kNorNoLowBits;  /* p.9: A2-AMS = X */
    return e;
}

inline const NorSpec& pm39f010() {
    static NorSpec s = pm39f_base("PM39F010", 0x20000, 0x1C);
    return s;
}
inline const NorSpec& pm39f020() {
    static NorSpec s = pm39f_base("PM39F020", 0x40000, 0x4D);
    return s;
}
inline const NorSpec& pm39f040() {
    static NorSpec s = pm39f_base("PM39F040", 0x80000, 0x4E);
    return s;
}

/* Memory_Datasheets/17/S29C51002.pdf: SyncMOS V1.0, May 2002. 512-byte sectors (p.9), a 16 KB
 * boot block locked with VH on /OE and A9 (p.10), DQ7 and DQ6 only. */
inline const NorSpec& s29c51002t() {
    static NorSpec s = [] {
        NorSpec e{};
        e.part = "S29C51002T";
        e.cite_cmd = "Memory_Datasheets/17/S29C51002.pdf p.10";
        e.cite_status = "Memory_Datasheets/17/S29C51002.pdf p.10";
        e.cite_erase = "Memory_Datasheets/17/S29C51002.pdf p.9";
        e.cite_program = "Memory_Datasheets/17/S29C51002.pdf p.9";
        e.cite_id = "Memory_Datasheets/17/S29C51002.pdf p.11";
        e.cite_abs = "Memory_Datasheets/17/S29C51002.pdf p.4";
        e.cite_lockout = "Memory_Datasheets/17/S29C51002.pdf p.10";
        e.size = 0x40000;
        e.cmd_mask = 0x7FF;            /* not given: the permissive A10-A0 */
        e.unlock1 = 0x555;
        e.unlock2 = 0x2AA;
        e.sector_starts = nor_uniform_sectors(0x40000, 0x200);
        e.sector_count = 512;
        e.manufacturer_id = 0x40;      /* p.11 */
        e.device_id = 0x02;
        e.id_mask = 0xF;               /* p.11: XXXX0h, XXX1h */
        e.va_status = true;
        e.must_be_erased = true;       /* p.9 */
        e.program_us = 35;             /* p.5: max */
        e.program_max_us = 35;
        e.sector_erase_us = 10000;     /* p.5: max 10 ms */
        e.chip_erase_us = 3000000ULL;  /* p.5: max 3.0 s, no typical value */
        e.lock_query = NOR_LQ_BOOT;    /* p.11: 3CXX2h */
        e.lock_address = 0x3C002;
        e.lock_dont_care = 0xFF0;
        e.boot_start = 0x3C000;
        e.boot_size = 0x4000;
        e.vid = {11500, 12500};        /* p.4 */
        e.a9_abs_max_mv = 13000;       /* p.4: A9 and OE */
        e.oe_abs_max_mv = 13000;
        e.hw_id_low_mask = kNorNoLowBits;
        e.protect_unit = NOR_PROTECT_BOOT;
        e.protect_pulse_us = 1;        /* no width given: the model locks on any pulse */
        return e;
    }();
    return s;
}

inline const NorSpec& s29c51002b() {
    static NorSpec s = [] {
        NorSpec e = s29c51002t();
        e.part = "S29C51002B";
        e.device_id = 0xA2;
        e.lock_address = 0x00002;      /* p.11 Table 3 */
        e.boot_start = 0x00000;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/17/V29C51002.pdf: Mosel Vitelic Rev 2.1. The same die family (p.11). */
inline const NorSpec& v29c51002t() {
    static NorSpec s = [] {
        NorSpec e = s29c51002t();
        e.part = "V29C51002T";
        e.cite_cmd = "Memory_Datasheets/17/V29C51002.pdf p.10";
        e.cite_status = "Memory_Datasheets/17/V29C51002.pdf p.10";
        e.cite_erase = "Memory_Datasheets/17/V29C51002.pdf p.9";
        e.cite_program = "Memory_Datasheets/17/V29C51002.pdf p.10";
        e.cite_id = "Memory_Datasheets/17/V29C51002.pdf p.11";
        e.cite_abs = "Memory_Datasheets/17/V29C51002.pdf p.4";
        e.cite_lockout = "Memory_Datasheets/17/V29C51002.pdf p.10";
        e.program_us = 20;             /* p.5: max */
        e.program_max_us = 20;
        e.chip_erase_us = 2000000ULL;  /* p.5: typ 2 s, no maximum */
        return e;
    }();
    return s;
}

inline const NorSpec& v29c51002b() {
    static NorSpec s = [] {
        NorSpec e = v29c51002t();
        e.part = "V29C51002B";
        e.device_id = 0xA2;
        e.lock_address = 0x00002;
        e.boot_start = 0x00000;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/17/W39F010.pdf: Winbond Rev A2, June 2002. 4 KB pages erased with PA/50
 * (p.8), a boot block lockout 70 at the top or the bottom (p.8), 10 us
 * pauses at the ID entry and exit (p.13). */
inline const NorSpec& w39f010() {
    static NorSpec s = [] {
        NorSpec e{};
        e.part = "W39F010";
        e.cite_cmd = "Memory_Datasheets/17/W39F010.pdf p.8";
        e.cite_status = "Memory_Datasheets/17/W39F010.pdf p.6";
        e.cite_erase = "Memory_Datasheets/17/W39F010.pdf p.6";
        e.cite_program = "Memory_Datasheets/17/W39F010.pdf p.5";
        e.cite_id = "Memory_Datasheets/17/W39F010.pdf p.13";
        e.cite_abs = "Memory_Datasheets/17/W39F010.pdf p.14";
        e.cite_lockout = "Memory_Datasheets/17/W39F010.pdf p.12";
        e.size = 0x20000;
        e.cmd_mask = 0x7FFF;           /* p.8 note 1: A14-A0 */
        e.unlock1 = 0x5555;
        e.unlock2 = 0x2AAA;
        e.sector_starts = nor_uniform_sectors(0x20000, 0x1000);
        e.sector_count = 32;
        e.sector_erase_cmd = 0x50;
        e.manufacturer_id = 0xDA;
        e.device_id = 0xA1;
        e.sst_id = true;
        e.va_status = true;
        e.program_us = 50;             /* p.16: TBP max */
        e.program_max_us = 50;
        e.sector_erase_us = 25000;     /* p.16: TEP max */
        e.chip_erase_us = 50000;       /* p.16: TEC typ 50 ms (max 100 ms) */
        e.id_pause_us = 10;
        e.lock_query = NOR_LQ_BOOT;    /* p.13 note 4: DQ0 or DQ1 */
        e.lock_address = 0x00002;
        e.lock_address2 = 0x1FFF2;
        e.lock_bits = 0x03;
        e.boot_start = 0x00000;
        e.boot_size = 0x4000;
        e.boot2_start = 0x1C000;
        e.lockout = NOR_LOCKOUT_70;
        e.lockout_us = 50;             /* p.12: Pause TBP */
        e.a9_abs_max_mv = 13000;       /* p.14 */
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/17/W39F010.pdf p.17 TPU.READ, TPU.WRITE";
        return e;
    }();
    return s;
}

/* Am29F002NBT (AM29F002B.pdf): pin 1 is NC (p.6). */
inline const NorSpec& am29f002nbt() {
    static NorSpec s = [] {
        NorSpec e = am29f002bt();
        e.part = "Am29F002NBT";
        e.reset_line = 0;
        return e;
    }();
    return s;
}

}  // namespace ds
