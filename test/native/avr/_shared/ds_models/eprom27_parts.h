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

}  // namespace ds
