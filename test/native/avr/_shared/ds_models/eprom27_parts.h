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
 * Intel handbook extracts). A value is the datasheet value. No value is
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

}  // namespace ds
