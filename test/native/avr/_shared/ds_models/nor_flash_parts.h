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
 *   RESET# on pin 1 (the Am29F002NBT has none, p.6): low stops the part,
 *   the outputs are off and the part ignores all reads and writes
 *                              p.10                -           am29f002bt_truth_table  am29f002bt_*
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
 * THE PARTS OF Memory_Datasheets FOLDERS 12-17 AND 47 (the specs below), AND
 * THE OTHER PARTS OF AM29F002B.pdf AND SST39SF0x0A.pdf. "<p>" is the part name. Each part has the eight reference self-tests
 * NOR_PART_SELFTESTS (<p>_program, _toggle_bit, _chip_erase, _sector_erase,
 * _software_id, _lock_query, _hardware_id, _reset_pin). Each part with a
 * database row has the part table of the firmware suite (<p>_write,
 * _chip_erase, _slow_chip_erase, _sector_erase, _chip_id, _lock_status,
 * _read).
 * The pages are in the cite_* fields of each spec; the DIP pinout is in
 * pinout.
 *   Program, status (DQ7, DQ6; DQ5, DQ3, DQ2 where the part has them)
 *                              cite_program, cite_status
 *                                                  program_not_erased (S/F/V29C5100x)
 *                                                              <p>_program <p>_toggle_bit
 *                                                                                      <p>_write
 *   Chip erase, sector or block erase with the group of each block
 *                              cite_erase, cite_cmd
 *                                                  no_sector_erase (AT49F040, AT49F040T)
 *                                                              <p>_chip_erase <p>_sector_erase
 *                                                              w49f002u_mmb1_erase_takes_the_parameter_blocks
 *                                                              at49f002_boot_block_sector_erase_does_nothing
 *                                                              sst29sf040_sector_erase_code_20 pm39f040_block_erase
 *                                                                                      <p>_chip_erase <p>_slow_chip_erase
 *                                                                                      <p>_sector_erase
 *   Unlock decode (cmd_mask) and the time between cycles (A29010, A29512)
 *                              cite_cmd, cite_cycle
 *                                                  cycle_gap   a29010_unlock_decodes_a11
 *                                                                                      all
 *   Unlock bypass and the reset that ends an erase (M29F040B, M29F010B,
 *   M29F002)                   cite_cmd, cite_erase
 *                                                  reset_wait  m29f040b_unlock_bypass m29f040b_reset_ends_an_erase
 *                                                                                      <p>_slow_chip_erase
 *   Software ID (ids, id_mask; the EN29F A8 select; the ID pause of the
 *   Winbond parts)             cite_id             id_address id_pause
 *                                                              <p>_software_id en29f040_configuration_code
 *                                                              at49f002a_additional_device_code
 *                                                                                      <p>_chip_id
 *   Lock query: per sector, per chip, or one or two boot block addresses
 *   with the defined bits (lock_bits)
 *                              cite_id, cite_lockout
 *                                                  id_address  <p>_lock_query
 *                                                                                      <p>_lock_status
 *   Boot block lockout 40h (AT49F, PM29F002: lockout_enters_id) or 70h
 *   with a write in the block (W39F010, two blocks)
 *                              cite_lockout        lockout_pause
 *                                                              at49f002_boot_block_lockout pm29f002_boot_block_lockout
 *                                                              w39f010_top_boot_block_lockout -
 *   Sector or chip protect with A9 and /OE at VID, the unprotect with A6
 *   high, the protect without 12 V (Macronix), the boot block lock
 *   (S/F/V29C5100x)            cite_id             vh_level hw_id_address
 *                                                              mx29f001_chip_protect_and_unprotect_12v
 *                                                              mx29f001_chip_protect_without_12v
 *                                                              mx29f002_sector_protect s29c51002t_boot_block_lock -
 *   Hardware ID (A9 at VID; the low bits of each part; A10 on the
 *   EN29F)                     cite_id             vh_level hw_id_address
 *                                                              <p>_hardware_id -
 *   /RESET on pin 1 (reset_line 21): low stops the part, outputs high
 *   impedance, reads and writes ignored
 *                              cite_reset          -           <p>_reset_pin <p>_truth_table
 *                                                                                      all
 */

#pragma once

#include <string.h>

#include <algorithm>
#include <initializer_list>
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

/* ------------------------------------------------------------------------
 * The truth tables (truth_table.h), copied row by row from the mode table of
 * each datasheet ("Device Bus Operations", "Operating Modes") and its
 * hardware autoselect table. The parts have no CS2 and no VPP pin: those
 * columns are X. The aux column is RESET# (the reset_line bus line); it is X
 * on a part without the pin. A row that sets A1, A6, A8 or other address
 * pins runs at the addresses of NorSpec::truth_address.
 *
 * The Reset row (RESET# L, the other pins X) is STANDBY: the part ignores
 * all reads and writes while RESET# is low and its outputs are off
 * (AM29F002B.pdf p.10). Write Inhibit and Program Inhibit ("High-Z/DOUT")
 * are WRITE_INHIBIT. A row that the datasheet gives after a command (the
 * software ID, the verify after the protect without 12 V) has its bus
 * writes in NorSpec::truth_setup.
 *
 * Rows that the checker cannot run are left out, each with a comment:
 *   - RESET#, /CE or /WE at VID: the socket has no high voltage there.
 * ---------------------------------------------------------------------- */

/* One row of a NOR truth table: /CE, /OE, /WE, A9, A0 and RESET#. */
inline TruthRow nor_row(const char* name, T ce, T oe, T we, T a9, T a0, T rst, Mode mode,
                        Pulse pulse = Pulse::NONE) {
    return {name, ce, oe, we, T::X, T::X, a9, a0, rst, mode, pulse};
}

/* AM29F040B.pdf p.6 Table 1 Device Bus Operations and p.8 Table 3 Autoselect
 * Codes (High Voltage Method). */
inline TruthTable nor_tt_am29f040b() {
    return {"AM29F040B.pdf p.6 Table 1 Device Bus Operations, p.8 Table 3 Autoselect Codes",
            {
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, T::X, Mode::READ),
                nor_row("Write", T::L, T::H, T::L, T::X, T::X, T::X, Mode::WRITE),
                /* CE# at VCC +- 0.5 V */
                nor_row("CMOS Standby", T::H, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY),
                nor_row("TTL Standby", T::H, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY),
                nor_row("Output Disable", T::L, T::H, T::H, T::X, T::X, T::X, Mode::OUTPUT_DISABLE),
                /* Table 3 has no CE#, OE#, WE# columns: the read levels of
                 * Table 1. A6 VIL, A1 VIL. */
                nor_row("Manufacturer ID: AMD", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
                nor_row("Device ID: Am29F040B", T::L, T::L, T::H, T::VPE, T::H, T::X, Mode::ID),
                /* A6 VIL, A1 VIH; 00h: the sector is not protected */
                nor_row("Sector Protection Verification", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
            }};
}

/* AM29F002B.pdf p.9 Table 1 and p.11 Table 4, top boot. rst: RESET# H, or X
 * on the Am29F002NB ("n/a Am29F002NB"). */
inline TruthTable nor_tt_am29f002bt(T rst) {
    TruthTable t = {"AM29F002B.pdf p.9 Table 1 Device Bus Operations, p.11 Table 4 Autoselect Codes",
            {
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, rst, Mode::READ),
                nor_row("Write", T::L, T::H, T::L, T::X, T::X, rst, Mode::WRITE),
                /* CE# at VCC +- 0.5 V */
                nor_row("CMOS Standby", T::H, T::X, T::X, T::X, T::X, rst, Mode::STANDBY),
                nor_row("TTL Standby", T::H, T::X, T::X, T::X, T::X, rst, Mode::STANDBY),
                nor_row("Output Disable", T::L, T::H, T::H, T::X, T::X, rst, Mode::OUTPUT_DISABLE),
                /* Not here: "Temporary Sector Unprotect" (RESET# at VID).
                 * Table 4 has no RESET# column: rst as in the Read row. A6 L,
                 * A1 L. */
                nor_row("Manufacturer ID: AMD", T::L, T::L, T::H, T::VPE, T::L, rst, Mode::ID),
                /* The Bottom Boot Block row (34h) is the Am29F002BB. */
                nor_row("Device ID (Top Boot Block)", T::L, T::L, T::H, T::VPE, T::H, rst, Mode::ID),
                /* SA, A6 L, A1 H */
                nor_row("Sector Protection Verification", T::L, T::L, T::H, T::VPE, T::L, rst, Mode::ID),
            }};
    if (rst != T::X) {
        t.rows.push_back(nor_row("Reset (n/a on Am29F002NB)", T::X, T::X, T::X, T::X, T::X, T::L, Mode::STANDBY));
    }
    return t;
}

/* Memory_Datasheets/15/AM29F010B.pdf p.10 Table 1 and p.11 Table 3. */
inline TruthTable nor_tt_am29f010b() {
    return {"Memory_Datasheets/15/AM29F010B.pdf p.10 Table 1 Device Bus Operations, p.11 Table 3 Autoselect Codes",
            {
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, T::X, Mode::READ),
                nor_row("Write", T::L, T::H, T::L, T::X, T::X, T::X, Mode::WRITE),
                /* CE# at VCC +- 0.5 V */
                nor_row("Standby", T::H, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY),
                nor_row("Output Disable", T::L, T::H, T::H, T::X, T::X, T::X, Mode::OUTPUT_DISABLE),
                /* Not here: "Hardware Reset" X X X, High-Z. The part has no
                 * RESET# pin, and the row has no level that selects it. */
                nor_row("Manufacturer ID: AMD", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
                nor_row("Device ID: Am29F010B", T::L, T::L, T::H, T::VPE, T::H, T::X, Mode::ID),
                /* SA, A6 L, A1 H */
                nor_row("Sector Protection Verification", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
            }};
}

/* HY29F040A.pdf p.4 Table 1 Bus Operations. */
inline TruthTable nor_tt_hy29f040a() {
    return {"HY29F040A.pdf p.4 Table 1 Bus Operations",
            {
                /* A1 L, A6 L */
                nor_row("Electronic ID Manufacturer Code", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
                nor_row("Electronic ID Device Code", T::L, T::L, T::H, T::VPE, T::H, T::X, Mode::ID),
                /* Note 3: /WE can be VIL (NorSpec::read_we_low). */
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, T::X, Mode::READ),
                nor_row("Standby", T::H, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY),
                nor_row("Output Disable", T::L, T::H, T::H, T::X, T::X, T::X, Mode::OUTPUT_DISABLE),
                nor_row("Write", T::L, T::H, T::L, T::X, T::X, T::X, Mode::WRITE),
                /* The protect pulse programs the protect bit of the sector. */
                nor_row("Enable Sector Protect", T::L, T::VPE, T::L, T::VPE, T::X, T::X, Mode::PROGRAM),
                /* A1 H, A6 L */
                nor_row("Verify Sector Protect", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
            }};
}

/* SST39SF0x0A.pdf p.8 Table 4-1 Operation Modes Selection. Program, Erase
 * and the software ID entry are bus write cycles of the command sequences
 * of Table 4-2. */
inline TruthTable nor_tt_sst39sf() {
    return {"SST39SF0x0A.pdf p.8 Table 4-1 Operation Modes Selection",
            {
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, T::X, Mode::READ),
                nor_row("Program", T::L, T::H, T::L, T::X, T::X, T::X, Mode::WRITE),
                nor_row("Erase", T::L, T::H, T::L, T::X, T::X, T::X, Mode::WRITE),
                nor_row("Standby", T::H, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY),
                nor_row("Write Inhibit", T::X, T::L, T::X, T::X, T::X, T::X, Mode::WRITE_INHIBIT),
                nor_row("Write Inhibit", T::X, T::X, T::H, T::X, T::X, T::X, Mode::WRITE_INHIBIT),
                nor_row("Product Identification Software Mode", T::L, T::H, T::L, T::X, T::X, T::X, Mode::WRITE),
            }};
}

/* Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.6 Table 3 Operation Modes
 * Selection. */
inline TruthTable nor_tt_sst29sf() {
    return {"Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.6 Table 3 Operation Modes Selection",
            {
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, T::X, Mode::READ),
                nor_row("Program", T::L, T::H, T::L, T::X, T::X, T::X, Mode::WRITE),
                nor_row("Erase", T::L, T::H, T::L, T::X, T::X, T::X, Mode::WRITE),
                nor_row("Standby", T::H, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY),
                nor_row("Write Inhibit", T::X, T::L, T::X, T::X, T::X, T::X, Mode::WRITE_INHIBIT),
                nor_row("Write Inhibit", T::X, T::X, T::H, T::X, T::X, T::X, Mode::WRITE_INHIBIT),
                /* After the Software ID Entry of Table 4. Note 5: AMS-A1 =
                 * 0, A0 selects the code. */
                nor_row("Product Identification Software Mode", T::L, T::L, T::H, T::L, T::X, T::X, Mode::ID),
            }};
}

/* The Atmel "Operating Modes" table: Memory_Datasheets/12/AT49F002.pdf p.6,
 * AT49F002A.pdf p.8. rst: RESET VIH, or X on the AT49F002(A)N(T) (note 6). */
inline TruthTable nor_tt_at49f002(const char* cite, T rst) {
    TruthTable t = {cite,
            {
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, rst, Mode::READ),
                nor_row("Program/Erase", T::L, T::H, T::L, T::X, T::X, rst, Mode::WRITE),
                nor_row("Standby/Write Inhibit", T::H, T::X, T::X, T::X, T::X, rst, Mode::STANDBY),
                nor_row("Program Inhibit", T::X, T::X, T::H, T::X, T::X, rst, Mode::WRITE_INHIBIT),
                nor_row("Program Inhibit", T::X, T::L, T::X, T::X, T::X, rst, Mode::WRITE_INHIBIT),
                nor_row("Output Disable", T::X, T::H, T::X, T::X, T::X, rst, Mode::OUTPUT_DISABLE),
                /* The Product Identification rows have no RESET entry: rst
                 * as in the Read row. A1 - A17 = VIL, A9 = VH. */
                nor_row("Product Identification Hardware (Manufacturer Code)", T::L, T::L, T::H, T::VPE, T::L, rst,
                        Mode::ID),
                nor_row("Product Identification Hardware (Device Code)", T::L, T::L, T::H, T::VPE, T::H, rst,
                        Mode::ID),
                /* Note 5: after the Software Product Identification Entry.
                 * The row prints no /CE, /OE, /WE levels: the read levels of
                 * the Hardware rows. A1 - A17 = VIL. */
                nor_row("Product Identification Software (Manufacturer Code)", T::L, T::L, T::H, T::L, T::L, rst,
                        Mode::ID),
                nor_row("Product Identification Software (Device Code)", T::L, T::L, T::H, T::L, T::H, rst, Mode::ID),
            }};
    if (rst != T::X) {
        t.rows.push_back(nor_row("Reset", T::X, T::X, T::X, T::X, T::X, T::L, Mode::STANDBY));
    }
    return t;
}

/* Memory_Datasheets/12/AT49F040.pdf p.4 and Memory_Datasheets/47/AT49F040T.pdf
 * p.5 Operating Modes (no RESET pin). */
inline TruthTable nor_tt_at49f040(const char* cite = "Memory_Datasheets/12/AT49F040.pdf p.4 Operating Modes") {
    return {cite,
            {
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, T::X, Mode::READ),
                nor_row("Program", T::L, T::H, T::L, T::X, T::X, T::X, Mode::WRITE),
                nor_row("Standby/Write Inhibit", T::H, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY),
                nor_row("Program Inhibit", T::X, T::X, T::H, T::X, T::X, T::X, Mode::WRITE_INHIBIT),
                nor_row("Program Inhibit", T::X, T::L, T::X, T::X, T::X, T::X, Mode::WRITE_INHIBIT),
                nor_row("Output Disable", T::X, T::H, T::X, T::X, T::X, T::X, Mode::OUTPUT_DISABLE),
                /* A1 - A18 = VIL, A9 = VH. */
                nor_row("Product Identification Hardware (Manufacturer Code)", T::L, T::L, T::H, T::VPE, T::L, T::X,
                        Mode::ID),
                nor_row("Product Identification Hardware (Device Code)", T::L, T::L, T::H, T::VPE, T::H, T::X,
                        Mode::ID),
                /* Note 5: after the Software Product Identification Entry.
                 * The row prints no /CE, /OE, /WE levels: the read levels of
                 * the Hardware rows. A1 - A18 = VIL. */
                nor_row("Product Identification Software (Manufacturer Code)", T::L, T::L, T::H, T::L, T::L, T::X,
                        Mode::ID),
                nor_row("Product Identification Software (Device Code)", T::L, T::L, T::H, T::L, T::H, T::X, Mode::ID),
            }};
}

/* Memory_Datasheets/13/W49F002U.pdf p.5 Operating Mode Selection. */
inline TruthTable nor_tt_w49f002u() {
    return {"Memory_Datasheets/13/W49F002U.pdf p.5 Operating Mode Selection",
            {
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, T::H, Mode::READ),
                nor_row("Write", T::L, T::H, T::L, T::X, T::X, T::H, Mode::WRITE),
                nor_row("Standby", T::H, T::X, T::X, T::X, T::X, T::H, Mode::STANDBY),
                nor_row("Write Inhibit", T::X, T::L, T::X, T::X, T::X, T::H, Mode::WRITE_INHIBIT),
                nor_row("Write Inhibit", T::X, T::X, T::H, T::X, T::X, T::H, Mode::WRITE_INHIBIT),
                nor_row("Output Disable", T::X, T::H, T::X, T::X, T::X, T::H, Mode::OUTPUT_DISABLE),
                /* RESET is the first column of the table. */
                nor_row("Reset Mode", T::X, T::X, T::X, T::X, T::X, T::L, Mode::STANDBY),
                /* A1-A17 = VIL, A9 = VHH. */
                nor_row("Product ID (Manufacturer Code)", T::L, T::L, T::H, T::VPE, T::L, T::H, Mode::ID),
                nor_row("Product ID (Device Code)", T::L, T::L, T::H, T::VPE, T::H, T::H, Mode::ID),
            }};
}

/* Memory_Datasheets/17/W39F010.pdf p.7 Device Bus Operations. */
inline TruthTable nor_tt_w39f010() {
    return {"Memory_Datasheets/17/W39F010.pdf p.7 Device Bus Operations",
            {
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, T::X, Mode::READ),
                nor_row("Write", T::L, T::H, T::L, T::X, T::X, T::X, Mode::WRITE),
                nor_row("Standby", T::H, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY),
                nor_row("Write Inhibit", T::X, T::L, T::X, T::X, T::X, T::X, Mode::WRITE_INHIBIT),
                nor_row("Write Inhibit", T::X, T::X, T::H, T::X, T::X, T::X, Mode::WRITE_INHIBIT),
                nor_row("Output Disable", T::L, T::H, T::H, T::X, T::X, T::X, Mode::OUTPUT_DISABLE),
            }};
}

/* The AMIC Device Bus Operations table and Autoselect Codes (High Voltage
 * Method) table: A29002.pdf p.4 Table 1, p.6 Table 4; A29010.pdf p.4
 * Table 1, p.6 Table 3; A29040.pdf p.4 Table 1, p.6 Table 3; A29512.pdf p.5
 * Table 1, p.7 Table 3. rst: RESET H on the A29002, X on the parts without
 * the pin. */
inline TruthTable nor_tt_amic(const char* cite, T rst) {
    TruthTable t = {cite,
            {
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, rst, Mode::READ),
                nor_row("Write", T::L, T::H, T::L, T::X, T::X, rst, Mode::WRITE),
                /* CE (and RESET) at VCC +- 0.5 V */
                nor_row("CMOS Standby", T::H, T::X, T::X, T::X, T::X, rst, Mode::STANDBY),
                nor_row("TTL Standby", T::H, T::X, T::X, T::X, T::X, rst, Mode::STANDBY),
                nor_row("Output Disable", T::L, T::H, T::H, T::X, T::X, rst, Mode::OUTPUT_DISABLE),
                /* Not here (A29002): "Temporary Sector Unprotect" (RESET at
                 * VID). The autoselect
                 * table: CE = VIL, OE = VIL and WE = VIH (its note), RESET as
                 * in the Read row. A6 VIL, A1 VIL. */
                nor_row("Manufacturer ID: AMIC", T::L, T::L, T::H, T::VPE, T::L, rst, Mode::ID),
                nor_row("Device ID", T::L, T::L, T::H, T::VPE, T::H, rst, Mode::ID),
                /* A6 VIL, A1 VIH */
                nor_row("Sector Protection Verification", T::L, T::L, T::H, T::VPE, T::L, rst, Mode::ID),
                nor_row("Continuation ID", T::L, T::L, T::H, T::VPE, T::H, rst, Mode::ID),
            }};
    if (rst != T::X) {
        t.rows.push_back(nor_row("Reset", T::X, T::X, T::X, T::X, T::X, T::L, Mode::STANDBY));
    }
    return t;
}

/* Memory_Datasheets/16/AS29F002.pdf p.3 Operating modes (RESET on pin 1). */
inline TruthTable nor_tt_as29f002() {
    return {"Memory_Datasheets/16/AS29F002.pdf p.3 Operating modes",
            {
                /* A1 L, A6 L */
                nor_row("ID read MFR code", T::L, T::L, T::H, T::VPE, T::L, T::H, Mode::ID),
                nor_row("ID read device code", T::L, T::L, T::H, T::VPE, T::H, T::H, Mode::ID),
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, T::H, Mode::READ),
                nor_row("Standby", T::H, T::X, T::X, T::X, T::X, T::H, Mode::STANDBY),
                nor_row("Output disable", T::L, T::H, T::H, T::X, T::X, T::H, Mode::OUTPUT_DISABLE),
                nor_row("Write", T::L, T::H, T::L, T::X, T::X, T::H, Mode::WRITE),
                /* WE "Pulse/L"; A1 H, A6 L. The pulse programs the protect bit. */
                nor_row("Enable sector protect", T::L, T::VPE, T::L, T::VPE, T::L, T::H, Mode::PROGRAM, Pulse::WE),
                /* A1 H, A6 H */
                nor_row("Sector unprotect", T::L, T::VPE, T::L, T::VPE, T::L, T::H, Mode::PROGRAM, Pulse::WE),
                /* A1 H, A6 L */
                nor_row("Verify sector protect", T::L, T::L, T::H, T::VPE, T::L, T::H, Mode::ID),
                nor_row("Hardware reset", T::X, T::X, T::X, T::X, T::X, T::L, Mode::STANDBY),
                /* Not here: "Temporary sector unprotect" (RESET at VID). */
            }};
}

/* Memory_Datasheets/16/F49B002UA.pdf p.4 Table 2 Operation Modes Selection and
 * Table 3 Auto-Select Mode (High Voltage Method). */
inline TruthTable nor_tt_f49b002ua() {
    return {"Memory_Datasheets/16/F49B002UA.pdf p.4 Table 2 Operation Modes Selection, Table 3 Auto-Select Mode",
            {
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, T::X, Mode::READ),
                nor_row("Write", T::L, T::H, T::L, T::X, T::X, T::X, Mode::WRITE),
                nor_row("Output Disable", T::L, T::H, T::H, T::X, T::X, T::X, Mode::OUTPUT_DISABLE),
                nor_row("Standby", T::H, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY),
                /* Table 3 ("Auto-select: See Table 3"): four rows "(Manufacturer
                 * ID:EFST)", A3 and A2 in the name. A8-A4 X, A1 L. */
                nor_row("Manufacturer ID:EFST (A3 L, A2 H)", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
                nor_row("Manufacturer ID:EFST (A3 H, A2 L)", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
                nor_row("Manufacturer ID:EFST (A3 H, A2 H)", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
                nor_row("Manufacturer ID:EFST (A3 L, A2 L)", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
                /* A3 L, A2 L, A1 L */
                nor_row("Device ID: F49B002UA", T::L, T::L, T::H, T::VPE, T::H, T::X, Mode::ID),
            }};
}

/* Memory_Datasheets/16/HY29F002T.pdf p.5 Table 2 Normal Bus Operations and p.6
 * Table 3 Bus Operations Requiring High Voltage. */
inline TruthTable nor_tt_hy29f002t() {
    return {"Memory_Datasheets/16/HY29F002T.pdf p.5 Table 2 Normal Bus Operations, p.6 Table 3 Bus Operations "
            "Requiring High Voltage",
            {
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, T::H, Mode::READ),
                nor_row("Write", T::L, T::H, T::L, T::X, T::X, T::H, Mode::WRITE),
                nor_row("Output Disable", T::L, T::H, T::H, T::X, T::X, T::H, Mode::OUTPUT_DISABLE),
                nor_row("CE# TTL Standby", T::H, T::X, T::X, T::X, T::X, T::H, Mode::STANDBY),
                /* CE# and RESET# at VCC +- 0.5V */
                nor_row("CE# CMOS Standby", T::H, T::X, T::X, T::X, T::X, T::H, Mode::STANDBY),
                nor_row("Hardware Reset (TTL Standby)", T::X, T::X, T::X, T::X, T::X, T::L, Mode::STANDBY),
                /* RESET# at VSS +- 0.5V */
                nor_row("Hardware Reset (CMOS Standby)", T::X, T::X, T::X, T::X, T::X, T::L, Mode::STANDBY),
                /* Table 3 prints WE# X with note 3 "See text": p.8 Figure 1
                 * gives WE# = VIL for tWPP1, then WE# = VIH (a pulse). */
                nor_row("Sector Protect", T::L, T::VPE, T::L, T::VPE, T::X, T::H, Mode::PROGRAM, Pulse::WE),
                /* Not here: "Sector Unprotect" (CE# at VID) and "Temporary
                 * Sector Unprotect" (RESET# at VID). A6 L, A1 L. */
                nor_row("Manufacturer Code", T::L, T::L, T::H, T::VPE, T::L, T::H, Mode::ID),
                nor_row("Device Code", T::L, T::L, T::H, T::VPE, T::H, T::H, Mode::ID),
                /* SA, A6 L, A1 H; 0x00 unprotected */
                nor_row("Sector Protection Verification", T::L, T::L, T::H, T::VPE, T::L, T::H, Mode::ID),
            }};
}

/* Memory_Datasheets/16/M29F002B.pdf p.6 Table 4 User Bus Operations and Table 5
 * Read Electronic Signature. rst: RPNC "VIH/NC", X on the M29F002NT (note
 * 6). device: the Table 5 row of the part. */
inline TruthTable nor_tt_m29f002(T rst, const char* device) {
    TruthTable t = {"Memory_Datasheets/16/M29F002B.pdf p.6 Table 4 User Bus Operations, Table 5 Read Electronic Signature",
            {
                nor_row("Read Byte", T::L, T::L, T::H, T::X, T::X, rst, Mode::READ),
                nor_row("Write Byte", T::L, T::H, T::L, T::X, T::X, rst, Mode::WRITE),
                nor_row("Output Disable", T::L, T::H, T::H, T::X, T::X, rst, Mode::OUTPUT_DISABLE),
                nor_row("Standby", T::H, T::X, T::X, T::X, T::X, rst, Mode::STANDBY),
                nor_row("Block Protection", T::L, T::VPE, T::L, T::VPE, T::X, rst, Mode::PROGRAM, Pulse::WE),
                /* Not here: "Blocks Unprotection" (E at VID) and "Block
                 * Temporary Unprotection" (RPNC at VID). A1 VIH, A6 VIL. */
                nor_row("Block Protection Verify", T::L, T::L, T::H, T::VPE, T::L, rst, Mode::ID),
                /* A1 VIH, A6 VIH */
                nor_row("Block Unprotection Verify", T::L, T::L, T::H, T::VPE, T::L, rst, Mode::ID),
                /* Table 5 "with A9 = VID": A1 VIL, other addresses don't
                 * care; RPNC as in the Read row. */
                nor_row("Manufact. Code", T::L, T::L, T::H, T::VPE, T::L, rst, Mode::ID),
                nor_row(device, T::L, T::L, T::H, T::VPE, T::H, rst, Mode::ID),
            }};
    if (rst != T::X) {
        t.rows.push_back(nor_row("Reset", T::X, T::X, T::X, T::X, T::X, T::L, Mode::STANDBY));
    }
    return t;
}

/* Memory_Datasheets/16/MBM29F002.pdf p.10 Table 2 User Bus Operations (RESET). */
inline TruthTable nor_tt_mbm29f002() {
    return {"Memory_Datasheets/16/MBM29F002.pdf p.10 Table 2 User Bus Operations",
            {
                /* A1 L, A6 L, A10 L */
                nor_row("Auto-Select Manufacturer Code", T::L, T::L, T::H, T::VPE, T::L, T::H, Mode::ID),
                nor_row("Auto-Select Device Code", T::L, T::L, T::H, T::VPE, T::H, T::H, Mode::ID),
                /* Note 3: WE can be VIL if OE is VIL (NorSpec::read_we_low). */
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, T::H, Mode::READ),
                nor_row("Standby", T::H, T::X, T::X, T::X, T::X, T::H, Mode::STANDBY),
                nor_row("Output Disable", T::L, T::H, T::H, T::X, T::X, T::H, Mode::OUTPUT_DISABLE),
                nor_row("Write", T::L, T::H, T::L, T::X, T::X, T::H, Mode::WRITE),
                /* A6 L */
                nor_row("Enable Sector Protection", T::L, T::VPE, T::L, T::VPE, T::X, T::H, Mode::PROGRAM, Pulse::WE),
                /* A1 H, A6 L, A10 L */
                nor_row("Verify Sector Protection", T::L, T::L, T::H, T::VPE, T::L, T::H, Mode::ID),
                nor_row("Reset (Hardware)/Standby", T::X, T::X, T::X, T::X, T::X, T::L, Mode::STANDBY),
                /* Not here: "Temporary Sector Unprotection" (RESET at VID). */
            }};
}

/* The Macronix TABLE 2 BUS OPERATION: MX29F001.pdf p.6, MX29F002-002N.pdf p.6,
 * MX29F004.pdf p.7, MX29F022.pdf p.6. The table has no RESET column: rst is
 * RESET high on the parts with the pin, else X. sector: the MX29F002 names
 * ("Sector Protect"), else the chip names. */
inline TruthTable nor_tt_mx(const char* cite, T rst, bool sector) {
    TruthTable t = {cite,
            {
                /* A1 L, A6 X */
                nor_row("Read Silicon ID Manufacturer Code", T::L, T::L, T::H, T::VPE, T::L, rst, Mode::ID),
                nor_row("Read Silicon ID Device Code", T::L, T::L, T::H, T::VPE, T::H, rst, Mode::ID),
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, rst, Mode::READ),
                nor_row("Standby", T::H, T::X, T::X, T::X, T::X, rst, Mode::STANDBY),
                nor_row("Output Disable", T::L, T::H, T::H, T::X, T::X, rst, Mode::OUTPUT_DISABLE),
                nor_row("Write", T::L, T::H, T::L, T::X, T::X, rst, Mode::WRITE),
                /* A6 L. The pulse programs the protect bit. */
                nor_row(sector ? "Sector Protect with 12V system" : "Chip Protect with 12V system", T::L, T::VPE,
                        T::L, T::VPE, T::X, rst, Mode::PROGRAM),
                /* A6 H */
                nor_row("Chip Unprotect with 12V system", T::L, T::VPE, T::L, T::VPE, T::X, rst, Mode::PROGRAM),
                /* A1 H, A6 X. MX29F022.pdf prints this row one column to
                 * the right (CE blank, Code under A9); the row is read as
                 * in the other three documents. */
                nor_row(sector ? "Verify Sector Protect with 12V system" : "Verify Chip Protect with 12V system", T::L,
                        T::L, T::H, T::VPE, T::X, rst, Mode::ID),
                /* A6 L, A9 H. Note 6: after the unlock command; here the
                 * bus write alone. */
                nor_row(sector ? "Sector Protect without 12V system" : "Chip Protect without 12V system", T::L, T::H,
                        T::L, T::H, T::X, rst, Mode::WRITE),
                /* A6 H, A9 H */
                nor_row("Chip Unprotect without 12V system", T::L, T::H, T::L, T::H, T::X, rst, Mode::WRITE),
                /* Note 7: after the protect without 12V system
                 * (NorSpec::truth_setup). A1 H, A6 X, A9 H. Code 01H:
                 * protected. */
                nor_row(sector ? "Verify Sector Protect/Unprotect without 12V system"
                               : "Verify Chip Protect/Unprotect without 12V system",
                        T::L, T::L, T::H, T::H, T::X, rst, Mode::ID),
            }};
    if (rst != T::X) {
        /* "Reset" prints X in each column and has no RESET column. RESET
         * is the "Hardware Reset Pin" (p.2): the row is RESET low. */
        t.rows.push_back(nor_row("Reset", T::X, T::X, T::X, T::X, T::X, T::L, Mode::STANDBY));
    }
    return t;
}

/* Memory_Datasheets/17/NX29F010.pdf p.4 Table 2 Device Bus Operations and p.5
 * Table 4 Auto-select Codes (High Voltage Method). */
inline TruthTable nor_tt_nx29f010() {
    return {"Memory_Datasheets/17/NX29F010.pdf p.4 Table 2 Device Bus Operations, p.5 Table 4 Auto-select Codes",
            {
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, T::X, Mode::READ),
                nor_row("Write", T::L, T::H, T::L, T::X, T::X, T::X, Mode::WRITE),
                /* CE at VCC +- 0.5V */
                nor_row("Standby", T::H, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY),
                nor_row("Output Disable", T::L, T::H, T::H, T::X, T::X, T::X, Mode::OUTPUT_DISABLE),
                /* A8-A2 X, A1 L */
                nor_row("Manufacturer Equivalent ID", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
                nor_row("Device Equivalent ID", T::L, T::L, T::H, T::VPE, T::H, T::X, Mode::ID),
                /* SA, A8-A2 X, A1 H */
                nor_row("Sector Protection Verification", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
            }};
}

/* The PMC Bus Operation Modes table: PM29F002.pdf p.6 Table 3,
 * PM39F010-020-040.pdf p.9 Table 2 (no RESET pin). */
inline TruthTable nor_tt_pmc(const char* cite) {
    return {cite,
            {
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, T::X, Mode::READ),
                nor_row("Write", T::L, T::H, T::L, T::X, T::X, T::X, Mode::WRITE),
                nor_row("Standby", T::H, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY),
                nor_row("Output Disable", T::X, T::H, T::X, T::X, T::X, T::X, Mode::OUTPUT_DISABLE),
                /* A2 - A17 (AMS) = X, A9 = VH, A1 = VIL. */
                nor_row("Product Identification Hardware (Manufacturer Code)", T::L, T::L, T::H, T::VPE, T::L, T::X,
                        Mode::ID),
                nor_row("Product Identification Hardware (Device Code)", T::L, T::L, T::H, T::VPE, T::H, T::X,
                        Mode::ID),
            }};
}

/* The Table 1 Operation Modes Decoding of S29C51002.pdf p.9 and
 * V29C51002.pdf p.9, and of the S/F/V29C51001 and S/F/V29C51004 files p.9
 * (no RESET pin). VH -> VPE. */
inline TruthTable nor_tt_s29c51002(const char* cite) {
    return {cite,
            {
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, T::X, Mode::READ),
                nor_row("Byte Write", T::L, T::H, T::L, T::X, T::X, T::X, Mode::WRITE),
                nor_row("Standby", T::H, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY),
                /* A1 VIL */
                nor_row("Autoselect Device ID", T::L, T::L, T::H, T::VPE, T::H, T::X, Mode::ID),
                nor_row("Autoselect Manufacture ID", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
                /* The lock programs the boot block protection. */
                nor_row("Enabling Boot Block Protection Lock", T::L, T::VPE, T::L, T::VPE, T::X, T::X, Mode::PROGRAM),
                /* Not here: "Disabling Boot Block Protection Lock" (CE at VH). */
                nor_row("Output Disable", T::L, T::H, T::H, T::X, T::X, T::X, Mode::OUTPUT_DISABLE),
            }};
}

/* The Eon TABLE 3 OPERATING MODES: EN29F010.pdf p.5, EN29F512.pdf p.5,
 * EN29F040.pdf p.5 (no RESET pin; the columns are CE, WE, OE). unprotect_a6:
 * the SECTOR UNPROTECTION row of the EN29F010 and EN29F512 (A6 H); the
 * EN29F040 row has WE at VID. */
inline TruthTable nor_tt_en29f(const char* cite, bool unprotect_a6) {
    TruthTable t = {cite,
                    {
                        nor_row("STANDBY", T::H, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY),
                        nor_row("READ", T::L, T::L, T::H, T::X, T::X, T::X, Mode::READ),
                        nor_row("OUTPUT DISABLE", T::L, T::H, T::H, T::X, T::X, T::X, Mode::OUTPUT_DISABLE),
                        /* A8 L/H, A6 L, A1 L */
                        nor_row("READ MANUFACTURE ID", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
                        /* A8 X (EN29F040: L/H), A6 L, A1 L */
                        nor_row("READ DEVICE ID", T::L, T::L, T::H, T::VPE, T::H, T::X, Mode::ID),
                        /* A6 L, A1 H */
                        nor_row("VERIFY SECTOR PROTECTION", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
                        /* WE "Pulse L", OE VID, A6 L. The pulse programs the
                         * protect bit. */
                        nor_row("SECTOR PROTECTION", T::L, T::VPE, T::L, T::VPE, T::X, T::X, Mode::PROGRAM,
                                Pulse::WE),
                        /* A6 H, A1 H */
                        nor_row("VERIFY SECTOR UNPROTECTION", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
                    }};
    if (unprotect_a6) {
        /* A6 H, A1 H */
        t.rows.push_back(
            nor_row("SECTOR UNPROTECTION", T::L, T::VPE, T::L, T::VPE, T::L, T::X, Mode::PROGRAM, Pulse::WE));
    }
    /* Not here (EN29F040): "SECTOR UNPROTECTION" with WE at VID. */
    t.rows.push_back(nor_row("WRITE", T::L, T::H, T::L, T::X, T::X, T::X, Mode::WRITE));
    return t;
}

/* The ST Table 4 Bus Operations: M29F040B.pdf p.5, M29F010B.pdf p.5 (no RESET
 * pin). */
inline TruthTable nor_tt_m29f0x0b(const char* cite) {
    return {cite,
            {
                nor_row("Bus Read", T::L, T::L, T::H, T::X, T::X, T::X, Mode::READ),
                nor_row("Bus Write", T::L, T::H, T::L, T::X, T::X, T::X, Mode::WRITE),
                nor_row("Output Disable", T::X, T::H, T::H, T::X, T::X, T::X, Mode::OUTPUT_DISABLE),
                nor_row("Standby", T::H, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY),
                /* A1 = VIL, others VIL or VIH */
                nor_row("Read Manufacturer Code", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
                nor_row("Read Device Code", T::L, T::L, T::H, T::VPE, T::H, T::X, Mode::ID),
            }};
}

/* Removes the setup of `row`, and each setup that names no row of e.truth
 * (a spec that starts from a copy of another part). */
inline void nor_truth_drop_setup(NorSpec& e, const char* row) {
    auto stale = [&e, row](const NorTruthSetup& x) {
        if (strcmp(x.row, row) == 0) {
            return true;
        }
        for (const TruthRow& r : e.truth.rows) {
            if (strcmp(r.name, x.row) == 0) {
                return false;
            }
        }
        return true;
    };
    e.truth_setup.erase(std::remove_if(e.truth_setup.begin(), e.truth_setup.end(), stale), e.truth_setup.end());
}

/* The Software ID Entry (AA, 55, 90 at the unlock addresses of the command
 * table) before each named row, then the ID pause of the part. */
inline void nor_truth_software_id(NorSpec& e, std::initializer_list<const char*> rows) {
    for (const char* r : rows) {
        nor_truth_drop_setup(e, r);
        e.truth_setup.push_back({r, {{e.unlock1, 0xAA}, {e.unlock2, 0x55}, {e.unlock1, 0x90}}, e.id_pause_us});
    }
}

/* The Macronix verify without 12V system: the "unlock for sector (chip)
 * protect/unprotect" command (AA, 55, 80, AA, 55, 20), then the protect
 * write with A9 H and A6 L in sector 0 ("Data don't care, except F0H"),
 * then the protect pulse time. The verify reads 01H (Table 2 note 5:
 * protected) with A1 H and A9 H, at A6 L and A6 H. */
inline void nor_truth_mx_verify(NorSpec& e, const char* row) {
    nor_truth_drop_setup(e, row);
    e.truth_setup.push_back({row,
                             {{e.unlock1, 0xAA},
                              {e.unlock2, 0x55},
                              {e.unlock1, 0x80},
                              {e.unlock1, 0xAA},
                              {e.unlock2, 0x55},
                              {e.unlock1, 0x20},
                              {0x200, 0x00}},
                             e.protect_pulse_us});
    e.truth_address.push_back({row, 0x2});
    e.truth_address.push_back({row, 0x42});
    for (uint32_t a : {0x202u, 0x203u, 0x242u, 0x243u}) {
        e.truth_ids.push_back({a, 0x01});
    }
}

/* The DIP pinouts are the generated PINOUT_<id>() functions (ds_pinouts.h).
 * A part whose datasheet has no DIP package has no pinout (cite nullptr). */

/* Memory_Datasheets/12/AT49F002A.pdf p.2 Pin Configurations: PLCC, VSOP and
 * TSOP only (p.15 Ordering Information: 32J, 32T, 32V). No DIP package. */
inline Pinout nor_dip_at49f002a() {
    return {};
}

/* Memory_Datasheets/16/HY29F002T.pdf p.3 Pin Configurations: TSOP32 and
 * PLCC32 only (p.37 Ordering Information; p.38 revision history: the PDIP
 * package option removed). No DIP package. */
inline Pinout nor_dip_hy29f002t() {
    return {};
}

/* Memory_Datasheets/16/MBM29F002.pdf p.1 Package option: 32-pin TSOP and
 * 32-pin PLCC (40-pin TSOP for the 002S). No DIP package. */
inline Pinout nor_dip_mbm29f002() {
    return {};
}

/* AM29F040B.pdf: AMD 21445 Rev. B+2, April 1998. */
inline const NorSpec& am29f040b() {
    static NorSpec s = [] {
        NorSpec e{};
        e.part = "Am29F040B";
        e.truth_ids = {{0x0, 0x01}, {0x1, 0xA4}, {0x2, 0x00}};
        e.truth = nor_tt_am29f040b();
        e.pinout = PINOUT_AM29F040B();
        e.truth_address = {{"Sector Protection Verification", 0x2}};
        e.cite_cmd = "AM29F040B.pdf p.12 Table 4";
        e.cite_status = "AM29F040B.pdf p.13 Figure 3";
        e.cite_erase = "AM29F040B.pdf p.10-11";
        e.cite_program = "AM29F040B.pdf p.9";
        e.cite_id = "AM29F040B.pdf p.7-9";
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
        e.has_vid = true;                /* p.7 (p.6 12.0 +-0.5 V; p.18 10.5-12.5 V) */
        e.oe_vid = true;
        return e;
    }();
    return s;
}

/* AM29F002B.pdf: AMD 21527 Rev. D, November 2000 (PDF p.1 is a cover page). */
inline const NorSpec& am29f002bt() {
    static NorSpec s = [] {
        NorSpec e = am29f040b();
        e.part = "Am29F002BT";
        e.truth_ids = {{0x0, 0x01}, {0x1, 0xB0}, {0x2, 0x00}};
        e.truth = nor_tt_am29f002bt(T::H);
        e.pinout = PINOUT_AM29F002BT();
        e.truth_address = {{"Sector Protection Verification", 0x2}};
        e.cite_cmd = "AM29F002B.pdf p.17 Table 5";
        e.cite_status = "AM29F002B.pdf p.18 Figure 4";
        e.cite_erase = "AM29F002B.pdf p.14-16";
        e.cite_program = "AM29F002B.pdf p.14";
        e.cite_id = "AM29F002B.pdf p.11-13";
        e.size = 0x40000;
        e.cmd_mask = 0x7FF;            /* p.17 note 4: A17-A11 don't care */
        e.sector_starts = kNorSectors002BT;
        e.sector_count = 7;
        e.device_id = 0xB0;            /* p.11 Table 4: top boot */
        e.sector_erase_us = 8000000ULL;   /* p.35: max 8 s */
        e.chip_erase_us = 7000000ULL;     /* p.35: typ 7 s, the max is blank */
        e.has_vid = true;                /* p.23-24 */
        e.oe_vid = true;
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
        e.truth_ids = {{0x0, 0xAD}, {0x1, 0xA4}, {0x2, 0x00}};
        e.truth = nor_tt_hy29f040a();
        e.pinout = PINOUT_HY29F040A();
        e.truth_address = {{"Verify Sector Protect", 0x2}};
        e.cite_cmd = "HY29F040A.pdf p.7 Table 4";
        e.cite_status = "HY29F040A.pdf p.16 Figure 3";
        e.cite_erase = "HY29F040A.pdf p.9-10";
        e.cite_program = "HY29F040A.pdf p.8";
        e.cite_id = "HY29F040A.pdf p.4-6";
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
        e.has_vid = true;                /* p.5, p.20 */
        e.oe_vid = true;                 /* no rating; the protect uses VID on /OE (p.6) */
        e.protect_pulse_us = 100;      /* p.30 Figure 13 */
        e.read_we_low = true;          /* p.4 Table 1 note 3: /WE can be VIL in a read */
        return e;
    }();
    return s;
}

/* SST39SF0x0A.pdf: Microchip DS20005022D. */
inline const NorSpec& sst39sf040() {
    static NorSpec s = [] {
        NorSpec e{};
        e.part = "SST39SF040";
        e.truth_ids = {};
        e.truth = nor_tt_sst39sf();
        e.pinout = PINOUT_SST39SF040();
        e.truth_address = {};
        e.cite_cmd = "SST39SF0x0A.pdf p.8 Table 4-2";
        e.cite_status = "SST39SF0x0A.pdf p.6 3.6";
        e.cite_erase = "SST39SF0x0A.pdf p.5";
        e.cite_program = "SST39SF0x0A.pdf p.5";
        e.cite_id = "SST39SF0x0A.pdf p.8 Table 4-2 note 5";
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

/* Memory_Datasheets/12/AT49F001.pdf p.5 note 4 and AT49F001A.pdf p.6 note 5:
 * the 1 Mbit maps of the same five blocks. Bottom: boot, PB1, PB2, MMB1, MMB2.
 * Top: MMB2, MMB1, PB2, PB1, boot. */
static const uint32_t kNorSectors5B001[] = {0x00000, 0x04000, 0x06000, 0x08000, 0x10000};
static const uint32_t kNorSectors5T001[] = {0x00000, 0x10000, 0x18000, 0x1A000, 0x1C000};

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
        e.truth_ids = {{0x0, 0x1F}, {0x1, 0x07}};
        e.truth = nor_tt_at49f002("Memory_Datasheets/12/AT49F002.pdf p.6 Operating Modes", T::H);
        e.pinout = PINOUT_AT49F002();
        e.truth_address = {};
        e.cite_cmd = "Memory_Datasheets/12/AT49F002.pdf p.5";
        e.cite_status = "Memory_Datasheets/12/AT49F002.pdf p.4";
        e.cite_erase = "Memory_Datasheets/12/AT49F002.pdf p.5";
        e.cite_program = "Memory_Datasheets/12/AT49F002.pdf p.3";
        e.cite_id = "Memory_Datasheets/12/AT49F002.pdf p.6";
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
        e.has_vid = true;              /* p.6 note 3: 12.0 +- 0.5 V */
        e.hw_id_low_mask = 0x3FFFC;    /* p.6: A1-A17 = VIL */
        nor_truth_software_id(e, {"Product Identification Software (Manufacturer Code)",
                                  "Product Identification Software (Device Code)"});
        return e;
    }();
    return s;
}

/* AT49F002N: pin 1 is "DC" (p.1, p.2). */
inline const NorSpec& at49f002n() {
    static NorSpec s = [] {
        NorSpec e = at49f002();
        e.part = "AT49F002N";
        e.truth_ids = {{0x0, 0x1F}, {0x1, 0x07}};
        e.truth = nor_tt_at49f002("Memory_Datasheets/12/AT49F002.pdf p.6 Operating Modes", T::X);
        e.pinout = PINOUT_AT49F002N();
        e.truth_address = {};
        e.reset_line = 0;
        nor_truth_software_id(e, {"Product Identification Software (Manufacturer Code)",
                                  "Product Identification Software (Device Code)"});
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
        e.truth_ids = {{0x0, 0x1F}, {0x1, 0x08}};
        e.truth = nor_tt_at49f002("Memory_Datasheets/12/AT49F002.pdf p.6 Operating Modes", T::H);
        e.pinout = PINOUT_AT49F002();
        e.truth_address = {};
        e.sector_starts = kNorSectors5T;
        e.erase_groups = kNorGroups5T;
        e.device_id = 0x08;
        e.lock_address = 0x3C002;
        e.boot_start = 0x3C000;
        nor_truth_software_id(e, {"Product Identification Software (Manufacturer Code)",
                                  "Product Identification Software (Device Code)"});
        return e;
    }();
    return s;
}

inline const NorSpec& at49f002nt() {
    static NorSpec s = [] {
        NorSpec e = at49f002t();
        e.part = "AT49F002NT";
        e.truth_ids = {{0x0, 0x1F}, {0x1, 0x08}};
        e.truth = nor_tt_at49f002("Memory_Datasheets/12/AT49F002.pdf p.6 Operating Modes", T::X);
        e.pinout = PINOUT_AT49F002N();
        e.truth_address = {};
        e.reset_line = 0;
        nor_truth_software_id(e, {"Product Identification Software (Manufacturer Code)",
                                  "Product Identification Software (Device Code)"});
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
        e.truth_ids = {{0x0, 0x1F}, {0x1, 0x07}};
        e.truth = nor_tt_at49f002("Memory_Datasheets/12/AT49F002A.pdf p.8 Operating Modes", T::H);
        e.pinout = nor_dip_at49f002a();
        e.truth_address = {};
        e.cite_cmd = "Memory_Datasheets/12/AT49F002A.pdf p.7";
        e.cite_status = "Memory_Datasheets/12/AT49F002A.pdf p.6";
        e.cite_erase = "Memory_Datasheets/12/AT49F002A.pdf p.4";
        e.cite_program = "Memory_Datasheets/12/AT49F002A.pdf p.5";
        e.cite_id = "Memory_Datasheets/12/AT49F002A.pdf p.14";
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
        e.has_vid = true;                /* p.8 note 3 */
        nor_truth_software_id(e, {"Product Identification Software (Manufacturer Code)",
                                  "Product Identification Software (Device Code)"});
        return e;
    }();
    return s;
}

inline const NorSpec& at49f002an() {
    static NorSpec s = [] {
        NorSpec e = at49f002a();
        e.part = "AT49F002AN";
        e.truth_ids = {{0x0, 0x1F}, {0x1, 0x07}};
        e.truth = nor_tt_at49f002("Memory_Datasheets/12/AT49F002A.pdf p.8 Operating Modes", T::X);
        e.pinout = nor_dip_at49f002a();
        e.truth_address = {};
        e.reset_line = 0;
        nor_truth_software_id(e, {"Product Identification Software (Manufacturer Code)",
                                  "Product Identification Software (Device Code)"});
        return e;
    }();
    return s;
}

inline const NorSpec& at49f002at() {
    static NorSpec s = [] {
        NorSpec e = at49f002a();
        e.part = "AT49F002AT";
        e.truth_ids = {{0x0, 0x1F}, {0x1, 0x08}};
        e.truth = nor_tt_at49f002("Memory_Datasheets/12/AT49F002A.pdf p.8 Operating Modes", T::H);
        e.pinout = nor_dip_at49f002a();
        e.truth_address = {};
        e.sector_starts = kNorSectors002BT;
        static const NorId ids[] = {{0x0, 0x1F}, {0x1, 0x08}, {0x3, 0x0F}};
        e.ids = ids;
        e.device_id = 0x08;
        e.lock_address = 0x3C002;      /* p.5 4.6.1 */
        e.boot_start = 0x3C000;
        nor_truth_software_id(e, {"Product Identification Software (Manufacturer Code)",
                                  "Product Identification Software (Device Code)"});
        return e;
    }();
    return s;
}

inline const NorSpec& at49f002ant() {
    static NorSpec s = [] {
        NorSpec e = at49f002at();
        e.part = "AT49F002ANT";
        e.truth_ids = {{0x0, 0x1F}, {0x1, 0x08}};
        e.truth = nor_tt_at49f002("Memory_Datasheets/12/AT49F002A.pdf p.8 Operating Modes", T::X);
        e.pinout = nor_dip_at49f002a();
        e.truth_address = {};
        e.reset_line = 0;
        nor_truth_software_id(e, {"Product Identification Software (Manufacturer Code)",
                                  "Product Identification Software (Device Code)"});
        return e;
    }();
    return s;
}

/* Memory_Datasheets/12/AT49F001.pdf: Atmel, 1 Mbit. The commands and the
 * modes of the AT49F002 on the 1 Mbit maps. Bottom boot with /RESET
 * (AT49F001). p.5 note 4 gives the bottom boot block twice, as 00000-03FFF
 * (note 2) and as 10000-1FFFF: the model takes note 2, because 10000-1FFFF is
 * also MMB2. */
inline const NorSpec& at49f001() {
    static NorSpec s = [] {
        NorSpec e = at49f002();
        e.part = "AT49F001";
        e.truth_ids = {{0x0, 0x1F}, {0x1, 0x05}};
        e.truth = nor_tt_at49f002("Memory_Datasheets/12/AT49F001.pdf p.6 Operating Modes", T::H);
        e.pinout = PINOUT_AT49F001();
        e.truth_address = {};
        e.cite_cmd = "Memory_Datasheets/12/AT49F001.pdf p.5";
        e.cite_status = "Memory_Datasheets/12/AT49F001.pdf p.4";
        e.cite_erase = "Memory_Datasheets/12/AT49F001.pdf p.5";
        e.cite_program = "Memory_Datasheets/12/AT49F001.pdf p.3";
        e.cite_id = "Memory_Datasheets/12/AT49F001.pdf p.6";
        e.cite_reset = "Memory_Datasheets/12/AT49F001.pdf p.3";
        e.cite_lockout = "Memory_Datasheets/12/AT49F001.pdf p.11";
        e.size = 0x20000;
        e.cmd_mask = 0x7FFF;           /* p.11: address format A14-A0 */
        e.sector_starts = kNorSectors5B001;
        e.sector_count = 5;
        e.erase_groups = kNorGroups5B; /* p.5 note 4 */
        e.manufacturer_id = 0x1F;      /* p.6 note 4 */
        e.device_id = 0x05;
        e.id_mask = 0x1FFFF;           /* p.6: A1-A16 = VIL */
        e.program_us = 50;             /* p.9: tBP max */
        e.program_max_us = 50;
        e.sector_erase_us = 10000000ULL;  /* p.9: tEC 10 s */
        e.chip_erase_us = 10000000ULL;
        e.lock_address = 0x00002;      /* p.4 */
        e.boot_start = 0x00000;        /* p.5 note 2 */
        e.boot_size = 0x4000;
        e.lockout_us = 1000000ULL;     /* p.11: PAUSE 1 second */
        e.reset_line = 21;             /* p.1: pin 1 /RESET; p.3 */
        e.has_vid = true;              /* p.6 note 3: 12.0 +- 0.5 V */
        e.hw_id_low_mask = 0x1FFFC;    /* p.6: A1-A16 = VIL */
        nor_truth_software_id(e, {"Product Identification Software (Manufacturer Code)",
                                  "Product Identification Software (Device Code)"});
        return e;
    }();
    return s;
}

/* AT49F001T: top boot (p.5 notes 2, 4), device 04 (p.6 note 4), lock query
 * at 1C002H (p.4). */
inline const NorSpec& at49f001t() {
    static NorSpec s = [] {
        NorSpec e = at49f001();
        e.part = "AT49F001T";
        e.truth_ids = {{0x0, 0x1F}, {0x1, 0x04}};
        e.truth = nor_tt_at49f002("Memory_Datasheets/12/AT49F001.pdf p.6 Operating Modes", T::H);
        e.pinout = PINOUT_AT49F001();
        e.truth_address = {};
        e.sector_starts = kNorSectors5T001;
        e.erase_groups = kNorGroups5T;
        e.device_id = 0x04;
        e.lock_address = 0x1C002;
        e.boot_start = 0x1C000;
        nor_truth_software_id(e, {"Product Identification Software (Manufacturer Code)",
                                  "Product Identification Software (Device Code)"});
        return e;
    }();
    return s;
}

/* Memory_Datasheets/12/AT49F001A.pdf p.1 Pin Configurations, p.14 Ordering
 * Information: 32J (PLCC) and 32T (TSOP) only, no DIP. */
inline Pinout nor_dip_at49f001a() {
    return {};
}

/* Memory_Datasheets/12/AT49F001A.pdf: Atmel 3365C-FLASH-9/03. Five blocks, each erasable on its
 * own (p.4). Bottom boot with /RESET (AT49F001A). */
inline const NorSpec& at49f001a() {
    static NorSpec s = [] {
        NorSpec e = at49f001();
        e.part = "AT49F001A";
        e.truth_ids = {{0x0, 0x1F}, {0x1, 0x05}};
        e.truth = nor_tt_at49f002("Memory_Datasheets/12/AT49F001A.pdf p.7 Operating Modes", T::H);
        e.pinout = nor_dip_at49f001a();
        e.truth_address = {};
        e.cite_cmd = "Memory_Datasheets/12/AT49F001A.pdf p.6";
        e.cite_status = "Memory_Datasheets/12/AT49F001A.pdf p.5";
        e.cite_erase = "Memory_Datasheets/12/AT49F001A.pdf p.4";
        e.cite_program = "Memory_Datasheets/12/AT49F001A.pdf p.4";
        e.cite_id = "Memory_Datasheets/12/AT49F001A.pdf p.13";
        e.cite_reset = "Memory_Datasheets/12/AT49F001A.pdf p.3";
        e.cite_lockout = "Memory_Datasheets/12/AT49F001A.pdf p.13";
        /* p.6 note 1: A11-A0 decoded; note 2: "Since A11 is don't care, AAA
         * can be replaced with 2AA". The model takes the permissive A10-A0. */
        e.cmd_mask = 0x7FF;
        e.unlock1 = 0x555;
        e.unlock2 = 0x2AA;
        e.erase_groups = nullptr;      /* p.4: independently erased */
        static const NorId ids[] = {{0x0, 0x1F}, {0x1, 0x05}, {0x3, 0x0F}}; /* p.13 notes 2, 5 */
        e.ids = ids;
        e.id_count = 3;
        e.program_us = 50;             /* p.11: tBP max */
        e.program_max_us = 50;
        e.sector_erase_us = 5000000ULL;   /* p.11: tEC max 5 s */
        e.chip_erase_us = 3000000ULL;     /* p.11: tEC typ 3 s */
        e.has_vid = true;                /* p.7 note 3 */
        nor_truth_software_id(e, {"Product Identification Software (Manufacturer Code)",
                                  "Product Identification Software (Device Code)"});
        return e;
    }();
    return s;
}

/* AT49F001AT: top boot (p.6 notes 3, 5), device 04 (p.7 note 4), lock query
 * at 1C002H (p.4). */
inline const NorSpec& at49f001at() {
    static NorSpec s = [] {
        NorSpec e = at49f001a();
        e.part = "AT49F001AT";
        e.truth_ids = {{0x0, 0x1F}, {0x1, 0x04}};
        e.truth = nor_tt_at49f002("Memory_Datasheets/12/AT49F001A.pdf p.7 Operating Modes", T::H);
        e.pinout = nor_dip_at49f001a();
        e.truth_address = {};
        e.sector_starts = kNorSectors5T001;
        static const NorId ids[] = {{0x0, 0x1F}, {0x1, 0x04}, {0x3, 0x0F}};
        e.ids = ids;
        e.device_id = 0x04;
        e.lock_address = 0x1C002;
        e.boot_start = 0x1C000;
        nor_truth_software_id(e, {"Product Identification Software (Manufacturer Code)",
                                  "Product Identification Software (Device Code)"});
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
        e.truth_ids = {{0x0, 0x1F}, {0x1, 0x13}};
        e.truth = nor_tt_at49f040();
        e.pinout = PINOUT_AT49F040();
        e.truth_address = {};
        e.cite_cmd = "Memory_Datasheets/12/AT49F040.pdf p.3";
        e.cite_status = "Memory_Datasheets/12/AT49F040.pdf p.3";
        e.cite_erase = "Memory_Datasheets/12/AT49F040.pdf p.2";
        e.cite_program = "Memory_Datasheets/12/AT49F040.pdf p.2";
        e.cite_id = "Memory_Datasheets/12/AT49F040.pdf p.4";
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
        nor_truth_software_id(e, {"Product Identification Software (Manufacturer Code)",
                                  "Product Identification Software (Device Code)"});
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
        e.truth_ids = {{0x0, 0xDA}, {0x1, 0x0B}};
        e.truth = nor_tt_w49f002u();
        e.pinout = PINOUT_W49F002U();
        e.truth_address = {};
        e.truth_setup = {}; /* the table has no software ID row */
        e.cite_cmd = "Memory_Datasheets/13/W49F002U.pdf p.6";
        e.cite_status = "Memory_Datasheets/13/W49F002U.pdf p.5";
        e.cite_erase = "Memory_Datasheets/13/W49F002U.pdf p.6";
        e.cite_program = "Memory_Datasheets/13/W49F002U.pdf p.4";
        e.cite_id = "Memory_Datasheets/13/W49F002U.pdf p.10";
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
        e.has_vid = true;                /* p.5: VHH 12 V +- 5 % */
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
inline NorSpec sst29sf_base(const char* part, uint32_t size, uint8_t device, Pinout pinout) {
    NorSpec e{};
    e.part = part;
    /* p.7 Table 4 note 5: BFH with A0 = 0, the device ID with A0 = 1. */
    e.truth_ids = {{0x0, 0xBF}, {0x1, device}};
    e.truth = nor_tt_sst29sf();
    e.pinout = pinout;
    e.truth_address = {};
    e.cite_cmd = "Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.7";
    e.cite_status = "Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.3";
    e.cite_erase = "Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.2";
    e.cite_program = "Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.2";
    e.cite_id = "Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.7";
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
    e.t_pur_us = 100;
    e.t_puw_us = 100;
    e.cite_pu = "Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.9 TPU-READ, TPU-WRITE";
    nor_truth_software_id(e, {"Product Identification Software Mode"});
    return e;
}

inline const NorSpec& sst29sf512() {
    static NorSpec s = sst29sf_base("SST29SF512", 0x10000, 0x20, PINOUT_SST29SF512());
    return s;
}
inline const NorSpec& sst29sf010() {
    static NorSpec s = sst29sf_base("SST29SF010", 0x20000, 0x22, PINOUT_SST29SF010());
    return s;
}
inline const NorSpec& sst29sf020() {
    static NorSpec s = sst29sf_base("SST29SF020", 0x40000, 0x24, PINOUT_SST29SF020());
    return s;
}
inline const NorSpec& sst29sf040() {
    static NorSpec s = sst29sf_base("SST29SF040", 0x80000, 0x13, PINOUT_SST29SF040());
    return s;
}

/* -------------------------------------------------------------- folder 15 */

/* Memory_Datasheets/15/AM29F010B.pdf: AMD 22336 Rev C+1. "p." is the PDF page (the printed page
 * is one less). Eight 16 KB sectors (p.11 Table 2), no DQ2 (p.19 Table 5). */
inline const NorSpec& am29f010b() {
    static NorSpec s = [] {
        NorSpec e{};
        e.part = "Am29F010B";
        e.truth_ids = {{0x0, 0x01}, {0x1, 0x20}, {0x2, 0x00}};
        e.truth = nor_tt_am29f010b();
        e.pinout = PINOUT_AM29F010B();
        e.truth_address = {{"Sector Protection Verification", 0x2}};
        e.cite_cmd = "Memory_Datasheets/15/AM29F010B.pdf p.16";
        e.cite_status = "Memory_Datasheets/15/AM29F010B.pdf p.17";
        e.cite_erase = "Memory_Datasheets/15/AM29F010B.pdf p.14";
        e.cite_program = "Memory_Datasheets/15/AM29F010B.pdf p.13";
        e.cite_id = "Memory_Datasheets/15/AM29F010B.pdf p.12";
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
        e.has_vid = true;                /* p.21 (p.10 12.0 +- 0.5 V) */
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
        e.truth_ids = {{0x0, 0x37}, {0x1, 0x8C}, {0x2, 0x00}, {0x3, 0x7F}};
        e.truth = nor_tt_amic("Memory_Datasheets/16/A29002.pdf p.4 Table 1 Device Bus Operations, p.6 Table 4 Autoselect Codes", T::H);
        e.pinout = PINOUT_A29002T();
        e.truth_address = {{"Sector Protection Verification", 0x2}, {"Continuation ID", 0x2}};
        e.cite_cmd = "Memory_Datasheets/16/A29002.pdf p.11";
        e.cite_status = "Memory_Datasheets/16/A29002.pdf p.12";
        e.cite_erase = "Memory_Datasheets/16/A29002.pdf p.9";
        e.cite_program = "Memory_Datasheets/16/A29002.pdf p.9";
        e.cite_id = "Memory_Datasheets/16/A29002.pdf p.11";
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
        e.has_vid = true;              /* p.16: VID 10.5-12.5 V */
        e.oe_vid = true;
        return e;
    }();
    return s;
}

inline const NorSpec& a29002u() {
    static NorSpec s = [] {
        NorSpec e = a29002t();
        e.part = "A29002U";
        e.truth_ids = {{0x0, 0x37}, {0x1, 0x0D}, {0x2, 0x00}, {0x3, 0x7F}};
        e.truth = nor_tt_amic("Memory_Datasheets/16/A29002.pdf p.4 Table 1 Device Bus Operations, p.6 Table 4 Autoselect Codes", T::H);
        e.pinout = PINOUT_A29002T();
        e.truth_address = {{"Sector Protection Verification", 0x2}, {"Continuation ID", 0x2}};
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
        e.truth_ids = {{0x0, 0x37}, {0x1, 0x8C}, {0x2, 0x00}, {0x3, 0x7F}};
        e.truth = nor_tt_amic("Memory_Datasheets/16/A290021.pdf p.4 Table 1 Device Bus Operations, p.6 Table 4 Autoselect Codes", T::X);
        e.pinout = PINOUT_A290021T();
        e.truth_address = {{"Sector Protection Verification", 0x2}, {"Continuation ID", 0x2}};
        e.reset_line = 0;
        return e;
    }();
    return s;
}

inline const NorSpec& a290021u() {
    static NorSpec s = [] {
        NorSpec e = a29002u();
        e.part = "A290021U";
        e.truth_ids = {{0x0, 0x37}, {0x1, 0x0D}, {0x2, 0x00}, {0x3, 0x7F}};
        e.truth = nor_tt_amic("Memory_Datasheets/16/A290021.pdf p.4 Table 1 Device Bus Operations, p.6 Table 4 Autoselect Codes", T::X);
        e.pinout = PINOUT_A290021T();
        e.truth_address = {{"Sector Protection Verification", 0x2}, {"Continuation ID", 0x2}};
        e.reset_line = 0;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/16/A29001.pdf: AMIC Aug 2001 V0.3, 1 Mbit. The pages
 * agree with A29002.pdf; the sector maps are on p.6 Tables 2, 3. A29001T is
 * the top boot part. Pin 1 is /RESET (p.2). */
static const uint32_t kNorSectorsA29001T[] = {0x00000, 0x08000, 0x10000, 0x18000, 0x1C000, 0x1D000, 0x1E000};
static const uint32_t kNorSectorsA29001B[] = {0x00000, 0x02000, 0x03000, 0x04000, 0x08000, 0x10000, 0x18000};

inline const NorSpec& a29001t() {
    static NorSpec s = [] {
        NorSpec e = a29002t();
        e.part = "A29001T";
        e.truth_ids = {{0x0, 0x37}, {0x1, 0xA1}, {0x2, 0x00}, {0x3, 0x7F}};
        e.truth = nor_tt_amic("Memory_Datasheets/16/A29001.pdf p.4 Table 1 Device Bus Operations, p.6 Table 4 Autoselect Codes", T::H);
        e.pinout = PINOUT_A29001T();
        e.truth_address = {{"Sector Protection Verification", 0x2}, {"Continuation ID", 0x2}};
        e.cite_cmd = "Memory_Datasheets/16/A29001.pdf p.11";
        e.cite_status = "Memory_Datasheets/16/A29001.pdf p.12";
        e.cite_erase = "Memory_Datasheets/16/A29001.pdf p.9";
        e.cite_program = "Memory_Datasheets/16/A29001.pdf p.8";
        e.cite_id = "Memory_Datasheets/16/A29001.pdf p.11";
        e.cite_reset = "Memory_Datasheets/16/A29001.pdf p.5";
        e.size = 0x20000;
        e.cmd_mask = 0xFFF;            /* p.11 note 4: A16-A12 do not care */
        e.sector_starts = kNorSectorsA29001T;
        e.sector_count = 7;
        e.manufacturer_id = 0x37;      /* p.6 Table 4 */
        e.device_id = 0xA1;
        static const NorId ids[] = {{0x0, 0x37}, {0x1, 0xA1}, {0x3, 0x7F}};
        e.ids = ids;
        e.id_count = 3;
        e.program_us = 300;            /* p.25: max */
        e.program_max_us = 300;
        e.sector_erase_us = 8000000ULL;   /* p.25: max 8 s */
        e.chip_erase_us = 8000000ULL;     /* p.25: typ 8 s (max 64 s) */
        e.erase_window_us = 50;        /* p.9 */
        e.suspend_us = 20;             /* p.10 */
        e.protected_program_us = 2;    /* p.12 */
        e.protected_erase_us = 100;
        e.reset_line = 21;
        e.has_vid = true;              /* p.16: VID 10.5-12.5 V */
        e.oe_vid = true;
        return e;
    }();
    return s;
}

inline const NorSpec& a29001u() {
    static NorSpec s = [] {
        NorSpec e = a29001t();
        e.part = "A29001U";
        e.truth_ids = {{0x0, 0x37}, {0x1, 0x4C}, {0x2, 0x00}, {0x3, 0x7F}};
        e.truth = nor_tt_amic("Memory_Datasheets/16/A29001.pdf p.4 Table 1 Device Bus Operations, p.6 Table 4 Autoselect Codes", T::H);
        e.pinout = PINOUT_A29001T();
        e.truth_address = {{"Sector Protection Verification", 0x2}, {"Continuation ID", 0x2}};
        e.sector_starts = kNorSectorsA29001B;
        static const NorId ids[] = {{0x0, 0x37}, {0x1, 0x4C}, {0x3, 0x7F}};
        e.ids = ids;
        e.device_id = 0x4C;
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
        e.truth_ids = {{0x0, 0x52}, {0x1, 0xB0}, {0x2, 0x00}};
        e.truth = nor_tt_as29f002();
        e.pinout = PINOUT_AS29F002T();
        e.truth_address = {{"Enable sector protect", 0x2}, {"Sector unprotect", 0x42}, {"Verify sector protect", 0x2}};
        e.cite_cmd = "Memory_Datasheets/16/AS29F002.pdf p.8";
        e.cite_status = "Memory_Datasheets/16/AS29F002.pdf p.5";
        e.cite_erase = "Memory_Datasheets/16/AS29F002.pdf p.6";
        e.cite_program = "Memory_Datasheets/16/AS29F002.pdf p.6";
        e.cite_id = "Memory_Datasheets/16/AS29F002.pdf p.4";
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
        e.has_vid = true;                /* p.3: 12.0 +- 0.5 V */
        e.oe_vid = true;
        /* p.3 Operating modes: "Enable sector protect" (A6 L) and "Sector
         * unprotect" (A6 H), A9 and OE at VID and a WE pulse; p.4 Mode
         * definitions. No pulse width is given: any pulse. */
        e.protect_pulse_us = 1;
        e.unprotect_pulse_us = 1;
        return e;
    }();
    return s;
}

inline const NorSpec& as29f002b() {
    static NorSpec s = [] {
        NorSpec e = as29f002t();
        e.part = "AS29F002B";
        e.truth_ids = {{0x0, 0x52}, {0x1, 0x34}, {0x2, 0x00}};
        e.truth = nor_tt_as29f002();
        e.pinout = PINOUT_AS29F002T();
        e.truth_address = {{"Enable sector protect", 0x2}, {"Sector unprotect", 0x42}, {"Verify sector protect", 0x2}};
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
        e.truth_ids = {{0x4, 0x7F}, {0x1F4, 0x7F}, {0x8, 0x7F}, {0x1F8, 0x7F}, {0xC, 0x7F}, {0x1FC, 0x7F}, {0x0, 0x8C}, {0x1F0, 0x8C}, {0x1, 0x00}, {0x1F1, 0x00}};
        e.truth = nor_tt_f49b002ua();
        e.pinout = PINOUT_F49B002UA();
        e.truth_address = {{"Manufacturer ID:EFST (A3 L, A2 H)", 0x4}, {"Manufacturer ID:EFST (A3 L, A2 H)", 0x1F4},
                          {"Manufacturer ID:EFST (A3 H, A2 L)", 0x8}, {"Manufacturer ID:EFST (A3 H, A2 L)", 0x1F8},
                          {"Manufacturer ID:EFST (A3 H, A2 H)", 0xC}, {"Manufacturer ID:EFST (A3 H, A2 H)", 0x1FC},
                          {"Manufacturer ID:EFST (A3 L, A2 L)", 0x0}, {"Manufacturer ID:EFST (A3 L, A2 L)", 0x1F0},
                          {"Device ID: F49B002UA", 0x0}, {"Device ID: F49B002UA", 0x1F0}};
        e.cite_cmd = "Memory_Datasheets/16/F49B002UA.pdf p.6";
        e.cite_status = "Memory_Datasheets/16/F49B002UA.pdf p.9";
        e.cite_erase = "Memory_Datasheets/16/F49B002UA.pdf p.5";
        e.cite_program = "Memory_Datasheets/16/F49B002UA.pdf p.5";
        e.cite_id = "Memory_Datasheets/16/F49B002UA.pdf p.7";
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
        e.has_vid = true;                /* p.4 */
        e.hw_id_low_mask = kNorNoLowBits;  /* p.4 Table 3: A8-A4 = X */
        e.hw_id_select = 0x0C;             /* p.4 Table 3: A3 or A2 high gives 7FH */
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
        e.truth_ids = {{0x0, 0xAD}, {0x1, 0xB0}, {0x2, 0x00}};
        e.truth = nor_tt_hy29f002t();
        e.pinout = nor_dip_hy29f002t();
        e.truth_address = {{"Sector Protection Verification", 0x2}};
        e.cite_cmd = "Memory_Datasheets/16/HY29F002T.pdf p.11";
        e.cite_status = "Memory_Datasheets/16/HY29F002T.pdf p.15";
        e.cite_erase = "Memory_Datasheets/16/HY29F002T.pdf p.12";
        e.cite_program = "Memory_Datasheets/16/HY29F002T.pdf p.12";
        e.cite_id = "Memory_Datasheets/16/HY29F002T.pdf p.11";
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
        e.has_vid = true;
        e.oe_vid = true;
        /* p.6 Table 3 Sector Protect: A9 and OE# at VID, CE# L; p.8 Figure
         * 1: WE# = VIL for tWPP1 (p.29: min 100 us). The unprotect needs
         * CE# at VID (no socket route): not modelled. */
        e.protect_pulse_us = 100;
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
        e.truth_ids = {{0x2, 0x00}, {0x42, 0x00}, {0x0, 0x20}, {0x1, 0xB0}, {0x3FDFC, 0x20}, {0x3FDFD, 0xB0}};
        e.truth = nor_tt_m29f002(T::H, "Device Code (M29F002T)");
        e.pinout = PINOUT_M29F002T();
        e.truth_address = {{"Block Protection Verify", 0x2}, {"Block Unprotection Verify", 0x42}, {"Manufact. Code", 0x0},
                          {"Manufact. Code", 0x3FDFC}, {"Device Code (M29F002T)", 0x0}, {"Device Code (M29F002T)", 0x3FDFC}};
        e.cite_cmd = "Memory_Datasheets/16/M29F002B.pdf p.8";
        e.cite_status = "Memory_Datasheets/16/M29F002B.pdf p.10";
        e.cite_erase = "Memory_Datasheets/16/M29F002B.pdf p.10";
        e.cite_program = "Memory_Datasheets/16/M29F002B.pdf p.9";
        e.cite_id = "Memory_Datasheets/16/M29F002B.pdf p.6";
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
        e.has_vid = true;
        e.oe_vid = true;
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
        e.truth_ids = {{0x2, 0x00}, {0x42, 0x00}, {0x0, 0x20}, {0x1, 0x34}, {0x3FDFC, 0x20}, {0x3FDFD, 0x34}};
        e.truth = nor_tt_m29f002(T::H, "Device Code (M29F002B)");
        e.pinout = PINOUT_M29F002T();
        e.truth_address = {{"Block Protection Verify", 0x2}, {"Block Unprotection Verify", 0x42}, {"Manufact. Code", 0x0},
                          {"Manufact. Code", 0x3FDFC}, {"Device Code (M29F002B)", 0x0}, {"Device Code (M29F002B)", 0x3FDFC}};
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
        e.truth_ids = {{0x2, 0x00}, {0x42, 0x00}, {0x0, 0x20}, {0x1, 0xB0}, {0x3FDFC, 0x20}, {0x3FDFD, 0xB0}};
        e.truth = nor_tt_m29f002(T::X, "Device Code (M29F002NT)");
        e.pinout = PINOUT_M29F002NT();
        e.truth_address = {{"Block Protection Verify", 0x2}, {"Block Unprotection Verify", 0x42}, {"Manufact. Code", 0x0},
                          {"Manufact. Code", 0x3FDFC}, {"Device Code (M29F002NT)", 0x0}, {"Device Code (M29F002NT)", 0x3FDFC}};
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
        e.truth_ids = {{0x0, 0x04}, {0x1, 0xB0}, {0x2, 0x00}};
        e.truth = nor_tt_mbm29f002();
        e.pinout = nor_dip_mbm29f002();
        e.truth_address = {{"Verify Sector Protection", 0x2}};
        e.cite_cmd = "Memory_Datasheets/16/MBM29F002.pdf p.15";
        e.cite_status = "Memory_Datasheets/16/MBM29F002.pdf p.18";
        e.cite_erase = "Memory_Datasheets/16/MBM29F002.pdf p.17";
        e.cite_program = "Memory_Datasheets/16/MBM29F002.pdf p.16";
        e.cite_id = "Memory_Datasheets/16/MBM29F002.pdf p.12";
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
        e.has_vid = true;                /* p.11 */
        e.oe_vid = true;
        e.hw_id_low_mask = 0x440;      /* p.10: A6 and A10 low */
        e.protect_pulse_us = 100;      /* p.27: tWPP */
        e.read_we_low = true;          /* p.10 Table 2 note 3: WE can be VIL if OE is VIL */
        return e;
    }();
    return s;
}

inline const NorSpec& mbm29f002b() {
    static NorSpec s = [] {
        NorSpec e = mbm29f002t();
        e.part = "MBM29F002B";
        e.truth_ids = {{0x0, 0x04}, {0x1, 0x34}, {0x2, 0x00}};
        e.truth = nor_tt_mbm29f002();
        e.pinout = nor_dip_mbm29f002();
        e.truth_address = {{"Verify Sector Protection", 0x2}};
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
    e.has_vid = true;
    e.oe_vid = true;                   /* the chip unprotect puts VID on /OE */
    e.hw_id_low_mask = kNorNoLowBits;  /* A6 = X */
    /* MX29F001.pdf p.12, MX29F002-002N.pdf p.12, MX29F004.pdf p.13,
     * MX29F022.pdf p.12: in the protect verify "the address, except for A1,
     * are don't care" (Table 2: A0 X). */
    e.hw_lock_a1_only = true;
    e.protect_pulse_us = 10;           /* tWPP1 */
    e.unprotect_pulse_us = 12000;      /* tWPP2 */
    e.protect_command = true;          /* the protect without 12 V */
    return e;
}

inline const NorSpec& mx29f001t() {
    static NorSpec s = [] {
        NorSpec e = mx_base();
        e.part = "MX29F001T";
        e.truth_ids = {{0x0, 0xC2}, {0x1, 0x18}, {0x40, 0xC2}, {0x41, 0x18}, {0x2, 0x00}, {0x3, 0x00}, {0x42, 0x00}, {0x43, 0x00}};
        e.truth = nor_tt_mx("Memory_Datasheets/16/MX29F001.pdf p.6 TABLE 2 BUS OPERATION", T::X, false);
        e.pinout = PINOUT_MX29F001T();
        e.truth_address = {{"Read Silicon ID Manufacturer Code", 0x0}, {"Read Silicon ID Manufacturer Code", 0x40},
                          {"Read Silicon ID Device Code", 0x0}, {"Read Silicon ID Device Code", 0x40},
                          {"Chip Unprotect with 12V system", 0x40},
                          {"Verify Chip Protect with 12V system", 0x2}, {"Verify Chip Protect with 12V system", 0x42},
                          {"Chip Unprotect without 12V system", 0x40}};
        e.cite_cmd = "Memory_Datasheets/16/MX29F001.pdf p.5";
        e.cite_status = "Memory_Datasheets/16/MX29F001.pdf p.9";
        e.cite_erase = "Memory_Datasheets/16/MX29F001.pdf p.8";
        e.cite_program = "Memory_Datasheets/16/MX29F001.pdf p.7";
        e.cite_id = "Memory_Datasheets/16/MX29F001.pdf p.6";
        e.size = 0x20000;
        e.sector_starts = kNorSectorsMx001T;
        e.sector_count = 7;
        e.device_id = 0x18;            /* p.7 Table 3 */
        e.has_dq2 = false;             /* p.9 Table 4 */
        e.chip_erase_us = 3000000ULL;  /* p.37: typ 3 s (max 24 s) */
        e.lock_query = NOR_LQ_CHIP;    /* p.12 */
        e.protect_unit = NOR_PROTECT_CHIP;
        nor_truth_mx_verify(e, "Verify Chip Protect/Unprotect without 12V system");
        return e;
    }();
    return s;
}

inline const NorSpec& mx29f001b() {
    static NorSpec s = [] {
        NorSpec e = mx29f001t();
        e.part = "MX29F001B";
        e.truth_ids = {{0x0, 0xC2}, {0x1, 0x19}, {0x40, 0xC2}, {0x41, 0x19}, {0x2, 0x00}, {0x3, 0x00}, {0x42, 0x00}, {0x43, 0x00}};
        e.truth = nor_tt_mx("Memory_Datasheets/16/MX29F001.pdf p.6 TABLE 2 BUS OPERATION", T::X, false);
        e.pinout = PINOUT_MX29F001T();
        e.truth_address = {{"Read Silicon ID Manufacturer Code", 0x0}, {"Read Silicon ID Manufacturer Code", 0x40},
                          {"Read Silicon ID Device Code", 0x0}, {"Read Silicon ID Device Code", 0x40},
                          {"Chip Unprotect with 12V system", 0x40},
                          {"Verify Chip Protect with 12V system", 0x2}, {"Verify Chip Protect with 12V system", 0x42},
                          {"Chip Unprotect without 12V system", 0x40}};
        e.sector_starts = kNorSectorsMx001B;
        e.device_id = 0x19;
        nor_truth_mx_verify(e, "Verify Chip Protect/Unprotect without 12V system");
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
        e.truth_ids = {{0x0, 0xC2}, {0x1, 0xB0}, {0x40, 0xC2}, {0x41, 0xB0}, {0x2, 0x00}, {0x3, 0x00}, {0x42, 0x00}, {0x43, 0x00}};
        e.truth = nor_tt_mx("Memory_Datasheets/16/MX29F002-002N.pdf p.6 TABLE 2 BUS OPERATION", T::H, true);
        e.pinout = PINOUT_MX29F002T();
        e.truth_address = {{"Read Silicon ID Manufacturer Code", 0x0}, {"Read Silicon ID Manufacturer Code", 0x40},
                          {"Read Silicon ID Device Code", 0x0}, {"Read Silicon ID Device Code", 0x40},
                          {"Chip Unprotect with 12V system", 0x40},
                          {"Verify Sector Protect with 12V system", 0x2}, {"Verify Sector Protect with 12V system", 0x42},
                          {"Chip Unprotect without 12V system", 0x40}};
        e.cite_cmd = "Memory_Datasheets/16/MX29F002-002N.pdf p.5";
        e.cite_status = "Memory_Datasheets/16/MX29F002-002N.pdf p.9";
        e.cite_erase = "Memory_Datasheets/16/MX29F002-002N.pdf p.8";
        e.cite_program = "Memory_Datasheets/16/MX29F002-002N.pdf p.7";
        e.cite_id = "Memory_Datasheets/16/MX29F002-002N.pdf p.6";
        e.cite_reset = "Memory_Datasheets/16/MX29F002-002N.pdf p.6";
        e.size = 0x40000;
        e.sector_starts = kNorSectors002BT;
        e.sector_count = 7;
        e.device_id = 0xB0;
        e.reset_line = 21;
        nor_truth_mx_verify(e, "Verify Sector Protect/Unprotect without 12V system");
        return e;
    }();
    return s;
}

inline const NorSpec& mx29f002b() {
    static NorSpec s = [] {
        NorSpec e = mx29f002t();
        e.part = "MX29F002B";
        e.truth_ids = {{0x0, 0xC2}, {0x1, 0x34}, {0x40, 0xC2}, {0x41, 0x34}, {0x2, 0x00}, {0x3, 0x00}, {0x42, 0x00}, {0x43, 0x00}};
        e.truth = nor_tt_mx("Memory_Datasheets/16/MX29F002-002N.pdf p.6 TABLE 2 BUS OPERATION", T::H, true);
        e.pinout = PINOUT_MX29F002T();
        e.truth_address = {{"Read Silicon ID Manufacturer Code", 0x0}, {"Read Silicon ID Manufacturer Code", 0x40},
                          {"Read Silicon ID Device Code", 0x0}, {"Read Silicon ID Device Code", 0x40},
                          {"Chip Unprotect with 12V system", 0x40},
                          {"Verify Sector Protect with 12V system", 0x2}, {"Verify Sector Protect with 12V system", 0x42},
                          {"Chip Unprotect without 12V system", 0x40}};
        e.sector_starts = kNorSectors002B;
        e.device_id = 0x34;
        nor_truth_mx_verify(e, "Verify Sector Protect/Unprotect without 12V system");
        return e;
    }();
    return s;
}

inline const NorSpec& mx29f002nt() {
    static NorSpec s = [] {
        NorSpec e = mx29f002t();
        e.part = "MX29F002NT";
        e.truth_ids = {{0x0, 0xC2}, {0x1, 0xB0}, {0x40, 0xC2}, {0x41, 0xB0}, {0x2, 0x00}, {0x3, 0x00}, {0x42, 0x00}, {0x43, 0x00}};
        e.truth = nor_tt_mx("Memory_Datasheets/16/MX29F002-002N.pdf p.6 TABLE 2 BUS OPERATION", T::X, true);
        e.pinout = PINOUT_MX29F002NT();
        e.truth_address = {{"Read Silicon ID Manufacturer Code", 0x0}, {"Read Silicon ID Manufacturer Code", 0x40},
                          {"Read Silicon ID Device Code", 0x0}, {"Read Silicon ID Device Code", 0x40},
                          {"Chip Unprotect with 12V system", 0x40},
                          {"Verify Sector Protect with 12V system", 0x2}, {"Verify Sector Protect with 12V system", 0x42},
                          {"Chip Unprotect without 12V system", 0x40}};
        e.reset_line = 0;
        nor_truth_mx_verify(e, "Verify Sector Protect/Unprotect without 12V system");
        return e;
    }();
    return s;
}

inline const NorSpec& mx29f002nb() {
    static NorSpec s = [] {
        NorSpec e = mx29f002b();
        e.part = "MX29F002NB";
        e.truth_ids = {{0x0, 0xC2}, {0x1, 0x34}, {0x40, 0xC2}, {0x41, 0x34}, {0x2, 0x00}, {0x3, 0x00}, {0x42, 0x00}, {0x43, 0x00}};
        e.truth = nor_tt_mx("Memory_Datasheets/16/MX29F002-002N.pdf p.6 TABLE 2 BUS OPERATION", T::X, true);
        e.pinout = PINOUT_MX29F002NT();
        e.truth_address = {{"Read Silicon ID Manufacturer Code", 0x0}, {"Read Silicon ID Manufacturer Code", 0x40},
                          {"Read Silicon ID Device Code", 0x0}, {"Read Silicon ID Device Code", 0x40},
                          {"Chip Unprotect with 12V system", 0x40},
                          {"Verify Sector Protect with 12V system", 0x2}, {"Verify Sector Protect with 12V system", 0x42},
                          {"Chip Unprotect without 12V system", 0x40}};
        e.reset_line = 0;
        nor_truth_mx_verify(e, "Verify Sector Protect/Unprotect without 12V system");
        return e;
    }();
    return s;
}

/* Memory_Datasheets/16/MX29F004.pdf: Macronix PM0554 Rev 1.4. 512 KB, no /RESET. */
inline const NorSpec& mx29f004t() {
    static NorSpec s = [] {
        NorSpec e = mx_base();
        e.part = "MX29F004T";
        e.truth_ids = {{0x0, 0xC2}, {0x1, 0x45}, {0x40, 0xC2}, {0x41, 0x45}, {0x2, 0x00}, {0x3, 0x00}, {0x42, 0x00}, {0x43, 0x00}};
        e.truth = nor_tt_mx("Memory_Datasheets/16/MX29F004.pdf p.7 TABLE 2 BUS OPERATION", T::X, false);
        e.pinout = PINOUT_MX29F004T();
        e.truth_address = {{"Read Silicon ID Manufacturer Code", 0x0}, {"Read Silicon ID Manufacturer Code", 0x40},
                          {"Read Silicon ID Device Code", 0x0}, {"Read Silicon ID Device Code", 0x40},
                          {"Chip Unprotect with 12V system", 0x40},
                          {"Verify Chip Protect with 12V system", 0x2}, {"Verify Chip Protect with 12V system", 0x42},
                          {"Chip Unprotect without 12V system", 0x40}};
        e.cite_cmd = "Memory_Datasheets/16/MX29F004.pdf p.6";
        e.cite_status = "Memory_Datasheets/16/MX29F004.pdf p.9";
        e.cite_erase = "Memory_Datasheets/16/MX29F004.pdf p.8";
        e.cite_program = "Memory_Datasheets/16/MX29F004.pdf p.8";
        e.cite_id = "Memory_Datasheets/16/MX29F004.pdf p.7";
        e.size = 0x80000;
        e.sector_starts = kNorSectors004T;
        e.sector_count = 11;
        e.device_id = 0x45;
        e.sector_erase_us = 10400000ULL;  /* p.34: max 10.4 s */
        e.chip_erase_us = 4000000ULL;     /* p.34: typ 4 s (max 32 s) */
        /* p.13: chip protection, it disables program and erase of all
         * sectors. */
        e.protect_unit = NOR_PROTECT_CHIP;
        nor_truth_mx_verify(e, "Verify Chip Protect/Unprotect without 12V system");
        return e;
    }();
    return s;
}

inline const NorSpec& mx29f004b() {
    static NorSpec s = [] {
        NorSpec e = mx29f004t();
        e.part = "MX29F004B";
        e.truth_ids = {{0x0, 0xC2}, {0x1, 0x46}, {0x40, 0xC2}, {0x41, 0x46}, {0x2, 0x00}, {0x3, 0x00}, {0x42, 0x00}, {0x43, 0x00}};
        e.truth = nor_tt_mx("Memory_Datasheets/16/MX29F004.pdf p.7 TABLE 2 BUS OPERATION", T::X, false);
        e.pinout = PINOUT_MX29F004T();
        e.truth_address = {{"Read Silicon ID Manufacturer Code", 0x0}, {"Read Silicon ID Manufacturer Code", 0x40},
                          {"Read Silicon ID Device Code", 0x0}, {"Read Silicon ID Device Code", 0x40},
                          {"Chip Unprotect with 12V system", 0x40},
                          {"Verify Chip Protect with 12V system", 0x2}, {"Verify Chip Protect with 12V system", 0x42},
                          {"Chip Unprotect without 12V system", 0x40}};
        e.sector_starts = kNorSectors004B;
        e.device_id = 0x46;
        nor_truth_mx_verify(e, "Verify Chip Protect/Unprotect without 12V system");
        return e;
    }();
    return s;
}

/* Memory_Datasheets/16/MX29F022.pdf: Macronix PM0556 Rev 1.1. /RESET on pin 1 of T and B. */
inline const NorSpec& mx29f022t() {
    static NorSpec s = [] {
        NorSpec e = mx29f002t();
        e.part = "MX29F022T";
        e.truth_ids = {{0x0, 0xC2}, {0x1, 0x36}, {0x40, 0xC2}, {0x41, 0x36}, {0x2, 0x00}, {0x3, 0x00}, {0x42, 0x00}, {0x43, 0x00}};
        e.truth = nor_tt_mx("Memory_Datasheets/16/MX29F022.pdf p.6 TABLE 2 BUS OPERATION", T::H, false);
        e.pinout = PINOUT_MX29F022T();
        e.truth_address = {{"Read Silicon ID Manufacturer Code", 0x0}, {"Read Silicon ID Manufacturer Code", 0x40},
                          {"Read Silicon ID Device Code", 0x0}, {"Read Silicon ID Device Code", 0x40},
                          {"Chip Unprotect with 12V system", 0x40},
                          {"Verify Chip Protect with 12V system", 0x2}, {"Verify Chip Protect with 12V system", 0x42},
                          {"Chip Unprotect without 12V system", 0x40}};
        e.cite_cmd = "Memory_Datasheets/16/MX29F022.pdf p.5";
        e.cite_status = "Memory_Datasheets/16/MX29F022.pdf p.9";
        e.cite_erase = "Memory_Datasheets/16/MX29F022.pdf p.8";
        e.cite_program = "Memory_Datasheets/16/MX29F022.pdf p.7";
        e.cite_id = "Memory_Datasheets/16/MX29F022.pdf p.6";
        e.cite_reset = "Memory_Datasheets/16/MX29F022.pdf p.6";
        e.device_id = 0x36;
        e.chip_erase_us = 3000000ULL;  /* p.41: typ 3 s (max 24 s) */
        /* p.12: hardware chip protection, it disables program and erase of
         * all sectors. */
        e.protect_unit = NOR_PROTECT_CHIP;
        nor_truth_mx_verify(e, "Verify Chip Protect/Unprotect without 12V system");
        return e;
    }();
    return s;
}

inline const NorSpec& mx29f022b() {
    static NorSpec s = [] {
        NorSpec e = mx29f022t();
        e.part = "MX29F022B";
        e.truth_ids = {{0x0, 0xC2}, {0x1, 0x37}, {0x40, 0xC2}, {0x41, 0x37}, {0x2, 0x00}, {0x3, 0x00}, {0x42, 0x00}, {0x43, 0x00}};
        e.truth = nor_tt_mx("Memory_Datasheets/16/MX29F022.pdf p.6 TABLE 2 BUS OPERATION", T::H, false);
        e.pinout = PINOUT_MX29F022T();
        e.truth_address = {{"Read Silicon ID Manufacturer Code", 0x0}, {"Read Silicon ID Manufacturer Code", 0x40},
                          {"Read Silicon ID Device Code", 0x0}, {"Read Silicon ID Device Code", 0x40},
                          {"Chip Unprotect with 12V system", 0x40},
                          {"Verify Chip Protect with 12V system", 0x2}, {"Verify Chip Protect with 12V system", 0x42},
                          {"Chip Unprotect without 12V system", 0x40}};
        e.sector_starts = kNorSectors002B;
        e.device_id = 0x37;
        nor_truth_mx_verify(e, "Verify Chip Protect/Unprotect without 12V system");
        return e;
    }();
    return s;
}

inline const NorSpec& mx29f022nt() {
    static NorSpec s = [] {
        NorSpec e = mx29f022t();
        e.part = "MX29F022NT";
        e.truth_ids = {{0x0, 0xC2}, {0x1, 0x36}, {0x40, 0xC2}, {0x41, 0x36}, {0x2, 0x00}, {0x3, 0x00}, {0x42, 0x00}, {0x43, 0x00}};
        e.truth = nor_tt_mx("Memory_Datasheets/16/MX29F022.pdf p.6 TABLE 2 BUS OPERATION", T::X, false);
        e.pinout = PINOUT_MX29F022NT();
        e.truth_address = {{"Read Silicon ID Manufacturer Code", 0x0}, {"Read Silicon ID Manufacturer Code", 0x40},
                          {"Read Silicon ID Device Code", 0x0}, {"Read Silicon ID Device Code", 0x40},
                          {"Chip Unprotect with 12V system", 0x40},
                          {"Verify Chip Protect with 12V system", 0x2}, {"Verify Chip Protect with 12V system", 0x42},
                          {"Chip Unprotect without 12V system", 0x40}};
        e.reset_line = 0;
        nor_truth_mx_verify(e, "Verify Chip Protect/Unprotect without 12V system");
        return e;
    }();
    return s;
}

inline const NorSpec& mx29f022nb() {
    static NorSpec s = [] {
        NorSpec e = mx29f022b();
        e.part = "MX29F022NB";
        e.truth_ids = {{0x0, 0xC2}, {0x1, 0x37}, {0x40, 0xC2}, {0x41, 0x37}, {0x2, 0x00}, {0x3, 0x00}, {0x42, 0x00}, {0x43, 0x00}};
        e.truth = nor_tt_mx("Memory_Datasheets/16/MX29F022.pdf p.6 TABLE 2 BUS OPERATION", T::X, false);
        e.pinout = PINOUT_MX29F022NT();
        e.truth_address = {{"Read Silicon ID Manufacturer Code", 0x0}, {"Read Silicon ID Manufacturer Code", 0x40},
                          {"Read Silicon ID Device Code", 0x0}, {"Read Silicon ID Device Code", 0x40},
                          {"Chip Unprotect with 12V system", 0x40},
                          {"Verify Chip Protect with 12V system", 0x2}, {"Verify Chip Protect with 12V system", 0x42},
                          {"Chip Unprotect without 12V system", 0x40}};
        e.reset_line = 0;
        nor_truth_mx_verify(e, "Verify Chip Protect/Unprotect without 12V system");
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
        e.truth_ids = {{0x0, 0x9D}, {0x1, 0x1D}, {0x3FDFC, 0x9D}, {0x3FDFD, 0x1D}};
        e.truth = nor_tt_pmc("Memory_Datasheets/16/PM29F002.pdf p.6 Table 3 Bus Operation Modes");
        e.pinout = PINOUT_PM29F002T();
        e.truth_address = {{"Product Identification Hardware (Manufacturer Code)", 0x0}, {"Product Identification Hardware (Manufacturer Code)", 0x3FDFC}, {"Product Identification Hardware (Device Code)", 0x0}, {"Product Identification Hardware (Device Code)", 0x3FDFC}};
        e.cite_cmd = "Memory_Datasheets/16/PM29F002.pdf p.7";
        e.cite_status = "Memory_Datasheets/16/PM29F002.pdf p.5";
        e.cite_erase = "Memory_Datasheets/16/PM29F002.pdf p.9";
        e.cite_program = "Memory_Datasheets/16/PM29F002.pdf p.8";
        e.cite_id = "Memory_Datasheets/16/PM29F002.pdf p.7";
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
        e.has_vid = true;                /* p.6: 12.0 +- 0.5 V */
        e.hw_id_low_mask = kNorNoLowBits;  /* p.6: A2-A17 = X */
        return e;
    }();
    return s;
}

inline const NorSpec& pm29f002b() {
    static NorSpec s = [] {
        NorSpec e = pm29f002t();
        e.part = "PM29F002B";
        e.truth_ids = {{0x0, 0x9D}, {0x1, 0x2D}, {0x3FDFC, 0x9D}, {0x3FDFD, 0x2D}};
        e.truth = nor_tt_pmc("Memory_Datasheets/16/PM29F002.pdf p.6 Table 3 Bus Operation Modes");
        e.pinout = PINOUT_PM29F002T();
        e.truth_address = {{"Product Identification Hardware (Manufacturer Code)", 0x0}, {"Product Identification Hardware (Manufacturer Code)", 0x3FDFC}, {"Product Identification Hardware (Device Code)", 0x0}, {"Product Identification Hardware (Device Code)", 0x3FDFC}};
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
        e.truth_ids = {{0x0, 0x37}, {0x1, 0xA4}, {0x2, 0x00}, {0x3, 0x7F}};
        e.truth = nor_tt_amic("Memory_Datasheets/17/A29010.pdf p.4 Table 1 Device Bus Operations, p.6 Table 3 Autoselect Codes", T::X);
        e.pinout = PINOUT_A29010();
        e.truth_address = {{"Sector Protection Verification", 0x2}, {"Continuation ID", 0x2}};
        e.cite_cmd = "Memory_Datasheets/17/A29010.pdf p.11";
        e.cite_status = "Memory_Datasheets/17/A29010.pdf p.12";
        e.cite_erase = "Memory_Datasheets/17/A29010.pdf p.10";
        e.cite_program = "Memory_Datasheets/17/A29010.pdf p.9";
        e.cite_id = "Memory_Datasheets/17/A29010.pdf p.6";
        e.cite_cycle = "Memory_Datasheets/17/A29010.pdf p.11";
        e.size = 0x20000;
        e.sector_starts = nor_uniform_sectors(0x20000, 0x8000);
        e.sector_count = 4;
        static const NorId ids[] = {{0x0, 0x37}, {0x1, 0xA4}, {0x3, 0x7F}};
        e.ids = ids;
        e.device_id = 0xA4;
        e.max_cycle_gap_us = 50;
        e.reset_line = 0;
        e.has_vid = true;                /* p.16 (p.4 12.0 +- 0.5 V) */
        e.oe_vid = true;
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
        e.truth_ids = {{0x0, 0x37}, {0x1, 0xA4}, {0x2, 0x00}, {0x3, 0x7F}};
        e.truth = nor_tt_amic("Memory_Datasheets/17/A29512.pdf p.5 Table 1 Device Bus Operations, p.7 Table 3 Autoselect Codes", T::X);
        e.pinout = PINOUT_A29512();
        e.truth_address = {{"Sector Protection Verification", 0x2}, {"Continuation ID", 0x2}};
        e.cite_cmd = "Memory_Datasheets/17/A29512.pdf p.12";
        e.cite_status = "Memory_Datasheets/17/A29512.pdf p.13";
        e.cite_erase = "Memory_Datasheets/17/A29512.pdf p.11";
        e.cite_program = "Memory_Datasheets/17/A29512.pdf p.10";
        e.cite_id = "Memory_Datasheets/17/A29512.pdf p.7";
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
        e.truth_ids = {{0x0, 0x37}, {0x1, 0x86}, {0x2, 0x00}, {0x3, 0x7F}};
        e.truth = nor_tt_amic("Memory_Datasheets/17/A29040.pdf p.4 Table 1 Device Bus Operations, p.6 Table 3 Autoselect Codes", T::X);
        e.pinout = PINOUT_A29040();
        e.truth_address = {{"Sector Protection Verification", 0x2}, {"Continuation ID", 0x2}};
        e.cite_cmd = "Memory_Datasheets/17/A29040.pdf p.10";
        e.cite_status = "Memory_Datasheets/17/A29040.pdf p.11";
        e.cite_erase = "Memory_Datasheets/17/A29040.pdf p.9";
        e.cite_program = "Memory_Datasheets/17/A29040.pdf p.8";
        e.cite_id = "Memory_Datasheets/17/A29040.pdf p.6";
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
    e.has_vid = true;
    /* p.5 TABLE 3: SECTOR PROTECTION is OE and A9 at VID, A6 L and a WE
     * pulse. p.10: the procedure is in a supplement that is not in the
     * repository; no pulse width is given: any pulse. VERIFY SECTOR
     * UNPROTECTION reads the status with A6 H. */
    e.oe_vid = true;
    e.protect_pulse_us = 1;
    e.hw_lock_low_mask = kNorNoLowBits;
    return e;
}

inline const NorSpec& en29f010() {
    static NorSpec s = [] {
        NorSpec e = en29f_base();
        e.part = "EN29F010";
        e.truth_ids = {{0x0, 0x7F}, {0x100, 0x1C}, {0x1, 0x20}, {0x101, 0x20}, {0x2, 0x00}, {0x42, 0x00}};
        e.truth = nor_tt_en29f("Memory_Datasheets/17/EN29F010.pdf p.5 TABLE 3 OPERATING MODES", true);
        e.pinout = PINOUT_EN29F010();
        e.truth_address = {{"READ MANUFACTURE ID", 0x0}, {"READ MANUFACTURE ID", 0x100}, {"READ DEVICE ID", 0x0},
                          {"READ DEVICE ID", 0x100}, {"VERIFY SECTOR PROTECTION", 0x2},
                          {"VERIFY SECTOR UNPROTECTION", 0x42}, {"SECTOR UNPROTECTION", 0x42}};
        e.cite_cmd = "Memory_Datasheets/17/EN29F010.pdf p.8";
        e.cite_status = "Memory_Datasheets/17/EN29F010.pdf p.11";
        e.cite_erase = "Memory_Datasheets/17/EN29F010.pdf p.9";
        e.cite_program = "Memory_Datasheets/17/EN29F010.pdf p.9";
        e.cite_id = "Memory_Datasheets/17/EN29F010.pdf p.8";
        e.size = 0x20000;
        e.sector_starts = nor_uniform_sectors(0x20000, 0x4000);
        e.sector_count = 8;
        e.device_id = 0x20;
        /* p.5 Table 4: the device ID with A8 X */
        static const NorId ids[] = {{0x000, 0x7F}, {0x100, 0x1C}, {0x001, 0x20}, {0x101, 0x20}};
        e.ids = ids;
        e.id_count = 4;
        e.unprotect_pulse_us = 1;      /* p.5 TABLE 3: SECTOR UNPROTECTION, A6 H; no width given */
        return e;
    }();
    return s;
}

inline const NorSpec& en29f512() {
    static NorSpec s = [] {
        NorSpec e = en29f010();
        e.part = "EN29F512";
        e.truth_ids = {{0x0, 0x7F}, {0x100, 0x1C}, {0x1, 0x21}, {0x101, 0x21}, {0x2, 0x00}, {0x42, 0x00}};
        e.truth = nor_tt_en29f("Memory_Datasheets/17/EN29F512.pdf p.5 TABLE 3 OPERATING MODES", true);
        e.pinout = PINOUT_EN29F512();
        e.truth_address = {{"READ MANUFACTURE ID", 0x0}, {"READ MANUFACTURE ID", 0x100}, {"READ DEVICE ID", 0x0},
                          {"READ DEVICE ID", 0x100}, {"VERIFY SECTOR PROTECTION", 0x2},
                          {"VERIFY SECTOR UNPROTECTION", 0x42}, {"SECTOR UNPROTECTION", 0x42}};
        e.cite_cmd = "Memory_Datasheets/17/EN29F512.pdf p.8";
        e.cite_status = "Memory_Datasheets/17/EN29F512.pdf p.11";
        e.cite_erase = "Memory_Datasheets/17/EN29F512.pdf p.9";
        e.cite_program = "Memory_Datasheets/17/EN29F512.pdf p.9";
        e.cite_id = "Memory_Datasheets/17/EN29F512.pdf p.8";
        e.size = 0x10000;
        e.sector_starts = nor_uniform_sectors(0x10000, 0x4000);
        e.sector_count = 4;
        e.device_id = 0x21;
        /* p.5 Table 4: the device ID with A8 X */
        static const NorId ids[] = {{0x000, 0x7F}, {0x100, 0x1C}, {0x001, 0x21}, {0x101, 0x21}};
        e.ids = ids;
        e.id_count = 4;
        e.chip_erase_us = 1500000ULL;  /* p.23: typ 1.5 s (max 17.5 s) */
        return e;
    }();
    return s;
}

inline const NorSpec& en29f040() {
    static NorSpec s = [] {
        NorSpec e = en29f_base();
        e.part = "EN29F040";
        e.truth_ids = {{0x0, 0x7F}, {0x100, 0x1C}, {0x1, 0x7F}, {0x101, 0x04}, {0x2, 0x00}, {0x42, 0x00}};
        e.truth = nor_tt_en29f("Memory_Datasheets/17/EN29F040.pdf p.5 TABLE 3 OPERATING MODES", false);
        e.pinout = PINOUT_EN29F040();
        e.truth_address = {{"READ MANUFACTURE ID", 0x0}, {"READ MANUFACTURE ID", 0x100}, {"READ DEVICE ID", 0x0},
                          {"READ DEVICE ID", 0x100}, {"VERIFY SECTOR PROTECTION", 0x2},
                          {"VERIFY SECTOR UNPROTECTION", 0x42}};
        e.cite_cmd = "Memory_Datasheets/17/EN29F040.pdf p.8";
        e.cite_status = "Memory_Datasheets/17/EN29F040.pdf p.11";
        e.cite_erase = "Memory_Datasheets/17/EN29F040.pdf p.9";
        e.cite_program = "Memory_Datasheets/17/EN29F040.pdf p.9";
        e.cite_id = "Memory_Datasheets/17/EN29F040.pdf p.8";
        e.size = 0x80000;
        e.sector_starts = kNorSectors8x64K;
        e.sector_count = 8;
        e.device_id = 0x04;
        static const NorId ids[] = {{0x000, 0x7F}, {0x100, 0x1C}, {0x001, 0x7F}, {0x101, 0x04}};
        e.ids = ids;
        e.id_count = 4;
        e.oe_vid = true;                 /* p.20: A9 and OE# */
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
        e.truth_ids = {{0x0, 0x20}, {0x1, 0xE2}, {0x7FDFC, 0x20}, {0x7FDFD, 0xE2}};
        e.truth = nor_tt_m29f0x0b("Memory_Datasheets/17/M29F040B.pdf p.5 Table 4 Bus Operations");
        e.pinout = PINOUT_M29F040B();
        e.truth_address = {{"Read Manufacturer Code", 0x0}, {"Read Manufacturer Code", 0x7FDFC}, {"Read Device Code", 0x0}, {"Read Device Code", 0x7FDFC}};
        e.cite_cmd = "Memory_Datasheets/17/M29F040B.pdf p.7";
        e.cite_status = "Memory_Datasheets/17/M29F040B.pdf p.9";
        e.cite_erase = "Memory_Datasheets/17/M29F040B.pdf p.6";
        e.cite_program = "Memory_Datasheets/17/M29F040B.pdf p.6";
        e.cite_id = "Memory_Datasheets/17/M29F040B.pdf p.5";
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
        e.has_vid = true;                /* p.12 */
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
        e.truth_ids = {{0x0, 0x20}, {0x1, 0x20}, {0x1FDFC, 0x20}, {0x1FDFD, 0x20}};
        e.truth = nor_tt_m29f0x0b("Memory_Datasheets/17/M29F010B.pdf p.5 Table 4 Bus Operations");
        e.pinout = PINOUT_M29F010B();
        e.truth_address = {{"Read Manufacturer Code", 0x0}, {"Read Manufacturer Code", 0x1FDFC}, {"Read Device Code", 0x0}, {"Read Device Code", 0x1FDFC}};
        e.cite_cmd = "Memory_Datasheets/17/M29F010B.pdf p.7";
        e.cite_status = "Memory_Datasheets/17/M29F010B.pdf p.9";
        e.cite_erase = "Memory_Datasheets/17/M29F010B.pdf p.6";
        e.cite_program = "Memory_Datasheets/17/M29F010B.pdf p.6";
        e.cite_id = "Memory_Datasheets/17/M29F010B.pdf p.5";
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
        e.truth_ids = {{0x0, 0x01}, {0x1, 0x20}, {0x1FC, 0x01}, {0x1FD, 0x20}, {0x2, 0x00}, {0x1FE, 0x00}};
        e.truth = nor_tt_nx29f010();
        e.pinout = PINOUT_NX29F010();
        e.truth_address = {{"Manufacturer Equivalent ID", 0x0}, {"Manufacturer Equivalent ID", 0x1FC},
                          {"Device Equivalent ID", 0x0}, {"Device Equivalent ID", 0x1FC},
                          {"Sector Protection Verification", 0x2}, {"Sector Protection Verification", 0x1FE}};
        e.cite_cmd = "Memory_Datasheets/17/NX29F010.pdf p.7";
        e.cite_status = "Memory_Datasheets/17/NX29F010.pdf p.10";
        e.cite_erase = "Memory_Datasheets/17/NX29F010.pdf p.9";
        e.cite_program = "Memory_Datasheets/17/NX29F010.pdf p.8";
        e.cite_id = "Memory_Datasheets/17/NX29F010.pdf p.5";
        e.cmd_mask = 0x7FFF;
        e.unlock1 = 0x5555;
        e.unlock2 = 0x2AAA;
        e.suspend_us = 0;              /* p.7: no erase suspend */
        e.program_us = 300;            /* p.20: max (commercial) */
        e.program_max_us = 300;
        e.has_vid = true;                /* p.14 */
        e.hw_id_low_mask = kNorNoLowBits;  /* p.5 Table 4: A8-A2 X */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/17/PM39F010-020-040.pdf: PMC Rev 1.2. 555/2AA, the decoded bits are not
 * given (p.9). 4 KB sectors SA/30, 64 KB blocks BA/50 (p.9 Table 3). */
inline NorSpec pm39f_base(const char* part, uint32_t size, uint8_t device, Pinout pinout) {
    NorSpec e{};
    e.part = part;
    e.truth = nor_tt_pmc("Memory_Datasheets/17/PM39F010-020-040.pdf p.9 Table 2 Bus Operation Modes");
    e.pinout = pinout;
    /* A2 - AMS = X: the ID rows also run with them high. The codes: p.7
     * Table 1 Product Identification (9Dh, the device code of the part). */
    const uint32_t hi = (size - 1) & ~0x203u;
    e.truth_ids = {{0x0, 0x9D}, {0x1, device}, {hi, 0x9D}, {hi + 1, device}};
    e.truth_address = {{"Product Identification Hardware (Manufacturer Code)", 0x0},
                       {"Product Identification Hardware (Manufacturer Code)", hi},
                       {"Product Identification Hardware (Device Code)", 0x0},
                       {"Product Identification Hardware (Device Code)", hi}};
    e.cite_cmd = "Memory_Datasheets/17/PM39F010-020-040.pdf p.9";
    e.cite_status = "Memory_Datasheets/17/PM39F010-020-040.pdf p.7";
    e.cite_erase = "Memory_Datasheets/17/PM39F010-020-040.pdf p.7";
    e.cite_program = "Memory_Datasheets/17/PM39F010-020-040.pdf p.6";
    e.cite_id = "Memory_Datasheets/17/PM39F010-020-040.pdf p.9";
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
    e.has_vid = true;                /* p.9 Table 2: VH */
    e.hw_id_low_mask = kNorNoLowBits;  /* p.9: A2-AMS = X */
    return e;
}

inline const NorSpec& pm39f010() {
    static NorSpec s = pm39f_base("PM39F010", 0x20000, 0x1C, PINOUT_PM39F010());
    return s;
}
inline const NorSpec& pm39f020() {
    static NorSpec s = pm39f_base("PM39F020", 0x40000, 0x4D, PINOUT_PM39F020());
    return s;
}
inline const NorSpec& pm39f040() {
    static NorSpec s = pm39f_base("PM39F040", 0x80000, 0x4E, PINOUT_PM39F040());
    return s;
}

/* Memory_Datasheets/17/S29C51002.pdf: SyncMOS V1.0, May 2002. 512-byte sectors (p.9), a 16 KB
 * boot block locked with VH on /OE and A9 (p.10), DQ7 and DQ6 only. */
inline const NorSpec& s29c51002t() {
    static NorSpec s = [] {
        NorSpec e{};
        e.part = "S29C51002T";
        e.truth_ids = {{0x0, 0x40}, {0x1, 0x02}};
        e.truth = nor_tt_s29c51002("Memory_Datasheets/17/S29C51002.pdf p.9 Table 1 Operation Modes Decoding");
        e.pinout = PINOUT_S29C51002T();
        e.truth_address = {};
        e.cite_cmd = "Memory_Datasheets/17/S29C51002.pdf p.10";
        e.cite_status = "Memory_Datasheets/17/S29C51002.pdf p.10";
        e.cite_erase = "Memory_Datasheets/17/S29C51002.pdf p.9";
        e.cite_program = "Memory_Datasheets/17/S29C51002.pdf p.9";
        e.cite_id = "Memory_Datasheets/17/S29C51002.pdf p.11";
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
        e.has_vid = true;                /* p.4 */
        e.oe_vid = true;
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
        e.truth_ids = {{0x0, 0x40}, {0x1, 0xA2}};
        e.truth = nor_tt_s29c51002("Memory_Datasheets/17/S29C51002.pdf p.9 Table 1 Operation Modes Decoding");
        e.pinout = PINOUT_S29C51002T();
        e.truth_address = {};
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
        e.truth_ids = {{0x0, 0x40}, {0x1, 0x02}};
        e.truth = nor_tt_s29c51002("Memory_Datasheets/17/V29C51002.pdf p.9 Table 1 Operation Modes Decoding");
        e.pinout = PINOUT_V29C51002T();
        e.truth_address = {};
        e.cite_cmd = "Memory_Datasheets/17/V29C51002.pdf p.10";
        e.cite_status = "Memory_Datasheets/17/V29C51002.pdf p.10";
        e.cite_erase = "Memory_Datasheets/17/V29C51002.pdf p.9";
        e.cite_program = "Memory_Datasheets/17/V29C51002.pdf p.10";
        e.cite_id = "Memory_Datasheets/17/V29C51002.pdf p.11";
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
        e.truth_ids = {{0x0, 0x40}, {0x1, 0xA2}};
        e.truth = nor_tt_s29c51002("Memory_Datasheets/17/V29C51002.pdf p.9 Table 1 Operation Modes Decoding");
        e.pinout = PINOUT_V29C51002T();
        e.truth_address = {};
        e.device_id = 0xA2;
        e.lock_address = 0x00002;
        e.boot_start = 0x00000;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/V29C51004.pdf p.1 Packages and p.2 Pin Configurations:
 * 32-pin TSOP-I and 32-pin PLCC only. No DIP package. */
inline Pinout nor_dip_v29c51004() {
    return {};
}

/* The 1 Mbit and 4 Mbit parts of the S29C51002 family (Memory_Datasheets/47:
 * S29C51001, F29C51001, V29C51001, S29C51004, F29C51004, V29C51004). Each
 * sheet has the S29C51002 page layout: the timings on p.5, the sectors and
 * Table 1 on p.9, the Table 2 command cycles at 5555h and 2AAAh on p.10, the
 * Table 3 IDs and the boot block status on p.11. DQ7 and DQ6 only. A boot
 * block is locked with VH on /OE and A9. */
inline NorSpec s29c510_top(const char* part, const char* table1, const char* p9, const char* p10,
                           const char* p11, Pinout pinout, uint32_t size, uint32_t sector,
                           uint8_t device, uint32_t boot_size) {
    NorSpec e{};
    e.part = part;
    e.truth_ids = {{0x0, 0x40}, {0x1, device}};
    e.truth = nor_tt_s29c51002(table1);
    e.pinout = pinout;
    e.truth_address = {};
    e.cite_cmd = p10;
    e.cite_status = p10;
    e.cite_erase = p9;
    e.cite_program = p9;
    e.cite_id = p11;
    e.cite_lockout = p10;
    e.size = size;
    e.cmd_mask = 0x7FF;            /* the decoded bits are not given: A10-A0 */
    e.unlock1 = 0x555;
    e.unlock2 = 0x2AA;
    e.sector_starts = nor_uniform_sectors(size, sector);
    e.sector_count = static_cast<int>(size / sector);
    e.manufacturer_id = 0x40;      /* Table 3 */
    e.device_id = device;
    e.id_mask = 0xF;               /* Table 3: XXXX0h, XXX1h */
    e.va_status = true;
    e.must_be_erased = true;       /* "A sector must be first erased" */
    e.lock_query = NOR_LQ_BOOT;
    e.lock_dont_care = 0x3FFC;     /* Table 3: A2-A13 X */
    e.boot_start = size - boot_size;
    e.boot_size = boot_size;
    e.has_vid = true;              /* p.4: A9 and /OE to +13 V */
    e.oe_vid = true;
    e.hw_id_low_mask = kNorNoLowBits;
    e.protect_unit = NOR_PROTECT_BOOT;
    e.protect_pulse_us = 1;        /* no width given: the model locks on any pulse */
    return e;
}

/* B parts: Table 3 gives the boot block status with the upper address pins
 * VIL, and the bottom boot block at 0. */
inline NorSpec s29c510_bottom(NorSpec e, const char* part, uint8_t device) {
    e.part = part;
    e.truth_ids = {{0x0, 0x40}, {0x1, device}};
    e.device_id = device;
    e.lock_address = 0x00002;
    e.boot_start = 0x00000;
    return e;
}

/* SyncMOS V1.0, February 2003. 256 sectors of 512 bytes, an 8 KB boot block
 * (p.9). Table 3 (p.11): the boot block status at A14-A16 VIH (3CXX2h in
 * the text). */
inline const NorSpec& s29c51001t() {
    static NorSpec s = [] {
        NorSpec e = s29c510_top("S29C51001T",
                                "Memory_Datasheets/47/S29C51001.pdf p.9 Table 1 Operation Modes Decoding",
                                "Memory_Datasheets/47/S29C51001.pdf p.9", "Memory_Datasheets/47/S29C51001.pdf p.10",
                                "Memory_Datasheets/47/S29C51001.pdf p.11", PINOUT_S29C51001T(), 0x20000, 0x200,
                                0x01, 0x2000);
        e.program_us = 20;             /* p.5: max */
        e.program_max_us = 20;
        e.sector_erase_us = 10000;     /* p.5: max 10 ms */
        e.chip_erase_us = 3000000ULL;  /* p.5: typ 3 s, no maximum */
        e.lock_address = 0x1C002;
        return e;
    }();
    return s;
}

inline const NorSpec& s29c51001b() {
    static NorSpec s = s29c510_bottom(s29c51001t(), "S29C51001B", 0xA1);
    return s;
}

/* SyncMOS V1.0, May 1999. The S29C51001 rules (p.9, p.10, p.11). */
inline const NorSpec& f29c51001t() {
    static NorSpec s = [] {
        NorSpec e = s29c510_top("F29C51001T",
                                "Memory_Datasheets/47/F29C51001.pdf p.9 Table 1 Operation Modes Decoding",
                                "Memory_Datasheets/47/F29C51001.pdf p.9", "Memory_Datasheets/47/F29C51001.pdf p.10",
                                "Memory_Datasheets/47/F29C51001.pdf p.11", PINOUT_F29C51001T(), 0x20000, 0x200,
                                0x01, 0x2000);
        e.program_us = 20;             /* p.5: max */
        e.program_max_us = 20;
        e.sector_erase_us = 10000;     /* p.5: max 10 ms */
        e.chip_erase_us = 500000ULL;   /* p.5: typ 500 ms, no maximum */
        e.lock_address = 0x1C002;      /* p.11: 3CXX2h, A14-A16 VIH */
        return e;
    }();
    return s;
}

inline const NorSpec& f29c51001b() {
    static NorSpec s = s29c510_bottom(f29c51001t(), "F29C51001B", 0xA1);
    return s;
}

/* IM29F001.pdf p.3 Table 1 Operation Modes (no RESET pin). VH -> VPE. The
 * A1 column: "Verify Hardwired Data Protect" and "Manufacturer ID Byte 2"
 * have A1 VIH (truth_address 0x2), the other rows have A1 VIL or Ain. */
inline TruthTable nor_tt_im29f001() {
    return {"Memory_Datasheets/47/IM29F001.pdf p.3 Table 1 Operation Modes",
            {
                nor_row("Read", T::L, T::L, T::H, T::X, T::X, T::X, Mode::READ),
                nor_row("Standby", T::H, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY),
                nor_row("Output Disable", T::L, T::H, T::H, T::X, T::X, T::X, Mode::OUTPUT_DISABLE),
                nor_row("Write", T::L, T::H, T::L, T::X, T::X, T::X, Mode::WRITE),
                /* The enable programs the hardwired protection of the 32 pages. */
                nor_row("Enable Hardwired Data Protect", T::L, T::VPE, T::L, T::VPE, T::X, T::X, Mode::PROGRAM),
                /* Not here: "Disable Hardwired Data Protect" (CE# at VH). */
                nor_row("Verify Hardwired Data Protect", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
                nor_row("Manufacturer ID Byte 1", T::L, T::L, T::H, T::VPE, T::L, T::X, Mode::ID),
                nor_row("Manufacturer ID Byte 2", T::L, T::L, T::H, T::VPE, T::H, T::X, Mode::ID),
                nor_row("Device ID", T::L, T::L, T::H, T::VPE, T::H, T::X, Mode::ID),
            }};
}

/* Memory_Datasheets/47/IM29F001.pdf: IMT Preliminary Specification Rev.
 * 0.27. 256 pages of 512 bytes (p.3); the hardwired protection of the first
 * 32 pages from the top address (IM29F001T) or from the bottom address
 * (IM29F001B), 16 KB (p.3). The Table 2 command cycles at 5555H and 2AAAH
 * (p.4). Table 4 (p.5): the manufacturer ID 7FH at A1-A0 = 00 and 1FH at
 * A1-A0 = 11, the device ID at A1-A0 = 01, A16-A2 X. Table 3 (p.5): the
 * protection status in D0 at A1-A0 = 10, A16-A2 and D7-D1 don't care. DQ7
 * and DQ6 only (p.4). The program and page erase times are the p.7 maxima;
 * the chip erase is the p.3 typical 2 s (p.7: max 3 s). */
inline NorSpec im29f001(const char* part, uint8_t device, uint32_t boot_start) {
    NorSpec e{};
    e.part = part;
    e.truth_ids = {{0x0, 0x7F}, {0x1, device}, {0x2, 0xFE}, {0x3, 0x1F}};
    e.truth = nor_tt_im29f001();
    e.pinout = PINOUT_IM29F001T();
    e.truth_address = {{"Verify Hardwired Data Protect", 0x2}, {"Manufacturer ID Byte 2", 0x2}};
    e.cite_cmd = "Memory_Datasheets/47/IM29F001.pdf p.4 Table 2";
    e.cite_status = "Memory_Datasheets/47/IM29F001.pdf p.4";
    e.cite_erase = "Memory_Datasheets/47/IM29F001.pdf p.3";
    e.cite_program = "Memory_Datasheets/47/IM29F001.pdf p.4";
    e.cite_id = "Memory_Datasheets/47/IM29F001.pdf p.5 Tables 3-4";
    e.cite_lockout = "Memory_Datasheets/47/IM29F001.pdf p.3";
    e.size = 0x20000;
    e.cmd_mask = 0x7FFF;           /* the decoded bits are not given: A14-A0 */
    e.unlock1 = 0x5555;
    e.unlock2 = 0x2AAA;
    e.sector_starts = nor_uniform_sectors(0x20000, 0x200);
    e.sector_count = 256;
    e.manufacturer_id = 0x7F;
    e.device_id = device;
    static const NorId ids_t[] = {{0x0, 0x7F}, {0x1, 0xA0}, {0x3, 0x1F}};
    static const NorId ids_b[] = {{0x0, 0x7F}, {0x1, 0xA3}, {0x3, 0x1F}};
    e.ids = device == 0xA0 ? ids_t : ids_b;
    e.id_count = 3;
    e.id_mask = 0x3;               /* Table 4: A16-A2 X */
    e.program_us = 30;             /* p.7: tWHWH1 max */
    e.program_max_us = 30;
    e.sector_erase_us = 9000;      /* p.7: tWHWH2 max 9 ms */
    e.chip_erase_us = 2000000ULL;  /* p.3: typ 2 s (p.7 max 3 s) */
    e.lock_query = NOR_LQ_BOOT;
    e.lock_address = 0x00002;
    e.lock_dont_care = 0x1FFFC;
    e.lock_bits = 0x01;
    e.boot_start = boot_start;
    e.boot_size = 0x4000;
    e.has_vid = true;              /* p.6: VH 11.5-12.5 V on A9 and OE# */
    e.oe_vid = true;
    e.hw_id_low_mask = kNorNoLowBits;
    e.protect_unit = NOR_PROTECT_BOOT;
    e.protect_pulse_us = 1;        /* no width given: the model locks on any pulse */
    return e;
}

inline const NorSpec& im29f001t() {
    static NorSpec s = im29f001("IM29F001T", 0xA0, 0x1C000);
    return s;
}

inline const NorSpec& im29f001b() {
    static NorSpec s = im29f001("IM29F001B", 0xA3, 0x00000);
    return s;
}

/* Mosel Vitelic Rev 0.8, October 2000. p.11: the boot block status is at
 * XXX2h, and Table 3 gives A2-A16 as X for both boot locations. The
 * "must be first erased" text is on p.10. */
inline const NorSpec& v29c51001t() {
    static NorSpec s = [] {
        NorSpec e = s29c510_top("V29C51001T",
                                "Memory_Datasheets/47/V29C51001.pdf p.9 Table 1 Operation Modes Decoding",
                                "Memory_Datasheets/47/V29C51001.pdf p.9", "Memory_Datasheets/47/V29C51001.pdf p.10",
                                "Memory_Datasheets/47/V29C51001.pdf p.11", PINOUT_V29C51001T(), 0x20000, 0x200,
                                0x01, 0x2000);
        e.cite_program = "Memory_Datasheets/47/V29C51001.pdf p.10";
        e.program_us = 20;             /* p.5: max */
        e.program_max_us = 20;
        e.sector_erase_us = 10000;     /* p.5: max 10 ms */
        e.chip_erase_us = 2000000ULL;  /* p.5: typ 2 s, no maximum */
        e.lock_address = 0x00002;
        e.lock_dont_care = 0x1FFFC;
        return e;
    }();
    return s;
}

inline const NorSpec& v29c51001b() {
    static NorSpec s = s29c510_bottom(v29c51001t(), "V29C51001B", 0xA1);
    return s;
}

/* SyncMOS V1.0, May 2002. 512 sectors of 1 KB, a 16 KB boot block (p.1,
 * p.9). Table 3 (p.11): the boot block status at A14-A17 VIH (3CXX2h in the
 * text, A2-A13 X); the table does not name A18, so A18 is don't care. */
inline const NorSpec& s29c51004t() {
    static NorSpec s = [] {
        NorSpec e = s29c510_top("S29C51004T",
                                "Memory_Datasheets/47/S29C51004.pdf p.9 Table 1 Operation Modes Decoding",
                                "Memory_Datasheets/47/S29C51004.pdf p.9", "Memory_Datasheets/47/S29C51004.pdf p.10",
                                "Memory_Datasheets/47/S29C51004.pdf p.11", PINOUT_S29C51004T(), 0x80000, 0x400,
                                0x03, 0x4000);
        e.program_us = 35;             /* p.5: max */
        e.program_max_us = 35;
        e.sector_erase_us = 10000;     /* p.5: max 10 ms */
        e.chip_erase_us = 3000000ULL;  /* p.5: max 3.0 s, no typical value */
        e.lock_address = 0x3C002;
        e.lock_dont_care = 0x43FFC;
        return e;
    }();
    return s;
}

inline const NorSpec& s29c51004b() {
    static NorSpec s = s29c510_bottom(s29c51004t(), "S29C51004B", 0xA3);
    return s;
}

/* SyncMOS V1.0, November 1998. The S29C51004 rules (p.9, p.10, p.11). */
inline const NorSpec& f29c51004t() {
    static NorSpec s = [] {
        NorSpec e = s29c510_top("F29C51004T",
                                "Memory_Datasheets/47/F29C51004.pdf p.9 Table 1 Operation Modes Decoding",
                                "Memory_Datasheets/47/F29C51004.pdf p.9", "Memory_Datasheets/47/F29C51004.pdf p.10",
                                "Memory_Datasheets/47/F29C51004.pdf p.11", PINOUT_F29C51004T(), 0x80000, 0x400,
                                0x03, 0x4000);
        e.program_us = 20;             /* p.5: max */
        e.program_max_us = 20;
        e.sector_erase_us = 10000;     /* p.5: max 10 ms */
        e.chip_erase_us = 2000000ULL;  /* p.5: typ 2 s, no maximum */
        e.lock_address = 0x3C002;      /* p.11: 3CXX2h, A14-A17 VIH, A18 not named */
        e.lock_dont_care = 0x43FFC;
        return e;
    }();
    return s;
}

inline const NorSpec& f29c51004b() {
    static NorSpec s = s29c510_bottom(f29c51004t(), "F29C51004B", 0xA3);
    return s;
}

/* Mosel Vitelic Rev 1.5, October 2000. The S29C51004 rules (p.9, p.10,
 * p.11); TSOP-I and PLCC only. */
inline const NorSpec& v29c51004t() {
    static NorSpec s = [] {
        NorSpec e = s29c510_top("V29C51004T",
                                "Memory_Datasheets/47/V29C51004.pdf p.9 Table 1 Operation Modes Decoding",
                                "Memory_Datasheets/47/V29C51004.pdf p.9", "Memory_Datasheets/47/V29C51004.pdf p.10",
                                "Memory_Datasheets/47/V29C51004.pdf p.11", nor_dip_v29c51004(), 0x80000, 0x400,
                                0x03, 0x4000);
        e.program_us = 20;             /* p.5: max */
        e.program_max_us = 20;
        e.sector_erase_us = 10000;     /* p.5: max 10 ms */
        e.chip_erase_us = 2000000ULL;  /* p.5: typ 2 s, no maximum */
        e.lock_address = 0x3C002;      /* p.11: 3CXX2h, A14-A17 VIH, A18 not named */
        e.lock_dont_care = 0x43FFC;
        return e;
    }();
    return s;
}

inline const NorSpec& v29c51004b() {
    static NorSpec s = s29c510_bottom(v29c51004t(), "V29C51004B", 0xA3);
    return s;
}

/* Memory_Datasheets/17/W39F010.pdf: Winbond Rev A2, June 2002. 4 KB pages erased with PA/50
 * (p.8), a boot block lockout 70 at the top or the bottom (p.8), 10 us
 * pauses at the ID entry and exit (p.13). */
inline const NorSpec& w39f010() {
    static NorSpec s = [] {
        NorSpec e{};
        e.part = "W39F010";
        e.truth_ids = {};
        e.truth = nor_tt_w39f010();
        e.pinout = PINOUT_W39F010();
        e.truth_address = {};
        e.cite_cmd = "Memory_Datasheets/17/W39F010.pdf p.8";
        e.cite_status = "Memory_Datasheets/17/W39F010.pdf p.6";
        e.cite_erase = "Memory_Datasheets/17/W39F010.pdf p.6";
        e.cite_program = "Memory_Datasheets/17/W39F010.pdf p.5";
        e.cite_id = "Memory_Datasheets/17/W39F010.pdf p.13";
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
        e.truth_ids = {{0x0, 0x01}, {0x1, 0xB0}, {0x2, 0x00}};
        e.truth = nor_tt_am29f002bt(T::X);
        e.pinout = PINOUT_AM29F002NBT();
        e.truth_address = {{"Sector Protection Verification", 0x2}};
        e.reset_line = 0;
        return e;
    }();
    return s;
}

/* Am29F002BB, Am29F002NBB (AM29F002B.pdf): the bottom boot parts of the same
 * document. Sector map p.11 Table 3, device code 34h p.11 Table 4. */
inline const NorSpec& am29f002bb() {
    static NorSpec s = [] {
        NorSpec e = am29f002bt();
        e.part = "Am29F002BB";
        e.truth_ids = {{0x0, 0x01}, {0x1, 0x34}, {0x2, 0x00}};
        e.sector_starts = kNorSectors002B;
        e.device_id = 0x34;            /* p.11 Table 4: bottom boot */
        return e;
    }();
    return s;
}

inline const NorSpec& am29f002nbb() {
    static NorSpec s = [] {
        NorSpec e = am29f002nbt();
        e.part = "Am29F002NBB";
        e.truth_ids = {{0x0, 0x01}, {0x1, 0x34}, {0x2, 0x00}};
        e.sector_starts = kNorSectors002B;
        e.device_id = 0x34;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/16/A29001.pdf: the A290011 of the same document has no
 * hardware reset: pin 1 is NC (p.2), the RESET column is N/A (p.4 Table 1). */
inline const NorSpec& a290011t() {
    static NorSpec s = [] {
        NorSpec e = a29001t();
        e.part = "A290011T";
        e.truth = nor_tt_amic("Memory_Datasheets/16/A29001.pdf p.4 Table 1 Device Bus Operations, p.6 Table 4 Autoselect Codes", T::X);
        e.pinout = PINOUT_A290011T();
        e.reset_line = 0;
        return e;
    }();
    return s;
}

inline const NorSpec& a290011u() {
    static NorSpec s = [] {
        NorSpec e = a29001u();
        e.part = "A290011U";
        e.truth = nor_tt_amic("Memory_Datasheets/16/A29001.pdf p.4 Table 1 Device Bus Operations, p.6 Table 4 Autoselect Codes", T::X);
        e.pinout = PINOUT_A290011T();
        e.reset_line = 0;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/AT49F040T.pdf: Atmel 0998A, 01/98, one document for the
 * AT49F040 and the AT49F040T. The AT49F040T has the 16K boot block at
 * 7C000H-7FFFFH (p.4 note 1). The lockout detection read is at 00002H (p.3). */
static const uint32_t kNorSectorsAt49f040T[] = {0x00000, 0x7C000};

inline const NorSpec& at49f040t() {
    static NorSpec s = [] {
        NorSpec e = at49f040();
        e.part = "AT49F040T";
        e.truth_ids = {{0x0, 0x1F}, {0x1, 0x12}};
        e.truth = nor_tt_at49f040("Memory_Datasheets/47/AT49F040T.pdf p.5 Operating Modes");
        e.pinout = PINOUT_AT49F040T();
        e.cite_cmd = "Memory_Datasheets/47/AT49F040T.pdf p.4";
        e.cite_status = "Memory_Datasheets/47/AT49F040T.pdf p.3";
        e.cite_erase = "Memory_Datasheets/47/AT49F040T.pdf p.2";
        e.cite_program = "Memory_Datasheets/47/AT49F040T.pdf p.2";
        e.cite_id = "Memory_Datasheets/47/AT49F040T.pdf p.5";
        e.cite_lockout = "Memory_Datasheets/47/AT49F040T.pdf p.10";
        e.sector_starts = kNorSectorsAt49f040T;
        e.device_id = 0x12;            /* p.5 note 4 */
        e.program_us = 50;             /* p.8: tBP max */
        e.program_max_us = 50;
        e.chip_erase_us = 10000000ULL;    /* p.8: tEC max 10 s */
        e.lock_address = 0x00002;      /* p.3 */
        e.boot_start = 0x7C000;        /* p.4 note 1 */
        nor_truth_software_id(e, {"Product Identification Software (Manufacturer Code)",
                                  "Product Identification Software (Device Code)"});
        return e;
    }();
    return s;
}

/* SST39SF010A, SST39SF020A (SST39SF0x0A.pdf): the 1 Mbit and 2 Mbit parts of
 * the same document. 4 KB sectors (p.1), device codes B5H, B6H (p.6 Table
 * 3-1), pin 1 NC, pin 30 NC on the SST39SF010A (p.3 Figure 2-1). */
inline const NorSpec& sst39sf010a() {
    static NorSpec s = [] {
        NorSpec e = sst39sf040();
        e.part = "SST39SF010A";
        e.pinout = PINOUT_SST39SF010A();
        e.size = 0x20000;
        e.sector_count = 32;
        e.device_id = 0xB5;
        return e;
    }();
    return s;
}

inline const NorSpec& sst39sf020a() {
    static NorSpec s = [] {
        NorSpec e = sst39sf040();
        e.part = "SST39SF020A";
        e.pinout = PINOUT_SST39SF020A();
        e.size = 0x40000;
        e.sector_count = 64;
        e.device_id = 0xB6;
        return e;
    }();
    return s;
}

}  // namespace ds
