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
 * chosen to match the firmware. A voltage is one of the four levels of the
 * socket (LOGIC_LOW, LOGIC_HIGH, VPP, VPE) and always has the datasheet
 * value, so the specs keep no voltage ranges.
 *
 * FEATURE MATRIX. A row is a function of the part, the rule keys of the
 * model (eprom27.h), the reference self-test (test_ds_models/eprom27.cpp,
 * without "test_") and the firmware test (test_ds_eprom or
 * test_ds_eprom_24pin, without "test_"). "-" means: the firmware does not
 * use the function. Each rule key also has a negative self-test: switch off
 * its rule(...) call and a self-test fails (DATASHEET_TESTS.md).
 *
 * TRUTH TABLES. Each part has the mode table of its datasheet, row by row, in
 * EpromSpec::truth (truth_table.h). The self-test <part>_truth_table
 * (test_ds_models/truth27.h) drives each row through the model. The TMS2716
 * has no table in its file (tms2716.h).
 *
 * PINOUTS. Each part has the DIP pinout of its datasheet, pin by pin, in
 * EpromSpec::pinout (the generated PINOUT_<id>() of ds_pinouts.h), with the
 * page of the drawing. The suites wire the model to the socket from it
 * (ds::wiring). The self-test <group>_pinouts
 * (test_ds_models/pinout27.h) checks the spec fields that name a pin.
 *
 * M27C512 (ST, 28-pin, VPP on G)
 *   Read (E L, G L)            p.5 T3, p.13 T9   tACC        m27c512_read            all writes (verify)
 *   Output disable, standby    p.5 T3            socket      socket_read_gating      -
 *   Program (E pulse, G=VPP)   p.16 T13, F9      tPW tVPS tAS tDS tAH tDH tVPH
 *                                                            m27c512_presto_iib      m27c512_write_*
 *   Program inhibit (E H, VPP) p.5 T3            (no pulse)  m27c512_program_inhibit all writes
 *   Verify (E L, G L)          p.8 2.8           verify_g tVR m27c512_presto_iib     all writes
 *   PRESTO IIB                 p.7 F4, 2.6       verify_between max_pulses after_verify margin final_check
 *                                                            m27c512_presto_iib      m27c512_write_*
 *   SET/RESET MARGIN MODE      p.14 T12, p.15 F8 tA9HVPH tVPHEL tA10HEH tA10LEH tEXA10X tEXVPX tVPXA9X margin_reset
 *                                                            m27c512_margin_*        - (not used: HARDWARE, one rail)
 *   Electronic signature       p.5 T3, p.8 2.9   a9_level id_lines
 *                                                            m27c512_signature       m27c512_check_chip_id
 *   VCC with or before VPP     p.14 T11 note 2   vcc_seq     m27c512_presto_iib      (VCC is fixed)
 *   Program 1 to 0 only        p.7 2.5           (AND)       m27c512_program_changes_1_to_0_only
 *   UV erase                   p.6 2.10          uv_erase()  -                       -
 *
 * M27C1001 (ST, 32-pin, VPP on pin 1, /PGM)
 *   Read                       p.8 T2, p.16 T10  tACC vpp_level (VPP = VCC or VSS)
 *                                                            m27c1001_read_with_vpp_at_vcc_or_vss
 *                                                                                    all writes
 *   Program (P pulse, E L)     p.9 2.5, p.17 T11 tPW tCES tVPS tAS tDS tDH
 *                                                            m27c1001_presto_ii      m27c1001_write_*
 *   Verify (E L G L P H VPP)   p.10 2.8          verify_mode
 *                                                            m27c1001_presto_ii      m27c1001_write_*
 *   Program inhibit (E H)      p.10 2.7          (no pulse)  m27c1001_program_inhibit -
 *   Presto II (margin is automatic)
 *                              p.9 2.6, p.10 F5  verify_between max_pulses after_verify final_check
 *                                                            m27c1001_presto_ii      m27c1001_write_*
 *   Electronic signature       p.10 2.9, p.11 T3 id_lines id_vpp a9_level
 *                                                            m27c1001_signature      m27c1001_check_chip_id
 *
 * 2764A (Intel, 28-pin, VPP on pin 1, /PGM)
 *   Read (PGM H, Vpp = Vcc)    p.4 T1            tACC vpp_level read_pgm
 *                                                            2764a_read              all writes
 *   Program (PGM pulse, CE L)  p.4 T1, p.8, p.9  tPW tCES tOES tVPS tAS tDS tDH
 *                                                            2764a_inteligent_programming 2764a_write_*
 *   Verify (PGM H, Vpp at VPP) p.5               verify_mode
 *   inteligent Programming     p.5, p.6 F3       verify_between max_pulses overprogram tOPW after_verify final_check
 *                                                            2764a_inteligent_programming 2764a_write_*
 *   inteligent Identifier      p.4 T1, p.5       id_lines id_vpp a9_level
 *                                                            2764a_identifier        -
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
 *
 * W27C512 (Winbond, 28-pin, VPP on OE, electrically erasable)
 *   Read                       p.3, p.6          tACC        w27c512_read            all writes
 *   Program (CE L, OE/VPP at VPP)
 *                              p.2, p.6-7        tPW tVPS(TOES) tVPH(TOEH) tAS tDS tDH tVS
 *                                                            w27c512_smart_programming_1
 *   Program verify             p.2, p.3          verify_g tVR
 *   Smart Programming 1 and 2  p.10, p.11        verify_between max_pulses after_verify final_check
 *                                                            w27c512_smart_programming_2
 *   Erase (OE/VPP and A9 at VPE, A0 L, data H)
 *                              p.2, p.3, p.4, p.7 tPWE erase_pins tAHC tVPH
 *                                                            w27c512_erase           w27c512_erase
 *   Smart Erase, erase verify  p.12, p.4         max_erase erase_verify_between erase_verify
 *                                                            w27c512_erase           w27c512_erase
 *     (The verify at VCC 3.75 V and the compare at 5 V read the same
 *     bytes: with VCC always correct, they are one read of every byte.)
 *   Erase inhibit (CE H, VPE)  p.3               (no pulse)  w27c512_erase_inhibit   -
 *   Product identifier         p.3, p.8          id_lines a9_level
 *                                                            w27c512_identifier      -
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
 *
 * TMS2532 (TI, 24-pin, A11 pin 18, PD/PGM pin 20 pulsed low, VPP pin 21)
 *   Read (PD/PGM L)            p.2, p.5          tACC        tms2532_a11_is_pin_18   - (the host refuses the row)
 *   Program (PD/PGM L pulse, VPP 25 V)
 *                              p.2, p.5          tPW tAS tDS tAH tDH vpp_drop
 *                                                            tms2532_program         -
 *   Verify (PD/PGM L at VPP)   p.2               verify_vpp  tms2532_verify_with_vpp_on -
 *   Program inhibit (PD/PGM H) p.2               (no pulse)  tms2532_program_inhibit -
 *
 * AM2716, MBM2716, NMC27C16, M2716 (the 2716 kind, VPP 25 V, tPW 45-55 ms)
 *   Program, verify, inhibit   AM2716 p.1, p.4; MBM2716 p.2, p.5; NMC27C16 p.5, p.7;
 *                              M2716 (folder 47) p.3, p.5, p.6
 *                                                tPW tOES tOEH tAS tDS tAH tDH vpp_drop mode
 *                                                            am2716_program mbm2716_program nmc27c16_program
 *                                                            m2716_program
 *                                                                                    am2716_write* mbm2716_write*
 *                                                                                    nmc27c16_write* m2716_write*
 *   VPP switched with OE and CE high
 *                              AM2716 p.4 note 2, MBM2716 p.5 note 2
 *                                                vpp_switch  am2716_vpp_switched_with_oe_and_ce_high
 *   Read with VPP at VSS       MBM2716 p.2       vpp_level   mbm2716_read_with_vpp_at_vss
 *
 * NMC27C16B (National, CE/PGM pulsed high, fast programming)
 *   Fast programming           p.5-7             tPW verify_between max_pulses (25)
 *                                                            nmc27c16b_fast_programming
 *                                                                                    nmc27c16b_write*
 *   Final check                p.6               final_check nmc27c16b_no_final_check nmc27c16b_write
 *   Identifier (8F 80)         p.8               id_lines a9_level
 *                                                            nmc27c16b_identifier    -
 *
 * AM2716B, AM2732B (AMD, interactive programming)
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
 *
 * M2732A@INTEL, MBM2732A, NMC2732, NMC27C32, NMC27C32H (folder 47, the 2732
 * kind, /CE low pulse, OE/VPP pin 20)
 *   Program, verify, inhibit   M2732A_INTEL p.4, p.6; MBM2732A p.2, p.5;
 *                              NMC2732 p.4, p.5; NMC27C32 p.5, p.7
 *                                                tPW tVPS tVPH tAS tDS tDH verify_g tVR mode
 *                                                            m2732a_intel_program mbm2732a_program
 *                                                            nmc2732_program nmc27c32_program
 *                                                            nmc27c32h_program
 *                                                                                    m2732a_intel_write*
 *                                                                                    mbm2732a_write* nmc2732_write*
 *                                                                                    nmc27c32_write* nmc27c32h_write*
 *   tPW limits                 M2732A_INTEL p.6 (55 ms), NMC2732 p.4 (45 ms),
 *                              NMC27C32 p.5 (45-55 ms; H 9-11 ms)
 *                                                tPW         m2732a_intel_pulse_longer_than_55ms
 *                                                            nmc2732_pulse_of_10ms nmc27c32_pulse_of_10ms
 *                                                            nmc27c32h_pulse_of_50ms
 *   VPP switched with CE low   MBM2732A p.5 note 2 vpp_switch mbm2732a_vpp_switched_with_ce_low
 *   tAH with VPP held          MBM2732A p.6      tAH         mbm2732a_address_hold_with_vpp_held
 *
 * NMC27C32B (National, /CE low pulse, OE/VPP pin 20, fast programming)
 *   Fast programming           p.5-7             tPW verify_between max_pulses (25)
 *                                                            nmc27c32b_fast_programming
 *                                                                                    nmc27c32b_write*
 *   Final check                p.6               final_check nmc27c32b_no_final_check -
 *   Identifier (8F 01)         p.8               id_lines a9_level
 *                                                            nmc27c32b_identifier    -
 *
 * TMS2716 (TI, three supplies: tms2716.h, not an EpromSpec)
 *   Supplies VBB -5, VDD +12   p.1, p.3          supplies (HARDWARE: not one of the four levels)
 *                                                            tms2716_read_records_the_supplies
 *                                                                                    tms2716_write*
 *   Program levels             p.2, p.3          program_levels (HARDWARE)
 *                                                            tms2716_data_driven     tms2716_write
 *
 * Memory_Datasheets/ folders 18, 20, 21, 23, 24, 26. The self-tests are in
 * test_ds_models/eprom27c.cpp. Every part also has the reference tests
 * <part>_algorithm, _read, _program_inhibit, _no_final_check and
 * _two_pulses_without_a_verify (rules final_check verify_between), and the
 * firmware test <part>_write.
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
 *     The outputs are DIN in the pulse, also with OE# low (p.6)
 *                                                            am27c64_outputs_off_in_the_pulse_with_oe_low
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
 *   Read (VPP = VCC)           p.11 T2           vpp_level   m27c256b_read_with_vpp_at_vss
 *   Program (/E pulse, /G H)   p.18 T11          tPW tAS tDS tDH tVPS tVCS
 *                                                            m27c256b_pulse_right_after_vcc
 *                                                                                    m27c256b_write
 *   Verify (/E H, /G L, VPP)   p.10, p.11 T2     verify_ce verify_mode tQXGL
 *                                                            m27c256b_verify_with_e_low
 *                                                            m27c256b_g_low_right_after_the_data
 *   PRESTO II (25, final check) p.10 F4          max_pulses final_check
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
 *   Standard programming (50 ms)
 *                              2764 p.4, p.6     tPW         2764_standard_programming
 *   inteligent Programming (1 ms, 15, 4X ms)
 *                              2764 p.7 F3, p.8  tPW tCES tVCS overprogram tOPW max_pulses
 *                                                            2764_overprogram_after_15_pulses
 *                                                            2764_overprogram_of_4ms_after_15_pulses
 *                                                            2764_device_failed_after_the_overprogram_pulse
 *                                                            2764_no_overprogram_pulse
 *                                                            2764_ce_rises_before_pgm
 *                                                            2764_pulse_right_after_vcc
 *                                                                                    2764_write*
 *   VCC with or before VPP     2764 p.2 note 1   vcc_seq     2764_vpp_before_vcc
 *                              uPD2764: no note  upd2764_vpp_before_vcc_has_no_rule_in_the_datasheet
 *   Identifier (89h 02h)       2764 p.10         id_lines id_vpp a9_level
 *                                                            2764_identifier         2764_check_chip_id
 *   No identifier              uPD2764 p.1       no_id
 *                                                            upd2764_has_no_identifier
 *
 * HN482764G (Hitachi, NMOS, VPP 21 V)
 *   Read (PGM H, VPP = VCC)    HN482764G p.1, p.2
 *                                                read_pgm vpp_level
 *                                                            hn482764g_read          hn482764g_read
 *   Standard programming (50 ms)
 *                              HN482764G p.3     tPW         hn482764g_standard_programming
 *   High performance programming (1 ms, S = 10 ... 15, 4n ms)
 *                              HN482764G p.4     tPW tCES tVCS overprogram tOPW max_pulses after_verify final_check
 *                                                            hn482764g_algorithm
 *                                                            hn482764g_two_pulses_without_a_verify
 *                                                            hn482764g_no_final_check
 *                                                            hn482764g_overprogram_after_15_pulses
 *                                                            hn482764g_overprogram_of_4ms_after_15_pulses
 *                                                            hn482764g_overprogram_of_60ms_after_15_pulses
 *                                                            hn482764g_device_failed_after_the_overprogram_pulse
 *                                                            hn482764g_no_overprogram_pulse
 *                                                            hn482764g_pulse_right_after_vcc
 *                                                                                    hn482764g_write*
 *   Program, OE X              HN482764G p.1     -           hn482764g_pulse_with_oe_low
 *                                                            hn482764g_truth_table
 *   Program inhibit            HN482764G p.1     -           hn482764g_program_inhibit
 *   VCC sequence               HN482764G: no note
 *                                                            hn482764g_vpp_before_vcc_has_no_rule_in_the_datasheet
 *   No identifier              HN482764G p.1     no_id       hn482764g_has_no_identifier
 *
 * Memory_Datasheets/ folders 19, 22 and 25. The self-tests are in
 * test_ds_models/eprom27e.cpp. Every part also has the reference tests
 * <part>_read, _program_inhibit, _no_final_check and _identifier (rules
 * final_check id_lines id_vpp a9_level). The parts with a verify after each
 * pulse also have _algorithm, _pulse_limit and _two_pulses_without_a_verify
 * (verify_between max_pulses). The MX26C2000B has a command register: it is
 * a QuickPulse28F spec (intel28f_parts.h).
 *
 * 27011 (Intel), AT27C011 (Atmel): 8 pages of 16 KB, pin 1 VPP/RST
 *   Program (/PGM, /CE low)    27011 p.10 F4, p.11  tPW tCES tVCS read_pgm verify_mode
 *                              AT27C011 p.6, p.7     27011_algorithm      27011_write at27c011_write
 *   Pulse limit 25, AT27C011 11 (p.7 text: 1 + 10; the flowchart: 1 + 9)
 *                                                max_pulses  27011_pulse_limit    at27c011_write
 *   Page select (pin 1 VIH, D2-D0, a /PGM pulse)
 *                              27011 p.7 T1, p.8 T2  page_data mode
 *                              AT27C011 p.2          <part>_program_in_page_3
 *                                                            <part>_read_in_page_7
 *                                                            <part>_page_select_uses_d2_d0
 *                                                            <part>_page_select_with_data_not_driven
 *                                                            <part>_page_select_ended_by_oe
 *                                                                                    <part>_read_in_page_7
 *                                                                                    <part>_write_in_page_7
 *   Page reset (pin 1 VIL; VCC off, below VCLR)
 *                              27011 p.7 T1, p.11    -       <part>_page_reset_with_pin1_low
 *                                                            <part>_page_reset_with_vcc_off
 *     27011 note 7: the outputs follow /CE and /OE, PGM/WE X (vpp_level read_pgm)
 *                                                            27011_read_at_page_reset
 *     AT27C011 p.2: the outputs High Z               at27c011_page_reset_outputs_off
 *   VCC with or before VPP     27011 p.11 note 1 vcc_seq     -                       -
 *   Identifier (89h 85h, 1Eh 85h)
 *                              27011 p.7, p.9    id_lines id_vpp a9_level
 *                                                            <part>_identifier       <part>_check_chip_id
 *   Not modelled: the page-select times (tCW, tWP, tWR, tDS, tDH, tCS, tWH,
 *   tRST, tRAV) are in ns, and the clock checks microseconds. The pre-1989
 *   27011 without RST, and the VPP/RST load current: not in these files.
 *   Conflicts: p.12 note 3 "four" pages vs eight on p.1, p.8: the part has
 *   eight.
 *
 * SST27SF256, SST27SF512, SST27SF010, SST27SF020 (SST, Many-Time
 * Programmable, one file: Memory_Datasheets/22/SST27SF256-512-010-020.pdf)
 *   Program, one pulse a byte  p.20-22, p.11     tPW (20-30 us) tAS tDS tAH tDH tVPS tVPH max_pulses (1)
 *                                                            <part>_algorithm <part>_pulse_of_50us
 *                                                            <part>_second_pulse     <part>_write
 *   Pulse on PGM# (010, 020)   p.7, p.11, p.22   tCES tCEH   sst27sf010_ce_up_with_pgm
 *   No verify row (256)        p.7 T5            no_verify   sst27sf256_read_with_vpp_at_vpph
 *   Read at VPPH (010, 020)    p.22              -           sst27sf010_read_with_vpp_at_vpph
 *   VPP recovery (512)         p.11 TVR          tVR         sst27sf512_read_right_after_vpp
 *   VPP hold                   p.11 TVPH         tVPH        sst27sf512_vpp_down_with_ce
 *                                                            sst27sf256_vpp_down_with_ce
 *   Chip erase (100-500 ms, VPP at VPPH or VPE, A9 at VPE, then every byte FFh;
 *   p.7 Tables 3-5 give VPP at VPPH: <part>_erase_with_vpp_at_vpph)
 *                              p.2, p.17-19, p.11 tPWE tA9S tA9H tVPH max_erase (1) erase_verify mode
 *                                                            <part>_erase <part>_erase_without_a_verify
 *                                                            <part>_erase_pulse_of_50ms
 *                                                            <part>_second_erase_pulse
 *                                                            <part>_erase_with_a9_late
 *                                                            <part>_erase_with_a9_and_vpp_down_at_once
 *                                                            sst27sf010_erase_on_ce_erases_nothing
 *                                                            sst27sf010_erase_pins_with_a9_at_a_logic_level
 *                                                                                    <part>_erase
 *   Identifier (BFh A3h-A6h)   p.2, p.7          id_lines id_vpp (VDD or VSS)
 *                                                            <part>_identifier
 *                                                            sst27sf256_identifier_with_vpp_at_vss
 *                                                            sst27sf256_identifier_with_vpp_at_vpph
 *                                                                                    <part>_check_chip_id
 *   Not modelled: TVR of the SST27SF256 and the SST27SF010/020 (1 us: each
 *   read of the bench comes 1 us or more after a pin change, so the rule
 *   can not fail), the VPP and A9 rise times TPRT and TART (50 ns), and
 *   TPU-WRITE. No VCC-before-VPP note. Conflicts: the SST27SF010/020
 *   flowchart (p.22) reads with VPP at VPPH, Table 5 needs VDD or VSS: the
 *   model allows both.
 *
 * MX26C1000A (Macronix MTP EPROM, /PGM on pin 31)
 *   Fast programming (25 pulses, then a final check)
 *                              p.5, p.9, p.10    tPW (20-105 us) tCES tOES tVCS max_pulses
 *                                                            mx26c1000a_algorithm    mx26c1000_write
 *   On-Board programming (20 pulses of 25 us, one 25 us overprogram pulse)
 *                              p.2, p.4 F1       overprogram tOPW
 *                                                            mx26c1000a_on_board_algorithm
 *                                                            mx26c1000a_on_board_overprogram_of_200us
 *                                                            mx26c1000a_on_board_pulse_limit
 *                                                                                    mx26c1000_write*
 *     The two algorithms differ only in VCC, which is always correct. So an
 *     overprogram pulse selects On-Board, and a byte that never verified may
 *     end at FAIL after 20 pulses (eprom27.h alt_max_pulses).
 *   Chip erase (PROGRAM ALL 0, 0.5 s /PGM pulses, A9 and VPP at VPP (the p.4
 *   Erase row) or VPE, the erase verify with VPP on tEVS after each, at most
 *   200, one more pulse)
 *                              p.2, p.6, p.10    preprogram tPWE tA9S erase_verify erase_verify_mode
 *                                                erase_verify_between erase_final max_erase tEVS mode
 *                                                            mx26c1000a_erase mx26c1000a_erase_with_two_pulses
 *                                                            mx26c1000a_erase_without_program_all_0
 *                                                            mx26c1000a_erase_without_the_last_pulse
 *                                                            mx26c1000a_erase_without_a_verify
 *                                                            mx26c1000a_erase_verify_too_soon
 *                                                            mx26c1000a_erase_verify_with_vpp_at_vcc
 *                                                            mx26c1000a_erase_pulse_of_100ms
 *                                                            mx26c1000a_201_erase_pulses
 *                                                            mx26c1000a_erase_with_a9_late
 *                                                            mx26c1000a_erase_with_a9_and_vpp_at_vpp
 *                                                            mx26c1000a_erase_on_ce_erases_nothing
 *                                                                                    mx26c1000_erase*
 *   Identifier (C2h D2h)       p.2, p.4          id_lines id_vpp a9_level
 *                                                            mx26c1000a_identifier   mx26c1000_check_chip_id
 *   Not given: VCC-before-VPP, tOEH, tVR, tVPH. Conflicts: Figure 1
 *   (p.4) draws a third "PROGRAM ONE 25us PULSE" box after LAST ADDRESS: the
 *   model follows the p.2 text (one overprogram pulse a byte). Erase time p.2
 *   "around 1sec" vs p.6 and p.10 0.5 s: the model takes 0.5 s.
 *
 * MX26C4000B (Macronix MTP EPROM, the 27256 kind on 32 pins)
 *   Fast programming (100 us /CE pulses, 25; then a final check)
 *                              p.6, p.9, p.13    tPW tQXGL tVCS max_pulses final_check
 *                                                            mx26c4000b_algorithm    mx26c4000_write
 *   Verify (/CE H or L, /OE L, VPP)
 *                              p.3, p.5          verify_mode mx26c4000b_verify_with_ce_low
 *   Chip erase (A9 and VPP at VPE, 500 ms /CE pulses, the erase verify
 *   with VPP on after each, from the failed byte, at most 10)
 *                              p.3, p.7, p.12    tPWE tA9S tA9H max_erase erase_verify erase_verify_mode
 *                                                            mx26c4000b_erase
 *                                                            mx26c4000b_erase_verify_with_ce_high
 *                                                            mx26c4000b_erase_verify_from_the_failed_byte
 *                                                            mx26c4000b_erase_verify_after_the_failed_byte
 *                                                            mx26c4000b_erase_without_a_verify
 *                                                            mx26c4000b_11_erase_pulses
 *                                                            mx26c4000b_erase_pulse_of_100ms
 *                                                            mx26c4000b_erase_with_a9_late
 *                                                            mx26c4000b_a9_down_with_ce
 *                                                            mx26c4000b_erase_verify_with_vpp_at_vcc
 *                                                                                    mx26c4000_erase*
 *   Identifier (C2h C0h)       p.3, p.5          id_lines id_vpp a9_level
 *                                                            mx26c4000b_identifier   mx26c4000_check_chip_id
 *   Conflicts: the verify /CE level (p.3 VIL, p.5 Table 1 and p.13 VIH):
 *   the model allows both. p.3 "3s" total erase time vs 10 x 500 ms: the
 *   model takes 10 pulses. The erase pulse width (tE on the
 *   p.12 waveform) has no row: the model takes tER 500 ms and the p.3 text.
 *
 * The parts of Memory_Datasheets/47/, one row each. "Pulse" is the pin of the
 * program pulse. "Modes, flow" gives the pages of the mode table and of the
 * programming flow chart. "Pulses" is max_pulses ("-": the datasheet gives
 * no limit). "Spec flags" are the EpromSpec flags that the part sets (id_vpp
 * is id_vpp_at_vcc). The self-tests are
 * <part>_truth_table and <part>_identifier, and <part>_pulse_limit for a
 * part with a limit. The firmware tests are the groups read:<chip>,
 * write:<chip> and check_chip_id:<chip> of test_ds_eprom, and erase:<chip>
 * for an electrically erasable part.
 *   Part        Pulse  Modes, flow               Pulses  Spec flags
 *   M27C2001    /PGM   p.11 T2, p.9 F5           25      final_check id_vpp
 *   M27C4001    /E     p.3 T3, p.8 F7            25      verify_ce_high final_check id_vpp
 *   AM27C010    /PGM   p.6, p.5                  -       final_check
 *   AM27H010    /PGM   p.7, p.6                  -       final_check id_vpp
 *   AM27C040    /CE    p.6, p.5                  -       verify_ce_high final_check
 *   MX27C1000   /PGM   p.4, p.6                  25      final_check id_vpp
 *   MX27C2000   /PGM   p.3, p.5                  25      final_check id_vpp
 *   MX27C4000   /CE    p.3, p.5                  25      verify_ce_high final_check id_vpp
 *   MX27C2000A  /PGM   p.3, p.4 F1               25      final_check id_vpp
 *   MX27C8000   /CE    p.3, p.4 F1               25      vpp_on_oe final_check
 *   MX27C8000A  /CE    p.3, p.4 F1               25      vpp_on_oe final_check
 *   AT27C010    /PGM   p.3, p.7                  11      final_check
 *   AT27C020    /PGM   p.4, p.9                  11      final_check
 *   AT27C040    /CE    p.3 T6-1, p.8 F7-1        11      verify_ce_high final_check
 *   AT27C080    /CE    p.3, p.8                  11      vpp_on_oe final_check
 *   TMS27C010A  /PGM   p.2 T2, p.4 F1            11      final_check id_vpp
 *   TMS27C020   /PGM   p.2 T2, p.5 F1            11      final_check id_vpp
 *   TMS27C040   /E     p.2 T2, p.4 F1            11      verify_ce_high final_check id_vpp
 *   NM27C010    /PGM   p.8 T1, p.6 F1            10      final_check id_vpp
 *   NM27C040    /CE    p.8 T1, p.6 F1            10      verify_ce_high final_check id_vpp
 *   27C010      /PGM   p.7 T1, p.9 F4            25      final_check id_vpp (Intel, i27c010_*)
 *   27C020      /PGM   p.6 T1, p.8 F4            25      final_check id_vpp (Intel, i27c020_*)
 *   27C040      /CE    p.5 T1, p.8 F3            25      verify_ce_high final_check id_vpp (Intel, i27c040_*)
 *   IS27C010    /PGM   p.4, p.10                 25      final_check id_vpp
 *   IS27HC010   /PGM   p.4, p.10                 25      final_check id_vpp
 *   MSM27C2000  /PGM   p.2, p.7                  25      final_check id_vpp
 *   NM27P040    /CE    p.9 T1, p.7 F1            25      verify_ce_high final_check id_vpp
 *   TMS27C010   /PGM   p.2, p.5 F2               15      final_check id_vpp inhibit_all_low
 *   HN27C101AG  /PGM   p.5, p.9                  25      overprogram final_check id_vpp read_pgm
 *                                                        inhibit_all_low
 *   TMS27C010 and HN27C101AG: the truth tables list the page data latch and
 *   the four-byte or page program rows, the page programming method. The
 *   model has no page data latch, so the truth-table self-tests skip these
 *   rows. HN27C101AG p.10 note 4
 *   (VPP not switched between VIL and 12.5 V with /CE low) is not modelled.
 *   W27C010     /PGM   p.3, p.10                 25      final_check id_vpp erase_vpe erase_verify_vpe
 *   W27C020     /PGM   p.3, p.10                 25      final_check id_vpp erase_vpe erase_verify_vpe
 *   W27E040     /CE    p.3, p.10                 25      verify_ce_high final_check id_vpp erase_vpe
 *                                                        erase_verify_vpe
 *   The Winbond parts also have <part>_erase and
 *   <part>_erase_verify_with_vpp_at_vcc (erase p.2 and p.11: A9 and VPP at
 *   VPE, a 100 ms pulse on the program pulse pin, the erase verify with VPP
 *   at VPE).
 */

#pragma once

#include "eprom27.h"

namespace ds {

/* The truth tables (EpromSpec::truth, truth_table.h). Each row has the pin
 * levels of the datasheet table: /CE, /OE (or G/VPP, OE/VPP), /PGM, VPP, A9
 * and A0. The parts have no CS2 and no aux pin. A pin that the table does not
 * show, or that the part does not have, is X. For VPP on /OE the VPP level is
 * in the /OE column and the VPP column is X. */
namespace tt27 {
constexpr T L = T::L;    /* VIL */
constexpr T H = T::H;    /* VIH, VCC, +5 V */
constexpr T X = T::X;    /* don't care */
constexpr T VP = T::VPP; /* the program voltage (VPP, VPPH, +25 V, 21 V, 12.75 V) */
constexpr T VE = T::VPE; /* the other high voltages (VID, VH, VHH, VPE) */

inline TruthRow row(const char* name, T ce, T oe, T pgm, T vpp, T a9, T a0, Mode mode, Pulse pulse = Pulse::NONE) {
    return TruthRow{name, ce, oe, pgm, X, vpp, a9, a0, X, mode, pulse};
}
}  // namespace tt27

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
        e.cite_read = "M27C512.pdf p.13 Table 10";
        e.cite_vcc_seq = "M27C512.pdf p.16 Table 13 note 2";
        e.cite_id = "M27C512.pdf p.8 2.9";
        e.cite_verify = "M27C512.pdf p.8 2.8";
        e.has_vid = true;                /* Table 11: VID 11.5-12.5 V */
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
        e.final_check = true;            /* Figure 4: CHECK ALL BYTES at VCC 6 V */
        e.id_other_lines_low = true;     /* 2.9: all other address lines at VIL */
        e.manufacturer_id = 0x20;        /* p.5 Table 4 */
        e.device_id = 0x3D;
        using namespace tt27;
        e.truth = {"M27C512.pdf p.5 Table 3, Table 4",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", L, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       /* Table 4: A0 VIL */
                       row("Electronic Signature, Manufacturer's Code", L, L, X, X, VE, L, Mode::ID),
                       /* Table 4: A0 VIH */
                       row("Electronic Signature, Device Code", L, L, X, X, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_M27C512(); /* 25-28 */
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
        e.cite_read = "M27C1001.pdf p.16 Table 10";
        e.cite_vcc_seq = "M27C1001.pdf p.17 Table 11 note 1";
        e.cite_id = "M27C1001.pdf p.10 2.9";
        e.cite_verify = "M27C1001.pdf p.10 2.8";
        e.vpp_read_vss_ok = true;        /* Table 2: "VCC or VSS" */
        e.has_vid = true;                /* Table 6 */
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
        e.final_check = true;            /* Figure 5: CHECK ALL BYTES at 6 V and 4.2 V */
        e.id_other_lines_low = true;     /* 2.9 */
        e.id_vpp_at_vcc = true;          /* 2.9: VPP = VCC = 5 V */
        e.manufacturer_id = 0x20;        /* p.11 Table 3 */
        e.device_id = 0x05;
        using namespace tt27;
        /* VPP "VCC or VSS" is X (VIH or VIL). */
        e.truth = {"M27C1001.pdf p.8 Table 2, p.11 Table 3",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", L, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       /* Table 3: A0 VIL */
                       row("Electronic Signature, Manufacturer's Code", L, L, H, H, VE, L, Mode::ID),
                       /* Table 3: A0 VIH */
                       row("Electronic Signature, Device Code", L, L, H, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_M27C1001(); /* 25-32 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/M27C2001.pdf (ST). The M27C1001 kind with A17 on
 * pin 30: PRESTO II, 100 us /P pulses with /E at VIL, at most 25, the verify
 * with /E and /G at VIL and VPP 12.75 V, then CHECK ALL BYTES at VCC 6 V and
 * 4.2 V. */
inline const EpromSpec& m27c2001() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "M27C2001";
        e.size = 0x40000;
        e.kind = PGM_LOW;
        e.vpp_on_oe = false;
        e.cite_modes = "Memory_Datasheets/47/M27C2001.pdf p.11 Table 2";
        e.cite_flow = "Memory_Datasheets/47/M27C2001.pdf p.9 Figure 5";
        e.cite_dc = "Memory_Datasheets/47/M27C2001.pdf p.15 Table 8";
        e.cite_ac = "Memory_Datasheets/47/M27C2001.pdf p.17 Table 11";
        e.cite_read = "Memory_Datasheets/47/M27C2001.pdf p.16 Table 10";
        e.cite_vcc_seq = "Memory_Datasheets/47/M27C2001.pdf p.17 Table 11 note 1";
        e.cite_id = "Memory_Datasheets/47/M27C2001.pdf p.10 2.9, p.11 Table 3";
        e.cite_verify = "Memory_Datasheets/47/M27C2001.pdf p.10 2.8";
        e.vpp_read_vss_ok = true;        /* Table 2: "VCC or VSS" */
        e.has_vid = true;                /* Table 8: VID 11.5-12.5 V */
        e.tpw_min_us = 95;               /* Table 11: tPLPH 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* tAVPL */
        e.t_ds_us = 2;                   /* tQVPL */
        e.t_ah_us = 0;                   /* tGHAX */
        e.t_dh_us = 2;                   /* tPHQX */
        e.t_vps_us = 2;                  /* tVPHPL */
        e.t_ces_us = 2;                  /* tELPL */
        e.t_acc_us = 1;                  /* Table 10: tAVQV 250 ns max (-25) */
        e.max_pulses = 25;               /* Figure 5 */
        e.verify_with_vpp = true;        /* 2.8: verify with VPP at 12.75 V, P at VIH */
        e.final_check = true;            /* Figure 5: CHECK ALL BYTES at 6 V and 4.2 V */
        e.id_other_lines_low = true;     /* 2.9 */
        e.id_vpp_at_vcc = true;          /* 2.9: VPP = VCC = 5 V */
        e.manufacturer_id = 0x20;        /* Table 3 */
        e.device_id = 0x61;
        using namespace tt27;
        /* VPP "VCC or VSS" is X (VIH or VIL). */
        e.truth = {"Memory_Datasheets/47/M27C2001.pdf p.11 Table 2, Table 3",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", L, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       /* Table 3: A0 VIL */
                       row("Electronic Signature, Manufacturer's Code", L, L, H, H, VE, L, Mode::ID),
                       /* Table 3: A0 VIH */
                       row("Electronic Signature, Device Code", L, L, H, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_M27C2001(); /* 25-32 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/M27C4001.pdf (SGS-Thomson). The 27256 kind on 32
 * pins: PRESTO II, 100 us /E pulses with /G at VIH, the verify with /E at VIH
 * and /G at VIL and VPP 12.75 V, at most 25, then CHECK ALL BYTES at VCC 6 V
 * and 4.2 V. No /PGM pin: A18 on pin 31. The read row has VPP at VCC or VSS,
 * so /E and /G at VIL with VPP at 12.75 V is no mode. */
inline const EpromSpec& m27c4001() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "M27C4001";
        e.size = 0x80000;
        e.kind = CE_LOW;
        e.vpp_on_oe = false;
        e.cite_modes = "Memory_Datasheets/47/M27C4001.pdf p.3 Table 3";
        e.cite_flow = "Memory_Datasheets/47/M27C4001.pdf p.8 Figure 7";
        e.cite_dc = "Memory_Datasheets/47/M27C4001.pdf p.6 Table 8";
        e.cite_ac = "Memory_Datasheets/47/M27C4001.pdf p.6 Table 9";
        e.cite_read = "Memory_Datasheets/47/M27C4001.pdf p.5 Table 7A, Table 7B";
        e.cite_vcc_seq = "Memory_Datasheets/47/M27C4001.pdf p.6 Table 9 note 1";
        e.cite_id = "Memory_Datasheets/47/M27C4001.pdf p.3 Table 4, p.8";
        e.cite_verify = "Memory_Datasheets/47/M27C4001.pdf p.3 Table 3, p.8";
        e.vpp_read_vss_ok = true;        /* Table 3: "VCC or VSS" */
        e.has_vid = true;                /* Table 8: VID 11.5-12.5 V */
        e.tpw_min_us = 95;               /* Table 9: tELEH 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* tAVEL */
        e.t_ds_us = 2;                   /* tQVEL */
        e.t_ah_us = 0;                   /* tGHAX */
        e.t_dh_us = 2;                   /* tEHQX */
        e.t_vps_us = 2;                  /* tVPHEL */
        e.t_vcs_us = 2;                  /* tVCHEL */
        e.t_qxgl_us = 2;                 /* tQXGL */
        e.t_acc_us = 1;                  /* Table 7B: tAVQV 150 ns max (-15) */
        e.max_pulses = 25;               /* Figure 7 */
        e.verify_with_vpp = true;        /* p.8: verify with VPP at 12.75 V */
        e.verify_ce_high = true;         /* Table 3: Verify /E VIH, /G VIL */
        e.verify_needs_ce_high = true;   /* Table 3: Read needs VPP at VCC or VSS */
        e.final_check = true;            /* Figure 7: CHECK ALL BYTES at 6 V and 4.2 V */
        e.id_other_lines_low = true;     /* p.8 */
        e.id_vpp_at_vcc = true;          /* p.8: VCC = VPP = 5 V */
        e.manufacturer_id = 0x20;        /* Table 4 */
        e.device_id = 0x41;
        using namespace tt27;
        /* No /PGM pin: X. VPP "VCC or VSS" is X (VIH or VIL). */
        e.truth = {"Memory_Datasheets/47/M27C4001.pdf p.3 Table 3, Table 4",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", L, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Program", L, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Verify", H, L, X, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       /* Table 4: A0 VIL */
                       row("Electronic Signature, Manufacturer's Code", L, L, X, H, VE, L, Mode::ID),
                       /* Table 4: A0 VIH */
                       row("Electronic Signature, Device Code", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_M27C4001(); /* 25-32 */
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
        e.cite_read = "2764A.pdf p.2";
        e.cite_vcc_seq = "2764A.pdf p.7 note 1";
        e.cite_id = "2764A.pdf p.5";
        e.cite_verify = "2764A.pdf p.5";
        e.has_vid = true;                /* p.7: VID 11.5-12.5 V */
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
        e.final_check = true;            /* Figure 3: Vcc = Vpp = 5 V, verify all bytes */
        e.id_other_lines_low = true;     /* p.5 */
        e.id_vpp_at_vcc = true;          /* Table 1: Vpp = Vcc */
        e.manufacturer_id = 0x89;        /* p.5 */
        e.device_id = 0x08;
        using namespace tt27;
        e.truth = {"2764A.pdf p.4 Table 1, p.5",
                   {
                       row("Read", L, L, H, H, X, X, Mode::READ),
                       row("Output Disable", L, H, H, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       row("Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* p.5: A0 VIL */
                       row("inteligent Identifier, manufacturer", L, L, H, H, VE, L, Mode::ID),
                       /* p.5: A0 VIH */
                       row("inteligent Identifier, device", L, L, H, H, VE, H, Mode::ID),
                       row("inteligent Programming", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                   }};
        e.pinout = PINOUT_I2764A(); /* 25-28 */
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
        e.cite_read = "2716.pdf p.3";
        e.cite_vcc_seq = "2716.pdf p.6 note 1";
        e.cite_id = "2716.pdf p.2 Table 1";
        e.cite_verify = "2716.pdf p.5 Verify";
        e.has_vid = false;               /* no identifier */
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
        using namespace tt27;
        /* No /PGM pin and no A9 column: X. */
        e.truth = {"2716.pdf p.2 Table 1",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       /* pulsed VIL to VIH */
                       row("Program", H, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Verify", L, L, X, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", L, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                   }};
        /* The drawing names pin 18 CE (the mode table: CE/PGM). */
        e.pinout = PINOUT_I2716(); /* 17-24 */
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
        e.cite_read = "2732A.pdf p.2";
        e.cite_vcc_seq = "2732A.pdf p.2 note 1";
        e.cite_id = "2732A.pdf p.5";
        e.cite_verify = "2732A.pdf p.5 Verify";
        e.has_vid = true;                /* p.6: VID 11.5-12.5 V */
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
        using namespace tt27;
        e.truth = {"2732A.pdf p.4 Table 1, p.5",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", L, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       /* p.4: a 50 ms active-low pulse on CE */
                       row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                       /* p.5: A0 VIL */
                       row("inteligent Identifier, manufacturer", L, L, X, X, VE, L, Mode::ID),
                       /* p.5: A0 VIH */
                       row("inteligent Identifier, device", L, L, X, X, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_I2732A(); /* 17-24 */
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
        e.cite_read = "W27C512.pdf p.6 Read AC";
        e.cite_vcc_seq = "W27C512.pdf p.7 note";
        e.cite_id = "W27C512.pdf p.3, p.8";
        e.cite_verify = "W27C512.pdf p.2 Program Verify";
        e.has_vid = true;                /* p.7: VID 11.5-12.5 V */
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
        e.final_check = true;            /* p.10-11: compare all bytes at VCC = 5 V */
        e.id_other_lines_low = true;     /* p.8: Others = VIL */
        e.manufacturer_id = 0xDA;        /* p.3 */
        e.device_id = 0x08;
        e.erase_vpe = true;              /* p.4: VPE 13.75-14.25 V on OE/VPP and A9 */
        e.tpwe_min_us = 95000;           /* p.7: TPWE 95-105 ms */
        e.tpwe_max_us = 105000;
        e.max_erase_pulses = 20;         /* p.12: Smart Erase, up to 20 pulses */
        e.t_ahc_us = 2;                  /* p.7: TAHC */
        e.cite_erase = "W27C512.pdf p.2 Erase Mode, p.12 Smart Erase";
        using namespace tt27;
        e.truth = {"W27C512.pdf p.3 Table of Operating Modes",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", L, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, X, X, X, Mode::STANDBY),
                       /* CE at VCC +- 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, X, X, X, Mode::STANDBY),
                       /* p.2: pulsing CE low starts the program */
                       row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", L, L, X, X, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                       /* p.2: pulsing CE low starts the erase; data pins high */
                       row("Erase", L, VE, X, X, VE, L, Mode::ERASE, Pulse::CE),
                       /* VCC 3.75 V: VCC is always correct */
                       row("Erase Verify", L, L, X, X, X, X, Mode::VERIFY),
                       row("Erase Inhibit", H, VE, X, X, X, X, Mode::PROGRAM_INHIBIT),
                       row("Product Identifier-manufacturer", L, L, X, X, VE, L, Mode::ID),
                       row("Product Identifier-device", L, L, X, X, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_W27C512(); /* 25-28 */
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
        e.cite_read = "Memory_Datasheets/27/TMS2516.pdf p.5";
        e.cite_vcc_seq = "Memory_Datasheets/27/TMS2516.pdf p.4 note 2";
        e.cite_id = "Memory_Datasheets/27/TMS2516.pdf p.2";
        e.cite_verify = "Memory_Datasheets/27/TMS2516.pdf p.2, p.3";
        e.has_vid = false;               /* no identifier */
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
        using namespace tt27;
        /* /CE is PD/PGM (pin 18), /OE is /CS (pin 20). */
        e.truth = {"Memory_Datasheets/27/TMS2516.pdf p.2 operation",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", X, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Power Down", H, X, X, H, X, X, Mode::STANDBY),
                       /* pulsed VIL to VIH */
                       row("Start Programming", H, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Inhibit Programming", L, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Program Verification (VPP +25 V)", L, L, X, VP, X, X, Mode::VERIFY),
                       row("Program Verification (VPP +5 V)", L, L, X, H, X, X, Mode::VERIFY),
                   }};
        /* The outputs Q1-Q8 are DQ0-DQ7. /CS (pin 20) gates the outputs as /OE
         * does, and PD/PGM (pin 18) selects the part as /CE does (p.2 mode
         * table): the tokens CS and PD (pinout.h). */
        e.pinout = PINOUT_TMS2516(); /* 17-24 */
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
        e.cite_read = "Memory_Datasheets/27/TMS2532.pdf p.5";
        e.cite_vcc_seq = "Memory_Datasheets/27/TMS2532.pdf p.4 note 2";
        e.cite_id = "Memory_Datasheets/27/TMS2532.pdf p.2";
        e.cite_verify = "Memory_Datasheets/27/TMS2532.pdf p.2";
        e.has_vid = false;
        e.tpw_min_us = 45000;            /* p.5: tw(PR) 45-55 ms */
        e.tpw_max_us = 55000;
        e.t_as_us = 2;                   /* p.5: tsu(A), tsu(D), th(A), th(D) */
        e.t_ds_us = 2;
        e.t_ah_us = 2;
        e.t_dh_us = 2;
        e.t_acc_us = 1;                  /* p.5: 450 ns max */
        e.max_pulses = 0;                /* p.2: one 50 ms pulse per location */
        using namespace tt27;
        /* No chip select: pin 18 is A11 (/CE X). /OE is PD/PGM (pin 20). */
        e.truth = {"Memory_Datasheets/27/TMS2532.pdf p.2 operation",
                   {
                       row("Read", X, L, X, H, X, X, Mode::READ),
                       row("Output Disable", X, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Power Down", X, H, X, H, X, X, Mode::STANDBY),
                       /* pulsed VIH to VIL */
                       row("Start Programming", X, L, X, VP, X, X, Mode::PROGRAM, Pulse::OE),
                       row("Inhibit Programming", X, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                   }};
        /* The outputs Q1-Q8 are DQ0-DQ7. */
        e.pinout = PINOUT_TMS2532(); /* 17-24 */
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
    e.has_vid = false;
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
        e.cite_read = "Memory_Datasheets/29/AM2716.pdf p.2";
        e.cite_vcc_seq = "Memory_Datasheets/29/AM2716.pdf p.2 note 1";
        e.cite_id = "Memory_Datasheets/29/AM2716.pdf p.1";
        e.cite_verify = "Memory_Datasheets/29/AM2716.pdf p.5";
        e.vpp_switch = VPP_SWITCH_OE_CE_HIGH; /* p.4 note 2 */
        e.cite_vpp_switch = "Memory_Datasheets/29/AM2716.pdf p.4 note 2";
        using namespace tt27;
        e.truth = {"Memory_Datasheets/29/AM2716.pdf p.1 MODE SELECTION",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       /* pulsed VIL to VIH */
                       row("Program", H, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", L, L, X, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", L, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                   }};
        e.pinout = PINOUT_AM2716(); /* 17-24 */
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
        e.cite_read = "Memory_Datasheets/29/MBM2716.pdf p.3";
        e.cite_vcc_seq = "Memory_Datasheets/29/MBM2716.pdf p.2 note 1";
        e.cite_id = "Memory_Datasheets/29/MBM2716.pdf p.2";
        e.cite_verify = "Memory_Datasheets/29/MBM2716.pdf p.2";
        e.vpp_switch = VPP_SWITCH_OE_CE_HIGH; /* p.5 note 2 */
        e.cite_vpp_switch = "Memory_Datasheets/29/MBM2716.pdf p.5 note 2";
        e.vpp_read_vss_ok = true;        /* the read rows: VPP 0 V to VCC + 0.6 V */
        using namespace tt27;
        e.truth = {"Memory_Datasheets/29/MBM2716.pdf p.2 FUNCTIONS AND PIN CONNECTIONS",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Stand By", H, X, X, H, X, X, Mode::STANDBY),
                       /* pulsed VIL to VIH */
                       row("Program", H, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", L, L, X, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", L, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                   }};
        e.pinout = PINOUT_MBM2716(); /* 17-24 */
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
        e.cite_read = "Memory_Datasheets/29/NMC27C16.pdf p.3";
        e.cite_vcc_seq = "Memory_Datasheets/29/NMC27C16.pdf p.6 note 2";
        e.cite_id = "Memory_Datasheets/29/NMC27C16.pdf p.7";
        e.cite_verify = "Memory_Datasheets/29/NMC27C16.pdf p.7";
        using namespace tt27;
        e.truth = {"Memory_Datasheets/29/NMC27C16.pdf p.7 Table I",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       /* pulsed VIL to VIH */
                       row("Program", H, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", L, L, X, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", L, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Output Disable", X, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                   }};
        /* The drawing names pin 18 CE. */
        e.pinout = PINOUT_NMC27C16(); /* 17-24 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/M2716.pdf (ST, November 2000). The program pin is
 * EP (pin 18). Table 3: VPP is at VCC for every mode other than the
 * programming modes, and the verify is with VPP at 25 V or at 5 V. */
inline const EpromSpec& m2716() {
    static EpromSpec s = [] {
        EpromSpec e = nmos2716("M2716");
        e.cite_modes = "Memory_Datasheets/47/M2716.pdf p.3";      /* Table 3 */
        e.cite_flow = "Memory_Datasheets/47/M2716.pdf p.2, p.3";
        e.cite_dc = "Memory_Datasheets/47/M2716.pdf p.5";         /* Table 7: VPP 25 V +- 1 V, VCC 5 V +- 5 % */
        e.cite_ac = "Memory_Datasheets/47/M2716.pdf p.6";         /* Table 8: tPHPL 45-55 ms, 2 us setups and holds */
        e.cite_read = "Memory_Datasheets/47/M2716.pdf p.5";       /* Table 6 */
        e.cite_vcc_seq = "Memory_Datasheets/47/M2716.pdf p.6 Table 8 note 1";
        e.cite_id = "Memory_Datasheets/47/M2716.pdf p.3";
        e.cite_verify = "Memory_Datasheets/47/M2716.pdf p.3";
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/M2716.pdf p.3 Table 3",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       /* EP pulsed VIL to VIH */
                       row("Program", H, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       /* VPP at VPP or at VCC */
                       row("Verify", L, L, X, VP, X, X, Mode::VERIFY),
                       row("Verify at VCC", L, L, X, H, X, X, Mode::VERIFY),
                       row("Program Inhibit", L, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Deselect", X, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                   }};
        /* The drawing names pin 18 EP (CE/PGM) and pin 20 G (OE). */
        e.pinout = PINOUT_M2716(); /* 17-24 */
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
        e.cite_read = "Memory_Datasheets/29/NMC27C16B.pdf p.3";
        e.cite_vcc_seq = "Memory_Datasheets/29/NMC27C16B.pdf p.5 note 2";
        e.cite_id = "Memory_Datasheets/29/NMC27C16B.pdf p.8";
        e.cite_verify = "Memory_Datasheets/29/NMC27C16B.pdf p.8";
        e.has_vid = true;                /* p.8: 12.0 V +- 0.5 V */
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
        e.final_check = true;            /* p.6: VCC = VPP = 5 V, verify all bytes */
        e.vpp_5v_outside_program = true; /* p.7: VPP at VCC in the other modes */
        e.id_other_lines_low = true;     /* p.8 */
        e.manufacturer_id = 0x8F;        /* p.8 Table III */
        e.device_id = 0x80;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/29/NMC27C16B.pdf p.7 Table I, p.8 Table III",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       row("Output Disable", X, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       /* p.8: a TTL high-level pulse on CE/PGM */
                       row("Program", H, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", L, L, X, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", L, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* p.8: A9 at 12 V, CE and OE at VIL, VPP at VCC (p.7) */
                       row("Manufacturer Code", L, L, X, H, VE, L, Mode::ID),
                       row("Device Code", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_NMC27C16B(); /* 17-24 */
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
        e.cite_read = "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.9";
        e.cite_vcc_seq = "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.12 note 2";
        e.cite_id = "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.5, p.12";
        e.cite_verify = "Memory_Datasheets/29/AM2716B-AM2732B.pdf p.5";
        e.has_vid = true;                /* p.12: VID */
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
        e.final_check = true;            /* p.5, p.11 */
        e.vpp_5v_outside_program = true; /* p.6: VPP = VCC in standby */
        e.id_other_lines_low = true;     /* p.5 */
        e.manufacturer_id = 0x01;        /* p.12 Table 4 */
        e.device_id = 0x86;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/29/AM2716B-AM2732B.pdf p.6 Table 1, p.12 Table 4",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       /* as printed: the same levels as Program Inhibit (see the spec comment) */
                       row("Program", L, H, X, VP, X, X, Mode::PROGRAM),
                       row("Program Verify", L, L, X, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", L, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* Table 4: A0 VIL */
                       row("Auto Select, Manufacturer Code", L, L, X, H, VE, L, Mode::ID),
                       /* Table 4: A0 VIH */
                       row("Auto Select, Am2716B Device Code", L, L, X, H, VE, H, Mode::ID),
                   }};
        /* Note 1: pin 20 OE, note 2: pin 21 VPP. */
        e.pinout = PINOUT_AM2716B(); /* 17-24 */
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
        e.vpp_5v_outside_program = false;
        e.t_oes_us = 0;
        e.t_vps_us = 2;                  /* p.12: tOES, the OE/VPP setup */
        e.device_id = 0x07;              /* p.12 Table 4 */
        using namespace tt27;
        e.truth = {"Memory_Datasheets/29/AM2716B-AM2732B.pdf p.6 Table 2, p.12 Table 4",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", L, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       /* the program pulse on CE/PGM (the CE_LOW kind) */
                       row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", L, L, X, X, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                       /* Table 4: A0 VIL */
                       row("Auto Select, Manufacturer Code", L, L, X, X, VE, L, Mode::ID),
                       /* Table 4: A0 VIH */
                       row("Auto Select, Am2732B Device Code", L, L, X, X, VE, H, Mode::ID),
                   }};
        /* Note 1: pin 20 OE/VPP, note 2: pin 21 A11. */
        e.pinout = PINOUT_AM2732B(); /* 17-24 */
        return e;
    }();
    return s;
}

/* The 2732 kind: /CE pin 18 pulsed low with OE/VPP (pin 20) at VPP. */
inline EpromSpec g2732(const char* part, uint64_t tpw_min, uint64_t tpw_max) {
    EpromSpec e{};
    e.part = part;
    e.size = 0x1000;
    e.kind = CE_LOW;
    e.vpp_on_oe = true;
    e.has_vid = false;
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
 * tPW at most 55 ms, no setup or hold time. */
inline const EpromSpec& i2732() {
    static EpromSpec s = [] {
        EpromSpec e = g2732("2732", 0, 55000);
        e.cite_modes = "Memory_Datasheets/30/2732.pdf p.3, p.6";
        e.cite_flow = "Memory_Datasheets/30/2732.pdf p.6";
        e.cite_dc = "Memory_Datasheets/30/2732.pdf p.3";
        e.cite_ac = "Memory_Datasheets/30/2732.pdf p.6";
        e.cite_read = "Memory_Datasheets/30/2732.pdf p.5";
        e.cite_vcc_seq = "Memory_Datasheets/30/2732.pdf p.6";
        e.cite_id = "Memory_Datasheets/30/2732.pdf p.3";
        e.cite_verify = "Memory_Datasheets/30/2732.pdf p.6";
        using namespace tt27;
        e.truth = {"Memory_Datasheets/30/2732.pdf p.6 Table 1",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       /* p.6: a 50 ms active-low pulse on CE */
                       row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", L, L, X, X, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                   }};
        e.pinout = PINOUT_I2732(); /* 17-24 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/30/ETC2732.pdf (SGS, June 1988). */
inline const EpromSpec& etc2732() {
    static EpromSpec s = [] {
        EpromSpec e = g2732("ETC2732", 45000, 55000);
        e.cite_modes = "Memory_Datasheets/30/ETC2732.pdf p.2, p.5";
        e.cite_flow = "Memory_Datasheets/30/ETC2732.pdf p.5";
        e.cite_dc = "Memory_Datasheets/30/ETC2732.pdf p.8";
        e.cite_ac = "Memory_Datasheets/30/ETC2732.pdf p.8";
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
        using namespace tt27;
        e.truth = {"Memory_Datasheets/30/ETC2732.pdf p.5 OPERATING MODES",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       /* p.5: a 50 ms active-low pulse on CE */
                       row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", L, L, X, X, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                   }};
        e.pinout = PINOUT_ETC2732(); /* 17-24 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/30/M2732A.pdf (ST, July 1994). */
inline const EpromSpec& m2732a() {
    static EpromSpec s = [] {
        EpromSpec e = g2732("M2732A", 45000, 55000);
        e.cite_modes = "Memory_Datasheets/30/M2732A.pdf p.3";
        e.cite_flow = "Memory_Datasheets/30/M2732A.pdf p.3";
        e.cite_dc = "Memory_Datasheets/30/M2732A.pdf p.6";
        e.cite_ac = "Memory_Datasheets/30/M2732A.pdf p.6";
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
        using namespace tt27;
        e.truth = {"Memory_Datasheets/30/M2732A.pdf p.3 Table 3",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Verify", L, L, X, X, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                   }};
        e.pinout = PINOUT_M2732A(); /* 17-24 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/30/MBM2732.pdf (Fujitsu, no date). */
inline const EpromSpec& mbm2732() {
    static EpromSpec s = [] {
        EpromSpec e = g2732("MBM2732", 45000, 55000);
        e.cite_modes = "Memory_Datasheets/30/MBM2732.pdf p.3";
        e.cite_flow = "Memory_Datasheets/30/MBM2732.pdf p.5";
        e.cite_dc = "Memory_Datasheets/30/MBM2732.pdf p.6";
        e.cite_ac = "Memory_Datasheets/30/MBM2732.pdf p.6, p.7";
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
        using namespace tt27;
        e.truth = {"Memory_Datasheets/30/MBM2732.pdf p.3 FUNCTIONS AND PIN CONNECTIONS",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Stand By", H, X, X, X, X, X, Mode::STANDBY),
                       /* the program pulse on CE (the CE_LOW kind) */
                       row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", L, L, X, X, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                   }};
        /* The outputs O1-O8 are DQ0-DQ7. */
        e.pinout = PINOUT_MBM2732(); /* 17-24 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/M2732A_INTEL.pdf (Intel). The military M2732A: VPP
 * 21 V, one CE low pulse of 45-55 ms per byte. The file has no rule for the
 * order of VCC and VPP. */
inline const EpromSpec& m2732a_intel() {
    static EpromSpec s = [] {
        EpromSpec e = g2732("M2732A@INTEL", 45000, 55000);
        e.cite_modes = "Memory_Datasheets/47/M2732A_INTEL.pdf p.4";  /* Table 1 */
        e.cite_flow = "Memory_Datasheets/47/M2732A_INTEL.pdf p.4, p.5";
        e.cite_dc = "Memory_Datasheets/47/M2732A_INTEL.pdf p.5";
        e.cite_ac = "Memory_Datasheets/47/M2732A_INTEL.pdf p.6";
        e.cite_read = "Memory_Datasheets/47/M2732A_INTEL.pdf p.2";
        e.cite_id = "Memory_Datasheets/47/M2732A_INTEL.pdf p.4";
        e.cite_verify = "Memory_Datasheets/47/M2732A_INTEL.pdf p.5";
        e.t_as_us = 2;                   /* p.6 */
        e.t_ds_us = 2;
        e.t_ah_us = 0;
        e.t_dh_us = 2;
        e.t_vps_us = 2;                  /* tOES */
        e.t_vph_us = 2;                  /* tOEH */
        e.t_vr_us = 2;                   /* tVR */
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/M2732A_INTEL.pdf p.4 Table 1",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", L, L, X, X, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                   }};
        e.pinout = PINOUT_M2732A_INTEL(); /* 17-24 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/MBM2732A.pdf (Fujitsu, no date). VPP 21 V (25 V for
 * the -35 and -35X), one CE low pulse of 45-55 ms per byte. */
inline const EpromSpec& mbm2732a() {
    static EpromSpec s = [] {
        EpromSpec e = g2732("MBM2732A", 45000, 55000);
        e.cite_modes = "Memory_Datasheets/47/MBM2732A.pdf p.2";
        e.cite_flow = "Memory_Datasheets/47/MBM2732A.pdf p.4";
        e.cite_dc = "Memory_Datasheets/47/MBM2732A.pdf p.5";
        e.cite_ac = "Memory_Datasheets/47/MBM2732A.pdf p.5, p.6";
        e.cite_read = "Memory_Datasheets/47/MBM2732A.pdf p.3";
        e.cite_vcc_seq = "Memory_Datasheets/47/MBM2732A.pdf p.5 note 1";
        e.cite_id = "Memory_Datasheets/47/MBM2732A.pdf p.2";
        e.cite_verify = "Memory_Datasheets/47/MBM2732A.pdf p.2";
        e.t_as_us = 2;                   /* p.5 */
        e.t_ds_us = 2;
        e.t_ah_us = 0;
        e.t_ah_vpp_held_us = 2;          /* p.6 note: waveform No. 2, tAH more than 2 us */
        e.t_dh_us = 2;
        e.t_vps_us = 2;                  /* tOES */
        e.t_vph_us = 2;                  /* tOEH */
        e.t_vr_us = 2;                   /* tVR */
        e.vpp_switch = VPP_SWITCH_CE_LOW; /* p.5 note 2 */
        e.cite_vpp_switch = "Memory_Datasheets/47/MBM2732A.pdf p.5 note 2";
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/MBM2732A.pdf p.2 FUNCTIONS AND PIN CONNECTIONS",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", L, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Stand By", H, X, X, X, X, X, Mode::STANDBY),
                       row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", L, L, X, X, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                   }};
        /* The outputs O1-O8 are DQ0-DQ7. */
        e.pinout = PINOUT_MBM2732A(); /* 17-24 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/NMC2732.pdf (National, preliminary). VPP 25 V, one CE
 * low pulse of 45-55 ms per byte. The file has no rule for the order of VCC
 * and VPP. */
inline const EpromSpec& nmc2732() {
    static EpromSpec s = [] {
        EpromSpec e = g2732("NMC2732", 45000, 55000);
        e.cite_modes = "Memory_Datasheets/47/NMC2732.pdf p.5";     /* Table I, Table II */
        e.cite_flow = "Memory_Datasheets/47/NMC2732.pdf p.5";
        e.cite_dc = "Memory_Datasheets/47/NMC2732.pdf p.4";
        e.cite_ac = "Memory_Datasheets/47/NMC2732.pdf p.4";
        e.cite_read = "Memory_Datasheets/47/NMC2732.pdf p.2";
        e.cite_id = "Memory_Datasheets/47/NMC2732.pdf p.5";
        e.cite_verify = "Memory_Datasheets/47/NMC2732.pdf p.5";
        e.t_as_us = 2;                   /* p.4 */
        e.t_ds_us = 2;
        e.t_ah_us = 0;
        e.t_dh_us = 2;
        e.t_vps_us = 2;                  /* tOES */
        e.t_vph_us = 2;                  /* tOEH */
        e.t_vr_us = 2;                   /* tVR */
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/NMC2732.pdf p.5 Table I, Table II",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", L, L, X, X, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                   }};
        e.pinout = PINOUT_NMC2732(); /* 17-24 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/NMC27C32.pdf (National). VPP 25 V, one CE low pulse
 * per byte: 45-55 ms on the NMC27C32, 9-11 ms on the NMC27C32H (p.5). */
inline EpromSpec nmc27c32_kind(const char* part, uint64_t tpw_min_us, uint64_t tpw_max_us) {
    EpromSpec e = g2732(part, tpw_min_us, tpw_max_us);
    e.cite_modes = "Memory_Datasheets/47/NMC27C32.pdf p.7";      /* Table I */
    e.cite_flow = "Memory_Datasheets/47/NMC27C32.pdf p.7";
    e.cite_dc = "Memory_Datasheets/47/NMC27C32.pdf p.5";
    e.cite_ac = "Memory_Datasheets/47/NMC27C32.pdf p.5";
    e.cite_read = "Memory_Datasheets/47/NMC27C32.pdf p.3";
    e.cite_vcc_seq = "Memory_Datasheets/47/NMC27C32.pdf p.6 note 2";
    e.cite_id = "Memory_Datasheets/47/NMC27C32.pdf p.7";
    e.cite_verify = "Memory_Datasheets/47/NMC27C32.pdf p.7";
    e.t_as_us = 2;                       /* p.5 */
    e.t_ds_us = 2;
    e.t_ah_us = 0;
    e.t_dh_us = 2;
    e.t_vps_us = 2;                      /* tOES */
    e.t_vph_us = 2;                      /* tOEH */
    e.t_vr_us = 2;                       /* tVR */
    using namespace tt27;
    e.truth = {"Memory_Datasheets/47/NMC27C32.pdf p.7 Table I",
               {
                   row("Read", L, L, X, X, X, X, Mode::READ),
                   row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                   row("Output Disable", X, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                   row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                   row("Program Verify", L, L, X, X, X, X, Mode::VERIFY),
                   row("Program Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
               }};
    e.pinout = PINOUT_NMC27C32(); /* 17-24 */
    return e;
}

inline const EpromSpec& nmc27c32() {
    static EpromSpec s = nmc27c32_kind("NMC27C32", 45000, 55000);
    return s;
}

inline const EpromSpec& nmc27c32h() {
    static EpromSpec s = nmc27c32_kind("NMC27C32H", 9000, 11000);
    return s;
}

/* Memory_Datasheets/30/TMS2732A.pdf (TI, revised February 1988). VPP 21 V
 * like the Intel 2732A, but a 10 ms pulse (9-11 ms). */
inline const EpromSpec& tms2732a() {
    static EpromSpec s = [] {
        EpromSpec e = g2732("TMS2732A", 9000, 11000);
        e.cite_modes = "Memory_Datasheets/30/TMS2732A.pdf p.2";
        e.cite_flow = "Memory_Datasheets/30/TMS2732A.pdf p.2";
        e.cite_dc = "Memory_Datasheets/30/TMS2732A.pdf p.5";
        e.cite_ac = "Memory_Datasheets/30/TMS2732A.pdf p.5";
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
        using namespace tt27;
        e.truth = {"Memory_Datasheets/30/TMS2732A.pdf p.2 operation",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", X, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Power Down (Standby)", H, X, X, X, X, X, Mode::STANDBY),
                       /* p.2: a 10 ms low-level pulse on E */
                       row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verification", L, L, X, X, X, X, Mode::VERIFY),
                       row("Inhibit Programming", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                   }};
        /* The outputs Q1-Q8 are DQ0-DQ7. */
        e.pinout = PINOUT_TMS2732A(); /* 17-24 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/30/NMC27C32B.pdf (National, December 1996). The fast
 * algorithm: 100 us pulses with OE/VPP at 12.75 V and VCC 6.25 V, up to 25
 * (p.6 Figure 1, p.7), then a verify of all bytes at VCC 5.0 V. */
inline const EpromSpec& nmc27c32b() {
    static EpromSpec s = [] {
        EpromSpec e = g2732("NMC27C32B", 95, 105);
        e.cite_modes = "Memory_Datasheets/30/NMC27C32B.pdf p.7";
        e.cite_flow = "Memory_Datasheets/30/NMC27C32B.pdf p.6, p.7";
        e.cite_dc = "Memory_Datasheets/30/NMC27C32B.pdf p.5";
        e.cite_ac = "Memory_Datasheets/30/NMC27C32B.pdf p.5";
        e.cite_read = "Memory_Datasheets/30/NMC27C32B.pdf p.3";
        e.cite_vcc_seq = "Memory_Datasheets/30/NMC27C32B.pdf p.5 note 2";
        e.cite_id = "Memory_Datasheets/30/NMC27C32B.pdf p.8";
        e.cite_verify = "Memory_Datasheets/30/NMC27C32B.pdf p.7";
        e.has_vid = true;                /* p.8 */
        e.t_as_us = 1;                   /* p.5 */
        e.t_ds_us = 1;
        e.t_ah_us = 0;
        e.t_dh_us = 1;
        e.t_vps_us = 1;                  /* tOES */
        e.t_vph_us = 1;                  /* tOEH */
        e.t_vr_us = 1;                   /* tVR */
        e.max_pulses = 25;
        e.final_check = true;            /* p.6: VCC = 5.0 V, verify all bytes */
        e.id_other_lines_low = true;     /* p.8 */
        e.manufacturer_id = 0x8F;        /* p.8 */
        e.device_id = 0x01;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/30/NMC27C32B.pdf p.7 Table I, p.8 Table II",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       /* p.7: an active-low pulse on CE */
                       row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", L, L, X, X, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                       row("Output Disable", X, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       /* p.8: A9 at 12 V, CE and OE at VIL */
                       row("Manufacturer Code", L, L, X, X, VE, L, Mode::ID),
                       row("Device Code", L, L, X, X, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_NMC27C32B(); /* 17-24 */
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
    e.vpp_read_any = true;           /* the read row: VPP X */
    e.has_vid = true;                /* "VH = 12.0 V +- 0.5 V" */
    e.tpw_min_us = 0;                /* "100 us" pulses, no range given */
    e.tpw_max_us = kNoMaxUs;
    e.t_acc_us = 1;
    e.max_pulses = kNoPulseLimit;    /* "until it verifies or the maximum pulses allowed is reached" */
    e.verify_with_vpp = true;        /* the verify row: VPP at the program level */
    e.final_check = true;            /* "verified at VCC = VPP = 5.25 V" */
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
        e.cite_read = "Memory_Datasheets/18/AM27C256.pdf p.10";
        e.cite_vcc_seq = "Memory_Datasheets/18/AM27C256.pdf p.8 note 1";
        e.cite_id = "Memory_Datasheets/18/AM27C256.pdf p.5, p.6";
        e.cite_verify = "Memory_Datasheets/18/AM27C256.pdf p.5, p.6";
        e.verify_ce_high = true;         /* p.6: Program Verify CE# VIH, OE# VIL, VPP */
        e.device_id = 0x10;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/18/AM27C256.pdf p.6 MODE SELECT TABLE",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", X, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, X, X, X, Mode::STANDBY),
                       /* CE# at VCC +- 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, X, X, X, Mode::STANDBY),
                       /* p.5: the program pulse on CE# */
                       row("Program", L, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", H, L, X, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 3: the other address lines VIL */
                       row("Autoselect, Manufacturer Code", L, L, X, X, VE, L, Mode::ID),
                       row("Autoselect, Device Code", L, L, X, X, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_AM27C256(); /* 25-28 */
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
        e.cite_read = "Memory_Datasheets/20/AM27C128.pdf p.10";
        e.cite_vcc_seq = "Memory_Datasheets/20/AM27C128.pdf p.8 note 1";
        e.cite_id = "Memory_Datasheets/20/AM27C128.pdf p.5, p.6";
        e.cite_verify = "Memory_Datasheets/20/AM27C128.pdf p.5, p.6";
        e.pgm_overlap = true;
        e.pgm_oe_any = true;             /* p.6: Program OE# X */
        e.id_any_mask = 1u << 13;        /* p.6 note: A13 = X (p.5 text: all other lines VIL) */
        e.device_id = 0x16;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/20/AM27C128.pdf p.6 MODE SELECT TABLE",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", X, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, X, X, X, Mode::STANDBY),
                       /* CE# at VCC +- 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, X, X, X, Mode::STANDBY),
                       /* CE# and PGM# at VIL: the pulse on PGM# */
                       row("Program", L, X, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 3: A1-A8, A10-A12 VIL, A13 X (the address of the row is 0) */
                       row("Autoselect, Manufacturer Code", L, L, X, X, VE, L, Mode::ID),
                       row("Autoselect, Device Code", L, L, X, X, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_AM27C128(); /* 25-28 */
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
        e.cite_read = "Memory_Datasheets/20/AM27C64.pdf p.10";
        e.cite_vcc_seq = "Memory_Datasheets/20/AM27C64.pdf p.8 note 1";
        e.cite_id = "Memory_Datasheets/20/AM27C64.pdf p.5, p.6";
        e.cite_verify = "Memory_Datasheets/20/AM27C64.pdf p.5, p.6";
        e.pgm_overlap = true;
        e.pgm_oe_any = true;             /* p.6: Program OE# X */
        e.device_id = 0x15;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/20/AM27C64.pdf p.6 MODE SELECT TABLE",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", X, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, X, X, X, Mode::STANDBY),
                       /* CE# at VCC +- 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, X, X, X, Mode::STANDBY),
                       /* CE# and PGM# at VIL: the pulse on PGM# */
                       row("Program", L, X, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 3: the other address lines VIL */
                       row("Autoselect, Manufacturer Code", L, L, X, X, VE, L, Mode::ID),
                       row("Autoselect, Device Code", L, L, X, X, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_AM27C64(); /* 25-28 */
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
        e.cite_read = "Memory_Datasheets/24/AM27C020.pdf p.10";
        e.cite_vcc_seq = "Memory_Datasheets/24/AM27C020.pdf p.8 note 1";
        e.cite_id = "Memory_Datasheets/24/AM27C020.pdf p.5, p.6";
        e.cite_verify = "Memory_Datasheets/24/AM27C020.pdf p.5, p.6";
        e.pgm_overlap = true;
        e.device_id = 0x97;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/24/AM27C020.pdf p.6 MODE SELECT TABLE",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", X, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, X, X, X, Mode::STANDBY),
                       /* CE# at VCC +- 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, X, X, X, Mode::STANDBY),
                       /* CE# and PGM# at VIL: the pulse on PGM# */
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 3: the other address lines VIL */
                       row("Autoselect, Manufacturer Code", L, L, X, X, VE, L, Mode::ID),
                       row("Autoselect, Device Code", L, L, X, X, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_AM27C020(); /* 25-32 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/AM27C010.pdf (AMD). As the AM27C020: PGM# on pin
 * 31, pin 30 NC. */
inline const EpromSpec& am27c010() {
    static EpromSpec s = [] {
        EpromSpec e = amd_flashrite("AM27C010", 0x20000, PGM_LOW, false);
        e.cite_modes = "Memory_Datasheets/47/AM27C010.pdf p.6";
        e.cite_flow = "Memory_Datasheets/47/AM27C010.pdf p.5";
        e.cite_dc = "Memory_Datasheets/47/AM27C010.pdf p.5";
        e.cite_ac = "Memory_Datasheets/47/AM27C010.pdf p.5";
        e.cite_read = "Memory_Datasheets/47/AM27C010.pdf p.10";
        e.cite_vcc_seq = "Memory_Datasheets/47/AM27C010.pdf p.8 note 1";
        e.cite_id = "Memory_Datasheets/47/AM27C010.pdf p.5, p.6";
        e.cite_verify = "Memory_Datasheets/47/AM27C010.pdf p.5, p.6";
        e.pgm_overlap = true;
        e.device_id = 0x0E;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/AM27C010.pdf p.6 MODE SELECT TABLE",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", X, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, X, X, X, Mode::STANDBY),
                       /* CE# at VCC +- 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, X, X, X, Mode::STANDBY),
                       /* CE# and PGM# at VIL: the pulse on PGM# */
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 3: the other address lines VIL */
                       row("Autoselect, Manufacturer Code", L, L, X, X, VE, L, Mode::ID),
                       row("Autoselect, Device Code", L, L, X, X, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_AM27C010();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/AM27H010.pdf (AMD, high-speed CMOS EPROM, a scan).
 * The program rules of the AM27C010 (p.6, note 4 of p.7: the same Flashrite
 * algorithm). The mode select table differs: the read, output disable and
 * standby rows have VPP at VIH, and the autoselect rows VPP at VCC. */
inline const EpromSpec& am27h010() {
    static EpromSpec s = [] {
        EpromSpec e = amd_flashrite("AM27H010", 0x20000, PGM_LOW, false);
        e.cite_modes = "Memory_Datasheets/47/AM27H010.pdf p.7";
        e.cite_flow = "Memory_Datasheets/47/AM27H010.pdf p.6";
        e.cite_dc = "Memory_Datasheets/47/AM27H010.pdf p.6";
        e.cite_ac = "Memory_Datasheets/47/AM27H010.pdf p.6";
        e.cite_read = "Memory_Datasheets/47/AM27H010.pdf p.10";
        e.cite_vcc_seq = "Memory_Datasheets/47/AM27H010.pdf p.10 note 1";
        e.cite_id = "Memory_Datasheets/47/AM27H010.pdf p.6, p.7";
        e.cite_verify = "Memory_Datasheets/47/AM27H010.pdf p.6, p.7";
        e.vpp_read_any = false;          /* p.7: the read row has VPP at VIH */
        e.id_vpp_at_vcc = true;          /* p.7: the autoselect rows have VPP at VCC */
        e.pgm_overlap = true;
        e.device_id = 0x0E;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/AM27H010.pdf p.7 MODE SELECT TABLE",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, H, X, X, Mode::STANDBY),
                       /* CE# and PGM# at VIL: the pulse on PGM# */
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 3: the other address lines VIL */
                       row("Auto Select, Manufacturer Code", L, L, X, H, VE, L, Mode::ID),
                       row("Auto Select, Device Code", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_AM27H010();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/AM27C040.pdf (AMD, Rev E). The 27256 kind on 32
 * pins: CE#/PGM# on pin 22, A18 on pin 31. Conflict: the mode select table
 * (p.6) gives the Program Verify row with CE#/PGM# at VIL, and the Program
 * Verify text (p.5) gives CE#/PGM# at VIH. The model accepts both. */
inline const EpromSpec& am27c040() {
    static EpromSpec s = [] {
        EpromSpec e = amd_flashrite("AM27C040", 0x80000, CE_LOW, false);
        e.cite_modes = "Memory_Datasheets/47/AM27C040.pdf p.6";
        e.cite_flow = "Memory_Datasheets/47/AM27C040.pdf p.5";
        e.cite_dc = "Memory_Datasheets/47/AM27C040.pdf p.5";
        e.cite_ac = "Memory_Datasheets/47/AM27C040.pdf p.5";
        e.cite_read = "Memory_Datasheets/47/AM27C040.pdf p.10";
        e.cite_vcc_seq = "Memory_Datasheets/47/AM27C040.pdf p.8 note 1";
        e.cite_id = "Memory_Datasheets/47/AM27C040.pdf p.5, p.6";
        e.cite_verify = "Memory_Datasheets/47/AM27C040.pdf p.5, p.6";
        e.verify_ce_high = true;         /* p.5: the verify with CE#/PGM# at VIH */
        e.device_id = 0x9B;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/AM27C040.pdf p.6 MODE SELECT TABLE",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", L, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, X, X, X, Mode::STANDBY),
                       /* CE#/PGM# at VCC +- 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, X, X, X, Mode::STANDBY),
                       /* p.5: the program pulse on CE#/PGM# */
                       row("Program", L, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", L, L, X, VP, X, X, Mode::VERIFY),
                       /* The table gives OE# X. With OE# at VIL the row is the p.5 verify. */
                       row("Program Inhibit", H, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 3: the other address lines VIL */
                       row("Auto Select, Manufacturer Code", L, L, X, X, VE, L, Mode::ID),
                       row("Auto Select, Device Code", L, L, X, X, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_AM27C040();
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
        e.cite_read = "Memory_Datasheets/23/AM27C080.pdf p.10";
        e.cite_vcc_seq = "Memory_Datasheets/23/AM27C080.pdf p.9 note 1";
        e.cite_id = "Memory_Datasheets/23/AM27C080.pdf p.6, p.7";
        e.cite_verify = "Memory_Datasheets/23/AM27C080.pdf p.6, p.7";
        e.verify_with_vpp = false;       /* G/VPP: the verify is G at VIL */
        e.device_id = 0x1C;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/23/AM27C080.pdf p.7 MODE SELECT TABLE",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", X, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, X, X, X, Mode::STANDBY),
                       /* CE/PGM at VCC + 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, X, X, X, Mode::STANDBY),
                       /* the program pulse on CE/PGM (the CE_LOW kind) */
                       row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", L, L, X, X, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 3: the other address lines VIL */
                       row("Auto Select, Manufacturer Code", L, L, X, X, VE, L, Mode::ID),
                       row("Auto Select, Device Code", L, L, X, X, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_AM27C080(); /* 25-32 */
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
        e.cite_read = "Memory_Datasheets/18/M27C256B.pdf p.17 Table 10";
        e.cite_vcc_seq = "Memory_Datasheets/18/M27C256B.pdf p.14 note 2";
        e.cite_id = "Memory_Datasheets/18/M27C256B.pdf p.10";
        e.cite_verify = "Memory_Datasheets/18/M27C256B.pdf p.10, p.11 Table 2";
        e.has_vid = true;                /* Table 8 */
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
        e.final_check = true;            /* Figure 4: CHECK ALL BYTES at 6 V and 4.2 V */
        e.id_other_lines_low = true;     /* p.10 */
        e.id_vpp_at_vcc = true;          /* p.10: VCC = VPP = 5 V */
        e.manufacturer_id = 0x20;        /* p.11 Table 3 */
        e.device_id = 0x8D;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/18/M27C256B.pdf p.11 Table 2, Table 3",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Program", L, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Verify", H, L, X, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       /* Table 3: A0 VIL */
                       row("Electronic Signature, Manufacturer's Code", L, L, X, H, VE, L, Mode::ID),
                       /* Table 3: A0 VIH */
                       row("Electronic Signature, Device Code", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_M27C256B(); /* 25-28 */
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
        e.cite_read = "Memory_Datasheets/23/M27C801.pdf p.8 Table 11";
        e.cite_vcc_seq = "Memory_Datasheets/23/M27C801.pdf p.7";
        e.cite_id = "Memory_Datasheets/23/M27C801.pdf p.10";
        e.cite_verify = "Memory_Datasheets/23/M27C801.pdf p.9";
        e.has_vid = true;                /* Table 9 */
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
        e.final_check = true;            /* Figure 8: CHECK ALL BYTES at 6 V and 4.2 V */
        e.id_other_lines_low = true;     /* p.10 */
        e.manufacturer_id = 0x20;        /* p.3 Table 4 */
        e.device_id = 0x42;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/23/M27C801.pdf p.3 Table 3, Table 4",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", L, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       /* Table 4: A0 VIL */
                       row("Electronic Signature, Manufacturer's Code", L, L, X, X, VE, L, Mode::ID),
                       /* Table 4: A0 VIH */
                       row("Electronic Signature, Device Code", L, L, X, X, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_M27C801(); /* 25-32 */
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
    e.has_vid = true;                /* p.7 VH */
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
    e.final_check = true;            /* p.4: VCC = VPP = 5.25 V */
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
        e.cite_read = "Memory_Datasheets/26/MX27C1000A.pdf p.7";
        e.cite_vcc_seq = "Memory_Datasheets/26/MX27C1000A.pdf p.2";
        e.cite_id = "Memory_Datasheets/26/MX27C1000A.pdf p.2, p.3";
        e.cite_verify = "Memory_Datasheets/26/MX27C1000A.pdf p.2, p.3";
        e.pgm_overlap = true;
        e.t_ces_us = 2;                  /* p.7 tCES */
        e.device_id = 0xCA;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/26/MX27C1000A.pdf p.3 MODE SELECT TABLE",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, H, X, X, Mode::STANDBY),
                       /* CE at VCC +- 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, H, X, X, Mode::STANDBY),
                       /* p.7: tPW is the PGM program pulse width */
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 3: the other address lines VIL */
                       row("Manufacturer Code", L, L, X, H, VE, L, Mode::ID),
                       row("Device Code(27C1000)", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_MX27C1000A(); /* 25-32 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/MX27C1000.pdf (Macronix 1993 Memory Data Book,
 * PM0155 rev 3.0, pages 8-1 to 8-12 of the MX27C1000/27C1001 section).
 * /PGM on pin 31. The program inhibit text gives the pulse on /CE with /PGM
 * at VIL, the mode table and the fast flowchart the pulse on /PGM: the model
 * takes both (the overlap). The fast programming pulse is 95-105 us at
 * VCC 6.25 V and VPP 12.75 V. The datasheet has no VCC sequencing note. */
inline const EpromSpec& mx27c1000() {
    static EpromSpec s = [] {
        EpromSpec e = mx_fast("MX27C1000", 0x20000, PGM_LOW);
        e.cite_modes = "Memory_Datasheets/47/MX27C1000.pdf p.4";
        e.cite_flow = "Memory_Datasheets/47/MX27C1000.pdf p.6";
        e.cite_dc = "Memory_Datasheets/47/MX27C1000.pdf p.9";
        e.cite_ac = "Memory_Datasheets/47/MX27C1000.pdf p.10";
        e.cite_read = "Memory_Datasheets/47/MX27C1000.pdf p.9";
        e.cite_id = "Memory_Datasheets/47/MX27C1000.pdf p.3, p.4";
        e.cite_verify = "Memory_Datasheets/47/MX27C1000.pdf p.3, p.4";
        e.pgm_overlap = true;
        e.tpw_min_us = 95;               /* p.10: tPW fast 95-105 us */
        e.tpw_max_us = 105;
        e.t_ces_us = 2;                  /* p.10 tCES */
        e.device_id = 0x0E;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/MX27C1000.pdf p.4 MODE SELECT TABLE",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, H, X, X, Mode::STANDBY),
                       /* CE at VCC +- 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, H, X, X, Mode::STANDBY),
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 3: the other address lines VIL */
                       row("Manufacturer Code", L, L, X, H, VE, L, Mode::ID),
                       row("Device Code(27C1000)", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_MX27C1000(); /* p.1 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/AT27C010.pdf (Atmel AT27C010/L, one-time programmable). /PGM on
 * pin 31. Rapid Programming: one 100 us /PGM pulse per byte without a verify, then a verify
 * and up to 10 more pulses with a verify after each, so at most 11 pulses. VCC 6.5 V and VPP
 * 13.0 V, then all bytes at VCC = VPP = 5.0 V. The Operating Modes table gives VPP X in the read,
 * standby and identification rows. */
inline const EpromSpec& at27c010() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "AT27C010";
        e.size = 0x20000;
        e.kind = PGM_LOW;
        e.cite_modes = "Memory_Datasheets/47/AT27C010.pdf p.3";
        e.cite_flow = "Memory_Datasheets/47/AT27C010.pdf p.7";
        e.cite_dc = "Memory_Datasheets/47/AT27C010.pdf p.6";
        e.cite_ac = "Memory_Datasheets/47/AT27C010.pdf p.7";
        e.cite_read = "Memory_Datasheets/47/AT27C010.pdf p.4";
        e.cite_vcc_seq = "Memory_Datasheets/47/AT27C010.pdf p.7 note 1";
        e.cite_id = "Memory_Datasheets/47/AT27C010.pdf p.3, p.7";
        e.cite_verify = "Memory_Datasheets/47/AT27C010.pdf p.3";
        e.vpp_read_any = true;           /* p.3: VPP X in the read row */
        e.has_vid = true;                /* p.3 note 3: VH 12.0 V +- 0.5 V */
        e.tpw_min_us = 95;               /* p.7: tPW 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* p.7 */
        e.t_ces_us = 2;
        e.t_oes_us = 2;
        e.t_ds_us = 2;
        e.t_ah_us = 0;
        e.t_dh_us = 2;
        e.t_vps_us = 2;
        e.t_vcs_us = 2;
        e.t_acc_us = 1;
        e.max_pulses = 11;               /* p.7: one pulse, then up to 10 with a verify */
        e.verify_with_vpp = true;        /* p.3: the verify row has VPP at the program level */
        e.final_check = true;            /* p.7: VPP and VCC at 5.0 V, all bytes read */
        e.id_other_lines_low = true;     /* p.3 note 4 */
        e.manufacturer_id = 0x1E;        /* p.7 */
        e.device_id = 0x05;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/AT27C010.pdf p.3 Operating Modes",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", X, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       row("Rapid Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("PGM Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("PGM Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 4: A1-A16 VIL */
                       row("Manufacturer Code", L, L, X, X, VE, L, Mode::ID),
                       row("Device Type", L, L, X, X, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_AT27C010(); /* p.1 */
        return e;
    }();
    return s;
}


/* Memory_Datasheets/47/AT27C020.pdf (Atmel AT27C020, one-time programmable). /PGM on
 * pin 31. Rapid Programming: one 100 us /PGM pulse per byte without a verify, then a verify
 * and up to 10 more pulses with a verify after each, so at most 11 pulses. VCC 6.5 V and VPP
 * 13.0 V, then all bytes at VCC = VPP = 5.0 V. The Operating Modes table gives VPP X in the read,
 * standby and identification rows. */
inline const EpromSpec& at27c020() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "AT27C020";
        e.size = 0x40000;
        e.kind = PGM_LOW;
        e.cite_modes = "Memory_Datasheets/47/AT27C020.pdf p.4";
        e.cite_flow = "Memory_Datasheets/47/AT27C020.pdf p.9";
        e.cite_dc = "Memory_Datasheets/47/AT27C020.pdf p.8";
        e.cite_ac = "Memory_Datasheets/47/AT27C020.pdf p.8";
        e.cite_read = "Memory_Datasheets/47/AT27C020.pdf p.5";
        e.cite_vcc_seq = "Memory_Datasheets/47/AT27C020.pdf p.8 note 1";
        e.cite_id = "Memory_Datasheets/47/AT27C020.pdf p.4, p.8";
        e.cite_verify = "Memory_Datasheets/47/AT27C020.pdf p.4";
        e.vpp_read_any = true;           /* p.4: VPP X in the read row */
        e.has_vid = true;                /* p.4 note 3: VH 12.0 V +- 0.5 V */
        e.tpw_min_us = 95;               /* p.8: tPW 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* p.8 */
        e.t_ces_us = 2;
        e.t_oes_us = 2;
        e.t_ds_us = 2;
        e.t_ah_us = 0;
        e.t_dh_us = 2;
        e.t_vps_us = 2;
        e.t_vcs_us = 2;
        e.t_acc_us = 1;
        e.max_pulses = 11;               /* p.9: one pulse, then up to 10 with a verify */
        e.verify_with_vpp = true;        /* p.4: the verify row has VPP at the program level */
        e.final_check = true;            /* p.9: VPP and VCC at 5.0 V, all bytes read */
        e.id_other_lines_low = true;     /* p.4 note 4 */
        e.manufacturer_id = 0x1E;        /* p.8 */
        e.device_id = 0x86;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/AT27C020.pdf p.4 Operating Modes",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", X, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       row("Rapid Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("PGM Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("PGM Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 4: A1-A17 VIL */
                       row("Manufacturer Code", L, L, X, X, VE, L, Mode::ID),
                       row("Device Type", L, L, X, X, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_AT27C020(); /* p.2 */
        return e;
    }();
    return s;
}


/* Memory_Datasheets/47/AT27C040.pdf (Atmel AT27C040, one-time programmable). No /PGM pin: the
 * program pulse is on /CE and pin 31 is A18. Rapid Programming: one 100 us /CE pulse per byte
 * without a verify, then a verify and up to 10 more pulses with a verify after each, so at most
 * 11 pulses. VCC 6.5 V and VPP 13.0 V, then all bytes at VCC = VPP = 5.0 V. The Operating Modes
 * table gives VPP X in the read and identification rows and /CE X in the verify row. */
inline const EpromSpec& at27c040() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "AT27C040";
        e.size = 0x80000;
        e.kind = CE_LOW;
        e.vpp_on_oe = false;
        e.cite_modes = "Memory_Datasheets/47/AT27C040.pdf p.3 Table 6-1";
        e.cite_flow = "Memory_Datasheets/47/AT27C040.pdf p.8 Figure 7-1";
        e.cite_dc = "Memory_Datasheets/47/AT27C040.pdf p.6 Table 6-3";
        e.cite_ac = "Memory_Datasheets/47/AT27C040.pdf p.7 Table 6-4";
        e.cite_read = "Memory_Datasheets/47/AT27C040.pdf p.4";
        e.cite_vcc_seq = "Memory_Datasheets/47/AT27C040.pdf p.7 Table 6-4 note 1";
        e.cite_id = "Memory_Datasheets/47/AT27C040.pdf p.3 note 4, p.7 Table 6-5";
        e.cite_verify = "Memory_Datasheets/47/AT27C040.pdf p.3 Table 6-1";
        e.vpp_read_any = true;           /* p.3: VPP X in the read row */
        e.has_vid = true;                /* p.3 note 3: VH 12.0 V +- 0.5 V */
        e.tpw_min_us = 95;               /* p.7: tPW 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* p.7 */
        e.t_oes_us = 2;
        e.t_ds_us = 2;
        e.t_ah_us = 0;
        e.t_dh_us = 2;
        e.t_vps_us = 2;
        e.t_vcs_us = 2;
        e.t_acc_us = 1;
        e.max_pulses = 11;               /* p.8: one pulse, then up to 10 with a verify */
        e.verify_with_vpp = true;        /* p.3: the verify row has VPP at the program level */
        e.verify_ce_high = true;         /* p.3: the verify row gives /CE X */
        e.final_check = true;            /* p.8: VPP and VCC at 5.0 V, all bytes read */
        e.id_other_lines_low = true;     /* p.3 note 4 */
        e.manufacturer_id = 0x1E;        /* p.7 Table 6-5 */
        e.device_id = 0x0B;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/AT27C040.pdf p.3 Table 6-1",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", X, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       row("Rapid Program", L, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("PGM Verify", L, L, X, VP, X, X, Mode::VERIFY),
                       row("PGM Inhibit", H, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 4: A1-A18 VIL */
                       row("Manufacturer Code", L, L, X, X, VE, L, Mode::ID),
                       row("Device Type", L, L, X, X, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_AT27C040(); /* p.2 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/W27C020.pdf (Winbond, Preliminary, Revision A1,
 * September 1998). An electrically erasable EPROM: /PGM on pin 31, VPP on
 * pin 1. Program at VPP 12 V with a 100 us pulse on /PGM, at most 25 (p.10).
 * Erase (p.2, p.11): VPP and A9 at 14 V, A0 and the other address pins low,
 * the data pins high, a 100 ms chip erase pulse on /PGM, at most 20. */
inline const EpromSpec& w27c020() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "W27C020";
        e.size = 0x40000;
        e.kind = PGM_LOW;
        e.cite_modes = "Memory_Datasheets/47/W27C020.pdf p.3 Table of Operating Modes";
        e.cite_flow = "Memory_Datasheets/47/W27C020.pdf p.10 Smart Programming";
        e.cite_dc = "Memory_Datasheets/47/W27C020.pdf p.7 DC Programming";
        e.cite_ac = "Memory_Datasheets/47/W27C020.pdf p.7 AC Programming/Erase";
        e.cite_read = "Memory_Datasheets/47/W27C020.pdf p.6 Read AC";
        e.cite_vcc_seq = "Memory_Datasheets/47/W27C020.pdf p.7 note";
        e.cite_id = "Memory_Datasheets/47/W27C020.pdf p.3";
        e.cite_verify = "Memory_Datasheets/47/W27C020.pdf p.2 Program Verify Mode";
        e.cite_erase = "Memory_Datasheets/47/W27C020.pdf p.2 Erase Mode, p.11 Smart Erase";
        e.has_vid = true;                /* p.7: VID 11.5-12.5 V */
        e.tpw_min_us = 95;               /* p.7: TPWP 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* TAS */
        e.t_ds_us = 2;                   /* TDS */
        e.t_ah_us = 0;                   /* TAH */
        e.t_dh_us = 2;                   /* TDH */
        e.t_oes_us = 2;                  /* TOES */
        e.t_vps_us = 2;                  /* TVPS */
        e.t_ces_us = 2;                  /* TCES */
        e.t_acc_us = 1;                  /* p.6: TACC 120 ns max */
        e.max_pulses = 25;               /* p.10: X = 25 */
        e.verify_with_vpp = true;        /* p.3: Program Verify with VPP at VPP */
        e.final_check = true;            /* p.10: compare all bytes at VCC = VPP = 5 V */
        e.id_vpp_at_vcc = true;          /* p.3: VPP = VCC in the identifier rows */
        e.manufacturer_id = 0xDA;        /* p.3 */
        e.device_id = 0x85;
        e.erase_vpe = true;              /* p.4: VPE 13.75-14.25 V on VPP and A9 */
        e.tpwe_min_us = 95000;           /* p.7: TPWE 95-105 ms */
        e.tpwe_max_us = 105000;
        e.max_erase_pulses = 20;         /* p.11: X = 20 */
        e.erase_verify_vpe = true;  /* p.2 Erase Verify Mode: VPP = VPE */
        e.t_ahc_us = 2;                  /* p.7: TAHE */
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/W27C020.pdf p.3 Table of Operating Modes",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, H, X, X, Mode::STANDBY),
                       /* CE at VCC +- 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, H, X, X, Mode::STANDBY),
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* p.2: A0 VIL; the data pins high */
                       row("Erase", L, H, L, VE, VE, L, Mode::ERASE, Pulse::WE),
                       row("Erase Verify", L, L, H, VE, X, X, Mode::VERIFY),
                       row("Erase Inhibit", H, X, X, VE, X, X, Mode::PROGRAM_INHIBIT),
                       row("Product Identifier-manufacturer", L, L, X, H, VE, L, Mode::ID),
                       row("Product Identifier-device", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_W27C020(); /* 25-32 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/TMS27C010A.pdf (TI TMS27C010A (UV) and TMS27PC010A (OTP), SMLS110C). PGM on pin 31.
 * SNAP! Pulse programming: every byte gets one 100 us PGM pulse, then an interactive verify and
 * at most 10 more pulses, so at most 11 pulses. VCC 6.5 V and VPP 13 V, then all bytes at
 * VCC = VPP = 5 V. Table 2 gives VPP = VCC in the read row and VPP = VCC in the signature rows. */
inline const EpromSpec& tms27c010a() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "TMS27C010A";
        e.size = 0x20000;
        e.kind = PGM_LOW;
        e.cite_modes = "Memory_Datasheets/47/TMS27C010A.pdf p.2 Table 2";
        e.cite_flow = "Memory_Datasheets/47/TMS27C010A.pdf p.4 Figure 1";
        e.cite_dc = "Memory_Datasheets/47/TMS27C010A.pdf p.6";
        e.cite_ac = "Memory_Datasheets/47/TMS27C010A.pdf p.8 timing requirements for programming";
        e.cite_read = "Memory_Datasheets/47/TMS27C010A.pdf p.7";
        e.cite_id = "Memory_Datasheets/47/TMS27C010A.pdf p.3, p.5 Table 3";
        e.cite_verify = "Memory_Datasheets/47/TMS27C010A.pdf p.3 program verify";
        e.has_vid = true;                /* Table 2: VH 12 V +- 0.5 V on A9 */
        e.tpw_min_us = 95;               /* p.8: tw(PGM) 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* tsu(A) */
        e.t_oes_us = 2;                  /* tsu(G) */
        e.t_ds_us = 2;                   /* tsu(D) */
        e.t_ah_us = 0;                   /* th(A) */
        e.t_dh_us = 2;                   /* th(D) */
        e.t_vps_us = 2;                  /* tsu(VPP) */
        e.t_vcs_us = 2;                  /* tsu(VCC) */
        e.t_ces_us = 2;                  /* tsu(E) */
        e.t_acc_us = 1;
        e.max_pulses = 11;               /* p.4 Figure 1: one pulse, then at most 10 with a verify */
        e.verify_with_vpp = true;        /* p.3: verify with VPP = 13 V */
        e.final_check = true;            /* p.3: all bytes at VCC = VPP = 5 V */
        e.id_other_lines_low = true;     /* p.3: all other addresses low */
        e.id_vpp_at_vcc = true;          /* Table 2: VPP = VCC in the signature mode */
        e.manufacturer_id = 0x97;        /* p.5 Table 3 */
        e.device_id = 0xD6;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/TMS27C010A.pdf p.2 Table 2",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       row("Programming", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Signature Mode, MFG Code", L, L, X, H, VE, L, Mode::ID),
                       row("Signature Mode, Device Code", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_TMS27C010A(); /* p.1 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/TMS27C020.pdf (TI TMS27C020 (UV) and TMS27PC020 (OTP)). PGM on pin 31.
 * SNAP! Pulse programming: every byte gets one 100 us PGM pulse, then an interactive verify and
 * at most 10 more pulses, so at most 11 pulses. VCC 6.5 V and VPP 13 V, then all bytes at
 * VCC = VPP = 5 V. Table 2 gives VPP X in the read row and VPP = VCC in the signature rows. */
inline const EpromSpec& tms27c020() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "TMS27C020";
        e.size = 0x40000;
        e.kind = PGM_LOW;
        e.cite_modes = "Memory_Datasheets/47/TMS27C020.pdf p.2 Table 2";
        e.cite_flow = "Memory_Datasheets/47/TMS27C020.pdf p.5 Figure 1";
        e.cite_dc = "Memory_Datasheets/47/TMS27C020.pdf p.7";
        e.cite_ac = "Memory_Datasheets/47/TMS27C020.pdf p.9 timing requirements for programming";
        e.cite_read = "Memory_Datasheets/47/TMS27C020.pdf p.8";
        e.cite_id = "Memory_Datasheets/47/TMS27C020.pdf p.3, p.4 Table 3";
        e.cite_verify = "Memory_Datasheets/47/TMS27C020.pdf p.3 program verify";
        e.vpp_read_any = true;           /* Table 2: VPP X in the read row */
        e.has_vid = true;                /* Table 2: VH 12 V +- 0.5 V on A9 */
        e.tpw_min_us = 95;               /* p.9: tw(PGM) 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* tsu(A) */
        e.t_oes_us = 2;                  /* tsu(G) */
        e.t_ds_us = 2;                   /* tsu(D) */
        e.t_ah_us = 0;                   /* th(A) */
        e.t_dh_us = 2;                   /* th(D) */
        e.t_vps_us = 2;                  /* tsu(VPP) */
        e.t_vcs_us = 2;                  /* tsu(VCC) */
        e.t_ces_us = 2;                  /* tsu(E) */
        e.t_acc_us = 1;
        e.max_pulses = 11;               /* p.5 Figure 1: one pulse, then at most 10 with a verify */
        e.verify_with_vpp = true;        /* p.3: verify with VPP = 13 V */
        e.final_check = true;            /* p.3: all bytes at VCC = VPP = 5 V */
        e.id_other_lines_low = true;     /* p.3: all other addresses low */
        e.id_vpp_at_vcc = true;          /* Table 2: VPP = VCC in the signature mode */
        e.manufacturer_id = 0x97;        /* p.4 Table 3 */
        e.device_id = 0x32;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/TMS27C020.pdf p.2 Table 2",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       row("Programming", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Signature Mode, MFG Code", L, L, X, H, VE, L, Mode::ID),
                       row("Signature Mode, Device Code", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_TMS27C020(); /* p.1 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/TMS27C040.pdf (TI TMS27C040 (UV) and TMS27PC040 (OTP)). No /PGM pin: the program pulse is on E and pin 31 is A18.
 * SNAP! Pulse programming: every byte gets one 100 us E pulse, then an interactive verify and
 * at most 10 more pulses, so at most 11 pulses. VCC 6.5 V and VPP 13 V, then all bytes at
 * VCC = VPP = 5 V. Table 2 gives VPP X in the read row, VPP = VCC in the signature rows, and
 * the verify with E at VIH and G at VIL. */
inline const EpromSpec& tms27c040() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "TMS27C040";
        e.size = 0x80000;
        e.kind = CE_LOW;
        e.vpp_on_oe = false;
        e.cite_modes = "Memory_Datasheets/47/TMS27C040.pdf p.2 Table 2";
        e.cite_flow = "Memory_Datasheets/47/TMS27C040.pdf p.4 Figure 1";
        e.cite_dc = "Memory_Datasheets/47/TMS27C040.pdf p.6";
        e.cite_ac = "Memory_Datasheets/47/TMS27C040.pdf p.7 timing requirements for programming";
        e.cite_read = "Memory_Datasheets/47/TMS27C040.pdf p.7";
        e.cite_id = "Memory_Datasheets/47/TMS27C040.pdf p.3 Table 3";
        e.cite_verify = "Memory_Datasheets/47/TMS27C040.pdf p.3 program verify";
        e.vpp_read_any = true;           /* Table 2: VPP X in the read row */
        e.has_vid = true;                /* Table 2: VH 12 V +- 0.5 V on A9 */
        e.tpw_min_us = 95;               /* p.7: tw(PGM) 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* tsu(A) */
        e.t_oes_us = 2;                  /* tsu(G) */
        e.t_ds_us = 2;                   /* tsu(D) */
        e.t_ah_us = 0;                   /* th(A) */
        e.t_dh_us = 2;                   /* th(D) */
        e.t_vps_us = 2;                  /* tsu(VPP) */
        e.t_vcs_us = 2;                  /* tsu(VCC) */
        e.t_acc_us = 1;
        e.max_pulses = 11;               /* p.4 Figure 1: one pulse, then at most 10 with a verify */
        e.verify_with_vpp = true;        /* p.3: verify with VPP = 13 V */
        e.verify_ce_high = true;         /* p.2 Table 2: Verify E VIH, G VIL */
        e.final_check = true;            /* p.3: all bytes at VCC = VPP = 5 V */
        e.id_other_lines_low = true;     /* p.3: all other addresses low */
        e.id_vpp_at_vcc = true;          /* Table 2: VPP = VCC in the signature mode */
        e.manufacturer_id = 0x97;        /* p.3 Table 3 */
        e.device_id = 0x50;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/TMS27C040.pdf p.2 Table 2",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       row("Programming", L, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Inhibit", H, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Verify", H, L, X, VP, X, X, Mode::VERIFY),
                       row("Signature Mode, MFG Code", L, L, X, H, VE, L, Mode::ID),
                       row("Signature Mode, Device Code", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_TMS27C040(); /* p.1 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/NM27C010.pdf (Fairchild NM27C010 ver. 1.1). PGM on pin 31, pin 30 not used.
 * Turbo Programming Algorithm: 50 us pulses on /PGM until the byte verifies, at most 10, at VCC 6.5 V
 * and VPP 12.75 V, then a second verify pass and a check of all bytes at VCC = VPP = 6.0 V and 4.3 V.
 * Table 1 gives VPP X in the read rows. */
inline const EpromSpec& nm27c010() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "NM27C010";
        e.size = 0x20000;
        e.kind = PGM_LOW;
        e.cite_modes = "Memory_Datasheets/47/NM27C010.pdf p.8 Table 1";
        e.cite_flow = "Memory_Datasheets/47/NM27C010.pdf p.6 Figure 1";
        e.cite_dc = "Memory_Datasheets/47/NM27C010.pdf p.5";
        e.cite_ac = "Memory_Datasheets/47/NM27C010.pdf p.4 AC programming characteristics";
        e.cite_read = "Memory_Datasheets/47/NM27C010.pdf p.7 Read Mode";
        e.cite_id = "Memory_Datasheets/47/NM27C010.pdf p.7, p.8 Table 2";
        e.cite_verify = "Memory_Datasheets/47/NM27C010.pdf p.7 Program Verify";
        e.vpp_read_any = true;           /* p.8 Table 1: VPP X in the read row */
        e.has_vid = true;                /* p.7: 12 V +- 0.5 V on A9 */
        e.tpw_min_us = 45;               /* p.4: tPW 45-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 1;                   /* p.4 */
        e.t_oes_us = 1;
        e.t_ds_us = 1;
        e.t_ah_us = 0;
        e.t_dh_us = 1;
        e.t_vps_us = 1;
        e.t_vcs_us = 1;
        e.t_ces_us = 1;                  /* p.4: tCES 1 us */
        e.t_acc_us = 1;
        e.max_pulses = 10;               /* p.7: up to a maximum of 10 pulses */
        e.verify_with_vpp = true;        /* p.8 Table 1: the verify row has VPP at 12.75 V */
        e.final_check = true;            /* p.6 Figure 1: check all bytes */
        e.id_other_lines_low = true;     /* p.7: the other addresses and all control pins at VIL */
        e.id_vpp_at_vcc = true;          /* p.7: VPP at VCC except in program and program verify */
        e.manufacturer_id = 0x8F;        /* p.8 Table 2 */
        e.device_id = 0x86;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/NM27C010.pdf p.8 Table 1",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", X, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       row("Programming", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Manufacturer Code", L, L, L, H, VE, L, Mode::ID),
                       row("Device Code", L, L, L, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_NM27C010(); /* p.2 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/NM27C040.pdf (Fairchild NM27C040 Rev. C.1). No /PGM pin: the program pulse is
 * on CE/PGM and pin 31 is A18.
 * Turbo Programming Algorithm: 50 us pulses on CE/PGM until the byte verifies, at most 10, at VCC 6.5 V
 * and VPP 12.75 V, then a second verify pass and a check of all bytes at VCC = VPP = 6.0 V and 4.3 V.
 * Table 1 gives VPP X in the read rows and CE/PGM X in the verify row. */
inline const EpromSpec& nm27c040() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "NM27C040";
        e.size = 0x80000;
        e.kind = CE_LOW;
        e.vpp_on_oe = false;
        e.cite_modes = "Memory_Datasheets/47/NM27C040.pdf p.8 Table 1";
        e.cite_flow = "Memory_Datasheets/47/NM27C040.pdf p.6 Figure 1";
        e.cite_dc = "Memory_Datasheets/47/NM27C040.pdf p.5";
        e.cite_ac = "Memory_Datasheets/47/NM27C040.pdf p.5 AC programming characteristics";
        e.cite_read = "Memory_Datasheets/47/NM27C040.pdf p.7 Read Mode";
        e.cite_id = "Memory_Datasheets/47/NM27C040.pdf p.7, p.8 Table 2";
        e.cite_verify = "Memory_Datasheets/47/NM27C040.pdf p.7 Program Verify";
        e.vpp_read_any = true;           /* p.8 Table 1: VPP X in the read row */
        e.has_vid = true;                /* p.7: 12 V +- 0.5 V on A9 */
        e.tpw_min_us = 45;               /* p.5: tPW 45-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 1;                   /* p.5 */
        e.t_oes_us = 1;
        e.t_ds_us = 1;
        e.t_ah_us = 0;
        e.t_dh_us = 1;
        e.t_vps_us = 1;
        e.t_vcs_us = 1;
        e.t_acc_us = 1;
        e.max_pulses = 10;               /* p.7: up to a maximum of 10 pulses */
        e.verify_with_vpp = true;        /* p.8 Table 1: the verify row has VPP at 12.75 V */
        e.verify_ce_high = true;         /* p.8 Table 1: CE/PGM X in the verify row */
        e.final_check = true;            /* p.6 Figure 1: check all bytes */
        e.id_other_lines_low = true;     /* p.7: the other addresses and all control pins at VIL */
        e.id_vpp_at_vcc = true;          /* p.7: VPP at VCC except in program and program verify */
        e.manufacturer_id = 0x8F;        /* p.8 Table 2 */
        e.device_id = 0x08;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/NM27C040.pdf p.8 Table 1",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", X, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       row("Programming", L, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", L, L, X, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Manufacturer Code", L, L, X, H, VE, L, Mode::ID),
                       row("Device Code", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_NM27C040(); /* p.2 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/AT27C080.pdf (Atmel AT27C080 0360I, one-time programmable). OE/VPP on pin 24 and A19 on
 * pin 1: the program pulse is on /CE with OE/VPP at 13.0 V. Rapid Programming: one 50 us /CE pulse
 * per byte without a verify, then a verify and up to 10 more pulses with a verify after each, so at
 * most 11 pulses. VCC 6.5 V, then OE/VPP to VIL and VCC to 5.0 V and all bytes read again. */
inline const EpromSpec& at27c080() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "AT27C080";
        e.size = 0x100000;
        e.kind = CE_LOW;
        e.vpp_on_oe = true;
        e.cite_modes = "Memory_Datasheets/47/AT27C080.pdf p.3 Operating Modes";
        e.cite_flow = "Memory_Datasheets/47/AT27C080.pdf p.8 Rapid Programming Algorithm";
        e.cite_dc = "Memory_Datasheets/47/AT27C080.pdf p.6 DC Programming Characteristics";
        e.cite_ac = "Memory_Datasheets/47/AT27C080.pdf p.7 AC Programming Characteristics";
        e.cite_read = "Memory_Datasheets/47/AT27C080.pdf p.4";
        e.cite_vcc_seq = "Memory_Datasheets/47/AT27C080.pdf p.3 note 1";
        e.cite_id = "Memory_Datasheets/47/AT27C080.pdf p.3 note 4, p.7 Product Identification Code";
        e.cite_verify = "Memory_Datasheets/47/AT27C080.pdf p.3 Operating Modes";
        e.has_vid = true;                /* p.3 note 3: VH 12.0 V +- 0.5 V */
        e.tpw_min_us = 48;               /* p.7: tPW 47.5-52.5 us */
        e.tpw_max_us = 52;
        e.t_as_us = 2;                   /* p.7 */
        e.t_ds_us = 2;
        e.t_ah_us = 0;
        e.t_dh_us = 2;
        e.t_vps_us = 2;                  /* tOES: OE/VPP setup */
        e.t_vph_us = 2;                  /* tOEH: OE/VPP hold */
        e.t_vcs_us = 2;
        e.t_acc_us = 1;                  /* tDV 1 us */
        e.max_pulses = 11;               /* p.8: one pulse, then up to 10 with a verify */
        e.final_check = true;            /* p.8: OE/VPP to VIL, VCC 5.0 V, all bytes read */
        e.id_other_lines_low = true;     /* p.3 note 4: A1-A19 VIL */
        e.manufacturer_id = 0x1E;        /* p.7 */
        e.device_id = 0x8A;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/AT27C080.pdf p.3 Operating Modes",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", X, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       row("Rapid Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("PGM Verify", L, L, X, X, X, X, Mode::VERIFY),
                       row("PGM Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 4: A1-A19 VIL */
                       row("Manufacturer Code", L, L, X, X, VE, L, Mode::ID),
                       row("Device Type", L, L, X, X, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_AT27C080(); /* p.1 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/W27C010.pdf (Winbond, Revision A2,
 * August 1997). An electrically erasable EPROM: /PGM on pin 31, VPP on
 * pin 1. Program at VPP 12 V with a 100 us pulse on /PGM, at most 25 (p.10).
 * Erase (p.2, p.11): VPP and A9 at 14 V, A0 and the other address pins low,
 * the data pins high, a 100 ms chip erase pulse on /PGM, at most 20. */
inline const EpromSpec& w27c010() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "W27C010";
        e.size = 0x20000;
        e.kind = PGM_LOW;
        e.cite_modes = "Memory_Datasheets/47/W27C010.pdf p.3 Table of Operating Modes";
        e.cite_flow = "Memory_Datasheets/47/W27C010.pdf p.10 Smart Programming";
        e.cite_dc = "Memory_Datasheets/47/W27C010.pdf p.7 DC Programming";
        e.cite_ac = "Memory_Datasheets/47/W27C010.pdf p.7 AC Programming/Erase";
        e.cite_read = "Memory_Datasheets/47/W27C010.pdf p.6 Read AC";
        e.cite_vcc_seq = "Memory_Datasheets/47/W27C010.pdf p.7 note";
        e.cite_id = "Memory_Datasheets/47/W27C010.pdf p.3";
        e.cite_verify = "Memory_Datasheets/47/W27C010.pdf p.2 Program Verify Mode";
        e.cite_erase = "Memory_Datasheets/47/W27C010.pdf p.2 Erase Mode, p.11 Smart Erase";
        e.has_vid = true;                /* p.7: VID 11.5-12.5 V */
        e.tpw_min_us = 95;               /* p.7: TPWP 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* TAS */
        e.t_ds_us = 2;                   /* TDS */
        e.t_ah_us = 0;                   /* TAH */
        e.t_dh_us = 2;                   /* TDH */
        e.t_oes_us = 2;                  /* TOES */
        e.t_vps_us = 2;                  /* TVPS */
        e.t_ces_us = 2;                  /* TCES */
        e.t_acc_us = 1;                  /* p.6: TACC 120 ns max */
        e.max_pulses = 25;               /* p.10: X = 25 */
        e.verify_with_vpp = true;        /* p.3: Program Verify with VPP at VPP */
        e.final_check = true;            /* p.10: compare all bytes at VCC = VPP = 5 V */
        e.id_vpp_at_vcc = true;          /* p.3: VPP = VCC in the identifier rows */
        e.manufacturer_id = 0xDA;        /* p.3 */
        e.device_id = 0x01;
        e.erase_vpe = true;              /* p.4: VPE 13.75-14.25 V on VPP and A9 */
        e.tpwe_min_us = 95000;           /* p.7: TPWE 95-105 ms */
        e.tpwe_max_us = 105000;
        e.max_erase_pulses = 20;         /* p.11: X = 20 */
        e.erase_verify_vpe = true;  /* p.2 Erase Verify Mode: VPP = VPE */
        e.t_ahc_us = 2;                  /* p.7: TAHE */
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/W27C010.pdf p.3 Table of Operating Modes",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, H, X, X, Mode::STANDBY),
                       /* CE at VCC +- 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, H, X, X, Mode::STANDBY),
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* p.2: A0 VIL; the data pins high */
                       row("Erase", L, H, L, VE, VE, L, Mode::ERASE, Pulse::WE),
                       row("Erase Verify", L, L, H, VE, X, X, Mode::VERIFY),
                       row("Erase Inhibit", H, X, X, VE, X, X, Mode::PROGRAM_INHIBIT),
                       row("Product Identifier-manufacturer", L, L, X, H, VE, L, Mode::ID),
                       row("Product Identifier-device", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_W27C010(); /* 25-32 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/W27E040.pdf (Winbond, Revision A1, May 1997). An electrically
 * erasable EPROM with no /PGM pin: the program and erase pulses are on /CE, VPP on pin 1, A18 on
 * pin 31. Program at VPP 12 V with a 100 us pulse, at most 25 (p.10). Program Verify and Erase
 * Verify with /CE high and /OE low. Erase (p.2, p.11): VPP and A9 at 14 V, A0 and the other address
 * pins low, the data pins high, a 100 ms chip erase pulse on /CE, at most 20. */
inline const EpromSpec& w27e040() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "W27E040";
        e.size = 0x80000;
        e.kind = CE_LOW;
        e.vpp_on_oe = false;
        e.cite_modes = "Memory_Datasheets/47/W27E040.pdf p.3 Table of Operating Modes";
        e.cite_flow = "Memory_Datasheets/47/W27E040.pdf p.10 Smart Programming";
        e.cite_dc = "Memory_Datasheets/47/W27E040.pdf p.7 DC Programming";
        e.cite_ac = "Memory_Datasheets/47/W27E040.pdf p.7 AC Programming/Erase";
        e.cite_read = "Memory_Datasheets/47/W27E040.pdf p.6 Read AC";
        e.cite_vcc_seq = "Memory_Datasheets/47/W27E040.pdf p.7 note";
        e.cite_id = "Memory_Datasheets/47/W27E040.pdf p.3";
        e.cite_verify = "Memory_Datasheets/47/W27E040.pdf p.2 Program Verify Mode";
        e.cite_erase = "Memory_Datasheets/47/W27E040.pdf p.2 Erase Mode, p.11 Smart Erase";
        e.has_vid = true;                /* p.3: VHH 12 V on A9 */
        e.tpw_min_us = 95;               /* p.7: TPWP 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* TAS */
        e.t_ds_us = 2;                   /* TDS */
        e.t_ah_us = 0;                   /* TAH */
        e.t_dh_us = 2;                   /* TDH */
        e.t_oes_us = 2;                  /* TOES */
        e.t_vps_us = 2;                  /* TVPS */
        e.t_acc_us = 1;
        e.max_pulses = 25;               /* p.10: X = 25 */
        e.verify_with_vpp = true;        /* p.3: Program Verify with VPP at VPP */
        e.verify_ce_high = true;         /* p.3: Program Verify with CE at VIH */
        e.verify_needs_ce_high = true;
        e.final_check = true;            /* p.10: compare all bytes at VCC = VPP = 5 V */
        e.id_vpp_at_vcc = true;          /* p.3: VPP = VCC in the identifier rows */
        e.manufacturer_id = 0xDA;        /* p.3 */
        e.device_id = 0x86;
        e.erase_vpe = true;              /* p.2: VPP and A9 at 14 V */
        e.erase_verify_vpe = true;       /* p.2 Erase Verify Mode: VPP = VPE */
        e.tpwe_min_us = 95000;           /* p.7: TPWE 95-105 ms */
        e.tpwe_max_us = 105000;
        e.max_erase_pulses = 20;         /* p.11: X = 20 */
        e.t_ahc_us = 2;                  /* p.7: TAHC */
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/W27E040.pdf p.3 Table of Operating Modes",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, H, X, X, Mode::STANDBY),
                       /* CE at VCC +- 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, H, X, X, Mode::STANDBY),
                       row("Program", L, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", H, L, X, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* p.2: A0 VIL; the data pins high */
                       row("Erase", L, H, X, VE, VE, L, Mode::ERASE, Pulse::CE),
                       row("Erase Verify", H, L, X, VE, X, X, Mode::VERIFY),
                       row("Erase Inhibit", H, H, X, VE, X, X, Mode::PROGRAM_INHIBIT),
                       row("Product Identifier-manufacturer", L, L, X, H, VE, L, Mode::ID),
                       row("Product Identifier-device", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_W27E040(); /* p.1 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/MX27C8000.pdf (Macronix MX27C8000, REV. 3.5, Aug. 2001, one-time programmable). OE/VPP on pin
 * 24 and A19 on pin 1: the program pulse is on /CE with OE/VPP at 12.75 V and VCC at 6.25 V. Fast
 * programming: 50 us /CE pulses with a verify after each, at most 25, then all bytes compared at
 * VCC 5 V +- 10%. Program Verify is /CE and OE/VPP at VIL. */
inline const EpromSpec& mx27c8000() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "MX27C8000";
        e.size = 0x100000;
        e.kind = CE_LOW;
        e.vpp_on_oe = true;
        e.cite_modes = "Memory_Datasheets/47/MX27C8000.pdf p.3 MODE SELECT TABLE";
        e.cite_flow = "Memory_Datasheets/47/MX27C8000.pdf p.4 Figure 1 Fast Programming Flow Chart";
        e.cite_dc = "Memory_Datasheets/47/MX27C8000.pdf p.7 DC Programming Characteristics";
        e.cite_ac = "Memory_Datasheets/47/MX27C8000.pdf p.7 AC Programming Characteristics";
        e.cite_read = "Memory_Datasheets/47/MX27C8000.pdf p.7";
        e.cite_vcc_seq = "Memory_Datasheets/47/MX27C8000.pdf p.2";
        e.cite_id = "Memory_Datasheets/47/MX27C8000.pdf p.2 Auto Identify Mode, p.3";
        e.cite_verify = "Memory_Datasheets/47/MX27C8000.pdf p.2 Program Verify Mode";
        e.has_vid = true;                /* p.3 note 1: VH 12.0 V +- 0.5 V */
        e.tpw_min_us = 50;               /* p.7: tPW 50 us, a typical value only */
        e.tpw_max_us = 50;
        e.t_as_us = 2;                   /* p.7 */
        e.t_ds_us = 2;
        e.t_ah_us = 0;
        e.t_dh_us = 2;
        e.t_vps_us = 2;                  /* tVPS */
        e.t_vph_us = 2;                  /* tOEH: OE/VPP hold */
        e.t_vr_us = 2;                   /* tVR: OE/VPP recovery */
        e.t_vcs_us = 2;
        e.t_acc_us = 1;
        e.max_pulses = 25;               /* p.2, p.4: X = 25 */
        e.final_check = true;            /* p.2: all bytes verified at VCC 5 V +- 10% */
        e.id_other_lines_low = true;     /* p.3 note 3: A1-A8, A10-A19 VIL */
        e.manufacturer_id = 0xC2;        /* p.3 */
        e.device_id = 0x80;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/MX27C8000.pdf p.3 MODE SELECT TABLE",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", L, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, X, X, X, Mode::STANDBY),
                       /* CE at VCC +- 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, X, X, X, Mode::STANDBY),
                       row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", L, L, X, X, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 3: the other address lines VIL */
                       row("Manufacturer Code", L, L, X, X, VE, L, Mode::ID),
                       row("Device Code", L, L, X, X, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_MX27C8000(); /* p.1 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/I27C010.pdf (Intel 27C010 1M (128K x 8) CHMOS EPROM, 290174, data book pages 5-39 to 5-47,
 * a scan). PGM on pin 31. Quick-Pulse Programming: 100 us PGM pulses with a byte verify after each,
 * at most 25, at VCC 6.25 V and VPP 12.75 V, then all bytes compared at VCC = VPP = 5.0 V. Table 1
 * gives VPP = VCC in the read rows and in the inteligent Identifier rows. */
inline const EpromSpec& i27c010() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "27C010";
        e.size = 0x20000;
        e.kind = PGM_LOW;
        e.cite_modes = "Memory_Datasheets/47/I27C010.pdf p.7 Table 1 Mode Selection";
        e.cite_flow = "Memory_Datasheets/47/I27C010.pdf p.9 Figure 4 Quick-Pulse Programming Algorithm";
        e.cite_dc = "Memory_Datasheets/47/I27C010.pdf p.10 DC Programming Characteristics";
        e.cite_ac = "Memory_Datasheets/47/I27C010.pdf p.10 AC Programming Characteristics";
        e.cite_read = "Memory_Datasheets/47/I27C010.pdf p.5 Read Operation AC Characteristics";
        e.cite_id = "Memory_Datasheets/47/I27C010.pdf p.8 inteligent Identifier Mode, p.7 Table 1";
        e.cite_verify = "Memory_Datasheets/47/I27C010.pdf p.8 Program Verify";
        e.has_vid = true;                /* p.10: VID 11.5-12.5 V on A9 */
        e.tpw_min_us = 95;               /* p.10: tPW 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* tAS */
        e.t_oes_us = 2;                  /* tOES */
        e.t_ds_us = 2;                   /* tDS */
        e.t_ah_us = 0;                   /* tAH */
        e.t_dh_us = 2;                   /* tDH */
        e.t_vps_us = 2;                  /* tVPS */
        e.t_vcs_us = 2;                  /* tVCS */
        e.t_ces_us = 2;                  /* tCES */
        e.t_acc_us = 1;
        e.max_pulses = 25;               /* p.9 Figure 4: X = 25 */
        e.verify_with_vpp = true;        /* p.8: Program Verify row VPP = VPP */
        e.final_check = true;            /* p.9: all bytes compared at VCC = VPP = 5.0 V */
        e.id_other_lines_low = true;     /* p.7 Table 1 note 3: A1-A8, A10-A16 VIL */
        e.id_vpp_at_vcc = true;          /* p.7 Table 1: VPP = VCC */
        e.manufacturer_id = 0x89;        /* p.7 Table 1 */
        e.device_id = 0x35;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/I27C010.pdf p.7 Table 1 Mode Selection",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("inteligent Identifier, Manufacturer", L, L, X, H, VE, L, Mode::ID),
                       row("inteligent Identifier, Device", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_I27C010(); /* p.2 Figure 2 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/I27C020.pdf (Intel 27C020 2M (256K x 8) CHMOS EPROM, 290226, a scan). PGM on pin 31.
 * Quick-Pulse Programming: 100 us PGM pulses with a byte verify after each, at most 25, at VCC 6.25 V and
 * VPP 12.75 V, then all bytes compared at VCC = VPP = 5.0 V. */
inline const EpromSpec& i27c020() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "27C020";
        e.size = 0x40000;
        e.kind = PGM_LOW;
        e.cite_modes = "Memory_Datasheets/47/I27C020.pdf p.6 Table 1 Mode Selection";
        e.cite_flow = "Memory_Datasheets/47/I27C020.pdf p.8 Figure 4 Quick-Pulse Programming Algorithm";
        e.cite_dc = "Memory_Datasheets/47/I27C020.pdf p.9 DC Programming Characteristics";
        e.cite_ac = "Memory_Datasheets/47/I27C020.pdf p.9 AC Programming Characteristics";
        e.cite_read = "Memory_Datasheets/47/I27C020.pdf p.4 AC Characteristics";
        e.cite_vcc_seq = "Memory_Datasheets/47/I27C020.pdf p.9 note 2";
        e.cite_id = "Memory_Datasheets/47/I27C020.pdf p.7 inteligent Identifier Mode, p.6 Table 1";
        e.cite_verify = "Memory_Datasheets/47/I27C020.pdf p.6 Program Verify";
        e.has_vid = true;                /* p.9: VID 11.5-12.5 V on A9 */
        e.tpw_min_us = 95;               /* p.9: tPW 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* tAS */
        e.t_oes_us = 2;                  /* tOES */
        e.t_ds_us = 2;                   /* tDS */
        e.t_ah_us = 0;                   /* tAH */
        e.t_dh_us = 2;                   /* tDH */
        e.t_vps_us = 2;                  /* tVPS */
        e.t_vcs_us = 2;                  /* tVCS */
        e.t_ces_us = 2;                  /* tCES */
        e.t_acc_us = 1;
        e.max_pulses = 25;               /* p.8 Figure 4: 25 attempts */
        e.verify_with_vpp = true;        /* p.6 Table 1: Program Verify row VPP = VPP */
        e.final_check = true;            /* p.8: all bytes compared at VCC = VPP = 5.0 V */
        e.id_other_lines_low = true;     /* p.6 Table 1 note: A1-A8, A10-A17 VIL */
        e.id_vpp_at_vcc = true;          /* p.6 Table 1: VPP = VCC */
        e.manufacturer_id = 0x89;        /* p.6 Table 1 */
        e.device_id = 0x34;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/I27C020.pdf p.6 Table 1 Mode Selection",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("inteligent Identifier, Manufacturer", L, L, X, H, VE, L, Mode::ID),
                       row("inteligent Identifier, Device", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_I27C020(); /* p.2 Figure 2 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/I27C040.pdf (Intel 27C040 4M (512K x 8) CHMOS EPROM, 290239, a scan). No PGM pin
 * (A18 on pin 31): the program pulse is on /CE with /OE at VIH. Quick-Pulse Programming: 100 us /CE pulses
 * with a byte verify after each, at most 25, at VCC 6.25 V and VPP 12.75 V, then all bytes compared at
 * VCC = VPP = 5.0 V. Program Verify is /CE at VIH and /OE at VIL. */
inline const EpromSpec& i27c040() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "27C040";
        e.size = 0x80000;
        e.kind = CE_LOW;
        e.vpp_on_oe = false;
        e.cite_modes = "Memory_Datasheets/47/I27C040.pdf p.5 Table 1 Mode Selection";
        e.cite_flow = "Memory_Datasheets/47/I27C040.pdf p.8 Figure 3 Quick-Pulse Programming Algorithm";
        e.cite_dc = "Memory_Datasheets/47/I27C040.pdf p.9 DC Programming Characteristics";
        e.cite_ac = "Memory_Datasheets/47/I27C040.pdf p.9 AC Programming Characteristics";
        e.cite_read = "Memory_Datasheets/47/I27C040.pdf p.4 AC Characteristics";
        e.cite_vcc_seq = "Memory_Datasheets/47/I27C040.pdf p.9 note 2";
        e.cite_id = "Memory_Datasheets/47/I27C040.pdf p.6 inteligent Identifier Mode, p.5 Table 1";
        e.cite_verify = "Memory_Datasheets/47/I27C040.pdf p.6 Program Verify";
        e.has_vid = true;                /* p.9: VID 11.5-12.5 V on A9 */
        e.tpw_min_us = 95;               /* p.9: CE program pulse width 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* tAS */
        e.t_oes_us = 2;                  /* tOES */
        e.t_ds_us = 2;                   /* tDS */
        e.t_ah_us = 0;                   /* tAH */
        e.t_dh_us = 2;                   /* tDH */
        e.t_vps_us = 2;                  /* tVPS */
        e.t_vcs_us = 2;                  /* tVCS */
        e.t_acc_us = 1;
        e.max_pulses = 25;               /* p.8: 25 attempts */
        e.verify_with_vpp = true;        /* p.5 Table 1: Program Verify row VPP = VPP */
        e.verify_ce_high = true;         /* p.5 Table 1: Program Verify /CE VIH, /OE VIL */
        e.final_check = true;            /* p.8 Figure 3: all bytes compared at VCC = VPP = 5.0 V */
        e.id_other_lines_low = true;     /* p.5 Table 1 note: the other addresses VIL */
        e.id_vpp_at_vcc = true;          /* p.5 Table 1: VPP = VCC */
        e.manufacturer_id = 0x89;        /* p.5 Table 1 */
        e.device_id = 0x3D;
        using namespace tt27;
        /* No /PGM pin: X. */
        e.truth = {"Memory_Datasheets/47/I27C040.pdf p.5 Table 1 Mode Selection",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       row("Program", L, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", H, L, X, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("inteligent Identifier, Manufacturer", L, L, X, H, VE, L, Mode::ID),
                       row("inteligent Identifier, Device", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_I27C040(); /* p.2 Figure 2 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/IS27C010.pdf (ISSI IS27C010, EP014-1G). PGM on pin 31. 100 us PGM pulses with a byte
 * verify after each, at most 25, at VCC 6 V and VPP 12.5 V, then all bytes verified at VCC = VPP = 5.25 V. */
inline const EpromSpec& is27c010() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "IS27C010";
        e.size = 0x20000;
        e.kind = PGM_LOW;
        e.cite_modes = "Memory_Datasheets/47/IS27C010.pdf p.4 Truth Table";
        e.cite_flow = "Memory_Datasheets/47/IS27C010.pdf p.10 Programming Flow Chart";
        e.cite_dc = "Memory_Datasheets/47/IS27C010.pdf p.8 DC Programming Characteristics";
        e.cite_ac = "Memory_Datasheets/47/IS27C010.pdf p.8 Switch Programming Characteristics";
        e.cite_read = "Memory_Datasheets/47/IS27C010.pdf p.7 Switching Characteristics";
        e.cite_vcc_seq = "Memory_Datasheets/47/IS27C010.pdf p.8 note 1";
        e.cite_id = "Memory_Datasheets/47/IS27C010.pdf p.3 Auto Select Mode";
        e.cite_verify = "Memory_Datasheets/47/IS27C010.pdf p.3 Program Verify";
        e.has_vid = true;                /* p.4 note 1: VH 12.0 V +- 0.5 V on A9 */
        e.tpw_min_us = 95;               /* p.8: tPW 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* tAS */
        e.t_oes_us = 2;                  /* tOES */
        e.t_ds_us = 2;                   /* tDS */
        e.t_ah_us = 0;                   /* tAH */
        e.t_dh_us = 2;                   /* tDH */
        e.t_vps_us = 2;                  /* tVPS */
        e.t_vcs_us = 2;                  /* tVCS */
        e.t_ces_us = 2;                  /* tCES */
        e.t_acc_us = 1;
        e.max_pulses = 25;               /* p.10: X = 25 */
        e.verify_with_vpp = true;        /* p.4: Program Verify row VPP = VPP */
        e.final_check = true;            /* p.10: all bytes verified at VCC = VPP = 5.25 V */
        e.id_vpp_at_vcc = true;          /* p.4: VPP = VCC in Auto Select */
        e.manufacturer_id = 0xD5;        /* p.4 Auto Select */
        e.device_id = 0x0E;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/IS27C010.pdf p.4 Truth Table",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Auto Select, Manufacturer Code", L, L, X, H, VE, L, Mode::ID),
                       row("Auto Select, Device Code", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_IS27C010(); /* p.2 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/IS27HC010.pdf (ISSI IS27HC010, EP009-1F). PGM on pin 31. 100 us PGM pulses with a byte
 * verify after each, at most 25, at VCC 6.25 V and VPP 12.75 V, then all bytes verified at
 * VCC = VPP = 5.25 V. */
inline const EpromSpec& is27hc010() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "IS27HC010";
        e.size = 0x20000;
        e.kind = PGM_LOW;
        e.cite_modes = "Memory_Datasheets/47/IS27HC010.pdf p.4 Function Table";
        e.cite_flow = "Memory_Datasheets/47/IS27HC010.pdf p.10 Programming Flow Chart";
        e.cite_dc = "Memory_Datasheets/47/IS27HC010.pdf p.8 DC Programming Characteristics";
        e.cite_ac = "Memory_Datasheets/47/IS27HC010.pdf p.8 AC Programming Characteristics";
        e.cite_read = "Memory_Datasheets/47/IS27HC010.pdf p.7 AC Characteristics";
        e.cite_vcc_seq = "Memory_Datasheets/47/IS27HC010.pdf p.8 note 1";
        e.cite_id = "Memory_Datasheets/47/IS27HC010.pdf p.4 Auto Select";
        e.cite_verify = "Memory_Datasheets/47/IS27HC010.pdf p.3 Program Verify";
        e.has_vid = true;                /* p.4: VH 12.0 V +- 0.5 V on A9 */
        e.tpw_min_us = 95;               /* p.8: tPW 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* tAS */
        e.t_oes_us = 2;                  /* tOES */
        e.t_ds_us = 2;                   /* tDS */
        e.t_ah_us = 0;                   /* tAH */
        e.t_dh_us = 2;                   /* tDH */
        e.t_vps_us = 2;                  /* tVPS */
        e.t_vcs_us = 2;                  /* tVCS */
        e.t_ces_us = 2;                  /* tCES */
        e.t_acc_us = 1;
        e.max_pulses = 25;               /* p.10: X = 25 */
        e.verify_with_vpp = true;        /* p.4: Program Verify row VPP = VPP */
        e.final_check = true;            /* p.10: all bytes verified at VCC = VPP = 5.25 V */
        e.id_vpp_at_vcc = true;          /* p.4: VPP = VCC in Auto Select */
        e.manufacturer_id = 0xD5;        /* p.4 Auto Select */
        e.device_id = 0x0E;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/IS27HC010.pdf p.4 Function Table",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Auto Select, Manufacturer Code", L, L, X, H, VE, L, Mode::ID),
                       row("Auto Select, Device Code", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_IS27HC010(); /* p.2 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/MSM27C2000.pdf (OKI MSM27C2000, data book pages 543-549, a scan). PGM on pin 31.
 * 100 us PGM pulses with a byte verify after each, at most 25, at VCC 6.25 V and VPP 12.75 V, then all
 * bytes compared at VCC = VPP = 5 V. */
inline const EpromSpec& msm27c2000() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "MSM27C2000";
        e.size = 0x40000;
        e.kind = PGM_LOW;
        e.cite_modes = "Memory_Datasheets/47/MSM27C2000.pdf p.2 Function Table";
        e.cite_flow = "Memory_Datasheets/47/MSM27C2000.pdf p.7 Programming Flow Chart";
        e.cite_dc = "Memory_Datasheets/47/MSM27C2000.pdf p.5 Programming Operation DC Characteristics";
        e.cite_ac = "Memory_Datasheets/47/MSM27C2000.pdf p.5 Programming Operation AC Characteristics";
        e.cite_read = "Memory_Datasheets/47/MSM27C2000.pdf p.3 Read Operation AC Characteristics";
        e.cite_id = "Memory_Datasheets/47/MSM27C2000.pdf p.6 Identifier Bytes";
        e.cite_verify = "Memory_Datasheets/47/MSM27C2000.pdf p.2 Function Table";
        e.has_vid = true;                /* p.6: A9 = 12.0 V +- 0.5 V */
        e.tpw_min_us = 95;               /* p.5: tPW 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 2;                   /* tAS */
        e.t_oes_us = 2;                  /* tOES */
        e.t_ds_us = 2;                   /* tDS */
        e.t_ah_us = 0;                   /* tAH */
        e.t_dh_us = 2;                   /* tDH */
        e.t_vps_us = 2;                  /* tVPS */
        e.t_vcs_us = 2;                  /* tVCS */
        e.t_ces_us = 2;                  /* tCES */
        e.t_acc_us = 1;
        e.max_pulses = 25;               /* p.7: 25 pulses */
        e.verify_with_vpp = true;        /* p.2: Program Verify row VPP +12.75 V */
        e.final_check = true;            /* p.7: all bytes compared at VCC = VPP = 5 V */
        e.id_vpp_at_vcc = true;          /* p.6: VPP = VCC */
        e.manufacturer_id = 0xAE;        /* p.6 */
        e.device_id = 0x89;
        using namespace tt27;
        /* p.2 note: "-" is VIL or VIH (X). */
        e.truth = {"Memory_Datasheets/47/MSM27C2000.pdf p.2 Function Table, p.6 Identifier Bytes",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Stand-by", H, X, X, H, X, X, Mode::STANDBY),
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Manufacturer Code", L, L, X, H, VE, L, Mode::ID),
                       row("Device Code", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_MSM27C2000(); /* p.1 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/NM27P040.pdf (National NM27P040, TL/D/11367). CE/PGM on pin 22, no PGM pin (A18 on
 * pin 31): the program pulse is on CE/PGM with OE at VIH. Fast programming: 100 us pulses with a byte
 * verify after each, at most 25, at VCC 6.25 V and VPP 12.75 V (p.6 range 12.5 V to 13.0 V), then all
 * bytes verified at VCC = VPP = 5.0 V. Program Verify is CE/PGM at VIH and OE at VIL. */
inline const EpromSpec& nm27p040() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "NM27P040";
        e.size = 0x80000;
        e.kind = CE_LOW;
        e.vpp_on_oe = false;
        e.cite_modes = "Memory_Datasheets/47/NM27P040.pdf p.9 Table I";
        e.cite_flow = "Memory_Datasheets/47/NM27P040.pdf p.7 Figure 1";
        e.cite_dc = "Memory_Datasheets/47/NM27P040.pdf p.6 Programming Characteristics";
        e.cite_ac = "Memory_Datasheets/47/NM27P040.pdf p.6 Programming Characteristics";
        e.cite_read = "Memory_Datasheets/47/NM27P040.pdf p.3";
        e.cite_vcc_seq = "Memory_Datasheets/47/NM27P040.pdf p.6 note 2";
        e.cite_id = "Memory_Datasheets/47/NM27P040.pdf p.8, p.9 Table II";
        e.cite_verify = "Memory_Datasheets/47/NM27P040.pdf p.8 Program Verify";
        e.vpp_read_any = true;           /* p.9 Table I: VPP X in the read row */
        e.has_vid = true;                /* p.8: 12 V +- 0.5 V on A9 */
        e.tpw_min_us = 95;               /* p.6: tPW 95-105 us */
        e.tpw_max_us = 105;
        e.t_as_us = 1;                   /* p.6 */
        e.t_oes_us = 1;
        e.t_ds_us = 1;
        e.t_ah_us = 0;
        e.t_dh_us = 1;
        e.t_vps_us = 1;
        e.t_vcs_us = 1;
        e.t_acc_us = 1;
        e.max_pulses = 25;               /* p.7 Figure 1: X = 25 */
        e.verify_with_vpp = true;        /* p.9 Table I: the verify row has VPP at 12.75 V */
        e.verify_ce_high = true;         /* p.9 Table I: Program Verify CE/PGM VIH, OE VIL */
        e.final_check = true;            /* p.7 Figure 1: verify all bytes at VCC = VPP = 5.0 V */
        e.id_other_lines_low = true;     /* p.9 Table II: the other addresses and control pins VIL */
        e.id_vpp_at_vcc = true;
        e.manufacturer_id = 0x8F;        /* p.9 Table II */
        e.device_id = 0x08;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/NM27P040.pdf p.9 Table I, Table II",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", X, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       row("Programming", L, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", H, L, X, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Manufacturer Code", L, L, X, H, VE, L, Mode::ID),
                       row("Device Code", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_NM27P040(); /* p.2 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/TMS27C010.pdf (TI TMS27C010, data book pages 6-119 to 6-130, a scan). PGM on pin 31.
 * 8-bit programming: one 0.5 ms PGM pulse with a verify after each, at most 15, at VCC 6.5 V and
 * VPP 12.5 V, then all bytes compared at VCC = VPP = 5.0 V. The page data latch and the four-byte
 * program rows are the 32-bit programming method. */
inline const EpromSpec& tms27c010() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "TMS27C010";
        e.size = 0x20000;
        e.kind = PGM_LOW;
        e.cite_modes = "Memory_Datasheets/47/TMS27C010.pdf p.2 mode table";
        e.cite_flow = "Memory_Datasheets/47/TMS27C010.pdf p.5 Figure 2 8-bit programming flow chart";
        e.cite_dc = "Memory_Datasheets/47/TMS27C010.pdf p.7 recommended operating conditions";
        e.cite_ac = "Memory_Datasheets/47/TMS27C010.pdf p.9 recommended timing requirements for programming";
        e.cite_read = "Memory_Datasheets/47/TMS27C010.pdf p.8 switching characteristics";
        e.cite_id = "Memory_Datasheets/47/TMS27C010.pdf p.6 signature mode, p.2 mode table";
        e.cite_verify = "Memory_Datasheets/47/TMS27C010.pdf p.2 mode table";
        e.has_vid = true;                /* p.2: VH 12 V on A9 */
        e.tpw_min_us = 450;              /* p.9: tw(PGM) 0.45-0.55 ms */
        e.tpw_max_us = 550;
        e.t_as_us = 2;                   /* tsu(A) */
        e.t_oes_us = 2;                  /* tsu(G) */
        e.t_ds_us = 2;                   /* tsu(D) */
        e.t_ah_us = 0;                   /* th(A) */
        e.t_dh_us = 2;                   /* th(D) */
        e.t_vps_us = 2;                  /* tsu(VPP) */
        e.t_vcs_us = 2;                  /* tsu(VCC) */
        e.t_ces_us = 2;                  /* tsu(E) */
        e.t_acc_us = 1;
        e.max_pulses = 15;               /* p.5 Figure 2: X = 15 */
        e.verify_with_vpp = true;        /* p.2: the verify row has VPP at VPP */
        e.final_check = true;            /* p.5 Figure 2: all bytes at VCC = VPP = 5.0 V */
        e.inhibit_all_low = true;        /* p.2: Program Inhibit with G and PGM at VIL, E X */
        e.id_other_lines_low = true;     /* p.6: all other addresses low */
        e.id_vpp_at_vcc = true;          /* p.2: VPP = VCC in the signature mode */
        e.manufacturer_id = 0x97;        /* p.2 */
        e.device_id = 0x46;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/TMS27C010.pdf p.2 mode table",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", X, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       row("Page Data Latch", H, L, H, VP, X, X, Mode::WRITE),
                       row("Programming One Byte", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Programming Four Byte", H, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Inhibit, G and PGM at VIL", X, L, L, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Program Inhibit, G and PGM at VIH", X, H, H, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Signature Mode, MFG Code", L, L, X, H, VE, L, Mode::ID),
                       row("Signature Mode, Device Code", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_TMS27C010(); /* p.1 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/HN27C101AG.pdf (Hitachi HN27C101AG/HN27C301AG Series, ADE-203). PGM on pin 31, OE on
 * pin 24. Fast High-Reliability Programming: 0.2 ms PGM pulses with a byte verify after each, at most 25, at
 * VCC 6.0 V and VPP 12.5 V; a byte that verifies after n pulses gets one overprogram pulse of 0.2n ms. Then
 * all bytes are read at VCC 5.0 V with VPP = VCC. The page data latch and page program rows are the page
 * programming method. */
inline const EpromSpec& hn27c101ag() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "HN27C101AG";
        e.size = 0x20000;
        e.kind = PGM_LOW;
        e.cite_modes = "Memory_Datasheets/47/HN27C101AG.pdf p.5 Mode Selection";
        e.cite_flow = "Memory_Datasheets/47/HN27C101AG.pdf p.9 Fast High-Reliability Programming";
        e.cite_dc = "Memory_Datasheets/47/HN27C101AG.pdf p.10 DC Characteristics (programming)";
        e.cite_ac = "Memory_Datasheets/47/HN27C101AG.pdf p.11 AC Characteristics (programming)";
        e.cite_read = "Memory_Datasheets/47/HN27C101AG.pdf p.7 AC Characteristics";
        e.cite_vcc_seq = "Memory_Datasheets/47/HN27C101AG.pdf p.10 note 1";
        e.cite_id = "Memory_Datasheets/47/HN27C101AG.pdf p.17 Device Identifier Mode, p.5 Mode Selection";
        e.cite_verify = "Memory_Datasheets/47/HN27C101AG.pdf p.5 Mode Selection";
        e.has_vid = true;                /* p.5 note 2: VH 12.0 V +- 0.5 V on A9 */
        e.tpw_min_us = 190;              /* p.11: tPW 0.19-0.21 ms */
        e.tpw_max_us = 210;
        e.t_as_us = 2;                   /* tAS */
        e.t_oes_us = 2;                  /* tOES */
        e.t_ds_us = 2;                   /* tDS */
        e.t_ah_us = 0;                   /* tAH */
        e.t_dh_us = 2;                   /* tDH */
        e.t_vps_us = 2;                  /* tVPS */
        e.t_vcs_us = 2;                  /* tVCS */
        e.t_ces_us = 2;                  /* tCES */
        e.t_acc_us = 1;
        e.max_pulses = 25;               /* p.9: n = 25 */
        e.overprogram_factor = 1;        /* p.9: tOPW = 0.2n ms; p.11: tOPW 0.19-5.25 ms */
        e.verify_with_vpp = true;        /* p.5: Program verify row VPP = VPP */
        e.read_needs_pgm_high = true;    /* p.5: Read and Program verify with PGM at VIH */
        e.final_check = true;            /* p.9: read all addresses at VCC 5.0 V, VPP = VCC */
        e.inhibit_all_low = true;        /* p.5: Program inhibit with CE, OE and PGM at VIL */
        e.id_other_lines_low = true;     /* p.17: A1-A8, A10-A16, CE, OE at VIL */
        e.id_vpp_at_vcc = true;          /* p.5: Identifier row VPP = VCC */
        e.manufacturer_id = 0x07;        /* p.17 */
        e.device_id = 0x38;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/HN27C101AG.pdf p.5 Mode Selection",
                   {
                       row("Read", L, L, H, H, X, X, Mode::READ),
                       row("Output disable", L, H, H, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Page data latch", H, L, H, VP, X, X, Mode::WRITE),
                       row("Page program", H, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program inhibit, CE OE PGM VIL", L, L, L, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Program inhibit, CE VIL OE PGM VIH", L, H, H, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Program inhibit, CE VIH OE PGM VIL", H, L, L, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Program inhibit, CE OE PGM VIH", H, H, H, VP, X, X, Mode::PROGRAM_INHIBIT),
                       row("Identifier, Manufacturer", L, L, H, H, VE, L, Mode::ID),
                       row("Identifier, Device", L, L, H, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_HN27C101AG(); /* p.3 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/MX27C2000A.pdf (Macronix MX27C2000A, REV. 1.8, July 2001). /PGM on pin 31, VPP on pin 1.
 * Fast programming: one 10 us /PGM pulse with a verify after each, at most 25 pulses, then all bytes compared at
 * VCC = VPP = 5 V +- 10 %. Program Verify is /CE and /OE at VIL, /PGM at VIH. */
inline const EpromSpec& mx27c2000a() {
    static EpromSpec s = [] {
        EpromSpec e = mx_fast("MX27C2000A", 0x40000, PGM_LOW);
        e.cite_modes = "Memory_Datasheets/47/MX27C2000A.pdf p.3 MODE SELECT TABLE";
        e.cite_flow = "Memory_Datasheets/47/MX27C2000A.pdf p.4 Figure 1 Fast Programming Flow Chart";
        e.cite_dc = "Memory_Datasheets/47/MX27C2000A.pdf p.7 DC Programming Characteristics";
        e.cite_ac = "Memory_Datasheets/47/MX27C2000A.pdf p.7 AC Programming Characteristics";
        e.cite_read = "Memory_Datasheets/47/MX27C2000A.pdf p.7";
        e.cite_vcc_seq = "Memory_Datasheets/47/MX27C2000A.pdf p.2";
        e.cite_id = "Memory_Datasheets/47/MX27C2000A.pdf p.2 Auto Identify Mode, p.3";
        e.cite_verify = "Memory_Datasheets/47/MX27C2000A.pdf p.2 Program Verify Mode";
        e.t_ces_us = 2;                  /* p.7 tCES */
        e.device_id = 0xC3;              /* p.2, p.3: device code C3H (A0 high) */
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/MX27C2000A.pdf p.3 MODE SELECT TABLE",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, H, X, X, Mode::STANDBY),
                       /* CE at VCC +- 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, H, X, X, Mode::STANDBY),
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 3: the other address lines VIL */
                       row("Manufacturer Code", L, L, X, H, VE, L, Mode::ID),
                       row("Device Code", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_MX27C2000A(); /* p.1 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/MX27C8000A.pdf (Macronix MX27C8000A, REV. 1.2, July 2001). OE/VPP on pin 24 and A19 on
 * pin 1: the program pulse is on /CE with OE/VPP at 12.75 V and VCC at 6.25 V. Fast programming: 50 us /CE pulses
 * with a verify after each, at most 25, then all bytes compared at VCC 5 V +- 10 %. Program Verify is /CE and
 * OE/VPP at VIL. */
inline const EpromSpec& mx27c8000a() {
    static EpromSpec s = [] {
        EpromSpec e{};
        e.part = "MX27C8000A";
        e.size = 0x100000;
        e.kind = CE_LOW;
        e.vpp_on_oe = true;
        e.cite_modes = "Memory_Datasheets/47/MX27C8000A.pdf p.3 MODE SELECT TABLE";
        e.cite_flow = "Memory_Datasheets/47/MX27C8000A.pdf p.4 Figure 1 Fast Programming Flow Chart";
        e.cite_dc = "Memory_Datasheets/47/MX27C8000A.pdf p.7 DC Programming Characteristics";
        e.cite_ac = "Memory_Datasheets/47/MX27C8000A.pdf p.7 AC Programming Characteristics";
        e.cite_read = "Memory_Datasheets/47/MX27C8000A.pdf p.7";
        e.cite_vcc_seq = "Memory_Datasheets/47/MX27C8000A.pdf p.2";
        e.cite_id = "Memory_Datasheets/47/MX27C8000A.pdf p.2 Auto Identify Mode, p.3";
        e.cite_verify = "Memory_Datasheets/47/MX27C8000A.pdf p.2 Program Verify Mode";
        e.has_vid = true;                /* p.3 note 1: VH 12.0 V +- 0.5 V */
        e.tpw_min_us = 10;               /* p.7: tPW 10-50 us */
        e.tpw_max_us = 50;
        e.t_as_us = 2;                   /* p.7 */
        e.t_ds_us = 2;
        e.t_ah_us = 0;
        e.t_dh_us = 2;
        e.t_vps_us = 2;                  /* tVPS */
        e.t_vph_us = 2;                  /* tOEH: OE/VPP hold */
        e.t_vr_us = 2;                   /* tVR: OE/VPP recovery */
        e.t_vcs_us = 2;
        e.t_acc_us = 1;
        e.max_pulses = 25;               /* p.2, p.4: X = 25 */
        e.final_check = true;            /* p.2: all bytes verified at VCC 5 V +- 10% */
        e.id_other_lines_low = true;     /* p.3 note 3: A1-A8, A10-A19 VIL */
        e.manufacturer_id = 0xC2;        /* p.3 */
        e.device_id = 0x02;              /* p.3: device code 02H (A0 high) */
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/MX27C8000A.pdf p.3 MODE SELECT TABLE",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", L, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, X, X, X, Mode::STANDBY),
                       /* CE at VCC +- 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, X, X, X, Mode::STANDBY),
                       row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", L, L, X, X, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 3: the other address lines VIL */
                       row("Manufacturer Code", L, L, X, X, VE, L, Mode::ID),
                       row("Device Code", L, L, X, X, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_MX27C8000A(); /* p.1 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/MX27C2000.pdf (Macronix 1993 Memory Data Book,
 * PM0157 rev 2.0, pages 10-1 to 10-10 of the MX27C2000 section). /PGM on pin
 * 31, A17 on pin 30. As the MX27C1000: the program inhibit text gives the
 * pulse on /CE with /PGM at VIL, the mode table and the fast flowchart the
 * pulse on /PGM, so the model takes both. The fast programming pulse is
 * 95-105 us at VCC 6.25 V and VPP 12.75 V. The datasheet has no VCC
 * sequencing note. */
inline const EpromSpec& mx27c2000() {
    static EpromSpec s = [] {
        EpromSpec e = mx_fast("MX27C2000", 0x40000, PGM_LOW);
        e.cite_modes = "Memory_Datasheets/47/MX27C2000.pdf p.3";
        e.cite_flow = "Memory_Datasheets/47/MX27C2000.pdf p.5";
        e.cite_dc = "Memory_Datasheets/47/MX27C2000.pdf p.8";
        e.cite_ac = "Memory_Datasheets/47/MX27C2000.pdf p.8";
        e.cite_read = "Memory_Datasheets/47/MX27C2000.pdf p.7";
        e.cite_id = "Memory_Datasheets/47/MX27C2000.pdf p.2, p.3";
        e.cite_verify = "Memory_Datasheets/47/MX27C2000.pdf p.2, p.3";
        e.pgm_overlap = true;
        e.tpw_min_us = 95;               /* p.8: tPW fast 95-105 us */
        e.tpw_max_us = 105;
        e.t_ces_us = 2;                  /* p.8 tCES */
        e.device_id = 0x20;              /* p.3 */
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/MX27C2000.pdf p.3 MODE SELECT TABLE",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, H, X, X, Mode::STANDBY),
                       /* CE at VCC +- 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, H, X, X, Mode::STANDBY),
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 3: the other address lines VIL */
                       row("Manufacturer Code", L, L, X, H, VE, L, Mode::ID),
                       row("Device Code", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_MX27C2000(); /* p.1 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/MX27C4000.pdf (Macronix 1993 Memory Data Book,
 * PM00159 rev 2.0, pages 12-1 to 12-10 of the MX27C4000 section). The 27256
 * kind on 32 pins: no /PGM pin, A18 on pin 31, the fast programming pulse is
 * 95-105 us on /CE with /OE at VIH, at VCC 6.25 V and VPP 12.75 V. The mode
 * table and the p.2 verify text both give /CE at VIH and /OE at VIL. The
 * datasheet has no VCC sequencing note. */
inline const EpromSpec& mx27c4000() {
    static EpromSpec s = [] {
        EpromSpec e = mx_fast("MX27C4000", 0x80000, CE_LOW);
        e.vpp_on_oe = false;
        e.cite_modes = "Memory_Datasheets/47/MX27C4000.pdf p.3";
        e.cite_flow = "Memory_Datasheets/47/MX27C4000.pdf p.5";
        e.cite_dc = "Memory_Datasheets/47/MX27C4000.pdf p.8";
        e.cite_ac = "Memory_Datasheets/47/MX27C4000.pdf p.8";
        e.cite_read = "Memory_Datasheets/47/MX27C4000.pdf p.7";
        e.cite_id = "Memory_Datasheets/47/MX27C4000.pdf p.2, p.3";
        e.cite_verify = "Memory_Datasheets/47/MX27C4000.pdf p.2, p.3";
        e.verify_ce_high = true;
        e.tpw_min_us = 95;               /* p.8: tPW fast 95-105 us */
        e.tpw_max_us = 105;
        e.t_ces_us = 2;                  /* p.8 tCES */
        e.device_id = 0x40;              /* p.3 */
        using namespace tt27;
        /* No /PGM pin: X. */
        e.truth = {"Memory_Datasheets/47/MX27C4000.pdf p.3 MODE SELECT TABLE",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, H, X, X, Mode::STANDBY),
                       /* CE at VCC +- 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, H, X, X, Mode::STANDBY),
                       row("Program", L, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", H, L, X, VP, X, X, Mode::VERIFY),
                       /* The table gives OE X. With OE at VIL the row is the verify. */
                       row("Program Inhibit", H, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 3: the other address lines VIL */
                       row("Manufacturer Code", L, L, X, H, VE, L, Mode::ID),
                       row("Device Code", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_MX27C4000(); /* p.1 */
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
        e.cite_read = "Memory_Datasheets/26/MX27C4000A.pdf p.7";
        e.cite_vcc_seq = "Memory_Datasheets/26/MX27C4000A.pdf p.2";
        e.cite_id = "Memory_Datasheets/26/MX27C4000A.pdf p.2, p.3";
        e.cite_verify = "Memory_Datasheets/26/MX27C4000A.pdf p.2, p.3";
        e.verify_ce_high = true;
        e.device_id = 0xC0;              /* p.3 (41h before rev 1.5, p.14) */
        using namespace tt27;
        /* No /PGM pin: X. */
        e.truth = {"Memory_Datasheets/26/MX27C4000A.pdf p.3 MODE SELECT TABLE",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, H, X, X, Mode::STANDBY),
                       /* CE at VCC +- 0.3 V: a logic high */
                       row("Standby (CMOS)", H, X, X, H, X, X, Mode::STANDBY),
                       /* p.2: a low-level pulse on CE */
                       row("Program", L, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Program Verify", H, L, X, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 3: the other address lines VIL */
                       row("Manufacturer Code", L, L, X, H, VE, L, Mode::ID),
                       row("Device Code", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_MX27C4000A(); /* 25-32 */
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
    e.tpw_min_us = 950;              /* inteligent: 1 ms +- 5 % */
    e.tpw_max_us = 1050;
    e.std_tpw_min_us = 45000;        /* standard: 45-55 ms */
    e.std_tpw_max_us = 55000;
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
    e.final_check = true;            /* all bytes at VCC = VPP = 5.0 V */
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
        e.cite_read = "Memory_Datasheets/21/2764.pdf p.2";
        e.cite_vcc_seq = "Memory_Datasheets/21/2764.pdf p.2 note 1";
        e.cite_id = "Memory_Datasheets/21/2764.pdf p.10";
        e.cite_verify = "Memory_Datasheets/21/2764.pdf p.7";
        e.has_vid = true;                /* p.4, p.8 */
        e.t_vcs_us = 2;                  /* p.8 tVCS */
        e.id_other_lines_low = true;     /* p.10 */
        e.id_vpp_at_vcc = true;          /* p.6 Table 1 */
        e.manufacturer_id = 0x89;        /* p.10 Table 2 */
        e.device_id = 0x02;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/21/2764.pdf p.6 Table 1, p.10",
                   {
                       row("Read", L, L, H, H, X, X, Mode::READ),
                       row("Output Disable", L, H, H, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       /* the standard 50 ms pulse on PGM */
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* p.10 Table 2: A0 VIL manufacturer, VIH device */
                       row("inteligent Identifier, manufacturer", L, L, H, H, VE, L, Mode::ID),
                       row("inteligent Identifier, device", L, L, H, H, VE, H, Mode::ID),
                       /* the 1 ms pulse on PGM */
                       row("inteligent Programming", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                   }};
        e.pinout = PINOUT_I2764(); /* 25-28 */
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
        e.cite_read = "Memory_Datasheets/21/27128.pdf p.2";
        e.cite_vcc_seq = "Memory_Datasheets/21/27128.pdf p.2";
        e.cite_id = "Memory_Datasheets/21/27128.pdf p.4, p.8";
        e.cite_verify = "Memory_Datasheets/21/27128.pdf p.7";
        e.has_vid = true;                /* p.4, p.8 */
        e.t_vcs_us = 2;
        e.id_other_lines_low = true;
        e.id_vpp_at_vcc = true;          /* p.5 Table 1 */
        using namespace tt27;
        e.truth = {"Memory_Datasheets/21/27128.pdf p.5 Table 1",
                   {
                       row("Read", L, L, H, H, X, X, Mode::READ),
                       row("Output Disable", L, H, H, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       /* the standard 50 ms pulse on PGM */
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* the file gives no A0 levels and no codes (it ends at p.9) */
                       row("inteligent Identifier, manufacturer", L, L, H, H, VE, L, Mode::ID),
                       row("inteligent Identifier, device", L, L, H, H, VE, H, Mode::ID),
                       /* the 1 ms pulse on PGM */
                       row("inteligent Programming", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                   }};
        e.pinout = PINOUT_I27128(); /* 25-28 */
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
        e.cite_read = "Memory_Datasheets/21/UPD2764.pdf p.2";
        e.cite_vcc_seq = nullptr;
        e.cite_id = "Memory_Datasheets/21/UPD2764.pdf p.1";
        e.cite_verify = "Memory_Datasheets/21/UPD2764.pdf p.1, p.3";
        e.has_vid = false;               /* no identifier */
        e.overprogram_factor = 0;
        e.topw_min_us = 0;               /* 4 ms per pulse, 60 ms: no tolerance given */
        e.topw_max_us = kNoMaxUs;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/21/UPD2764.pdf p.1 Mode Selection",
                   {
                       row("Read", L, L, H, H, X, X, Mode::READ),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       /* the pulse on PGM */
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                   }};
        e.pinout = PINOUT_UPD2764(); /* 25-28 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/HN482764G.pdf (Hitachi, HN482764G-2, HN482764G,
 * HN482764G-3). No identifier (no A9 row). High performance programming
 * (p.4): 1 ms pulses up to n = S, S = 10 ... 15, then a 4n ms overprogram
 * pulse; at n = S a 4n ms pulse, then a verify (FAIL if it fails). The
 * model takes S = 15, the largest value the flowchart allows. Program row:
 * OE X. No output disable row and no VCC sequence note. */
inline const EpromSpec& hn482764g() {
    static EpromSpec s = [] {
        EpromSpec e = nmos2764("HN482764G", 0x2000);
        e.cite_modes = "Memory_Datasheets/47/HN482764G.pdf p.1";
        e.cite_flow = "Memory_Datasheets/47/HN482764G.pdf p.4";
        e.cite_dc = "Memory_Datasheets/47/HN482764G.pdf p.3, p.4";
        e.cite_ac = "Memory_Datasheets/47/HN482764G.pdf p.3, p.4";
        e.cite_read = "Memory_Datasheets/47/HN482764G.pdf p.2";
        e.cite_vcc_seq = nullptr;
        e.cite_id = "Memory_Datasheets/47/HN482764G.pdf p.1";
        e.cite_verify = "Memory_Datasheets/47/HN482764G.pdf p.1, p.4";
        e.has_vid = false;               /* no identifier */
        e.pgm_oe_any = true;             /* p.1: Program OE X */
        e.t_vcs_us = 2;                  /* p.4: tVCS */
        using namespace tt27;
        e.truth = {"Memory_Datasheets/47/HN482764G.pdf p.1 Mode Selection",
                   {
                       row("Read", L, L, H, H, X, X, Mode::READ),
                       row("Stand-by", H, X, X, H, X, X, Mode::STANDBY),
                       /* the pulse on PGM */
                       row("Program", L, X, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                   }};
        e.pinout = PINOUT_HN482764G(); /* 25-28 */
        return e;
    }();
    return s;
}

/* ---- Memory_Datasheets/ folders 19, 22 and 25 ---------------------------- */

/* The paged 1 Mbit parts (Intel 27011, Atmel AT27C011): 8 pages of 16 KB on
 * 28 pins. Pin 1 is VPP/RST: VIL resets the page latch to page 0, VIH is the
 * read level, VPP programs. A page-select write is the program pulse pins
 * with pin 1 at VIH and the page number on D2..D0. */
inline EpromSpec paged27011(const char* part) {
    EpromSpec e{};
    e.part = part;
    e.size = 0x20000;
    e.kind = PGM_LOW;
    e.has_vid = true;
    e.tpw_min_us = 95;
    e.tpw_max_us = 105;
    e.t_as_us = 2;
    e.t_oes_us = 2;
    e.t_ds_us = 2;
    e.t_ah_us = 0;
    e.t_dh_us = 2;
    e.t_vps_us = 2;
    e.t_vcs_us = 2;
    e.t_ces_us = 2;
    e.t_acc_us = 1;
    e.verify_with_vpp = true;        /* the verify row: VPP at the program level */
    e.read_needs_pgm_high = true;    /* the read row: PGM/WE at VIH */
    e.final_check = true;            /* VCC = VPP = 5.0 V */
    e.id_other_lines_low = true;
    e.id_vpp_at_vcc = true;          /* the identifier row: VPP/RST at VIH */
    e.page_size = 0x4000;
    return e;
}

/* Memory_Datasheets/19/27011.pdf (Intel, October 1989, 290107-006; a scan).
 * Quick-Pulse: page by page, 100 us /PGM pulses at VCC 6.25 V and VPP
 * 12.75 V, at most 25, no overprogram pulse, then all bytes page by page at
 * VCC = VPP = 5.0 V. p.7 note 6 gives VH = 12.0 V +- 0.5 %, p.9 and p.11 VID
 * 11.5-12.5 V: the model takes 11.5-12.5 V. p.12 note 3 says "four 16 Kbyte
 * pages", p.1, p.8 and Table 2 eight: the part has eight. */
inline const EpromSpec& i27011() {
    static EpromSpec s = [] {
        EpromSpec e = paged27011("27011");
        e.cite_modes = "Memory_Datasheets/19/27011.pdf p.7 Table 1";
        e.cite_flow = "Memory_Datasheets/19/27011.pdf p.10 Figure 4";
        e.cite_dc = "Memory_Datasheets/19/27011.pdf p.11 Table 3";
        e.cite_ac = "Memory_Datasheets/19/27011.pdf p.11";
        e.cite_read = "Memory_Datasheets/19/27011.pdf p.4";
        e.cite_vcc_seq = "Memory_Datasheets/19/27011.pdf p.11 note 1";
        e.cite_id = "Memory_Datasheets/19/27011.pdf p.7, p.9";
        e.cite_verify = "Memory_Datasheets/19/27011.pdf p.7, p.9";
        e.cite_page = "Memory_Datasheets/19/27011.pdf p.7 Table 1, p.8 Table 2";
        e.max_pulses = 25;               /* "Up to 25 100 us pulses per byte" */
        e.page_reset_reads = true;       /* p.7 Table 1 Page-Reset, note 7 */
        e.manufacturer_id = 0x89;
        e.device_id = 0x85;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/19/27011.pdf p.7 Table 1",
                   {
                       row("Read", L, L, H, H, X, X, Mode::READ),
                       row("Output Disable", L, H, H, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       /* the program pulse on PGM/WE */
                       row("Programming", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, H, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* a write pulse on PGM/WE, the page on D2-D0 */
                       row("Page-Select Write", L, H, L, H, X, X, Mode::WRITE, Pulse::WE),
                       /* note 7: the outputs follow CE and OE */
                       row("Page-Reset (note 7: as Read)", L, L, X, L, X, X, Mode::READ),
                       row("Page-Reset (note 7: as Output Disable)", L, H, X, L, X, X, Mode::OUTPUT_DISABLE),
                       row("Page-Reset (note 7: as Standby)", H, X, X, L, X, X, Mode::STANDBY),
                       row("inteligent Identifier, Manufacturer", L, L, H, H, VE, L, Mode::ID),
                       row("inteligent Identifier, Device", L, L, H, H, VE, H, Mode::ID),
                   }};
        /* Pin 1 VPP/RST (RST: the page reset); pins 11-13 D0/O0-D2/O2. */
        e.pinout = PINOUT_I27011(); /* 25-28 */
        e.pinout.window = 0x4000; /* A0-A13 reach one 16 KB page */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/19/AT27C011.pdf (Atmel, Preliminary; a scan). Rapid
 * Programming: every address one 100 us PGM/WE pulse with no verify, then
 * per address a verify and up to 10 more pulses with a verify after each, at
 * VCC 6.5 V and RST/VPP 13.0 V; then all bytes at VCC = RST/VPP = 5.0 V.
 * The p.7 text gives 1 + 10 pulses, the flowchart fails at X = 10 (1 + 9):
 * the model takes 11. The algorithm gives no page step (p.7 note 1: select
 * the page before programming). */
inline const EpromSpec& at27c011() {
    static EpromSpec s = [] {
        EpromSpec e = paged27011("AT27C011");
        e.cite_modes = "Memory_Datasheets/19/AT27C011.pdf p.2";
        e.cite_flow = "Memory_Datasheets/19/AT27C011.pdf p.7";
        e.cite_dc = "Memory_Datasheets/19/AT27C011.pdf p.6";
        e.cite_ac = "Memory_Datasheets/19/AT27C011.pdf p.6";
        e.cite_read = "Memory_Datasheets/19/AT27C011.pdf p.4";
        e.cite_vcc_seq = "Memory_Datasheets/19/AT27C011.pdf p.6 note 1";
        e.cite_id = "Memory_Datasheets/19/AT27C011.pdf p.2, p.7";
        e.cite_verify = "Memory_Datasheets/19/AT27C011.pdf p.2";
        e.cite_page = "Memory_Datasheets/19/AT27C011.pdf p.2";
        e.max_pulses = 11;
        e.page_reset_hi_z = true;        /* p.2 Operating Modes: Page Reset, outputs High Z */
        e.manufacturer_id = 0x1E;
        e.device_id = 0x85;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/19/AT27C011.pdf p.2 Operating Modes",
                   {
                       row("Read", L, L, H, H, X, X, Mode::READ),
                       row("Output Disable", L, H, H, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       /* the program pulse on PGM/WE */
                       row("Rapid Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("PGM Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("PGM Inhibit", H, X, H, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* a write pulse on PGM/WE, the page on I/O2-I/O0 */
                       row("Page Select", L, H, L, H, X, X, Mode::WRITE, Pulse::WE),
                       /* outputs High Z */
                       row("Page Reset", X, X, X, L, X, X, Mode::OUTPUT_DISABLE),
                       /* note 5: A1-A13 VIL */
                       row("Product Identification, manufacturer", L, L, H, H, VE, L, Mode::ID),
                       row("Product Identification, device", L, L, H, H, VE, H, Mode::ID),
                   }};
        /* Pin 1 RST/VPP (RST: the page reset). */
        e.pinout = PINOUT_AT27C011(); /* 25-28 */
        e.pinout.window = 0x4000; /* A0-A13 reach one 16 KB page */
        return e;
    }();
    return s;
}

/* The SST27SF parts (Memory_Datasheets/22/SST27SF256-512-010-020.pdf, SST,
 * S71152-02-000 5/01): Many-Time Programmable flash with an electrical chip
 * erase. One 20-30 us pulse per byte at VPP 12 V +- 5 % and VDD 5 V, no
 * verify between pulses, then a compare of all bytes. The erase is one
 * 100-500 ms pulse with VPP and A9 at 12 V +- 5 %, then every byte FFh. The
 * text gives VDD 5 V +- 5 % (p.2), Tables 7-9 5.0 V +- 10 % (p.9): the model
 * takes +- 10 %. No VCC-before-VPP note. */
inline EpromSpec sst27sf(const char* part, uint32_t size, PulseKind kind, bool vpp_on_oe, const char* flow,
                         const char* erase, uint8_t device_id) {
    EpromSpec e{};
    e.part = part;
    e.size = size;
    e.kind = kind;
    e.vpp_on_oe = vpp_on_oe;
    e.cite_modes = "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.7";
    e.cite_flow = flow;
    e.cite_dc = "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.9";
    e.cite_ac = "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.11";
    e.cite_read = "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.10";
    e.cite_id = "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.2, p.7";
    e.cite_verify = "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.7";
    e.cite_erase = erase;
    e.vpp_read_vss_ok = true;
    e.has_vid = true;                /* VH */
    e.tpw_min_us = 20;
    e.tpw_max_us = 30;
    e.t_as_us = 1;
    e.t_ds_us = 1;
    e.t_ah_us = 1;
    e.t_dh_us = 1;
    e.t_vps_us = 1;
    e.t_vph_us = 1;                  /* TVPH */
    e.t_acc_us = 1;
    e.max_pulses = 1;                /* "a single pulse" */
    e.no_byte_verify = true;
    e.final_check = true;            /* "Compare all bytes": VDD not given, the read VDD */
    e.id_other_lines_low = true;
    e.id_vpp_at_vcc = true;          /* "VPP pin at VDD (5V +-10%) or VSS" */
    e.id_vpp_vss_ok = true;
    e.manufacturer_id = 0xBF;
    e.device_id = device_id;
    e.erase_vpe = true;              /* VPPH and VH */
    e.erase_vpp_at_vpp = true;       /* p.7 Tables 3-5: Chip-Erase with VPP (OE#/VPP) at VPPH */
    e.tpwe_min_us = 100000;          /* TEW 100-500 ms */
    e.tpwe_max_us = 500000;
    e.max_erase_pulses = 1;
    e.erase_pins_any = true;
    e.t_a9s_us = 1;
    e.t_a9h_us = 1;
    e.t_vph_erase_us = 1;
    e.t_pur_us = 100;
    e.t_puw_us = 100;
    e.cite_pu = "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.10 TPU-READ, TPU-WRITE";
    return e;
}

/* SST27SF256: the 27256 kind (VPP on pin 1, the pulse on CE# with OE# at
 * VIH). The mode table has no verify row. */
inline const EpromSpec& sst27sf256() {
    static EpromSpec s = [] {
        EpromSpec e = sst27sf("SST27SF256", 0x8000, CE_LOW, false, "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.20",
                              "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.2, p.17", 0xA3);
        e.no_verify_row = true;
        /* TVR 1 us (p.11): each read of the bench is 1 us or more after a
         * pin change, so a rule for it can not fail. */
        using namespace tt27;
        /* VPP "VDD or VSS" and A9 AIN are X (VIH or VIL). */
        e.truth = {"Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.7 Table 3",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", L, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       /* p.11: the program pulse on CE# */
                       row("Byte-Program", L, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       /* p.11: the erase pulse on CE# */
                       row("Chip-Erase", L, H, X, VP, VE, X, Mode::ERASE, Pulse::CE),
                       row("Program/Erase Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* A14-A1 VIL */
                       row("Product Identification, Manufacturer's ID", L, L, X, X, VE, L, Mode::ID),
                       row("Product Identification, Device ID", L, L, X, X, VE, H, Mode::ID),
                   }};
        /* VDD (pin 28) is the supply: VCC. */
        e.pinout = PINOUT_SST27SF256(); /* 25-28 */
        return e;
    }();
    return s;
}

/* SST27SF512: VPP on OE#/VPP (pin 22), the pulse on CE#. */
inline const EpromSpec& sst27sf512() {
    static EpromSpec s = [] {
        EpromSpec e = sst27sf("SST27SF512", 0x10000, CE_LOW, true, "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.21",
                              "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.2, p.18", 0xA4);
        e.t_vr_us = 1;                   /* TVR: OE#/VPP and A9 recovery */
        using namespace tt27;
        /* A9 AIN is X (VIH or VIL). */
        e.truth = {"Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.7 Table 4",
                   {
                       row("Read", L, L, X, X, X, X, Mode::READ),
                       row("Output Disable", L, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                       /* p.11: the program pulse on CE# */
                       row("Program", L, VP, X, X, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                       /* p.11: the erase pulse on CE# */
                       row("Chip-Erase", L, VP, X, X, VE, X, Mode::ERASE, Pulse::CE),
                       row("Program/Erase Inhibit", H, VP, X, X, X, X, Mode::PROGRAM_INHIBIT),
                       /* A15-A1 VIL */
                       row("Product Identification, Manufacturer's ID", L, L, X, X, VE, L, Mode::ID),
                       row("Product Identification, Device ID", L, L, X, X, VE, H, Mode::ID),
                   }};
        /* VDD (pin 28) is the supply: VCC. */
        e.pinout = PINOUT_SST27SF512(); /* 25-28 */
        return e;
    }();
    return s;
}

/* SST27SF010, SST27SF020: VPP on pin 1, the pulse on PGM# with CE# low
 * (TCES, TCEH) and OE# at VIH. The p.22 flowchart reads with VPP still at
 * VPPH, Table 5 needs VPP at VDD or VSS for a read: the model allows both. */
inline EpromSpec sst27sf0x0(const char* part, uint32_t size, uint8_t device_id) {
    EpromSpec e = sst27sf(part, size, PGM_LOW, false, "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.22",
                          "Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.2, p.19", device_id);
    e.t_ces_us = 1;
    e.t_ceh_us = 1;
    using namespace tt27;
    /* VPP "VDD or VSS" and A9 AIN are X (VIH or VIL). */
    e.truth = {"Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.7 Table 5",
               {
                   row("Read", L, L, X, X, X, X, Mode::READ),
                   row("Output Disable", L, H, X, X, X, X, Mode::OUTPUT_DISABLE),
                   /* p.11: the program pulse on PGM# */
                   row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                   row("Standby", H, X, X, X, X, X, Mode::STANDBY),
                   /* p.11: the erase pulse on PGM# */
                   row("Chip-Erase", L, H, L, VP, VE, X, Mode::ERASE, Pulse::WE),
                   row("Program/Erase Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                   /* AMS-A1 VIL */
                   row("Product Identification, Manufacturer's ID", L, L, X, X, VE, L, Mode::ID),
                   row("Product Identification, Device ID", L, L, X, X, VE, H, Mode::ID),
               }};
    return e;
}

inline const EpromSpec& sst27sf010() {
    static EpromSpec s = [] {
        EpromSpec e = sst27sf0x0("SST27SF010", 0x20000, 0xA5);
        /* VDD (pin 32) is the supply: VCC. */
        e.pinout = PINOUT_SST27SF010(); /* 25-32 */
        return e;
    }();
    return s;
}

inline const EpromSpec& sst27sf020() {
    static EpromSpec s = [] {
        EpromSpec e = sst27sf0x0("SST27SF020", 0x40000, 0xA6);
        /* VDD (pin 32) is the supply: VCC. */
        e.pinout = PINOUT_SST27SF020(); /* 25-32 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/25/MX26C1000A.pdf (Macronix, PM0454 rev 1.5, February
 * 1998; the MX26C1000 row). An MTP EPROM: /PGM on pin 31, VPP on pin 1. Two
 * program algorithms (p.2: "can choose either"): the fast one (p.5 Figure 2:
 * VCC 6.25 V, 25-100 us pulses, at most 25, no overprogram pulse, then all
 * bytes at VCC = VPP = 5.25 V) and the On-Board one (p.4 Figure 1: VCC 5 V,
 * 25 us pulses, at most 20, one 25 us overprogram pulse, then all bytes at
 * VCC = VPP = 5 V). The pulse width of both is tPW 20-105 us (p.10). The
 * erase (p.6 Figure 3): PROGRAM ALL 0, then 0.5 s /PGM pulses with A9 = VPP
 * = 12.75 V and VCC 5 V, an erase verify at VPP 12.75 V after each, at most
 * 200, and one more pulse after the verify passes. */
inline const EpromSpec& mx26c1000a() {
    static EpromSpec s = [] {
        EpromSpec e = mx_fast("MX26C1000A", 0x20000, PGM_LOW);
        e.cite_modes = "Memory_Datasheets/25/MX26C1000A.pdf p.4";
        e.cite_flow = "Memory_Datasheets/25/MX26C1000A.pdf p.5";
        e.cite_dc = "Memory_Datasheets/25/MX26C1000A.pdf p.9";
        e.cite_ac = "Memory_Datasheets/25/MX26C1000A.pdf p.10";
        e.cite_read = "Memory_Datasheets/25/MX26C1000A.pdf p.9";
        e.cite_vcc_seq = nullptr;        /* not given */
        e.cite_id = "Memory_Datasheets/25/MX26C1000A.pdf p.2, p.4";
        e.cite_verify = "Memory_Datasheets/25/MX26C1000A.pdf p.2, p.4";
        e.cite_erase = "Memory_Datasheets/25/MX26C1000A.pdf p.2, p.6";
        e.pgm_overlap = true;            /* p.2: the inhibit text gives the pulse on /CE */
        e.t_ces_us = 2;
        e.tpw_min_us = 20;               /* p.10 tPW */
        e.tpw_max_us = 105;
        e.has_vid = true;                /* p.9 VH 11.5-12.5 V; p.2 "force 12.75V on A9" */
        e.device_id = 0xD2;
        e.alt_max_pulses = 20;
        e.alt_topw_min_us = 20;          /* "one 25us pulse": tPW 20-105 us */
        e.alt_topw_max_us = 105;
        e.cite_alt_flow = "Memory_Datasheets/25/MX26C1000A.pdf p.2, p.4";
        e.erase_vpe = true;              /* VPP2 "Programming & Erase Voltage" */
        e.erase_vpp_at_vpp = true;       /* p.4 MODE SELECT TABLE: Erase with VPP at VPP */
        e.erase_a9_at_vpp = true;        /* p.4: Erase with A9 at VPP; p.2: "A9 = VPP = 12.75V" */
        e.tpwe_min_us = 500000;          /* tEW 0.5 s min, no max */
        e.tpwe_max_us = kNoMaxUs;
        e.max_erase_pulses = 200;
        e.erase_pins_any = true;
        e.t_a9s_us = 2;
        e.t_evs_us = 500000;             /* tEVS 0.5 s (tER 0.5 s) */
        e.erase_verify_with_vpp = true;
        e.erase_preprogram = true;
        e.erase_final_pulse = true;
        using namespace tt27;
        e.truth = {"Memory_Datasheets/25/MX26C1000A.pdf p.4 MODE SELECT TABLE",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby (TTL)", H, X, X, H, X, X, Mode::STANDBY),
                       /* CE at VCC: a logic high */
                       row("Standby (CMOS)", H, X, X, H, X, X, Mode::STANDBY),
                       /* p.2: a low-level pulse on PGM */
                       row("Program", L, H, L, VP, X, X, Mode::PROGRAM, Pulse::WE),
                       row("Program Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       /* p.2: PGM at VIL; p.6 Figure 3: a 0.5 s CHIP ERASE pulse */
                       row("Erase", L, H, L, VP, VP, X, Mode::ERASE, Pulse::WE),
                       row("Erase Verify", L, L, H, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, X, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                       /* note 3: the other address lines VIL */
                       row("Manufacturer Code", L, L, X, H, VE, L, Mode::ID),
                       row("Device Code(26C1000)", L, L, X, H, VE, H, Mode::ID),
                   }};
        e.pinout = PINOUT_MX26C1000A(); /* 25-32 */
        return e;
    }();
    return s;
}

/* Memory_Datasheets/25/MX26C4000B.pdf (Macronix, PM0768 rev 0.6, January
 * 2002, Advance Information; the MX26C4000 row). The 27256 kind on 32 pins
 * (the pulse on /CE with /OE at VIH, VPP on pin 1, A18 on pin 31). 100 us
 * pulses at VCC 6.25 V, at most 25, no overprogram pulse, then all bytes at
 * 6 V and 4.2 V. Program VPP: VPP1 12.5-13.0 V (p.9), Table 3 12.5 +- 0.25 V
 * (p.13): the model takes 12.25-13.0 V. The verify row has /CE at VIH (p.5),
 * the p.3 text /CE at VIL: the model takes both. The erase (p.7): A9 = VPP =
 * 12.5 V, VCC 5 V, a 500 ms /CE pulse, an erase verify at VPP 12.5 V, at most
 * 10 (p.3; its "3s" total is less than 10 x 500 ms: the model takes 10). No
 * pre-program. */
inline const EpromSpec& mx26c4000b() {
    static EpromSpec s = [] {
        EpromSpec e = mx_fast("MX26C4000B", 0x80000, CE_LOW);
        e.vpp_on_oe = false;
        e.cite_modes = "Memory_Datasheets/25/MX26C4000B.pdf p.5";
        e.cite_flow = "Memory_Datasheets/25/MX26C4000B.pdf p.6";
        e.cite_dc = "Memory_Datasheets/25/MX26C4000B.pdf p.9, p.13";
        e.cite_ac = "Memory_Datasheets/25/MX26C4000B.pdf p.13";
        e.cite_read = "Memory_Datasheets/25/MX26C4000B.pdf p.10";
        e.cite_vcc_seq = "Memory_Datasheets/25/MX26C4000B.pdf p.13";
        e.cite_id = "Memory_Datasheets/25/MX26C4000B.pdf p.3, p.5";
        e.cite_verify = "Memory_Datasheets/25/MX26C4000B.pdf p.3, p.5";
        e.cite_erase = "Memory_Datasheets/25/MX26C4000B.pdf p.3, p.7";
        e.cite_erase_ac = "Memory_Datasheets/25/MX26C4000B.pdf p.12"; /* Table 2: tER, tA9HEL, tEHA9L */
        e.tpw_min_us = 95;               /* p.13 TELEH */
        e.tpw_max_us = 105;
        e.t_oes_us = 0;
        e.t_qxgl_us = 2;                 /* p.13 TQXGL (tOES) */
        e.final_check = true;            /* p.6: 1st VCC = 6 V, 2nd VCC = 4.2 V */
        e.verify_ce_high = true;
        e.device_id = 0xC0;
        e.erase_vpe = true;              /* p.12 Table 2: VPP 12.5 +- 0.25 V; p.7 A9 = 12.5 V */
        e.tpwe_min_us = 500000;          /* p.12 tER, p.3 "500ms duration" */
        e.tpwe_max_us = kNoMaxUs;
        e.max_erase_pulses = 10;
        e.erase_pins_any = true;
        e.t_a9s_us = 2;                  /* tA9HEL */
        e.t_a9h_us = 2;                  /* tEHA9L */
        e.erase_verify_with_vpp = true;
        e.erase_verify_resume = true;    /* p.3: "verification may start at the stored address location" */
        using namespace tt27;
        /* VPPL is the read level: p.10 reads with VPP = VCC. No /PGM pin: X. */
        e.truth = {"Memory_Datasheets/25/MX26C4000B.pdf p.5 Table 1",
                   {
                       row("Read", L, L, X, H, X, X, Mode::READ),
                       row("Output Disable", L, H, X, H, X, X, Mode::OUTPUT_DISABLE),
                       row("Standby", H, X, X, H, X, X, Mode::STANDBY),
                       row("Manufacturer Identification", L, L, X, H, VE, L, Mode::ID),
                       row("Device Identification", L, L, X, H, VE, H, Mode::ID),
                       /* p.6: CE = 100 us pulse */
                       row("Program", L, H, X, VP, X, X, Mode::PROGRAM, Pulse::CE),
                       row("Verify", H, L, X, VP, X, X, Mode::VERIFY),
                       row("Program Inhibit", H, H, X, VP, X, X, Mode::PROGRAM_INHIBIT),
                   }};
        e.pinout = PINOUT_MX26C4000B(); /* 25-32 */
        return e;
    }();
    return s;
}

}  // namespace ds
