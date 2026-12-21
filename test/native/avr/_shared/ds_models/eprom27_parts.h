/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The specs of the EPROM model (eprom27.h), one for each part, and the
 * feature matrix of each part. The firmware suites (test_ds_eprom,
 * test_ds_eprom_24pin) and the self-tests (test_ds_models/eprom27.cpp) use
 * the same specs.
 *
 * The PDFs are in firestarter_app/datasheets/ (2716, 2732A and 2764A are
 * Intel handbook extracts) and in its Memory_Datasheets/ folders. A value is the datasheet value. No value is
 * chosen to match the firmware.
 *
 * FEATURE MATRIX. A row is a function of the part, the rule keys of the
 * model (eprom27.h), the reference self-test (test_ds_models/eprom27.cpp,
 * without "test_") and the firmware test (test_ds_eprom or
 * test_ds_eprom_24pin, without "test_"). "-" means: the firmware does not
 * use the function. Each rule key also has a negative self-test: switch off
 * its rule(...) call and a self-test fails (DATASHEET_TESTS.md).
 *
 * M27C512 (ST, 28-pin, VPP on G)
 *   Read (E L, G L)            p.5 T3, p.13 T9   tACC        m27c512_read            all writes (verify)
 *   Output disable, standby    p.5 T3            socket      socket_read_gating      -
 *   Program (E pulse, G=VPP)   p.16 T13, F9      tPW tVPS tAS tDS tAH tDH tVPH vcc_prog
 *                                                            m27c512_presto_iib      m27c512_write_*
 *   Program inhibit (E H, VPP) p.5 T3            (no pulse)  m27c512_program_inhibit all writes
 *   Verify (E L, G L)          p.8 2.8           verify_g tVR m27c512_presto_iib     all writes
 *   PRESTO IIB                 p.7 F4, 2.6       verify_between max_pulses after_verify margin final_check final_vcc
 *                                                            m27c512_presto_iib      m27c512_write_*
 *   SET/RESET MARGIN MODE      p.14 T12, p.15 F8 tA9HVPH tVPHEL tA10HEH tA10LEH tEXA10X tEXVPX tVPXA9X margin_reset
 *                                                            m27c512_margin_*        - (not used: known failure)
 *   Electronic signature       p.5 T3, p.8 2.9   a9_level id_lines a9_abs
 *                                                            m27c512_signature       m27c512_check_chip_id
 *   VCC with or before VPP     p.14 T11 note 2   vcc_seq     m27c512_presto_iib      (VCC is fixed)
 *   Absolute maximum           p.10 T5           vpp_abs a9_abs
 *   Program 1 to 0 only        p.7 2.5           (AND)       m27c512_program_changes_1_to_0_only
 *   UV erase                   p.6 2.10          uv_erase()  -                       -
 *
 * M27C1001 (ST, 32-pin, VPP on pin 1, /PGM)
 *   Read                       p.8 T2, p.16 T10  tACC vpp_level (VPP = VCC or VSS)
 *                                                            m27c1001_read_with_vpp_at_vcc_or_vss
 *                                                                                    all writes
 *   Program (P pulse, E L)     p.9 2.5, p.17 T11 tPW tCES tVPS tAS tDS tDH vcc_prog
 *                                                            m27c1001_presto_ii      m27c1001_write_*
 *   Verify (E L G L P H VPP)   p.10 2.8          verify_mode vcc_verify
 *                                                            m27c1001_presto_ii      m27c1001_write_*
 *   Program inhibit (E H)      p.10 2.7          (no pulse)  m27c1001_program_inhibit -
 *   Presto II (margin is automatic)
 *                              p.9 2.6, p.10 F5  verify_between max_pulses after_verify final_check final_vcc
 *                                                            m27c1001_presto_ii      m27c1001_write_*
 *   Electronic signature       p.10 2.9, p.11 T3 id_lines id_vpp a9_level
 *                                                            m27c1001_signature      m27c1001_check_chip_id
 *   Absolute maximum           p.12 T4           vpp_abs a9_abs
 *
 * 2764A (Intel, 28-pin, VPP on pin 1, /PGM)
 *   Read (PGM H, Vpp = Vcc)    p.4 T1            tACC vpp_level read_pgm
 *                                                            2764a_read              all writes
 *   Program (PGM pulse, CE L)  p.4 T1, p.8, p.9  tPW tCES tOES tVPS tAS tDS tDH vcc_prog
 *                                                            2764a_inteligent_programming 2764a_write_*
 *   Verify (PGM H, Vpp 12.5 V) p.5               verify_mode vcc_verify
 *   inteligent Programming     p.5, p.6 F3       verify_between max_pulses overprogram tOPW after_verify final_check
 *                                                            2764a_inteligent_programming 2764a_write_*
 *   inteligent Identifier      p.4 T1, p.5       id_lines id_vpp a9_level
 *                                                            2764a_identifier        -
 *   Absolute maximum           p.2               vpp_abs (14 V) a9_abs (13.5 V)
 *
 * 2716 (Intel, 24-pin, VPP on pin 21)
 *   Read, output disable, standby (Vpp +5)
 *                              p.2 T1            tACC vpp_level vpp_standby
 *                                                            2716_read               -
 *   Program (CE pulsed high, OE H, Vpp +25)
 *                              p.2, p.6          tPW tOES tOEH tAS tDS tAH tDH vpp_drop
 *                                                            2716_program            2716_write_*
 *   Verify (CE L, OE L, Vpp 25 or 5)
 *                              p.2 T1, p.5       vpp_level   2716_program            -
 *   Program inhibit (CE L, OE H, Vpp 25)
 *                              p.2 T1            (no pulse)  2716_program_inhibit    2716_write_*
 *   No identifier              p.2 T1            no_id       2716_has_no_identifier  -
 *   Absolute maximum           p.3               vpp_abs (26.5 V) a9_abs (6 V)
 *
 * 2732A (Intel, 24-pin, VPP on OE)
 *   Read                       p.4 T1, p.2       tACC        2732a_read              -
 *   Program (CE L pulse, OE/Vpp 21 V)
 *                              p.4, p.6          tPW tVPS(tOES) tVPH(tOEH) tAS tDS tDH
 *                                                            2732a_program           2732a_write_*
 *   Verify (OE/Vpp and CE L)   p.5               verify_g tVR
 *   Program inhibit (CE H)     p.4 T1            (no pulse)  2732a_program           2732a_write_*
 *   inteligent Identifier      p.4 T1, p.5       id_lines a9_level
 *                                                            2732a_identifier        -
 *   Absolute maximum           p.2, p.4          vpp_abs (22 V) a9_abs (13.5 V)
 *
 * W27C512 (Winbond, 28-pin, VPP on OE, electrically erasable)
 *   Read                       p.3, p.6          tACC        w27c512_read            all writes
 *   Program (CE L, OE/VPP 12 V)
 *                              p.2, p.6-7        tPW tVPS(TOES) tVPH(TOEH) tAS tDS tDH tVS
 *                                                            w27c512_smart_programming_1
 *   Program verify             p.2, p.3          verify_g tVR
 *   Smart Programming 1 and 2  p.10, p.11        verify_between max_pulses after_verify final_check
 *                                                            w27c512_smart_programming_2
 *   Erase (OE/VPP and A9 at 14 V, A0 L, data H)
 *                              p.2, p.3, p.4, p.7 tPWE erase_pins tAHC tVPH vcc_prog(VCE)
 *                                                            w27c512_erase           w27c512_electrical_erase
 *                                                                                    w27c512_erase_breaks_only_tracked_rules
 *   Smart Erase, erase verify  p.12, p.4         max_erase erase_verify_between erase_verify
 *                                                erase_compare erase_vcc
 *                                                            w27c512_erase           w27c512_electrical_erase
 *                                                                                    w27c512_erase_at_the_datasheet_vcc
 *   Erase inhibit (CE H, VPE)  p.3               (no pulse)  w27c512_erase_inhibit   -
 *   Product identifier         p.3, p.8          id_lines a9_level
 *                                                            w27c512_identifier      -
 *   Absolute maximum           p.4               vpp_abs a9_abs (14.5 V)
 *
 * The parts below are in Memory_Datasheets/ folders 27-30. A page is a page
 * of the file of the part. The firmware tests are in test_ds_eprom_24pin.
 *
 * TMS2516 (TI, 24-pin, PD/PGM pin 18 pulsed high, VPP pin 21)
 *   Read, power down (VPP +5)  p.2, p.5          tACC vpp_level vpp_standby
 *                                                            tms2516_read            all writes
 *   Program (PD/PGM H pulse, /CS H, VPP 25 V)
 *                              p.2, p.5          tPW tOES tOEH tAS tDS tAH tDH vpp_drop
 *                                                            tms2516_program         tms2516_write*
 *   Verify, program inhibit    p.2               vpp_level   tms2516_program_inhibit tms2516_write*
 *   No identifier              p.2               no_id       tms2516_has_no_identifier -
 *   Absolute maximum           p.3               vpp_abs (28 V)
 *                                                            tms2516_vpp_above_28v   -
 *
 * TMS2532 (TI, 24-pin, A11 pin 18, PD/PGM pin 20 pulsed low, VPP pin 21)
 *   Read (PD/PGM L)            p.2, p.5          tACC        tms2532_a11_is_pin_18   - (the host refuses the row)
 *   Program (PD/PGM L pulse, VPP 25 V)
 *                              p.2, p.5          tPW tAS tDS tAH tDH vpp_drop
 *                                                            tms2532_program         -
 *   Verify (PD/PGM L at VPP 25 V)
 *                              p.2               verify_vpp  tms2532_verify_at_25v   -
 *   Program inhibit (PD/PGM H) p.2               (no pulse)  tms2532_program_inhibit -
 *
 * AM2716, MBM2716, NMC27C16 (the 2716 kind, VPP 25 V, tPW 45-55 ms)
 *   Program, verify, inhibit   AM2716 p.1, p.4; MBM2716 p.2, p.5; NMC27C16 p.5, p.7
 *                                                tPW tOES tOEH tAS tDS tAH tDH vpp_drop mode
 *                                                            am2716_program mbm2716_program nmc27c16_program
 *                                                                                    am2716_write* mbm2716_write*
 *                                                                                    nmc27c16_write*
 *   VPP switched with OE and CE high
 *                              AM2716 p.4 note 2, MBM2716 p.5 note 2
 *                                                vpp_switch  am2716_vpp_switched_with_oe_and_ce_high
 *   Read with VPP 0-VCC+0.6 V  MBM2716 p.2       vpp_level   mbm2716_read_with_vpp_at_vss
 *   Absolute maximum           AM2716 p.2, MBM2716 p.2, NMC27C16 p.3
 *                                                vpp_abs a9_abs
 *                                                            nmc27c16_vpp_above_26_5v
 *
 * NMC27C16B (National, CE/PGM pulsed high, VPP 12.5-13 V, VCC 6.25 V)
 *   Fast programming           p.5-7             tPW vcc_prog verify_between max_pulses (25)
 *                                                            nmc27c16b_fast_programming
 *                                                                                    nmc27c16b_write*
 *   Final check at 5 V         p.6               final_check final_vcc
 *                                                            nmc27c16b_no_final_check nmc27c16b_write
 *   Program at VCC 5 V         p.5               vcc_prog (HARDWARE)
 *                                                            nmc27c16b_program_at_5v_is_a_hardware_limit
 *                                                                                    nmc27c16b_write_at_the_datasheet_vcc
 *   Identifier (8F 80)         p.8               id_lines a9_level
 *                                                            nmc27c16b_identifier    -
 *
 * AM2716B, AM2732B (AMD, VPP 12-13.3 V)
 *   Interactive programming    p.5, p.11-12      tPW verify_between max_pulses (15) overprogram tOPW
 *                                                            am2716b_interactive_programming
 *                                                            am2732b_interactive_programming
 *                                                                                    am2716b_write* am2732b_write*
 *   Overprogram pulse          p.12              overprogram tOPW (1.9-55 ms)
 *                                                            am2716b_no_overprogram_pulse
 *                                                            am2716b_overprogram_pulse_of_1ms
 *   Pulse limit                p.5               max_pulses  am2732b_sixteen_pulses  -
 *   Identifier (01 86, 01 07)  p.5, p.12         id_lines a9_level
 *                                                            am2716b_identifier am2732b_identifier
 *
 * 2732, ETC2732, M2732A, MBM2732, TMS2732A (the 2732 kind, /CE low pulse,
 * OE/VPP pin 20)
 *   Program, verify, inhibit   2732 p.6; ETC2732 p.5, p.8; M2732A p.3, p.6;
 *                              MBM2732 p.5-7; TMS2732A p.2, p.5
 *                                                tPW tVPS tVPH tAS tDS tDH verify_g tVR mode
 *                                                            2732_program etc2732_program m2732a_program
 *                                                            mbm2732_program tms2732a_program
 *                                                                                    2732_write etc2732_write*
 *                                                                                    m2732a_write* mbm2732_write*
 *                                                                                    tms2732a_write*
 *   tPW upper limit            2732 p.6 (55 ms), TMS2732A p.5 (9-11 ms)
 *                                                tPW         2732_pulse_longer_than_55ms
 *                                                            tms2732a_pulse_of_50ms
 *   Verify after VPP falls     ETC2732 p.8       tVR         etc2732_verify_too_soon_after_vpp
 *   VPP switched with CE low   MBM2732 p.6 note 2 vpp_switch mbm2732_vpp_switched_with_ce_low
 *   tAH with VPP held          MBM2732 p.7       tAH         mbm2732_address_hold_with_vpp_held
 *   VPP level                  M2732A p.6        vpp_abs     m2732a_vpp_of_25v
 *
 * NMC27C32B (National, /CE low pulse, OE/VPP 12.5-13 V, VCC 6.25 V)
 *   Fast programming           p.5-7             tPW vcc_prog verify_between max_pulses (25)
 *                                                            nmc27c32b_fast_programming
 *                                                                                    nmc27c32b_write*
 *   Final check at 5 V         p.6               final_check final_vcc
 *                                                            nmc27c32b_no_final_check -
 *   Program at VCC 5 V         p.5               vcc_prog (HARDWARE)
 *                                                            -                       nmc27c32b_write_at_the_datasheet_vcc
 *   Identifier (8F 01)         p.8               id_lines a9_level
 *                                                            nmc27c32b_identifier    -
 *
 * TMS2716 (TI, three supplies: tms2716.h, not an EpromSpec)
 *   Supplies VBB -5, VDD +12   p.1, p.3          supplies (HARDWARE) vbb_positive
 *                                                            tms2716_read_records_the_supplies
 *                                                            tms2716_vpp_rail_on_vbb tms2716_write*
 *   Program levels             p.2, p.3          program_levels (HARDWARE)
 *                                                            tms2716_data_driven     tms2716_write
 *
 * Memory_Datasheets/ folders 18, 20, 21, 23, 24, 26. The self-tests are in
 * test_ds_models/eprom27c.cpp. Every part also has the reference tests
 * <part>_algorithm, _read, _program_inhibit, _no_final_check,
 * _two_pulses_without_a_verify, _vpp_above_its_absolute_maximum and
 * _program_at_5v_is_a_hardware_limit (rules final_check verify_between
 * vpp_abs vcc_prog), and the firmware tests <part>_write and
 * <part>_write_at_the_datasheet_vcc.
 *
 * AM27C256 (AMD, 28-pin, the 27256 kind: VPP pin 1, no /PGM)
 *   Read (VPP X)               p.6, p.10         tACC        am27c256_read           all writes
 *   Program (CE# pulse, OE# H) p.5, p.6          tPW (no range given) mode
 *                                                            am27c256_algorithm      am27c256_write
 *   CE# and OE# low, VPP on    p.6               (a read, no pulse)
 *                                                            am27c256_read_with_vpp_on_programs_nothing
 *   Verify (CE# H, OE# L, VPP) p.5, p.6          verify_mode am27c256_algorithm      am27c256_write
 *   Flashrite (no pulse limit) p.5               verify_between final_check
 *                                                            am27c256_no_pulse_limit_in_the_datasheet
 *   Identifier (01h 10h)       p.5, p.6          id_lines a9_level
 *                                                            am27c256_identifier     am27c256_check_chip_id
 *
 * AM27C128, AM27C64, AM27C020 (AMD, /PGM, the overlap of CE# and PGM# low)
 *   Program (OE# X: 128, 64)   20/AM27C64 p.5, p.6 tPW tVCS mode
 *                                                            am27c64_pulse_on_ce_with_pgm_low
 *                                                            am27c64_pulse_with_oe_low
 *                                                                                    am27c64_write am27c128_write
 *                                                                                    am27c020_write
 *   Verify (PGM# H, VPP)       p.5, p.6          verify_mode read_pgm
 *   Identifier (16h, 15h, 97h) p.5, p.6          id_lines (A13 X on the AM27C128) a9_level
 *                                                            am27c128_identifier_with_a13_high
 *                                                            am27c128_identifier_with_a12_high
 *                                                            am27c64_identifier am27c020_identifier
 *                                                                                    <part>_check_chip_id
 *
 * AM27C080 (AMD, 32-pin, OE/VPP pin 24, A19 on pin 1)
 *   Program, verify (G at VIL) p.6, p.7          tPW tVPH verify_g mode
 *                                                            am27c080_algorithm      am27c080_write
 *   Identifier (01h 1Ch)       p.6, p.7          id_lines a9_level
 *                                                            am27c080_identifier     am27c080_check_chip_id
 *
 * M27C256B (ST, the 27256 kind, PRESTO II)
 *   Read (VPP = VCC)           p.11 T2           vpp_level (also VPP = VCC at 6 V)
 *                                                            m27c256b_read_with_vpp_at_vcc_6v
 *                                                            m27c256b_read_with_vpp_at_3v
 *   Program (/E pulse, /G H)   p.18 T11          tPW tAS tDS tDH tVPS tVCS
 *                                                            m27c256b_pulse_right_after_vcc
 *                                                                                    m27c256b_write
 *   Verify (/E H, /G L, VPP)   p.10, p.11 T2     verify_ce verify_mode tQXGL
 *                                                            m27c256b_verify_with_e_low
 *                                                            m27c256b_g_low_right_after_the_data
 *   PRESTO II (25, 6 V, 4.2 V) p.10 F4           max_pulses final_check final_vcc
 *                                                            m27c256b_pulse_limit    m27c256b_write
 *   Identifier (20h 8Dh)       p.10, p.11 T3     id_lines id_vpp a9_level
 *                                                            m27c256b_identifier m27c256b_identifier_with_vpp_not_at_vcc
 *                                                                                    m27c256b_check_chip_id
 *                                                                                    m27c256b_2_check_chip_id
 *
 * M27C801 (ST, 32-pin, G/VPP pin 24, A19 on pin 1, PRESTO IIB)
 *   Program (/E pulse 50 us)   p.8 T11, p.9 F8   tPW tVPS tVPH tVR tVCS
 *                                                            m27c801_algorithm       m27c801_write
 *   MARGIN MODE                p.7 T10, p.8 F6   margin margin_reset tA9HVPH tVPHEL tEXVPX tVPXA9X
 *                                                            m27c801_program_without_margin_mode
 *                                                            m27c801_margin_mode_not_reset
 *   Pulse limit 25             p.9 F8            max_pulses  m27c801_pulse_limit     -
 *   Identifier (20h 42h)       p.10              id_lines a9_level
 *                                                            m27c801_identifier      m27c801_check_chip_id
 *
 * MX27C1000A (Macronix, /PGM, overlap), MX27C4000A (the 27256 kind, 32-pin)
 *   Read (VPP = VCC)           p.3               vpp_level   mx27c1000a_read         <part>_write
 *   Program (10-50 us)         p.7               tPW tCES (on /PGM only) tOES tVCS
 *                                                            mx27c1000a_pulse_of_100us
 *                                                            mx27c1000a_pgm_too_soon_after_ce
 *                                                            mx27c4000a_oe_high_too_late
 *   Fast programming (25)      p.4 F1            max_pulses final_check
 *                                                            mx27c1000a_pulse_limit mx27c4000a_pulse_limit
 *   Identifier (C2h CAh, C0h)  p.2, p.3          id_lines id_vpp a9_level
 *                                                            mx27c1000a_identifier mx27c4000a_identifier
 *                                                                                    <part>_check_chip_id
 *
 * 2764, 27128 (Intel, NMOS, VPP 21 V), uPD2764 (NEC)
 *   Read (PGM H, VPP = VCC)    2764 p.6 T1       read_pgm vpp_level
 *                                                            i2764_read              -
 *   Standard programming (50 ms, VCC 5 V)
 *                              2764 p.4, p.6     vcc_prog vcc_verify (std_vcc)
 *                                                            2764_standard_programming
 *                                                            2764_standard_pulse_at_6v
 *                                                            2764_standard_verify_at_6v
 *   inteligent Programming (1 ms, 15, 4X ms, VCC 6 V)
 *                              2764 p.7 F3, p.8  tPW tCES tVCS overprogram tOPW max_pulses
 *                                                            2764_overprogram_after_15_pulses
 *                                                            2764_overprogram_of_4ms_after_15_pulses
 *                                                            2764_device_failed_after_the_overprogram_pulse
 *                                                            2764_no_overprogram_pulse
 *                                                            2764_ce_rises_before_pgm
 *                                                            2764_pulse_right_after_vcc
 *                                                                                    2764_write_at_21v_*
 *   VCC with or before VPP     2764 p.2 note 1   vcc_seq     2764_vpp_before_vcc
 *                              uPD2764: no note  upd2764_vpp_before_vcc_has_no_rule_in_the_datasheet
 *   Identifier (89h 02h)       2764 p.10         id_lines id_vpp a9_level a9_abs
 *                                                            2764_identifier         2764_check_chip_id
 *   No identifier              uPD2764 p.1       no_id a9_abs
 *                                                            upd2764_has_no_identifier
 */

#pragma once

#include "eprom27.h"

namespace ds {

/* M27C512.pdf (ST, Rev 3, May 2007). */
inline const EpromSpec& m27c512() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "M27C512";
        e.size = 0x10000;
        e.kind = CE_LOW;
        e.vpp_on_oe = true;
        e.cite_modes = "M27C512.pdf p.5 Table 3";
        e.cite_flow = "M27C512.pdf p.7 Figure 4";
        e.cite_dc = "M27C512.pdf p.14 Table 11";
        e.cite_ac = "M27C512.pdf p.16 Table 13";
        e.cite_abs = "M27C512.pdf p.10 Table 5";
        e.cite_read = "M27C512.pdf p.13 Table 10";
        e.cite_vcc_seq = "M27C512.pdf p.16 Table 13 note 2";
        e.cite_id = "M27C512.pdf p.8 2.9";
        e.cite_verify = "M27C512.pdf p.8 2.8";
        e.vpp = {12500, 13000};          /* Table 11: VPP = 12.75 V +- 0.25 V */
        e.vpp_abs_max_mv = 14000;        /* Table 5: VPP -2 to 14 V */
        e.vcc_read = {4500, 5500};       /* p.1: 5 V +- 10 % in read */
        e.vcc_prog = {6000, 6500};       /* Table 11: VCC = 6.25 V +- 0.25 V */
        e.vid = {11500, 12500};          /* Table 11: VID 11.5-12.5 V */
        e.a9_abs_max_mv = 13500;         /* Table 5: VA9 -2 to 13.5 V */
        e.vih_max_mv = 6000;             /* Table 8: VIH max VCC + 1 */
        e.tpw_min_us = 95;               /* Table 13: tELEH 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* tAVEL */
        e.t_ds_us = 2;                   /* tQVEL */
        e.t_ah_us = 0;                   /* tEHAX */
        e.t_dh_us = 2;                   /* tEHQX */
        e.t_vps_us = 2;                  /* tVPHEL */
        e.t_vph_us = 2;                  /* tEHVPX */
        e.t_vr_us = 2;                   /* tVPLEL */
        e.t_acc_us = 1;                  /* Table 10: tAVQV 150 ns max (-15) */
        e.max_pulses = 25;               /* Figure 4: ++n = 25 -> FAIL */
        e.margin_mode = true;            /* Figure 4: SET / RESET MARGIN MODE */
        e.cite_margin = "M27C512.pdf p.14 Table 12, p.15 Figure 8";
        e.margin_select_bit = 8;         /* Figure 8: A8 high (note 1: 5 V) */
        e.margin_set_bit = 10;           /* Figure 8: A10 high SET, low RESET */
        e.t_a9h_vph_us = 2;              /* Table 12: tA9HVPH */
        e.t_vph_el_us = 2;               /* tVPHEL */
        e.t_a10_eh_us = 1;               /* tA10HEH, tA10LEH */
        e.t_exa10x_us = 1;               /* tEXA10X */
        e.t_exvpx_us = 2;                /* tEXVPX */
        e.t_vpxa9x_us = 2;               /* tVPXA9X */
        e.final_vcc1_mv = 6000;          /* Figure 4: CHECK ALL BYTES at VCC 6 V */
        e.final_vcc2_mv = 4200;          /* and at VCC 4.2 V */
        e.id_other_lines_low = true;     /* 2.9: all other address lines at VIL */
        e.manufacturer_id = 0x20;        /* p.5 Table 4 */
        e.device_id = 0x3D;
        return e;
    }();
    return s;
}

/* M27C1001.pdf (ST). */
inline const EpromSpec& m27c1001() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "M27C1001";
        e.size = 0x20000;
        e.kind = PGM_LOW;
        e.vpp_on_oe = false;
        e.cite_modes = "M27C1001.pdf p.8 Table 2";
        e.cite_flow = "M27C1001.pdf p.10 Figure 5";
        e.cite_dc = "M27C1001.pdf p.13 Table 6";
        e.cite_ac = "M27C1001.pdf p.17 Table 11";
        e.cite_abs = "M27C1001.pdf p.12 Table 4";
        e.cite_read = "M27C1001.pdf p.16 Table 10";
        e.cite_vcc_seq = "M27C1001.pdf p.17 Table 11 note 1";
        e.cite_id = "M27C1001.pdf p.10 2.9";
        e.cite_verify = "M27C1001.pdf p.10 2.8";
        e.vpp = {12500, 13000};          /* Table 6: VPP = 12.75 V +- 0.25 V */
        e.vpp_read = {4500, 5500};       /* Table 2: VPP = VCC in read */
        e.vpp_read_vss_ok = true;        /* Table 2: "VCC or VSS" */
        e.vpp_abs_max_mv = 14000;        /* Table 4 */
        e.vcc_read = {4500, 5500};
        e.vcc_prog = {6000, 6500};       /* Table 6: VCC = 6.25 V +- 0.25 V */
        e.vid = {11500, 12500};          /* Table 6 */
        e.a9_abs_max_mv = 13500;         /* Table 4 */
        e.vih_max_mv = 6000;             /* Table 5: VIH max VCC + 1 */
        e.tpw_min_us = 95;               /* Table 11: tPLPH 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* tAVPL */
        e.t_ds_us = 2;                   /* tQVPL */
        e.t_ah_us = 0;
        e.t_dh_us = 2;                   /* tPHQX */
        e.t_vps_us = 2;                  /* tVPHPL */
        e.t_ces_us = 2;                  /* tELPL */
        e.t_acc_us = 1;                  /* Table 10: tAVQV 120 ns max */
        e.max_pulses = 25;               /* Figure 5 */
        e.verify_with_vpp = true;        /* 2.8: verify with VPP at 12.75 V, P at VIH */
        e.final_vcc1_mv = 6000;          /* Figure 5: CHECK ALL BYTES at 6 V and 4.2 V */
        e.final_vcc2_mv = 4200;
        e.id_other_lines_low = true;     /* 2.9 */
        e.id_vpp_at_vcc = true;          /* 2.9: VPP = VCC = 5 V */
        e.manufacturer_id = 0x20;        /* p.11 Table 3 */
        e.device_id = 0x05;
        return e;
    }();
    return s;
}

/* 2764A.pdf (Intel handbook extract). */
inline const EpromSpec& i2764a() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "2764A";
        e.size = 0x2000;
        e.kind = PGM_LOW;
        e.vpp_on_oe = false;
        e.cite_modes = "2764A.pdf p.4 Table 1";
        e.cite_flow = "2764A.pdf p.5, p.6 Figure 3";
        e.cite_dc = "2764A.pdf p.7";
        e.cite_ac = "2764A.pdf p.8, p.9 waveforms";
        e.cite_abs = "2764A.pdf p.2, p.4 Caution";
        e.cite_read = "2764A.pdf p.2";
        e.cite_vcc_seq = "2764A.pdf p.7 note 1";
        e.cite_id = "2764A.pdf p.5";
        e.cite_verify = "2764A.pdf p.5";
        e.vpp = {12000, 13000};          /* p.7: Vpp = 12.5 V +- 0.5 V */
        e.vpp_read = {4500, 5500};       /* Table 1: Vpp = Vcc in read (Vcc 5 V +- 10 %) */
        e.vpp_abs_max_mv = 14000;        /* p.2 and p.4: 14 V on pin 1 */
        e.vcc_read = {4500, 5500};
        e.vcc_prog = {5750, 6250};       /* p.7: Vcc = 6.0 V +- 0.25 V */
        e.vid = {11500, 12500};          /* p.7: VID 11.5-12.5 V */
        e.a9_abs_max_mv = 13500;         /* p.2: pin 24 +13.5 V */
        e.vih_max_mv = 6000;             /* p.2: VIH max Vcc + 1 */
        e.tpw_min_us = 950;              /* p.8: tPW 0.95-1.05 ms */
        e.tpw_max_us = 1050;
        e.t_as_us = 2;                   /* tAS */
        e.t_ds_us = 2;                   /* tDS */
        e.t_ah_us = 0;                   /* tAH */
        e.t_dh_us = 2;                   /* tDH */
        e.t_vps_us = 2;                  /* tVPS */
        e.t_oes_us = 2;                  /* tOES */
        e.t_ces_us = 2;                  /* p.9: CE low before the PGM pulse */
        e.t_acc_us = 1;                  /* p.2: tACC 450 ns max */
        e.max_pulses = 25;               /* p.5: up to 25 initial pulses */
        e.verify_with_vpp = true;        /* p.5: verify with PGM at VIH and Vpp at 12.5 V */
        e.read_needs_pgm_high = true;    /* Table 1: Read with PGM at VIH */
        e.overprogram_factor = 3;        /* p.5: one pulse of 3X ms */
        e.final_vcc1_mv = 5000;          /* Figure 3: Vcc = Vpp = 5 V, verify all bytes */
        e.id_other_lines_low = true;     /* p.5 */
        e.id_vpp_at_vcc = true;          /* Table 1: Vpp = Vcc */
        e.manufacturer_id = 0x89;        /* p.5 */
        e.device_id = 0x08;
        return e;
    }();
    return s;
}

/* 2716.pdf (Intel handbook extract). */
inline const EpromSpec& i2716() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "2716";
        e.size = 0x800;
        e.kind = CE_HIGH;
        e.vpp_on_oe = false;
        e.cite_modes = "2716.pdf p.2 Table 1";
        e.cite_flow = "2716.pdf p.2 Programming";
        e.cite_dc = "2716.pdf p.6";
        e.cite_ac = "2716.pdf p.6 A.C. Programming";
        e.cite_abs = "2716.pdf p.3";
        e.cite_read = "2716.pdf p.3";
        e.cite_vcc_seq = "2716.pdf p.6 note 1";
        e.cite_id = "2716.pdf p.2 Table 1";
        e.cite_verify = "2716.pdf p.5 Verify";
        e.vpp = {24000, 26000};          /* p.6: Vpp = 25 V +- 1 V */
        e.vpp_read = {4750, 5250};       /* p.2: Vpp at +5 V in read (Vcc 5 V +- 5 %) */
        e.vpp_abs_max_mv = 26500;        /* p.3: +26.5 V during program */
        e.vcc_read = {4750, 5250};
        e.vcc_prog = {4750, 5250};       /* p.6: Vcc = 5 V +- 5 % */
        e.vid = {0, 0};                  /* no identifier */
        e.a9_abs_max_mv = 6000;          /* p.3: all inputs +6 V */
        e.vih_max_mv = 6000;             /* p.3: VIH max Vcc + 1 */
        e.tpw_min_us = 45000;            /* p.6: tPW 45-55 ms */
        e.tpw_max_us = 55000;
        e.t_as_us = 2;
        e.t_ds_us = 2;
        e.t_ah_us = 2;
        e.t_dh_us = 2;
        e.t_oes_us = 2;
        e.t_oeh_us = 2;
        e.t_acc_us = 1;                  /* p.3: tCE 650 ns max */
        e.max_pulses = 0;                /* p.2: one pulse per location, no algorithm */
        e.vpp_5v_outside_program = true; /* p.2: Vpp +5 V in the other three modes */
        return e;
    }();
    return s;
}

/* 2732A.pdf (Intel handbook extract). */
inline const EpromSpec& i2732a() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "2732A";
        e.size = 0x1000;
        e.kind = CE_LOW;
        e.vpp_on_oe = true;
        e.cite_modes = "2732A.pdf p.4 Table 1";
        e.cite_flow = "2732A.pdf p.4 Programming";
        e.cite_dc = "2732A.pdf p.6";
        e.cite_ac = "2732A.pdf p.6 A.C. Programming";
        e.cite_abs = "2732A.pdf p.2, p.4 CAUTION";
        e.cite_read = "2732A.pdf p.2";
        e.cite_vcc_seq = "2732A.pdf p.2 note 1";
        e.cite_id = "2732A.pdf p.5";
        e.cite_verify = "2732A.pdf p.5 Verify";
        e.vpp = {20500, 21500};          /* p.6: Vpp = 21 V +- 0.5 V */
        e.vpp_abs_max_mv = 22000;        /* p.2 and p.4: 22 V on pin 20 */
        e.vcc_read = {4750, 5250};
        e.vcc_prog = {4750, 5250};       /* p.6: Vcc = 5 V +- 5 % */
        e.vid = {11500, 12500};          /* p.6: VID 11.5-12.5 V */
        e.a9_abs_max_mv = 13500;         /* p.2: pin 22 +13.5 V */
        e.vih_max_mv = 6000;             /* p.2: VIH max Vcc + 1 */
        e.tpw_min_us = 20000;            /* p.6: tPW 20-55 ms */
        e.tpw_max_us = 55000;
        e.t_as_us = 2;
        e.t_ds_us = 2;
        e.t_ah_us = 0;
        e.t_dh_us = 2;
        e.t_vps_us = 2;                  /* tOES: OE/Vpp setup */
        e.t_vph_us = 2;                  /* tOEH: OE/Vpp hold */
        e.t_vr_us = 2;                   /* tVR */
        e.t_acc_us = 1;                  /* p.2: tACC 450 ns max */
        e.max_pulses = 0;                /* p.4: one pulse per location */
        e.id_other_lines_low = true;     /* p.5 */
        e.manufacturer_id = 0x89;        /* p.5 */
        e.device_id = 0x01;
        return e;
    }();
    return s;
}

/* W27C512.pdf (Winbond). */
inline const EpromSpec& w27c512() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "W27C512";
        e.size = 0x10000;
        e.kind = CE_LOW;
        e.vpp_on_oe = true;
        e.cite_modes = "W27C512.pdf p.3 Table of Operating Modes";
        e.cite_flow = "W27C512.pdf p.10-11 Smart Programming";
        e.cite_dc = "W27C512.pdf p.6-7 DC Programming";
        e.cite_ac = "W27C512.pdf p.7 AC Programming/Erase";
        e.cite_abs = "W27C512.pdf p.4 Absolute Maximum Ratings";
        e.cite_read = "W27C512.pdf p.6 Read AC";
        e.cite_vcc_seq = "W27C512.pdf p.7 note";
        e.cite_id = "W27C512.pdf p.3, p.8";
        e.cite_verify = "W27C512.pdf p.2 Program Verify";
        e.vpp = {11750, 12250};          /* p.7: VPP 11.75-12.25 V */
        e.vpp_abs_max_mv = 14500;        /* p.4: OE/VPP -0.5 to 14.5 V */
        e.vcc_read = {4500, 5500};
        e.vcc_prog = {4750, 5250};       /* p.7: VCP 4.75-5.25 V */
        e.vid = {11500, 12500};          /* p.7: VID 11.5-12.5 V */
        e.a9_abs_max_mv = 14500;         /* p.4: A9 -0.5 to 14.5 V */
        e.vih_max_mv = 5500;             /* p.4: other pins VCC + 0.5 */
        e.tpw_min_us = 95;               /* p.7: TPWP 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* TAS */
        e.t_ds_us = 2;                   /* TDS */
        e.t_ah_us = 0;                   /* TAH */
        e.t_dh_us = 2;                   /* TDH */
        e.t_vps_us = 2;                  /* TOES */
        e.t_vph_us = 2;                  /* TOEH */
        e.t_vr_us = 2;                   /* TVR */
        e.t_vs_us = 2;                   /* TVS */
        e.t_acc_us = 1;                  /* p.6: TACC 120 ns max */
        e.max_pulses = 25;               /* p.10-11: X = 25 */
        e.final_vcc1_mv = 5000;          /* p.10-11: compare all bytes at VCC = 5 V */
        e.id_other_lines_low = true;     /* p.8: Others = VIL */
        e.manufacturer_id = 0xDA;        /* p.3 */
        e.device_id = 0x08;
        e.vpe = {13750, 14250};          /* p.4: VPE 13.75-14.25 V on OE/VPP and A9 */
        e.vce = {4750, 5250};            /* p.4: VCE 4.75-5.25 V */
        e.tpwe_min_us = 95000;           /* p.7: TPWE 95-105 ms */
        e.tpwe_max_us = 105000;
        e.max_erase_pulses = 20;         /* p.12: Smart Erase, up to 20 pulses */
        e.t_ahc_us = 2;                  /* p.7: TAHC */
        e.erase_verify_vcc_mv = 3750;    /* p.2 and p.4: erase verify at VCC 3.75 V */
        e.erase_compare_vcc_mv = 5000;   /* p.12: Vcc = 5V, compare all bytes to FFs */
        e.cite_erase = "W27C512.pdf p.2 Erase Mode, p.12 Smart Erase";
        e.cite_erase_dc = "W27C512.pdf p.4 DC Erase Characteristics";
        return e;
    }();
    return s;
}

/* ===================================================================
 * 24-pin parts from firestarter_app/datasheets/Memory_Datasheets/. A
 * citation names the path below datasheets/. The page is the PDF page.
 * =================================================================== */

/* Memory_Datasheets/27/TMS2516.pdf (TI, December 1979, revised May 1982).
 * The JEDEC 2716 pins: PD/PGM pin 18, /CS pin 20, VPP pin 21. */
inline const EpromSpec& tms2516() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "TMS2516";
        e.size = 0x800;
        e.kind = CE_HIGH;                /* p.2: PD/PGM pulsed VIL to VIH, /CS VIH */
        e.cite_modes = "Memory_Datasheets/27/TMS2516.pdf p.2";
        e.cite_flow = "Memory_Datasheets/27/TMS2516.pdf p.2";
        e.cite_dc = "Memory_Datasheets/27/TMS2516.pdf p.4";
        e.cite_ac = "Memory_Datasheets/27/TMS2516.pdf p.5";
        e.cite_abs = "Memory_Datasheets/27/TMS2516.pdf p.3";
        e.cite_read = "Memory_Datasheets/27/TMS2516.pdf p.5";
        e.cite_vcc_seq = "Memory_Datasheets/27/TMS2516.pdf p.4 note 2";
        e.cite_id = "Memory_Datasheets/27/TMS2516.pdf p.2";
        e.cite_verify = "Memory_Datasheets/27/TMS2516.pdf p.2, p.3";
        e.vpp = {24000, 26000};          /* p.4 note 3: 25 V +- 1 V */
        e.vpp_read = {4750, 5250};       /* p.4: VPP = VCC */
        e.vpp_abs_max_mv = 28000;        /* p.3: -0.3 to 28 V */
        e.vcc_read = {4750, 5250};       /* p.4 */
        e.vcc_prog = {4750, 5250};
        e.vid = {0, 0};                  /* no identifier */
        e.a9_abs_max_mv = 6000;          /* p.3: all inputs -0.3 to 6 V */
        e.vih_max_mv = 6000;             /* p.4: VIH max VCC + 1 */
        e.tpw_min_us = 45000;            /* p.5: tw(PR) 45-55 ms */
        e.tpw_max_us = 55000;
        e.t_as_us = 2;                   /* p.5: tsu(A) */
        e.t_ds_us = 2;                   /* tsu(D) */
        e.t_ah_us = 2;                   /* th(A) */
        e.t_dh_us = 2;                   /* th(D) */
        e.t_oes_us = 2;                  /* tsu(CS) */
        e.t_oeh_us = 2;                  /* th(CS) */
        e.t_acc_us = 1;                  /* p.5: ta(A) 450 ns max */
        e.max_pulses = 0;                /* p.2: one 50 ms pulse per location */
        e.vpp_5v_outside_program = true; /* p.2: VPP +5 V in output disable and power down */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/27/TMS2532.pdf (TI, December 1979, revised May 1982).
 * Not the JEDEC 2732: A11 pin 18, PD/PGM pin 20, VPP pin 21, no chip
 * select (p.6). The shield drives pin 18 as /CE and pin 20 as /OE, so the
 * model takes A11 from the /CE line and PD/PGM from the /OE line. */
inline const EpromSpec& tms2532() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "TMS2532";
        e.size = 0x1000;
        e.kind = PD_LOW;                 /* p.2: PD/PGM pulsed VIH to VIL, VPP 25 V */
        e.a11_on_ce_line = true;
        e.cite_modes = "Memory_Datasheets/27/TMS2532.pdf p.2";
        e.cite_flow = "Memory_Datasheets/27/TMS2532.pdf p.2";
        e.cite_dc = "Memory_Datasheets/27/TMS2532.pdf p.4";
        e.cite_ac = "Memory_Datasheets/27/TMS2532.pdf p.5";
        e.cite_abs = "Memory_Datasheets/27/TMS2532.pdf p.3";
        e.cite_read = "Memory_Datasheets/27/TMS2532.pdf p.5";
        e.cite_vcc_seq = "Memory_Datasheets/27/TMS2532.pdf p.4 note 2";
        e.cite_id = "Memory_Datasheets/27/TMS2532.pdf p.2";
        e.cite_verify = "Memory_Datasheets/27/TMS2532.pdf p.2";
        e.vpp = {24000, 26000};          /* p.4 note 3: 25 V +- 1 V */
        e.vpp_read = {4750, 5250};       /* p.4: VPP = VCC */
        e.vpp_abs_max_mv = 28000;        /* p.3 */
        e.vcc_read = {4750, 5250};
        e.vcc_prog = {4750, 5250};
        e.vid = {0, 0};
        e.a9_abs_max_mv = 6000;          /* p.3: all inputs 6 V */
        e.vih_max_mv = 6000;             /* p.4: VCC + 1 */
        e.tpw_min_us = 45000;            /* p.5: tw(PR) 45-55 ms */
        e.tpw_max_us = 55000;
        e.t_as_us = 2;                   /* p.5: tsu(A), tsu(D), th(A), th(D) */
        e.t_ds_us = 2;
        e.t_ah_us = 2;
        e.t_dh_us = 2;
        e.t_acc_us = 1;                  /* p.5: 450 ns max */
        e.max_pulses = 0;                /* p.2: one 50 ms pulse per location */
        return e;
    }();
    return s;
}

/* The 2716 kind from other makers: CE/PGM pin 18 pulsed high for 50 ms with
 * /OE (pin 20) high, VPP 25 V on pin 21. */
inline EpromSpec nmos2716(const char* part) {
    EpromSpec e{};
    e.part = part;
    e.size = 0x800;
    e.kind = CE_HIGH;
    e.vpp = {24000, 26000};
    e.vpp_read = {4750, 5250};
    e.vpp_abs_max_mv = 26500;
    e.vcc_read = {4750, 5250};
    e.vcc_prog = {4750, 5250};
    e.vid = {0, 0};
    e.vih_max_mv = 6000;
    e.tpw_min_us = 45000;
    e.tpw_max_us = 55000;
    e.t_as_us = 2;
    e.t_ds_us = 2;
    e.t_ah_us = 2;
    e.t_dh_us = 2;
    e.t_oes_us = 2;
    e.t_oeh_us = 2;
    e.t_acc_us = 1;
    e.max_pulses = 0;
    e.vpp_5v_outside_program = true;
    return e;
}

/* Memory_Datasheets/29/AM2716.pdf (AMD, no date). */
inline const EpromSpec& am2716() {
    static EpromSpec s = [] {
        EpromSpec e = nmos2716("AM2716");
        e.cite_modes = "Memory_Datasheets/29/AM2716.pdf p.1";     /* MODE SELECTION */
        e.cite_flow = "Memory_Datasheets/29/AM2716.pdf p.5";
        e.cite_dc = "Memory_Datasheets/29/AM2716.pdf p.4";        /* VPP 25 V +- 1 V, VCC 5 V +- 5 % */
        e.cite_ac = "Memory_Datasheets/29/AM2716.pdf p.4";        /* tPW 45-55 ms, 2 us setups and holds */
        e.cite_abs = "Memory_Datasheets/29/AM2716.pdf p.2";       /* VPP +26.5 V, inputs +6 V */
        e.cite_read = "Memory_Datasheets/29/AM2716.pdf p.2";
        e.cite_vcc_seq = "Memory_Datasheets/29/AM2716.pdf p.2 note 1";
        e.cite_id = "Memory_Datasheets/29/AM2716.pdf p.1";
        e.cite_verify = "Memory_Datasheets/29/AM2716.pdf p.5";
        e.a9_abs_max_mv = 6000;
        e.vpp_switch = VPP_SWITCH_OE_CE_HIGH; /* p.4 note 2 */
        e.cite_vpp_switch = "Memory_Datasheets/29/AM2716.pdf p.4 note 2";
        return e;
    }();
    return s;
}

/* Memory_Datasheets/29/MBM2716.pdf (Fujitsu, no date). */
inline const EpromSpec& mbm2716() {
    static EpromSpec s = [] {
        EpromSpec e = nmos2716("MBM2716");
        e.cite_modes = "Memory_Datasheets/29/MBM2716.pdf p.2";    /* FUNCTIONS AND PIN CONNECTIONS */
        e.cite_flow = "Memory_Datasheets/29/MBM2716.pdf p.4";
        e.cite_dc = "Memory_Datasheets/29/MBM2716.pdf p.5";
        e.cite_ac = "Memory_Datasheets/29/MBM2716.pdf p.5";
        e.cite_abs = "Memory_Datasheets/29/MBM2716.pdf p.2";      /* VPP 26.5 V, inputs 7 V */
        e.cite_read = "Memory_Datasheets/29/MBM2716.pdf p.3";
        e.cite_vcc_seq = "Memory_Datasheets/29/MBM2716.pdf p.2 note 1";
        e.cite_id = "Memory_Datasheets/29/MBM2716.pdf p.2";
        e.cite_verify = "Memory_Datasheets/29/MBM2716.pdf p.2";
        e.vpp_read = {0, 5850};          /* p.2: VPP 0.0-VCC+0.6 V in read */
        e.a9_abs_max_mv = 7000;
        e.vpp_switch = VPP_SWITCH_OE_CE_HIGH; /* p.5 note 2 */
        e.cite_vpp_switch = "Memory_Datasheets/29/MBM2716.pdf p.5 note 2";
        return e;
    }();
    return s;
}

/* Memory_Datasheets/29/NMC27C16.pdf (National, no date). */
inline const EpromSpec& nmc27c16() {
    static EpromSpec s = [] {
        EpromSpec e = nmos2716("NMC27C16");
        e.cite_modes = "Memory_Datasheets/29/NMC27C16.pdf p.7";   /* Table I */
        e.cite_flow = "Memory_Datasheets/29/NMC27C16.pdf p.6";
        e.cite_dc = "Memory_Datasheets/29/NMC27C16.pdf p.5";
        e.cite_ac = "Memory_Datasheets/29/NMC27C16.pdf p.5";
        e.cite_abs = "Memory_Datasheets/29/NMC27C16.pdf p.3";     /* VPP 26.5 V, inputs 6.5 V */
        e.cite_read = "Memory_Datasheets/29/NMC27C16.pdf p.3";
        e.cite_vcc_seq = "Memory_Datasheets/29/NMC27C16.pdf p.6 note 2";
        e.cite_id = "Memory_Datasheets/29/NMC27C16.pdf p.7";
        e.cite_verify = "Memory_Datasheets/29/NMC27C16.pdf p.7";
        e.a9_abs_max_mv = 6500;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/29/NMC27C16B.pdf (National, December 1993). The fast
 * algorithm at VPP 12.75 V and VCC 6.25 V. The p.7 text allows up to 25
 * pulses; Figure 1 on p.6 fails at X = 5. The model takes the 25 of the
 * text: a rule must not be stricter than the datasheet. */
inline const EpromSpec& nmc27c16b() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "NMC27C16B";
        e.size = 0x800;
        e.kind = CE_HIGH;                /* p.7 Table I: Program CE/PGM VIH, OE VIH */
        e.cite_modes = "Memory_Datasheets/29/NMC27C16B.pdf p.7";
        e.cite_flow = "Memory_Datasheets/29/NMC27C16B.pdf p.6, p.7";
        e.cite_dc = "Memory_Datasheets/29/NMC27C16B.pdf p.5";
        e.cite_ac = "Memory_Datasheets/29/NMC27C16B.pdf p.5";
        e.cite_abs = "Memory_Datasheets/29/NMC27C16B.pdf p.3";
        e.cite_read = "Memory_Datasheets/29/NMC27C16B.pdf p.3";
        e.cite_vcc_seq = "Memory_Datasheets/29/NMC27C16B.pdf p.5 note 2";
        e.cite_id = "Memory_Datasheets/29/NMC27C16B.pdf p.8";
        e.cite_verify = "Memory_Datasheets/29/NMC27C16B.pdf p.8";
        e.vpp = {12500, 13000};          /* p.5: 12.5-13.0 V */
        e.vpp_read = {4750, 5250};       /* p.7: VPP = VCC */
        e.vpp_abs_max_mv = 14000;        /* p.3: VPP and A9 +14.0 V */
        e.vcc_read = {4750, 5250};
        e.vcc_prog = {6000, 6500};       /* p.5: VCC 6.0-6.5 V */
        e.vid = {11500, 12500};          /* p.8: 12.0 V +- 0.5 V */
        e.a9_abs_max_mv = 14000;
        e.vih_max_mv = 6000;
        e.tpw_min_us = 95;               /* p.5: 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 1;                   /* p.5 */
        e.t_ds_us = 1;
        e.t_ah_us = 0;
        e.t_dh_us = 1;
        e.t_oes_us = 1;
        e.t_vps_us = 1;
        e.t_acc_us = 1;
        e.max_pulses = 25;               /* p.7 text */
        e.final_vcc1_mv = 5000;          /* p.6: VCC = VPP = 5 V, verify all bytes */
        e.vpp_5v_outside_program = true; /* p.7: VPP at VCC in the other modes */
        e.id_other_lines_low = true;     /* p.8 */
        e.manufacturer_id = 0x8F;        /* p.8 Table III */
        e.device_id = 0x80;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/29/AM2716B-AM2732B.pdf (AMD, May 1986). Two conflicts in
 * the document, and the choice of the model:
 *   - the Am2716B pulse: the p.13 waveform and the p.5 sentence "a LOW-level
 *     CE/PGM input inhibits" give an active-high pulse with OE high; the p.5
 *     general sentence and the p.6 Table 1 Program row give LOW. Table 1
 *     then has the same levels for Program and Program Inhibit. The model
 *     takes the active-high pulse.
 *   - VCC while programming: 6.0 V (p.5, p.12) or 5.0 V (p.11 flowchart).
 *     The model accepts both (4.75-6.25 V).
 * tAH is 2 us in the p.12 table and 0 in the p.13 waveform: the model takes
 * 0. */
inline const EpromSpec& am2716b() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "AM2716B";
        e.size = 0x800;
        e.kind = CE_HIGH;
        e.cite_modes = "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.6";
        e.cite_flow = "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.5, p.11";
        e.cite_dc = "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.12 note 1";
        e.cite_ac = "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.12";
        e.cite_abs = "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.7";
        e.cite_read = "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.9";
        e.cite_vcc_seq = "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.12 note 2";
        e.cite_id = "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.5, p.12";
        e.cite_verify = "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.5";
        e.vpp = {12000, 13300};          /* p.12 note 1 */
        e.vpp_read = {4750, 5250};       /* p.6: VPP = VCC */
        e.vpp_abs_max_mv = 13500;        /* p.7 */
        e.vcc_read = {4500, 5500};       /* p.7: the 10 % grades */
        e.vcc_prog = {4750, 6250};
        e.vid = {11500, 12500};          /* p.12: VID */
        e.a9_abs_max_mv = 13500;         /* p.7 */
        e.vih_max_mv = 6000;
        e.tpw_min_us = 950;              /* p.12: 0.95-1.05 ms */
        e.tpw_max_us = 1050;
        e.topw_min_us = 1900;            /* p.12: tOPW 1.9-55 ms */
        e.topw_max_us = 55000;
        e.t_as_us = 2;                   /* p.12 */
        e.t_ds_us = 2;
        e.t_ah_us = 0;
        e.t_dh_us = 2;
        e.t_oes_us = 2;
        e.t_vps_us = 2;
        e.t_acc_us = 1;
        e.max_pulses = 15;               /* p.5: a maximum of 15 pulses */
        e.final_vcc1_mv = 5000;          /* p.5, p.11 */
        e.vpp_5v_outside_program = true; /* p.6: VPP = VCC in standby */
        e.id_other_lines_low = true;     /* p.5 */
        e.manufacturer_id = 0x01;        /* p.12 Table 4 */
        e.device_id = 0x86;
        return e;
    }();
    return s;
}

/* The same document: the Am2732B, CE/PGM low pulse with OE/VPP at VPP. */
inline const EpromSpec& am2732b() {
    static EpromSpec s = [] {
        EpromSpec e = am2716b();
        e.part = "AM2732B";
        e.size = 0x1000;
        e.kind = CE_LOW;                 /* p.6 Table 2 */
        e.vpp_on_oe = true;
        e.vpp_read = {0, 0};
        e.vpp_5v_outside_program = false;
        e.t_oes_us = 0;
        e.t_vps_us = 2;                  /* p.12: tOES, the OE/VPP setup */
        e.device_id = 0x07;              /* p.12 Table 4 */
        return e;
    }();
    return s;
}

/* The 2732 kind: /CE pin 18 pulsed low with OE/VPP (pin 20) at VPP. */
inline EpromSpec g2732(const char* part, Band vpp, uint16_t vpp_abs, uint16_t in_abs, uint64_t tpw_min,
                       uint64_t tpw_max) {
    EpromSpec e{};
    e.part = part;
    e.size = 0x1000;
    e.kind = CE_LOW;
    e.vpp_on_oe = true;
    e.vpp = vpp;
    e.vpp_abs_max_mv = vpp_abs;
    e.vcc_read = {4750, 5250};
    e.vcc_prog = {4750, 5250};
    e.vid = {0, 0};
    e.a9_abs_max_mv = in_abs;
    e.vih_max_mv = 6000;
    e.tpw_min_us = tpw_min;
    e.tpw_max_us = tpw_max;
    e.t_acc_us = 1;
    e.max_pulses = 0;
    return e;
}

/* Memory_Datasheets/30/2732.pdf (Intel; PDF p.1-2 are other parts). The
 * file has no programming table: p.6 refers to the PROM/ROM programming
 * instructions. It gives VPP "25V" with no tolerance, a 50 ms pulse of at
 * most 55 ms, no minimum, and no VPP absolute maximum (p.4 lists "All Input
 * or Output Voltages +6V"). The model takes exactly what the file gives:
 * VPP 25.0 V, tPW at most 55 ms, no setup or hold time, no VPP limit. */
inline const EpromSpec& i2732() {
    static EpromSpec s = [] {
        EpromSpec e = g2732("2732", {25000, 25000}, 0xFFFF, 6000, 0, 55000);
        e.cite_modes = "Memory_Datasheets/30/2732.pdf p.3, p.6";
        e.cite_flow = "Memory_Datasheets/30/2732.pdf p.6";
        e.cite_dc = "Memory_Datasheets/30/2732.pdf p.3";
        e.cite_ac = "Memory_Datasheets/30/2732.pdf p.6";
        e.cite_abs = "Memory_Datasheets/30/2732.pdf p.4";
        e.cite_read = "Memory_Datasheets/30/2732.pdf p.5";
        e.cite_vcc_seq = "Memory_Datasheets/30/2732.pdf p.6";
        e.cite_id = "Memory_Datasheets/30/2732.pdf p.3";
        e.cite_verify = "Memory_Datasheets/30/2732.pdf p.6";
        return e;
    }();
    return s;
}

/* Memory_Datasheets/30/ETC2732.pdf (SGS, June 1988). */
inline const EpromSpec& etc2732() {
    static EpromSpec s = [] {
        EpromSpec e = g2732("ETC2732", {24000, 26000}, 26500, 6000, 45000, 55000);
        e.cite_modes = "Memory_Datasheets/30/ETC2732.pdf p.2, p.5";
        e.cite_flow = "Memory_Datasheets/30/ETC2732.pdf p.5";
        e.cite_dc = "Memory_Datasheets/30/ETC2732.pdf p.8";
        e.cite_ac = "Memory_Datasheets/30/ETC2732.pdf p.8";
        e.cite_abs = "Memory_Datasheets/30/ETC2732.pdf p.2";
        e.cite_read = "Memory_Datasheets/30/ETC2732.pdf p.3";
        e.cite_vcc_seq = "Memory_Datasheets/30/ETC2732.pdf p.8 note 1";
        e.cite_id = "Memory_Datasheets/30/ETC2732.pdf p.2";
        e.cite_verify = "Memory_Datasheets/30/ETC2732.pdf p.5";
        e.t_as_us = 2;                   /* p.8 */
        e.t_ds_us = 2;
        e.t_ah_us = 0;
        e.t_dh_us = 2;
        e.t_vps_us = 2;                  /* tOES */
        e.t_vph_us = 2;                  /* tOEH */
        e.t_vr_us = 2;                   /* tVR */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/30/M2732A.pdf (ST, July 1994). */
inline const EpromSpec& m2732a() {
    static EpromSpec s = [] {
        EpromSpec e = g2732("M2732A", {20500, 21500}, 22000, 6000, 45000, 55000);
        e.cite_modes = "Memory_Datasheets/30/M2732A.pdf p.3";
        e.cite_flow = "Memory_Datasheets/30/M2732A.pdf p.3";
        e.cite_dc = "Memory_Datasheets/30/M2732A.pdf p.6";
        e.cite_ac = "Memory_Datasheets/30/M2732A.pdf p.6";
        e.cite_abs = "Memory_Datasheets/30/M2732A.pdf p.2";
        e.cite_read = "Memory_Datasheets/30/M2732A.pdf p.5";
        e.cite_vcc_seq = "Memory_Datasheets/30/M2732A.pdf p.6 note 1";
        e.cite_id = "Memory_Datasheets/30/M2732A.pdf p.3";
        e.cite_verify = "Memory_Datasheets/30/M2732A.pdf p.3";
        e.t_as_us = 2;                   /* p.6 Table 8 */
        e.t_ds_us = 2;
        e.t_ah_us = 0;
        e.t_dh_us = 2;
        e.t_vps_us = 2;                  /* tVPHEL */
        e.t_vph_us = 2;                  /* tEHVPX */
        e.t_vr_us = 2;                   /* tVPLEL */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/30/MBM2732.pdf (Fujitsu, no date). */
inline const EpromSpec& mbm2732() {
    static EpromSpec s = [] {
        EpromSpec e = g2732("MBM2732", {24000, 26000}, 26500, 7000, 45000, 55000);
        e.cite_modes = "Memory_Datasheets/30/MBM2732.pdf p.3";
        e.cite_flow = "Memory_Datasheets/30/MBM2732.pdf p.5";
        e.cite_dc = "Memory_Datasheets/30/MBM2732.pdf p.6";
        e.cite_ac = "Memory_Datasheets/30/MBM2732.pdf p.6, p.7";
        e.cite_abs = "Memory_Datasheets/30/MBM2732.pdf p.3";
        e.cite_read = "Memory_Datasheets/30/MBM2732.pdf p.4";
        e.cite_vcc_seq = "Memory_Datasheets/30/MBM2732.pdf p.6 note 1";
        e.cite_id = "Memory_Datasheets/30/MBM2732.pdf p.3";
        e.cite_verify = "Memory_Datasheets/30/MBM2732.pdf p.5";
        e.t_as_us = 2;                   /* p.6 */
        e.t_ds_us = 2;
        e.t_ah_us = 0;
        e.t_ah_vpp_held_us = 2;          /* p.7 note: waveform No. 2, tAH more than 2 us */
        e.t_dh_us = 2;
        e.t_vps_us = 2;                  /* tOES */
        e.t_vph_us = 2;                  /* tOEH */
        e.t_vr_us = 2;                   /* tVR */
        e.vpp_switch = VPP_SWITCH_CE_LOW; /* p.6 note 2 */
        e.cite_vpp_switch = "Memory_Datasheets/30/MBM2732.pdf p.6 note 2";
        return e;
    }();
    return s;
}

/* Memory_Datasheets/30/TMS2732A.pdf (TI, revised February 1988). VPP 21 V
 * like the Intel 2732A, but a 10 ms pulse (9-11 ms). */
inline const EpromSpec& tms2732a() {
    static EpromSpec s = [] {
        EpromSpec e = g2732("TMS2732A", {20500, 21500}, 22000, 7000, 9000, 11000);
        e.cite_modes = "Memory_Datasheets/30/TMS2732A.pdf p.2";
        e.cite_flow = "Memory_Datasheets/30/TMS2732A.pdf p.2";
        e.cite_dc = "Memory_Datasheets/30/TMS2732A.pdf p.5";
        e.cite_ac = "Memory_Datasheets/30/TMS2732A.pdf p.5";
        e.cite_abs = "Memory_Datasheets/30/TMS2732A.pdf p.3";
        e.cite_read = "Memory_Datasheets/30/TMS2732A.pdf p.4";
        e.cite_vcc_seq = "Memory_Datasheets/30/TMS2732A.pdf p.4 note 1";
        e.cite_id = "Memory_Datasheets/30/TMS2732A.pdf p.2";
        e.cite_verify = "Memory_Datasheets/30/TMS2732A.pdf p.2";
        e.t_as_us = 2;                   /* p.5 */
        e.t_ds_us = 2;
        e.t_ah_us = 0;
        e.t_dh_us = 2;
        e.t_vps_us = 2;                  /* tsu(VPP) */
        e.t_vph_us = 2;                  /* th(VPP) */
        e.t_vr_us = 2;                   /* trec(PG) */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/30/NMC27C32B.pdf (National, December 1996). The fast
 * algorithm: 100 us pulses with OE/VPP at 12.75 V and VCC 6.25 V, up to 25
 * (p.6 Figure 1, p.7), then a verify of all bytes at VCC 5.0 V. */
inline const EpromSpec& nmc27c32b() {
    static EpromSpec s = [] {
        EpromSpec e = g2732("NMC27C32B", {12500, 13000}, 14000, 14000, 95, 105);
        e.cite_modes = "Memory_Datasheets/30/NMC27C32B.pdf p.7";
        e.cite_flow = "Memory_Datasheets/30/NMC27C32B.pdf p.6, p.7";
        e.cite_dc = "Memory_Datasheets/30/NMC27C32B.pdf p.5";
        e.cite_ac = "Memory_Datasheets/30/NMC27C32B.pdf p.5";
        e.cite_abs = "Memory_Datasheets/30/NMC27C32B.pdf p.3";
        e.cite_read = "Memory_Datasheets/30/NMC27C32B.pdf p.3";
        e.cite_vcc_seq = "Memory_Datasheets/30/NMC27C32B.pdf p.5 note 2";
        e.cite_id = "Memory_Datasheets/30/NMC27C32B.pdf p.8";
        e.cite_verify = "Memory_Datasheets/30/NMC27C32B.pdf p.7";
        e.vcc_prog = {6000, 6500};       /* p.5 */
        e.vid = {11500, 12500};          /* p.8 */
        e.t_as_us = 1;                   /* p.5 */
        e.t_ds_us = 1;
        e.t_ah_us = 0;
        e.t_dh_us = 1;
        e.t_vps_us = 1;                  /* tOES */
        e.t_vph_us = 1;                  /* tOEH */
        e.t_vr_us = 1;                   /* tVR */
        e.max_pulses = 25;
        e.final_vcc1_mv = 5000;          /* p.6: VCC = 5.0 V, verify all bytes */
        e.id_other_lines_low = true;     /* p.8 */
        e.manufacturer_id = 0x8F;        /* p.8 */
        e.device_id = 0x01;
        return e;
    }();
    return s;
}

/* ------------------------------------------------------------------------
 * Memory_Datasheets/ folders 18, 20, 21, 23, 24 and 26. A page is a page of
 * the file of the part. The firmware tests are in the part table of
 * test_ds_eprom.
 * ------------------------------------------------------------------------ */

/* AMD Flashrite (AM27C64, AM27C128, AM27C256, AM27C020, AM27C080): the
 * datasheets give no programming AC or DC table and no flowchart. They refer
 * to the EPROM Products Data Book, which is not in the folder. The text gives
 * 100 us pulses, a verify after each pulse, VCC 6.25 V and VPP 12.75 V
 * +- 0.25 V, and the final verify at VCC = VPP = 5.25 V. The pulse width
 * range, the pulse limit and the setup and hold times are gaps: the model
 * has no rule for them (DATASHEET_TESTS.md). */
inline EpromSpec amd_flashrite(const char* part, uint32_t size, PulseKind kind, bool vpp_on_oe) {
    EpromSpec e{};
    e.part = part;
    e.size = size;
    e.kind = kind;
    e.vpp_on_oe = vpp_on_oe;
    e.vpp = {12500, 13000};          /* "12.75 V +- 0.25 V" */
    e.vpp_read = {0, 13500};         /* the read row: VPP X */
    e.vpp_abs_max_mv = 13500;        /* "A9 and VPP ... -0.6 V to 13.5 V" */
    e.vcc_read = {4500, 5500};
    e.vcc_prog = {6250, 6250};       /* "done at VCC = 6.25 V" (no tolerance given) */
    e.vid = {11500, 12500};          /* "VH = 12.0 V +- 0.5 V" */
    e.a9_abs_max_mv = 13500;
    e.vih_max_mv = 5500;             /* VIH max VCC + 0.5 V */
    e.tpw_min_us = 0;                /* "100 us" pulses, no range given */
    e.tpw_max_us = kNoMaxUs;
    e.t_acc_us = 1;
    e.max_pulses = kNoPulseLimit;    /* "until it verifies or the maximum pulses allowed is reached" */
    e.verify_with_vpp = true;        /* the verify row: VPP at the program level */
    e.final_vcc1_mv = 5250;          /* "verified at VCC = VPP = 5.25 V" */
    e.id_other_lines_low = true;
    e.manufacturer_id = 0x01;
    return e;
}

/* Memory_Datasheets/18/AM27C256.pdf (AMD, Rev J, July 1999). The 27256
 * kind: VPP on pin 1, the pulse is /CE low with /OE at VIH, the verify is
 * /CE at VIH and /OE at VIL. */
inline const EpromSpec& am27c256() {
    static EpromSpec s = [] {
        EpromSpec e = amd_flashrite("AM27C256", 0x8000, CE_LOW, false);
        e.cite_modes = "Memory_Datasheets/18/AM27C256.pdf p.6";
        e.cite_flow = "Memory_Datasheets/18/AM27C256.pdf p.5";
        e.cite_dc = "Memory_Datasheets/18/AM27C256.pdf p.5";
        e.cite_ac = "Memory_Datasheets/18/AM27C256.pdf p.5";
        e.cite_abs = "Memory_Datasheets/18/AM27C256.pdf p.7";
        e.cite_read = "Memory_Datasheets/18/AM27C256.pdf p.10";
        e.cite_vcc_seq = "Memory_Datasheets/18/AM27C256.pdf p.8 note 1";
        e.cite_id = "Memory_Datasheets/18/AM27C256.pdf p.5, p.6";
        e.cite_verify = "Memory_Datasheets/18/AM27C256.pdf p.5, p.6";
        e.verify_ce_high = true;         /* p.6: Program Verify CE# VIH, OE# VIL, VPP */
        e.device_id = 0x10;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/20/AM27C128.pdf (AMD, Rev E, 1998). PGM# on pin 27.
 * The program row is CE# and PGM# at VIL with OE# X; the program inhibit
 * text gives the pulse on CE#. */
inline const EpromSpec& am27c128() {
    static EpromSpec s = [] {
        EpromSpec e = amd_flashrite("AM27C128", 0x4000, PGM_LOW, false);
        e.cite_modes = "Memory_Datasheets/20/AM27C128.pdf p.6";
        e.cite_flow = "Memory_Datasheets/20/AM27C128.pdf p.5";
        e.cite_dc = "Memory_Datasheets/20/AM27C128.pdf p.5";
        e.cite_ac = "Memory_Datasheets/20/AM27C128.pdf p.5";
        e.cite_abs = "Memory_Datasheets/20/AM27C128.pdf p.7";
        e.cite_read = "Memory_Datasheets/20/AM27C128.pdf p.10";
        e.cite_vcc_seq = "Memory_Datasheets/20/AM27C128.pdf p.8 note 1";
        e.cite_id = "Memory_Datasheets/20/AM27C128.pdf p.5, p.6";
        e.cite_verify = "Memory_Datasheets/20/AM27C128.pdf p.5, p.6";
        e.pgm_overlap = true;
        e.pgm_oe_any = true;             /* p.6: Program OE# X */
        e.id_any_mask = 1u << 13;        /* p.6 note: A13 = X (p.5 text: all other lines VIL) */
        e.device_id = 0x16;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/20/AM27C64.pdf (AMD, Rev E, 1998). PGM# on pin 27, pin
 * 26 NC. */
inline const EpromSpec& am27c64() {
    static EpromSpec s = [] {
        EpromSpec e = amd_flashrite("AM27C64", 0x2000, PGM_LOW, false);
        e.cite_modes = "Memory_Datasheets/20/AM27C64.pdf p.6";
        e.cite_flow = "Memory_Datasheets/20/AM27C64.pdf p.5";
        e.cite_dc = "Memory_Datasheets/20/AM27C64.pdf p.5";
        e.cite_ac = "Memory_Datasheets/20/AM27C64.pdf p.5";
        e.cite_abs = "Memory_Datasheets/20/AM27C64.pdf p.7";
        e.cite_read = "Memory_Datasheets/20/AM27C64.pdf p.10";
        e.cite_vcc_seq = "Memory_Datasheets/20/AM27C64.pdf p.8 note 1";
        e.cite_id = "Memory_Datasheets/20/AM27C64.pdf p.5, p.6";
        e.cite_verify = "Memory_Datasheets/20/AM27C64.pdf p.5, p.6";
        e.pgm_overlap = true;
        e.pgm_oe_any = true;             /* p.6: Program OE# X */
        e.device_id = 0x15;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/24/AM27C020.pdf (AMD, Rev H, 1998). PGM# on pin 31,
 * A17 on pin 30. The program row is CE# and PGM# at VIL with OE# at VIH. */
inline const EpromSpec& am27c020() {
    static EpromSpec s = [] {
        EpromSpec e = amd_flashrite("AM27C020", 0x40000, PGM_LOW, false);
        e.cite_modes = "Memory_Datasheets/24/AM27C020.pdf p.6";
        e.cite_flow = "Memory_Datasheets/24/AM27C020.pdf p.5";
        e.cite_dc = "Memory_Datasheets/24/AM27C020.pdf p.5";
        e.cite_ac = "Memory_Datasheets/24/AM27C020.pdf p.5";
        e.cite_abs = "Memory_Datasheets/24/AM27C020.pdf p.7";
        e.cite_read = "Memory_Datasheets/24/AM27C020.pdf p.10";
        e.cite_vcc_seq = "Memory_Datasheets/24/AM27C020.pdf p.8 note 1";
        e.cite_id = "Memory_Datasheets/24/AM27C020.pdf p.5, p.6";
        e.cite_verify = "Memory_Datasheets/24/AM27C020.pdf p.5, p.6";
        e.pgm_overlap = true;
        e.device_id = 0x97;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/23/AM27C080.pdf (AMD, Preliminary, Rev B, July 1993).
 * 1 MB, CE/PGM pin 22, OE/VPP pin 24, A19 on pin 1. The final verify "at
 * VCC = VPP = 5.25 V" (p.6) and the verify with OE/VPP at VIL (p.7) disagree;
 * the model takes the read with G at VIL at VCC 5.25 V. */
inline const EpromSpec& am27c080() {
    static EpromSpec s = [] {
        EpromSpec e = amd_flashrite("AM27C080", 0x100000, CE_LOW, true);
        e.cite_modes = "Memory_Datasheets/23/AM27C080.pdf p.7";
        e.cite_flow = "Memory_Datasheets/23/AM27C080.pdf p.6";
        e.cite_dc = "Memory_Datasheets/23/AM27C080.pdf p.6";
        e.cite_ac = "Memory_Datasheets/23/AM27C080.pdf p.6";
        e.cite_abs = "Memory_Datasheets/23/AM27C080.pdf p.8";
        e.cite_read = "Memory_Datasheets/23/AM27C080.pdf p.10";
        e.cite_vcc_seq = "Memory_Datasheets/23/AM27C080.pdf p.9 note 1";
        e.cite_id = "Memory_Datasheets/23/AM27C080.pdf p.6, p.7";
        e.cite_verify = "Memory_Datasheets/23/AM27C080.pdf p.6, p.7";
        e.verify_with_vpp = false;       /* G/VPP: the verify is G at VIL */
        e.device_id = 0x1C;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/18/M27C256B.pdf (ST, Rev 2, May 2006). The 27256 kind
 * with PRESTO II: 100 us /E pulses with /G at VIH, the verify with /E at VIH
 * and /G at VIL, VPP 12.75 V, at most 25, then CHECK ALL BYTES at VCC 6 V and
 * 4.2 V. The read row needs VPP = VCC. */
inline const EpromSpec& m27c256b() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "M27C256B";
        e.size = 0x8000;
        e.kind = CE_LOW;
        e.vpp_on_oe = false;
        e.cite_modes = "Memory_Datasheets/18/M27C256B.pdf p.11 Table 2";
        e.cite_flow = "Memory_Datasheets/18/M27C256B.pdf p.10 Figure 4";
        e.cite_dc = "Memory_Datasheets/18/M27C256B.pdf p.15 Table 8";
        e.cite_ac = "Memory_Datasheets/18/M27C256B.pdf p.18 Table 11";
        e.cite_abs = "Memory_Datasheets/18/M27C256B.pdf p.12 Table 4";
        e.cite_read = "Memory_Datasheets/18/M27C256B.pdf p.17 Table 10";
        e.cite_vcc_seq = "Memory_Datasheets/18/M27C256B.pdf p.14 note 2";
        e.cite_id = "Memory_Datasheets/18/M27C256B.pdf p.10";
        e.cite_verify = "Memory_Datasheets/18/M27C256B.pdf p.10, p.11 Table 2";
        e.vpp = {12500, 13000};          /* Table 8 note 1 */
        e.vpp_read = {4500, 5500};       /* Table 2: VPP = VCC in read */
        e.vpp_read_at_vcc = true;        /* also at CHECK ALL BYTES (6 V, 4.2 V): its VPP is not given */
        e.vpp_abs_max_mv = 14000;        /* Table 4 */
        e.vcc_read = {4500, 5500};
        e.vcc_prog = {6000, 6500};       /* Table 8 note 1 */
        e.vid = {11500, 12500};          /* Table 8 */
        e.a9_abs_max_mv = 13500;         /* Table 4 */
        e.vih_max_mv = 6000;             /* Table 7: VIH max VCC + 1 */
        e.tpw_min_us = 95;               /* Table 11: tELEH 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* tAVEL */
        e.t_ds_us = 2;                   /* tQVEL */
        e.t_ah_us = 0;                   /* tGHAX */
        e.t_dh_us = 2;                   /* tEHQX */
        e.t_vps_us = 2;                  /* tVPHEL */
        e.t_vcs_us = 2;                  /* tVCHEL */
        e.t_qxgl_us = 2;                 /* tQXGL */
        e.t_acc_us = 1;
        e.max_pulses = 25;               /* Figure 4 */
        e.verify_with_vpp = true;        /* p.10: verify with VPP at 12.75 V */
        e.verify_ce_high = true;         /* Table 2: Verify /E VIH, /G VIL */
        e.verify_needs_ce_high = true;   /* Table 2: Read needs VPP = VCC */
        e.final_vcc1_mv = 6000;          /* Figure 4: CHECK ALL BYTES at 6 V and 4.2 V */
        e.final_vcc2_mv = 4200;
        e.id_other_lines_low = true;     /* p.10 */
        e.id_vpp_at_vcc = true;          /* p.10: VCC = VPP = 5 V */
        e.manufacturer_id = 0x20;        /* p.11 Table 3 */
        e.device_id = 0x8D;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/23/M27C801.pdf (ST, September 2000). The M27C512 kind
 * with PRESTO IIB: MARGIN MODE, 50 us /E pulses with G/VPP at 12.75 V, at
 * most 25, CHECK ALL BYTES at VCC 6 V and 4.2 V. A19 on pin 1. */
inline const EpromSpec& m27c801() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "M27C801";
        e.size = 0x100000;
        e.kind = CE_LOW;
        e.vpp_on_oe = true;
        e.cite_modes = "Memory_Datasheets/23/M27C801.pdf p.3 Table 3";
        e.cite_flow = "Memory_Datasheets/23/M27C801.pdf p.9 Figure 8";
        e.cite_dc = "Memory_Datasheets/23/M27C801.pdf p.7 Table 9";
        e.cite_ac = "Memory_Datasheets/23/M27C801.pdf p.8 Table 11";
        e.cite_abs = "Memory_Datasheets/23/M27C801.pdf p.3 Table 2";
        e.cite_read = "Memory_Datasheets/23/M27C801.pdf p.8 Table 11";
        e.cite_vcc_seq = "Memory_Datasheets/23/M27C801.pdf p.7";
        e.cite_id = "Memory_Datasheets/23/M27C801.pdf p.10";
        e.cite_verify = "Memory_Datasheets/23/M27C801.pdf p.9";
        e.vpp = {12500, 13000};          /* Table 9 */
        e.vpp_abs_max_mv = 14000;        /* Table 2 */
        e.vcc_read = {4500, 5500};
        e.vcc_prog = {6000, 6500};       /* Table 9 */
        e.vid = {11500, 12500};          /* Table 9 */
        e.a9_abs_max_mv = 13500;         /* Table 2 */
        e.vih_max_mv = 6000;             /* VIH max VCC + 1 (read) */
        e.tpw_min_us = 45;               /* Table 11: tELEH 45-55 us (initial) */
        e.tpw_max_us = 55;
        e.t_as_us = 2;                   /* tAVEL */
        e.t_ds_us = 2;                   /* tQVEL */
        e.t_ah_us = 0;                   /* tEHAX */
        e.t_dh_us = 2;                   /* tEHQX */
        e.t_vps_us = 2;                  /* tVPHEL */
        e.t_vph_us = 2;                  /* tEHVPX */
        e.t_vr_us = 2;                   /* tVPLEL */
        e.t_vcs_us = 2;                  /* tVCHEL */
        e.t_acc_us = 1;                  /* tELQV 1 us max */
        e.max_pulses = 25;               /* Figure 8 */
        e.margin_mode = true;            /* Figure 8: SET / RESET MARGIN MODE */
        e.cite_margin = "Memory_Datasheets/23/M27C801.pdf p.7 Table 10, p.8 Figure 6";
        e.margin_select_bit = 8;         /* Figure 6: A8 high (5 V) */
        e.margin_set_bit = 10;           /* A10 high SET, low RESET */
        e.t_a9h_vph_us = 2;              /* Table 10 */
        e.t_vph_el_us = 2;
        e.t_a10_eh_us = 1;
        e.t_exa10x_us = 1;
        e.t_exvpx_us = 2;
        e.t_vpxa9x_us = 2;
        e.final_vcc1_mv = 6000;          /* Figure 8: CHECK ALL BYTES at 6 V and 4.2 V */
        e.final_vcc2_mv = 4200;
        e.id_other_lines_low = true;     /* p.10 */
        e.manufacturer_id = 0x20;        /* p.3 Table 4 */
        e.device_id = 0x42;
        return e;
    }();
    return s;
}

/* Macronix fast programming (MX27C1000A, MX27C4000A): 10-50 us pulses at
 * VCC 6.25 V and VPP 12.75 V, at most 25, no overprogram pulse, then VERIFY
 * ALL BYTES at VCC = VPP = 5.25 V (p.4; the p.2 text says 5 V +- 10 %, which
 * the 5.25 V +- 0.25 V of the model covers at 5 V). */
inline EpromSpec mx_fast(const char* part, uint32_t size, PulseKind kind) {
    EpromSpec e{};
    e.part = part;
    e.size = size;
    e.kind = kind;
    e.vpp = {12500, 13000};          /* p.7 VPP1 */
    e.vpp_read = {4500, 5500};       /* p.3: VPP = VCC in read */
    e.vpp_abs_max_mv = 13500;        /* p.6 */
    e.vcc_read = {4500, 5500};
    e.vcc_prog = {6000, 6500};       /* p.7 VCC1 */
    e.vid = {11500, 12500};          /* p.7 VH */
    e.a9_abs_max_mv = 13500;
    e.vih_max_mv = 5500;             /* p.7: VIH max VCC + 0.5 V */
    e.tpw_min_us = 10;               /* p.7: tPW 10-50 us */
    e.tpw_max_us = 50;
    e.t_as_us = 2;                   /* p.7 */
    e.t_oes_us = 2;
    e.t_ds_us = 2;
    e.t_ah_us = 0;
    e.t_dh_us = 2;
    e.t_vps_us = 2;
    e.t_vcs_us = 2;
    e.t_acc_us = 1;
    e.max_pulses = 25;               /* p.4 Figure 1 */
    e.verify_with_vpp = true;        /* p.2: VPP at its programming voltage */
    e.final_vcc1_mv = 5250;          /* p.4: VCC = VPP = 5.25 V */
    e.id_other_lines_low = true;     /* p.3 note 3 */
    e.id_vpp_at_vcc = true;          /* p.3: VPP = VCC */
    e.manufacturer_id = 0xC2;
    return e;
}

/* Memory_Datasheets/26/MX27C1000A.pdf (Macronix, PM0733 rev 1.1, July
 * 2001). /PGM on pin 31. The p.2 program inhibit text gives the pulse on
 * /CE, the flowchart on /PGM: the model takes both (the overlap). */
inline const EpromSpec& mx27c1000a() {
    static EpromSpec s = [] {
        EpromSpec e = mx_fast("MX27C1000A", 0x20000, PGM_LOW);
        e.cite_modes = "Memory_Datasheets/26/MX27C1000A.pdf p.3";
        e.cite_flow = "Memory_Datasheets/26/MX27C1000A.pdf p.4";
        e.cite_dc = "Memory_Datasheets/26/MX27C1000A.pdf p.7";
        e.cite_ac = "Memory_Datasheets/26/MX27C1000A.pdf p.7";
        e.cite_abs = "Memory_Datasheets/26/MX27C1000A.pdf p.6";
        e.cite_read = "Memory_Datasheets/26/MX27C1000A.pdf p.7";
        e.cite_vcc_seq = "Memory_Datasheets/26/MX27C1000A.pdf p.2";
        e.cite_id = "Memory_Datasheets/26/MX27C1000A.pdf p.2, p.3";
        e.cite_verify = "Memory_Datasheets/26/MX27C1000A.pdf p.2, p.3";
        e.pgm_overlap = true;
        e.t_ces_us = 2;                  /* p.7 tCES */
        e.device_id = 0xCA;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/26/MX27C4000A.pdf (Macronix, PM00694 rev 1.6, July
 * 2001). The 27256 kind on 32 pins: the pulse is /CE low with /OE at VIH,
 * VPP on pin 1, A18 on pin 31. The verify row has /CE at VIH (p.3), the p.2
 * text /CE at VIL: the model takes both. */
inline const EpromSpec& mx27c4000a() {
    static EpromSpec s = [] {
        EpromSpec e = mx_fast("MX27C4000A", 0x80000, CE_LOW);
        e.vpp_on_oe = false;
        e.cite_modes = "Memory_Datasheets/26/MX27C4000A.pdf p.3";
        e.cite_flow = "Memory_Datasheets/26/MX27C4000A.pdf p.4";
        e.cite_dc = "Memory_Datasheets/26/MX27C4000A.pdf p.7";
        e.cite_ac = "Memory_Datasheets/26/MX27C4000A.pdf p.7";
        e.cite_abs = "Memory_Datasheets/26/MX27C4000A.pdf p.6";
        e.cite_read = "Memory_Datasheets/26/MX27C4000A.pdf p.7";
        e.cite_vcc_seq = "Memory_Datasheets/26/MX27C4000A.pdf p.2";
        e.cite_id = "Memory_Datasheets/26/MX27C4000A.pdf p.2, p.3";
        e.cite_verify = "Memory_Datasheets/26/MX27C4000A.pdf p.2, p.3";
        e.verify_ce_high = true;
        e.device_id = 0xC0;              /* p.3 (41h before rev 1.5, p.14) */
        return e;
    }();
    return s;
}

/* The NMOS 2764 kind (Intel 2764 and 27128, NEC uPD2764): VPP 21 V on pin
 * 1, /PGM on pin 27. Two methods: the standard one, one 45-55 ms pulse per
 * byte at VCC 5 V; and the inteligent one at VCC 6 V, 1 ms pulses with a
 * verify after each, at most 15, an overprogram pulse of 4X ms, and after 15
 * failed pulses one overprogram pulse and a verify; then all bytes at VCC =
 * VPP = 5 V. */
inline EpromSpec nmos2764(const char* part, uint32_t size) {
    EpromSpec e{};
    e.part = part;
    e.size = size;
    e.kind = PGM_LOW;
    e.vpp = {20500, 21500};          /* 21 V +- 0.5 V */
    e.vpp_read = {4750, 5250};       /* the read row: VPP = VCC */
    e.vpp_abs_max_mv = 22000;        /* "Exceeding 22V on pin 1 (VPP) will permanently damage" */
    e.vcc_read = {4750, 5250};
    e.vcc_prog = {5750, 6250};       /* inteligent: 6.0 V +- 0.25 V */
    e.vih_max_mv = 6000;             /* VIH max VCC + 1 */
    e.tpw_min_us = 950;              /* inteligent: 1 ms +- 5 % */
    e.tpw_max_us = 1050;
    e.std_tpw_min_us = 45000;        /* standard: 45-55 ms */
    e.std_tpw_max_us = 55000;
    e.std_vcc = {4750, 5250};        /* standard: VCC 5 V +- 5 % */
    e.t_as_us = 2;
    e.t_oes_us = 2;
    e.t_ds_us = 2;
    e.t_ah_us = 0;
    e.t_dh_us = 2;
    e.t_vps_us = 2;                  /* tVS / tVPS */
    e.t_ces_us = 2;
    e.t_acc_us = 1;
    e.max_pulses = 15;
    e.verify_with_vpp = true;        /* the verify row: VPP at 21 V */
    e.read_needs_pgm_high = true;    /* the read row: /PGM at VIH */
    e.overprogram_factor = 4;        /* 4X ms */
    e.overprogram_at_limit = true;
    e.final_vcc1_mv = 5000;          /* all bytes at VCC = VPP = 5.0 V */
    return e;
}

/* Memory_Datasheets/21/2764.pdf (Intel, November 1982). Only the 2764, not
 * the 2764A. */
inline const EpromSpec& i2764() {
    static EpromSpec s = [] {
        EpromSpec e = nmos2764("2764", 0x2000);
        e.cite_modes = "Memory_Datasheets/21/2764.pdf p.6 Table 1";
        e.cite_flow = "Memory_Datasheets/21/2764.pdf p.7 Figure 3, p.8";
        e.cite_dc = "Memory_Datasheets/21/2764.pdf p.4, p.8";
        e.cite_ac = "Memory_Datasheets/21/2764.pdf p.4, p.8";
        e.cite_abs = "Memory_Datasheets/21/2764.pdf p.2";
        e.cite_read = "Memory_Datasheets/21/2764.pdf p.2";
        e.cite_vcc_seq = "Memory_Datasheets/21/2764.pdf p.2 note 1";
        e.cite_id = "Memory_Datasheets/21/2764.pdf p.10";
        e.cite_verify = "Memory_Datasheets/21/2764.pdf p.7";
        e.vid = {11500, 12500};          /* p.4, p.8 */
        e.a9_abs_max_mv = 13500;         /* p.2: pin 24 +13.5 V */
        e.t_vcs_us = 2;                  /* p.8 tVCS */
        e.id_other_lines_low = true;     /* p.10 */
        e.id_vpp_at_vcc = true;          /* p.6 Table 1 */
        e.manufacturer_id = 0x89;        /* p.10 Table 2 */
        e.device_id = 0x02;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/21/27128.pdf (Intel, November 1982). The extract has
 * no identifier codes (it ends at p.9): the model has VID but no codes, and
 * the suite has no chip ID test for it. */
inline const EpromSpec& i27128() {
    static EpromSpec s = [] {
        EpromSpec e = nmos2764("27128", 0x4000);
        e.cite_modes = "Memory_Datasheets/21/27128.pdf p.5 Table 1";
        e.cite_flow = "Memory_Datasheets/21/27128.pdf p.7 Figure 3, p.8";
        e.cite_dc = "Memory_Datasheets/21/27128.pdf p.4, p.8";
        e.cite_ac = "Memory_Datasheets/21/27128.pdf p.4, p.8";
        e.cite_abs = "Memory_Datasheets/21/27128.pdf p.2";
        e.cite_read = "Memory_Datasheets/21/27128.pdf p.2";
        e.cite_vcc_seq = "Memory_Datasheets/21/27128.pdf p.2";
        e.cite_id = "Memory_Datasheets/21/27128.pdf p.4, p.8";
        e.cite_verify = "Memory_Datasheets/21/27128.pdf p.7";
        e.vid = {11500, 12500};          /* p.4, p.8 */
        e.a9_abs_max_mv = 13500;
        e.t_vcs_us = 2;
        e.id_other_lines_low = true;
        e.id_vpp_at_vcc = true;          /* p.5 Table 1 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/21/UPD2764.pdf (NEC, Revision 1, no date). No
 * identifier (no A9 row; inputs 6.5 V absolute maximum). High-speed mode:
 * 4 ms per pulse given as overprogram, 60 ms after 15 failed pulses; the
 * document gives no tolerance for these, so the model checks no width for
 * them. VCC 6 V is +- 0.25 V on p.3 and +- 5 % on p.2: the model takes
 * +- 5 %. No VCC sequence note. */
inline const EpromSpec& upd2764() {
    static EpromSpec s = [] {
        EpromSpec e = nmos2764("uPD2764", 0x2000);
        e.cite_modes = "Memory_Datasheets/21/UPD2764.pdf p.1";
        e.cite_flow = "Memory_Datasheets/21/UPD2764.pdf p.3";
        e.cite_dc = "Memory_Datasheets/21/UPD2764.pdf p.2";
        e.cite_ac = "Memory_Datasheets/21/UPD2764.pdf p.2";
        e.cite_abs = "Memory_Datasheets/21/UPD2764.pdf p.1";
        e.cite_read = "Memory_Datasheets/21/UPD2764.pdf p.2";
        e.cite_vcc_seq = nullptr;
        e.cite_id = "Memory_Datasheets/21/UPD2764.pdf p.1";
        e.cite_verify = "Memory_Datasheets/21/UPD2764.pdf p.1, p.3";
        e.vid = {0, 0};                  /* no identifier */
        e.a9_abs_max_mv = 6500;          /* p.1: input voltage -0.6 to +6.5 V */
        e.vcc_prog = {5700, 6300};       /* p.2 footnote: 6 V +- 5 % */
        e.vpp_read = {4750, 5250};
        e.overprogram_factor = 0;
        e.topw_min_us = 0;               /* 4 ms per pulse, 60 ms: no tolerance given */
        e.topw_max_us = kNoMaxUs;
        return e;
    }();
    return s;
}

}  // namespace ds
