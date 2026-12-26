/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The 12 V Intel flash parts of the datasheet tests (protocol 0x10), for the
 * models of intel28f.h. Each spec cites its datasheet page.
 *
 * FEATURE MATRIX. A row is a function of the part, its pages, the rule keys of
 * the model, the self-tests (test_ds_models/intel28f.cpp) and the firmware
 * tests (test_ds_flash_intel). "-" in the last column: not used by the
 * firmware.
 *
 * 28F001BX-T and 28F001BX-B (28F001BX.pdf)
 *   Function                   Pages            Keys                Self-tests                              Firmware tests
 *   Read array, power-up       p.12-13          -                   wsm_read_array                          test_28f001bx_write
 *   Program (40H + PD)         p.14, p.17, p.31 vpp_level           wsm_program                             test_28f001bx_write
 *   Status latch at OE#/CE#    p.15             -                   wsm_status_latch_needs_a_new_read_cycle test_28f001bx_write
 *   70H at any time            p.15, p.17       command_while_busy  wsm_read_status_during_a_program        -
 *   Block erase (20H + D0H)    p.11, p.15, p.32 command_sequence    wsm_block_erase                         test_28f001bx_erase
 *   Erase suspend and resume   p.15-16, p.21    command_in_suspend  wsm_erase_suspend_and_resume            -
 *   Clear status (50H)         p.15             -                   wsm_clear_status                        test_28f001bx_program_error_fails_the_write
 *   SR.3: VPP low              p.15-17, p.22    -                   wsm_vpp_low_sets_sr3                    test_28f001bx_vpp_low_status_fails_the_write
 *   VPP drop aborts            p.17             -                   wsm_vpp_drop_aborts_the_program         -
 *   SR.4: program error        p.16-17          -                   wsm_zero_to_one_is_not_an_error         test_28f001bx_program_error_fails_the_write
 *   Boot block lock            p.4, p.18        -                   wsm_boot_block_is_locked                test_28f001bx_boot_block_write
 *   Boot block, OE# at VHH     p.12 note 8, p.18 vh_level boot_block_rail wsm_boot_block_with_oe_at_vhh           test_28f001bx_boot_block_write
 *   Identifier command (90H)   p.13-14          -                   wsm_identifier_command                  test_28f001bx_check_chip_id
 *   Identifier, A9 at VID      p.12-13, p.25    vh_level            wsm_identifier_with_a9_at_vid           -
 *                                               hw_id_address
 *   Deep power-down (RP# low)  p.7, p.13        -                   wsm_deep_power_down                     -
 *   Reserved codes             p.14 note 5      reserved_command    -                                       -
 *   -B memory map, 95H         p.11 Figure 7    -                   wsm_bottom_boot_map                     -
 *   Truth table (Table 2)      p.12             -                   28f001bx_t_truth_table                  -
 *                                                                   28f001bx_b_truth_table
 *   DIP pinout, RP# on pin 30  p.8 Figure 2     -                   wsm_pinouts_agree_with_the_specs        -
 *
 * 28F010 (28F010.pdf)
 *   Function                   Pages            Keys                Self-tests                              Firmware tests
 *   Read, VPP low              p.6-8            -                   qp_read_only_with_vpp_low               test_28f010_check_chip_id
 *   Quick Pulse Programming    p.9-11, p.23     operation_end       qp_quick_pulse_programming              test_28f010_write_with_quick_pulse_programming
 *                                               t_whwh1 t_whgl
 *                                               read_during_operation
 *   Quick Erase                p.9-10, p.12     erase_not_zeroed    qp_quick_erase                          test_28f010_erase_with_quick_erase
 *                                               erase_setup t_whwh2
 *   Reset (FFH, FFH)           p.8, p.10        -                   qp_reset_aborts_the_setup               -
 *   Identifier command (90H)   p.8-9            -                   qp_identifier_command                   test_28f010_check_chip_id
 *   Identifier, A9 at VID      p.7-8, p.15      vh_level            qp_identifier_with_a9_at_vid            -
 *                                               hw_id_address
 *   Reserved codes             p.8 Table 3      reserved_command    -                                       -
 *   Truth table (Table 2)      p.7              -                   28f010_truth_table                      -
 *                                                                   qp_read_needs_we_high
 *   DIP pinout                 p.3 Figure 2     -                   qp_pinouts_agree_with_the_specs         -
 *
 * The 28F010 kind in Memory_Datasheets/ folders 35, 37 and 48 (28F020,
 * 28F256A, 28F512, Am28F010/020/256/512, IS28F010, TMS28F010A, MBM28F010,
 * M28F101, M28F201, HN28F101, M5M28F101A, CAT28F010/020/512, IS28F020,
 * TMS28F010B, TMS28F020, M28F256 and M28F512 of ST, M28F256 of Intel). The
 * pages are in the spec of each part.
 * Each part also has the 28F010 rows above, in test_qp_<part>_algorithms.
 *   Function                   Keys                Self-tests                              Firmware tests
 *   Program pulse limit        program_pulses      qp_25_program_pulses                    test_<part>_write
 *   Erase pulse limit          erase_pulses        qp_1000_erase_pulses                    test_<part>_erase
 *                                                  qp_mbm28f010_3000_erase_pulses
 *                                                  qp_m28f256_erase_has_no_pulse_limit
 *                                                  qp_m28f256_intel_80_erase_pulses
 *                                                  qp_m28f256_intel_rule_erase_pulses
 *   M28F256 (Intel) 80H only   reserved_command    qp_m28f256_intel_rule_90h_is_reserved   test_m28f256_intel_check_chip_id
 *   tVPEL (IS28F020, TMS28F010B, tVPEL             qp_tms28f010b_ce_low_right_after_vpp    -
 *     TMS28F020)
 *   Identifier VPP (A9 at VID) id_vpp              qp_am28f010_identifier_with_a9_at_vid   -
 *   80H identifier (AMD, M28F201, M5M) -           qp_am28f010_identifier_with_80h         -
 *                                                  qp_m28f201_identifier_with_80h
 *   One FFH reset (AMD)        -                   qp_am28f010_reset                       -
 *   VPP switch (TMS28F010A /E, vpp_switch          qp_rule_vpp_switch                      test_hn28f101_write
 *     HN28F101 CE, OE, WE)                         qp_hn28f101_rule_vpp_switch_down        test_hn28f101_erase
 *   HN28F101 erase pulse max   t_whwh2_max         qp_rule_t_whwh2_max                     test_hn28f101_erase
 *   HN28F101 auto erase (30H 30H) erase_setup      qp_hn28f101_auto_erase                  -
 *                              write_while_busy    qp_rule_auto_erase_setup
 *   M5M28F101A internal timer  write_while_busy    qp_rule_write_while_busy                test_m5m28f101a_write
 *   M5M28F101A auto program    write_while_busy    qp_m5m28f101a_auto_program              -
 *     (10H, 50H)                                   qp_rule_write_while_busy_auto
 *   M5M28F101A auto erase      erase_setup         qp_m5m28f101a_auto_erase                -
 *   M5M28F101A erase lockout   -                   qp_m5m28f101a_over_erase_protection     -
 *   M5M28F101A codes D0H, D9H  -                   qp_m5m28f101a_identifiers               test_m5m28f101a_check_chip_id
 *   Truth table of each part   -                   <part>_truth_table                      -
 *   AMD Read at VPPL, WE# X    -                   qp_am28f010_read_with_we_low_at_vppl    -
 *   MBM28F010 identifier,      -                   qp_mbm28f010_identifier_with_a1_high    -
 *     A1-A16 X (p.6)
 *
 * MX26C2000B (Memory_Datasheets/25/MX26C2000B.pdf, QuickPulse28F): an MTP
 * EPROM with the 28F010 command set at VPPH. Its database row MX26C2000 uses
 * the 27C protocol 0x08. The 28F010 rows above, with these values and rows:
 *   Function                   Pages            Keys                Self-tests                              Firmware tests
 *   Program (40H, PD, C0H)     p.3, p.7, p.13   program_pulses      qp_mx26c2000b_algorithms                test_mx26c2000_write
 *   Erase, no 00H program      p.3, p.6, p.8    erase_pulses        qp_mx26c2000b_algorithms                test_mx26c2000_erase
 *                                                                   qp_mx26c2000b_31_erase_pulses
 *   Erase verify from the      p.8              -                   qp_mx26c2000b_erase_verify_resumes      -
 *     failed byte
 *   Commands only at VPPH      p.4, p.5         vpp_level           qp_mx26c2000b_write_with_vpp_at_vpe     test_mx26c2000_write
 *   tVPEL, tVCS                p.11, p.12       tVPEL tVCS          qp_mx26c2000b_ce_low_right_after_vpp    -
 *                                                                   qp_mx26c2000b_ce_low_right_after_vcc
 *   Identifier, A9 at VID      p.4, p.5, p.11   vh_level id_vpp     qp_mx26c2000b_identifier_with_vpp_high  test_mx26c2000_check_chip_id
 *   Identifier command (90H)   p.3              -                   qp_mx26c2000b_algorithms                -
 *   Truth table (Table 1)      p.5              -                   mx26c2000b_truth_table                  -
 *   Not modelled: tVPPR and tVPPF (VPP rise and fall 500 ns), and the ns
 *   write times (tWP, tAS, tDS): the clock counts microseconds. VCC1 6.0-6.5 V
 *   (p.10) has no use in the text, and the waveforms (p.15, p.16) give 5 V:
 *   the model allows both. Conflicts (the model takes the less strict side):
 *   Table 2 (p.13) has no identifier command, p.3 accesses the device ID
 *   through the command register: 90H gives the codes. p.3 "no integrated
 *   stop timer" vs p.12 note 2 "terminate the pulse widths internally":
 *   tWHWH2 has a minimum only. The p.16 erase waveform shows C0H after 20H
 *   20H, Table 2 and p.6 A0H: the model takes A0H. The p.15 and p.16 waveform
 *   titles are swapped.
 *
 * CAT28F001P-T and -B (Memory_Datasheets/37/CAT28F001P.pdf): the 28F001BX
 * rows above, with manufacturer 31H, and:
 *   Function                   Pages            Keys                Self-tests                              Firmware tests
 *   10H program setup          p.7              -                   wsm_cat28f001p_program_with_10h         test_cat28f001p_t_write
 *   Codes not in the table     p.7              -                   wsm_cat28f001p_code_not_in_the_table    -
 *   Block erase                p.9              command_sequence    wsm_block_erase                         test_cat28f001p_t_erase
 *   Boot block, OE# at VHH     p.10             vh_level boot_block_rail wsm_boot_block_with_oe_at_vhh           test_cat28f001p_b_boot_block_write
 *   Identifier command (90H)   p.7-8            -                   wsm_identifier_command                  test_cat28f001p_t_check_chip_id
 *   Truth table (Function      p.7              -                   cat28f001p_t_truth_table                -
 *     Table)                                                        cat28f001p_b_truth_table
 *
 * Am28F010A and Am28F020A (Memory_Datasheets/34, Auto28F in auto28f.h; the
 * pages are in amd28fa()). Self-tests in auto28f.cpp, test_auto_*.
 *   Function                   Pages            Keys                Self-tests                              Firmware tests
 *   Read only, VPP low         p.11             -                   auto_amd_read_only_with_vpp_low         -
 *   Embedded program (10H/50H) p.13-16          -                   auto_amd_embedded_program               test_am28f010a_write
 *   Embedded erase (30H 30H)   p.12, p.14       -                   auto_amd_embedded_erase                 test_am28f010a_erase
 *   Reset after 10H, abort     p.17             -                   auto_amd_reset_after_program_setup      -
 *                                                                   auto_amd_reset_aborts_the_erase
 *   Auto select (80H, 90H)     p.11, p.18       -                   auto_amd_auto_select_command            test_am28f010a_check_chip_id
 *   Identifier, A9 at VID      p.9-10           vh_level id_vpp     auto_amd_identifier_with_a9_at_vid      -
 *                                               hw_id_address
 *   DQ5 time limit             p.17, p.31       -                   auto_amd_dq5_reports_a_failure          -
 *   Codes not in Table 3       p.11             -                   auto_amd_codes_not_in_the_table         test_am28f010a_write
 *   Am28F020A                  (its own file)   -                   auto_am28f020a_algorithms               test_am28f020a_*
 *   Truth table, Read at VPPL  p.9 Table 1      -                   am28f010a_truth_table                   -
 *     with WE# X                                                    am28f020a_truth_table
 *                                                                   auto_amd_read_with_we_low_at_vppl
 *
 * MX28F1000P, MX28F2000P, MX28F2000T (Memory_Datasheets/37, Auto28F; the
 * pages are in mx28f()).
 *   Function                   Pages            Keys                Self-tests                              Firmware tests
 *   Auto program (40H)         p.9-10, p.16-17  -                   auto_mx_auto_program                    test_mx28f1000p_write
 *   Auto chip erase (30H 30H)  p.8, p.19        -                   auto_mx_auto_chip_erase                 -
 *   Auto block erase (20H D0H) p.2, p.9, p.14,  t_bal               auto_mx_auto_block_erase                test_mx28f1000p_erase
 *                              p.20-21                              auto_mx_block_load_window_ends
 *                                                                   auto_mx28f2000p_blocks
 *                                                                   auto_mx28f2000t_blocks
 *   Block erase (60H 60H)      p.23-25          compat_erase_wait   auto_mx_compat_block_erase              -
 *                                               erase_not_zeroed
 *                                               erase_pulses
 *   Chip erase (20H 20H), A0H  p.6, p.14, p.22  t_cesv              auto_mx_compat_chip_erase               -
 *   Reset (FFH, FFH)           p.10             -                   auto_mx_reset_aborts_the_setup          -
 *   Identifier command (90H)   p.7-8            -                   auto_mx_identifier_command              test_mx28f1000p_check_chip_id
 *   Identifier, A9 at VID      p.7              vh_level id_vpp     auto_mx_identifier_with_a9_at_vid       -
 *   VPP switch, /CE and /OE    p.13-14          vpp_switch          -                                       -
 *   Truth table (Table 2)      p.7              -                   mx28f1000p_truth_table (and 2000p,      -
 *                                                                   2000t), auto_mx_read_needs_we_high
 *
 * SST28SF040A (Memory_Datasheets/36/SST28SF040A.pdf, Sst28SF in sst28sf.h).
 *   Function                   Pages            Keys                Self-tests                              Firmware tests
 *   SDP after power-up, the    p.2-3, p.15      sdp_locked          sst_sdp_sequences                       test_sst28sf040a_write
 *   seven reads (A12-A0)                                            sst_sdp_decodes_a12_to_a0
 *   Byte program (10H)         p.2-3, p.11      write_while_busy    sst_byte_program                        test_sst28sf040a_write
 *   Sector erase (20H D0H)     p.2, p.6         -                   sst_sector_erase                        test_sst28sf040a_erase
 *   Chip erase (30H 30H)       p.2, p.11        -                   sst_chip_erase                          test_sst28sf040a_erase
 *   Reset (FFH)                p.2, p.11        t_rst               sst_reset_aborts_the_setup              test_sst28sf040a_check_chip_id
 *                                                                   sst_reset_ends_the_erase
 *   Read-ID (90H)              p.3-4, p.6       -                   sst_read_id_command                     test_sst28sf040a_check_chip_id
 *   Identifier, A9 at VH       p.6, p.8         vh_level            sst_identifier_with_a9_at_vh            -
 *                                               hw_id_address
 *   Truth table (Table 3)      p.6              -                   sst28sf040a_truth_table                 -
 *
 * Each key has a negative self-test (intel28f.cpp, wsm_rule_* and qp_rule_*;
 * auto28f.cpp, auto_rule_* and sst_rule_*).
 *
 * Not in the datasheet, so not a rule:
 *   28F001BX: the suspend latency (the model uses 20 us), B0H or D0H with no
 *   erase (ignored), a read of the suspended block (the stored bytes), the
 *   value of SR.2-SR.0 (0), and the effect of a command other than 70H and
 *   B0H during an erase (the rule command_while_busy).
 *   28F010: what a VPP fall does to a running operation (the model ends it),
 *   and the identifier with A9 at VID while VPP is high (Table 2 lists it
 *   only for VPPL; the model gives the codes).
 *   Folders 35 and 37: see the comment of each spec. The gaps are the
 *   HN28F101 A9 rating, the CAT28F001P block map, reserved codes and
 *   commands in erase suspend, and the typical auto times of the HN28F101
 *   and M5M28F101A.
 *
 * Not modelled:
 *   28F001BX RP# at VHH (the shield cannot put a high voltage on pin 30) and
 *   the ns timings of the write cycle (the clock checks microseconds).
 *   The VPP rise and fall times of the 28F010 kind. CAT28F001P RP# (pin 30
 *   is held high, as on the 28F001BX).
 */

#pragma once

#include <deque>
#include <string>

#include "auto28f.h"
#include "intel28f.h"
#include "sst28sf.h"

namespace ds {

/* ------------------------------------------------------------------------
 * The truth tables (truth_table.h, TruthRow: CE, OE, WE, CS2, VPP, A9, A0,
 * AUX). Each row is the bus operations table of the datasheet, in its
 * order. VPPL is a logic level: every datasheet of a table below gives it
 * as 0 V to 6.5 V or as at most VCC + 2 V, so VPPL is X (VIL and VIH),
 * except where a part comment says other. "A0" and "A9" in a Read or Write
 * row (any address) are X. A part with no CS2 or RP# pin has X there.
 * ------------------------------------------------------------------------ */

/* The Intel table of the 28F010 kind: VPP, A0, A9, CE#, OE#, WE#. Five
 * read-only rows at VPPL, four read/write rows at VPPH. */
inline TruthTable qp_intel_truth(const char* cite, const char* id_mfr, const char* id_dev, const char* write,
                                 T vppl) {
    return {cite,
            {
                {"Read", T::L, T::L, T::H, T::X, vppl, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                {"Output Disable", T::L, T::H, T::H, T::X, vppl, T::X, T::X, T::X, Mode::OUTPUT_DISABLE, Pulse::NONE},
                {"Standby", T::H, T::X, T::X, T::X, vppl, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                {id_mfr, T::L, T::L, T::H, T::X, vppl, T::VPE, T::L, T::X, Mode::ID, Pulse::NONE},
                {id_dev, T::L, T::L, T::H, T::X, vppl, T::VPE, T::H, T::X, Mode::ID, Pulse::NONE},
                {"Read", T::L, T::L, T::H, T::X, T::VPP, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                {"Output Disable", T::L, T::H, T::H, T::X, T::VPP, T::X, T::X, T::X, Mode::OUTPUT_DISABLE, Pulse::NONE},
                {"Standby", T::H, T::X, T::X, T::X, T::VPP, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                /* A command write (Table 3). */
                {write, T::L, T::H, T::L, T::X, T::VPP, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
            }};
}

/* The AMD Table 1 (Device Bus Operations): CE#, OE#, WE#, VPP, A0, A9. The
 * Read row at VPPL has WE# X. Note 7: in auto select all addresses except
 * A9 and A0 at VIL. */
inline TruthTable amd_truth(const char* cite, const char* id_mfr, const char* id_dev) {
    return {cite,
            {
                {"Read", T::L, T::L, T::X, T::X, T::X, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                {"Standby", T::H, T::X, T::X, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                {"Output Disable", T::L, T::H, T::H, T::X, T::X, T::X, T::X, T::X, Mode::OUTPUT_DISABLE, Pulse::NONE},
                {id_mfr, T::L, T::L, T::H, T::X, T::X, T::VPE, T::L, T::X, Mode::ID, Pulse::NONE},
                {id_dev, T::L, T::L, T::H, T::X, T::X, T::VPE, T::H, T::X, Mode::ID, Pulse::NONE},
                {"Read", T::L, T::L, T::H, T::X, T::VPP, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                {"Standby", T::H, T::X, T::X, T::X, T::VPP, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                {"Output Disable", T::L, T::H, T::H, T::X, T::VPP, T::X, T::X, T::X, Mode::OUTPUT_DISABLE, Pulse::NONE},
                /* A command write (Table 3). */
                {"Write", T::L, T::H, T::L, T::X, T::VPP, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
            }};
}

/* The SGS-THOMSON Table 3 (Operations): VPP, E, G, W, A9. The Electronic
 * Signature row has no A0 column: Table 4 selects the code with A0, so A0
 * is X. The Write row has W as a "VIL Pulse". */
inline TruthTable m28f_truth(const char* cite) {
    return {cite,
            {
                {"Read", T::L, T::L, T::H, T::X, T::X, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                {"Output Disable", T::L, T::H, T::H, T::X, T::X, T::X, T::X, T::X, Mode::OUTPUT_DISABLE, Pulse::NONE},
                {"Standby", T::H, T::X, T::X, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                {"Electronic Signature", T::L, T::L, T::H, T::X, T::X, T::VPE, T::X, T::X, Mode::ID, Pulse::NONE},
                {"Read", T::L, T::L, T::H, T::X, T::VPP, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                /* A command write (Table 5). */
                {"Write", T::L, T::H, T::L, T::X, T::VPP, T::X, T::X, T::X, Mode::WRITE, Pulse::WE},
                {"Output Disable", T::L, T::H, T::H, T::X, T::VPP, T::X, T::X, T::X, Mode::OUTPUT_DISABLE, Pulse::NONE},
                {"Standby", T::H, T::X, T::X, T::X, T::VPP, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
            }};
}

/* The Macronix Table 2 (Bus Operations): VPP, A0, A9, CE, OE, WE. No Output
 * Disable row at VPPH. Note 2: the other addresses are don't care. */
inline TruthTable mx28f_truth(const char* cite) {
    return {cite,
            {
                {"Read", T::L, T::L, T::H, T::X, T::X, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                {"Output Disable", T::L, T::H, T::H, T::X, T::X, T::X, T::X, T::X, Mode::OUTPUT_DISABLE, Pulse::NONE},
                {"Standby", T::H, T::X, T::X, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                {"Read Silicon ID (Mfr)", T::L, T::L, T::H, T::X, T::X, T::VPE, T::L, T::X, Mode::ID, Pulse::NONE},
                {"Read Silicon ID (Device)", T::L, T::L, T::H, T::X, T::X, T::VPE, T::H, T::X, Mode::ID, Pulse::NONE},
                {"Read", T::L, T::L, T::H, T::X, T::VPP, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                {"Standby", T::H, T::X, T::X, T::X, T::VPP, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                /* A command write (Table 1). */
                {"Write", T::L, T::H, T::L, T::X, T::VPP, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
            }};
}

/* The table of the 28F001BX kind: RP# (AUX), CE#, OE#, WE#, A9, A0, VPP.
 * The datasheet gives VPP X as "VPPL or VPPH" (28F001BX p.12 note 2,
 * CAT28F001P p.7 note 1). X runs VIL and VIH only, so each row with VPP X
 * comes again with VPP at VPPH. The Mode list has no deep power-down: it is
 * STANDBY (High Z, no write). The names and the order are the 28F001BX
 * ones, or the CAT28F001P ones with cat. */
inline TruthTable wsm_truth(const char* cite, bool cat) {
    std::vector<TruthRow> rows;
    const T vpps[] = {T::X, T::VPP};
    for (T v : vpps) {
        const TruthRow read = {"Read", T::L, T::L, T::H, T::X, v, T::X, T::X, T::H, Mode::READ, Pulse::NONE};
        const TruthRow od = {"Output Disable", T::L, T::H, T::H, T::X, v, T::X, T::X, T::H, Mode::OUTPUT_DISABLE,
                             Pulse::NONE};
        const TruthRow sb = {"Standby", T::H, T::X, T::X, T::X, v, T::X, T::X, T::H, Mode::STANDBY, Pulse::NONE};
        const TruthRow dpd = {"Deep Power Down", T::X, T::X, T::X, T::X, v, T::X, T::X, T::L, Mode::STANDBY,
                              Pulse::NONE};
        const TruthRow mfr = {cat ? "Signature (MFG)" : "Intelligent Identifier (Mfr)", T::L, T::L, T::H, T::X, v,
                              T::VPE, T::L, T::H, Mode::ID, Pulse::NONE};
        const TruthRow dev = {cat ? "Signature (Device)" : "Intelligent Identifier (Device)", T::L, T::L, T::H, T::X,
                              v, T::VPE, T::H, T::H, Mode::ID, Pulse::NONE};
        /* A command write (Table 3; CAT28F001P p.7 Write Command Table). */
        const TruthRow wr = {cat ? "Write Cycle" : "Write", T::L, T::H, T::L, T::X, v, T::X, T::X, T::H, Mode::WRITE,
                             Pulse::NONE};
        if (cat) {
            rows.insert(rows.end(), {read, od, sb, mfr, dev, wr, dpd});
        } else {
            rows.insert(rows.end(), {read, od, sb, dpd, mfr, dev, wr});
        }
    }
    return {cite, rows};
}

/* ------------------------------------------------------------------------
 * The DIP pinouts (pinout.h), each copied pin by pin from the DIP drawing of
 * the datasheet of the part. The tokens: CE#, /CE, /E -> CE; OE#, /OE, /G
 * -> OE; WE#, /WE, /W -> WE; RP# -> RP; I/On, Qn, Dn -> DQn; VSS -> GND.
 * M28F201.pdf (PLCC32 and TSOP32 only) and M5M28F101AFP.pdf (SOP, PLCC and
 * TSOP only) have no DIP drawing: their specs have no pinout.
 * ------------------------------------------------------------------------ */

inline const Wsm28FSpec& p28f001bx_t() {
    static Wsm28FSpec s = [] {
        Wsm28FSpec e{};
        e.part = "28F001BX-T";
        e.size = 0x20000;
        e.top_boot = true;             /* p.11 Figure 6 */
        e.device_id = 0x94;            /* p.12 note 5 */
        e.program_us = 15;             /* p.31 tWHQV1 */
        /* p.32 10.7 typical: boot and parameter 2.1 s, main 3.8 s. The
         * maximum (14.9 s, 14.6 s, 20.9 s) is tested apart. */
        e.boot_erase_us = 2100000ULL;
        e.parameter_erase_us = 2100000ULL;
        e.main_erase_us = 3800000ULL;
        e.suspend_us = 20;             /* not in the datasheet */
        e.rp_line = 20;                /* p.8 Figure 2: RP# on pin 30, socket pin 30, line 20 */
        e.manufacturer_id = 0x89;      /* p.12 Table 2 */
        e.program_10h = false;         /* p.14 Table 3: 40H only */
        e.cite_sequence = "28F001BX.pdf p.17";
        e.cite_reserved = "28F001BX.pdf p.14 Table 3 note 5";
        e.cite_busy = "28F001BX.pdf p.14-17";
        e.cite_suspend = "28F001BX.pdf p.16";
        e.cite_vpp = "28F001BX.pdf p.17, p.26";
        e.cite_boot = "28F001BX.pdf p.18, p.26";
        e.cite_dc = "28F001BX.pdf p.25";
        e.cite_id = "28F001BX.pdf p.12 Table 2 note 4, p.13";
        /* p.12 Table 2. Note 4: A1-A8 and A10-A16 at VIL for the identifier. */
        e.truth = wsm_truth("28F001BX.pdf p.12 Table 2 28F001BX Bus Operations", false);
        e.pinout = PINOUT_P28F001BX_T();
        return e;
    }();
    return s;
}

inline const Wsm28FSpec& p28f001bx_b() {
    static Wsm28FSpec s = [] {
        Wsm28FSpec e = p28f001bx_t();
        e.part = "28F001BX-B";
        e.top_boot = false;            /* p.11 Figure 7 */
        e.device_id = 0x95;            /* p.12 note 5 */
        return e;
    }();
    return s;
}

inline const QuickPulse28FSpec& p28f010() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e{};
        e.part = "28F010";
        e.size = 0x20000;
        e.manufacturer_id = 0x89;      /* p.7 */
        e.device_id = 0xB4;
        e.t_whwh1_us = 10;             /* p.23 */
        e.t_whwh2_us = 9500;           /* p.23 */
        e.t_whgl_us = 6;               /* p.23 */
        e.max_program_pulses = 25;     /* p.11 Figure 5: PLSCNT = 25 */
        e.max_erase_pulses = 1000;     /* p.12 Figure 6: PLSCNT = 1000 */
        e.cite_cmd = "28F010.pdf p.8 Table 3";
        e.cite_ops = "28F010.pdf p.9-10";
        e.cite_program = "28F010.pdf p.11 Figure 5";
        e.cite_erase = "28F010.pdf p.10, p.12 Figure 6";
        e.cite_dc = "28F010.pdf p.15";
        e.cite_ac = "28F010.pdf p.23";
        e.cite_id = "28F010.pdf p.7 Table 2 note 2, p.8";
        e.cite_vpp_level = "28F010.pdf p.7 Table 2"; /* Write: VPP at VPPH */
        /* p.7 Table 2; p.15 VPPL 0.00-6.5 V. Note 2: all other addresses low. */
        e.truth = qp_intel_truth("28F010.pdf p.7 Table 2 28F010 Bus Operations", "Intelligent Identifier (Mfr)",
                                 "Intelligent Identifier (Device)", "Write", T::X);
        e.pinout = PINOUT_P28F010();
        return e;
    }();
    return s;
}

/* ------------------------------------------------------------------------
 * The parts in Memory_Datasheets/ folders 35 and 37 (the 28F010 kind and the
 * CAT28F001P). A page is a page of the file of the part.
 * ------------------------------------------------------------------------ */

/* The values that most 28F010-kind parts share: tWHWH1 10 us, tWHWH2 9.5 ms,
 * tWHGL 6 us, 25 program pulses per byte and 1000 erase pulses. Each spec
 * cites the pages of its own datasheet for them. */
inline QuickPulse28FSpec qp_base(const char* part, uint32_t size, uint8_t manufacturer_id, uint8_t device_id) {
    QuickPulse28FSpec e{};
    e.part = part;
    e.size = size;
    e.manufacturer_id = manufacturer_id;
    e.device_id = device_id;
    e.t_whwh1_us = 10;
    e.t_whwh2_us = 9500;
    e.t_whgl_us = 6;
    e.max_program_pulses = 25;
    e.max_erase_pulses = 1000;
    e.cite_ops = ""; /* used only with timer_ends_operation */
    e.cite_auto = "";
    e.cite_vpp_switch = "";
    e.cite_id_vpp = "";
    return e;
}

/* Memory_Datasheets/35/28F020.pdf (Intel 290245-008, December 1996). */
inline const QuickPulse28FSpec& p28f020() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = qp_base("28F020", 0x40000, 0x89, 0xBD); /* p.1; p.6 Table 2, p.7 */
        e.cite_cmd = "Memory_Datasheets/35/28F020.pdf p.7 Table 3";
        e.cite_program = "Memory_Datasheets/35/28F020.pdf p.10 Figure 4";
        e.cite_erase = "Memory_Datasheets/35/28F020.pdf p.9, p.11 Figure 5";
        e.cite_dc = "Memory_Datasheets/35/28F020.pdf p.14";
        e.cite_ac = "Memory_Datasheets/35/28F020.pdf p.21";
        e.cite_id = "Memory_Datasheets/35/28F020.pdf p.6 Table 2, p.7";
        e.cite_vpp_level = "Memory_Datasheets/35/28F020.pdf p.6 Table 2"; /* Write: VPP at VPPH */
        /* p.6 Table 2 (a scanned page); p.14 VPPL 0.00-6.5 V. */
        e.truth = qp_intel_truth("Memory_Datasheets/35/28F020.pdf p.6 Table 2 28F020 Bus Operations",
                                 "Intelligent Identifier (Mfr)", "Intelligent Identifier (Device)", "Write", T::X);
        e.pinout = PINOUT_P28F020();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/35/28F256A.pdf (Intel). Pins 2, 3 and 30 are NC (p.3). */
inline const QuickPulse28FSpec& p28f256a() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = qp_base("28F256A", 0x8000, 0x89, 0xB9); /* p.6 Table 2, p.7 */
        e.cite_cmd = "Memory_Datasheets/35/28F256A.pdf p.7 Table 3";
        e.cite_program = "Memory_Datasheets/35/28F256A.pdf p.10 Figure 4";
        e.cite_erase = "Memory_Datasheets/35/28F256A.pdf p.11 Figure 5"; /* p.25: the maximum is 1000, not 3000 */
        e.cite_dc = "Memory_Datasheets/35/28F256A.pdf p.14";
        e.cite_ac = "Memory_Datasheets/35/28F256A.pdf p.18";
        e.cite_id = "Memory_Datasheets/35/28F256A.pdf p.6 Table 2, p.7";
        e.cite_vpp_level = "Memory_Datasheets/35/28F256A.pdf p.6 Table 2"; /* Write: VPP at VPPH */
        /* p.6 Table 2 (a scanned page); p.14 VPPL 0.00-6.5 V. */
        e.truth = qp_intel_truth("Memory_Datasheets/35/28F256A.pdf p.6 Table 2 28F256A Bus Operations",
                                 "Intelligent ID Manufacturer", "Intelligent ID Device", "Write", T::X);
        e.pinout = PINOUT_P28F256A();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/35/28F512.pdf (Intel). Pins 2 and 30 are NC (p.3). */
inline const QuickPulse28FSpec& p28f512() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = qp_base("28F512", 0x10000, 0x89, 0xB8); /* p.6 Table 2, p.7 */
        e.cite_cmd = "Memory_Datasheets/35/28F512.pdf p.7 Table 3";
        e.cite_program = "Memory_Datasheets/35/28F512.pdf p.10 Figure 4";
        e.cite_erase = "Memory_Datasheets/35/28F512.pdf p.11 Figure 5";
        e.cite_dc = "Memory_Datasheets/35/28F512.pdf p.14";
        e.cite_ac = "Memory_Datasheets/35/28F512.pdf p.21";
        e.cite_id = "Memory_Datasheets/35/28F512.pdf p.6 Table 2, p.7";
        e.cite_vpp_level = "Memory_Datasheets/35/28F512.pdf p.6 Table 2"; /* Write: VPP at VPPH */
        /* p.6 Table 2 (a scanned page); p.14 VPPL 0.00-6.5 V. */
        e.truth = qp_intel_truth("Memory_Datasheets/35/28F512.pdf p.6 Table 2 28F512 Bus Operations",
                                 "Intelligent Identifier (Mfr)", "Intelligent Identifier (Device)", "Write", T::X);
        e.pinout = PINOUT_P28F512();
        return e;
    }();
    return s;
}

/* The AMD Am28F010 family (Flashrite, Flasherase): the 28F010 commands, and
 * also 80H for the identifier, one FFH to reset except after 40H (p.19),
 * and VPP at most VCC + 2.0 V for the identifier with A9 at VID (p.9). A9
 * and VPP are rated 14.0 V (p.21). */
inline QuickPulse28FSpec amd28f(const char* part, uint32_t size, uint8_t device_id) {
    QuickPulse28FSpec e = qp_base(part, size, 0x01, device_id);
    e.alt_id_command = 0x80;
    e.ff_resets = true;
    e.id_vpp = ID_VPP_LOGIC;
    e.read_we_x_at_vppl = true; /* p.8 Table 1: Read at VPPL, WE# X */
    return e;
}

/* Memory_Datasheets/35/AM28F010.pdf (AMD 11559, Rev H+1). Pin 30 is NC. */
inline const QuickPulse28FSpec& am28f010() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = amd28f("AM28F010", 0x20000, 0xA7); /* p.9 Table 2 */
        e.cite_cmd = "Memory_Datasheets/35/AM28F010.pdf p.10 Table 3, p.19";
        e.cite_program = "Memory_Datasheets/35/AM28F010.pdf p.16 Figure 3";
        e.cite_erase = "Memory_Datasheets/35/AM28F010.pdf p.11, p.13 Figure 1";
        e.cite_dc = "Memory_Datasheets/35/AM28F010.pdf p.23";
        e.cite_ac = "Memory_Datasheets/35/AM28F010.pdf p.27";
        e.cite_id = "Memory_Datasheets/35/AM28F010.pdf p.9 Table 2";
        e.cite_id_vpp = "Memory_Datasheets/35/AM28F010.pdf p.9";
        e.cite_vpp_level = "Memory_Datasheets/35/AM28F010.pdf p.8 Table 1"; /* Write: VPP at VPPH */
        /* p.8 Table 1; Legend: VPPL is at most VCC + 2 V. */
        e.truth = amd_truth("Memory_Datasheets/35/AM28F010.pdf p.8 Table 1 Am28F010 Device Bus Operations",
                            "Auto-Select Manufacturer Code", "Auto-Select Device Code");
        e.pinout = PINOUT_AM28F010();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/35/AM28F020.pdf (AMD 14727, Rev F+2). The erase
 * flowchart is on p.12. */
inline const QuickPulse28FSpec& am28f020() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = amd28f("AM28F020", 0x40000, 0x2A); /* p.9 Table 2 */
        e.cite_cmd = "Memory_Datasheets/35/AM28F020.pdf p.10 Table 3, p.19";
        e.cite_program = "Memory_Datasheets/35/AM28F020.pdf p.16 Figure 3";
        e.cite_erase = "Memory_Datasheets/35/AM28F020.pdf p.11, p.12 Figure 1";
        e.cite_dc = "Memory_Datasheets/35/AM28F020.pdf p.23";
        e.cite_ac = "Memory_Datasheets/35/AM28F020.pdf p.27";
        e.cite_id = "Memory_Datasheets/35/AM28F020.pdf p.9 Table 2";
        e.cite_id_vpp = "Memory_Datasheets/35/AM28F020.pdf p.9";
        e.cite_vpp_level = "Memory_Datasheets/35/AM28F020.pdf p.8 Table 1"; /* Write: VPP at VPPH */
        /* p.8 Table 1; Legend: VPPL is at most VCC + 2 V. */
        e.truth = amd_truth("Memory_Datasheets/35/AM28F020.pdf p.8 Table 1 Am28F020 Device Bus Operations",
                            "Auto-Select Manufacturer Code", "Auto-Select Device Code");
        e.pinout = PINOUT_AM28F020();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/35/AM28F256.pdf (AMD 11560, Rev G+2). Pins 2, 3 and 30
 * are NC. */
inline const QuickPulse28FSpec& am28f256() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = amd28f("AM28F256", 0x8000, 0xA1); /* p.9 Table 2 */
        e.cite_cmd = "Memory_Datasheets/35/AM28F256.pdf p.10 Table 3, p.19";
        e.cite_program = "Memory_Datasheets/35/AM28F256.pdf p.16 Figure 3";
        e.cite_erase = "Memory_Datasheets/35/AM28F256.pdf p.11, p.12 Figure 1";
        e.cite_dc = "Memory_Datasheets/35/AM28F256.pdf p.23";
        e.cite_ac = "Memory_Datasheets/35/AM28F256.pdf p.27";
        e.cite_id = "Memory_Datasheets/35/AM28F256.pdf p.9 Table 2";
        e.cite_id_vpp = "Memory_Datasheets/35/AM28F256.pdf p.9";
        e.cite_vpp_level = "Memory_Datasheets/35/AM28F256.pdf p.8 Table 1"; /* Write: VPP at VPPH */
        /* p.8 Table 1; Legend: VPPL is at most VCC + 2 V. */
        e.truth = amd_truth("Memory_Datasheets/35/AM28F256.pdf p.8 Table 1 Am28F256 Device Bus Operations",
                            "Auto-select Manufacturer Code", "Auto-select Device Code");
        e.pinout = PINOUT_AM28F256();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/35/AM28F512.pdf (AMD 11561, Rev G+2). Pins 2 and 30 are
 * NC. */
inline const QuickPulse28FSpec& am28f512() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = amd28f("AM28F512", 0x10000, 0x25); /* p.9 Table 2 */
        e.cite_cmd = "Memory_Datasheets/35/AM28F512.pdf p.10 Table 3, p.19";
        e.cite_program = "Memory_Datasheets/35/AM28F512.pdf p.16 Figure 3";
        e.cite_erase = "Memory_Datasheets/35/AM28F512.pdf p.11, p.12 Figure 1";
        e.cite_dc = "Memory_Datasheets/35/AM28F512.pdf p.23";
        e.cite_ac = "Memory_Datasheets/35/AM28F512.pdf p.27";
        e.cite_id = "Memory_Datasheets/35/AM28F512.pdf p.9 Table 2";
        e.cite_id_vpp = "Memory_Datasheets/35/AM28F512.pdf p.9";
        e.cite_vpp_level = "Memory_Datasheets/35/AM28F512.pdf p.8 Table 1"; /* Write: VPP at VPPH */
        /* p.8 Table 1; Legend: VPPL is at most VCC + 2 V. */
        e.truth = amd_truth("Memory_Datasheets/35/AM28F512.pdf p.8 Table 1 Am28F512 User Bus Operations",
                            "Auto-select Manufacturer Code", "Auto-select Device Code");
        e.pinout = PINOUT_AM28F512();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/37/IS28F010.pdf (ISSI, Rev. F). The p.8 flowchart box
 * "Apply VPPL" before the erase is a misprint: the comment column says VPP
 * ramps to VPPH. Pin 30 is NC. */
inline const QuickPulse28FSpec& is28f010() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = qp_base("IS28F010", 0x20000, 0xD5, 0xB4); /* p.4 Table 2 */
        e.cite_cmd = "Memory_Datasheets/37/IS28F010.pdf p.4 Table 2";
        e.cite_program = "Memory_Datasheets/37/IS28F010.pdf p.7 Figure 1";
        e.cite_erase = "Memory_Datasheets/37/IS28F010.pdf p.8 Figure 2";
        e.cite_dc = "Memory_Datasheets/37/IS28F010.pdf p.10";
        e.cite_ac = "Memory_Datasheets/37/IS28F010.pdf p.13";
        e.cite_id = "Memory_Datasheets/37/IS28F010.pdf p.4";
        e.cite_vpp_level = "Memory_Datasheets/37/IS28F010.pdf p.4 Table 1"; /* Write: VPP at VPPH */
        /* p.4 Table 1 (a scanned page); p.10 VPPL 0.0 V to VCC + 2.0 V. */
        e.truth = qp_intel_truth("Memory_Datasheets/37/IS28F010.pdf p.4 Table 1 IS28F010 Bus Operations",
                                 "ISSI Identifier Mfr", "ISSI Identifier Device", "Write", T::X);
        e.pinout = PINOUT_IS28F010();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/37/TMS28F010A.pdf (TI). The Intel codes 89H and B4H
 * (p.8). /E must be high before VPP ramps (p.16 tEHVP). The datasheet gives
 * a setup time only, so the rule is for the rise. The identifier with A9
 * at VID needs VPP = VPPL, and VPPL is at most VCC + 2 V (p.6). */
inline const QuickPulse28FSpec& tms28f010a() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = qp_base("TMS28F010A", 0x20000, 0x89, 0xB4); /* p.6, p.8 */
        e.vpp_switch_high = VPP_SWITCH_CE;
        e.vpp_switch_rise_only = true;
        e.id_vpp = ID_VPP_LOGIC;
        e.cite_cmd = "Memory_Datasheets/37/TMS28F010A.pdf p.7";
        e.cite_program = "Memory_Datasheets/37/TMS28F010A.pdf p.10 Figure 1";
        e.cite_erase = "Memory_Datasheets/37/TMS28F010A.pdf p.8, p.11 Figure 2";
        e.cite_dc = "Memory_Datasheets/37/TMS28F010A.pdf p.13";
        e.cite_ac = "Memory_Datasheets/37/TMS28F010A.pdf p.16";
        e.cite_id = "Memory_Datasheets/37/TMS28F010A.pdf p.6, p.8";
        e.cite_vpp_switch = "Memory_Datasheets/37/TMS28F010A.pdf p.16";
        e.cite_id_vpp = "Memory_Datasheets/37/TMS28F010A.pdf p.6";
        e.cite_vpp_level = "Memory_Datasheets/37/TMS28F010A.pdf p.6 Table 1"; /* Write: VPP at VPPH */
        /* p.6 Table 1: VPP, E, G, A0, A9, W. VPPL is at most VCC + 2 V. The
         * Algorithm-Selection Mode row has A0 at VIL (89h) and at VIH (B4h);
         * p.6: A1-A8 and A10-A16 at VIL. */
        e.truth = {"Memory_Datasheets/37/TMS28F010A.pdf p.6 Table 1 Operation Modes",
                   {
                       {"Read", T::L, T::L, T::H, T::X, T::X, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                       {"Output Disable", T::L, T::H, T::H, T::X, T::X, T::X, T::X, T::X, Mode::OUTPUT_DISABLE,
                        Pulse::NONE},
                       {"Standby and Write Inhibit", T::H, T::X, T::X, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY,
                        Pulse::NONE},
                       {"Algorithm-Selection Mode", T::L, T::L, T::H, T::X, T::X, T::VPE, T::L, T::X, Mode::ID,
                        Pulse::NONE},
                       {"Algorithm-Selection Mode", T::L, T::L, T::H, T::X, T::X, T::VPE, T::H, T::X, Mode::ID,
                        Pulse::NONE},
                       {"Read", T::L, T::L, T::H, T::X, T::VPP, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                       {"Output Disable", T::L, T::H, T::H, T::X, T::VPP, T::X, T::X, T::X, Mode::OUTPUT_DISABLE,
                        Pulse::NONE},
                       {"Standby and Write Inhibit", T::H, T::X, T::X, T::X, T::VPP, T::X, T::X, T::X, Mode::STANDBY,
                        Pulse::NONE},
                       /* A command write (p.7). */
                       {"Write", T::L, T::H, T::L, T::X, T::VPP, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                   }};
        e.pinout = PINOUT_TMS28F010A();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/37/MBM28F010.pdf (Fujitsu). 3000 erase pulses (p.19
 * X = 3000, p.11). The identifier with A9 at VID needs VPP = VPPL (p.6),
 * and VPPL is 0-6.5 V (p.9). p.8 rates VPP at 14.0 V and p.9 note 2 says
 * 13.5 V with overshoot: the model takes 14.0 V. */
inline const QuickPulse28FSpec& mbm28f010() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = qp_base("MBM28F010", 0x20000, 0x04, 0x8F); /* p.6 */
        e.max_erase_pulses = 3000;
        e.id_vpp = ID_VPP_LOGIC;
        e.id_others_x = true;          /* p.6 3. (1): A1 to A16 X, A9 at 12 V */
        e.cite_cmd = "Memory_Datasheets/37/MBM28F010.pdf p.5";
        e.cite_program = "Memory_Datasheets/37/MBM28F010.pdf p.18";
        e.cite_erase = "Memory_Datasheets/37/MBM28F010.pdf p.19";
        e.cite_dc = "Memory_Datasheets/37/MBM28F010.pdf p.6, p.9";
        e.cite_ac = "Memory_Datasheets/37/MBM28F010.pdf p.10";
        e.cite_id = "Memory_Datasheets/37/MBM28F010.pdf p.6";
        e.cite_id_vpp = "Memory_Datasheets/37/MBM28F010.pdf p.6, p.9";
        e.cite_vpp_level = "Memory_Datasheets/37/MBM28F010.pdf p.5"; /* Write: VPP at VPPH */
        /* p.5 1. Read-Only Mode and 2. Read/Write Mode, p.6 3. Electronic
         * Signature Mode (1) (scanned pages): VCC, VPP, input pins, OE, CE,
         * WE. VPPL is 0-6.5 V (p.9). The Read/Write Output Disable row has
         * WE X: with WE at VIL it is the Write row, which the checker uses
         * for those levels. Not here: 3. (2), the signature by command with
         * VPPH, a read after the 90H command and not a pin row. p.6 (1)
         * gives A1-A16 as X (A9 at VID): the checker holds them low, and
         * qp_mbm28f010_identifier_with_a1_high reads with A1 high. */
        e.truth = {"Memory_Datasheets/37/MBM28F010.pdf p.5 Read-Only Mode, Read/Write Mode, p.6 Electronic "
                   "Signature Mode (1)",
                   {
                       {"Read", T::L, T::L, T::H, T::X, T::X, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                       {"Standby", T::H, T::X, T::X, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                       {"Output Disable", T::L, T::H, T::X, T::X, T::X, T::X, T::X, T::X, Mode::OUTPUT_DISABLE,
                        Pulse::NONE},
                       {"Read", T::L, T::L, T::H, T::X, T::VPP, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                       {"Standby", T::H, T::X, T::X, T::X, T::VPP, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                       {"Output Disable", T::L, T::H, T::X, T::X, T::VPP, T::X, T::X, T::X, Mode::OUTPUT_DISABLE,
                        Pulse::NONE},
                       /* A command write (p.5 Command Definition Table). */
                       {"Write", T::L, T::H, T::L, T::X, T::VPP, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                       {"BYTE0", T::L, T::L, T::H, T::X, T::X, T::VPE, T::L, T::X, Mode::ID, Pulse::NONE},
                       {"BYTE1", T::L, T::L, T::H, T::X, T::X, T::VPE, T::H, T::X, Mode::ID, Pulse::NONE},
                   }};
        e.pinout = PINOUT_MBM28F010();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/37/M28F101.pdf (SGS-THOMSON). The erase limit is 1000
 * for grade 1 and 6000 for grades 3 and 6 (p.17). The grade is not in the
 * chip ID, so the model takes 6000. tWHWH1 is 9.5 us (p.11). The clock
 * counts whole microseconds, so 10 us is the same limit. */
inline const QuickPulse28FSpec& m28f101() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = qp_base("M28F101", 0x20000, 0x20, 0x07); /* p.4 */
        e.max_erase_pulses = 6000;
        e.cite_cmd = "Memory_Datasheets/37/M28F101.pdf p.4";
        e.cite_program = "Memory_Datasheets/37/M28F101.pdf p.17";
        e.cite_erase = "Memory_Datasheets/37/M28F101.pdf p.17";
        e.cite_dc = "Memory_Datasheets/37/M28F101.pdf p.6";
        e.cite_ac = "Memory_Datasheets/37/M28F101.pdf p.11";
        e.cite_id = "Memory_Datasheets/37/M28F101.pdf p.4";
        e.cite_vpp_level = "Memory_Datasheets/37/M28F101.pdf p.4 Table 3"; /* Write: VPP at VPPH */
        /* p.4 Table 3 and Table 4; p.6 VPPL 0-6.5 V. */
        e.truth = m28f_truth("Memory_Datasheets/37/M28F101.pdf p.4 Table 3 Operations, Table 4 Electronic Signature");
        e.pinout = PINOUT_M28F101();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/37/M28F201.pdf (SGS-THOMSON). 80H or 90H for the
 * identifier (p.4). The datasheet has no DIP package. */
inline const QuickPulse28FSpec& m28f201() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = qp_base("M28F201", 0x40000, 0x20, 0xF4); /* p.4 */
        e.alt_id_command = 0x80;
        e.cite_cmd = "Memory_Datasheets/37/M28F201.pdf p.4";
        e.cite_program = "Memory_Datasheets/37/M28F201.pdf p.16";
        e.cite_erase = "Memory_Datasheets/37/M28F201.pdf p.16";
        e.cite_dc = "Memory_Datasheets/37/M28F201.pdf p.6";
        e.cite_ac = "Memory_Datasheets/37/M28F201.pdf p.10";
        e.cite_id = "Memory_Datasheets/37/M28F201.pdf p.4";
        e.cite_vpp_level = "Memory_Datasheets/37/M28F201.pdf p.3 Table 3"; /* Write: VPP at VPPH */
        /* p.3 Table 3 and Table 4; p.6 VPPL 0-6.5 V. The rows are in the
         * M28F101 order. */
        e.truth = m28f_truth("Memory_Datasheets/37/M28F201.pdf p.3 Table 3 Operations, Table 4 Electronic Signature");
        return e;
    }();
    return s;
}

/* Memory_Datasheets/37/HN28F101.pdf (Hitachi, no date). No stop timer: the
 * erase pulse tET is 9-11 ms (p.11). The program pulse tPPW is at least
 * 25 us (p.11), up to 20 per byte (p.14). Up to 3000 erase pulses (p.16).
 * 30H, 30H is an auto erase with status polling (p.6, p.13). The model uses
 * the typical auto erase time, 1 s (p.12). CE, OE and WE must be high
 * while VPP switches (p.12 note 1). The A9 identifier needs VPP = VCC
 * (p.18 notes 1 and 3). The datasheet has no A9 rating apart from "all
 * inputs 7 V" (p.7), and the identifier needs 11.5-12.5 V on A9 (p.5): the
 * model has no A9 rating. */
inline const QuickPulse28FSpec& hn28f101() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = qp_base("HN28F101", 0x20000, 0x07, 0x19); /* p.18 */
        e.t_whwh1_us = 25;
        e.t_whwh2_us = 9000;
        e.t_whwh2_max_us = 11000;
        e.max_program_pulses = 20;
        e.max_erase_pulses = 3000;
        e.auto_erase_us = 1000000ULL;
        e.id_vpp = ID_VPP_HIGH;
        e.vpp_switch_high = VPP_SWITCH_CE | VPP_SWITCH_OE | VPP_SWITCH_WE;
        e.cite_cmd = "Memory_Datasheets/37/HN28F101.pdf p.6";
        e.cite_program = "Memory_Datasheets/37/HN28F101.pdf p.14";
        e.cite_erase = "Memory_Datasheets/37/HN28F101.pdf p.16";
        e.cite_dc = "Memory_Datasheets/37/HN28F101.pdf p.5";
        e.cite_ac = "Memory_Datasheets/37/HN28F101.pdf p.11";
        e.cite_id = "Memory_Datasheets/37/HN28F101.pdf p.18";
        e.cite_auto = "Memory_Datasheets/37/HN28F101.pdf p.6, p.13";
        e.cite_vpp_switch = "Memory_Datasheets/37/HN28F101.pdf p.12";
        e.cite_id_vpp = "Memory_Datasheets/37/HN28F101.pdf p.18";
        e.cite_vpp_level = "Memory_Datasheets/37/HN28F101.pdf p.5"; /* Write: VPP at VPPH */
        /* p.5 Mode Selection: VPP, CE, OE, WE, A9. VCC on VPP is VIH. Note 6
         * on the Read row: VPP = 0 V to VCC, so X. The Identifier row has no
         * A0 column: p.18 selects the code with A0, so A0 is X. p.18 note 2:
         * A1-A8 and A10-A16 at VIL. */
        e.truth = {"Memory_Datasheets/37/HN28F101.pdf p.5 Mode Selection, p.18 Identifier Code",
                   {
                       {"Read", T::L, T::L, T::H, T::X, T::X, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                       {"Output disable", T::L, T::H, T::H, T::X, T::H, T::X, T::X, T::X, Mode::OUTPUT_DISABLE,
                        Pulse::NONE},
                       {"Standby", T::H, T::X, T::X, T::X, T::H, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                       {"Identifier", T::L, T::L, T::H, T::X, T::H, T::VPE, T::X, T::X, Mode::ID, Pulse::NONE},
                       {"Read", T::L, T::L, T::H, T::X, T::VPP, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                       {"Output disable", T::L, T::H, T::H, T::X, T::VPP, T::X, T::X, T::X, Mode::OUTPUT_DISABLE,
                        Pulse::NONE},
                       {"Standby", T::H, T::X, T::X, T::X, T::VPP, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                       /* A command write (p.6). */
                       {"Write", T::L, T::H, T::L, T::X, T::VPP, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                   }};
        e.pinout = PINOUT_HN28F101();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/37/M5M28F101AFP.pdf (Mitsubishi, (970407)). The SOP, PLCC
 * and TSOP parts; the database row is the DIP M5M28F101. The internal timer
 * ends a program after 10 us and an erase after 9.5 ms, and the part
 * ignores a write until then (p.2, p.3). 10H or 50H is an auto program with
 * data polling, 30H, 30H an auto erase with status polling (p.3). 80H gives
 * the device code D9H, 90H and A9 at VID give D0H (p.3, p.4). After
 * power-up the part runs no erase until a byte is programmed or an erase
 * verify reads a byte that is not FFH (p.2). The datasheet gives no typical
 * auto times: the model uses the maximum, 400 us and 12.5 s (p.6). The A9
 * identifier needs VCC = VPP = 5 V +- 0.5 V (p.4 note 3). */
inline const QuickPulse28FSpec& m5m28f101a() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = qp_base("M5M28F101A", 0x20000, 0x1C, 0xD0); /* p.3, p.4 */
        e.alt_id_command = 0x80;
        e.alt_device_id = 0xD9;
        e.timer_ends_operation = true;
        e.auto_program_us = 400;
        e.auto_erase_us = 12500000ULL;
        e.erase_needs_arm = true;
        e.id_vpp = ID_VPP_HIGH;
        e.cite_cmd = "Memory_Datasheets/37/M5M28F101AFP.pdf p.3, p.4";
        e.cite_ops = "Memory_Datasheets/37/M5M28F101AFP.pdf p.2, p.3";
        e.cite_program = "Memory_Datasheets/37/M5M28F101AFP.pdf p.9";
        e.cite_erase = "Memory_Datasheets/37/M5M28F101AFP.pdf p.9";
        e.cite_dc = "Memory_Datasheets/37/M5M28F101AFP.pdf p.4";
        e.cite_ac = "Memory_Datasheets/37/M5M28F101AFP.pdf p.6";
        e.cite_id = "Memory_Datasheets/37/M5M28F101AFP.pdf p.4";
        e.cite_auto = "Memory_Datasheets/37/M5M28F101AFP.pdf p.3, p.10";
        e.cite_id_vpp = "Memory_Datasheets/37/M5M28F101AFP.pdf p.4";
        e.cite_vpp_level = "Memory_Datasheets/37/M5M28F101AFP.pdf p.4"; /* Write: VPP at VPPH */
        /* p.4 Mode Selection: CE, OE, WE, VPP; VPPL is 0-6.5 V (p.5). The
         * Write row prints "Data out" for Data I/O. Then the two rows of the
         * p.4 Common Device Identifier Code table, with its note 3: A9 at
         * 11.5-13.0 V, A1-A8 and A10-A16, CE and OE at VIL, WE at VIH, VPP
         * = 5 V (VIH). */
        e.truth = {"Memory_Datasheets/37/M5M28F101AFP.pdf p.4 Mode Selection, Common Device Identifier Code",
                   {
                       {"Read", T::L, T::L, T::H, T::X, T::X, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                       {"Output disable", T::L, T::H, T::H, T::X, T::X, T::X, T::X, T::X, Mode::OUTPUT_DISABLE,
                        Pulse::NONE},
                       {"Stand by", T::H, T::X, T::X, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                       {"Read", T::L, T::L, T::H, T::X, T::VPP, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                       {"Output disable", T::L, T::H, T::H, T::X, T::VPP, T::X, T::X, T::X, Mode::OUTPUT_DISABLE,
                        Pulse::NONE},
                       {"Stand by", T::H, T::X, T::X, T::X, T::VPP, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                       /* A command write (p.4 Software Command Definition). */
                       {"Write", T::L, T::H, T::L, T::X, T::VPP, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                       {"Manufacturer Code", T::L, T::L, T::H, T::X, T::H, T::VPE, T::L, T::X, Mode::ID, Pulse::NONE},
                       {"Device Code", T::L, T::L, T::H, T::X, T::H, T::VPE, T::H, T::X, Mode::ID, Pulse::NONE},
                   }};
        return e;
    }();
    return s;
}

/* The Catalyst function table of the CAT28F010, CAT28F020 and CAT28F512:
 * CE, OE, WE, VPP, A0, A9. VPPL is 0 V to 6.5 V during read (p.4), so a
 * row at VPPL has VPP X. The Signature rows have A9 at 12 V (VID) and VPP
 * X. The Write Cycle and Read Cycle rows are the command writes and the
 * reads at VPPH. */
inline TruthTable cat28f_truth(const char* cite) {
    return {cite,
            {
                {"Read", T::L, T::L, T::H, T::X, T::X, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                {"Output Disable", T::L, T::H, T::H, T::X, T::X, T::X, T::X, T::X, Mode::OUTPUT_DISABLE, Pulse::NONE},
                {"Standby", T::H, T::X, T::X, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                {"Signature (MFG)", T::L, T::L, T::H, T::X, T::X, T::VPE, T::L, T::X, Mode::ID, Pulse::NONE},
                {"Signature (Device)", T::L, T::L, T::H, T::X, T::X, T::VPE, T::H, T::X, Mode::ID, Pulse::NONE},
                {"Program/Erase", T::L, T::H, T::L, T::X, T::VPP, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                {"Write Cycle", T::L, T::H, T::L, T::X, T::VPP, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                {"Read Cycle", T::L, T::L, T::H, T::X, T::VPP, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
            }};
}

/* The CAT28F010-kind datasheets (Catalyst): the 28F010 commands with
 * manufacturer code 31H (p.7), 10 us program pulses up to 25 per byte
 * (p.12 Figure 7), 9.5 ms erase pulses up to 1000 (p.10 Figure 5: the
 * printed box is "PLSCNT = 1000"), tWHGL 6 us (p.6). tVPEL is 100 ns,
 * less than one clock step of the model: no rule. */
inline QuickPulse28FSpec cat28f(const char* part, uint32_t size, uint8_t device_id) {
    return qp_base(part, size, 0x31, device_id);
}

/* Memory_Datasheets/48/CAT28F010.pdf (Catalyst Doc. No. 1019, Rev. D).
 * Pin 30 is NC (p.2). */
inline const QuickPulse28FSpec& cat28f010() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = cat28f("CAT28F010", 0x20000, 0xB4);  /* p.7 */
        e.cite_cmd = "Memory_Datasheets/48/CAT28F010.pdf p.7 Write Command Table";
        e.cite_program = "Memory_Datasheets/48/CAT28F010.pdf p.12 Figure 7";
        e.cite_erase = "Memory_Datasheets/48/CAT28F010.pdf p.10 Figure 5";
        e.cite_dc = "Memory_Datasheets/48/CAT28F010.pdf p.4";
        e.cite_ac = "Memory_Datasheets/48/CAT28F010.pdf p.6";
        e.cite_id = "Memory_Datasheets/48/CAT28F010.pdf p.7";
        e.cite_vpp_level = "Memory_Datasheets/48/CAT28F010.pdf p.7 Function Table"; /* Program/Erase: VPPH */
        e.truth = cat28f_truth("Memory_Datasheets/48/CAT28F010.pdf p.7 Function Table");
        e.pinout = PINOUT_CAT28F010();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/CAT28F020.pdf (Catalyst Doc. No. 1029, Rev. C).
 * Pin 30 is A17 (p.2). */
inline const QuickPulse28FSpec& cat28f020() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = cat28f("CAT28F020", 0x40000, 0xBD);  /* p.7 */
        e.cite_cmd = "Memory_Datasheets/48/CAT28F020.pdf p.7 Write Command Table";
        e.cite_program = "Memory_Datasheets/48/CAT28F020.pdf p.12 Figure 7";
        e.cite_erase = "Memory_Datasheets/48/CAT28F020.pdf p.10 Figure 5";
        e.cite_dc = "Memory_Datasheets/48/CAT28F020.pdf p.4";
        e.cite_ac = "Memory_Datasheets/48/CAT28F020.pdf p.6";
        e.cite_id = "Memory_Datasheets/48/CAT28F020.pdf p.7";
        e.cite_vpp_level = "Memory_Datasheets/48/CAT28F020.pdf p.7 Function Table"; /* Program/Erase: VPPH */
        e.truth = cat28f_truth("Memory_Datasheets/48/CAT28F020.pdf p.7 Function Table");
        e.pinout = PINOUT_CAT28F020();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/CAT28F512.pdf (Catalyst Doc. No. 1084, Rev. H).
 * Pins 2 and 30 are NC (p.2). */
inline const QuickPulse28FSpec& cat28f512() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = cat28f("CAT28F512", 0x10000, 0xB8);  /* p.7 */
        e.cite_cmd = "Memory_Datasheets/48/CAT28F512.pdf p.7 Write Command Table";
        e.cite_program = "Memory_Datasheets/48/CAT28F512.pdf p.12 Figure 7";
        e.cite_erase = "Memory_Datasheets/48/CAT28F512.pdf p.10 Figure 5";
        e.cite_dc = "Memory_Datasheets/48/CAT28F512.pdf p.4";
        e.cite_ac = "Memory_Datasheets/48/CAT28F512.pdf p.6";
        e.cite_id = "Memory_Datasheets/48/CAT28F512.pdf p.7";
        e.cite_vpp_level = "Memory_Datasheets/48/CAT28F512.pdf p.7 Function Table"; /* Program/Erase: VPPH */
        e.truth = cat28f_truth("Memory_Datasheets/48/CAT28F512.pdf p.7 Function Table");
        e.pinout = PINOUT_CAT28F512();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/IS28F020.pdf (ISSI, Preliminary Data Rev. C 1195, a
 * scanned document). The ISSI codes D5H and B4H (p.4 Table 1 and Table 2).
 * 10 us program pulses up to 25 per byte (p.7 Figure 1), 9.5 ms erase pulses
 * up to 1000 (p.8 Figure 2), tWHGL 6 us and tVPEL 1.0 us (p.13). As on the
 * IS28F010, the p.8 box "Apply VPPL" before the erase is a misprint: the
 * comment column says VPP ramps to VPPH. */
inline const QuickPulse28FSpec& is28f020() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = qp_base("IS28F020", 0x40000, 0xD5, 0xB4); /* p.4 Table 2 */
        e.t_vpel_us = 1; /* p.13 tVPEL */
        e.cite_cmd = "Memory_Datasheets/48/IS28F020.pdf p.4 Table 2";
        e.cite_program = "Memory_Datasheets/48/IS28F020.pdf p.7 Figure 1";
        e.cite_erase = "Memory_Datasheets/48/IS28F020.pdf p.8 Figure 2";
        e.cite_dc = "Memory_Datasheets/48/IS28F020.pdf p.10";
        e.cite_ac = "Memory_Datasheets/48/IS28F020.pdf p.13";
        e.cite_id = "Memory_Datasheets/48/IS28F020.pdf p.4";
        e.cite_vpp_level = "Memory_Datasheets/48/IS28F020.pdf p.4 Table 1"; /* Write: VPP at VPPH */
        /* p.4 Table 1; p.10 VPPL 0.0 V to VCC + 2.0 V. */
        e.truth = qp_intel_truth("Memory_Datasheets/48/IS28F020.pdf p.4 Table 1 IS28F020 Bus Operations",
                                 "ISSI Identifier Mfr", "ISSI Identifier Device", "Write", T::X);
        e.pinout = PINOUT_IS28F020();
        return e;
    }();
    return s;
}

/* The TI Table 1 (Operation Modes) of the TMS28F010B and the TMS28F020:
 * VPP, E, G, A0, A9, W. VPPL is at most VCC + 2 V. */
inline TruthTable tms28f_truth(const char* cite) {
    return {cite,
            {
                {"Read", T::L, T::L, T::H, T::X, T::X, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                {"Output Disable", T::L, T::H, T::H, T::X, T::X, T::X, T::X, T::X, Mode::OUTPUT_DISABLE, Pulse::NONE},
                {"Read Standby and Write Inhibit", T::H, T::X, T::X, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY,
                 Pulse::NONE},
                {"Algorithm-Selection Mode", T::L, T::L, T::H, T::X, T::X, T::VPE, T::L, T::X, Mode::ID, Pulse::NONE},
                {"Algorithm-Selection Mode", T::L, T::L, T::H, T::X, T::X, T::VPE, T::H, T::X, Mode::ID, Pulse::NONE},
                {"Read", T::L, T::L, T::H, T::X, T::VPP, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                {"Read/Output Disable", T::L, T::H, T::H, T::X, T::VPP, T::X, T::X, T::X, Mode::OUTPUT_DISABLE,
                 Pulse::NONE},
                {"Write Standby and Write Inhibit", T::H, T::X, T::X, T::X, T::VPP, T::X, T::X, T::X, Mode::STANDBY,
                 Pulse::NONE},
                {"Write", T::L, T::H, T::L, T::X, T::VPP, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
            }};
}

/* Memory_Datasheets/48/TMS28F010B.pdf (TI SMJS824B, revised August 1997).
 * The Intel codes 89h and B4h (p.6 Table 2). Fastwrite: 10 us pulses up to
 * 25 per byte (p.10 Figure 1). Fasterase: 9.5 ms pulses up to 1000 (p.11
 * Figure 2). trec(W) 6 us and tsu(VPPEL) 1 us (p.16). The algorithm
 * selection with A9 at VID needs VPP = VPPL (p.6 Table 2). The datasheet
 * has no DIP package (FM, DD and DU only). */
inline const QuickPulse28FSpec& tms28f010b() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = qp_base("TMS28F010B", 0x20000, 0x89, 0xB4); /* p.6 Table 2 */
        e.t_vpel_us = 1; /* p.16 tsu(VPPEL) */
        e.id_vpp = ID_VPP_LOGIC;
        e.cite_cmd = "Memory_Datasheets/48/TMS28F010B.pdf p.7 Table 3";
        e.cite_program = "Memory_Datasheets/48/TMS28F010B.pdf p.10 Figure 1";
        e.cite_erase = "Memory_Datasheets/48/TMS28F010B.pdf p.11 Figure 2";
        e.cite_dc = "Memory_Datasheets/48/TMS28F010B.pdf p.14";
        e.cite_ac = "Memory_Datasheets/48/TMS28F010B.pdf p.16";
        e.cite_id = "Memory_Datasheets/48/TMS28F010B.pdf p.6 Table 2";
        e.cite_id_vpp = "Memory_Datasheets/48/TMS28F010B.pdf p.6 Table 2";
        e.cite_vpp_level = "Memory_Datasheets/48/TMS28F010B.pdf p.6 Table 1"; /* Write: VPP at VPPH */
        e.truth = tms28f_truth("Memory_Datasheets/48/TMS28F010B.pdf p.6 Table 1 Operation Modes");
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/TMS28F020.pdf (TI SMJS020C, revised January 1998).
 * The codes 89h and BDh (p.5 Table 1). Fastwrite: 10 us pulses up to 25
 * per byte (p.10 Figure 2). Fasterase: 9.5 ms pulses up to 1000 (p.9
 * Figure 1). trec(W) 6 us and tsu(VPPEL) 1 us (p.15). The algorithm
 * selection with A9 at VID needs VPP = VPPL (p.5 Table 1). The datasheet
 * has no DIP package (FM and DD only). */
inline const QuickPulse28FSpec& tms28f020() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = qp_base("TMS28F020", 0x40000, 0x89, 0xBD); /* p.5 Table 1 */
        e.t_vpel_us = 1; /* p.15 tsu(VPPEL) */
        e.id_vpp = ID_VPP_LOGIC;
        e.cite_cmd = "Memory_Datasheets/48/TMS28F020.pdf p.6 Table 2";
        e.cite_program = "Memory_Datasheets/48/TMS28F020.pdf p.10 Figure 2";
        e.cite_erase = "Memory_Datasheets/48/TMS28F020.pdf p.9 Figure 1";
        e.cite_dc = "Memory_Datasheets/48/TMS28F020.pdf p.13";
        e.cite_ac = "Memory_Datasheets/48/TMS28F020.pdf p.15";
        e.cite_id = "Memory_Datasheets/48/TMS28F020.pdf p.5 Table 1";
        e.cite_id_vpp = "Memory_Datasheets/48/TMS28F020.pdf p.5 Table 1";
        e.cite_vpp_level = "Memory_Datasheets/48/TMS28F020.pdf p.5 Table 1"; /* Write: VPP at VPPH */
        e.truth = tms28f_truth("Memory_Datasheets/48/TMS28F020.pdf p.5 Table 1 Operation Modes");
        return e;
    }();
    return s;
}

/* The ST M28F256 and M28F512 (PRESTO F): the 28F010 commands with
 * manufacturer code 20h (p.4 Table 4, Table 5). Program: 10 us pulses up to
 * 25 per byte (p.16 Figure 13). Erase: 10 ms pulses (p.16 Figure 12). The
 * erase loop of Figure 12 ends at a "LIMIT" that the datasheet does not
 * give a value for: the model has no erase pulse limit. tWHWH1 is 9.5 us
 * and tWHWH2 9.5 ms (p.10, p.11); the clock counts whole microseconds, so
 * 10 us is the same limit. tWHGL is 6 us (p.10, p.11). */
inline QuickPulse28FSpec st28f(const char* part, uint32_t size, uint8_t device_id) {
    QuickPulse28FSpec e = qp_base(part, size, 0x20, device_id);
    e.max_erase_pulses = 0;
    return e;
}

/* Memory_Datasheets/48/M28F256.pdf (ST). Pins 2 and 3 are NC (p.2). The
 * same datasheet covers the SGS-THOMSON and ST names. */
inline const QuickPulse28FSpec& m28f256() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = st28f("M28F256", 0x8000, 0xA8); /* p.4 Table 4 */
        e.cite_cmd = "Memory_Datasheets/48/M28F256.pdf p.4 Table 5";
        e.cite_program = "Memory_Datasheets/48/M28F256.pdf p.16 Figure 13";
        e.cite_erase = "Memory_Datasheets/48/M28F256.pdf p.16 Figure 12";
        e.cite_dc = "Memory_Datasheets/48/M28F256.pdf p.6";
        e.cite_ac = "Memory_Datasheets/48/M28F256.pdf p.10";
        e.cite_id = "Memory_Datasheets/48/M28F256.pdf p.4 Table 4";
        e.cite_vpp_level = "Memory_Datasheets/48/M28F256.pdf p.3 Table 3"; /* Write: VPP at VPPH */
        /* p.3 Table 3 and Table 4; p.6 VPPL 0-6.5 V. */
        e.truth = m28f_truth("Memory_Datasheets/48/M28F256.pdf p.3 Table 3 Operations, Table 4 Electronic Signature");
        e.pinout = PINOUT_M28F256();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/M28F512.pdf (ST). Pin 2 is NC (p.2). */
inline const QuickPulse28FSpec& m28f512() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = st28f("M28F512", 0x10000, 0x02); /* p.4 Table 4 */
        e.cite_cmd = "Memory_Datasheets/48/M28F512.pdf p.4 Table 5";
        e.cite_program = "Memory_Datasheets/48/M28F512.pdf p.16 Figure 13";
        e.cite_erase = "Memory_Datasheets/48/M28F512.pdf p.16 Figure 12";
        e.cite_dc = "Memory_Datasheets/48/M28F512.pdf p.6";
        e.cite_ac = "Memory_Datasheets/48/M28F512.pdf p.10";
        e.cite_id = "Memory_Datasheets/48/M28F512.pdf p.4 Table 4";
        e.cite_vpp_level = "Memory_Datasheets/48/M28F512.pdf p.3 Table 3"; /* Write: VPP at VPPH */
        /* p.3 Table 3 and Table 4; p.6 VPPL 0-6.5 V. */
        e.truth = m28f_truth("Memory_Datasheets/48/M28F512.pdf p.3 Table 3 Operations, Table 4 Electronic Signature");
        e.pinout = PINOUT_M28F512();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/M28F256-INTEL.pdf (Intel 271086-003, preliminary, a
 * scanned document). The identifier command is 80H, and Table 3 has no
 * 90H (p.6 Table 3). Quick-Pulse Programming: up to 25 pulses per byte
 * (p.9 Figure 5); tWHWH1 is 95-150 us (p.17). Quick-Erase: the first pulse
 * TEW is 10 ms, then INT(CUMTEW/8), up to 80 pulses (p.10 Figure 6). The
 * model takes 10 ms as the shortest erase pulse and does not model the
 * length of the later pulses. tWHGL is 6 us (p.17). tVPEL is 100 ns, less
 * than one clock step of the model: no rule. VPPH is 12.50-13.00 V (p.14).
 * p.5 Table 2 note 2: the device code B2H needs VPP at VPPH; the table has
 * the identifier rows at VPPL, and the model gives B2H at both levels. */
inline const QuickPulse28FSpec& m28f256_intel() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = qp_base("M28F256 (Intel)", 0x8000, 0x89, 0xB2); /* p.5 Table 2 */
        e.id_command = 0x80;
        e.t_whwh1_us = 95;
        e.t_whwh2_us = 10000;
        e.max_erase_pulses = 80;
        e.cite_cmd = "Memory_Datasheets/48/M28F256-INTEL.pdf p.6 Table 3";
        e.cite_program = "Memory_Datasheets/48/M28F256-INTEL.pdf p.9 Figure 5";
        e.cite_erase = "Memory_Datasheets/48/M28F256-INTEL.pdf p.10 Figure 6";
        e.cite_dc = "Memory_Datasheets/48/M28F256-INTEL.pdf p.14";
        e.cite_ac = "Memory_Datasheets/48/M28F256-INTEL.pdf p.17";
        e.cite_id = "Memory_Datasheets/48/M28F256-INTEL.pdf p.5 Table 2, p.6 Table 3";
        e.cite_vpp_level = "Memory_Datasheets/48/M28F256-INTEL.pdf p.5 Table 2"; /* Write: VPP at VPPH */
        /* p.5 Table 2; p.14 VPPL 0.00 V to VCC + 2.0 V. */
        e.truth = qp_intel_truth("Memory_Datasheets/48/M28F256-INTEL.pdf p.5 Table 2 M28F256 Bus Operations",
                                 "Intelligent Identifier (Mfr)", "Intelligent Identifier (Device)", "Write", T::X);
        e.pinout = PINOUT_M28F256_INTEL();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/37/CAT28F001P.pdf (Catalyst MD-1078 Rev. K), a "Licensed
 * Intel second source" (p.1) of the 28F001BX: manufacturer code 31H, the
 * Intel device codes (p.7, p.8), and 10H as a second Program Setup code
 * (p.7). The document has no block map (p.1 gives one 8 KB boot block, two
 * 4 KB parameter blocks and one 112 KB main block). The model uses the
 * 28F001BX map (28F001BX.pdf p.11). The document does not say that other
 * codes are reserved, or which commands are valid in erase suspend: the
 * model ignores such a write. The WSM times are the typical values of p.7.
 * Pin 30 is RP#, as on the 28F001BX. */
inline const Wsm28FSpec& cat28f001p_t() {
    static Wsm28FSpec s = [] {
        Wsm28FSpec e = p28f001bx_t();
        e.part = "CAT28F001P-T";
        e.manufacturer_id = 0x31;      /* p.7 */
        e.device_id = 0x94;            /* p.7, p.8 */
        e.program_10h = true;          /* p.7 */
        e.program_us = 15;             /* p.6 tWHQV1 */
        e.boot_erase_us = 2100000ULL;  /* p.7 typical */
        e.parameter_erase_us = 2100000ULL;
        e.main_erase_us = 3800000ULL;
        e.cite_sequence = "Memory_Datasheets/37/CAT28F001P.pdf p.10";
        e.cite_reserved = nullptr;
        e.cite_busy = "Memory_Datasheets/37/CAT28F001P.pdf p.9";
        e.cite_suspend = nullptr;
        e.cite_vpp = "Memory_Datasheets/37/CAT28F001P.pdf p.10";
        e.cite_boot = "Memory_Datasheets/37/CAT28F001P.pdf p.5, p.6, p.10";
        e.cite_dc = "Memory_Datasheets/37/CAT28F001P.pdf p.4";
        e.cite_id = "Memory_Datasheets/37/CAT28F001P.pdf p.8";
        /* p.7 Function Table: RP, CE, OE, WE, VPP. The Signature rows give
         * A0 and A9 = 12V in the Notes column. */
        e.truth = wsm_truth("Memory_Datasheets/37/CAT28F001P.pdf p.7 Function Table", true);
        e.pinout = PINOUT_CAT28F001P_T();
        return e;
    }();
    return s;
}

inline const Wsm28FSpec& cat28f001p_b() {
    static Wsm28FSpec s = [] {
        Wsm28FSpec e = cat28f001p_t();
        e.part = "CAT28F001P-B";
        e.top_boot = false;
        e.device_id = 0x95;            /* p.7, p.8 */
        return e;
    }();
    return s;
}

/* ------------------------------------------------------------------------
 * The parts that the database gives protocol 0x10 but that have another
 * algorithm: the AMD embedded algorithm and the Macronix auto algorithm
 * (Auto28F, auto28f.h), and the SST SuperFlash (Sst28SF, sst28sf.h).
 * ------------------------------------------------------------------------ */

/* Memory_Datasheets/34/AM28F010A.pdf (AMD 16778 Rev D+2). Pin 30 is NC
 * (p.4). The model uses the typical times: one program pass of 14 us (p.25
 * tWHWH3, p.31) and 5 s for the erase with its pre-program (p.25 tWHWH4).
 * DQ5 goes to 1 after 96 ms on one byte (p.31 note 3). The erase limit of
 * DQ5 is not given (p.31 gives 10 s without the pre-program). */
inline Auto28FSpec amd28fa(const char* part, uint32_t size, uint8_t dev, const char* file /* the path below datasheets/ */) {
    static std::deque<std::string> keep; /* the cite strings; a deque does not move them */
    auto c = [&](const char* pages) {
        keep.push_back(std::string(file) + " " + pages);
        return keep.back().c_str();
    };
    Auto28FSpec e{};
    e.part = part;
    e.size = size;
    e.manufacturer_id = 0x01;      /* p.10 Table 2 */
    e.device_id = dev;             /* p.10 Table 2 */
    e.amd = true;
    e.program_us = 14;             /* p.25 tWHWH3, p.31 */
    e.chip_erase_us = 5000000ULL;  /* p.25 tWHWH4 typical */
    e.dq5_program_us = 96000;      /* p.31 note 3 */
    e.id_vpp = ID_VPP_LOGIC;       /* p.10: VPP at most VCC + 2.0 V */
    e.id_others_low = true;        /* p.9 Table 1 note 7 */
    e.cite_cmd = c("p.11 Table 3");
    e.cite_program = c("p.13, p.17");
    e.cite_erase = c("p.12");
    e.cite_status = c("p.14, p.16, p.17");
    e.cite_block = "";
    e.cite_compat = "";
    e.cite_verify = "";
    e.cite_dc = c("p.10, p.21");
    e.cite_id = c("p.9 Table 1 note 7, p.10 Table 2");
    e.cite_id_vpp = c("p.10");
    e.cite_vpp_level = c("p.9 Table 1");
    e.cite_vpp_switch = "";
    e.read_we_x_at_vppl = true;    /* p.9 Table 1: Read at VPPL, WE# X */
    /* p.9 Table 1; Legend: VPPL is less than VCC + 2 V. */
    e.truth = amd_truth(c("p.9 Table 1 Device Bus Operations"), "Auto-select Manufacturer Code",
                        "Auto-select Device Code");
    return e;
}

inline const Auto28FSpec& am28f010a() {
    static Auto28FSpec s = [] {
        Auto28FSpec e = amd28fa("Am28F010A", 0x20000, 0xA2, "Memory_Datasheets/34/AM28F010A.pdf");
        e.pinout = PINOUT_AM28F010A();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/34/AM28F020A.pdf (AMD 17502 Rev D+1): the AM28F010A
 * text on the same pages, device code 29H (p.10, p.11), A17 on pin 30. */
inline const Auto28FSpec& am28f020a() {
    static Auto28FSpec s = [] {
        Auto28FSpec e = amd28fa("Am28F020A", 0x40000, 0x29, "Memory_Datasheets/34/AM28F020A.pdf");
        e.pinout = PINOUT_AM28F020A();
        return e;
    }();
    return s;
}

/* The Macronix parts: 90H only, 40H program, FFH FFH reset, the 20H D0H
 * auto block erase, and the compatible erases (20H 20H, 60H 60H, A0H).
 * tBALC is 30 us (p.14). The 60H flowchart (p.23) fails when N = 1024 after
 * N = 0, so it runs at most 1025 block erases. The typical times: 15 us
 * per byte (p.1), 5 s per auto erase (p.14 tAETC, tAETB). VPP is rated
 * 13.5 V (p.11) and "must not exceed 14V including overshoot" (p.13 note
 * 2): the model takes 14.0 V. A9 is rated 13.5 V (p.11). */
inline Auto28FSpec mx28f(const char* part, uint32_t size, uint8_t dev, const char* file, const char* status_pages,
                         uint64_t t_bal_us) {
    static std::deque<std::string> keep; /* the cite strings; a deque does not move them */
    auto c = [&](const char* pages) {
        keep.push_back(std::string(file) + " " + pages);
        return keep.back().c_str();
    };
    Auto28FSpec e{};
    e.part = part;
    e.size = size;
    e.manufacturer_id = 0xC2;      /* p.7 Table 2, p.8 */
    e.device_id = dev;             /* p.7 Table 2, p.8 */
    e.amd = false;
    e.compat_block = 0x4000;       /* p.25: the block address is A14 and up */
    e.t_balc_max_us = 30;          /* p.14 tBALC */
    e.t_bal_us = t_bal_us;         /* p.14 tBAL */
    e.compat_wait_us = 10000;      /* p.23 "WAIT 10 ms" */
    e.max_compat_erases = 1025;    /* p.23 N = 0 to 1024 */
    e.t_cesv_us = 6;               /* p.14 tCESV, p.24 */
    e.program_us = 15;             /* p.1 */
    e.chip_erase_us = 5000000ULL;  /* p.14 tAETC typical */
    e.block_erase_us = 5000000ULL; /* p.14 tAETB typical */
    e.id_vpp = ID_VPP_LOGIC;       /* p.7 Table 2 note 1: VPPL is at most VCC + 2.0 V */
    e.id_others_low = false;       /* p.7 note 2: the other addresses are don't care */
    e.vpp_switch_high = VPP_SWITCH_CE | VPP_SWITCH_OE; /* p.13 note 4, p.14 note 1 */
    e.cite_cmd = c("p.6 Table 1");
    e.cite_program = c("p.9, p.17");
    e.cite_erase = c("p.8, p.19");
    e.cite_status = c(status_pages);
    e.cite_block = c("p.9, p.14 tBAL, p.21");
    e.cite_compat = c("p.23");
    e.cite_verify = c("p.14 tCESV, p.24");
    e.cite_dc = c("p.7");
    e.cite_id = c("p.7 Table 2");
    e.cite_id_vpp = c("p.7 Table 2 note 1");
    e.cite_vpp_level = c("p.7 Table 2");
    e.cite_vpp_switch = c("p.13 note 4, p.14 note 1");
    /* p.7 Table 2; note 1: VPPL is less than VCC + 2.0 V. */
    e.truth = mx28f_truth(c("p.7 Table 2 Bus Operations"));
    return e;
}

/* Memory_Datasheets/37/MX28F1000P.pdf (Macronix PM0340 Rev 1.6). Pin 30 is
 * NC (p.3). Blocks (p.2): seven 16 KB, then four 4 KB at the top. The text
 * (p.9) gives the load window as "30ms", the table (p.14) as 30 us. The
 * MX28F2000P and MX28F2000T text gives 30us: the model takes 30 us. */
inline const Auto28FSpec& mx28f1000p() {
    static const uint32_t blocks[] = {0x00000, 0x04000, 0x08000, 0x0C000, 0x10000, 0x14000,
                                      0x18000, 0x1C000, 0x1D000, 0x1E000, 0x1F000};
    static Auto28FSpec s = [] {
        Auto28FSpec e = mx28f("MX28F1000P", 0x20000, 0x1A, "Memory_Datasheets/37/MX28F1000P.pdf", "p.10, p.16", 200);
        e.blocks = blocks;
        e.nblocks = sizeof(blocks) / sizeof(blocks[0]);
        e.pinout = PINOUT_MX28F1000P();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/37/MX28F2000P.pdf (Macronix PM0380 Rev 1.5). Blocks
 * (p.2): four 4 KB, fourteen 16 KB, four 4 KB. tBAL is 100 us (p.14), the
 * flowchart waits 200 us (p.21): the rule takes 100 us. */
inline const Auto28FSpec& mx28f2000p() {
    static const uint32_t blocks[] = {0x00000, 0x01000, 0x02000, 0x03000, 0x04000, 0x08000, 0x0C000, 0x10000,
                                      0x14000, 0x18000, 0x1C000, 0x20000, 0x24000, 0x28000, 0x2C000, 0x30000,
                                      0x34000, 0x38000, 0x3C000, 0x3D000, 0x3E000, 0x3F000};
    static Auto28FSpec s = [] {
        Auto28FSpec e = mx28f("MX28F2000P", 0x40000, 0x2A, "Memory_Datasheets/37/MX28F2000P.pdf", "p.9-10, p.16", 100);
        e.blocks = blocks;
        e.nblocks = sizeof(blocks) / sizeof(blocks[0]);
        e.pinout = PINOUT_MX28F2000P();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/37/MX28F2000T.pdf: the MX28F2000P text, device code
 * 3CH (p.7, p.8). Blocks (p.2): fourteen 16 KB, then eight 4 KB at the
 * top. */
inline const Auto28FSpec& mx28f2000t() {
    static const uint32_t blocks[] = {0x00000, 0x04000, 0x08000, 0x0C000, 0x10000, 0x14000, 0x18000, 0x1C000,
                                      0x20000, 0x24000, 0x28000, 0x2C000, 0x30000, 0x34000, 0x38000, 0x39000,
                                      0x3A000, 0x3B000, 0x3C000, 0x3D000, 0x3E000, 0x3F000};
    static Auto28FSpec s = [] {
        Auto28FSpec e = mx28f("MX28F2000T", 0x40000, 0x3C, "Memory_Datasheets/37/MX28F2000T.pdf", "p.9-10, p.16", 100);
        e.blocks = blocks;
        e.nblocks = sizeof(blocks) / sizeof(blocks[0]);
        e.pinout = PINOUT_MX28F2000T();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/36/SST28SF040A.pdf (SST S71077-04-000). The typical
 * times of p.1: 35 us per byte, 2 ms per sector. The chip erase has no
 * typical time: the model uses the maximum, 20 ms (p.11 TSCE). */
inline const Sst28SFSpec& sst28sf040a() {
    static Sst28SFSpec s = [] {
        Sst28SFSpec e{};
        e.part = "SST28SF040A";
        e.size = 0x80000;
        e.manufacturer_id = 0xBF;     /* p.4 Table 1 */
        e.device_id = 0x04;           /* p.4 Table 1 */
        e.sector = 256;               /* p.6 Table 4 note 2 */
        e.program_us = 35;            /* p.1 */
        e.sector_erase_us = 2000;     /* p.1 */
        e.chip_erase_us = 20000;      /* p.11 TSCE */
        e.t_rst_us = 4;               /* p.11 TRST */
        e.cite_cmd = "Memory_Datasheets/36/SST28SF040A.pdf p.6 Table 4";
        e.cite_sdp = "Memory_Datasheets/36/SST28SF040A.pdf p.2, p.3, p.6 Table 4";
        e.cite_status = "Memory_Datasheets/36/SST28SF040A.pdf p.3";
        e.cite_ac = "Memory_Datasheets/36/SST28SF040A.pdf p.11 Table 13";
        e.cite_dc = "Memory_Datasheets/36/SST28SF040A.pdf p.8 Table 6";
        e.cite_id = "Memory_Datasheets/36/SST28SF040A.pdf p.4 Table 1, p.6 Table 3";
        e.t_pur_us = 10000;
        e.t_puw_us = 10000;
        e.cite_pu = "Memory_Datasheets/36/SST28SF040A.pdf p.9 TPU-READ, TPU-WRITE";
        /* p.6 Table 3: CE#, OE#, WE#, the address. The part has no VPP pin.
         * The program, erase and reset rows are one bus write each (Table
         * 4). Software Mode and SDP Enable & Disable Mode are read cycles of
         * the Table 4 sequences: from power-up the part reads the array.
         * The two Write Inhibit rows give DQ as "High Z/ DOUT": the outputs
         * are not checked (WRITE_INHIBIT). */
        e.truth = {"Memory_Datasheets/36/SST28SF040A.pdf p.6 Table 3 Operation Modes Selection",
                   {
                       {"Read", T::L, T::L, T::H, T::X, T::X, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                       {"Byte-Program", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                       {"Sector-Erase", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                       {"Standby", T::H, T::X, T::X, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                       {"Write Inhibit", T::X, T::L, T::X, T::X, T::X, T::X, T::X, T::X, Mode::WRITE_INHIBIT,
                        Pulse::NONE},
                       {"Write Inhibit", T::X, T::X, T::H, T::X, T::X, T::X, T::X, T::X, Mode::WRITE_INHIBIT,
                        Pulse::NONE},
                       {"Software Chip-Erase", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE,
                        Pulse::NONE},
                       /* A18-A1 = VIL, A9 = VH. */
                       {"Product Identification Hardware Mode", T::L, T::L, T::H, T::X, T::X, T::VPE, T::L, T::X,
                        Mode::ID, Pulse::NONE},
                       {"Product Identification Hardware Mode", T::L, T::L, T::H, T::X, T::X, T::VPE, T::H, T::X,
                        Mode::ID, Pulse::NONE},
                       {"Software Mode", T::L, T::L, T::H, T::X, T::X, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                       {"SDP Enable & Disable Mode", T::L, T::L, T::H, T::X, T::X, T::X, T::X, T::X, Mode::READ,
                        Pulse::NONE},
                       {"Reset", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                   }};
        e.pinout = PINOUT_SST28SF040A();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/25/MX26C2000B.pdf (Macronix, PM0765 rev 0.7, October
 * 2001, Advance Information; the MX26C2000 row). The 28F010 command set with
 * VPP at VPPH: 25 program pulses of 10 us per byte, 100 ms erase pulses (at
 * most 30) with no 00H program first. VPPH is not given: VPP1 12.5-13.0 V
 * (p.10). VID 12.0 V +- 0.5 V (p.4). VPPL is not given: the read table has
 * VPP = VCC (p.11), so up to 5.5 V. */
inline const QuickPulse28FSpec& mx26c2000b() {
    static QuickPulse28FSpec s = [] {
        QuickPulse28FSpec e = qp_base("MX26C2000B", 0x40000, 0xC2, 0xC3); /* p.5 */
        e.t_whwh1_us = 10;             /* p.12 */
        e.t_whwh2_us = 100000;         /* p.12 */
        e.t_whgl_us = 6;               /* p.12 */
        e.max_program_pulses = 25;     /* p.3, p.7 */
        e.max_erase_pulses = 30;       /* p.3, p.6, p.8 */
        e.id_vpp = ID_VPP_LOGIC;
        e.erase_no_preprogram = true;  /* p.3 */
        e.t_vpel_us = 1;               /* p.12 */
        e.t_vcs_us = 50;               /* p.11, p.12 */
        e.cite_cmd = "Memory_Datasheets/25/MX26C2000B.pdf p.13 Table 2";
        e.cite_program = "Memory_Datasheets/25/MX26C2000B.pdf p.3, p.7";
        e.cite_erase = "Memory_Datasheets/25/MX26C2000B.pdf p.3, p.6, p.8";
        e.cite_dc = "Memory_Datasheets/25/MX26C2000B.pdf p.4";
        e.cite_ac = "Memory_Datasheets/25/MX26C2000B.pdf p.12";
        e.cite_id = "Memory_Datasheets/25/MX26C2000B.pdf p.4, p.5";
        e.cite_id_vpp = "Memory_Datasheets/25/MX26C2000B.pdf p.5, p.11";
        e.cite_vpp_level = "Memory_Datasheets/25/MX26C2000B.pdf p.4, p.5";
        /* p.5 Table 1. VPPL is not given: the read tables have VPP = VCC
         * (p.11), so VPPL is VIH. */
        e.truth = qp_intel_truth("Memory_Datasheets/25/MX26C2000B.pdf p.5 Table 1 Bus Operations",
                                 "Manufacturer Identification", "Device Identification", "Program", T::H);
        e.pinout = PINOUT_MX26C2000B();
        return e;
    }();
    return s;
}

}  // namespace ds
