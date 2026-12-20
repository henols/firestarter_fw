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
 *   Read array, power-up       p.12-13          -                   wsm_read_array                          test_28f001bx_write_programs_each_byte
 *   Program (40H + PD)         p.14, p.17, p.31 vpp_level           wsm_program                             test_28f001bx_write_programs_each_byte
 *   Status latch at OE#/CE#    p.15             -                   wsm_status_latch_needs_a_new_read_cycle test_28f001bx_write_programs_each_byte
 *   70H at any time            p.15, p.17       command_while_busy  wsm_read_status_during_a_program        -
 *   Block erase (20H + D0H)    p.11, p.15, p.32 command_sequence    wsm_block_erase                         test_28f001bx_erase_leaves_the_part_blank
 *   Erase suspend and resume   p.15-16, p.21    command_in_suspend  wsm_erase_suspend_and_resume            -
 *   Clear status (50H)         p.15             -                   wsm_clear_status                        test_28f001bx_program_error_fails_the_write
 *   SR.3: VPP low              p.15-17, p.22    -                   wsm_vpp_low_sets_sr3                    test_28f001bx_vpp_low_status_fails_the_write
 *   VPP drop aborts            p.17             -                   wsm_vpp_drop_aborts_the_program         -
 *   SR.4: program error        p.16-17          -                   wsm_zero_to_one_is_not_an_error         test_28f001bx_program_error_fails_the_write
 *   Boot block lock            p.4, p.18        -                   wsm_boot_block_is_locked                test_28f001bx_write_in_the_boot_block
 *   Boot block, OE# at VHH     p.12 note 8, p.18 vh_level           wsm_boot_block_with_oe_at_vhh           test_28f001bx_write_in_the_boot_block
 *   Identifier command (90H)   p.13-14          -                   wsm_identifier_command                  test_28f001bx_check_chip_id
 *   Identifier, A9 at VID      p.12-13, p.25    vh_level            wsm_identifier_with_a9_at_vid           -
 *                                               hw_id_address
 *   Deep power-down (RP# low)  p.7, p.13        -                   wsm_deep_power_down                     -
 *   Reserved codes             p.14 note 5      reserved_command    -                                       -
 *   Absolute maximum           p.24             hv_abs              -                                       -
 *   -B memory map, 95H         p.11 Figure 7    -                   wsm_bottom_boot_map                     -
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
 *   Absolute maximum           p.14             hv_abs              -                                       -
 *
 * Each key has a negative self-test (intel28f.cpp, wsm_rule_* and qp_rule_*).
 *
 * Not in the datasheet, so not a rule:
 *   28F001BX: the suspend latency (the model uses 20 us), B0H or D0H with no
 *   erase (ignored), a read of the suspended block (the stored bytes), the
 *   value of SR.2-SR.0 (0), and the effect of a command other than 70H and
 *   B0H during an erase (the rule command_while_busy).
 *   28F010: what a VPP fall does to a running operation (the model ends it),
 *   and the identifier with A9 at VID while VPP is high (Table 2 lists it
 *   only for VPPL; the model gives the codes).
 *
 * Not modelled:
 *   28F001BX RP# at VHH (the shield cannot put a high voltage on pin 30) and
 *   the ns timings of the write cycle (the clock checks microseconds).
 */

#pragma once

#include "intel28f.h"

namespace ds {

inline const Wsm28FSpec& p28f001bx_t() {
    static Wsm28FSpec s = [] {
        Wsm28FSpec e{};
        e.part = "28F001BX-T";
        e.size = 0x20000;
        e.top_boot = true;             /* p.11 Figure 6 */
        e.device_id = 0x94;            /* p.12 note 5 */
        e.program_us = 15;             /* p.31 tWHQV1 */
        /* p.32 10.7 typical: boot and parameter 2.1 s, main 3.8 s. The
         * maximum (14.9 s, 14.6 s, 20.9 s) is tested apart (#262). */
        e.boot_erase_us = 2100000ULL;
        e.parameter_erase_us = 2100000ULL;
        e.main_erase_us = 3800000ULL;
        e.suspend_us = 20;             /* not in the datasheet */
        e.vid = {11500, 13000};        /* p.25 */
        e.vhh = {11400, 12600};        /* p.26 */
        e.vpph = {11400, 12600};       /* p.26 */
        e.vppl_max_mv = 6500;          /* p.26 */
        e.a9_abs_max_mv = 13500;       /* p.24 */
        e.oe_abs_max_mv = 13500;       /* p.24 */
        e.rp_line = -1;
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
        e.vid = {11500, 13000};        /* p.15 */
        e.vpph = {11400, 12600};       /* p.15 */
        e.a9_abs_max_mv = 13500;       /* p.14 */
        return e;
    }();
    return s;
}

}  // namespace ds
