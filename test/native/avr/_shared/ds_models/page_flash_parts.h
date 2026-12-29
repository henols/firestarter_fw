/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The specs of the 5 V page-write flash model (page_flash.h), one for each
 * part, and the feature matrix of each part. The firmware suite
 * (test_ds_flash_5v_page) and the self-tests (test_ds_models/page_flash.cpp)
 * use the same specs.
 *
 * The PDFs are in firestarter_app/datasheets/. A value is the datasheet
 * value. No value is chosen to match the firmware.
 *
 * FEATURE MATRIX. A row is a function of the part, its pages, the rule keys of
 * the model (page_flash.h), the reference self-test (test_ds_models/
 * page_flash.cpp, without "test_") and the firmware test
 * (test_ds_flash_5v_page, without "test_"). "-" means: the firmware does not
 * use the function. Each rule key also has a negative self-test.
 *
 * AT29C010A (Atmel 0394F-FLASH-02/03, 128 KB, 128-byte sector)
 *   Read (CE L, OE L, WE H)    p.2, p.5            socket      at29c010a_read          all writes (verify)
 *   Byte load, WE or CE controlled; sector program (A7-A16, t_BLC 150 us from
 *   each rise, t_WC 10 ms)     p.2, p.8-9          t_wc_write page_leave
 *                                                              at29c010a_sector_write_we_controlled
 *                                                              at29c010a_sector_write_ce_controlled
 *                                                                                      at29c010a_write_of_four_sectors
 *   Bytes not loaded are indeterminate
 *                              p.2, p.9 note 3     sector_not_full
 *                                                              at29c010a_sector_write_ce_controlled
 *                                                                                      at29c010a_partial_sector_write
 *   Program inhibit (OE L, CE H or WE H)
 *                              p.3, p.5            socket      at29c010a_write_inhibit_with_oe_low -
 *   DATA polling (I/O7) once the program cycle starts; a read during the load
 *   gives the array            p.3, p.11           -           at29c010a_data_polling  all writes
 *   Toggle bit (I/O6, on OE or CE)
 *                              p.4, p.11 note 1    -           at29c010a_toggle_bit    -
 *   SDP enable + sector (AA/55/A0); shipped with SDP off
 *                              p.3, p.10 notes 2, 4
 *                                                  sector_not_full
 *                                                              at29c010a_sdp_enable_with_a_sector
 *                                                                                      at29c010a_write_of_four_sectors
 *   Write with SDP on, no code: timers run for t_WC, no data
 *                              p.3                 -           at29c010a_protected_write_stores_nothing -
 *   SDP disable + sector (AA/55/80/AA/55/20)
 *                              p.10 notes 3, 4     sector_not_full
 *                                                              at29c010a_sdp_disable_with_a_sector -
 *   Sequence addresses written as data (SDP off)
 *                              p.2                 -           at29c010a_unfinished_prefix_is_a_write -
 *   Boot block lockout (7 bytes, PAUSE 20 mS), lockout disables the chip
 *   erase                      p.4, p.12           lockout_pause
 *                                                              at29c010a_boot_block_lockout -
 *   Lockout detection (00002, 1FFF2: FE or FF)
 *                              p.4                 -           at29c010a_lockout_detection -
 *   Software product ID (AA/55/90, AA/55/F0, PAUSE 10 mS, A1-A15 low, 1F/D5)
 *                              p.12 notes 2, 5     id_pause id_address id_mode_data
 *                                                              at29c010a_software_product_id
 *                                                                                      at29c010a_check_chip_id
 *   Hardware product ID (A9 at VH 12 V +-0.5 V, A1-A16 low)
 *                              p.5 notes 3, 4      vh_level hw_id_address
 *                                                              at29c010a_hardware_product_id -
 *   Optional chip erase (6 bytes, note 0550B p.1: tEC 20 ms max; SDP does not change)
 *                              p.4, note p.1       t_wc_write  at29c010a_chip_erase    at29c010a_chip_erase
 *   Power-on delay (5 ms typical: the part ignores a write)
 *                              p.3                 tPUW        at29c256_power_up_write_inhibit
 *                                                                                      all writes (Rev 2.x, 28-pin)
 *   VCC sense, noise filter    p.3                 (the socket gives 5 V or 0 V; times in ns are not
 *                                                  checked)
 *
 * W29C020C (Winbond Revision A4, 2002-02-18, 256 KB, 128-byte page)
 *   Read, page write (A7-A17, TBLC 200 us, TWC 10 ms), write inhibit
 *                              p.3, p.4, p.5, p.12 t_wc_write page_leave
 *                                                              w29c020c_page_write     w29c020c_write_with_sdp_enabled_at_the_top_of_the_part
 *   Bytes not loaded are erased to FF
 *                              p.3                 -           w29c020c_page_write     -
 *   DATA polling, toggle bit in the internal write cycle
 *                              p.4, p.5            -           w29c020c_page_write     all writes
 *   SDP: shipped on; the 3-byte code begins each load (optional data);
 *   without it no write starts p.3, p.6            -           w29c020c_protected_write_starts_nothing
 *                                                                                      w29c020c_write_with_sdp_enabled_at_the_top_of_the_part
 *   SDP disable (6 bytes, Pause 10 mS, no data)
 *                              p.6                 disable_data
 *                                                              w29c020c_sdp_disable    -
 *   Software chip erase (6 bytes, Pause 50 mS)
 *                              p.4, p.7            t_wc_write  w29c020c_chip_erase     w29c020c_chip_erase
 *   Boot block lockout (7 bytes, the last at 00000 or 3FFFF), lockout
 *   disables the chip erase    p.4, p.9            lockout_pause
 *                                                              w29c020c_boot_block_lockout_disables_the_chip_erase
 *                                                                                      w29c020c_chip_erase_with_a_locked_boot_block_fails
 *   Software product ID, 3-byte or 6-byte entry, exit, Pause 10 uS (A1-A16
 *   low, DA/45); lockout detection at 00002 and 3FFF2
 *                              p.5, p.8            id_pause id_address
 *                                                              w29c020c_six_byte_product_id_entry
 *                                                                                      w29c020c_check_chip_id
 *                                                                                      w29c020c_lock_status
 *   Hardware product ID (A9 at VHH 12 V, A1-A17 low; "not included in all
 *   parts")                    p.5                 vh_level hw_id_address
 *                                                              w29c020c_hardware_product_id -
 *
 * SST29EE010 (SST S71061 304-5 12/00, 128 KB, 128-byte page)
 *   Read, page write (TBLC 100 us max, the load ends TBLCO 200 us after the
 *   last rise, TWC 10 ms), write inhibit
 *                              p.2, p.3, p.6 T3, p.11 T13
 *                                                  t_wc_write t_blc
 *                                                              sst29ee010_page_write   sst29ee010_write
 *   The page is the page of the last byte loaded; bytes not loaded become FFH
 *                              p.2                 -           sst29ee010_page_from_the_last_byte -
 *   DATA polling, toggle bit during the load and the cycle
 *                              p.2, p.3            -           sst29ee010_page_write   all writes
 *   SDP: shipped off; AA/55/A0 + 0 to 128 bytes; a write without the code
 *   with SDP on: not accessible for about 300 us
 *                              p.2, p.3, p.20 F16  -           sst29ee010_protected_write_stores_nothing
 *                                                                                      sst29ee010_write
 *   SDP disable (6 bytes, wait TBLCO and TWC, no data)
 *                              p.6 T4, p.20 F16    disable_data
 *                                                              sst29ee010_sdp_disable  -
 *   Software chip erase (6 bytes, TSCE 20 ms; only the toggle bit is valid)
 *                              p.3, p.6 T4, p.11 T13
 *                                                  t_wc_write  sst29ee010_chip_erase   sst29ee010_chip_erase
 *   Software product ID, 3-byte or 6-byte entry, exit, TIDA 10 us (A14-A1
 *   low, BF/07)                p.4 T1, p.6 T4, p.11 T13, p.21 F17
 *                                                  id_pause id_address
 *                                                              sst29ee010_software_product_id -
 *   No hardware product ID, no boot blocks
 *                              p.4, p.7            stray_hv (socket)
 *                                                              sst29ee010_has_no_hardware_product_id -
 *   VDD sense, noise filter    p.3                 (the socket has VCC on from the start; times in ns are
 *                                                  not checked)
 *
 * The AT29 parts below cite the note 0550B for the chip erase code
 * (Memory_Datasheets/04, "Software Chip Erase", Rev. 0550B-10/98, p.1): the
 * datasheets give no code. Each row is a test of page_flash.cpp (without
 * "test_") and of test_ds_flash_5v_page.
 *
 * AT29C256 (Memory_Datasheets/08/AT29C256.pdf, Atmel 0046L, 32 KB, 64-byte page)
 *   Page write (A6-A14, t_BLC 150 us, t_WC 10 ms), DATA polling, toggle bit;
 *   bytes not loaded are indeterminate
 *                              p.2, p.3, p.7       t_wc_write page_leave sector_not_full
 *                                                              at29c256_page_write     at29c256_write
 *   SDP enable + page, shipped off; a page with no code: timers for t_WC
 *                              p.2, p.3, p.8       -           at29c256_sdp_enable_and_protected_write
 *                                                                                      at29c256_write
 *   SDP disable + page         p.8 notes 3, 4      sector_not_full
 *                                                              at29c256_sdp_disable_with_a_page -
 *   Software chip erase (p.1: 10 ms; note: 20 ms max)
 *                              p.1, p.3, note p.1  t_wc_write  at29c256_chip_erase     at29c256_chip_erase
 *   High-voltage chip erase (CE L, OE at VH, WE L; no time given)
 *                              p.4                 vh_level
 *                                                              at29c256_chip_erase_with_oe_at_vh -
 *   Software product ID (PAUSE 10 mS, A1-A14 low, 1F/DC)
 *                              p.4 note 4, p.10    id_pause id_address id_mode_data
 *                                                              at29c256_software_product_id
 *                                                                                      at29c256_check_chip_id
 *   Hardware product ID (A9 at 12.0 V +-0.5 V)
 *                              p.4                 vh_level hw_id_address
 *                                                              at29c256_hardware_product_id -
 *   DIP pins: /WE pin 1, A14 pin 27
 *                              p.1                 (pinout)    -                       -
 *
 * AT29LV256 (Memory_Datasheets/08/AT29LV256.pdf, Atmel 0563A, 32 KB, 64-byte sector). The host
 * refuses the row (VCC 3.3 V), so the part has self-tests only.
 *   Sector write, only with AA/55/A0 (t_BLC 150 us, t_WC 20 ms)
 *                              p.2, p.7            t_wc_write page_leave
 *                                                              at29lv256_sector_write -
 *   Write without the code: timers for t_WC, no data
 *                              p.2                 -           at29lv256_write_without_the_code_stores_nothing -
 *   No SDP disable code        p.2, p.7            -           at29lv256_has_no_sdp_disable -
 *   Bytes not loaded read FFh (p.7 note 3: indeterminate; the model takes FFh)
 *                              p.2                 -           at29lv256_bytes_not_loaded_read_ff -
 *   Software chip erase        p.3, note p.1       t_wc_write  at29lv256_chip_erase    -
 *   Software product ID (PAUSE 20 mS, 1F/BC)
 *                              p.4 note 4, p.9     id_pause id_address
 *                                                              at29lv256_software_product_id -
 *   Hardware product ID (A9 at VH)
 *                              p.3, p.4            vh_level hw_id_address
 *                                                              at29lv256_hardware_product_id -
 *
 * AT29C020 (Memory_Datasheets/09/AT29C020.pdf, Atmel 0291I-6/97, 256 KB, 256-byte sector)
 *   Sector write (A8-A17), bytes not loaded indeterminate
 *                              p.2, p.7            t_wc_write page_leave sector_not_full
 *                                                              at29c020_sector_write   at29c020_write
 *   SDP enable + sector; protected write; SDP disable + sector
 *                              p.2-3, p.8 note 4   sector_not_full
 *                                                              at29c020_sdp_enable_and_protected_write
 *                                                              at29c020_sdp_disable_with_a_sector
 *                                                                                      at29c020_write
 *   Software chip erase        p.3, note p.1       t_wc_write  at29c020_chip_erase     at29c020_chip_erase
 *   Boot block lockout (two 8K blocks, 7 bytes, PAUSE 10 mS), lock status FE/FF at
 *   00002 and FFFF2H, lockout disables the chip erase
 *                              p.3, p.4, p.10      lockout_pause
 *                                                              at29c020_boot_block_lockout
 *                                                                                      at29c020_lock_status
 *   Software product ID (PAUSE 10 mS, A1-A17 low, 1F/DA)
 *                              p.4 note 4, p.10    id_pause id_address id_mode_data
 *                                                              at29c020_software_product_id
 *                                                                                      at29c020_check_chip_id
 *   Hardware product ID        p.3, p.4            vh_level hw_id_address
 *                                                              at29c020_hardware_product_id -
 *
 * AT29C040A (Memory_Datasheets/09/AT29C040A.pdf, Atmel 0333H-04/02, 512 KB, 256-byte sector)
 *   Sector write (A8-A18)      p.2, p.9            t_wc_write page_leave
 *                                                              at29c040a_sector_write  at29c040a_write
 *   Bytes not loaded read FFH (p.9 note 3, p.10 note 3: indeterminate; the model takes FFH)
 *                              p.2                 -           at29c040a_bytes_not_loaded_read_ff -
 *   SDP enable + sector; protected write; SDP disable + sector
 *                              p.3, p.10           -           at29c040a_sdp_enable_and_protected_write
 *                                                              at29c040a_sdp_disable_with_a_sector
 *                                                                                      at29c040a_write
 *   Software chip erase        p.3, note p.1       t_wc_write  at29c040a_chip_erase    at29c040a_chip_erase
 *   Boot block lockout (two 16K blocks, PAUSE 10 mS), lock status at 00002 and 7FFF2
 *                              p.4, p.12           lockout_pause
 *                                                              at29c040a_boot_block_lockout_of_16k
 *                                                                                      at29c040a_lock_status
 *   Software product ID (PAUSE 10 mS, A1-A18 low, 1F/A4)
 *                              p.5 note 4, p.12    id_pause id_address id_mode_data
 *                                                              at29c040a_software_product_id
 *                                                                                      at29c040a_check_chip_id
 *   Hardware product ID        p.4, p.5            vh_level hw_id_address
 *                                                              at29c040a_hardware_product_id -
 *
 * AT29C512 (Memory_Datasheets/09/AT29C512.pdf, Atmel 0456C-10/98, 64 KB, 128-byte sector)
 *   Sector write (A7-A15), bytes not loaded indeterminate
 *                              p.2, p.7            t_wc_write page_leave sector_not_full
 *                                                              at29c512_sector_write   at29c512_write
 *   SDP enable + sector; protected write; SDP disable + sector
 *                              p.3, p.8            sector_not_full
 *                                                              at29c512_sdp_enable_and_protected_write
 *                                                              at29c512_sdp_disable_with_a_sector
 *                                                                                      at29c512_write
 *   Software chip erase        p.3, note p.1       t_wc_write  at29c512_chip_erase     at29c512_chip_erase
 *   Software product ID (PAUSE 10 mS, A1-A15 low, 1F/5D); no boot blocks
 *                              p.4 note 4, p.10    id_pause id_address id_mode_data
 *                                                              at29c512_software_product_id
 *                                                                                      at29c512_check_chip_id
 *   Hardware product ID        p.3, p.4            vh_level hw_id_address
 *                                                              at29c512_hardware_product_id -
 *
 * W29C010M (Memory_Datasheets/10/W29C010M.pdf, Winbond Revision A1, June 1998) and W29EE011
 * (Memory_Datasheets/10/W29EE011.pdf, Revision A12, July 1999). 128 KB, 128-byte page. The
 * W29C010M has no row: self-tests only.
 *   Page write (A7-A16, TBLC 200 us, TBLCO 300 us, TWC 10 ms); bytes not loaded are FFh
 *                              p.3, p.11           t_wc_write page_leave t_blc
 *                                                              w29c010m_page_write w29c010m_bytes_not_loaded_read_ff
 *                                                              w29ee011_page_write     w29ee011_write
 *   SDP shipped on; a load with no code is not activated; SDP disable (no data)
 *                              p.3, p.6            disable_data
 *                                                              w29c010m_sdp_enable_and_protected_write
 *                                                              w29c010m_sdp_disable
 *                                                              w29ee011_sdp_enable_and_protected_write
 *                                                              w29ee011_sdp_disable    w29ee011_write
 *   Software chip erase (Pause 50 mS)
 *                              p.7                 t_wc_write  w29c010m_chip_erase w29ee011_chip_erase
 *                                                                                      w29ee011_chip_erase
 *   Software product ID: only the 6-byte entry, Pause 10 uS, DA/C1
 *                              p.4, p.8            id_entry_short id_pause id_address
 *                                                              w29c010m_six_byte_product_id_entry
 *                                                              w29ee011_six_byte_product_id_entry
 *                                                                                      w29ee011_check_chip_id
 *   Hardware product ID (A9 at VHH 12 V)
 *                              p.5, p.9            vh_level hw_id_address
 *                                                              w29c010m_hardware_product_id
 *                                                              w29ee011_hardware_product_id -
 *   Outputs at 3.3 V level (W29C010M: VOH max 3.4 V)
 *                              p.1, p.9            (not checked: the socket reads logic levels)
 *
 * W29C040 (Memory_Datasheets/10/W29C040.pdf, Winbond Revision A5, May 1999, 512 KB, 256-byte page)
 *   Page write (A8-A18, TBLC 150 us in the table, 200 us in the text: the model takes 200 us)
 *                              p.3, p.12           t_wc_write page_leave
 *                                                              w29c040_page_write      w29c040_write
 *   SDP shipped on; protected write; SDP disable (no data)
 *                              p.3, p.6            disable_data
 *                                                              w29c040_sdp_enable_and_protected_write
 *                                                              w29c040_sdp_disable     w29c040_write
 *   Software chip erase (Pause 50 mS)
 *                              p.7                 t_wc_write  w29c040_chip_erase      w29c040_chip_erase
 *   Boot block lockout (two 16K blocks; the last at 3FFFFH on p.9, 7FFFF in the p.20 history:
 *   the model takes both), Pause 10 mS; lock status at 00002 and 7FFF2
 *                              p.4, p.9, p.20      lockout_pause
 *                                                              w29c040_boot_block_lockout_of_16k
 *                                                                                      w29c040_lock_status
 *   Software product ID (3-byte or 6-byte entry, Pause 10 uS, DA/46, A1-A18 low)
 *                              p.5, p.8            id_pause id_address
 *                                                              w29c040_software_product_id
 *                                                                                      w29c040_check_chip_id
 *   Hardware product ID        p.5, p.10           vh_level hw_id_address
 *                                                              w29c040_hardware_product_id -
 *
 * W29C512A (Memory_Datasheets/10/W29C512A.pdf, Winbond Revision A2, 2002-02-05, 64 KB, 128-byte
 * page). No row: self-tests only.
 *   Page write (A7-A15, TBLC 150 us, TWC 10 ms); SDP shipped on; protected write; disable
 *                              p.3, p.6, p.11      t_wc_write page_leave disable_data
 *                                                              w29c512a_page_write
 *                                                              w29c512a_sdp_enable_and_protected_write
 *                                                              w29c512a_sdp_disable    -
 *   Software chip erase (Pause 50 mS)
 *                              p.7                 t_wc_write  w29c512a_chip_erase     -
 *   Software product ID (either entry, Pause 10 uS, DA/C8); no boot blocks
 *                              p.4, p.8            id_pause id_address
 *                                                              w29c512a_software_product_id -
 *   Hardware product ID        p.5, p.9            vh_level hw_id_address
 *                                                              w29c512a_hardware_product_id -
 *
 * AT29C257 (Memory_Datasheets/08/AT29C257.pdf, Atmel 0012K, 32 KB, 64-byte page). PLCC only: no
 * DIP drawing, so the row bus gives the pins.
 *   Page write (A6-A14, tBLC 150 us, tWC 10 ms); bytes not loaded are indeterminate
 *                              p.2, p.7             t_wc_write page_leave
 *                                                              at29c257_page_write
 *   SDP shipped off; protected write for tWC; SDP disable with 64 bytes of data
 *                              p.2, p.8             t_wc_write disable_data
 *                                                              at29c257_sdp_enable_and_protected_write at29c257_sdp_disable
 *   Chip erase 10 ms; software product ID (Pause 10 mS, 1F/DC); hardware product ID (A9 at VH)
 *                              p.1, p.4, p.10       t_wc_write id_pause id_address vh_level hw_id_address
 *                                                              at29c257_chip_erase at29c257_software_product_id
 *
 * W29C010 (Memory_Datasheets/10/W29C010.pdf, Winbond Revision A1, April 1997). 128 KB, 128-byte page.
 *   Page write (A7-A16, TBLC 150 us in the table, 200 us in the text: the model takes 200 us;
 *   TBLCO 300 us, TWC 10 ms); bytes not loaded are FFh
 *                              p.3, p.11           t_wc_write page_leave t_blc
 *                                                              w29c010_page_write w29c010_bytes_not_loaded_read_ff
 *                                                                                      w29c010_write
 *   SDP shipped on; a load with no code is not activated; SDP disable (no data)
 *                              p.3, p.6            disable_data
 *                                                              w29c010_sdp_enable_and_protected_write
 *                                                              w29c010_sdp_disable     w29c010_write
 *   Software chip erase (50 mS)
 *                              p.4, p.7            t_wc_write  w29c010_chip_erase w29c010_chip_erase
 *   Software product ID: the 3-byte and the 6-byte entry, Pause 10 mS, DA/C1
 *                              p.4, p.8            id_pause id_address
 *                                                              w29c010_six_byte_product_id_entry
 *                                                              w29c010_three_byte_product_id_entry
 *                                                                                      w29c010_check_chip_id
 *   Hardware product ID (A9 at VHH 12 V)
 *                              p.4, p.5, p.9       vh_level hw_id_address
 *                                                              w29c010_hardware_product_id -
 *
 * W29C011A (Memory_Datasheets/47/W29C011A.pdf, Winbond Revision A1, December 1997). 128 KB, 128-byte page.
 *   Page write (A7-A16, tBLC 200 us, tBLCO 300 us); SDP shipped on; enable and protected write
 *                              p.3, p.6, p.11      t_wc_write t_blc
 *                                                              w29c011a_page_write w29c011a_sdp_enable_and_protected_write
 *   No SDP disable: the SDP page has the enable sequence only
 *                              p.6                 no_sdp_disable
 *                                                              w29c011a_no_sdp_disable
 *   Chip erase (6-byte, Pause 50 mS); software product ID (6-byte entry only, Pause 10 uS, DA/C1)
 *                              p.7, p.8            t_wc_write id_entry_short id_pause
 *                                                              w29c011a_chip_erase w29c011a_software_product_id
 *   Hardware product ID (VHH 12 V on A9)
 *                              p.5                 vh_level hw_id_address
 *                                                              w29c011a_hardware_product_id
 *
 * W29EE012 (Memory_Datasheets/47/W29EE012.pdf, Winbond Revision A3, March 26 2002). 128 KB, 128-byte page.
 *   Shipped with SDP disabled (p.3); page write, enable and protected write, SDP disable
 *                              p.3, p.6            t_wc_write disable_data
 *                                                              w29ee012_page_write w29ee012_sdp_enable_and_protected_write w29ee012_sdp_disable
 *   Chip erase (Pause 50 mS); software product ID (6-byte, Pause 10 uS, DA/C1); hardware product ID
 *                              p.5, p.7, p.8       id_entry_short id_pause vh_level
 *                                                              w29ee012_chip_erase w29ee012_software_product_id w29ee012_hardware_product_id
 *
 * W29C020 (Memory_Datasheets/47/W29C020.pdf, Winbond Revision A3, February 1998). 256 KB, 128-byte page.
 *   Page write (A7-A17, tBLC 200 us: the model takes the text value, p.3); SDP shipped on
 *                              p.3, p.6, p.12     t_wc_write t_blc
 *                                                              w29c020_page_write w29c020_sdp_enable_and_protected_write
 *   SDP disable; chip erase (Pause 50 mS); product ID (Pause 10 uS, DA/45, A1-A16 low)
 *                              p.6, p.7, p.8       disable_data t_wc_write id_pause id_address
 *                                                              w29c020_sdp_disable w29c020_chip_erase w29c020_software_product_id
 *   Boot block lockout (two 8K blocks), Pause 10 mS; hardware product ID (VHH 12 V)
 *                              p.5, p.9            lockout_pause vh_level hw_id_address
 *                                                              w29c020_boot_block_lockout w29c020_hardware_product_id
 *
 * W29C022 (Memory_Datasheets/47/W29C022.pdf, Winbond Revision A3, March 26 2002). 256 KB, 128-byte page.
 *   Shipped with SDP disabled (p.3). Product ID Pause 10 mS (p.8). Byte load tBLC 200 us (text, p.3).
 *   Page write, SDP, chip erase, product ID and boot block lockout as W29C020, with these values.
 *                              p.3, p.6, p.7, p.8, p.9
 *                                                              w29c022_page_write w29c022_sdp_enable_and_protected_write
 *                                                              w29c022_sdp_disable w29c022_chip_erase
 *                                                              w29c022_software_product_id w29c022_boot_block_lockout
 *                                                              w29c022_hardware_product_id
 *
 * W29C042 (Memory_Datasheets/47/W29C042.pdf, Winbond Revision A2). 512 KB, 256-byte page.
 *   Page write (A8-A18, tBLC 200 us, tWC 10 ms, TPU.WRITE 10 mS); SDP shipped on; no chip erase row
 *                              p.3, p.6, p.13      t_wc_write t_blc disable_data
 *                                                              w29c042_page_write w29c042_sdp_enable_and_protected_write
 *                                                              w29c042_sdp_disable
 *   Boot block lockout (two 16K blocks; the last at 7FFFFH on p.9), Pause 10 mS
 *                              p.9                 lockout_pause
 *                                                              w29c042_boot_block_lockout
 *   Software product ID (Pause 10 uS, DA/46); hardware product ID (VHH 12 V)
 *                              p.5, p.7, p.8       id_pause id_address vh_level hw_id_address
 *                                                              w29c042_software_product_id w29c042_hardware_product_id
 *
 * W29EE512 (Memory_Datasheets/47/W29EE512.pdf, Winbond Revision A5). 64 KB, 128-byte page.
 *   Same rules as W29C512A, cited to this sheet: no pinout (PLCC and TSOP only); the row bus gives the pins.
 *   Page write, SDP, chip erase, product ID and hardware product ID as W29C512A.
 *                              p.3, p.5, p.6, p.7, p.8, p.10, p.11
 *                                                              w29ee512_page_write w29ee512_sdp_enable_and_protected_write
 *                                                              w29ee512_sdp_disable w29ee512_chip_erase
 *                                                              w29ee512_software_product_id w29ee512_hardware_product_id
 *
 * SST29EE020 (Memory_Datasheets/47/SST29EE020.pdf, SST 307 6/01). 256 KB, 128-byte page. Shipped with SDP disabled.
 *   Write, SDP, chip erase (TSCE 20 ms) and software product ID as SST29EE010, with its own pages.
 *   No hardware product ID.
 *
 * SST29EE512 (Memory_Datasheets/47/SST29EE512.pdf, SST 301 6/01). 64 KB, 128-byte page. Shipped with SDP disabled.
 *   As SST29EE020, with product ID 5DH and 16 address lines. No hardware product ID.
 */

#pragma once

#include "page_flash.h"

namespace ds {

/* The Atmel application note "Software Chip Erase (for AT29 Series Flash
 * Family)", Rev. 0550B-10/98. The AT29 datasheets give no erase code and
 * point to it. */
#define NOTE_0550B "Memory_Datasheets/04/Atmel_AT29_Software_Chip_Erase_0550B.pdf"

/* The Operating Modes table of an Atmel AT29 datasheet. All AT29 files print
 * the same rows in the same order:
 *   Read                     VIL VIL VIH  Ai                         DOUT
 *   Program                  VIL VIH VIL  Ai                         DIN
 *   5V Chip Erase            VIL VIH VIL  Ai              (some parts)
 *   Standby/Write Inhibit    VIH  X   X   X                          High Z
 *   Program Inhibit           X   X  VIH                 (AT29C256: Write Inhibit)
 *   Program Inhibit           X  VIL  X                  (AT29C256: Write Inhibit)
 *   Output Disable            X  VIH  X                              High Z
 *   High Voltage Chip Erase  VIL  VH VIL  X                          High Z (AT29C256)
 *   Product Identification
 *     Hardware               VIL VIL VIH  A1-An = VIL, A9 = VH, A0   Manufacturer, Device Code
 *     Software                            A0 = VIL, A0 = VIH         Manufacturer, Device Code
 * The I/O cell of the two Program Inhibit rows is empty: WRITE_INHIBIT.
 * The check (truth_table.h) cannot run the two Software rows, so they are
 * not in the table: they give no pin levels, and the part is in the product
 * ID mode only after the entry code (p.10 or p.12 flow).
 * "5V Chip Erase" has the pin levels of one write cycle: the row is one bus
 * cycle of the six-byte erase code (note 0550B p.1). `inhibit` is the name
 * of the two inhibit rows in the file. */
inline TruthTable at29_truth(const char* cite, bool chip_erase_5v, bool hv_chip_erase,
                             const char* inhibit = "Program Inhibit") {
    TruthTable t{cite, {}};
    t.rows.push_back({"Read", T::L, T::L, T::H, T::X, T::X, T::X, T::X, T::X, Mode::READ, Pulse::NONE});
    t.rows.push_back({"Program", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE});
    if (chip_erase_5v) {
        t.rows.push_back({"5V Chip Erase", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE});
    }
    t.rows.push_back(
        {"Standby/Write Inhibit", T::H, T::X, T::X, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE});
    t.rows.push_back(
        {inhibit, T::X, T::X, T::H, T::X, T::X, T::X, T::X, T::X, Mode::WRITE_INHIBIT, Pulse::NONE});
    t.rows.push_back(
        {inhibit, T::X, T::L, T::X, T::X, T::X, T::X, T::X, T::X, Mode::WRITE_INHIBIT, Pulse::NONE});
    t.rows.push_back(
        {"Output Disable", T::X, T::H, T::X, T::X, T::X, T::X, T::X, T::X, Mode::OUTPUT_DISABLE, Pulse::NONE});
    if (hv_chip_erase) {
        /* VH = 12.0 V +-0.5 V (note 3) is VPE. */
        t.rows.push_back(
            {"High Voltage Chip Erase", T::L, T::VPE, T::L, T::X, T::X, T::X, T::X, T::X, Mode::ERASE, Pulse::NONE});
    }
    /* A1-An = VIL: the adapter address is 0. A9 = VH is VPE. */
    t.rows.push_back({"Product Identification Hardware (A0 = VIL)", T::L, T::L, T::H, T::X, T::X, T::VPE, T::L, T::X,
                      Mode::ID, Pulse::NONE});
    t.rows.push_back({"Product Identification Hardware (A0 = VIH)", T::L, T::L, T::H, T::X, T::X, T::VPE, T::H, T::X,
                      Mode::ID, Pulse::NONE});
    return t;
}

/* The TABLE OF OPERATING MODES (Operating Mode Selection) of a Winbond
 * W29C or W29EE datasheet. All the files print the same rows in the same
 * order:
 *   Read                         VIL VIL VIH  AIN                       Dout
 *   Write                        VIL VIH VIL  AIN                       Din
 *   Standby                      VIH  X   X   X                         High Z
 *   Write Inhibit                 X  VIL  X   X                         High Z/DOUT
 *                                 X   X  VIH  X                         High Z/DOUT
 *   Output Disable                X  VIH  X   X                         High Z
 *   5-Volt Software Chip Erase   VIL VIH VIL  AIN                       DIN (not W29C040)
 *   Product ID                   VIL VIL VIH  A0 = VIL; A1-An = VIL; A9 = VHH   Manufacturer Code
 *                                VIL VIL VIH  A0 = VIH; A1-An = VIL; A9 = VHH   Device Code
 * DQ of the two Write Inhibit rows is "High Z/DOUT": WRITE_INHIBIT.
 * "5-Volt Software Chip Erase" has the pin levels of one write cycle: the
 * row is one bus cycle of the six-byte erase code (p.7). */
inline TruthTable winbond_truth(const char* cite, bool chip_erase_5v) {
    TruthTable t{cite, {}};
    t.rows.push_back({"Read", T::L, T::L, T::H, T::X, T::X, T::X, T::X, T::X, Mode::READ, Pulse::NONE});
    t.rows.push_back({"Write", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE});
    t.rows.push_back({"Standby", T::H, T::X, T::X, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE});
    t.rows.push_back(
        {"Write Inhibit", T::X, T::L, T::X, T::X, T::X, T::X, T::X, T::X, Mode::WRITE_INHIBIT, Pulse::NONE});
    t.rows.push_back(
        {"Write Inhibit", T::X, T::X, T::H, T::X, T::X, T::X, T::X, T::X, Mode::WRITE_INHIBIT, Pulse::NONE});
    t.rows.push_back(
        {"Output Disable", T::X, T::H, T::X, T::X, T::X, T::X, T::X, T::X, Mode::OUTPUT_DISABLE, Pulse::NONE});
    if (chip_erase_5v) {
        t.rows.push_back({"5-Volt Software Chip Erase", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE,
                          Pulse::NONE});
    }
    /* A1-An = VIL: the adapter address is 0. VHH = 12 V is VPE. */
    t.rows.push_back(
        {"Product ID (A0 = VIL)", T::L, T::L, T::H, T::X, T::X, T::VPE, T::L, T::X, Mode::ID, Pulse::NONE});
    t.rows.push_back(
        {"Product ID (A0 = VIH)", T::L, T::L, T::H, T::X, T::X, T::VPE, T::H, T::X, Mode::ID, Pulse::NONE});
    return t;
}

/* AT29C010A.pdf: Atmel 0394F-FLASH-02/03. */
inline const PageFlashSpec& at29c010a() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "AT29C010A";
        e.cite_page = "AT29C010A.pdf p.2 Program, p.9";
        e.cite_sdp = "AT29C010A.pdf p.10 note 4";
        e.cite_id = "AT29C010A.pdf p.12";
        e.cite_erase = "AT29C010A.pdf p.4, " NOTE_0550B " p.1";
        e.cite_lockout = "AT29C010A.pdf p.12 Boot Block Lockout";
        e.cite_hw_id = "AT29C010A.pdf p.5 Operating Modes";
        e.size = 0x20000;
        e.page_size = 128;             /* p.2: A7-A16 */
        e.t_wc_us = 10000;             /* p.9 */
        e.t_blc_us = 150;              /* p.2, p.9: from the previous rise */
        e.t_load_end_us = 150;
        e.full_sector_required = true; /* p.2, p.9 note 3, p.10 note 4 */
        e.t_protected_us = 10000;      /* p.3: the timers run, polling for t_WC */
        e.disable_takes_data = true;   /* p.10: LOAD DATA TO PAGE after the code */
        e.t_ida_us = 10000;            /* p.12: PAUSE 10 mS */
        e.id_mask = 0xFFFE;            /* p.12 note 2: A1-A15 = VIL */
        e.manufacturer_id = 0x1F;      /* p.5 note 4, p.12 note 5 */
        e.device_id = 0xD5;
        e.has_boot_blocks = true;      /* p.4 */
        e.t_lockout_us = 20000;        /* p.12: PAUSE 20 mS */
        e.has_vh = true;               /* p.5 note 3: 12.0 V +-0.5 V */
        e.t_erase_us = 20000;          /* note p.1: tEC 20 ms max */
        e.boot_block_size = 0x2000;    /* p.4: 8K bytes */
        e.t_puw_us = 5000;
        e.cite_pu = "AT29C010A.pdf p.3 VCC power on delay, 5 ms (typical)";
        e.truth = at29_truth("AT29C010A.pdf p.5 Operating Modes", true, false);
        e.pinout = PINOUT_AT29C010A();
        return e;
    }();
    return s;
}

/* W29C020C.pdf: Winbond Revision A4, 2002-02-18. */
inline const PageFlashSpec& w29c020c() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "W29C020C";
        e.cite_page = "W29C020C.pdf p.3 Page Write Mode";
        e.cite_sdp = "W29C020C.pdf p.6";
        e.cite_id = "W29C020C.pdf p.8";
        e.cite_erase = "W29C020C.pdf p.7";
        e.cite_lockout = "W29C020C.pdf p.9";
        e.cite_hw_id = "W29C020C.pdf p.5";
        e.size = 0x40000;
        e.page_size = 128;             /* p.3: A7-A17 */
        e.t_wc_us = 10000;             /* p.12 */
        e.t_blc_us = 200;              /* p.3, p.12 */
        e.t_load_end_us = 200;
        e.shipped_with_sdp = true;     /* p.3 */
        e.t_protected_us = 0;          /* p.3: "the write operation will not be activated" */
        e.t_ida_us = 10;               /* p.8: Pause 10 uS */
        e.alt_id_entry = true;         /* p.8 note (7) */
        e.id_mask = 0x1FFFE;           /* p.8 note (2): A1-A16 = VIL */
        e.manufacturer_id = 0xDA;      /* p.5, p.8 */
        e.device_id = 0x45;
        e.t_erase_us = 50000;          /* p.7: Pause 50 mS */
        e.has_boot_blocks = true;      /* p.4 */
        /* p.9: the table gives "Pause 10 uS", the flow "Pause 10 mS". The
         * model takes the longer pause. */
        e.t_lockout_us = 10000;
        /* p.5: VHH = 12 V, with no tolerance. The model takes +-0.5 V, and
         * the top is the absolute maximum of p.10. */
        e.has_vh = true;
        e.boot_block_size = 0x2000;    /* p.4: 8K bytes */
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "W29C020C.pdf p.11 TPU.READ, TPU.WRITE";
        e.truth = winbond_truth("W29C020C.pdf p.5 Table of Operating Modes", true);
        /* VDD (the power supply, p.2 Pin Description) is VCC. */
        e.pinout = PINOUT_W29C020C();
        return e;
    }();
    return s;
}

/* SST29EE010.pdf: SST S71061 304-5 12/00. */
inline const PageFlashSpec& sst29ee010() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "SST29EE010";
        e.cite_page = "SST29EE010.pdf p.2 Write, p.11 Table 13";
        e.cite_sdp = "SST29EE010.pdf p.20 Figure 16";
        e.cite_id = "SST29EE010.pdf p.6 Table 4, p.11 Table 13";
        e.cite_erase = "SST29EE010.pdf p.3, p.11 Table 13";
        e.size = 0x20000;
        e.page_size = 128;             /* p.2: A7-A16 */
        e.t_wc_us = 10000;             /* p.11 Table 13 */
        e.t_blc_us = 100;              /* p.2, p.11: TBLC max */
        e.t_load_end_us = 200;         /* p.2, p.11: TBLCO */
        e.page_from_last_byte = true;  /* p.2 */
        e.polls_during_load = true;    /* p.2: during the write operation (load and cycle) */
        e.t_protected_us = 300;        /* p.3: "non-accessible state for ~300 us" */
        e.t_ida_us = 10;               /* p.11 Table 13 TIDA, p.21 Figure 18 */
        e.alt_id_entry = true;         /* p.6 Table 4 note 3 */
        e.id_mask = 0x7FFE;            /* p.6 Table 4 note 1: A14-A1 = 0 */
        e.manufacturer_id = 0xBF;      /* p.4 Table 1 */
        e.device_id = 0x07;
        e.t_erase_us = 20000;          /* p.11 Table 13 TSCE */
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "SST29EE010.pdf p.9 TPU-READ, TPU-WRITE";
        /* p.6 Table 3. DQ of the two Write Inhibit rows is "High Z/ DOUT":
         * WRITE_INHIBIT. The last four rows have the pin levels of one
         * write cycle: each row is one bus cycle of a Table 4 code. The ID
         * read after the entry code is not in the check. */
        e.truth = {"SST29EE010.pdf p.6 Table 3 Operation Modes Selection",
                   {
                       {"Read", T::L, T::L, T::H, T::X, T::X, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                       {"Page-Write", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                       {"Standby", T::H, T::X, T::X, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                       {"Write Inhibit", T::X, T::L, T::X, T::X, T::X, T::X, T::X, T::X, Mode::WRITE_INHIBIT,
                        Pulse::NONE},
                       {"Write Inhibit", T::X, T::X, T::H, T::X, T::X, T::X, T::X, T::X, Mode::WRITE_INHIBIT,
                        Pulse::NONE},
                       {"Software Chip-Erase", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE,
                        Pulse::NONE},
                       {"Product Identification Software Mode", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X,
                        Mode::WRITE, Pulse::NONE},
                       {"SDP Enable Mode", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                       {"SDP Disable Mode", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                   }};
        /* VDD (the power supply, p.5 Table 2) is VCC, VSS is GND. */
        e.pinout = PINOUT_SST29EE010();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/08/AT29C256.pdf: Atmel 0046L. */
inline const PageFlashSpec& at29c256() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "AT29C256";
        e.cite_page = "Memory_Datasheets/08/AT29C256.pdf p.2, p.7";
        e.cite_sdp = "Memory_Datasheets/08/AT29C256.pdf p.8";
        e.cite_id = "Memory_Datasheets/08/AT29C256.pdf p.10";
        e.cite_erase = "Memory_Datasheets/08/AT29C256.pdf p.1, p.3, " NOTE_0550B " p.1";
        e.cite_hw_id = "Memory_Datasheets/08/AT29C256.pdf p.4";
        e.cite_hv_erase = "Memory_Datasheets/08/AT29C256.pdf p.4 Operating Modes";
        e.size = 0x8000;
        e.page_size = 64;              /* p.2: A6-A14 */
        e.t_wc_us = 10000;             /* p.7 */
        e.t_blc_us = 150;              /* p.2, p.7: from the previous rise */
        e.t_load_end_us = 150;         /* p.2 */
        e.full_sector_required = true; /* p.2, p.7 note 3: indeterminate */
        e.t_protected_us = 10000;      /* p.3: the timers run for t_WC */
        e.disable_takes_data = true;   /* p.8 note 4: 64 bytes after each code */
        e.t_ida_us = 10000;            /* p.10: PAUSE 10 mS */
        e.id_mask = 0x7FFE;            /* p.10 note 2: A1-A14 = VIL */
        e.manufacturer_id = 0x1F;      /* p.4 note 4, p.10 note 5 */
        e.device_id = 0xDC;
        e.t_erase_us = 10000;          /* p.1: 10 ms; the note gives 20 ms max */
        e.has_vh = true;               /* p.4 note 3: 12.0 V +-0.5 V */
        e.hv_erase = true;             /* p.4: CE L, OE VH, WE L */
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/08/AT29C256.pdf p.3 VCC power on delay, 5 ms (typical)";
        e.truth = at29_truth("Memory_Datasheets/08/AT29C256.pdf p.4 Operating Modes", true, true, "Write Inhibit");
        e.pinout = PINOUT_AT29C256();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/08/AT29LV256.pdf: Atmel 0563A. */
inline const PageFlashSpec& at29lv256() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "AT29LV256";
        e.cite_page = "Memory_Datasheets/08/AT29LV256.pdf p.2, p.7";
        e.cite_sdp = "Memory_Datasheets/08/AT29LV256.pdf p.2, p.7";
        e.cite_id = "Memory_Datasheets/08/AT29LV256.pdf p.9";
        e.cite_erase = "Memory_Datasheets/08/AT29LV256.pdf p.3, " NOTE_0550B " p.1";
        e.cite_hw_id = "Memory_Datasheets/08/AT29LV256.pdf p.4";
        e.size = 0x8000;
        e.page_size = 64;              /* p.1, p.2: A6-A14 */
        e.t_wc_us = 20000;             /* p.7 */
        e.t_blc_us = 150;              /* p.2, p.7 */
        e.t_load_end_us = 150;         /* p.2 */
        /* p.2: bytes not loaded read FFh; p.7 note 3: indeterminate. The
         * model takes FFh. */
        e.full_sector_required = false;
        e.shipped_with_sdp = true;     /* p.2: "can only be programmed ... using the SDP feature" */
        e.no_sdp_disable = true;       /* p.2, p.7: no disable code */
        e.t_protected_us = 20000;      /* p.2: the timers run for t_WC */
        e.t_ida_us = 20000;            /* p.9: PAUSE 20 mS */
        e.id_mask = 0x7FFE;            /* p.9 note 2: A1-A14 = VIL */
        e.manufacturer_id = 0x1F;      /* p.4 note 4, p.9 note 5 */
        e.device_id = 0xBC;
        e.t_erase_us = 20000;          /* note p.1: tEC 20 ms max */
        e.has_vh = true;               /* p.4 note 3 */
        e.t_puw_us = 10000;
        e.cite_pu = "Memory_Datasheets/08/AT29LV256.pdf p.3 VCC power on delay, 10 ms (typical)";
        e.truth = at29_truth("Memory_Datasheets/08/AT29LV256.pdf p.4 Operating Modes", false, false);
        /* p.1 draws the PLCC and the TSOP only. p.10 lists a 28P6 PDIP
         * package but gives no DIP pinout. */
        e.pinout = {nullptr, 0, {}};
        return e;
    }();
    return s;
}

/* Memory_Datasheets/09/AT29C020.pdf: Atmel 0291I-6/97. */
inline const PageFlashSpec& at29c020() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "AT29C020";
        e.cite_page = "Memory_Datasheets/09/AT29C020.pdf p.2, p.7";
        e.cite_sdp = "Memory_Datasheets/09/AT29C020.pdf p.8 note 4";
        e.cite_id = "Memory_Datasheets/09/AT29C020.pdf p.10";
        e.cite_erase = "Memory_Datasheets/09/AT29C020.pdf p.3, " NOTE_0550B " p.1";
        e.cite_lockout = "Memory_Datasheets/09/AT29C020.pdf p.10 Boot Block Lockout";
        e.cite_hw_id = "Memory_Datasheets/09/AT29C020.pdf p.4";
        e.size = 0x40000;
        e.page_size = 256;             /* p.2: A8-A17 */
        e.t_wc_us = 10000;             /* p.7 */
        e.t_blc_us = 150;              /* p.2, p.7 */
        e.t_load_end_us = 150;         /* p.2 */
        e.full_sector_required = true; /* p.2, p.7 note 3 */
        e.t_protected_us = 10000;      /* p.2-3 */
        e.disable_takes_data = true;   /* p.8 note 4 */
        e.t_ida_us = 10000;            /* p.10: PAUSE 10 mS */
        e.id_mask = 0x3FFFE;           /* p.10 note 2: A1-A17 = VIL */
        e.manufacturer_id = 0x1F;      /* p.4 note 4, p.10 note 5 */
        e.device_id = 0xDA;
        e.t_erase_us = 20000;          /* note p.1 */
        e.has_boot_blocks = true;      /* p.3 */
        e.boot_block_size = 0x2000;    /* p.3: the first and the last 8K bytes */
        e.t_lockout_us = 10000;        /* p.10: PAUSE 10 mS */
        e.has_vh = true;               /* p.4 note 3 */
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/09/AT29C020.pdf p.3 VCC power on delay, 5 ms (typical)";
        e.truth = at29_truth("Memory_Datasheets/09/AT29C020.pdf p.4 Operating Modes", true, false);
        e.pinout = PINOUT_AT29C020();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/09/AT29C040A.pdf: Atmel 0333H-04/02. */
inline const PageFlashSpec& at29c040a() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "AT29C040A";
        e.cite_page = "Memory_Datasheets/09/AT29C040A.pdf p.2, p.9";
        e.cite_sdp = "Memory_Datasheets/09/AT29C040A.pdf p.10";
        e.cite_id = "Memory_Datasheets/09/AT29C040A.pdf p.12";
        e.cite_erase = "Memory_Datasheets/09/AT29C040A.pdf p.3, " NOTE_0550B " p.1";
        e.cite_lockout = "Memory_Datasheets/09/AT29C040A.pdf p.12 Boot Block Lockout";
        e.cite_hw_id = "Memory_Datasheets/09/AT29C040A.pdf p.5";
        e.size = 0x80000;
        e.page_size = 256;             /* p.2: A8-A18 */
        e.t_wc_us = 10000;             /* p.9 */
        e.t_blc_us = 150;              /* p.2, p.9 */
        e.t_load_end_us = 150;         /* p.2 */
        /* p.2: bytes not loaded read FFH; p.9 note 3, p.10 note 3:
         * indeterminate. The model takes FFH. */
        e.full_sector_required = false;
        e.t_protected_us = 10000;      /* p.3 */
        e.disable_takes_data = true;   /* p.10: LOAD DATA TO PAGE (256 BYTES) */
        e.t_ida_us = 10000;            /* p.12: PAUSE 10 mS */
        e.id_mask = 0x7FFFE;           /* p.12 note 2: A1-A18 = VIL */
        e.manufacturer_id = 0x1F;      /* p.5 note 4, p.12 note 5 */
        e.device_id = 0xA4;
        e.t_erase_us = 20000;          /* note p.1 */
        e.has_boot_blocks = true;      /* p.4 */
        e.boot_block_size = 0x4000;    /* p.4: 16K bytes each */
        e.t_lockout_us = 10000;        /* p.12: PAUSE 10 mS */
        e.has_vh = true;               /* p.5 note 3 */
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/09/AT29C040A.pdf p.3 VCC power on delay, 5 ms (typical)";
        e.truth = at29_truth("Memory_Datasheets/09/AT29C040A.pdf p.5 Operating Modes", false, false);
        e.pinout = PINOUT_AT29C040A();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/09/AT29C512.pdf: Atmel 0456C-10/98. */
inline const PageFlashSpec& at29c512() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "AT29C512";
        e.cite_page = "Memory_Datasheets/09/AT29C512.pdf p.2, p.7";
        e.cite_sdp = "Memory_Datasheets/09/AT29C512.pdf p.8";
        e.cite_id = "Memory_Datasheets/09/AT29C512.pdf p.10";
        e.cite_erase = "Memory_Datasheets/09/AT29C512.pdf p.3, " NOTE_0550B " p.1";
        e.cite_hw_id = "Memory_Datasheets/09/AT29C512.pdf p.4";
        e.size = 0x10000;
        e.page_size = 128;             /* p.2: A7-A15 */
        e.t_wc_us = 10000;             /* p.7 */
        e.t_blc_us = 150;              /* p.2, p.7 */
        e.t_load_end_us = 150;         /* p.2 */
        e.full_sector_required = true; /* p.2, p.7 note 3 */
        e.t_protected_us = 10000;      /* p.3 */
        e.disable_takes_data = true;   /* p.8: LOAD DATA TO PAGE (128 BYTES) */
        e.t_ida_us = 10000;            /* p.10: PAUSE 10 mS */
        e.id_mask = 0xFFFE;            /* p.10 note 2: A1-A15 = VIL */
        e.manufacturer_id = 0x1F;      /* p.4 note 4, p.10 */
        e.device_id = 0x5D;
        e.t_erase_us = 20000;          /* note p.1 */
        e.has_vh = true;               /* p.4 note 3 */
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/09/AT29C512.pdf p.3 VCC power on delay, 5 ms (typical)";
        e.truth = at29_truth("Memory_Datasheets/09/AT29C512.pdf p.4 Operating Modes", true, false);
        e.pinout = PINOUT_AT29C512();
        return e;
    }();
    return s;
}

/* A Winbond 128 KB part with only the 6-byte product ID entry: the
 * W29C010M (Revision A1, June 1998) and the W29EE011 (Revision A12, July
 * 1999). Both files have the same pages for each function. */
inline PageFlashSpec winbond_128k(const char* part, const char* page, const char* sdp, const char* id,
                                  const char* erase, const char* hw_id, const char* abs, const char* vcc) {
    PageFlashSpec e{};
    e.part = part;
    e.cite_page = page;
    e.cite_sdp = sdp;
    e.cite_id = id;
    e.cite_erase = erase;
    e.cite_hw_id = hw_id;
    e.size = 0x20000;
    e.page_size = 128;             /* p.3: A7-A16 */
    e.t_wc_us = 10000;             /* p.11 */
    e.t_blc_us = 200;              /* p.3, p.11: TBLC max */
    e.t_load_end_us = 300;         /* p.3, p.11: TBLCO */
    e.shipped_with_sdp = true;     /* p.3 */
    e.t_protected_us = 0;          /* p.3: the write is not activated */
    e.t_ida_us = 10;               /* p.8: Pause 10 uS */
    e.alt_id_entry = true;         /* p.8: the 6-byte entry */
    e.no_short_id_entry = true;    /* p.4, p.8: no AA/55/90 */
    e.id_mask = 0x1FFFE;           /* p.5: A1-A16 = VIL */
    e.manufacturer_id = 0xDA;      /* p.4, p.8 */
    e.device_id = 0xC1;
    e.t_erase_us = 50000;          /* p.7: Pause 50 mS */
    /* p.5: VHH = 12 V, with no tolerance. As for the W29C020C, the model
     * takes +-0.5 V. p.9 rates /OE at 12.5 V and gives A9 no rating: the
     * model takes VH max. */
    e.has_vh = true;
    return e;
}

inline const PageFlashSpec& w29c010m() {
    static PageFlashSpec s = [] {
        PageFlashSpec e = winbond_128k(
            "W29C010M", "Memory_Datasheets/10/W29C010M.pdf p.3, p.11", "Memory_Datasheets/10/W29C010M.pdf p.6",
            "Memory_Datasheets/10/W29C010M.pdf p.4, p.8", "Memory_Datasheets/10/W29C010M.pdf p.7",
            "Memory_Datasheets/10/W29C010M.pdf p.5", "Memory_Datasheets/10/W29C010M.pdf p.9",
            "Memory_Datasheets/10/W29C010M.pdf p.9");
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/10/W29C010M.pdf p.9 TPU.READ, TPU.WRITE";
        e.truth = winbond_truth("Memory_Datasheets/10/W29C010M.pdf p.5 Table of Operating Modes", true);
        /* VDD (the power supply, p.2 Pin Description) is VCC. */
        e.pinout = PINOUT_W29C010M();
        return e;
    }();
    return s;
}

inline const PageFlashSpec& w29ee011() {
    static PageFlashSpec s = [] {
        PageFlashSpec e = winbond_128k(
            "W29EE011", "Memory_Datasheets/10/W29EE011.pdf p.3, p.11", "Memory_Datasheets/10/W29EE011.pdf p.6",
            "Memory_Datasheets/10/W29EE011.pdf p.4, p.8", "Memory_Datasheets/10/W29EE011.pdf p.7",
            "Memory_Datasheets/10/W29EE011.pdf p.5", "Memory_Datasheets/10/W29EE011.pdf p.9",
            "Memory_Datasheets/10/W29EE011.pdf p.9");
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/10/W29EE011.pdf p.9 TPU.READ, TPU.WRITE";
        e.truth = winbond_truth("Memory_Datasheets/10/W29EE011.pdf p.5 Table of Operating Modes", true);
        /* VDD (the power supply, p.2 Pin Description) is VCC. */
        e.pinout = PINOUT_W29EE011();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/10/W29C040.pdf: Winbond Revision A5, May 1999. */
inline const PageFlashSpec& w29c040() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "W29C040";
        e.cite_page = "Memory_Datasheets/10/W29C040.pdf p.3, p.12";
        e.cite_sdp = "Memory_Datasheets/10/W29C040.pdf p.6";
        e.cite_id = "Memory_Datasheets/10/W29C040.pdf p.8";
        e.cite_erase = "Memory_Datasheets/10/W29C040.pdf p.7";
        e.cite_lockout = "Memory_Datasheets/10/W29C040.pdf p.9";
        e.cite_hw_id = "Memory_Datasheets/10/W29C040.pdf p.5";
        e.size = 0x80000;
        e.page_size = 256;             /* p.3: A8-A18 */
        e.t_wc_us = 10000;             /* p.12 */
        /* p.12 gives TBLC max 150 uS, p.3 gives 200 uS. The model takes
         * 200 us. The file gives no TBLCO: the load ends at TBLC. */
        e.t_blc_us = 200;
        e.t_load_end_us = 200;
        e.shipped_with_sdp = true;     /* p.3 */
        e.t_protected_us = 0;          /* p.3 */
        e.t_ida_us = 10;               /* p.8: Pause 10 uS */
        e.alt_id_entry = true;         /* p.8 */
        e.id_mask = 0x7FFFE;           /* p.5: A1-A18 = VIL */
        e.manufacturer_id = 0xDA;      /* p.5, p.8 */
        e.device_id = 0x46;
        e.t_erase_us = 50000;          /* p.7: Pause 50 mS */
        e.has_boot_blocks = true;      /* p.4 */
        e.boot_block_size = 0x4000;    /* p.4: 16K */
        /* p.9 gives 3FFFFH for the last 16K. The history (p.20) says that
         * A4 changed it to 7FFFF. The model takes both. */
        e.upper_lock_alt = 0x3FFFF;
        e.t_lockout_us = 10000;        /* p.9: Pause 10 mS */
        e.has_vh = true;               /* p.5: VHH = 12 V */
        e.t_pur_us = 100;
        e.t_puw_us = 10000;
        e.cite_pu = "Memory_Datasheets/10/W29C040.pdf p.11 TPU.READ, TPU.WRITE";
        /* p.5: the table has no chip erase row. */
        e.truth = winbond_truth("Memory_Datasheets/10/W29C040.pdf p.5 Table of Operating Modes", false);
        /* p.1: "Available packages: TSOP and PLCC". No DIP. */
        e.pinout = {nullptr, 0, {}};
        return e;
    }();
    return s;
}

/* Memory_Datasheets/10/W29C512A.pdf: Winbond Revision A2, 2002-02-05. */
inline const PageFlashSpec& w29c512a() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "W29C512A";
        e.cite_page = "Memory_Datasheets/10/W29C512A.pdf p.3, p.11";
        e.cite_sdp = "Memory_Datasheets/10/W29C512A.pdf p.6";
        e.cite_id = "Memory_Datasheets/10/W29C512A.pdf p.4, p.8";
        e.cite_erase = "Memory_Datasheets/10/W29C512A.pdf p.7";
        e.cite_hw_id = "Memory_Datasheets/10/W29C512A.pdf p.5";
        e.size = 0x10000;
        e.page_size = 128;             /* p.3: A7-A15 */
        e.t_wc_us = 10000;             /* p.11 */
        e.t_blc_us = 150;              /* p.3, p.11 */
        e.t_load_end_us = 150;
        e.shipped_with_sdp = true;     /* p.3 */
        e.t_protected_us = 0;          /* p.3 */
        e.t_ida_us = 10;               /* p.8: Pause 10 uS */
        e.alt_id_entry = true;         /* p.8 */
        e.id_mask = 0xFFFE;            /* p.5: A1-A15 = VIL */
        e.manufacturer_id = 0xDA;      /* p.4, p.8 */
        e.device_id = 0xC8;
        e.t_erase_us = 50000;          /* p.7: Pause 50 mS */
        e.has_vh = true;               /* p.5: VHH = 12 V */
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/10/W29C512A.pdf p.10 TPU.READ, TPU.WRITE";
        e.truth = winbond_truth("Memory_Datasheets/10/W29C512A.pdf p.5 Table of Operating Modes", true);
        /* p.1: "Available packages: 32-pin PLCC and TSOP". No DIP. */
        e.pinout = {nullptr, 0, {}};
        return e;
    }();
    return s;
}

/* Memory_Datasheets/08/AT29C257.pdf: Atmel 0012K. PLCC only: no DIP drawing. */
inline const PageFlashSpec& at29c257() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "AT29C257";
        e.cite_page = "Memory_Datasheets/08/AT29C257.pdf p.2, p.7";
        e.cite_sdp = "Memory_Datasheets/08/AT29C257.pdf p.8";
        e.cite_id = "Memory_Datasheets/08/AT29C257.pdf p.10";
        e.cite_erase = "Memory_Datasheets/08/AT29C257.pdf p.1, p.4, " NOTE_0550B " p.1";
        e.cite_hw_id = "Memory_Datasheets/08/AT29C257.pdf p.4";
        e.cite_hv_erase = "Memory_Datasheets/08/AT29C257.pdf p.4 Operating Modes";
        e.size = 0x8000;
        e.page_size = 64;              /* p.2: A6-A14 */
        e.t_wc_us = 10000;             /* p.7 */
        e.t_blc_us = 150;              /* p.2, p.7 */
        e.t_load_end_us = 150;         /* p.2 */
        e.full_sector_required = true; /* p.2: bytes not loaded are indeterminate */
        e.t_protected_us = 10000;      /* p.2: a read for the duration of tWC */
        e.disable_takes_data = true;   /* p.8 note 4: 64 bytes after the code */
        e.t_ida_us = 10000;            /* p.10: PAUSE 10 mS */
        e.id_mask = 0x7FFE;            /* p.10 note 2: A1-A14 = VIL */
        e.manufacturer_id = 0x1F;      /* p.4 note 4, p.10 */
        e.device_id = 0xDC;
        e.t_erase_us = 10000;          /* p.1: Chip Erase Time 10 ms */
        e.has_vh = true;               /* p.4 note 3: 12.0 V +-0.5 V */
        e.hv_erase = true;             /* p.4: CE VIL, OE VH, WE VIL */
        e.t_puw_us = 5000;             /* p.3: VCC power on delay 5 ms (typical) */
        e.cite_pu = "Memory_Datasheets/08/AT29C257.pdf p.3 VCC power on delay, 5 ms (typical)";
        e.truth = at29_truth("Memory_Datasheets/08/AT29C257.pdf p.4 Operating Modes", true, true, "Write Inhibit");
        /* p.1 shows only the PLCC top view. No DIP drawing: the row bus gives the pins. */
        e.pinout = {nullptr, 0, {}};
        return e;
    }();
    return s;
}

/* Memory_Datasheets/10/W29C010.pdf: Winbond Revision A1, April 1997. */
inline const PageFlashSpec& w29c010() {
    static PageFlashSpec s = [] {
        PageFlashSpec e = winbond_128k(
            "W29C010", "Memory_Datasheets/10/W29C010.pdf p.3, p.11", "Memory_Datasheets/10/W29C010.pdf p.3, p.6",
            "Memory_Datasheets/10/W29C010.pdf p.4, p.8", "Memory_Datasheets/10/W29C010.pdf p.4, p.7",
            "Memory_Datasheets/10/W29C010.pdf p.5", "Memory_Datasheets/10/W29C010.pdf p.9",
            "Memory_Datasheets/10/W29C010.pdf p.9");
        /* p.11 gives TBLC max 150 uS, p.3 gives 200 uS. The model takes
         * 200 us (winbond_128k). */
        e.t_ida_us = 10000;            /* p.8: Pause 10 mS */
        e.no_short_id_entry = false;   /* p.8 note 5: AA/55/90 and AA/55/80/AA/55/60 */
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/10/W29C010.pdf p.10 TPU.READ, TPU.WRITE";
        e.truth = winbond_truth("Memory_Datasheets/10/W29C010.pdf p.5 Table of Operating Modes", true);
        /* VDD (the power supply, p.2 Pin Description) is VCC. */
        e.pinout = PINOUT_W29C010();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/W29C011A.pdf: Winbond Revision A1, December 1997 (preliminary). */
inline const PageFlashSpec& w29c011a() {
    static PageFlashSpec s = [] {
        PageFlashSpec e = winbond_128k(
            "W29C011A", "Memory_Datasheets/47/W29C011A.pdf p.3, p.11", "Memory_Datasheets/47/W29C011A.pdf p.6",
            "Memory_Datasheets/47/W29C011A.pdf p.8", "Memory_Datasheets/47/W29C011A.pdf p.7",
            "Memory_Datasheets/47/W29C011A.pdf p.5", "Memory_Datasheets/47/W29C011A.pdf p.9",
            "Memory_Datasheets/47/W29C011A.pdf p.9");
        e.no_sdp_disable = true;       /* p.6: the SDP page has the enable sequence only */
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/47/W29C011A.pdf p.9 TPU.READ, TPU.WRITE";
        e.truth = winbond_truth("Memory_Datasheets/47/W29C011A.pdf p.5 Table of Operating Modes", true);
        e.pinout = PINOUT_W29C011A();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/W29EE012.pdf: Winbond Revision A3, March 26 2002. */
inline const PageFlashSpec& w29ee012() {
    static PageFlashSpec s = [] {
        PageFlashSpec e = winbond_128k(
            "W29EE012", "Memory_Datasheets/47/W29EE012.pdf p.3, p.11", "Memory_Datasheets/47/W29EE012.pdf p.6",
            "Memory_Datasheets/47/W29EE012.pdf p.8", "Memory_Datasheets/47/W29EE012.pdf p.7",
            "Memory_Datasheets/47/W29EE012.pdf p.5", "Memory_Datasheets/47/W29EE012.pdf p.9",
            "Memory_Datasheets/47/W29EE012.pdf p.9");
        e.shipped_with_sdp = false;    /* p.3: shipped with the software data unprotection enabled */
        /* p.4: the chip erase completes in 50 mS. p.7 gives the codes only. */
        e.cite_erase = "Memory_Datasheets/47/W29EE012.pdf p.4, p.7";
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/47/W29EE012.pdf p.9 TPU.READ, TPU.WRITE";
        e.truth = winbond_truth("Memory_Datasheets/47/W29EE012.pdf p.5 Table of Operating Modes", true);
        e.pinout = PINOUT_W29EE012();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/W29C020.pdf: Winbond Revision A3, February 1998. */
inline const PageFlashSpec& w29c020() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "W29C020";
        e.cite_page = "Memory_Datasheets/47/W29C020.pdf p.3, p.12";
        e.cite_sdp = "Memory_Datasheets/47/W29C020.pdf p.3, p.6";
        e.cite_id = "Memory_Datasheets/47/W29C020.pdf p.8";
        e.cite_erase = "Memory_Datasheets/47/W29C020.pdf p.7";
        e.cite_lockout = "Memory_Datasheets/47/W29C020.pdf p.9";
        e.cite_hw_id = "Memory_Datasheets/47/W29C020.pdf p.5";
        e.size = 0x40000;
        e.page_size = 128;             /* p.3: A7-A17 */
        e.t_wc_us = 10000;             /* p.12 */
        /* p.12 gives TBLC 150 uS. The revision history of the same sheet raises
         * it to 200 uS. The model takes 200 uS, as W29C020C does. */
        e.t_blc_us = 200;
        e.t_load_end_us = 200;
        e.shipped_with_sdp = true;     /* p.3 */
        e.t_protected_us = 0;          /* p.3 */
        e.t_ida_us = 10;               /* p.8: Pause 10 uS */
        e.alt_id_entry = true;         /* p.8 */
        /* p.5 gives A1-A17 low, p.8 note (2) gives A1-A16. The model takes note (2), as W29C020C does. */
        e.id_mask = 0x1FFFE;
        e.manufacturer_id = 0xDA;      /* p.5, p.8 */
        e.device_id = 0x45;
        e.t_erase_us = 50000;          /* p.7: Pause 50 mS */
        e.has_boot_blocks = true;      /* p.4: two 8K blocks */
        e.boot_block_size = 0x2000;
        e.t_lockout_us = 10000;        /* p.9: Pause 10 mS in the flow */
        e.has_vh = true;               /* p.5: VHH = 12 V */
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/47/W29C020.pdf p.11 TPU.READ, TPU.WRITE";
        e.truth = winbond_truth("Memory_Datasheets/47/W29C020.pdf p.5 Table of Operating Modes", true);
        e.pinout = PINOUT_W29C020();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/W29C022.pdf: Winbond Revision A3, March 26 2002. */
inline const PageFlashSpec& w29c022() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "W29C022";
        e.cite_page = "Memory_Datasheets/47/W29C022.pdf p.3, p.12";
        e.cite_sdp = "Memory_Datasheets/47/W29C022.pdf p.3, p.6";
        e.cite_id = "Memory_Datasheets/47/W29C022.pdf p.8";
        e.cite_erase = "Memory_Datasheets/47/W29C022.pdf p.1, p.7";
        e.cite_lockout = "Memory_Datasheets/47/W29C022.pdf p.9";
        e.cite_hw_id = "Memory_Datasheets/47/W29C022.pdf p.5";
        e.size = 0x40000;
        e.page_size = 128;             /* p.3: A7-A17 */
        e.t_wc_us = 10000;             /* p.12 */
        /* p.12 gives TBLC 150 uS. The revision history of the same sheet raises
         * it to 200 uS. The model takes 200 uS, as W29C020C does. */
        e.t_blc_us = 200;
        e.t_load_end_us = 200;
        e.shipped_with_sdp = false;    /* p.3: shipped with the software data unprotection enabled */
        e.t_protected_us = 0;          /* p.3 */
        e.t_ida_us = 10000;            /* p.8: Pause 10 mS */
        e.alt_id_entry = true;         /* p.8 */
        /* p.5 gives A1-A17 low, p.8 note (2) gives A1-A16. The model takes note (2), as W29C020C does. */
        e.id_mask = 0x1FFFE;
        e.manufacturer_id = 0xDA;      /* p.5, p.8 */
        e.device_id = 0x45;
        e.t_erase_us = 50000;          /* p.1: fast chip-erase operation 50 mS; p.7 gives the codes only */
        e.has_boot_blocks = true;      /* p.4: two 8K blocks */
        e.boot_block_size = 0x2000;
        e.t_lockout_us = 10000;        /* p.9: Pause 10 mS */
        e.has_vh = true;               /* p.5: VHH = 12 V */
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/47/W29C022.pdf p.11 TPU.READ, TPU.WRITE";
        e.truth = winbond_truth("Memory_Datasheets/47/W29C022.pdf p.5 Table of Operating Modes", true);
        e.pinout = PINOUT_W29C022();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/W29C042.pdf: Winbond Revision A2. */
inline const PageFlashSpec& w29c042() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "W29C042";
        e.cite_page = "Memory_Datasheets/47/W29C042.pdf p.3, p.13";
        e.cite_sdp = "Memory_Datasheets/47/W29C042.pdf p.3, p.6";
        e.cite_id = "Memory_Datasheets/47/W29C042.pdf p.8";
        e.cite_erase = "Memory_Datasheets/47/W29C042.pdf p.1, p.7";
        e.cite_lockout = "Memory_Datasheets/47/W29C042.pdf p.9";
        e.cite_hw_id = "Memory_Datasheets/47/W29C042.pdf p.5";
        e.size = 0x80000;
        e.page_size = 256;             /* p.3: 256 bytes per page */
        e.t_wc_us = 10000;             /* p.13 */
        e.t_blc_us = 200;              /* p.3, p.13 */
        e.t_load_end_us = 200;
        e.shipped_with_sdp = true;     /* p.3 */
        e.t_protected_us = 0;          /* p.3 */
        e.t_ida_us = 10;               /* p.8: Pause 10 uS */
        e.alt_id_entry = true;         /* p.8 */
        e.id_mask = 0x7FFFE;           /* p.5: A1-A18 = VIL */
        e.manufacturer_id = 0xDA;
        e.device_id = 0x46;
        e.t_erase_us = 50000;          /* p.1: fast chip-erase operation 50 mS; p.7 gives the codes only */
        e.has_boot_blocks = true;      /* p.4: two 16K blocks */
        e.boot_block_size = 0x4000;
        /* p.9 locks the last 16K at 7FFFFH. The model has no second address. */
        e.upper_lock_alt = 0;
        e.t_lockout_us = 10000;        /* p.9: Pause 10 mS */
        e.has_vh = true;               /* p.5: VHH = 12 V */
        e.t_pur_us = 100;
        e.t_puw_us = 10000;            /* p.12: TPU.WRITE 10 mS */
        e.cite_pu = "Memory_Datasheets/47/W29C042.pdf p.12 TPU.READ, TPU.WRITE";
        /* The table of operating modes has no chip erase row (p.5). */
        e.truth = winbond_truth("Memory_Datasheets/47/W29C042.pdf p.5 Table of Operating Modes", false);
        /* p.2: DIP32, pin 1 is A18. */
        e.pinout = PINOUT_W29C042();
        return e;
    }();
    return s;
}

inline const PageFlashSpec& w29ee512() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "W29EE512";
        e.cite_page = "Memory_Datasheets/47/W29EE512.pdf p.3, p.11";
        e.cite_sdp = "Memory_Datasheets/47/W29EE512.pdf p.6";
        e.cite_id = "Memory_Datasheets/47/W29EE512.pdf p.5, p.8";
        e.cite_erase = "Memory_Datasheets/47/W29EE512.pdf p.7";
        e.cite_hw_id = "Memory_Datasheets/47/W29EE512.pdf p.5";
        e.size = 0x10000;
        e.page_size = 128;             /* p.3: A7-A15 */
        e.t_wc_us = 10000;             /* p.11 */
        e.t_blc_us = 150;              /* p.3, p.11 */
        e.t_load_end_us = 150;
        e.shipped_with_sdp = true;     /* p.3 */
        e.t_protected_us = 0;          /* p.3 */
        e.t_ida_us = 10;               /* p.8: Pause 10 uS */
        e.alt_id_entry = true;         /* p.8 */
        e.id_mask = 0xFFFE;            /* p.5: A1-A15 = VIL */
        e.manufacturer_id = 0xDA;      /* p.4, p.8 */
        e.device_id = 0xC8;
        e.t_erase_us = 50000;          /* p.7: Pause 50 mS */
        e.has_vh = true;               /* p.5: VHH = 12 V */
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/47/W29EE512.pdf p.10 TPU.READ, TPU.WRITE";
        e.truth = winbond_truth("Memory_Datasheets/47/W29EE512.pdf p.5 Table of Operating Modes", true);
        /* p.1: "Available packages: 32-pin PLCC and TSOP". No DIP: the row bus gives the pins. */
        e.pinout = {nullptr, 0, {}};
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/SST29EE020.pdf: SST 307 S71062-06-000 (SST29EE020) / 301 S71060-06-000 (SST29EE512), 6/01. */
inline const PageFlashSpec& sst29ee020() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "SST29EE020";
        e.cite_page = "Memory_Datasheets/47/SST29EE020.pdf p.2 Write, p.11 Table 13";
        e.cite_sdp = "Memory_Datasheets/47/SST29EE020.pdf p.3, p.20 Figure 17";
        e.cite_id = "Memory_Datasheets/47/SST29EE020.pdf p.6 Table 4, p.11 Table 13";
        e.cite_erase = "Memory_Datasheets/47/SST29EE020.pdf p.3, p.11 Table 13";
        e.size = 0x40000;
        e.page_size = 128;             /* p.2: A7-A17 */
        e.t_wc_us = 10000;             /* p.11 Table 13 */
        e.t_blc_us = 100;              /* p.2, p.11: TBLC max */
        e.t_load_end_us = 200;         /* p.2, p.11: TBLCO */
        e.page_from_last_byte = true;  /* p.2 */
        e.polls_during_load = true;    /* p.2: during the write operation (load and cycle) */
        e.t_protected_us = 300;        /* p.3: "non-accessible state for ~300 us" */
        e.t_ida_us = 10;               /* p.11 Table 13 TIDA, p.21 Figure 18 */
        e.alt_id_entry = true;         /* p.6 Table 4 note 3 */
        e.id_mask = 0x7FFE;            /* p.6 Table 4 note 1: A14-A1 = 0 */
        e.manufacturer_id = 0xBF;      /* p.4 Table 1 */
        e.device_id = 0x10;
        e.t_erase_us = 20000;          /* p.11 Table 13 TSCE */
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/47/SST29EE020.pdf p.9 TPU-READ, TPU-WRITE";
        /* p.6 Table 3. DQ of the two Write Inhibit rows is "High Z/ DOUT":
         * WRITE_INHIBIT. The last four rows have the pin levels of one
         * write cycle: each row is one bus cycle of a Table 4 code. The ID
         * read after the entry code is not in the check. */
        e.truth = {"Memory_Datasheets/47/SST29EE020.pdf p.6 Table 3 Operation Modes Selection",
                   {
                       {"Read", T::L, T::L, T::H, T::X, T::X, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                       {"Page-Write", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                       {"Standby", T::H, T::X, T::X, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                       {"Write Inhibit", T::X, T::L, T::X, T::X, T::X, T::X, T::X, T::X, Mode::WRITE_INHIBIT,
                        Pulse::NONE},
                       {"Write Inhibit", T::X, T::X, T::H, T::X, T::X, T::X, T::X, T::X, Mode::WRITE_INHIBIT,
                        Pulse::NONE},
                       {"Software Chip-Erase", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE,
                        Pulse::NONE},
                       {"Product Identification Software Mode", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X,
                        Mode::WRITE, Pulse::NONE},
                       {"SDP Enable Mode", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                       {"SDP Disable Mode", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                   }};
        /* VDD (the power supply, p.5 Table 2) is VCC, VSS is GND. */
        e.pinout = PINOUT_SST29EE020();
        return e;
    }();
    return s;
}

/* Memory_Datasheets/47/SST29EE512.pdf: SST 301 S71060-06-000, 6/01. */
inline const PageFlashSpec& sst29ee512() {
    static PageFlashSpec s = [] {
        PageFlashSpec e{};
        e.part = "SST29EE512";
        e.cite_page = "Memory_Datasheets/47/SST29EE512.pdf p.2 Write, p.11 Table 13";
        e.cite_sdp = "Memory_Datasheets/47/SST29EE512.pdf p.3, p.20 Figure 17";
        e.cite_id = "Memory_Datasheets/47/SST29EE512.pdf p.6 Table 4, p.11 Table 13";
        e.cite_erase = "Memory_Datasheets/47/SST29EE512.pdf p.3, p.11 Table 13";
        e.size = 0x10000;
        e.page_size = 128;             /* p.2: A7-A15 */
        e.t_wc_us = 10000;             /* p.11 Table 13 */
        e.t_blc_us = 100;              /* p.2, p.11: TBLC max */
        e.t_load_end_us = 200;         /* p.2, p.11: TBLCO */
        e.page_from_last_byte = true;  /* p.2 */
        e.polls_during_load = true;    /* p.2: during the write operation (load and cycle) */
        e.t_protected_us = 300;        /* p.3: "non-accessible state for ~300 us" */
        e.t_ida_us = 10;               /* p.11 Table 13 TIDA, p.21 Figure 18 */
        e.alt_id_entry = true;         /* p.6 Table 4 note 3 */
        e.id_mask = 0x7FFE;            /* p.6 Table 4 note 1: A14-A1 = 0 */
        e.manufacturer_id = 0xBF;      /* p.4 Table 1 */
        e.device_id = 0x5D;
        e.t_erase_us = 20000;          /* p.11 Table 13 TSCE */
        e.t_pur_us = 100;
        e.t_puw_us = 5000;
        e.cite_pu = "Memory_Datasheets/47/SST29EE512.pdf p.9 TPU-READ, TPU-WRITE";
        /* p.6 Table 3. DQ of the two Write Inhibit rows is "High Z/ DOUT":
         * WRITE_INHIBIT. The last four rows have the pin levels of one
         * write cycle: each row is one bus cycle of a Table 4 code. The ID
         * read after the entry code is not in the check. */
        e.truth = {"Memory_Datasheets/47/SST29EE512.pdf p.6 Table 3 Operation Modes Selection",
                   {
                       {"Read", T::L, T::L, T::H, T::X, T::X, T::X, T::X, T::X, Mode::READ, Pulse::NONE},
                       {"Page-Write", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                       {"Standby", T::H, T::X, T::X, T::X, T::X, T::X, T::X, T::X, Mode::STANDBY, Pulse::NONE},
                       {"Write Inhibit", T::X, T::L, T::X, T::X, T::X, T::X, T::X, T::X, Mode::WRITE_INHIBIT,
                        Pulse::NONE},
                       {"Write Inhibit", T::X, T::X, T::H, T::X, T::X, T::X, T::X, T::X, Mode::WRITE_INHIBIT,
                        Pulse::NONE},
                       {"Software Chip-Erase", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE,
                        Pulse::NONE},
                       {"Product Identification Software Mode", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X,
                        Mode::WRITE, Pulse::NONE},
                       {"SDP Enable Mode", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                       {"SDP Disable Mode", T::L, T::H, T::L, T::X, T::X, T::X, T::X, T::X, Mode::WRITE, Pulse::NONE},
                   }};
        /* VDD (the power supply, p.5 Table 2) is VCC, VSS is GND. */
        e.pinout = PINOUT_SST29EE512();
        return e;
    }();
    return s;
}


}  // namespace ds
