/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The specs of the 28C EEPROM model (eeprom28c.h), one for each part, and the
 * feature matrix of each part. The firmware suite (test_ds_eeprom28c) and the
 * self-tests (test_ds_models/eeprom28c.cpp) use the same specs.
 *
 * The PDFs are in firestarter_app/datasheets/. A value is the datasheet
 * value. No value is chosen to match the firmware.
 *
 * FEATURE MATRIX. A row is a function of the part, its pages, the rule keys of
 * the model (eeprom28c.h), the reference self-test (test_ds_models/
 * eeprom28c.cpp, without "test_") and the firmware test (test_ds_eeprom28c,
 * without "test_"). "-" means: the firmware does not use the function. Each
 * rule key also has a negative self-test.
 *
 * AT28C256 (Microchip DS20006386B, 32 KB, 64-byte page)
 *   Read (CE L, OE L, WE H)    p.10, p.11 T6-1     socket      at28c256_read           all writes (verify)
 *   Byte write, WE or CE controlled
 *                              p.10, p.13-14       t_wc_write  at28c256_byte_write_we_controlled
 *                                                              at28c256_byte_write_ce_controlled
 *                                                                                      all writes
 *   Page write (1-64 bytes, A6-A14, t_BLC 150 us, t_WC 10 ms)
 *                              p.10, p.14 T6-4, p.15 page_leave at28c256_page_write    at28c256_*write*
 *   Write inhibit (OE L, CE H or WE H)
 *                              p.10, p.11 T6-1     socket      at28c256_write_inhibit_with_oe_low -
 *   DATA polling (I/O7)        p.10, p.19          -           at28c256_data_polling   all writes
 *   Toggle bit (I/O6, on OE or CE)
 *                              p.10, p.19-20       -           at28c256_toggle_bit     sdp_unlock_disables_protection
 *   SDP enable + data (AA/55/A0)
 *                              p.10, p.16          -           at28c256_sdp_enable_with_data
 *                                                                                      sdp_lock_enables_protection
 *   SDP enable with no data    p.16 note 2         -           at28c256_sdp_enable_without_data
 *                                                                                      sdp_lock_enables_protection
 *   Write with SDP on, no prefix: timers, no data
 *                              p.11                -           at28c256_protected_write_stores_nothing -
 *   Write with SDP on and the prefix
 *                              p.10, p.18          -           at28c256_protected_write_with_the_prefix -
 *   SDP disable + data         p.17 note 4         -           at28c256_sdp_disable_with_data
 *                                                                                      write_with_sdp_on_writes_two_pages
 *   SDP disable with no data   p.17 note 2         -           at28c256_sdp_disable_without_data
 *                                                                                      sdp_unlock_disables_protection
 *   Sequence addresses written as data (SDP off)
 *                              p.10                -           at28c256_unfinished_prefix_is_a_write -
 *   Software chip erase (t_EC 20 ms; SDP stays)
 *                              Note p.1            t_wc_write  at28c256_software_chip_erase
 *                                                                                      software_chip_erase
 *   Device identification (A9 at VH, 7FC0H-7FFFH)
 *                              p.11                id_address vh_level
 *                                                              at28c256_identification_bytes -
 *   Chip erase (CE L, OE at VH, WE L; tS tH 5 us, tW 10 ms)
 *                              p.11 T6-1, p.15     erase_ts erase_tw erase_th vh_level
 *                                                              at28c256_chip_erase_with_oe_at_vh -
 *   Power-on delay (5 ms typical: the part ignores a write)
 *                              p.10                tPUW        x28c256_power_up_times  all writes (Rev 2.x)
 *   VCC sense                  p.10                (the socket gives 5 V or 0 V)
 *   Noise filter (< 15 ns)     p.10                (times in ns are not checked)
 *
 * AT28C64B (Atmel 0270L, 8 KB, 64-byte page)
 *   Read, byte write, write inhibit
 *                              p.3 4.1-4.2, p.4 4.6.1, p.5 T6
 *                                                  t_wc_write  at28c64b_read_and_byte_write all writes
 *   Page write (A6-A12, t_BLC 150 us, t_WC 10 ms)
 *                              p.3 4.3, p.9 T16    page_leave  at28c64b_page_write     at28c64b_*
 *   DATA polling, toggle bit   p.4 4.4-4.5, p.11   -           at28c64b_page_write     all writes
 *   SDP enable, disable (1555H/0AAAH, + data)
 *                              p.4 4.6.2, p.10     -           at28c64b_sdp_on_13_address_bits
 *                                                                                      at28c64b_write_with_sdp_on_and_13_address_bits
 *   Device identification (A9 at VH, 1FC0H-1FFFH)
 *                              p.4 4.7             id_address vh_level
 *                                                              at28c64b_identification_bytes -
 *   Chip erase (OE at VH; tS tH 1 us, tW 10 ms)
 *                              p.5 T6, p.9 18      erase_ts erase_tw erase_th vh_level
 *                                                              at28c64b_chip_erase_with_oe_at_vh -
 *   No software chip erase     (not in the datasheet)
 *                                                  -           at28c64b_has_no_software_chip_erase -
 *
 * CAT28C64B (Catalyst Doc. 1011 Rev. F, 8 KB, 32-byte page)
 *   Read, byte write (WE or CE controlled), write inhibit
 *                              p.3, p.7, p.10      t_wc_write  cat28c64b_byte_write    all writes
 *   Page write (1-32 bytes, page address at the last WE fall, t_BLC 100 us
 *   from each WE rise, t_WC 5 ms)
 *                              p.6 note 3, p.8     -           cat28c64b_page_address_from_the_last_byte
 *                                                              cat28c64b_t_blc_from_the_rise
 *                                                                                      cat28c64b_write_with_32_byte_pages
 *   DATA polling, toggle bit   p.9                 -           cat28c64b_byte_write    all writes
 *   SDP enable, disable + data (1555/0AAA)
 *                              p.10-11 F9-F12      -           cat28c64b_sdp_disable_with_data
 *                                                                                      cat28c64b_write_with_32_byte_pages
 *   No identification bytes, no chip erase, no high voltage (any pin
 *   VCC + 2 V max)             p.3                 stray_hv (socket)
 *                                                              cat28c64b_allows_no_high_voltage -
 *   tINIT (write inhibit after power-up, 10 ms max)
 *                              p.6                 tPUW        x28c256_power_up_times  all writes (Rev 2.x)
 *   VCC sense                  p.10                (the socket gives 5 V or 0 V)
 *
 * X2864A (Xicor, May 1985, 8 KB, 16-byte page)
 *   Read, byte write (WE or CE controlled), write inhibit
 *                              p.2, p.4, p.7       t_wc_write  x2864a_byte_write       all writes
 *   Page write (2-16 bytes, A4-A12, t_BLC 3-20 us from each WE fall,
 *   tPLW 150 us, t_WC 10 ms)   p.6, p.7            page_leave t_blc_min t_plw
 *                                                              x2864a_page_write
 *                                                              x2864a_t_blc_from_the_fall
 *                                                                                      x2864a_write_with_16_byte_pages
 *   DATA polling (I/O7 only, no toggle bit)
 *                              p.7                 -           x2864a_has_no_toggle_bit
 *                                                                                      x2864a_write_with_16_byte_pages
 *   No SDP, no command decoder p.7                 -           x2864a_has_no_command_decoder
 *                                                                                      x2864a_erase
 *   No high voltage (any pin 7 V max)
 *                              p.2                 stray_hv (socket)
 *                                                              x2864a_allows_no_high_voltage -
 *   Mass program and erase modes
 *                              p.7                 (the datasheet gives no data: "available from Xicor")
 *
 * Memory_Datasheets/05/X2864A.pdf is the same scan as X2864A.pdf (pages 1-7
 * are equal; the flat file has an extra empty page 8). The cites above stay.
 *   Data valid tDV 300 ns      p.4                 t_dv        x2864a_byte_write       x2864a_write_with_16_byte_pages
 *   Conflicts: p.4 prints tWC 10 ms in the Min column, p.6 gives typ 5, max
 *   10 ms: the model takes 10 ms as the maximum. The p.6 waveform starts tWC
 *   at the first /WE fall, p.7 when no /WE fall comes for 20 us. The model
 *   starts the cycle as p.7 says. A programmer that polls, or waits 10 ms
 *   after the last byte, agrees with both.
 *
 * Memory_Datasheets/06/AT28C256.pdf is the Atmel 0006F revision. It is older
 * than AT28C256.pdf (Microchip DS20006386B, which lists Atmel revision M of
 * 2009). Its values of the -15 part are the same; it adds the -20, -25 and
 * -35 grades and other packages. The cites above stay.
 *
 * CAT28C256 (Memory_Datasheets/06/CAT28C256.pdf, Catalyst 25020-0A, 32 KB,
 * 64-byte page). The read and byte write (p.5), polling (p.8) and VCC
 * sense (p.3, p.5) rows are the same as the CAT28C64B rows. The other rows:
 *   Page write (1-64 bytes, A6-A14 at the last WE fall, t_BLC 100 us from
 *   each WE rise, t_WC 5 ms)   p.5, p.7            -           cat28c256_page_write    cat28c256_write
 *   SDP at 5555/2AAA           p.9-10              -           cat28c256_sdp_on_15_address_bits
 *                                                                                      cat28c256_sdp_lock
 *                                                                                      cat28c256_sdp_unlock
 *   No software erase, no high voltage (VCC + 2.0 V)
 *                              p.3                 stray_hv (socket)
 *                                                              cat28c256_allows_no_high_voltage
 *                                                                                      cat28c256_erase
 *   Not modelled: tBLC min 0.1 us (in ns), VWI 3.5 V. Conflicts: the
 *   title "32K-Bit" vs "32K x 8-bits" (p.1). p.5 note 4 starts tBLC at the
 *   WE rise, Figure 5 (p.7) at the CE rise: the socket ends a write at the
 *   first rise of CE or WE, which is both.
 *
 * X28C256 (Memory_Datasheets/06/X28C256.pdf, Xicor 3855-2.0, 32 KB, 64-byte
 * page, 25 pages)
 *   Page write (A6-A14, tBLC 1-100 us from each WE fall, tWC 10 ms)
 *                              p.3, p.13, p.14     page_leave t_blc_min
 *                                                              x28c256_page_write      x28c256_write
 *   DATA polling, toggle bit   p.3                 -           x28c256_page_write      x28c256_write
 *   tDW 10 us after the status read
 *                              p.13, p.15          t_dw        x28c256_next_write_after_t_dw
 *                                                                                      x28c256_write
 *   tDV 1 us                   p.13                t_dv        x28c256_page_write      x28c256_write
 *   SDP, tWPH2 1 us after A0   p.6-8, p.13 note 8  t_wph2      x28c256_sdp_enable_with_t_wph2
 *                                                                                      x28c256_sdp_lock
 *                                                                                      x28c256_sdp_unlock
 *   Protected write: no DATA polling, nothing stored
 *                              p.3, p.6            -           x28c256_protected_write_gives_no_cycle -
 *   No erase, no high voltage (7 V)
 *                              p.10                stray_hv (socket)
 *                                                              x28c256_allows_no_high_voltage
 *                                                                                      x28c256_erase
 *   Not modelled: tWPH 50 ns, VCC sense. Conflicts: the page
 *   is 2-64 bytes (p.3) or 1-64 (p.6): the model takes 1-64. The -35 grade
 *   (p.24) has no AC column. A busy time after a protected write is not
 *   given: the model gives none.
 *
 * AT28C010, AT28C040 (Memory_Datasheets/31, Atmel 0353C and 0542B)
 *   Page write (AT28C010 128 bytes A7-A16, AT28C040 256 bytes A8-A18; tBLC
 *   150 us, tWC 10 ms)         p.3, p.7            page_leave  <part>_page_write       <part>_write
 *   DATA polling, toggle bit   p.3, p.9            -           -                       <part>_write
 *   SDP (A14-A0 address format)
 *                              p.3, p.8            -           -                       <part>_sdp_lock
 *                                                                                      <part>_sdp_unlock
 *   Software chip erase (the p.4 / p.3 code; AT28C_Software_Chip_Erase.pdf
 *   p.1)                                           t_wc_write  -                       <part>_erase
 *   Identification (128 bytes at the top, A9 at 12 V +- 0.5 V)
 *                              AT28C010 p.4, AT28C040 p.3
 *                                                  id_address vh_level
 *                                                              <part>_identification_bytes -
 *   Chip erase, /OE at VH (AT28C010: tS 5 us, tW = tH = 10 ms)
 *                              AT28C010 p.7        erase_ts erase_tw erase_th
 *                                                              at28c010_chip_erase_with_oe_at_vh
 *                                                              at28c010_chip_erase_with_a_short_th -
 *   Conflicts: AT28C040 p.2 and p.3 "extra 256 bytes", p.3 7FF80H-7FFFFH
 *   (128): the model takes the address range. p.8 note 4 "1 to 25 bytes",
 *   the page is 256: the model takes 256. Not given: the A15-A18 of the SDP
 *   addresses (the firmware sends 0).
 *
 * 28C16A, AT28C16, X2816A (Memory_Datasheets/32, 2 KB, 24 pins): byte write
 *   Byte write, no page load   28C16A p.4, p.6     t_wc_write  28c16a_byte_write       <part>_write
 *                              AT28C16 p.3, p.6                at28c16_byte_write
 *                              X2816A p.6                      x2816a_byte_write_and_compare
 *   tWC from the fall of WE or CE (the waveforms)
 *                              28C16A p.5, AT28C16 p.6, X2816A p.4-5
 *   tWP max 1000 ns            AT28C16 p.6         t_wp_max    at28c16_byte_write      at28c16_write
 *   tDV 1000 ns                28C16A p.4 note 2, X2816A p.4
 *                                                  t_dv        28c16a_byte_write       <part>_write
 *   DATA polling (28C16A, AT28C16); none on the X2816A (outputs high Z)
 *                              28C16A p.6, AT28C16 p.3, X2816A p.6
 *                                                  -           x2816a_byte_write_and_compare
 *                                                                                      x2816a_write
 *   Identification, 32 bytes at 7E0H-7FFH (28C16A, AT28C16)
 *                              28C16A p.6, AT28C16 p.3
 *                                                  id_address  28c16a_identification_bytes -
 *   Chip clear, /OE at VH (tS = tH = 1 us, tW 10 ms; not the extra row)
 *                              28C16A p.5-6, AT28C16 p.3, p.7
 *                                                  erase_ts erase_tw erase_th
 *                                                              28c16a_chip_clear_with_oe_at_vh
 *                                                                                      <part>_erase
 *   X2816A: no high voltage (7 V)
 *                              X2816A p.2          stray_hv    x2816a_allows_no_high_voltage
 *   Not modelled: VCC sense, the WE noise filter, the X2816A
 *   mass program and erase modes (no data given). Conflicts: X2816A tWC 10 ms
 *   in the Min column (p.4) and "10ms Max." (p.1): the model takes 10 ms.
 *   28C16A endurance 10^4 (p.1) vs 10^6 (p.3): not a model value. The
 *   28C16A row has vdd_mv 3300; the datasheet gives only 5 V +- 10 %.
 *
 * AT28C17, AT28C64 (Memory_Datasheets/33, 2 KB and 8 KB, 28 pins)
 *   Byte write, the cycle from the end of the pulse (tDB)
 *                              p.3, p.6            t_wc_write  <part>_byte_write_and_rdy_busy
 *                                                                                      <part>_write
 *   tWP max 1000 ns            p.6                 t_wp_max    -                       <part>_write
 *   RDY/BUSY, open drain on pin 1 (bus line 15)
 *                              p.3                 open_drain_driven
 *                                                              <part>_byte_write_and_rdy_busy
 *                                                              <part>_rdy_busy_driven_high
 *                                                                                      <part>_write
 *   Identification, 32 bytes (AT28C17 7E0H-7FFH, AT28C64 1FE0H-1FFFH)
 *                              p.3                 id_address  at28c17_identification_bytes -
 *   Chip clear, /OE at VH      p.3, p.7            erase_ts erase_tw erase_th
 *                                                              at28c17_chip_clear_with_oe_at_vh
 *                                                                                      <part>_erase
 *   Not modelled: VCC sense, tDB 50 ns. Conflicts:
 *   AT28C17 p.10 "24-Lead" for the 28S SOIC, p.9 "28-Lead". The pin map
 *   DIP28_28C64 has pin 1 NC: on these parts it is RDY/BUSY, an output. The
 *   AT28C17 pins 2 and 23 (A12, A11 in the map) are NC.
 *
 * 28C64A, 28C64AF (Memory_Datasheets/48, Microchip DS11109K, 8 KB): byte write
 *   Byte write, tWC 1 ms (F: 200 us) from the fall of WE or CE
 *                              p.4 T1-4, note 1    t_wc_write  28c64a_byte_write_and_rdy_busy
 *                                                              28c64af_byte_write      <part>_write
 *   RDY/BUSY, open drain on pin 1 (bus line 15)
 *                              p.6 2.4             open_drain_driven
 *                                                              28c64a_byte_write_and_rdy_busy
 *                                                                                      <part>_write
 *   Identification, 32 bytes at 1FE0H-1FFFH
 *                              p.6 2.6             id_address  28c64a_identification_bytes -
 *   Chip clear, /OE at VH (tS = tH = 1 us, tW 10 ms; not the extra row)
 *                              p.5 F1-4, p.6 2.7   erase_ts erase_tw erase_th
 *                                                              28c64a_chip_clear_with_oe_at_vh
 *                                                                                      <part>_erase
 *   Not modelled: VCC sense, the WE noise filter, tDB. Conflict: Table 1-5
 *   prints VIH for /OE in the Chip Clear row, p.5 and p.6 2.7 print 12 V.
 *
 * 28C17A, 28C17AF (Memory_Datasheets/48, Microchip DS11127J, 2 KB): byte write
 *   Byte write, tWC 1 ms (F: 200 us) from the fall of WE or CE
 *                              p.4 T1-4, note 1    t_wc_write  28c17a_byte_write_and_rdy_busy
 *                                                              28c17af_byte_write      <part>_write
 *   RDY/BUSY, open drain on pin 1 (bus line 15)
 *                              p.6 2.4             open_drain_driven
 *                                                              28c17a_byte_write_and_rdy_busy
 *                                                                                      <part>_write
 *   Identification, 32 bytes at 7E0H-7FFH
 *                              p.6 2.6             id_address  28c17a_identification_bytes -
 *   Chip clear, /OE at VH (tS = tH = 1 us, tW 10 ms; not the extra row)
 *                              p.5 F1-4, p.6 2.7   erase_ts erase_tw erase_th
 *                                                              28c17a_chip_clear_with_oe_at_vh
 *                                                                                      <part>_erase
 *   Not modelled: VCC sense (3.3 V typical), the WE noise filter (10 ns),
 *   tDB 2-50 ns. Pins 2, 23 and 26 are NC (p.1).
 *
 * AT28HC64B, AT28HC64BF (Memory_Datasheets/48, Microchip DS20006473B, 8 KB)
 *   Page write (1-64 bytes, A6-A12, t_BLC 150 us, t_WC 10 ms; BF: 2 ms)
 *                              p.9, p.14           page_leave  at28hc64b_page_write    <part>_write
 *                                                              at28hc64bf_page_write_cycle_is_2_ms
 *   SDP at 1555H/0AAAH         p.10, p.16-17       -           at28hc64b_sdp_on_13_address_bits
 *                                                                                      <part>_sdp_lock
 *                                                                                      <part>_sdp_unlock
 *   Identification, 64 bytes at 1FC0H-1FFFH
 *                              p.10                id_address  at28hc64b_identification_bytes -
 *   Chip erase, /OE at VH (tS = tH = 5 us, tW 10 ms)
 *                              p.11 T6-2, p.15     erase_ts erase_tw erase_th
 *                                                              at28hc64b_chip_erase_with_oe_at_vh
 *                                                              at28hc64b_chip_erase_with_a_short_ts
 *                                                                                      <part>_erase
 *   Not modelled: VCC sense, the noise filter.
 *
 * X28HC64 (Memory_Datasheets/48, Renesas FN8109 Rev 4.00, 8 KB)
 *   Page write (A6-A12, each byte within 100 us of the preceding WE fall,
 *   t_WC 5 ms max)             p.3, p.12           page_leave  x28hc64_page_write      x28hc64_write
 *                                                              x28hc64_write_cycle_is_5_ms
 *   SDP (1555/0AAA), the protected write
 *                              p.6-7               -           x28hc64_protected_write_stores_nothing
 *                                                                                      x28hc64_sdp_lock
 *                                                                                      x28hc64_sdp_unlock
 *   tDW 10 us                  p.12                t_dw        x28hc64_write_sooner_than_t_dw
 *   tPUR 100 us, tPUW 5 ms     p.10                tPUR tPUW   x28hc64_power_up_times  all operations
 *   No high voltage (7 V)      p.10                stray_hv    x28hc64_allows_no_high_voltage
 *   Not modelled: VCC sense, tBLC min 0.15 us (below the 1 us unit). Conflict:
 *   page 2-64 bytes (p.3) vs 1-64 (p.6): the model takes 1-64.
 *
 * X2816B, X2816C (Memory_Datasheets/48, 1990 Xicor Data Book, 2 KB, NMOS)
 *   Page write (2-16 bytes, A4-A10, t_BLC 3-20 us from the WE fall, t_WC 10 ms)
 *                              p.4, p.7            page_leave t_blc_min
 *                                                              <part>_page_write       <part>_write
 *                                                              <part>_t_blc_from_the_fall
 *   DATA polling on I/O7, no toggle bit
 *                              p.7                 -           <part>_has_no_toggle_bit
 *   t_DV (B: 300 ns, C: 1 us)  p.4                 t_dv        <part>_data_valid_too_late
 *   tDW 500 us                 p.4                 t_dw        <part>_write_sooner_than_t_dw
 *                                                                                      <part>_write
 *   tPUR 1 ms, tPUW 5 ms (typical)
 *                              p.2                 tPUR tPUW   <part>_power_up_times   all operations
 *   No command decoder, no chip erase, no high voltage (7 V)
 *                              p.2 (B), p.3 (C)    stray_hv    <part>_has_no_command_decoder
 *                                                              <part>_allows_no_high_voltage
 *   Not modelled: VCC sense, the WE noise filter. No tPLW is given: a long page
 *   load is valid while each byte comes within t_BLC.
 *
 * X28C64, X28256 (Memory_Datasheets/48, 1990 Xicor Data Book; 8 KB, 32 KB)
 *   Page write (2-64 bytes, each byte within 100 us of the preceding WE fall,
 *   t_WC 10 ms max; tBLC min X28C64 1 us, X28256 2 us)
 *                              p.4, p.7            page_leave t_blc_min
 *                                                              <part>_page_write       <part>_write
 *                                                              <part>_write_cycle_is_10_ms
 *   SDP (X28C64 1555/0AAA, X28256 5555/2AAA), the protected write gives no cycle
 *                              p.7, p.10-12        -           <part>_protected_write_gives_no_cycle
 *                                                                                      <part>_sdp_lock
 *                                                                                      <part>_sdp_unlock
 *   tWPH2 1 us (X28C64 only)   p.4, p.11           t_wph2      x28c64_sdp_data_byte_before_t_wph2
 *   t_DV (X28C64 1 us, X28256 300 ns)
 *                              p.4                 t_dv        <part>_data_valid_too_late
 *   tDW 10 us                  p.4                 t_dw        <part>_write_sooner_than_t_dw
 *   tPUR 100 us, tPUW 5 ms     p.2                 tPUR tPUW   <part>_power_up_times   all operations
 *   No high voltage (7 V)      p.2                 stray_hv    <part>_allows_no_high_voltage
 *   Not modelled: VCC sense, the WE noise filter. The model takes a page of
 *   1-64 bytes: p.7 also describes a single byte write.
 *
 * X28C010 (Memory_Datasheets/48, Renesas FN8105 Rev 1.00, 128 KB)
 *   Page write (1-256 bytes, A8-A16, each byte within 100 us of the preceding
 *   WE fall, t_WC 10 ms max)   p.4, p.12           page_leave  x28c010_page_write      x28c010_write
 *   SDP (5555/2AAA, A15 and A16 don't care), the protected write gives no cycle
 *                              p.4, p.6-8          -           x28c010_sdp_ignores_a15_a16
 *                                                              x28c010_protected_write_gives_no_cycle
 *                                                                                      x28c010_sdp_lock
 *                                                                                      x28c010_sdp_unlock
 *   t_DV 1 us, tDW 10 us       p.12                t_dv t_dw   x28c010_data_valid_too_late
 *                                                              x28c010_write_sooner_than_t_dw
 *   tPUR 100 us, tPUW 5 ms     p.10                tPUR tPUW   x28c010_power_up_times  all operations
 *   No high voltage (7 V)      p.10                stray_hv    x28c010_allows_no_high_voltage
 *   Not modelled: VCC sense, tBLC min 0.2 us (below the 1 us unit). Conflict:
 *   the 1990 Xicor Data Book fact sheet (p.3-112) gives a 128-byte page; the
 *   model takes the 256-byte page of FN8105.
 *
 * AT28HC64, AT28PC64 (Memory_Datasheets/48, 1990 Atmel Data Book; 8 KB)
 *   Page write (1-32 bytes, A5-A12, each byte within 150 us of the first
 *   byte, t_WC 2 ms max)       p.2, p.6            page_leave  <part>_page_write       <part>_write
 *                                                              <part>_load_window_is_150_us_from_the_first_byte
 *   tWP 100-1000 ns, t_DV 1 us p.5                 t_wp_max t_dv <part>_write_pulse_longer_than_t_wp_max
 *   32 identification bytes at 1FE0H-1FFFH, A9 at 12 V
 *                              p.2                 -           <part>_identification_bytes
 *   Chip clear, /OE at 12 V, tS = tH = 1 us, tW 10 ms
 *                              p.2, p.6            hv_erase    <part>_chip_clear_with_oe_at_vh
 *   VCC power-on delay 5 ms (typical)
 *                              p.2                 tPUW        all operations
 *   The 150 us window is tPLW (p.6), from the first byte of the load.
 *   Not modelled: tBLC min 150 ns (below the 1 us unit), VCC sense, the noise
 *   filter. Conflict: the chip erase waveform (p.6) prints VH = 12 +- 0.05 V;
 *   the mode table (p.2) gives 12.0 +- 0.5 V. The model uses the mode table.
 *
 * AT28HC16 (Memory_Datasheets/48, 1990 Atmel Data Book; 2 KB, 24 pins)
 *   Byte write, t_WC 1 ms max from the fall of /WE or /CE, tWP 100-1000 ns
 *                              p.2, p.5            t_wp_max    at28hc16_byte_write     at28hc16_write
 *   16 identification bytes at 7F0H-7FFH, A9 at 12 V
 *                              p.2                 -           at28hc16_identification_bytes
 *   Chip clear, /OE at 12 V, tS = tH = 1 us, tW 10 ms
 *                              p.2, p.6            hv_erase    at28hc16_chip_clear_with_oe_at_vh
 *   VCC power-on delay 5 ms (typical)
 *                              p.2                 tPUW        all operations
 *
 * AT28HC256L (Memory_Datasheets/48, 1990 Atmel Data Book; 32 KB)
 *   The AT28C256 page write, toggle bit, SDP, 64 identification bytes and the
 *   chip erase with /OE at 12 V (tS = tH = 5 us). The datasheet has no
 *   software chip erase.       p.2-3, p.5-8        hv_erase    at28hc256l_chip_erase_with_oe_at_vh
 *
 * AT28MC010 (Memory_Datasheets/48, 1990 Atmel Data Book; 128 KB module)
 *   Page write (1-64 bytes, A6-A16, each byte within 150 us of the previous
 *   byte, t_WC 10 ms max)      p.2, p.6            page_leave  at28mc010_page_write    at28mc010_write
 *   DATA polling and the toggle bit
 *                              p.2, p.8            -           at28mc010_page_write
 *   SDP (5555/2AAA on A14-A0), one state for each quadrant (A15-A16)
 *                              p.7                 -           at28mc010_sdp_enable_turns_on_one_quadrant
 *                                                                                      at28mc010_sdp_lock
 *                                                                                      at28mc010_sdp_unlock
 *   VCC power-on delay 5 ms (typical)
 *                              p.2                 tPUW        all operations
 *   No identification bytes, no chip erase.
 *                              p.3                 stray_hv    at28mc010_allows_no_high_voltage
 *
 * CAT28C16A, CAT28C17A (Memory_Datasheets/48, Catalyst Doc. 1076 Rev. D and
 * Doc. 1075 Rev. B; 2 KB on 24 and 28 pins)
 *   Byte write, t_WC 10 ms max (the -20 grade; -90 and -12: 5 ms)
 *                              p.5, p.7            t_wc_write  <part>_byte_write       <part>_write
 *   RDY/BUSY on pin 1 (CAT28C17A), open drain, low for the internal cycle
 *                              p.2, p.6            -           cat28c17a_byte_write_and_rdy_busy
 *   tINIT: no write before 100 ms (CAT28C16A, -90 and -12) and 20 ms
 *   (CAT28C17A) after VCC rises
 *                              p.5, p.8            tPUW        all operations
 *   No identification bytes, no chip erase, no SDP.
 *                              p.2                 stray_hv    <part>_allows_no_high_voltage
 *
 * CAT28C64A, CAT28C65 (Memory_Datasheets/48, 1992 Catalyst Data Book
 * p.7-25 to p.7-40; 8 KB). The database name CAT28C65 is the CAT28C65A: the
 * CAT28C64A with RDY/BUSY on pin 1.
 *   Page write (1-32 bytes, A5-A12 from the last /WE fall, t_WC 10 ms max).
 *   p.7: each byte load starts within tBLC MIN (10 us) of the preceding /WE
 *   rise, and the cycle starts when /WE stays high tBLC MAX (100 us). The
 *   model takes the 10 us as t_BLC.
 *                              p.5, p.7            page_leave  cat28c64a_page_write    <part>_write
 *                                                              cat28c64a_byte_after_t_blc_starts_a_new_load
 *   tINIT 5-20 ms              p.5, p.8            tPUW        all operations
 *   No toggle bit, no SDP, no identification bytes, no chip erase.
 *
 * CAT28C257, CAT28C010 (Memory_Datasheets/48, Catalyst Doc. 1015 Rev. D and
 * Doc. 25093-00; 32 KB and 128 KB)
 *   Page write (1-128 bytes, the page from the last /WE fall, t_BLC 100 us
 *   from each /WE rise, t_WC 5 ms max)
 *                              p.5, p.7            page_leave  <part>_page_write_of_128_bytes
 *                                                                                      <part>_write
 *   DATA polling and the toggle bit
 *                              p.8                 -           <part>_page_write_of_128_bytes
 *   SDP (5555/2AAA), shipped off
 *                              p.9-10              -           -                       <part>_sdp_lock
 *                                                                                      <part>_sdp_unlock
 *   tPUR 100 us, tPUW 10 ms    p.4                 tPUR tPUW   all operations
 *   No identification bytes, no chip erase.
 *
 * M28C64, M28C64A (Memory_Datasheets/48/M28C64.pdf, ST March 1999, 8 KB)
 *   Page write (1-64 bytes, A6-A12; a load that leaves its page is not
 *   written; t_BLC from each /WE fall, 100 us, A: 20 us; t_WC 3 ms, A: 1 ms)
 *                              p.5, p.11 T10A      page_leave t_wc_write
 *                                                              m28c64_page_write       <part>_write
 *                                                              m28c64_page_leave_writes_nothing
 *                                                              m28c64a_write_cycle_is_1_ms
 *   DATA polling, the toggle bit, PLTS on I/O5, I/O4-I/O0 high impedance
 *                              p.6 F6, p.7         -           m28c64_status_bits      <part>_write
 *   RDY/BUSY, open drain on pin 1 (bus line 15)
 *                              p.7                 open_drain_driven
 *                                                              m28c64_page_write       <part>_write
 *   SDP (1555/0AAA), shipped off
 *                              p.5-6 F4-5          -           m28c64_sdp_enable       <part>_sdp_lock
 *                                                                                      <part>_sdp_unlock
 *   Chip erase (M28C64 only): /CE low, /OE at VCC+7 V, /WE low 10 ms, /OE
 *   low 1 us before /WE rises
 *                              p.6, p.7 F7 T5      erase_ts erase_tw erase_th vh_level
 *                                                              m28c64_chip_erase_with_oe_at_vh
 *                                                                                      <part>_erase
 *   tDV 1 us                   p.11 T10A           t_dv        all writes
 *   tPUR 1 us, tPUW 10 ms      p.4 T4A             tPUR tPUW   all operations
 *   Not modelled: tWPH max 1000 ns (p.11 T10A), which disagrees with the
 *   page load timer of p.5 and p.7 (successive writes up to t_BLC apart),
 *   and tWHRH 3 ms of the chip erase. No identification bytes.
 *
 * M28256 (Memory_Datasheets/48/M28256.pdf, ST November 1997, 32 KB)
 *   Page write (1-64 bytes, A6-A14; a load that leaves its page is not
 *   written; tWHWH 150 us max from each /WE rise, tWHRH 5 ms)
 *                              p.5, p.10 T12       page_leave t_wc_write
 *                                                              m28256_page_write       <part>_write
 *   DATA polling, the toggle bit, PLTS on I/O5
 *                              p.5 F4              -           m28256_page_write       <part>_write
 *   SDP (5555/2AAA), shipped off
 *                              p.6 F5-6            -           -                       <part>_sdp_lock
 *                                                                                      <part>_sdp_unlock
 *   tDV 1 us                   p.10 T12            t_dv        all writes
 *   tPUR 1 us, tPUW 5 ms       p.8 T7              tPUR tPUW   all operations
 *   Not modelled: tWHWH min 0.15 us. No identification bytes, no chip
 *   erase.
 *
 * M28010 (Memory_Datasheets/48/M28010.pdf, ST January 1999, 128 KB)
 *   Page write (1-128 bytes, A7-A16; t_BLC 150 us from each /WE fall; tWC
 *   5 ms for a byte, 10 ms for a page: the model uses 10 ms)
 *                              p.5, p.12 T9A       page_leave t_wc_write
 *                                                              m28010_page_write       <part>_write
 *   Page write abort: a load that leaves its page sets I/O1 and is not
 *   written                    p.5, p.7-8 F7       page_leave  m28010_page_write_abort -
 *   DATA polling, the toggle bit, PLTS on I/O5, I/O0 the SDP state
 *                              p.7-8 F7            -           m28010_page_write_abort <part>_write
 *   SDP (5555/2AAA), shipped off; AA/55/20 reads the SDP state on I/O0
 *                              p.5-7 F4, F5, F8    -           m28010_sdp_status_read  <part>_sdp_lock
 *                                                                                      <part>_sdp_unlock
 *   Software chip erase (AA/55/80/AA/55/10)
 *                              p.6-7 F6            -           m28010_software_chip_erase
 *                                                                                      <part>_erase
 *   tPUR 5 ms, tPUW 5 ms       p.4 T4A             tPUR tPUW   all operations
 *   Pins 1 and 30 are DU (do not use, p.2): not connected for the shield.
 *   No identification bytes.
 *
 * KM28C64 (Memory_Datasheets/48/KM28C64.pdf, 1988 Samsung MOS Memory Data
 * Book p.209-216, 8 KB)
 *   Page write (1-32 bytes; the page address A5-A12 latched on the last /WE;
 *   t_BLC 30 us max from each /WE rise; tWC 5 ms)
 *                              p.4, p.7            t_wc_write  km28c64_page_address_from_the_last_byte
 *                                                              km28c64_t_blc_is_30_us  <part>_write
 *   DATA polling on I/O8; I/O1-I/O7 high impedance during the cycle
 *                              p.6 note 1, p.7     -           km28c64_status_bits     <part>_write
 *   Writes inhibited 5 ms max after VCC reaches VWI
 *                              p.7                 tPUW        all operations
 *   No software data protection, no toggle bit, no identification bytes,
 *   no chip erase. Not modelled: t_BLC min 0.2 us.
 *
 * KM28C64A, KM28C65A (Memory_Datasheets/48/KM28C64A.pdf, 1993 Samsung MOS
 * Memory Data Book p.141-152, 8 KB)
 *   Page write (1-64 bytes; the page address A6-A12 latched on the last /WE;
 *   t_BLC 150 us max from each /WE rise; tWC 5 ms)
 *                              p.4, p.8            t_wc_write  km28c64a_page_write     <part>_write
 *   DATA polling on I/O7, the toggle bit on I/O6
 *                              p.9                 -           km28c64a_status_bits    <part>_write
 *   RDY/BUSY on pin 1 (KM28C65A only, open drain)
 *                              p.1, p.9            -           km28c65a_rdy_busy       <part>_write
 *   SDP (1555/0AAA), JEDEC standard
 *                              p.8, p.10-11        -           km28c64a_sdp_enable     <part>_sdp_lock
 *                                                                                      <part>_sdp_unlock
 *   Writes inhibited 5 ms typ after VCC reaches VWI
 *                              p.8                 tPUW        all operations
 *   No identification bytes, no chip erase. Not modelled: t_BLC min 0.2 us.
 *
 * UPD28C64 (Memory_Datasheets/48/UPD28C64.pdf, 1993 NEC Memory Products
 * Data Book Vol. 2, 8 KB)
 *   Page write (1-32 bytes; the page address A5-A12 of the first byte; t_BLC
 *   3-100 us from /WE fall to /WE fall; tWC 10 ms)
 *                              p.4, p.5, p.9       t_blc_min   upd28c64_page_write     <part>_write
 *                                                  page_leave  upd28c64_page_leave
 *   DATA polling on I/O7 (no toggle bit), tDV 300 ns
 *                              p.4, p.5            t_dv        upd28c64_page_write     <part>_write
 *   Chip erase: /OE at VIHH (15 V), /WE low 10 ms (tOES 500 ns, tCEH
 *   tCH + 3 us)
 *                              p.2, p.4, p.5, p.10 erase_ts    upd28c64_chip_erase     -
 *                                                  erase_th    upd28c64_chip_erase_hold
 *   No software data protection, no toggle bit. Not modelled: the silicon
 *   signature (p.1 names it, the sheet gives no access), the I/O pins at VIH
 *   during the chip erase.
 *
 * UPD28C256 (Memory_Datasheets/48/UPD28C256.pdf, 1993 NEC Memory Products
 * Data Book Vol. 2, 32 KB)
 *   Page write (1-64 bytes; the page address A6-A14 of the first byte; t_BLC
 *   3-100 us from /WE fall to /WE fall; tWPH 2 us; tWC 10 ms)
 *                              p.3, p.5, p.13      t_wph       upd28c256_page_write    <part>_write
 *                                                  t_blc_min
 *   DATA polling on I/O7, the toggle bit on I/O6
 *                              p.5-6 F2            -           upd28c256_page_write    <part>_write
 *   SDP (5555/2AAA), shipped off
 *                              p.7-8 T1, T2        -           upd28c256_sdp_enable    <part>_sdp_lock
 *                                                                                      <part>_sdp_unlock
 *   Software chip erase: AA/55/80/AA/55/10, then a /WE pulse of tEWP 10 ms
 *   within t_BLC; ready tECH 20 us after it
 *                              p.4, p.9 T3, F5     erase_pulse upd28c256_software_chip_erase
 *                                                                                      <part>_erase
 *   No chip erase with a high voltage, no tPUW. Not modelled: the silicon
 *   signature (p.1 names it, the sheet gives no access), tECS 500 ns.
 *
 * HN58C256AP (Memory_Datasheets/48/HN58C256A.pdf, 1996 Hitachi Nonvolatile
 * Memory Data Book, preliminary rev. 0.0, 32 KB, the 28-pin HN58C256A)
 *   Page write (1-64 bytes; the page address A6-A14 latched at the first /WE
 *   fall; each byte within t_BLC 30 us of the /WE fall before it; tWC 10 ms)
 *                              p.9, p.12, p.17     t_wc_write  hn58c256a_t_blc_is_30_us
 *                                                  page_leave  hn58c256a_page_leave    <part>_write
 *   DATA polling on I/O7, the toggle bit on I/O6
 *                              p.14, p.15, p.17    -           hn58c256a_status_bits   <part>_write
 *   SDP (5555/2AAA), shipped off
 *                              p.16, p.18-19       -           hn58c256a_sdp_enable    <part>_sdp_lock
 *                                                                                      <part>_sdp_unlock
 *   No identification bytes, no chip erase, no tPUW. RDY/BUSY and RES are on
 *   the 32-pin HN58C257A only. Not modelled: t_BLC min 0.2 us, the byte load
 *   window tBL 100 us (the cycle starts t_BLC after the last /WE fall).
 *
 * WME128K8 (Memory_Datasheets/48/WME128K8.pdf, Mercury Systems rev. 11, the
 * White Electronic Designs WME128K8-XXX, SMD 5962-96796, a 128 KB monolithic
 * part)
 *   Page write (1-128 bytes; A0-A6 select the byte; each /WE fall restarts
 *   the 150 us timer; tWC 10 ms)
 *                              p.4, p.7            t_wc_write  wme128k8_t_blc_restarts_at_each_we_fall
 *                                                  page_leave  wme128k8_page_write     <part>_write
 *   DATA polling on I/O7, the toggle bit on I/O6
 *                              p.6                 -           wme128k8_status_bits    <part>_write
 *   SDP (5555/2AAA on A16-A0), shipped off; a write without the code runs
 *   tWC and stores nothing
 *                              p.8-9               -           wme128k8_sdp_enable     <part>_sdp_lock
 *                                                              wme128k8_protected_write
 *                                                                                      <part>_sdp_unlock
 *   VCC power-on delay 5 ms (typical)
 *                              p.9                 t_puw       -
 *   No identification bytes, no chip erase. Not modelled: tWPH 50 ns, the
 *   noise filter (pulses below 15 ns typical).
 */

#pragma once

#include "eeprom28c.h"

namespace ds {

/* ------------------------------------------------------- truth tables */

/* A row of the mode tables below. The parts have no VPP pin, no second
 * select pin and no D/NV pin, and only the ID rows give A9 or A0: those
 * columns are X. */
inline TruthRow row28(const char* name, T ce, T oe, T we, T a9, Mode mode, Pulse pulse = Pulse::NONE) {
    return TruthRow{name, ce, oe, we, T::X, T::X, a9, T::X, T::X, mode, pulse};
}

/* The Atmel "Operating Modes" table (CE, OE, WE, I/O). The AT28C256 (p.11
 * Table 6-1), AT28C64B (p.5), AT28C16, AT28C17 and AT28C64 (p.4) print
 * these seven rows. The AT28C010 and AT28C040 (p.4) print the first six
 * (no Chip Erase row). The Write Inhibit rows print the I/O as a dash (not
 * given). Where an X of a row covers the Read or the Write row, the checker
 * uses that row (truth_table.h). */
inline TruthTable atmel_modes(const char* cite, bool chip_erase) {
    TruthTable t{cite,
                 {
                     row28("Read", T::L, T::L, T::H, T::X, Mode::READ),
                     row28("Write", T::L, T::H, T::L, T::X, Mode::WRITE),
                     row28("Standby/Write Inhibit", T::H, T::X, T::X, T::X, Mode::STANDBY),
                     row28("Write Inhibit", T::X, T::X, T::H, T::X, Mode::WRITE_INHIBIT),
                     row28("Write Inhibit", T::X, T::L, T::X, T::X, Mode::WRITE_INHIBIT),
                     row28("Output Disable", T::X, T::H, T::X, T::X, Mode::OUTPUT_DISABLE),
                 }};
    if (chip_erase) {
        /* VH = 12.0 V +- 0.5 V */
        t.rows.push_back(row28("Chip Erase", T::L, T::VPE, T::L, T::X, Mode::ERASE));
    }
    return t;
}

/* The Xicor "Mode Selection" table (CE, OE, WE, Mode, I/O): X2864A.pdf p.2,
 * X2816A.pdf p.2 and X28C256.pdf p.11 print these five rows. The Write
 * Inhibit rows print the I/O as a dash (not given). */
inline TruthTable xicor_modes(const char* cite) {
    return TruthTable{cite,
                      {
                          row28("Read", T::L, T::L, T::H, T::X, Mode::READ),
                          row28("Write", T::L, T::H, T::L, T::X, Mode::WRITE),
                          row28("Standby and Write Inhibit", T::H, T::X, T::X, T::X, Mode::STANDBY),
                          row28("Write Inhibit", T::X, T::L, T::X, T::X, Mode::WRITE_INHIBIT),
                          row28("Write Inhibit", T::X, T::X, T::H, T::X, Mode::WRITE_INHIBIT),
                      }};
}

/* The Catalyst "Mode Selection" table (CE, WE, OE, I/O, Power):
 * CAT28C64B.pdf p.3 and CAT28C256.pdf p.4 print these five rows. The table
 * draws the write pulses as a low pulse. */
inline TruthTable catalyst_modes(const char* cite) {
    return TruthTable{cite,
                      {
                          row28("Read", T::L, T::L, T::H, T::X, Mode::READ),
                          row28("Byte Write (WE Controlled)", T::L, T::H, T::L, T::X, Mode::WRITE, Pulse::WE),
                          row28("Byte Write (CE Controlled)", T::L, T::H, T::L, T::X, Mode::WRITE, Pulse::CE),
                          row28("Standby, and Write Inhibit", T::H, T::X, T::X, T::X, Mode::STANDBY),
                          /* High-Z, power ACTIVE */
                          row28("Read and Write Inhibit", T::X, T::H, T::H, T::X, Mode::OUTPUT_DISABLE),
                      }};
}

/* ------------------------------------------------------- DIP pinouts */

/* AT28C256.pdf: Microchip DS20006386B (2020-2022). */
inline const Eeprom28Spec& at28c256() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "AT28C256";
        e.cite = "AT28C256.pdf p.10 Device Operation";
        e.cite_poll = "AT28C256.pdf p.10, p.19-20";
        e.cite_sdp = "AT28C256.pdf p.16-17";
        e.size = 0x8000;
        e.page_size = 64;              /* p.6, p.10: A6-A14 */
        e.t_wc_us = 10000;             /* p.14 Table 6-4 */
        e.t_blc_us = 150;              /* p.10, p.14 Table 6-4 */
        e.has_toggle_bit = true;       /* p.10 */
        e.has_sdp = true;              /* p.10 */
        e.has_software_erase = true;   /* p.11 "Optional Chip Erase Mode" */
        e.t_ec_us = 20000;             /* AT28C_Software_Chip_Erase.pdf p.1 */
        e.cite_erase = "AT28C_Software_Chip_Erase.pdf p.1 note 2";
        e.id_base = 0x7FC0;            /* p.11 Device Identification */
        e.cite_id = "AT28C256.pdf p.11 Device Identification";
        e.hv_erase_ts_us = 5;          /* p.15 6.10 note 1 */
        e.hv_erase_th_us = 5;
        e.hv_erase_tw_us = 10000;      /* p.15 6.10 note 2 */
        e.cite_hv_erase = "AT28C256.pdf p.15 6.10";
        e.t_puw_us = 5000;
        e.cite_pu = "AT28C256.pdf p.10 VCC power-on delay, 5 ms (typical)";
        e.truth = atmel_modes("AT28C256.pdf p.11 Table 6-1 Operating Modes", true);
        e.pinout = PINOUT_AT28C256();
        return e;
    }();
    return s;
}

/* AT28C64B.pdf: Atmel 0270L-PEEPR-2/09. */
inline const Eeprom28Spec& at28c64b() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "AT28C64B";
        e.cite = "AT28C64B.pdf p.3 4.3 Page Write";
        e.cite_poll = "AT28C64B.pdf p.4 4.4-4.5";
        e.cite_sdp = "AT28C64B.pdf p.10";
        e.size = 0x2000;
        e.page_size = 64;              /* p.3: A6-A12 */
        e.t_wc_us = 10000;             /* p.9 16 */
        e.t_blc_us = 150;
        e.has_toggle_bit = true;       /* p.4 4.5 */
        e.has_sdp = true;              /* p.4 4.6.2, p.10: 1555H/0AAAH */
        e.id_base = 0x1FC0;            /* p.4 4.7 */
        e.cite_id = "AT28C64B.pdf p.4 4.7";
        e.hv_erase_ts_us = 1;          /* p.9 18 */
        e.hv_erase_th_us = 1;
        e.hv_erase_tw_us = 10000;
        e.cite_hv_erase = "AT28C64B.pdf p.9 18";
        e.t_puw_us = 5000;
        e.cite_pu = "AT28C64B.pdf p.4 VCC power-on delay, 5 ms (typical)";
        e.truth = atmel_modes("AT28C64B.pdf p.5 6. Operating Modes", true);
        e.pinout = PINOUT_AT28C64B();
        return e;
    }();
    return s;
}

/* CAT28C64B.pdf: Catalyst Doc. No. 1011, Rev. F. */
inline const Eeprom28Spec& cat28c64b() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "CAT28C64B";
        e.cite = "CAT28C64B.pdf p.8 Page Write";
        e.cite_poll = "CAT28C64B.pdf p.9";
        e.cite_sdp = "CAT28C64B.pdf p.10-11";
        e.size = 0x2000;
        e.page_size = 32;              /* p.8: A5-A12 */
        e.t_wc_us = 5000;              /* p.6 */
        e.t_blc_us = 100;              /* p.6; note 3: from each WE rise */
        e.page_from_last_byte = true;  /* p.8: "latched on the last falling edge of WE" */
        e.has_toggle_bit = true;       /* p.9 */
        e.has_sdp = true;              /* p.10-11: 1555/0AAA */
        e.t_puw_us = 10000;
        e.cite_pu = "CAT28C64B.pdf p.6 tINIT 5-10 ms, p.10";
        e.truth = catalyst_modes("CAT28C64B.pdf p.3 Mode Selection");
        e.pinout = PINOUT_CAT28C64B();
        return e;
    }();
    return s;
}

/* X2864A.pdf: Xicor, May 1985. */
inline const Eeprom28Spec& x2864a() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "X2864A";
        e.cite = "X2864A.pdf p.6-7 Page Write Operation";
        e.cite_poll = "X2864A.pdf p.7 DATA Polling";
        e.size = 0x2000;
        e.page_size = 16;              /* p.7: A4-A12 */
        e.t_wc_us = 10000;             /* p.4, p.6 */
        e.t_blc_us = 20;               /* p.6 */
        e.t_blc_min_us = 3;            /* p.6 */
        e.blc_from_fall = true;        /* p.7: "within 20 us of the falling edge of WE of the preceding cycle" */
        e.t_plw_us = 150;              /* p.6 tPLW */
        e.t_dv_ns = 300;               /* p.4 tDV */
        e.cite_wp = "X2864A.pdf p.4";
        e.truth = xicor_modes("X2864A.pdf p.2 (3-42) Mode Selection");
        e.pinout = PINOUT_X2864A();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/06/CAT28C256.pdf: Catalyst Doc. No. 25020-0A 2/98. The
 * CAT28C64B rules on 32 KB with a 64-byte page and SDP at 5555/2AAA. */
inline const Eeprom28Spec& cat28c256() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "CAT28C256";
        e.cite = "Memory_Datasheets/06/CAT28C256.pdf p.7 Page Write";
        e.cite_poll = "Memory_Datasheets/06/CAT28C256.pdf p.8";
        e.cite_sdp = "Memory_Datasheets/06/CAT28C256.pdf p.9-10";
        e.size = 0x8000;
        e.page_size = 64;              /* p.7: A6-A14 */
        e.t_wc_us = 5000;              /* p.5 */
        e.t_blc_us = 100;              /* p.5 note 4: from each WE rise */
        e.page_from_last_byte = true;  /* p.7: "latched on the last falling edge of WE" */
        e.has_toggle_bit = true;       /* p.8 */
        e.has_sdp = true;              /* p.9-10 */
        e.t_puw_us = 10000;
        e.cite_pu = "Memory_Datasheets/06/CAT28C256.pdf p.5 tINIT 5-10 ms, p.9";
        e.truth = catalyst_modes("Memory_Datasheets/06/CAT28C256.pdf p.4 Mode Selection");
        e.pinout = PINOUT_CAT28C256();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/06/X28C256.pdf: Xicor 3855-2.0, 8/19/98 (p.1-15 are the
 * X28C256 data). */
inline const Eeprom28Spec& x28c256() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "X28C256";
        e.cite = "Memory_Datasheets/06/X28C256.pdf p.3 Page Write Operation";
        e.cite_poll = "Memory_Datasheets/06/X28C256.pdf p.3";
        e.cite_sdp = "Memory_Datasheets/06/X28C256.pdf p.6-8";
        e.size = 0x8000;
        e.page_size = 64;              /* p.3: A6-A14 */
        e.t_wc_us = 10000;             /* p.13 */
        e.t_blc_us = 100;              /* p.3, p.13 */
        e.t_blc_min_us = 1;            /* p.13 */
        e.blc_from_fall = true;        /* p.3: "within 100us of the falling edge of the preceding WE" */
        e.has_toggle_bit = true;       /* p.3 */
        e.has_sdp = true;              /* p.6-8 */
        e.protected_write_no_cycle = true; /* p.3: "DATA Polling will not operate" */
        e.t_dv_ns = 1000;              /* p.13 tDV */
        e.cite_wp = "Memory_Datasheets/06/X28C256.pdf p.13";
        e.t_wph2_us = 1;               /* p.13 note 8 */
        e.t_dw_us = 10;                /* p.13, p.15 */
        e.cite_ac = "Memory_Datasheets/06/X28C256.pdf p.13, p.15";
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/06/X28C256.pdf p.11 tPUR, tPUW";
        e.truth = xicor_modes("Memory_Datasheets/06/X28C256.pdf p.11 Mode Selection");
        e.pinout = PINOUT_X28C256();
        return e;
    }();
    return s;
}

/* The AT28C010 and AT28C040 (Atmel, Memory_Datasheets/31): a page load with
 * SDP, DATA polling and the toggle bit, 128 identification bytes. */
inline Eeprom28Spec at28c0x0(const char* part, const char* cite, const char* sdp,
                             const char* poll, const char* id, uint32_t size, uint32_t page) {
    Eeprom28Spec e{};
    e.part = part;
    e.cite = cite;
    e.cite_poll = poll;
    e.cite_sdp = sdp;
    e.size = size;
    e.page_size = page;
    e.t_wc_us = 10000;             /* p.7 tWC */
    e.t_blc_us = 150;              /* p.3, p.7 tBLC */
    e.has_toggle_bit = true;       /* p.3 */
    e.has_sdp = true;              /* p.3, p.8 */
    /* The software chip erase: the datasheet (AT28C010 p.4, AT28C040 p.3)
     * names a 6-byte code and refers to the application note. */
    e.has_software_erase = true;
    e.t_ec_us = 20000;             /* AT28C_Software_Chip_Erase.pdf p.1 */
    e.cite_erase = "AT28C_Software_Chip_Erase.pdf p.1 note 2";
    e.id_base = size - 128;        /* the top 128 bytes */
    e.id_bytes = 128;
    e.cite_id = id;
    return e;
}

/* Memory_Datasheets/31/AT28C010.pdf: Atmel 0353C. */
inline const Eeprom28Spec& at28c010() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = at28c0x0("AT28C010", "Memory_Datasheets/31/AT28C010.pdf p.3 Page Write",
                                  "Memory_Datasheets/31/AT28C010.pdf p.3, p.8",
                                  "Memory_Datasheets/31/AT28C010.pdf p.3, p.9",
                                  "Memory_Datasheets/31/AT28C010.pdf p.4 Device Identification", 0x20000, 128);
        e.hv_erase_ts_us = 5;          /* p.7 Chip Erase Waveforms */
        e.hv_erase_th_us = 10000;      /* p.7: tW = tH = 10 ms */
        e.hv_erase_tw_us = 10000;
        e.cite_hv_erase = "Memory_Datasheets/31/AT28C010.pdf p.7";
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/31/AT28C010.pdf p.3 VCC power-on delay, 5 ms (typical)";
        e.truth = atmel_modes("Memory_Datasheets/31/AT28C010.pdf p.4 Operating Modes", false);
        e.pinout = PINOUT_AT28C010();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/31/AT28C040.pdf: Atmel 0542B-04/98. A 256-byte page. No
 * chip erase with /OE at VH: /OE allows no high voltage. */
inline const Eeprom28Spec& at28c040() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = at28c0x0("AT28C040", "Memory_Datasheets/31/AT28C040.pdf p.3 Page Write",
                                         "Memory_Datasheets/31/AT28C040.pdf p.3, p.8",
                                         "Memory_Datasheets/31/AT28C040.pdf p.3, p.9",
                                         "Memory_Datasheets/31/AT28C040.pdf p.3 Device Identification", 0x80000, 256);
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/31/AT28C040.pdf p.3 VCC power-on delay, 5 ms (typical)";
        e.truth = atmel_modes("Memory_Datasheets/31/AT28C040.pdf p.4 Operating Modes", false);
        e.pinout = PINOUT_AT28C040();
        return e;
    }();
    return s;
}

/* A byte-write part with the chip clear (/OE at VH, tS = tH = 1 us, tW 10 ms)
 * and 32 identification bytes at the top. */
inline Eeprom28Spec byte28(const char* part, const char* cite, const char* poll, uint32_t size, uint64_t t_wc_us,
                           const char* id, const char* hv_erase) {
    Eeprom28Spec e{};
    e.part = part;
    e.cite = cite;
    e.cite_poll = poll;
    e.size = size;
    e.page_size = 1;
    e.byte_write = true;
    e.t_wc_us = t_wc_us;
    e.id_base = size - 32;
    e.id_bytes = 32;
    e.cite_id = id;
    e.hv_erase_ts_us = 1;
    e.hv_erase_th_us = 1;
    e.hv_erase_tw_us = 10000;
    e.cite_hv_erase = hv_erase;
    return e;
}

/* The Microchip 28C16A and 28C64A tables: p.6 2.0 (CE, OE, WE, I/O) and p.5
 * Table 1-5 Supplementary Control (CE, OE, WE, A9, VCC, I/O). VH = 12.0 V
 * +- 0.5 V. The p.6 Write Inhibit rows X L X and X X H print High Z, also at
 * the levels of the Read row (CE L, OE L, WE H), where the Read row prints
 * DOUT. The table does not agree with itself there, so those levels stay
 * out: these two rows are split at CE, and each part keeps the High Z of the
 * row. */
inline TruthTable mc28c_modes(const char* cite) {
    return TruthTable{
        cite,
        {
            row28("Read", T::L, T::L, T::H, T::X, Mode::READ),
            row28("Standby", T::H, T::X, T::X, T::X, Mode::STANDBY),
            row28("Write Inhibit", T::H, T::X, T::X, T::X, Mode::STANDBY),
            /* Write Inhibit: X L X, High Z */
            row28("Write Inhibit X L X [CE H]", T::H, T::L, T::X, T::X, Mode::STANDBY),
            row28("Write Inhibit X L X [CE L, WE L]", T::L, T::L, T::L, T::X, Mode::OUTPUT_DISABLE),
            /* Write Inhibit: X X H, High Z */
            row28("Write Inhibit X X H [CE H]", T::H, T::X, T::H, T::X, Mode::STANDBY),
            row28("Write Inhibit X X H [CE L, OE H]", T::L, T::H, T::H, T::X, Mode::OUTPUT_DISABLE),
            row28("Byte Write", T::L, T::H, T::L, T::X, Mode::WRITE),
            /* Byte Clear: "Automatic Before Each Write", no pin levels. */
            row28("Chip Clear", T::L, T::VPE, T::L, T::X, Mode::ERASE),
            row28("Extra Row Read", T::L, T::L, T::H, T::VPE, Mode::ID),
            /* CE and WE: "Pulsed per programming waveforms". p.4 Figure 1-2
             * draws CE and WE as one low pulse, and p.4 note 1 starts the
             * write at the later fall: the row takes CE low and a WE pulse. */
            row28("Extra Row Write", T::L, T::H, T::L, T::VPE, Mode::WRITE, Pulse::WE),
        }};
}

/* Memory_Datasheets/32/28C16A.pdf: Microchip DS11125G. tWC from the fall of
 * /WE (p.5 Figure 1-3). */
inline const Eeprom28Spec& mc28c16a() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = byte28("28C16A", "Memory_Datasheets/32/28C16A.pdf p.4, p.6 2.4",
                                "Memory_Datasheets/32/28C16A.pdf p.6 2.5", 0x800, 1000,
                                "Memory_Datasheets/32/28C16A.pdf p.6 2.6",
                                "Memory_Datasheets/32/28C16A.pdf p.5 Figure 1-4, p.6 2.7");
        e.wc_from_fall = true;
        e.t_dv_ns = 1000;              /* p.4 note 2 */
        e.cite_wp = "Memory_Datasheets/32/28C16A.pdf p.4 note 2";
        e.truth = mc28c_modes("Memory_Datasheets/32/28C16A.pdf p.6 2.0 Operation Mode table, p.5 Table 1-5 Supplementary Control");
        e.pinout = PINOUT_MC28C16A();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/32/AT28C16.pdf: Atmel 0540B-10/98. tWC from the fall of
 * /WE or /CE (p.6 waveforms). */
inline const Eeprom28Spec& at28c16() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = byte28("AT28C16", "Memory_Datasheets/32/AT28C16.pdf p.3 Byte Write",
                                "Memory_Datasheets/32/AT28C16.pdf p.3", 0x800, 1000,
                                "Memory_Datasheets/32/AT28C16.pdf p.3 Device Identification",
                                "Memory_Datasheets/32/AT28C16.pdf p.3, p.7");
        e.wc_from_fall = true;
        e.t_wp_max_ns = 1000;          /* p.6 tWP 100-1000 ns */
        e.cite_wp = "Memory_Datasheets/32/AT28C16.pdf p.6";
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/32/AT28C16.pdf p.3 VCC power on delay, 5 ms (typical)";
        e.truth = atmel_modes("Memory_Datasheets/32/AT28C16.pdf p.4 Operating Modes", true);
        e.pinout = PINOUT_AT28C16();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/32/X2816A.pdf: Xicor, May 1985 (NMOS). No status: D0-D7
 * are high impedance during the cycle. No high voltage on any pin (7 V). */
inline const Eeprom28Spec& x2816a() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "X2816A";
        e.cite = "Memory_Datasheets/32/X2816A.pdf p.6 Writes";
        e.cite_poll = "Memory_Datasheets/32/X2816A.pdf p.6";
        e.size = 0x800;
        e.page_size = 1;
        e.byte_write = true;
        e.wc_from_fall = true;         /* p.4, p.5 waveforms */
        e.t_wc_us = 10000;             /* p.1 "10ms Max.", p.4 */
        e.no_status = true;            /* p.6 */
        e.t_dv_ns = 1000;              /* p.4 tDV */
        e.cite_wp = "Memory_Datasheets/32/X2816A.pdf p.4";
        e.truth = xicor_modes("Memory_Datasheets/32/X2816A.pdf p.2 (3-14) Mode Selection");
        e.pinout = PINOUT_X2816A();
        return e;
    }();
    return s;
}

/* The Xicor 1990 data book X2816B and X2816C datasheets (NMOS, 2048 x 8): a
 * 16-byte page (A4-A10), each byte load within 3-20 us of the previous /WE
 * fall, tWC 10 ms max, DATA polling on I/O7 only, tDW 500 us after the poll
 * that finds the end of the cycle. No SDP, no identification bytes, no chip
 * erase. Any pin 7 V max. The two parts differ in tDV and in the page of the
 * mode table. */
inline Eeprom28Spec xicor2816_page(const char* part, const char* cite, const char* cite_poll, const char* cite_ac,
                                   const char* cite_pu, const char* cite_modes) {
    Eeprom28Spec e{};
    e.part = part;
    e.cite = cite;
    e.cite_poll = cite_poll;
    e.size = 0x800;
    e.page_size = 16;              /* p.7: A4-A10 */
    e.t_wc_us = 10000;             /* p.4 tWC max, the time the part needs to end the cycle */
    e.t_blc_us = 20;               /* p.4 tBLC max, p.7 */
    e.t_blc_min_us = 3;            /* p.4 tBLC min */
    e.blc_from_fall = true;        /* p.7: "within 20 us of the falling edge of the preceding WE" */
    e.t_dw_us = 500;               /* p.4 tDW */
    e.t_pur_us = 1000;             /* p.2 tPUR (typical) */
    e.t_puw_us = 5000;             /* p.2 tPUW (typical) */
    e.cite_pu = cite_pu;
    e.cite_wp = cite_ac;
    e.cite_ac = cite_ac;
    e.truth = xicor_modes(cite_modes);
    return e;
}

/* Memory_Datasheets/48/X2816B.pdf: Xicor 1990 data book p.3-9 to p.3-17. */
inline const Eeprom28Spec& x2816b() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = xicor2816_page(
            "X2816B", "Memory_Datasheets/48/X2816B.pdf p.4 tBLC, p.7 Page Write Operation",
            "Memory_Datasheets/48/X2816B.pdf p.7 DATA Polling", "Memory_Datasheets/48/X2816B.pdf p.4",
            "Memory_Datasheets/48/X2816B.pdf p.2 Typical Power-Up Timing",
            "Memory_Datasheets/48/X2816B.pdf p.2 Mode Selection");
        e.t_dv_ns = 300;               /* p.4 tDV */
        e.pinout = PINOUT_X2816B();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/X2816C.pdf: Xicor 1990 data book p.3-19 to p.3-27. */
inline const Eeprom28Spec& x2816c() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = xicor2816_page(
            "X2816C", "Memory_Datasheets/48/X2816C.pdf p.4 tBLC, p.7 Page Write Operation",
            "Memory_Datasheets/48/X2816C.pdf p.7 DATA Polling", "Memory_Datasheets/48/X2816C.pdf p.4",
            "Memory_Datasheets/48/X2816C.pdf p.2 Typical Power-Up Timing",
            "Memory_Datasheets/48/X2816C.pdf p.3 Mode Selection");
        e.t_dv_ns = 1000;              /* p.4 tDV */
        e.pinout = PINOUT_X2816C();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/44/28C04A.pdf (Microchip DS11126H): the 512 x 8 byte-write
 * EEPROM. p.6 2.0 Operation Mode table, p.6 2.6 Chip Clear. The byte clear is
 * automatic before each write, so the table has no pin levels for it. A chip
 * clear raises /OE to VH with /WE and /CE low (p.5 Figure 1-4). The Write
 * Inhibit rows with OE low are split at CE, as for the 28C16A: the Read row
 * (CE L, OE L, WE H) keeps DOUT. */
inline TruthTable mc28c04a_modes() {
    return TruthTable{
        "Memory_Datasheets/44/28C04A.pdf p.6 2.0 Operation Mode table, p.6 2.6 Chip Clear",
        {
            row28("Read", T::L, T::L, T::H, T::X, Mode::READ),
            row28("Standby", T::H, T::X, T::X, T::X, Mode::STANDBY),
            row28("Write Inhibit", T::H, T::X, T::X, T::X, Mode::STANDBY),
            row28("Write Inhibit X L X [CE H]", T::H, T::L, T::X, T::X, Mode::STANDBY),
            row28("Write Inhibit X L X [CE L, WE L]", T::L, T::L, T::L, T::X, Mode::OUTPUT_DISABLE),
            row28("Write Inhibit X X H [CE H]", T::H, T::X, T::H, T::X, Mode::STANDBY),
            row28("Write Inhibit X X H [CE L, OE H]", T::L, T::H, T::H, T::X, Mode::OUTPUT_DISABLE),
            row28("Byte Write", T::L, T::H, T::L, T::X, Mode::WRITE),
            row28("Chip Clear", T::L, T::VPE, T::L, T::X, Mode::ERASE),
        }};
}

/* The 28C04A and 28C04AF share one spec. Only the write cycle differs: the
 * blank suffix has tWC 1 ms and the F suffix 200 us (p.7 Product
 * Identification System). tWC counts from the fall of /WE or /CE (p.4 note 1).
 * Data polling on I/O7 (p.6 2.5). No page load, no SDP, no software chip
 * erase, no product identification. */
inline Eeprom28Spec mc28c04_spec(const char* part, uint64_t t_wc_us, const char* cite_wc) {
    Eeprom28Spec e{};
    e.part = part;
    e.cite = cite_wc;
    e.cite_poll = "Memory_Datasheets/44/28C04A.pdf p.6 2.5";
    e.size = 0x200;
    e.page_size = 1;
    e.byte_write = true;
    e.wc_from_fall = true;
    e.t_wc_us = t_wc_us;
    e.wc_write_unstated = true;    /* p.4, p.6 2.4: no word on a write during tWC */
    e.t_dv_ns = 1000;              /* p.4 note 2 */
    e.cite_wp = "Memory_Datasheets/44/28C04A.pdf p.4 note 2";
    e.hv_erase_ts_us = 1;          /* p.5 Figure 1-4: tS = tH = 1 us */
    e.hv_erase_th_us = 1;
    e.hv_erase_tw_us = 10000;      /* p.5 Figure 1-4: tW = 10 ms */
    e.cite_hv_erase = "Memory_Datasheets/44/28C04A.pdf p.5 Figure 1-4, p.6 2.6";
    e.truth = mc28c04a_modes();
    e.pinout = PINOUT_MC28C04A();
    return e;
}

inline const Eeprom28Spec& mc28c04a() {
    static Eeprom28Spec s = mc28c04_spec("28C04A", 1000,
                                         "Memory_Datasheets/44/28C04A.pdf p.4 note 1, p.7 (blank suffix: tWC 1 ms)");
    return s;
}

inline const Eeprom28Spec& mc28c04af() {
    static Eeprom28Spec s = mc28c04_spec("28C04AF", 200,
                                         "Memory_Datasheets/44/28C04A.pdf p.4 note 1, p.7 (F suffix: tWC 200 us)");
    return s;
}

/* Memory_Datasheets/44/AT28C04.pdf: Atmel (2-39 to 2-47), the 512 x 8
 * byte-write EEPROM. The AT28C04 and the AT28C04E/F share one spec. Only the
 * write cycle differs: tWC 1.0 ms max, E/F 200 us max (p.5). tWC counts from
 * the fall of /WE or /CE (p.5 waveforms). DATA polling on I/O7 (p.2). The
 * Operating Modes table (p.2) has the seven Atmel rows. No page load, no SDP,
 * no software chip erase, no identification mode. */
inline Eeprom28Spec at28c04_spec(const char* part, uint64_t t_wc_us, const char* cite_wc) {
    Eeprom28Spec e{};
    e.part = part;
    e.cite = cite_wc;
    e.cite_poll = "Memory_Datasheets/44/AT28C04.pdf p.2 DATA POLLING";
    e.size = 0x200;
    e.page_size = 1;
    e.byte_write = true;
    e.wc_from_fall = true;
    e.t_wc_us = t_wc_us;
    e.wc_write_unstated = true;    /* p.2 BYTE WRITE: no word on a write during tWC */
    e.t_wp_max_ns = 1000;          /* p.5 tWP 100-1000 ns */
    e.cite_wp = "Memory_Datasheets/44/AT28C04.pdf p.5 tWP";
    e.hv_erase_ts_us = 1;          /* p.6 Chip Erase Waveforms: tS = tH = 1 us */
    e.hv_erase_th_us = 1;
    e.hv_erase_tw_us = 10000;      /* p.6: tW = 10 ms; p.2 CHIP CLEAR */
    e.cite_hv_erase = "Memory_Datasheets/44/AT28C04.pdf p.2 CHIP CLEAR, p.6 Chip Erase Waveforms";
    e.t_puw_us = 5000;
    e.cite_pu = "Memory_Datasheets/44/AT28C04.pdf p.2 WRITE PROTECTION, Vcc power on delay 5 ms (typical)";
    e.truth = atmel_modes("Memory_Datasheets/44/AT28C04.pdf p.2 Operating Modes", true);
    e.pinout = PINOUT_AT28C04();
    return e;
}

inline const Eeprom28Spec& at28c04() {
    static Eeprom28Spec s = at28c04_spec("AT28C04", 1000,
                                         "Memory_Datasheets/44/AT28C04.pdf p.2 BYTE WRITE, p.5 tWC (AT28C04: 1.0 ms)");
    return s;
}

inline const Eeprom28Spec& at28c04f() {
    static Eeprom28Spec s = at28c04_spec(
        "AT28C04F", 200, "Memory_Datasheets/44/AT28C04.pdf p.2 FAST BYTE WRITE, p.5 tWC (AT28C04E/F: 200 us)");
    return s;
}

/* Memory_Datasheets/44/XL2804A.pdf: EXEL (3-5 to 3-11), the 512 x 8 5 V-only
 * byte-write EEPROM. The PDF page is given first, the printed page after it.
 * The Mode Selection table (p.3 (3-7)) without its Chip Erase row: that mode
 * puts VH (15-18 V, p.4 (3-8)) on /OE with a byte write of FFh, and the
 * datasheet gives no timing for it ("Contact EXEL for details"). The model has
 * no chip erase, so a high voltage on any pin is stray_hv. */
inline TruthTable xl2804a_modes() {
    return TruthTable{"Memory_Datasheets/44/XL2804A.pdf p.3 (3-7) Mode Selection",
                      {
                          row28("Standby", T::H, T::X, T::X, T::X, Mode::STANDBY),
                          row28("Read", T::L, T::L, T::H, T::X, Mode::READ),
                          row28("Byte Write (WE Controlled)", T::L, T::H, T::L, T::X, Mode::WRITE, Pulse::WE),
                          row28("Byte Write (CE Controlled)", T::L, T::H, T::L, T::X, Mode::WRITE, Pulse::CE),
                          row28("Write Inhibit", T::X, T::L, T::X, T::X, Mode::WRITE_INHIBIT),
                      }};
}

/* No status: the I/O pins are high impedance during the cycle (p.3 (3-7)
 * Write Mode), so the part has no DATA polling. tWC counts from the fall of
 * /WE or /CE (p.6-7 (3-10, 3-11) Figures 3 and 4). */
inline const Eeprom28Spec& xl2804a() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "XL2804A";
        e.cite = "Memory_Datasheets/44/XL2804A.pdf p.3 (3-7) Write Mode, p.5 (3-9) tWC";
        e.cite_poll = "Memory_Datasheets/44/XL2804A.pdf p.3 (3-7) Write Mode";
        e.size = 0x200;
        e.page_size = 1;
        e.byte_write = true;
        e.wc_from_fall = true;         /* p.6-7 (3-10, 3-11) Figures 3 and 4 */
        e.t_wc_us = 10000;             /* p.5 (3-9) tWC 10 ms max */
        e.wc_write_unstated = true;    /* p.3 (3-7): no word on a write during tWC */
        e.no_status = true;            /* p.3 (3-7): I/O high impedance during the write */
        e.t_dv_ns = 1000;              /* p.5 (3-9) tDV 1 us max */
        e.cite_wp = "Memory_Datasheets/44/XL2804A.pdf p.5 (3-9) tDV";
        e.t_puw_us = 20000;            /* p.5 (3-9) tINIT 20 ms max */
        e.cite_pu = "Memory_Datasheets/44/XL2804A.pdf p.5 (3-9) tINIT, power-up initialization 20 ms max";
        e.truth = xl2804a_modes();
        e.pinout = PINOUT_XL2804A();
        return e;
    }();
    return s;
}

/* The AT28C17 and AT28C64 (Atmel, Memory_Datasheets/33): byte write, the
 * open-drain RDY/BUSY output on pin 1 (bus line 15 of a 28-pin part), tWP
 * 100-1000 ns. The cycle starts at the end of the pulse (tDB, p.6). */
inline Eeprom28Spec at28c_rdy(const char* part, const char* cite, uint32_t size, const char* id, const char* hv,
                              const char* wp, const char* rdy) {
    Eeprom28Spec e = byte28(part, cite, cite, size, 1000, id, hv);
    e.t_wp_max_ns = 1000;
    e.cite_wp = wp;
    e.has_rdy_busy = true;
    e.rdy_busy_line = 15;
    e.cite_rdy = rdy;
    return e;
}

/* Memory_Datasheets/33/AT28C17.pdf: Atmel 0541B-10/98. 2 KB on 28 pins. */
inline const Eeprom28Spec& at28c17() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = at28c_rdy("AT28C17", "Memory_Datasheets/33/AT28C17.pdf p.3", 0x800,
                      "Memory_Datasheets/33/AT28C17.pdf p.3 Device Identification", "Memory_Datasheets/33/AT28C17.pdf p.3, p.7",
                      "Memory_Datasheets/33/AT28C17.pdf p.6",
                      "Memory_Datasheets/33/AT28C17.pdf p.3 RDY/BUSY");
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/33/AT28C17.pdf p.3 VCC power on delay, 5 ms (typical)";
        e.truth = atmel_modes("Memory_Datasheets/33/AT28C17.pdf p.4 Operating Modes", true);
        e.pinout = PINOUT_AT28C17();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/33/AT28C64.pdf: Atmel 0001G (pin 1 is NC on the AT28C64X). */
inline const Eeprom28Spec& at28c64() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = at28c_rdy("AT28C64", "Memory_Datasheets/33/AT28C64.pdf p.3", 0x2000,
                      "Memory_Datasheets/33/AT28C64.pdf p.3 Device Identification", "Memory_Datasheets/33/AT28C64.pdf p.3, p.7",
                      "Memory_Datasheets/33/AT28C64.pdf p.6",
                      "Memory_Datasheets/33/AT28C64.pdf p.3 RDY/BUSY");
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/33/AT28C64.pdf p.3 VCC power on delay, 5 ms (typical)";
        e.truth = atmel_modes("Memory_Datasheets/33/AT28C64.pdf p.4 Operating Modes", true);
        e.pinout = PINOUT_AT28C64();
        return e;
    }();
    return s;
}

/* The AT28C256F (Fast Write option): the AT28C256 with a 3 ms write cycle
 * (AT28C256.pdf p.14 Table 6-4; the F option, p.21 and p.29). */
inline const Eeprom28Spec& at28c256f() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = at28c256();
        e.part = "AT28C256F";
        e.cite = "AT28C256.pdf p.14 Table 6-4 (AT28C256F: tWC 3 ms), p.21, p.29";
        e.t_wc_us = 3000;
        return e;
    }();
    return s;
}

/* The AT28C16E, AT28C17E and AT28C64E (High Endurance option): the base part
 * with a 200 us write cycle (the E option of each datasheet, p.6 or p.9). */
inline const Eeprom28Spec& at28c16e() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = at28c16();
        e.part = "AT28C16E";
        e.cite = "Memory_Datasheets/32/AT28C16.pdf p.6, p.9 Options (E: tWC 200 us)";
        e.t_wc_us = 200;
        return e;
    }();
    return s;
}

inline const Eeprom28Spec& at28c17e() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = at28c17();
        e.part = "AT28C17E";
        e.cite = "Memory_Datasheets/33/AT28C17.pdf p.6, p.9 Options (E: tWC 200 us)";
        e.t_wc_us = 200;
        return e;
    }();
    return s;
}

inline const Eeprom28Spec& at28c64e() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = at28c64();
        e.part = "AT28C64E";
        e.cite = "Memory_Datasheets/33/AT28C64.pdf p.6, p.10 Options (E: tWC 200 us)";
        e.t_wc_us = 200;
        return e;
    }();
    return s;
}

/* The 28C16AF (Microchip, F option): the 28C16A with a 200 us write cycle
 * (28C16A.pdf p.4, p.7 Product Identification System). */
inline const Eeprom28Spec& mc28c16af() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = mc28c16a();
        e.part = "28C16AF";
        e.cite = "Memory_Datasheets/32/28C16A.pdf p.4, p.7 (F option: tWC 200 us)";
        e.t_wc_us = 200;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/28C64A.pdf: Microchip DS11109K. The write cycle starts
 * at the later fall of /CE or /WE (p.4 note 1). RDY/BUSY is an open-drain
 * output on pin 1 (p.1, p.6 2.4). Table 1-5 prints VIH for /OE in the Chip
 * Clear row, but p.6 2.7 and p.5 Figure 1-4 put /OE at 12 V, and /OE at VIH
 * gives the levels of the Byte Write row: the Chip Clear row takes VH. */
inline const Eeprom28Spec& mc28c64a() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = byte28("28C64A", "Memory_Datasheets/48/28C64A.pdf p.4, p.6 2.4",
                                "Memory_Datasheets/48/28C64A.pdf p.6 2.5", 0x2000, 1000,
                                "Memory_Datasheets/48/28C64A.pdf p.6 2.6",
                                "Memory_Datasheets/48/28C64A.pdf p.5 Figure 1-4, p.6 2.7");
        e.wc_from_fall = true;
        e.t_dv_ns = 1000;              /* p.4 note 2 */
        e.cite_wp = "Memory_Datasheets/48/28C64A.pdf p.4 note 2";
        e.has_rdy_busy = true;
        e.rdy_busy_line = 15;
        e.cite_rdy = "Memory_Datasheets/48/28C64A.pdf p.4 Figure 1-2, p.6 2.4";
        e.truth = mc28c_modes("Memory_Datasheets/48/28C64A.pdf p.6 2.0 Operation Mode table, p.5 Table 1-5 Supplementary Control");
        e.pinout = PINOUT_MC28C64A();
        return e;
    }();
    return s;
}

/* The 28C64AF (Microchip, F option): the 28C64A with a 200 us write cycle
 * (28C64A.pdf p.4 Table 1-4, p.7 Product Identification System). */
inline const Eeprom28Spec& mc28c64af() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = mc28c64a();
        e.part = "28C64AF";
        e.cite = "Memory_Datasheets/48/28C64A.pdf p.4, p.7 (F option: tWC 200 us)";
        e.t_wc_us = 200;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/28C17A.pdf: Microchip DS11127J. The 2 KB part of the
 * 28C64A family: tWC 1 ms from the later fall of /CE or /WE (p.4 Table 1-4
 * note 1), tDV 1000 ns (p.4 note 2), RDY/BUSY an open-drain output on pin 1
 * (p.1, p.6 2.4), 32 extra bytes at 7E0H-7FFH with A9 at 12 V (p.6 2.6), chip
 * clear with /OE at 12 V, tS = tH = 1 us, tW 10 ms (p.5 Figure 1-4, p.6 2.7). */
inline const Eeprom28Spec& mc28c17a() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = byte28("28C17A", "Memory_Datasheets/48/28C17A.pdf p.4, p.6 2.4",
                                "Memory_Datasheets/48/28C17A.pdf p.6 2.5", 0x800, 1000,
                                "Memory_Datasheets/48/28C17A.pdf p.6 2.6",
                                "Memory_Datasheets/48/28C17A.pdf p.5 Figure 1-4, p.6 2.7");
        e.wc_from_fall = true;
        e.t_dv_ns = 1000;
        e.cite_wp = "Memory_Datasheets/48/28C17A.pdf p.4 note 2";
        e.has_rdy_busy = true;
        e.rdy_busy_line = 15;
        e.cite_rdy = "Memory_Datasheets/48/28C17A.pdf p.4 Figure 1-2, p.6 2.4";
        e.truth = mc28c_modes("Memory_Datasheets/48/28C17A.pdf p.6 2.0 Operation Mode table, p.5 Table 1-5 Supplementary Control");
        e.pinout = PINOUT_AT28C17();
        return e;
    }();
    return s;
}

/* The 28C17AF (Microchip, F option): the 28C17A with a 200 us write cycle
 * (28C17A.pdf p.4 Table 1-4, p.7 Product Identification System). */
inline const Eeprom28Spec& mc28c17af() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = mc28c17a();
        e.part = "28C17AF";
        e.cite = "Memory_Datasheets/48/28C17A.pdf p.4, p.7 (F option: tWC 200 us)";
        e.t_wc_us = 200;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/AT28HC64B.pdf: Microchip DS20006473B. A write that SDP
 * refuses starts the write timers and stores nothing (p.10). */
inline const Eeprom28Spec& at28hc64b() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "AT28HC64B";
        e.cite = "Memory_Datasheets/48/AT28HC64B.pdf p.9 Page Write";
        e.cite_poll = "Memory_Datasheets/48/AT28HC64B.pdf p.9 DATA Polling, Toggle Bit";
        e.cite_sdp = "Memory_Datasheets/48/AT28HC64B.pdf p.10, p.16-17";
        e.size = 0x2000;
        e.page_size = 64;              /* p.9: A6-A12 */
        e.t_wc_us = 10000;             /* p.14 tWC */
        e.t_blc_us = 150;              /* p.9 */
        e.has_toggle_bit = true;       /* p.9 */
        e.has_sdp = true;              /* p.10: 1555H/0AAAH */
        e.id_base = 0x1FC0;            /* p.10 Device Identification */
        e.cite_id = "Memory_Datasheets/48/AT28HC64B.pdf p.10 Device Identification";
        e.hv_erase_ts_us = 5;          /* p.15 6.19 */
        e.hv_erase_th_us = 5;
        e.hv_erase_tw_us = 10000;
        e.cite_hv_erase = "Memory_Datasheets/48/AT28HC64B.pdf p.15 6.19 Chip Erase Waveforms";
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/48/AT28HC64B.pdf p.10 Hardware Data Protection, 5 ms power-on delay";
        e.truth = atmel_modes("Memory_Datasheets/48/AT28HC64B.pdf p.11 Table 6-2 Operating Modes", true);
        e.pinout = PINOUT_AT28HC64B();
        return e;
    }();
    return s;
}

/* The AT28HC64BF: the AT28HC64B with a 2 ms write cycle (AT28HC64B.pdf p.14
 * tWC, p.30 Ordering Information). */
inline const Eeprom28Spec& at28hc64bf() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = at28hc64b();
        e.part = "AT28HC64BF";
        e.cite = "Memory_Datasheets/48/AT28HC64B.pdf p.9, p.14 (AT28HC64BF: tWC 2 ms)";
        e.t_wc_us = 2000;
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/X28HC64.pdf: Renesas FN8109 Rev 4.00. Page 3 prints a
 * page load of 2 to 64 bytes, and p.6 prints 1 to 64 bytes after the SDP
 * code: the model takes 1 to 64. The tBLC minimum (0.15 us, p.12) is less
 * than the 1 us unit of the model. The datasheet does not say that a write
 * which SDP refuses gives no busy time, so the model gives the write cycle. */
inline const Eeprom28Spec& x28hc64() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "X28HC64";
        e.cite = "Memory_Datasheets/48/X28HC64.pdf p.3 Page Write Operation";
        e.cite_poll = "Memory_Datasheets/48/X28HC64.pdf p.3, p.5";
        e.cite_sdp = "Memory_Datasheets/48/X28HC64.pdf p.6-7";
        e.size = 0x2000;
        e.page_size = 64;              /* p.3: A6-A12 */
        e.t_wc_us = 5000;              /* p.12 tWC max, note 15 */
        e.t_blc_us = 100;              /* p.3, p.12 */
        e.blc_from_fall = true;        /* p.3: "within 100us of the falling edge of the preceding WE" */
        e.has_toggle_bit = true;       /* p.5 */
        e.has_sdp = true;              /* p.6-7: 1555/0AAA */
        e.t_dv_ns = 1000;              /* p.12 tDV */
        e.cite_wp = "Memory_Datasheets/48/X28HC64.pdf p.12";
        e.t_dw_us = 10;                /* p.12 tDW */
        e.cite_ac = "Memory_Datasheets/48/X28HC64.pdf p.12";
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/48/X28HC64.pdf p.10 tPUR, tPUW";
        e.truth = xicor_modes("Memory_Datasheets/48/X28HC64.pdf p.10 Table 2 Mode Selection");
        e.pinout = PINOUT_X28HC64();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/X28C64.pdf: the 1990 Xicor Data Book, 8 KB. */
inline const Eeprom28Spec& x28c64() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "X28C64";
        e.cite = "Memory_Datasheets/48/X28C64.pdf p.4 tBLC, p.7 Page Write Operation";
        e.cite_poll = "Memory_Datasheets/48/X28C64.pdf p.7";
        e.cite_sdp = "Memory_Datasheets/48/X28C64.pdf p.10-12";
        e.size = 0x2000;
        e.page_size = 64;              /* p.7: A6-A12 */
        e.t_wc_us = 10000;             /* p.4 tWC max */
        e.t_blc_us = 100;              /* p.4, p.7 */
        e.t_blc_min_us = 1;            /* p.4 */
        e.blc_from_fall = true;        /* p.7: "within 100 us of the falling edge of the preceding WE" */
        e.has_toggle_bit = true;       /* p.7 */
        e.has_sdp = true;              /* p.10-12: 1555/0AAA */
        e.protected_write_no_cycle = true; /* p.7: "DATA Polling will not operate" */
        e.t_dv_ns = 1000;              /* p.4 tDV */
        e.cite_wp = "Memory_Datasheets/48/X28C64.pdf p.4";
        e.t_wph2_us = 1;               /* p.4, p.11 Figure tWPH2 */
        e.t_dw_us = 10;                /* p.4 tDW */
        e.cite_ac = "Memory_Datasheets/48/X28C64.pdf p.4";
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/48/X28C64.pdf p.2 tPUR, tPUW";
        e.truth = xicor_modes("Memory_Datasheets/48/X28C64.pdf p.3 Mode Selection");
        e.pinout = PINOUT_X28C64();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/X28256.pdf: the 1990 Xicor Data Book, 32 KB. */
inline const Eeprom28Spec& x28256() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "X28256";
        e.cite = "Memory_Datasheets/48/X28256.pdf p.4 tBLC, p.7 Page Write Operation";
        e.cite_poll = "Memory_Datasheets/48/X28256.pdf p.7";
        e.cite_sdp = "Memory_Datasheets/48/X28256.pdf p.10-12";
        e.size = 0x8000;
        e.page_size = 64;              /* p.7: A6-A14 */
        e.t_wc_us = 10000;             /* p.4 tWC max */
        e.t_blc_us = 100;              /* p.4, p.7 */
        e.t_blc_min_us = 2;            /* p.4 */
        e.blc_from_fall = true;        /* p.7: "within 100 us of the falling edge of the preceding WE" */
        e.has_toggle_bit = true;       /* p.7 */
        e.has_sdp = true;              /* p.10-12: 5555/2AAA */
        e.protected_write_no_cycle = true; /* p.7: "DATA Polling will not operate" */
        e.t_dv_ns = 300;               /* p.4 tDV max */
        e.cite_wp = "Memory_Datasheets/48/X28256.pdf p.4";
        e.t_dw_us = 10;                /* p.4 tDW */
        e.cite_ac = "Memory_Datasheets/48/X28256.pdf p.4";
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/48/X28256.pdf p.2 tPUR, tPUW";
        e.truth = xicor_modes("Memory_Datasheets/48/X28256.pdf p.2 Mode Selection");
        e.pinout = PINOUT_X28256();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/X28C010.pdf: Renesas FN8105 Rev 1.00, 128 KB. */
inline const Eeprom28Spec& x28c010() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "X28C010";
        e.cite = "Memory_Datasheets/48/X28C010.pdf p.4 Page Write Operation";
        e.cite_poll = "Memory_Datasheets/48/X28C010.pdf p.4";
        e.cite_sdp = "Memory_Datasheets/48/X28C010.pdf p.6-8";
        e.size = 0x20000;
        e.page_size = 256;             /* p.1, p.4: A8-A16 */
        e.t_wc_us = 10000;             /* p.12 tWC max */
        e.t_blc_us = 100;              /* p.4, p.12 */
        e.blc_from_fall = true;        /* p.4: "within 100us of the falling edge of the preceding WE" */
        e.has_toggle_bit = true;       /* p.4 */
        e.has_sdp = true;              /* p.6-8: 5555/2AAA */
        e.sdp_address_mask = 0x7FFF;   /* p.7: "The state of A15 and A16 ... is don't care" */
        e.protected_write_no_cycle = true; /* p.4: "DATA Polling will not operate" */
        e.t_dv_ns = 1000;              /* p.12 tDV */
        e.cite_wp = "Memory_Datasheets/48/X28C010.pdf p.12";
        e.t_dw_us = 10;                /* p.12 tDW */
        e.cite_ac = "Memory_Datasheets/48/X28C010.pdf p.12";
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/48/X28C010.pdf p.10 tPUR, tPUW";
        e.truth = xicor_modes("Memory_Datasheets/48/X28C010.pdf p.11 Mode Selection");
        e.pinout = PINOUT_X28C010();
        return e;
    }();
    return s;
}

/* The NEC mode table (CE, OE, WE, I/O): UPD28C04.pdf p.2 prints the five
 * Xicor rows and a Chip Erase row with /OE at VIHH (15 V, p.2, p.8). */
inline TruthTable upd28c04_modes() {
    TruthTable t = xicor_modes("Memory_Datasheets/44/UPD28C04.pdf p.2 Truth Table");
    t.rows.push_back(row28("Chip Erase", T::L, T::VPE, T::L, T::X, Mode::ERASE));
    return t;
}

/* The UPD28C04 (NEC, Memory_Datasheets/44): 512 x 8, byte write only. The
 * write cycle is 10 ms, counted from the /WE fall (p.4 tWC, p.6). Data
 * polling on I/O7 (p.9). No ID, no SDP and no software chip erase (p.9).
 * Chip erase is the hardware cycle with /OE at VIHH (p.8). */
inline const Eeprom28Spec& upd28c04() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "UPD28C04";
        e.cite = "Memory_Datasheets/44/UPD28C04.pdf p.4 Write AC, p.6 /WE-controlled write";
        e.cite_poll = "Memory_Datasheets/44/UPD28C04.pdf p.9 DATA polling";
        e.size = 0x200;
        e.page_size = 1;
        e.byte_write = true;
        e.wc_from_fall = true;         /* p.6: tWC is measured from the /WE fall */
        e.t_wc_us = 10000;             /* p.4 tWC 10 ms */
        e.wc_write_unstated = true;    /* p.9: the datasheet is silent on writes during tWC */
        e.t_dv_ns = 300;               /* p.4 tDV 300 ns max */
        e.cite_wp = "Memory_Datasheets/44/UPD28C04.pdf p.4 tWP";
        e.hv_erase_ts_us = 1;          /* p.4 tEOES 500 ns: the model counts whole us */
        e.hv_erase_th_us = 8;          /* p.4 tEOEH = tECH + 3 us = 8 us */
        e.hv_erase_tw_us = 10000;      /* p.4 tEWP 10 ms */
        e.cite_hv_erase = "Memory_Datasheets/44/UPD28C04.pdf p.4 Chip erase timing, p.8";
        e.truth = upd28c04_modes();
        e.pinout = PINOUT_MC28C04A();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/44/X2804A.pdf: Xicor, 512 x 8. The write cycle is 10 ms
 * (p.1, p.4). The I/O pins are High Z during the internal cycle (p.6). The
 * datasheet has no chip erase row (p.2 Mode Selection). */
inline const Eeprom28Spec& x2804a() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "X2804A";
        e.cite = "Memory_Datasheets/44/X2804A.pdf p.4 Write Cycle Limits, p.6 Device Operation";
        e.size = 0x200;
        e.page_size = 1;
        e.byte_write = true;
        e.wc_from_fall = true;         /* p.4 WE-controlled write waveform */
        e.t_wc_us = 10000;             /* p.1, p.4 tWC max 10 ms */
        e.wc_write_unstated = true;    /* p.6: the datasheet is silent on writes during tWC */
        e.no_status = true;            /* p.6: I/O High Z during the internal cycle */
        e.t_dv_ns = 1000;              /* p.4 tDV max 1 us */
        e.cite_wp = "Memory_Datasheets/44/X2804A.pdf p.6 Write Protection";
        e.truth = xicor_modes("Memory_Datasheets/44/X2804A.pdf p.2 Mode Selection");
        e.pinout = PINOUT_MC28C04A();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/44/CAT28C512.pdf: Catalyst Doc. No. 1007, 64 K x 8. A
 * page write takes 1-128 bytes, with the page address on A7-A15 (p.1, p.7).
 * The write cycle is 5 ms (p.5). Toggle bit and DATA polling (p.8). SDP
 * ships disabled (p.9-10). tINIT is 5-10 ms after VCC reaches 3.5 V (p.9). */
inline const Eeprom28Spec& cat28c512() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "CAT28C512";
        e.cite = "Memory_Datasheets/44/CAT28C512.pdf p.1 Features, p.7 Page Write";
        e.cite_poll = "Memory_Datasheets/44/CAT28C512.pdf p.8";
        e.cite_sdp = "Memory_Datasheets/44/CAT28C512.pdf p.9-10";
        e.size = 0x10000;
        e.page_size = 128;             /* p.1, p.7: 1-128 bytes, A7-A15 */
        e.t_wc_us = 5000;              /* p.5 tWC 5 ms */
        e.t_blc_us = 100;              /* p.5 tBLC 0.1-100 us; restarts at each WE rise (note 4) */
        e.page_from_last_byte = true;  /* p.7: the page is latched on the last falling edge of WE */
        e.has_toggle_bit = true;       /* p.8 */
        e.has_sdp = true;              /* p.9-10 */
        e.t_puw_us = 10000;            /* p.9 tINIT 5-10 ms */
        e.cite_pu = "Memory_Datasheets/44/CAT28C512.pdf p.9 tINIT 5-10 ms";
        e.truth = catalyst_modes("Memory_Datasheets/44/CAT28C512.pdf p.4 Mode Selection");
        e.pinout = PINOUT_CAT28C512();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/44/WE256K8.pdf: White Microelectronics
 * WE512K8/WE256K8/WE128K8-XCX, one datasheet for the three modules. Each
 * module holds 32K x 8 EEPROM dies (WE512K8: 128K blocks), and each block
 * has its own software data protection (p.11). The command bytes use the
 * address A14-A0, and the block address lines select the block (p.10-11
 * note 1). The page write timer starts at each fall of /WE (p.6). */
inline TruthTable we_modes() {
    return TruthTable{"Memory_Datasheets/44/WE256K8.pdf p.4 Truth Table",
                      {
                          row28("Standby", T::H, T::X, T::X, T::X, Mode::STANDBY),
                          row28("Read", T::L, T::L, T::H, T::X, Mode::READ),
                          row28("Write", T::L, T::H, T::L, T::X, Mode::WRITE),
                          /* High Z/Data Out */
                          row28("Out Disable", T::X, T::H, T::X, T::X, Mode::OUTPUT_DISABLE),
                          row28("Write Inhibit", T::X, T::X, T::H, T::X, Mode::WRITE_INHIBIT),
                          row28("Write Inhibit", T::X, T::L, T::X, T::X, Mode::WRITE_INHIBIT),
                      }};
}

inline Eeprom28Spec we_module(const char* part, uint32_t size, uint16_t page_size, uint32_t block_size,
                              const Pinout& pinout) {
    Eeprom28Spec e{};
    e.part = part;
    e.cite = "Memory_Datasheets/44/WE256K8.pdf p.9 Page Write Operation";
    e.cite_poll = "Memory_Datasheets/44/WE256K8.pdf p.8 Data Polling";
    e.cite_sdp = "Memory_Datasheets/44/WE256K8.pdf p.10-11";
    e.size = size;
    e.page_size = page_size;    /* p.9 Page Address */
    e.t_wc_us = 10000;          /* p.6, p.9 tWC 10 ms max */
    e.t_blc_us = 150;           /* p.9 tBLC 150 us max */
    e.blc_from_fall = true;     /* p.6: each /WE fall restarts the 150 us timer */
    e.has_sdp = true;           /* p.10-11 */
    e.sdp_block_size = block_size;
    e.sdp_address_mask = 0x7FFF; /* p.10-11 note 1: address A14-A0 */
    e.cite_sdp_blocks = "Memory_Datasheets/44/WE256K8.pdf p.11: each block has its own write protection";
    e.t_puw_us = 5000;
    e.cite_pu = "Memory_Datasheets/44/WE256K8.pdf p.11 VCC power-on delay, 5 ms (typical)";
    e.truth = we_modes();
    e.pinout = pinout;
    return e;
}

/* p.9: 64-byte page on A6-A14, blocks on A15-A16 (four 32K blocks). */
inline const Eeprom28Spec& we128k8() {
    static Eeprom28Spec s = we_module("WE128K8", 0x20000, 64, 0x8000, PINOUT_WE128K8());
    return s;
}

/* p.9: 64-byte page on A6-A14, blocks on A15-A17 (eight 32K blocks). */
inline const Eeprom28Spec& we256k8() {
    static Eeprom28Spec s = we_module("WE256K8", 0x40000, 64, 0x8000, PINOUT_WE256K8());
    return s;
}

/* p.9: 128-byte page on A7-A16, blocks on A17-A18 (four 128K blocks). */
inline const Eeprom28Spec& we512k8() {
    static Eeprom28Spec s = we_module("WE512K8", 0x80000, 128, 0x20000, PINOUT_WE512K8());
    return s;
}

/* ------------------------------------------- 1990 Atmel Data Book parts */

/* A 32-byte page part of the 1990 Atmel Data Book: each byte of a load comes
 * within 150 us of the first byte; the 32 identification bytes at the top;
 * the chip clear with /OE at VH (tS = tH = 1 us, tW 10 ms). */
inline Eeprom28Spec atmel_page32(const char* part, const char* cite, const char* poll, const char* id,
                                 const char* hv, const char* wp, const char* pu, const char* modes,
                                 const Pinout& pinout) {
    Eeprom28Spec e{};
    e.part = part;
    e.cite = cite;
    e.cite_poll = poll;
    e.size = 0x2000;
    e.page_size = 32;              /* p.2: A5-A12 */
    e.t_wc_us = 2000;              /* p.6 tWC 2.0 ms max */
    e.t_blc_us = 150;              /* p.2; p.6 tPLW 150 us max from the first byte */
    e.blc_from_first = true;
    e.id_base = 0x1FE0;            /* p.2 Device Identification */
    e.id_bytes = 32;
    e.cite_id = id;
    e.hv_erase_ts_us = 1;          /* p.6 Chip Erase Waveforms */
    e.hv_erase_th_us = 1;
    e.hv_erase_tw_us = 10000;
    e.cite_hv_erase = hv;
    e.t_wp_max_ns = 1000;          /* p.5 tWP 100-1000 ns */
    e.t_dv_ns = 1000;              /* p.5 tDV 1 us */
    e.cite_wp = wp;
    e.t_puw_us = 5000;
    e.cite_pu = pu;
    e.truth = atmel_modes(modes, true);
    e.pinout = pinout;
    return e;
}

/* Memory_Datasheets/48/AT28HC64.pdf: 1990 Atmel Data Book p.2-15 to p.2-26. */
inline const Eeprom28Spec& at28hc64() {
    static Eeprom28Spec s = atmel_page32(
        "AT28HC64", "Memory_Datasheets/48/AT28HC64.pdf p.2 Page Write, p.6",
        "Memory_Datasheets/48/AT28HC64.pdf p.2 DATA Polling",
        "Memory_Datasheets/48/AT28HC64.pdf p.2 Device Identification",
        "Memory_Datasheets/48/AT28HC64.pdf p.2 Chip Clear, p.6 Chip Erase Waveforms",
        "Memory_Datasheets/48/AT28HC64.pdf p.5",
        "Memory_Datasheets/48/AT28HC64.pdf p.2 VCC power on delay, 5 ms (typical)",
        "Memory_Datasheets/48/AT28HC64.pdf p.2 Operating Modes", PINOUT_AT28HC64());
    return s;
}

/* Memory_Datasheets/48/AT28PC64.pdf: 1990 Atmel Data Book p.2-83 to p.2-92. */
inline const Eeprom28Spec& at28pc64() {
    static Eeprom28Spec s = atmel_page32(
        "AT28PC64", "Memory_Datasheets/48/AT28PC64.pdf p.2 Page Write, p.6",
        "Memory_Datasheets/48/AT28PC64.pdf p.2 DATA Polling",
        "Memory_Datasheets/48/AT28PC64.pdf p.2 Device Identification",
        "Memory_Datasheets/48/AT28PC64.pdf p.2 Chip Clear, p.6 Chip Erase Waveforms",
        "Memory_Datasheets/48/AT28PC64.pdf p.5",
        "Memory_Datasheets/48/AT28PC64.pdf p.2 VCC power on delay, 5 ms (typical)",
        "Memory_Datasheets/48/AT28PC64.pdf p.2 Operating Modes", PINOUT_AT28PC64());
    return s;
}

/* Memory_Datasheets/48/AT28HC16.pdf: 1990 Atmel Data Book p.2-3 to p.2-14.
 * The AT28C16 byte write with 16 identification bytes at 7F0H-7FFH. */
inline const Eeprom28Spec& at28hc16() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = byte28("AT28HC16", "Memory_Datasheets/48/AT28HC16.pdf p.2 Byte Write, p.5",
                                "Memory_Datasheets/48/AT28HC16.pdf p.2 DATA Polling", 0x800, 1000,
                                "Memory_Datasheets/48/AT28HC16.pdf p.2 Device Identification",
                                "Memory_Datasheets/48/AT28HC16.pdf p.2 Chip Clear, p.6 Chip Erase Waveforms");
        e.id_base = 0x7F0;
        e.id_bytes = 16;
        e.wc_from_fall = true;         /* p.5: tWC from the fall of /WE or /CE */
        e.t_wp_max_ns = 1000;          /* p.5 tWP 100-1000 ns */
        e.cite_wp = "Memory_Datasheets/48/AT28HC16.pdf p.5";
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/48/AT28HC16.pdf p.2 VCC power on delay, 5 ms (typical)";
        e.truth = atmel_modes("Memory_Datasheets/48/AT28HC16.pdf p.2 Operating Modes", true);
        e.pinout = PINOUT_AT28HC16();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/AT28HC256L.pdf: 1990 Atmel Data Book p.2-27 to
 * p.2-40. The AT28C256 values; the datasheet has no software chip erase. */
inline const Eeprom28Spec& at28hc256l() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = at28c256();
        e.part = "AT28HC256L";
        e.cite = "Memory_Datasheets/48/AT28HC256L.pdf p.2 Page Write, p.6";
        e.cite_poll = "Memory_Datasheets/48/AT28HC256L.pdf p.2, p.8";
        e.cite_sdp = "Memory_Datasheets/48/AT28HC256L.pdf p.7";
        e.has_software_erase = false;
        e.t_ec_us = 0;
        e.cite_erase = nullptr;
        e.cite_id = "Memory_Datasheets/48/AT28HC256L.pdf p.2 Device Identification";
        e.cite_hv_erase = "Memory_Datasheets/48/AT28HC256L.pdf p.6 Chip Erase Waveforms";
        e.cite_pu = "Memory_Datasheets/48/AT28HC256L.pdf p.2 VCC power on delay, 5 ms (typical)";
        e.truth = atmel_modes("Memory_Datasheets/48/AT28HC256L.pdf p.3 Operating Modes", true);
        e.pinout = PINOUT_AT28HC256L();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/AT28MC010.pdf: 1990 Atmel Data Book p.2-105 to
 * p.2-114. Each quadrant (A15-A16) has its own software data protection
 * (p.7 note 6); the command bytes use A14-A0 (p.7 note 1). */
inline const Eeprom28Spec& at28mc010() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "AT28MC010";
        e.cite = "Memory_Datasheets/48/AT28MC010.pdf p.2 Page Write, p.6";
        e.cite_poll = "Memory_Datasheets/48/AT28MC010.pdf p.2, p.8";
        e.cite_sdp = "Memory_Datasheets/48/AT28MC010.pdf p.7";
        e.size = 0x20000;
        e.page_size = 64;              /* p.2: A6-A16 */
        e.t_wc_us = 10000;             /* p.6 tWC 10 ms max */
        e.t_blc_us = 150;              /* p.2, p.6 */
        e.has_toggle_bit = true;       /* p.2 */
        e.has_sdp = true;              /* p.7 */
        e.sdp_block_size = 0x8000;
        e.sdp_address_mask = 0x7FFF;
        e.cite_sdp_blocks = "Memory_Datasheets/48/AT28MC010.pdf p.7 note 6: the quadrants act independently";
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/48/AT28MC010.pdf p.2 VCC power on delay, 5 ms (typical)";
        e.truth = atmel_modes("Memory_Datasheets/48/AT28MC010.pdf p.3 Operating Modes", false);
        e.pinout = PINOUT_AT28MC010();
        return e;
    }();
    return s;
}

/* A Catalyst byte-write part: no identification bytes, no chip erase and no
 * SDP. */
inline Eeprom28Spec cat_byte(const char* part, const char* cite, const char* poll, uint32_t size,
                             uint64_t t_puw_us, const char* pu, const char* modes) {
    Eeprom28Spec e{};
    e.part = part;
    e.cite = cite;
    e.cite_poll = poll;
    e.size = size;
    e.page_size = 1;
    e.byte_write = true;
    e.t_wc_us = 10000;
    e.t_puw_us = t_puw_us;
    e.cite_pu = pu;
    e.truth = catalyst_modes(modes);
    return e;
}

/* Memory_Datasheets/48/CAT28C16A.pdf: Catalyst Doc. 1076 Rev. D. */
inline const Eeprom28Spec& cat28c16a() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = cat_byte("CAT28C16A", "Memory_Datasheets/48/CAT28C16A.pdf p.5 tWC, p.7 Byte Write",
                                  "Memory_Datasheets/48/CAT28C16A.pdf p.7 DATA Polling", 0x800, 100000,
                                  "Memory_Datasheets/48/CAT28C16A.pdf p.5 tINIT .05-100 ms, p.8",
                                  "Memory_Datasheets/48/CAT28C16A.pdf p.2 Mode Selection");
        e.pinout = PINOUT_AT28C16();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/CAT28C17A.pdf: Catalyst Doc. 1075 Rev. B. */
inline const Eeprom28Spec& cat28c17a() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = cat_byte("CAT28C17A", "Memory_Datasheets/48/CAT28C17A.pdf p.5 tWC, p.7 Byte Write",
                                  "Memory_Datasheets/48/CAT28C17A.pdf p.7 DATA Polling", 0x800, 20000,
                                  "Memory_Datasheets/48/CAT28C17A.pdf p.5 tINIT 5-20 ms, p.8",
                                  "Memory_Datasheets/48/CAT28C17A.pdf p.2 Mode Selection");
        e.has_rdy_busy = true;
        e.rdy_busy_line = 15;
        e.cite_rdy = "Memory_Datasheets/48/CAT28C17A.pdf p.2, p.6 RDY/BUSY";
        e.pinout = PINOUT_AT28C17();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/CAT28C64A.pdf and CAT28C65A.pdf: 1992 Catalyst Data
 * Book p.7-25 to p.7-40. */
inline Eeprom28Spec cat28c6x(const char* part, const char* cite, const char* poll, const char* pu,
                             const char* modes) {
    Eeprom28Spec e{};
    e.part = part;
    e.cite = cite;
    e.cite_poll = poll;
    e.size = 0x2000;
    e.page_size = 32;              /* p.7: A5-A12 */
    e.t_wc_us = 10000;             /* p.5 tWC 10 ms max */
    e.t_blc_us = 10;               /* p.5 tBLC min; p.7: each byte load within tBLC MIN of the WE rise */
    e.page_from_last_byte = true;  /* p.7: the page is latched on the last falling edge of WE */
    e.t_puw_us = 20000;
    e.cite_pu = pu;
    e.truth = catalyst_modes(modes);
    return e;
}

inline const Eeprom28Spec& cat28c64a() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = cat28c6x("CAT28C64A", "Memory_Datasheets/48/CAT28C64A.pdf p.5, p.7 Page Write",
                                  "Memory_Datasheets/48/CAT28C64A.pdf p.8 DATA Polling",
                                  "Memory_Datasheets/48/CAT28C64A.pdf p.5 tINIT 5-20 ms, p.8",
                                  "Memory_Datasheets/48/CAT28C64A.pdf p.2 Mode Selection");
        e.pinout = PINOUT_CAT28C64B();
        return e;
    }();
    return s;
}

inline const Eeprom28Spec& cat28c65() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = cat28c6x("CAT28C65", "Memory_Datasheets/48/CAT28C65A.pdf p.5, p.7 Page Write",
                                  "Memory_Datasheets/48/CAT28C65A.pdf p.8 DATA Polling",
                                  "Memory_Datasheets/48/CAT28C65A.pdf p.5 tINIT 5-20 ms, p.8",
                                  "Memory_Datasheets/48/CAT28C65A.pdf p.2 Mode Selection");
        e.has_rdy_busy = true;
        e.rdy_busy_line = 15;
        e.cite_rdy = "Memory_Datasheets/48/CAT28C65A.pdf p.2, p.8 Ready/BUSY";
        e.pinout = PINOUT_AT28C64();
        return e;
    }();
    return s;
}

/* The CAT28C512 page write on the CAT28C257 and the CAT28C010. The two
 * datasheets have the same page numbers. */
#define CAT_P128(pdf, tail) "Memory_Datasheets/48/" pdf " " tail
#define CAT_PAGE128(name, pdf, sz)                                                  \
    [] {                                                                            \
        Eeprom28Spec e{};                                                           \
        e.part = name;                                                              \
        e.cite = CAT_P128(pdf, "p.5 tWC, p.7 Page Write");                          \
        e.cite_poll = CAT_P128(pdf, "p.8 DATA Polling, Toggle Bit");                \
        e.cite_sdp = CAT_P128(pdf, "p.9-10");                                       \
        e.size = sz;                                                                \
        e.page_size = 128;            /* p.7: 1-128 bytes */                        \
        e.t_wc_us = 5000;             /* p.5 tWC 5 ms */                            \
        e.t_blc_us = 100;             /* p.5 tBLC 0.1-100 us, from each WE rise */  \
        e.page_from_last_byte = true; /* p.7: latched on the last fall of WE */     \
        e.has_toggle_bit = true;                                                    \
        e.has_sdp = true;                                                           \
        e.t_pur_us = 100;   /* p.4 tPUR */                                          \
        e.t_puw_us = 10000; /* p.4 tPUW 5-10 ms */                                  \
        e.cite_pu = CAT_P128(pdf, "p.4 tPUR 100 us, tPUW 10 ms");                   \
        e.truth = catalyst_modes(CAT_P128(pdf, "p.4 Mode Selection"));              \
        return e;                                                                   \
    }()

/* Memory_Datasheets/48/CAT28C257.pdf: Catalyst Doc. 1015 Rev. D. */
inline const Eeprom28Spec& cat28c257() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = CAT_PAGE128("CAT28C257", "CAT28C257.pdf", 0x8000);
        e.pinout = PINOUT_CAT28C256();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/CAT28C010.pdf: Catalyst Doc. 25093-00 7/99. */
inline const Eeprom28Spec& cat28c010() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = CAT_PAGE128("CAT28C010", "CAT28C010.pdf", 0x20000);
        e.pinout = PINOUT_AT28C010();
        return e;
    }();
    return s;
}

/* M28C64.pdf p.4 Table 3. Note 1: V = 12 V +- 5 %. */
inline TruthTable st_m28c64_modes(const char* cite, bool chip_erase) {
    TruthTable t{cite,
                 {
                     row28("Stand-by", T::H, T::X, T::X, T::X, Mode::STANDBY),
                     row28("Output Disable", T::X, T::H, T::X, T::X, Mode::OUTPUT_DISABLE),
                     row28("Write Disable", T::X, T::X, T::H, T::X, Mode::WRITE_INHIBIT),
                     row28("Read", T::L, T::L, T::H, T::X, Mode::READ),
                     row28("Write", T::L, T::H, T::L, T::X, Mode::WRITE),
                 }};
    if (chip_erase) {
        t.rows.push_back(row28("Chip Erase", T::L, T::VPE, T::L, T::X, Mode::ERASE));
    }
    return t;
}

/* Memory_Datasheets/48/M28C64.pdf: ST, March 1999. The 5 V range (Table 4A,
 * Table 10A). */
inline const Eeprom28Spec& m28c64() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "M28C64";
        e.cite = "Memory_Datasheets/48/M28C64.pdf p.5 Page Write, p.11 Table 10A";
        e.cite_poll = "Memory_Datasheets/48/M28C64.pdf p.6 Figure 6, p.7 Status Bits";
        e.cite_sdp = "Memory_Datasheets/48/M28C64.pdf p.5-6 Figures 4-5";
        e.size = 0x2000;
        e.page_size = 64;           /* p.5: A12-A6 the same for each byte */
        e.t_wc_us = 3000;           /* p.11 tQ5HQ5X */
        e.t_blc_us = 100;           /* p.11 tWLQ5H */
        e.blc_from_fall = true;     /* tWLQ5H: from the fall of /WE */
        e.page_leave_aborts = true; /* p.5: the Page Write operation is not executed */
        e.has_toggle_bit = true;    /* p.7 DQ6 */
        e.has_plts = true;          /* p.7 DQ5 */
        e.status_float_mask = 0x1F; /* p.6 Figure 6: DQ4-DQ0 Hi-Z */
        e.cite_status = "Memory_Datasheets/48/M28C64.pdf p.6 Figure 6, p.7";
        e.has_sdp = true;           /* 1555h/0AAAh */
        e.t_dv_ns = 1000;           /* p.11 tWLDV */
        e.cite_wp = "Memory_Datasheets/48/M28C64.pdf p.11 Table 10A";
        e.has_rdy_busy = true;
        e.rdy_busy_line = 15;
        e.cite_rdy = "Memory_Datasheets/48/M28C64.pdf p.2 Figure 2A, p.7 Ready/Busy";
        e.hv_erase_ts_us = 1;       /* tELWL */
        e.hv_erase_tw_us = 10000;   /* tWLWH2 */
        e.hv_erase_oe_low_us = 1;   /* tGLWH */
        e.cite_hv_erase = "Memory_Datasheets/48/M28C64.pdf p.6 Software Chip Erase, p.7 Figure 7, Table 5";
        e.t_pur_us = 1;
        e.t_puw_us = 10000;
        e.cite_pu = "Memory_Datasheets/48/M28C64.pdf p.4 Table 4A";
        e.truth = st_m28c64_modes("Memory_Datasheets/48/M28C64.pdf p.4 Table 3", true);
        e.pinout = PINOUT_AT28C64();
        return e;
    }();
    return s;
}

/* The M28C64-A (database name M28C64A): t_BLC 20 us, t_WC 1 ms, no chip
 * erase (M28C64.pdf p.6, p.11 Table 10A). */
inline const Eeprom28Spec& m28c64a() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = m28c64();
        e.part = "M28C64A";
        e.cite = "Memory_Datasheets/48/M28C64.pdf p.5 Page Write, p.11 Table 10A (M28C64-A)";
        e.t_wc_us = 1000;
        e.t_blc_us = 20;
        e.hv_erase_ts_us = 0;
        e.hv_erase_tw_us = 0;
        e.hv_erase_oe_low_us = 0;
        e.cite_hv_erase = nullptr;
        e.truth = st_m28c64_modes("Memory_Datasheets/48/M28C64.pdf p.4 Table 3, p.6 (no chip erase on the M28C64-A)",
                                  false);
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/M28256.pdf: ST, November 1997. The M28256 (5 V)
 * columns. */
inline const Eeprom28Spec& m28256() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "M28256";
        e.cite = "Memory_Datasheets/48/M28256.pdf p.5 Page Write, p.10 Table 12";
        e.cite_poll = "Memory_Datasheets/48/M28256.pdf p.5 Figure 4";
        e.cite_sdp = "Memory_Datasheets/48/M28256.pdf p.6 Figures 5-6";
        e.size = 0x8000;
        e.page_size = 64;           /* p.5: A14-A6 the same for each byte */
        e.t_wc_us = 5000;           /* p.10 tWHRH */
        e.t_blc_us = 150;           /* p.10 tWHWH max, /WE rise to /WE rise */
        e.page_leave_aborts = true; /* p.5: the Page Write operation is not executed */
        e.has_toggle_bit = true;
        e.has_plts = true;
        e.cite_status = "Memory_Datasheets/48/M28256.pdf p.5 Figure 4";
        e.has_sdp = true;           /* 5555h/2AAAh */
        e.t_dv_ns = 1000;           /* p.10 tWLDV */
        e.cite_wp = "Memory_Datasheets/48/M28256.pdf p.10 Table 12";
        e.t_pur_us = 1;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/48/M28256.pdf p.8 Table 7";
        /* p.4 Table 3 prints the six rows of the Atmel table. */
        e.truth = atmel_modes("Memory_Datasheets/48/M28256.pdf p.4 Table 3", false);
        e.pinout = PINOUT_AT28C256();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/M28010.pdf: ST, January 1999 (preliminary). The
 * M28010 (5 V) columns. */
inline const Eeprom28Spec& m28010() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "M28010";
        e.cite = "Memory_Datasheets/48/M28010.pdf p.5 Page Write, p.12 Table 9A";
        e.cite_poll = "Memory_Datasheets/48/M28010.pdf p.7-8 Figure 7";
        e.cite_sdp = "Memory_Datasheets/48/M28010.pdf p.5-6 Figures 4-5";
        e.size = 0x20000;
        e.page_size = 128;          /* p.5: A16-A7 the same for each byte */
        e.t_wc_us = 10000;          /* p.12 tQ5HQ5X: byte 5 ms, page 10 ms */
        e.t_blc_us = 150;           /* p.12 tWLQ5H */
        e.blc_from_fall = true;
        e.page_leave_aborts = true; /* p.5, p.8 DQ1 */
        e.has_toggle_bit = true;
        e.has_plts = true;
        e.has_pwa_sdp_bits = true;
        e.has_sdp_status_read = true; /* p.7 Figure 8 */
        e.cite_status = "Memory_Datasheets/48/M28010.pdf p.7 Figures 7-8, p.8";
        e.has_sdp = true;
        e.has_software_erase = true;
        e.t_ec_us = 10000;          /* p.7 Figure 6: tQ5HQ5X */
        e.cite_erase = "Memory_Datasheets/48/M28010.pdf p.6-7 Figure 6";
        e.t_pur_us = 5000;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/48/M28010.pdf p.4 Table 4A";
        /* p.4 Table 3 prints the six rows of the Atmel table. */
        e.truth = atmel_modes("Memory_Datasheets/48/M28010.pdf p.4 Table 3", false);
        e.pinout = PINOUT_AT28C010();
        return e;
    }();
    return s;
}

/* The Samsung "Mode Selection" table: KM28C64.pdf p.3, KM28C64A.pdf p.3. The
 * Data Polling and Toggle Bit rows are reads during the write cycle; the
 * status tests check them. */
inline TruthTable samsung_modes(const char* cite) {
    return TruthTable{cite,
                      {
                          row28("Read", T::L, T::L, T::H, T::X, Mode::READ),
                          row28("Write", T::L, T::H, T::L, T::X, Mode::WRITE),
                          row28("Standby and Write Inhibit", T::H, T::X, T::X, T::X, Mode::STANDBY),
                          row28("Write Inhibit", T::X, T::L, T::X, T::X, Mode::WRITE_INHIBIT),
                          row28("Write Inhibit", T::X, T::X, T::H, T::X, Mode::WRITE_INHIBIT),
                      }};
}

/* Memory_Datasheets/48/KM28C64.pdf: 1988 Samsung MOS Memory Data Book
 * p.209-216. No software data protection and no toggle bit. */
inline const Eeprom28Spec& km28c64() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "KM28C64";
        e.cite = "Memory_Datasheets/48/KM28C64.pdf p.4 Write Cycle, p.7 Page Write Mode";
        e.cite_poll = "Memory_Datasheets/48/KM28C64.pdf p.7 Data Polling";
        e.size = 0x2000;
        e.page_size = 32;              /* p.7: X address A5-A12 */
        e.t_wc_us = 5000;              /* p.4 tWC 5 ms max */
        e.t_blc_us = 30;               /* p.4 tBLC 0.2-30 us, restarts at each WE rise */
        e.page_from_last_byte = true;  /* p.7: the X address latched on the last WE */
        e.status_float_mask = 0x7F;    /* p.7: I/O1-I/O7 high impedance during the write */
        e.cite_status = "Memory_Datasheets/48/KM28C64.pdf p.7 Data Polling, p.6 Note 1";
        e.t_puw_us = 5000;             /* p.7: writes inhibited 5 ms max after VCC reaches VWI */
        e.cite_pu = "Memory_Datasheets/48/KM28C64.pdf p.7 Data Protection";
        e.truth = samsung_modes("Memory_Datasheets/48/KM28C64.pdf p.3 Mode Selection");
        e.pinout = PINOUT_CAT28C64B();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/KM28C64A.pdf: 1993 Samsung MOS Memory (EEPROM, Mask
 * ROM) Data Book p.141-152. KM28C64A and KM28C65A on one sheet; the KM28C65A
 * has RDY/BUSY on pin 1. */
inline Eeprom28Spec km28c6xa(const char* part) {
    Eeprom28Spec e{};
    e.part = part;
    e.cite = "Memory_Datasheets/48/KM28C64A.pdf p.4 Write Cycle, p.8 Page Write Mode";
    e.cite_poll = "Memory_Datasheets/48/KM28C64A.pdf p.9 Data Polling, Toggle Bit";
    e.cite_sdp = "Memory_Datasheets/48/KM28C64A.pdf p.8, p.10-11";
    e.size = 0x2000;
    e.page_size = 64;              /* p.8: X address A6-A12 */
    e.t_wc_us = 5000;              /* p.4 tWC 5 ms max */
    e.t_blc_us = 150;              /* p.4 tBLC 0.2-150 us, restarts at each WE rise */
    e.page_from_last_byte = true;  /* p.8: the X address latched on the last WE */
    e.has_toggle_bit = true;       /* p.9 I/O6 */
    e.has_sdp = true;              /* p.10: 1555H/0AAAH */
    e.t_puw_us = 5000;             /* p.8: writes inhibited 5 ms typ after VCC reaches VWI */
    e.cite_pu = "Memory_Datasheets/48/KM28C64A.pdf p.8 Data Protection";
    e.truth = samsung_modes("Memory_Datasheets/48/KM28C64A.pdf p.3 Mode Selection");
    return e;
}

inline const Eeprom28Spec& km28c64a() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = km28c6xa("KM28C64A");
        e.pinout = PINOUT_CAT28C64B();
        return e;
    }();
    return s;
}

inline const Eeprom28Spec& km28c65a() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e = km28c6xa("KM28C65A");
        e.has_rdy_busy = true;
        e.rdy_busy_line = 15;
        e.cite_rdy = "Memory_Datasheets/48/KM28C64A.pdf p.1 Pin Configuration, p.9 Ready/Busy";
        e.pinout = PINOUT_AT28C64();
        return e;
    }();
    return s;
}

/* The NEC mode tables (CE, OE, WE, I/O): the five Xicor rows. The
 * UPD28C64 table (p.2) adds a Chip Erase row with /OE at VIHH (15 V). */
inline TruthTable upd28c64_modes() {
    TruthTable t = xicor_modes("Memory_Datasheets/48/UPD28C64.pdf p.2 Truth Table");
    t.rows.push_back(row28("Chip Erase", T::L, T::VPE, T::L, T::X, Mode::ERASE));
    return t;
}

/* Memory_Datasheets/48/UPD28C64.pdf: 1993 NEC Memory Products Data Book
 * Vol. 2, section 27c. */
inline const Eeprom28Spec& upd28c64() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "UPD28C64";
        e.cite = "Memory_Datasheets/48/UPD28C64.pdf p.4 Write Operation, p.5 Page Write Cycle, p.9";
        e.cite_poll = "Memory_Datasheets/48/UPD28C64.pdf p.5 DATA Polling";
        e.size = 0x2000;
        e.page_size = 32;              /* p.5: the page address A5-A12 */
        e.t_wc_us = 10000;             /* p.3 tWC 10 ms */
        e.t_blc_us = 100;              /* p.4 tBLC 3-100 us */
        e.t_blc_min_us = 3;
        e.blc_from_fall = true;        /* p.9: tBLC from /WE fall to /WE fall */
        e.t_dv_ns = 300;               /* p.4 tDV 300 ns max */
        e.cite_wp = "Memory_Datasheets/48/UPD28C64.pdf p.4 tDV";
        e.hv_erase_ts_us = 1;          /* p.4 tOES 500 ns: the model counts whole us */
        e.hv_erase_th_us = 8;          /* p.4 tCEH = tCH + 3 us = 8 us */
        e.hv_erase_tw_us = 10000;      /* p.4 tWP 10 ms */
        e.cite_hv_erase = "Memory_Datasheets/48/UPD28C64.pdf p.4 Chip Erase Operation, p.5, p.10";
        e.truth = upd28c64_modes();
        e.pinout = PINOUT_CAT28C64B();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/48/UPD28C256.pdf: 1993 NEC Memory Products Data Book
 * Vol. 2, section 27d. */
inline const Eeprom28Spec& upd28c256() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "UPD28C256";
        e.cite = "Memory_Datasheets/48/UPD28C256.pdf p.3 Write Operation, p.5 Page Write, p.13";
        e.cite_poll = "Memory_Datasheets/48/UPD28C256.pdf p.5-6 Figure 2";
        e.cite_sdp = "Memory_Datasheets/48/UPD28C256.pdf p.7-8 Tables 1 and 2";
        e.size = 0x8000;
        e.page_size = 64;              /* p.5: the page address A6-A14 */
        e.t_wc_us = 10000;             /* p.3 tWC 10 ms */
        e.t_blc_us = 100;              /* p.3 tBLC 3-100 us */
        e.t_blc_min_us = 3;
        e.blc_from_fall = true;        /* p.13: tBLC from /WE fall to /WE fall */
        e.t_wph_us = 2;                /* p.3 tWPH 2 us min */
        e.has_toggle_bit = true;       /* p.5 I/O6 */
        e.has_sdp = true;              /* p.7-8: 5555H/2AAAH */
        e.has_software_erase = true;   /* p.9 Table 3 */
        e.t_ewp_us = 10000;            /* p.4 tEWP 10 ms, p.9 Figure 5 */
        e.t_ec_us = 20;                /* p.4 tECH 20 us: the erase ends at the end of tECH */
        e.cite_erase = "Memory_Datasheets/48/UPD28C256.pdf p.4 Software Chip Erase Operation, p.9 Figure 5";
        e.truth = xicor_modes("Memory_Datasheets/48/UPD28C256.pdf p.2 Truth Table");
        e.pinout = PINOUT_AT28C256();
        return e;
    }();
    return s;
}

/* The Hitachi "Mode Selection" table: HN58C256A.pdf p.4. The Data Polling row
 * is a read during the write cycle; the status test checks it. The RES rows
 * are for the HN58C257A only. */
inline TruthTable hitachi_modes(const char* cite) {
    return TruthTable{cite,
                      {
                          row28("Read", T::L, T::L, T::H, T::X, Mode::READ),
                          row28("Standby", T::H, T::X, T::X, T::X, Mode::STANDBY),
                          row28("Write", T::L, T::H, T::L, T::X, Mode::WRITE),
                          row28("Deselect", T::L, T::H, T::H, T::X, Mode::OUTPUT_DISABLE),
                          row28("Write Inhibit", T::X, T::X, T::H, T::X, Mode::WRITE_INHIBIT),
                          row28("Write Inhibit", T::X, T::L, T::X, T::X, Mode::WRITE_INHIBIT),
                      }};
}

/* Memory_Datasheets/48/HN58C256A.pdf: 1996 Hitachi Nonvolatile Memory Data
 * Book p.57-77, the HN58C256A/HN58C257A preliminary sheet. The 28-pin
 * HN58C256AP has no RDY/BUSY and no RES pin. */
inline const Eeprom28Spec& hn58c256a() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "HN58C256AP";
        e.cite = "Memory_Datasheets/48/HN58C256A.pdf p.9 Write Cycle, p.17 Automatic Page Write";
        e.cite_poll = "Memory_Datasheets/48/HN58C256A.pdf p.14 Data Polling, p.15 Toggle bit";
        e.cite_sdp = "Memory_Datasheets/48/HN58C256A.pdf p.16, p.18-19 Software data protection";
        e.size = 0x8000;
        e.page_size = 64;      /* p.12 note 1: page address A6-A14 at the first /WE fall */
        e.t_wc_us = 10000;     /* p.9 tWC 10 ms max */
        e.t_blc_us = 30;       /* p.9 tBLC 0.2-30 us; p.17: from the preceding /WE fall */
        e.blc_from_fall = true;
        e.has_toggle_bit = true; /* p.15 I/O6 */
        e.has_sdp = true;        /* p.18-19: 5555/2AAA, not enabled at shipment */
        e.truth = hitachi_modes("Memory_Datasheets/48/HN58C256A.pdf p.4 Mode Selection");
        e.pinout = PINOUT_AT28C256();
        return e;
    }();
    return s;
}


/* The WME128K8 Truth Table (WME128K8.pdf p.2) has the same rows as the
 * WE256K8 table. */
inline TruthTable wme_modes() {
    TruthTable t = we_modes();
    t.cite = "Memory_Datasheets/48/WME128K8.pdf p.2 Truth Table";
    return t;
}

/* Memory_Datasheets/48/WME128K8.pdf: Mercury Systems 4311.11E-0718, rev. 11,
 * the White Electronic Designs WME128K8-XXX. One die: one SDP state for the
 * whole part (p.8-9 address format A16-A0). */
inline const Eeprom28Spec& wme128k8() {
    static Eeprom28Spec s = [] {
        Eeprom28Spec e{};
        e.part = "WME128K8";
        e.cite = "Memory_Datasheets/48/WME128K8.pdf p.4 AC Write Characteristics, p.7 Page Write Operation";
        e.cite_poll = "Memory_Datasheets/48/WME128K8.pdf p.6 Data Polling, Toggle Bit";
        e.cite_sdp = "Memory_Datasheets/48/WME128K8.pdf p.8-9 Software Data Protection";
        e.size = 0x20000;
        e.page_size = 128;       /* p.7: up to 128 bytes, A0-A6 */
        e.t_wc_us = 10000;       /* p.4, p.7 tWC 10 ms max */
        e.t_blc_us = 150;        /* p.7 tBLC 150 us */
        e.blc_from_fall = true;  /* p.4: each /WE fall restarts the 150 us timer */
        e.has_toggle_bit = true; /* p.6 I/O6 */
        e.has_sdp = true;        /* p.9: shipped with the feature disabled */
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/48/WME128K8.pdf p.9 VCC power on delay, 5 ms (typical)";
        e.truth = wme_modes();
        e.pinout = PINOUT_AT28C010();
        return e;
    }();
    return s;
}

}  // namespace ds
