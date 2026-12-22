# Datasheet-cited test suites (`test_ds_*`)

These suites test each programming protocol against the datasheet of a real
part. A suite runs the real firmware handler. A behavioral model of the part
receives the pin levels and checks them. The model is written from the
datasheet: the mode table, the command table, the flow charts, and the DC and
AC tables.

Each test names its source (file, PDF page, table or figure) in a comment and
in its assertion messages. The PDFs are in `firestarter_app/datasheets/`.
A citation with a file name only is a file in that folder. A citation such as
`Memory_Datasheets/27/TMS2516.pdf` is a path below that folder.
Page numbers are PDF page numbers, not the page numbers printed on the sheet.

## Three rules

1. **A datasheet rule is a hard rule.** A test never accepts behavior that the
   datasheet does not allow. Do not change a model or a test to match the
   firmware. If a test is wrong against its datasheet, correct the test and
   cite the page.
2. **A model is complete.** A model implements every function of its part, and
   what the part does with an input that the datasheet does not allow. This
   includes functions that the firmware does not use yet (for example the
   M27C512 margin mode, the W27C512 erase inhibit and the identifier of each
   part).
3. **The datasheets are the only ground truth.** A test, a model and the
   socket take no value from the firmware under test. They take no result
   from a bench run or a `dev test`, and it is not important which parts
   were tested on hardware. The socket takes the shield from its schematics
   in `document/` and from the KiCad files of each revision (see "Shield
   revisions"), the bus line of each socket pin from the host pin-map
   contract (`pin_conversions` in `firestarter_app`), and the jumpers from
   the host jumper rules (`jumper_table.py`). Each part has its jumpers set
   as those rules say.

## Known failures

A test that the system fails is a known failure. Its assertions stay strict.
Each known failure has an issue in `henols/firestarter`, and its first line is
`DS_KNOWN_FAILURE("#NNN", "reason")` (`_shared/ds_harness.h`). The part
tables of `test_ds_flash_nor_unlock` and `test_ds_sram` have a list
(`kNorKnown`, `kSramKnown`) instead: each
entry gives the part, the operation, the issues, the rule keys and the
reason. The suite skips the test of that entry in the same way, and the
entry also makes its guard. A switch controls these tests:

| Command | `DS_KNOWN_FAILURES` | Known failures |
|---|---|---|
| `pio test -e native` (CI and release CI) | 0 (default) | Reported as `IGNORED`, with the issue and the reason. The run passes. |
| `pio test -e native_ds_strict` | 1 | Run, and fail until the fix. |
| `pio test -e native_ds_rev01` (CI) | 0 (default) | The suites on a Rev 0/1 shield. Reported as `IGNORED`. |
| `PLATFORMIO_BUILD_FLAGS=-DDS_KNOWN_FAILURES=1 pio test -e native_ds_rev01` | 1 | Run on a Rev 0/1 shield, and fail until the fix. |

So a release is possible while a protocol is broken, and the work on the
firmware continues. `build.yml` runs `native_ds_strict` and the strict Rev
0/1 run as informational steps that do not fail the job. `release.yml` does
not run them.

Some known failures occur on one shield revision only:

- `DS_KNOWN_FAILURE_ON(DS_REV2, "#NNN", "reason")` skips the test on a Rev
  2.x build only. Use it for a defect that software can fix. A limit that
  only a shield change can remove is a warning (see "Warnings"). On a Rev 0/1 build the test runs as a normal test.
- `DS_ON_REV2("#NNN")` adds an issue to the list of a `DS_KNOWN_FAILURE` on
  a Rev 2.x build only.
- The `shields` field of a `kSramKnown` entry (`DS_REV2`, `DS_REV01`, 0 for
  every shield) does the same in the SRAM part table. The first entry that
  matches wins.

### Guard tests

A skipped test cannot see a regression. So each known-failure scenario also
has a guard test (`..._breaks_only_tracked_rules`) that runs in every CI. The
guard runs the same scenario and asserts:

- the parts that the firmware does correctly (for example 25 pulses and then
  `MAX_PULSES`, and the regulator off after the failure), and
- that each FIRMWARE violation has a rule key that the issue tracks
  (`DS_ASSERT_ONLY_TRACKED_VIOLATIONS`). A new violation fails the guard.

The guard does not replace the strict test.

The guards of #302 and #303 (the chip VCC on Rev 2.x) in `test_ds_eeprom28c`
and `test_ds_flash_5v_page` run the scenario again without the supply
defect: the part has no power-up time, and a 24-pin row also drives bus line
13 high. Then they make every assertion of the strict test. So a guard shows
that the firmware does all other steps correctly. The SRAM guards of these
issues check the rule keys `vcc_off` and `tREC`.

### To fix a known failure

1. Fix the firmware (or the database row, or the shield).
2. Run `pio test -e native_ds_strict` and make sure that the test passes.
3. Remove the `DS_KNOWN_FAILURE` line (or the `kNorKnown` entry) and the row
   in the table below. Remove the rule keys of the issue from the guard.
   Close the issue.

Do not add `DS_KNOWN_FAILURE` to a test that passes. A new known failure
needs an issue and a row in this table. A HARDWARE rule is not a known
failure: it is a warning (see "Warnings" below). Each known failure must
have a FIRMWARE cause, that is, a defect that the firmware or the host
database can fix.

| Issue | Tests | Datasheet | Divergence |
|---|---|---|---|
| [#250](https://github.com/henols/firestarter/issues/250) | `test_m27c512_write_with_presto_iib`, `test_m27c512_byte_that_needs_three_pulses_programs`, `test_m27c512_byte_that_never_programs_fails_after_25_pulses`, `test_m27c801_write` | M27C512.pdf p.7 Figure 4, p.14 Table 12, `Memory_Datasheets/23/M27C801.pdf` p.9 Figure 8, p.7 Table 10 | PRESTO IIB sets MARGIN MODE before the first pulse and resets it before the final check. The firmware never sets it. |
| [#251](https://github.com/henols/firestarter/issues/251) | the M27C512 writes, `test_m27c1001_write_with_presto_ii`, `test_2764a_write_with_inteligent_programming`, `test_m2732a_write`, `test_nmc27c32b_write`, `test_am2732b_write`, `test_m27c256b_write`, `test_m27c801_write`, `test_mx27c1000a_write`, `test_mx27c4000a_write`, `test_<part>_write_at_21v_breaks_only_tracked_rules` of `2764`, `27128`, `upd2764`. Also `test_<part>_write` and `test_<part>_write_in_page_7` of `27011`, `at27c011`, `test_<part>_write` of `sst27sf256`-`020`, and `test_<part>_write_at_12v75_breaks_only_tracked_rules` of `mx26c1000`, `mx26c4000` (the SST27SF parts also key `tAH`) | `Memory_Datasheets/19/27011.pdf` p.11, `Memory_Datasheets/19/AT27C011.pdf` p.6, `Memory_Datasheets/22/SST27SF256-512-010-020.pdf` p.11, `Memory_Datasheets/25/MX26C1000A.pdf` p.10, `Memory_Datasheets/25/MX26C4000B.pdf` p.13. Also `Memory_Datasheets/18/M27C256B.pdf` p.18 Table 11, `Memory_Datasheets/23/M27C801.pdf` p.8 Table 11, `Memory_Datasheets/26/MX27C1000A.pdf` p.7, `Memory_Datasheets/21/2764.pdf` p.8, M27C512.pdf p.16 Table 13, M27C1001.pdf p.17 Table 11, 2764A.pdf p.8, `Memory_Datasheets/30/M2732A.pdf` p.6, `Memory_Datasheets/30/NMC27C32B.pdf` p.5, `Memory_Datasheets/29/AM2716B-AM2732B.pdf` p.12 | tDH and tVR are 2 us. The next latch write changes the data pins 1 us after the pulse, and no delay guarantees 2 us. The SST27SF parts have tAH and tDH 1 us. The firmware changes the address and the data pins less than 1 us after the pulse. |
| [#252](https://github.com/henols/firestarter/issues/252) | `test_m27c1001_write_with_presto_ii`, `test_2764a_write_with_inteligent_programming`, key `verify_mode` only: `test_<part>_write` of `am27c256`, `m27c256b`, `am27c128`, `am27c64`, `am27c020`, `mx27c1000a`, `mx27c4000a`, both keys: the 21 V guards of `2764`, `27128`, `upd2764`. Both keys also: `test_<part>_write` and `test_<part>_write_in_page_7` of `27011`, `at27c011`, `test_<part>_write` and `test_<part>_erase` of `sst27sf010`, `sst27sf020`. Key `verify_mode` only: `test_<part>_write_at_12v75_breaks_only_tracked_rules` of `mx26c1000`, `mx26c4000` | M27C1001.pdf p.9, p.10, p.17 Table 11, 2764A.pdf p.5, p.8, p.9, the verify row of each part in `Memory_Datasheets/18`, `19`, `20`, `21`, `22`, `24`, `25`, `26` | The pulse must be on /PGM with /CE already low (2 us). The firmware holds /PGM low and pulses /CE, so no byte programs. The verify needs VPP at the program level, the firmware switches VPP off. The 2764A also needs a 3X ms overprogram pulse (#289). The AMD and Macronix /PGM parts accept the pulse on /CE with PGM# low, because the program row is CE# and PGM# at VIL. So they break only `verify_mode`. The 27011, the AT27C011 and the SST27SF010/020 need the pulse on /PGM (tCES 2 us or 1 us). On the SST27SF010/020 the erase pulse is on /PGM too, so the erase does not erase. The MX26C parts break only `verify_mode`. |
| [#253](https://github.com/henols/firestarter/issues/253) | `test_m27c512_check_chip_id`, `test_m27c1001_check_chip_id`, and `test_<part>_check_chip_id` of `am27c256`, `m27c256b`, `m27c256b_2`, `am27c128`, `am27c64`, `2764`, `am27c080`, `m27c801`, `am27c020`, `mx27c1000a`, `mx27c4000a`, `27011`, `at27c011` | M27C512.pdf p.8 2.9, M27C1001.pdf p.10 2.9, the identifier page of each part | A9 must be at VID 11.5-12.5 V. No row has `chip_id_mv`, so A9 gets the write VPP of 13 V. The 2764 row has 18 V (#290), above the A9 absolute maximum of 13.5 V (key `a9_abs`). |
| [#255](https://github.com/henols/firestarter/issues/255) | `test_w27c512_electrical_erase`, `test_<part>_erase` of `sst27sf256`-`020`, `mx26c1000`, `mx26c4000` (keys `erase_verify`, `erase_verify_mode`), the SST27SF writes, the MX26C 12.75 V write guards | W27C512.pdf p.2, p.12, `Memory_Datasheets/22/SST27SF256-512-010-020.pdf` p.7, p.20-22, `Memory_Datasheets/25/MX26C1000A.pdf` p.6, `Memory_Datasheets/25/MX26C4000B.pdf` p.7 | The data pins must be high during the erase pulse, and an erase verify reads every byte. The firmware leaves the control-latch byte on the bus and does not verify. Smart Erase also gives a pulse only after a failed verify, and ends with a compare of all bytes to FF at 5 V. The SST27SF and MX26C erases also end with a read of every byte (the MX26C parts in the erase verify mode). The waveform of their erase pulse is #297. |
| [#268](https://github.com/henols/firestarter/issues/268) | `test_w27c512_electrical_erase`, `test_w27c512_erase_at_the_datasheet_vcc` | W27C512.pdf p.3, p.4 | The erase needs VPE 14 V on OE/VPP and A9. No row has `erase_mv`, so the host shows the VPP 12 V for the erase, and at 12 V CE low selects no mode. |
| [#256](https://github.com/henols/firestarter/issues/256) | `test_2716_write_with_one_50_ms_active_high_pulse`, `test_tms2516_write`, `test_am2716_write`, `test_mbm2716_write`, `test_nmc27c16_write`, `test_nmc27c16b_write`, `test_am2716b_write` | 2716.pdf p.2, p.6, and the parts in `Memory_Datasheets/27` and `29` | The program pulse is CE high (PD/PGM high on the TMS2516). CE low is "program inhibit". The firmware pulses CE low for 500 us, so the part programs in the short CE-high gaps. |
| [#257](https://github.com/henols/firestarter/issues/257) | `test_2732a_write_with_one_50_ms_pulse`, `test_m2732a_write` | 2732A.pdf p.2, p.4, p.6, and `Memory_Datasheets/30/M2732A.pdf` p.6 | VPP 21 V and one 20-55 ms pulse (M2732A: 45-55 ms). The Intel row gives VPP 25 V (abs max 22 V) and 500 us. The ST row gives 21 V and 500 us. |
| [#270](https://github.com/henols/firestarter/issues/270) | `test_am2716_write`, `test_mbm2716_write`, `test_nmc27c16_write`, `test_etc2732_write`, `test_mbm2732_write`, `test_tms2732a_write`, `test_nmc27c32b_nsc_write`, `test_nmc27c32b_write`, `test_am2732b_write`, and the pulse of `test_nmc27c16b_write`, `test_am2716b_write` | the parts in `Memory_Datasheets/29` and `30` | The row VPP or pulse width is not the datasheet value. At 18 V or 12 V the pulse pins select no mode, and the part programs nothing. |
| [#271](https://github.com/henols/firestarter/issues/271) | `test_nmc27c16b_write`, `test_am2716b_write`, `test_nmc27c32b_write`, `test_nmc27c32b_nsc_write`, `test_am2732b_write` | `Memory_Datasheets/29/NMC27C16B.pdf` p.6-7, `Memory_Datasheets/29/AM2716B-AM2732B.pdf` p.5, p.11, `Memory_Datasheets/30/NMC27C32B.pdf` p.6-7 | A fast algorithm: at most 25 (National) or 15 (AMD) pulses, the AMD overprogram pulse, and a verify of all bytes at VCC 5 V. Protocol 0x0B has no pulse limit for these parts, no overprogram pulse and no final check. |
| [#265](https://github.com/henols/firestarter/issues/265) | `test_am29f040b_chip_erase_that_takes_the_datasheet_maximum_succeeds`, `test_hy29f040a_sector_erase_that_takes_the_datasheet_maximum_succeeds` (guards: `test_am29f040b_slow_chip_erase_breaks_only_tracked_rules`, `test_hy29f040a_slow_sector_erase_breaks_only_tracked_rules`, key `command_during_erase`) | AM29F040B.pdf p.25, HY29F040A.pdf p.9-10, p.36 | Erase max is 64 s and 15 s. The firmware stops at 9 s (`FLASH_ERASE_TIMEOUT_MS`). After the timeout the firmware sends AA/55/F0. The HY29F040A takes a command in a running sector erase as a reset, and the data of the sectors is then not defined. |
| [#265](https://github.com/henols/firestarter/issues/265) (part table) | the part table of `test_ds_flash_nor_unlock`: `test_<part>_slow_chip_erase` of 30 parts, `test_<part>_sector_erase` of 10 parts and `test_<part>_chip_erase` of 5 parts. `kNorKnown` lists them (guards `..._breaks_only_tracked_rules`, key `reset_wait` on the M29F002 and M29F040B) | the erase maximum of each part (see the issue) | The maximum is 10 s to 64 s. The firmware stops at 9 s. On the M29F002 and M29F040B it then reads 3 us after the reset, and a reset that ends an erase needs 10 us. |
| [#279](https://github.com/henols/firestarter/issues/279) | every operation of `am29f002bt`, `at49f002`, `at49f002t`, `at49f002a`, `at49f002at`, `w49f002u`, `a29002t`, `a29002u`, `as29f002t`, `as29f002b`, `hy29f002t`, `m29f002t`, `m29f002b`, `mbm29f002t`, `mbm29f002b`, `mx29f002t`, `mx29f002b`, `mx29f022t`, `mx29f022b` (guards `..._breaks_only_tracked_rules`, key `reset_low`) | AM29F002B.pdf p.10, `Memory_Datasheets/12/AT49F002A.pdf` p.4, `Memory_Datasheets/13/W49F002U.pdf` p.3, and the /RESET page of each part | Pin 1 is /RESET. A low level stops the part and sets the outputs to high impedance. For a 256 KB row the host drives A0-A17 only, so pin 1 stays low. The erase then reports success, because the poll reads FFh. |
| [#280](https://github.com/henols/firestarter/issues/280) | every operation of `sst29sf512`, `sst29sf010`, `sst29sf020`, `sst29sf040`, `a29002t`, `a29002u`, `a290021t`, `a290021u`, `a29010`, `a29512` (guards `..._breaks_only_tracked_rules`, no key) | `Memory_Datasheets/14/SST29SF512-010-020-040.pdf` p.7, `Memory_Datasheets/16/A29002.pdf` p.11 note 4, `Memory_Datasheets/17/A29010.pdf` p.11 note 4 | The parts decode 555h/2AAh on A14-A0 (SST) or A11-A0 (AMIC). The firmware sends 5555h/2AAAh, and the part sees no command. |
| [#281](https://github.com/henols/firestarter/issues/281) | `test_<part>_sector_erase` of `sst29sf512`, `sst29sf010`, `sst29sf020`, `sst29sf040`, `w39f010`, `at49f040` (guards `..._breaks_only_tracked_rules`, key `no_sector_erase`) | `Memory_Datasheets/14/SST29SF512-010-020-040.pdf` p.7, `Memory_Datasheets/17/W39F010.pdf` p.8, p.10, `Memory_Datasheets/12/AT49F040.pdf` p.3 | The sector erase is SAX/20h (SST29SF) or PA/50h (W39F010). The AT49F040 has no sector erase. The firmware sends SA/30h. |
| [#282](https://github.com/henols/firestarter/issues/282) | `test_en29f010_chip_id`, `test_en29f512_chip_id`, `test_en29f040_chip_id` (guards `..._breaks_only_tracked_rules`, no key) | `Memory_Datasheets/17/EN29F010.pdf` p.5 and the same page of the EN29F512 and EN29F040 | The Eon code 1Ch is at 100h, and 000h gives 7Fh. The rows have the chip ID 0x0000, and the firmware reads at 0 and 1. |
| [#283](https://github.com/henols/firestarter/issues/283) | `test_<part>_lock_status` of the AT49F002 and AT49F002A parts, `at49f040`, `w49f002u`, `sst29sf512`-`040`, `f49b002ua`, `pm29f002t`, `pm39f010`-`040`, `s29c51002t`, `v29c51002t`, `w39f010` (guards `..._breaks_only_tracked_rules`, key `id_address`) | the lock status page of each part (see the issue) | The firmware reads 00002h and compares the whole byte to 01h. A top boot part has its status at 3C002h. Some parts have no lock status read. Some parts define only DQ0 (or DQ0 and DQ1). |
| [#284](https://github.com/henols/firestarter/issues/284) | `test_w39f010_chip_id`, `test_w39f010_lock_status`, `test_w49f002u_chip_id`, `test_w49f002u_lock_status` (guards `..._breaks_only_tracked_rules`, key `id_pause`) | `Memory_Datasheets/17/W39F010.pdf` p.13, `Memory_Datasheets/13/W49F002U.pdf` p.10 | A 10 us pause after the product ID entry and exit. The firmware reads after about 7 us. #260 is the same defect in protocol 0x05. |
| [#285](https://github.com/henols/firestarter/issues/285) | `test_<part>_write_read` and `test_<part>_ram_test` of `m48t02`, `m48t12`, `m48t08`, `m48t18`, `m48t59`, `m48t59y`, `m48t128y`, `m48t512y` (guards `..._breaks_only_tracked_rules`, key `clock_reserved_bit`) | `Memory_Datasheets/39/M48T02.pdf` p.12, and Table 11 of each part | The top 8 bytes (16 on the M48T59) are the TIMEKEEPER registers. The row size includes them, so the write and the RAM test put pattern bytes there. The pattern sets bits that must be 0, stops or starts the clock, and the bytes do not read back. |
| [#286](https://github.com/henols/firestarter/issues/286) | `test_m48t59_write_read`, `test_m48t59_ram_test`, `test_m48t59y_write_read`, `test_m48t59y_ram_test` (guards, keys `clock_reserved_bit` with #285, `open_drain_driven`) | `Memory_Datasheets/39/M48T59.pdf` p.2, p.12 | `DIP28_6264` holds pin 26 high. On the M48T59, pin 26 is /IRQ/FT, an open-drain output that needs a pull-up resistor. |
| [#287](https://github.com/henols/firestarter/issues/287) | `test_hm628128d_ram_test` (guard, no key) | `Memory_Datasheets/03/HM628128D.pdf` p.3, p.5, p.8 | Pin 30 is CS2 (active high). The `628128` row does not drive bus line 20, so the part is never selected and reads FFh. |
| [#288](https://github.com/henols/firestarter/issues/288) | `test_fm1208_write_read`, `test_fm1208_ram_test` (guards, key `dynamic_refresh`) | `Memory_Datasheets/40/FM1208.pdf` p.1-3, p.7-8 | The row gives 2048 bytes. The part is 512 x 8, and pin 22 (A9 on `DIP24_6116`) is D/NV. The writes above 1FFh wrap, and half of them go to the dynamic store, which needs a refresh every 1 ms. |
| [#289](https://github.com/henols/firestarter/issues/289) | `test_2764_write_at_21v_breaks_only_tracked_rules`, `test_27128_write_at_21v_breaks_only_tracked_rules`, `test_upd2764_write_at_21v_breaks_only_tracked_rules` (keys `max_pulses`, `tOPW`, `overprogram`), `test_at27c011_write`, `test_at27c011_write_in_page_7` (key `max_pulses`), `test_mx26c1000_write_at_12v75_breaks_only_tracked_rules` (key `overprogram`) | `Memory_Datasheets/21/2764.pdf` p.7 Figure 3, p.8, `Memory_Datasheets/21/27128.pdf` p.7, p.8, `Memory_Datasheets/21/UPD2764.pdf` p.3, `Memory_Datasheets/19/AT27C011.pdf` p.7, `Memory_Datasheets/25/MX26C1000A.pdf` p.2, p.4 | At most 15 pulses of 1 ms, and a 4X ms overprogram pulse after a good verify. After 15 pulses, one 60 ms pulse and a verify. Protocol 0x07 gives 25 pulses (`eprom_rows.toml`) of the database width and no overprogram pulse. The AT27C011 algorithm gives at most 11 pulses. At VCC 5 V the MX26C1000A uses the On-Board algorithm, which ends with one 25 us overprogram pulse. |
| [#290](https://github.com/henols/firestarter/issues/290) | `test_2764_write`, `test_27128_write`, `test_upd2764_write` (guards, key `mode`), `test_2764_check_chip_id`, `test_m27c256b_2_check_chip_id` (guards, no key) | `Memory_Datasheets/21/2764.pdf` p.4, p.6, p.10, `Memory_Datasheets/21/UPD2764.pdf` p.1, p.2, `Memory_Datasheets/18/M27C256B.pdf` p.11 Table 3 | VPP 21 V. The rows give 18 V, and at 18 V the /PGM pulse selects no mode. The 2764 row has the chip ID 8908h (the datasheet gives 89h 02h). The M27C256B(2) row has 158Ch (the datasheet gives 20h 8Dh). |
| [#291](https://github.com/henols/firestarter/issues/291) | `test_am27c256_write`, `test_m27c256b_write`, `test_mx27c4000a_write` (guards, key `bus_contention`), `test_mx26c4000_write_at_12v75_breaks_only_tracked_rules` | `Memory_Datasheets/18/AM27C256.pdf` p.6, `Memory_Datasheets/18/M27C256B.pdf` p.11 Table 2, `Memory_Datasheets/26/MX27C4000A.pdf` p.3, `Memory_Datasheets/25/MX26C4000B.pdf` p.5 | The program verify row is /CE at VIH, /OE at VIL and VPP on: the outputs are on. The firmware switches VPP on with /OE low while the shield drives D0-D7, for about 1 ms. |
| [#293](https://github.com/henols/firestarter/issues/293) | `test_mx27c1000a_write`, `test_mx27c4000a_write`, `test_mx26c1000_write`, `test_mx26c4000_write` (guards, key `vpp_level`), `test_<part>_write_at_12v75_breaks_only_tracked_rules` of `mx26c1000`, `mx26c4000` | `Memory_Datasheets/26/MX27C1000A.pdf` p.3, `Memory_Datasheets/26/MX27C4000A.pdf` p.3, `Memory_Datasheets/25/MX26C1000A.pdf` p.4, `Memory_Datasheets/25/MX26C4000B.pdf` p.5 | The read row is VPP = VCC. The scan reads of the write have pin 1 at 0 V. |
| [#294](https://github.com/henols/firestarter/issues/294) | `test_<part>_write_in_page_7`, `test_<part>_read_in_page_7` of `27011`, `at27c011` (guards `..._breaks_only_tracked_rules`, no key) | `Memory_Datasheets/19/27011.pdf` p.7 Table 1, p.8 Table 2, `Memory_Datasheets/19/AT27C011.pdf` p.2 | The part has 8 pages of 16 KB and the address pins A0-A13. A page-select write (pin 1 at VIH, /CE and /PGM low, /OE high, the page on D2-D0) selects the page. The firmware never writes the page register, so a write or a read above 3FFFh goes to page 0. The app refuses the 27011 rows ([#136](https://github.com/henols/firestarter/issues/136)). |
| [#295](https://github.com/henols/firestarter/issues/295) | `test_<part>_write` of `sst27sf256`-`020` (guards, keys `tPW`, `max_pulses`), `test_<part>_write_at_25us_breaks_only_tracked_rules` | `Memory_Datasheets/22/SST27SF256-512-010-020.pdf` p.11 Table 16, p.20-22 | TPW is 20-30 us, one pulse for each byte. The rows give 50 us. The model programs nothing with a pulse that is too long, so the firmware gives more pulses and the write fails after 25. At 25 us the SST27SF256 and SST27SF512 writes program, and only #297, #255 and #251 stay. |
| [#296](https://github.com/henols/firestarter/issues/296) | `test_mx26c1000_write`, `test_mx26c4000_write`, `test_mx26c1000_erase`, `test_mx26c4000_erase` (guards, key `mode`), `test_mx26c2000_write`, `test_mx26c2000_erase` (guards, key `vpp_level`), `test_mx26c2000_write_at_12v75_breaks_only_tracked_rules` (key `reserved_command`) | `Memory_Datasheets/25/MX26C1000A.pdf` p.6, p.9, `Memory_Datasheets/25/MX26C4000B.pdf` p.7, p.9, p.12, p.13, `Memory_Datasheets/25/MX26C2000B.pdf` p.3, p.4, p.5, p.10, p.12 | The MX26C1000A and MX26C4000B need VPP 12.5-13.0 V to program. The erase needs VPP and A9 at that level (12.5 V +- 0.25 V on the MX26C4000B). The rows give 12 V, so the pins select no mode. The MX26C2000B has a command register (the 28F010 commands at VPPH), but its row uses the 27C pulses of protocol 0x08. The chip ID of the MX26C2000 row passes. |
| [#297](https://github.com/henols/firestarter/issues/297) | `test_<part>_erase` of `sst27sf256`-`020` (guards, keys `tVPH`, `tA9H`, `tCES`, `tCEH`), `test_mx26c1000_erase_at_12v75_breaks_only_tracked_rules`, `test_mx26c4000_erase_at_12v5_breaks_only_tracked_rules` (keys `tPWE`, `tA9H`, `preprogram`), the SST27SF writes, the MX26C 12.75 V write guards | `Memory_Datasheets/22/SST27SF256-512-010-020.pdf` p.7 Table 5, p.11, p.19, `Memory_Datasheets/25/MX26C1000A.pdf` p.6 Figure 3, p.10, `Memory_Datasheets/25/MX26C4000B.pdf` p.3, p.12 Table 2 | VPP and A9 must stay at the erase level 1 us after the pulse (TVPH, TA9H). On the MX26C4000B, A9 must stay 2 us after /CE rises (tEHA9L). The firmware switches every HV route off with the end of the pulse. The SST27SF010/020 erase is a PGM# pulse with CE# low (TCES, TCEH). The MX26C erase pulse is 0.5 s (MX26C1000A) or 500 ms (MX26C4000B). The MX26C1000A needs PROGRAM ALL 0 first, and one more pulse after the erase verify passes. The firmware gives one /CE pulse of 100 ms, and nothing erases. |
| [#266](https://github.com/henols/firestarter/issues/266) | `test_am29f040b_polling_stops_when_dq5_reports_a_failure` (guard: `test_am29f040b_dq5_failure_breaks_only_tracked_rules`, no key) | AM29F040B.pdf p.13 Figure 3 | After DQ5 = 1 the algorithm reads DQ7 once more and fails. The firmware does not read DQ5 and polls until its own timeout. |
| [#259](https://github.com/henols/firestarter/issues/259) | `test_w29c020c_lock_status_reports_a_locked_boot_block`, `test_at29c020_at29c040a_w29c040_lock_status_reports_a_locked_boot_block` (guards: `test_w29c020c_lock_status_breaks_only_tracked_rules`, `test_at29c020_at29c040a_w29c040_lock_status_breaks_only_tracked_rules`, key `id_pause` of #260) | W29C020C.pdf p.4 and p.8 note (4), AT29C010A.pdf p.4, `Memory_Datasheets/09/AT29C020.pdf` p.4, `Memory_Datasheets/09/AT29C040A.pdf` p.4, `Memory_Datasheets/10/W29C040.pdf` p.8 | FF means "locked" and FE means "can be programmed". The firmware decodes them the other way. |
| [#260](https://github.com/henols/firestarter/issues/260) | `test_at29c010a_chip_id_waits_after_entry_and_exit`, `test_w29c020c_chip_id_waits_after_entry`, `test_w29c020c_lock_status_reports_a_locked_boot_block`, `test_<part>_check_chip_id` (`at29c020`, `at29c040a`, `at29c512`, `w29c040`, `at29c256`), `test_at29c020_at29c040a_w29c040_lock_status_reports_a_locked_boot_block` (guards: `test_at29c010a_chip_id_breaks_only_tracked_rules`, `test_w29c020c_chip_id_breaks_only_tracked_rules`, `test_<part>_check_chip_id_breaks_only_tracked_rules`, key `id_pause`) | AT29C010A.pdf p.12; W29C020C.pdf p.8, and the parts in `Memory_Datasheets/08`, `09` and `10` | 10 ms (the AT29 parts) or 10 us (the Winbond parts) after product ID entry and exit. The firmware reads at once. The lock status read (`flash_util_read_in_id_mode`) has the same defect. |
| [#261](https://github.com/henols/firestarter/issues/261) | `test_28f001bx_erase_leaves_the_part_blank`, `test_cat28f001p_t_erase_leaves_the_part_blank` (guards: `test_28f001bx_erase_breaks_only_tracked_rules`, `test_cat28f001p_t_erase_breaks_only_tracked_rules`, no key) | 28F001BX.pdf p.15, `Memory_Datasheets/37/CAT28F001P.pdf` p.9 | Erase works on one block at a time. The firmware erases only the block at address 0. |
| [#262](https://github.com/henols/firestarter/issues/262) | `test_28f001bx_main_block_erase_that_takes_the_datasheet_maximum_succeeds` (guard: `test_28f001bx_slow_erase_breaks_only_tracked_rules`, key `command_while_busy`) | 28F001BX.pdf p.14, p.32 | Main block erase max is 20.9 s. The firmware stops at 15 s. Then it writes FFH while the WSM erases, and the part does not recognize it. |
| [#263](https://github.com/henols/firestarter/issues/263) | `test_28f001bx_write_in_the_boot_block`, `test_cat28f001p_b_write_in_the_boot_block` (guards: `test_28f001bx_boot_block_write_breaks_only_tracked_rules`, `test_cat28f001p_b_boot_block_write_breaks_only_tracked_rules`, no key) | 28F001BX.pdf p.12 note 8, p.18, `Memory_Datasheets/37/CAT28F001P.pdf` p.10 | The boot block needs RP# or /OE at VHH. The firmware never raises /OE (the shield can, with `CTRL_VPE_ENABLE`). |
| [#264](https://github.com/henols/firestarter/issues/264) | `test_28f010_write_with_quick_pulse_programming`, `test_28f010_erase_with_quick_erase`, `test_28f010_check_chip_id` (guards: `test_28f010_write_breaks_only_tracked_rules`, `test_28f010_erase_breaks_only_tracked_rules`, `test_28f010_check_chip_id_breaks_only_tracked_rules`, keys `erase_setup` and `reserved_command`). Each part in `Memory_Datasheets/35` and `37` has the same tests: `test_<part>_write`, `test_<part>_erase`, `test_<part>_check_chip_id` and their three guards. The parts are `p28f020`, `p28f256a`, `p28f512`, `am28f010`, `am28f020`, `am28f256`, `am28f512`, `is28f010`, `tms28f010a`, `mbm28f010`, `m28f101`, `m28f201`, `hn28f101`, `m5m28f101a`. The M5M28F101A write has the key `erase_setup` only. | 28F010.pdf p.8 Table 3, p.11 Figure 5, p.12 Figure 6, and the command table and flowcharts of each part | The 28F010 has no status register. The firmware uses the 28F001BX algorithm, sends 20H D0H for erase, and sends 90H with VPP off. On the M5M28F101A, 50H is Auto Program (p.3). |
| [#273](https://github.com/henols/firestarter/issues/273) | `test_hn28f101_write`, `test_hn28f101_erase` (guards: `test_hn28f101_write_breaks_only_tracked_rules`, `test_hn28f101_erase_breaks_only_tracked_rules`, key `vpp_switch`) | `Memory_Datasheets/37/HN28F101.pdf` p.12 note 1 | CE, OE and WE must be high while VPP switches. The firmware switches VPP with /WE low. |
| [#274](https://github.com/henols/firestarter/issues/274) | `test_am28f010a_write`, `test_am28f010a_erase`, `test_am28f010a_check_chip_id`, the same for `am28f020a` (guards `..._breaks_only_tracked_rules`, no key) | `Memory_Datasheets/34/AM28F010A.pdf` and `Memory_Datasheets/34/AM28F020A.pdf` p.11 Table 3, p.12-17 | An embedded algorithm: 10H or 50H program, 30H 30H erase, DQ7, DQ6 and DQ5. The firmware sends the 28F001BX codes, which are not in the table, and reads the array as a status register. It sends 90H with VPP off. |
| [#275](https://github.com/henols/firestarter/issues/275) | `test_mx28f1000p_write`, `test_mx28f1000p_erase`, `test_mx28f1000p_check_chip_id`, the same for `mx28f2000p` and `mx28f2000t` (guards `..._breaks_only_tracked_rules`, key `t_bal` for write and erase) | `Memory_Datasheets/37/MX28F1000P.pdf`, `Memory_Datasheets/37/MX28F2000P.pdf`, `Memory_Datasheets/37/MX28F2000T.pdf` p.6 Table 1, p.9-10, p.14, p.21 | An auto algorithm with DQ7 and DQ6 and no status register. 20H D0H erases one block, and the poll must wait tBAL. The firmware polls at once, erases only the block at address 0, and reads FFH as "VPP low". It sends 90H with VPP off. |
| [#276](https://github.com/henols/firestarter/issues/276) | `test_sst28sf040a_write`, `test_sst28sf040a_erase` (guards `..._breaks_only_tracked_rules`, no key) | `Memory_Datasheets/36/SST28SF040A.pdf` p.2-3, p.6 Table 4 | A 5 V SuperFlash: SDP unprotect with seven reads, 10H program, 20H D0H sector erase, DQ7 and DQ6. Protocol 0x10 has no such algorithm, and the firmware refuses a row with no VPP. The host refuses the row ([#154](https://github.com/henols/firestarter/issues/154)). |
| [#277](https://github.com/henols/firestarter/issues/277) | `test_at29c256_write`, `test_at29c256_chip_erase`, `test_at29c256_check_chip_id` (guards: `test_at29c256_write_breaks_only_tracked_rules`, `test_at29c256_chip_erase_breaks_only_tracked_rules`, `test_at29c256_check_chip_id_breaks_only_tracked_rules`) | `Memory_Datasheets/08/AT29C256.pdf` p.1 | /WE is pin 1 and A14 is pin 27. The row uses `DIP28_28C256`, which has A14 on pin 1 and /WE on pin 27. The test wires the part as p.1 draws it. The guards use the row pins on both sides and pass. |
| [#278](https://github.com/henols/firestarter/issues/278) | `test_w29ee011_check_chip_id` (guard: `test_w29ee011_check_chip_id_breaks_only_tracked_rules`, keys `id_entry_short` and `page_leave`) | `Memory_Datasheets/10/W29EE011.pdf` p.4, p.8 | The product ID entry is AA/55/80/AA/55/60 only. The firmware sends AA/55/90. The part takes the three bytes as data, and the firmware reads the array. |
| [#258](https://github.com/henols/firestarter/issues/258) | `test_x2864a_erase_leaves_the_part_blank_or_fails` (guard: `test_x2864a_erase_breaks_only_tracked_rules`, key `page_leave`). `test_<part>_erase` of `cat28c256` (no key), `x28c256` (key `page_leave`), `28c16a`, `at28c16`, `x2816a`, `at28c17`, `at28c64` (key `t_wc_write`) (guards `..._breaks_only_tracked_rules`) | X2864A.pdf p.6-7, `Memory_Datasheets/06/CAT28C256.pdf` p.9-10, `Memory_Datasheets/06/X28C256.pdf` p.6-8, `Memory_Datasheets/32/`, `Memory_Datasheets/33/` | The part has no software erase. The firmware writes the command bytes as data and reports success. On the X2864A and X28C256 the code bytes are one load in two pages. On a byte-write part each code byte starts a write cycle, and the next byte comes during the cycle. The 28C16A, AT28C16, AT28C17 and AT28C64 have a chip clear with /OE at 12 V (28C16A p.5, AT28C16 p.7, AT28C17 p.7, AT28C64 p.7). |
| [#269](https://github.com/henols/firestarter/issues/269) | `test_at28c256_sdp_lock_enables_protection` (guard: `test_at28c256_sdp_lock_breaks_only_tracked_rules`). `test_<part>_sdp_lock` of `x28c256`, `at28c010`, `at28c040` (guards `..._breaks_only_tracked_rules`) | AT28C256.pdf p.10, p.14 Table 6-4, `Memory_Datasheets/06/X28C256.pdf` p.3, p.13, `Memory_Datasheets/31/AT28C010.pdf` p.3, p.7, `Memory_Datasheets/31/AT28C040.pdf` p.3, p.7 | The write cycle starts when t_BLC (150 us max, 100 us on the X28C256) passes with no byte, and lasts t_WC (10 ms). The SDP lock waits 10 ms from the last byte, so the command can end in the write cycle. The CAT28C256 lock passes: its t_WC is 5 ms. |
| [#298](https://github.com/henols/firestarter/issues/298) | `test_x28c256_write` (guard: `test_x28c256_write_breaks_only_tracked_rules`, key `t_dw`) | `Memory_Datasheets/06/X28C256.pdf` p.13, p.15 | tDW (10 us min) starts at the status read that shows the end of the cycle, and ends at the next /WE fall. The firmware starts the next page load 5 us after that read. |
| [#299](https://github.com/henols/firestarter/issues/299) | `test_x2816a_write` (guard: `test_x2816a_write_breaks_only_tracked_rules`, no key) | `Memory_Datasheets/32/X2816A.pdf` p.1, p.4, p.6 | The part has no DATA polling. During the cycle the outputs are high Z. The DQ7 poll reads FFh, so a byte with bit 7 set matches at once. The read-back during the cycle fails, and the firmware reports `MSG_ERR_VERIFY`. |
| [#302](https://github.com/henols/firestarter/issues/302) | Rev 2.x only. `test_28c16a_write`, `test_at28c16_write`, also in the list of `test_x2816a_write` and of `test_<part>_erase` of `28c16a`, `at28c16`, `x2816a`. The SRAM part table: `test_hm6116_ram_test`, `test_<part>_write_read` and `test_<part>_ram_test` of `ds1220ab`, `ds1220y`, and in the lists of `fm1208`, `m48t02`, `m48t12` (guards, key `vcc_off`) | The mode table of each part: VCC at its operating level in every mode | `DIP24_2816` and `DIP24_6116` have no static-high pin 24. On Rev 2.x socket pin 28 (pin 24, VCC) is +5 V only while bus line 13 is high, so the part has no VCC. |
| [#303](https://github.com/henols/firestarter/issues/303) | Rev 2.x only. 0x0D: the write, erase and unlock tests of the AT28C256, AT28C64B and CAT28C64B, `test_<part>_write` of `cat28c256`, `at28c16`, `at28c17`, `at28c64`, `test_cat28c256_sdp_lock`, `test_<part>_sdp_unlock` of `cat28c256`, `x28c256` (each with a guard that runs without the power-up time). Also in the lists of `test_x28c256_write`, `test_at28c256_sdp_lock_enables_protection`, `test_x28c256_sdp_lock` and of `test_<part>_erase` of `cat28c256`, `x28c256`, `at28c16`, `at28c17`, `at28c64`. The AT29C256 tests (0x05). The SRAM part table: `ds1225ab`, `ds1225y`, `bq4010y`, `ds1230ab`, `ds1230y`, `bq4011y`, and in the lists of `m48t08`, `m48t18`, `m48t59`, `m48t59y` (key `tREC`). A volatile SRAM gets only the RAM test (#304) | AT28C256.pdf p.10, AT28C64B.pdf p.4, CAT28C64B.pdf p.6, `Memory_Datasheets/06/X28C256.pdf` p.11, `Memory_Datasheets/06/CAT28C256.pdf` p.5, `Memory_Datasheets/08/AT29C256.pdf` p.3, the tREC of each NV SRAM | On Rev 2.x the VCC of a 28-pin part follows A17 (line 20). The firmware sets A17 with the first address of a command, and writes at once: before tPUW or tINIT, or with /CE low in tREC. The firmware can wait for these times. |

## How a suite works

1. `_shared/ds_socket.inc` is the virtual socket. It links the real register
   code of the firmware (`HOST_STUBS_REAL_REGISTER_UTILS`): the register
   cache, the latch strobe and the Rev 2.2 control-bit map. That code is
   under test. The socket models the 74HC573 latches, and reads the physical
   control byte with its own bits from the schematic
   (`document/rurp_ctrl_reg_rev2.png`, `kQ0VpeToVpp` to `kQ7RegOn` in
   `_shared/ds_socket.h`). The data bus holds the last byte driven on it, latch bytes
   included. The socket undoes the pin map and gives the model the pin levels
   of the part (`ds::Pins`): address, the raw bus lines (for a select pin
   such as CS2), data, /CE, /OE, /WE or /PGM, and VCC, VPP and A9 in
   millivolts.
   - **Writes.** A write cycle is the time when /CE and /WE are both low and
     /OE is high. The later fall of /CE or /WE latches the address. The first
     rise latches the data (`Chip::strobe(..., we_low = true, ...)`). So the
     socket sees /CE-controlled and /WE-controlled writes. The shield has one
     data bus for the latches and the part. When a latch write raises /WE, the
     part latches that latch byte, as on the board. /OE low stops the cycle
     with no write. A /CE pulse with /WE high is `strobe(..., false, ...)`.
   - **Reads.** The part drives D0..D7 only at the read levels of its mode
     table (`Chip::outputs_enabled()`). The default is /CE and /OE low and /WE
     high. Else the bus reads FFh, and the model gets `Chip::floating_read()`
     (for example, the EPROM model records `verify_g` there). While the shield drives D0..D7 the read
     gives the shield's own byte (PIND on the Uno). When the shield and the
     part drive D0..D7 at the same time, the socket records the FIRMWARE rule
     `bus_contention`.
2. `ds::attach(chip, bus, vpp_route, pins)` puts a model in the socket. The
   VPP route is `NO_VPP`, `VPP_ON_OE` or `VPP_ON_PIN_1`
   (`_shared/ds_socket.h`). `pins` is the package of the row (24, 28 or 32).
   A fifth argument gives the shield. The default is the shield of the
   build (see "Shield revisions"). `VPP_ON_PIN_1` is the pin-1 node: socket
   pin 1, or socket pin 3 or 25 through JP4. `attach()` sets the jumpers from
   the pin map: JP5 is cut when chip pin 1 carries A19 or higher, and JP4
   joins socket pin 1 only to the VPP pin of the part. It also resets the
   clock, the latches, every pin and the rail.
3. VPE is the rail while Q7 (the regulator) is on. While Q7 is off, VPE is
   5 V at once: +5 V through L1 and D1. No datasheet or schematic value gives
   the fall time of the rail or the drop of D1, so the socket does not model
   them. The VCC pin of the part is 5 V or 0 V as the shield revision
   supplies it (see "Shield revisions").
4. The part, not the test, gives the pins that can have a high voltage
   (`Chip::high_voltage_pins()`: `HV_A9`, `HV_OE`). For example, the M27C512
   allows A9 at VID for its identifier and for margin mode. When the rail is
   above 5.5 V on a route that is not the VPP route, that the part does not
   allow, and that reaches a pin of the part, the socket records the FIRMWARE
   violation `stray_hv`. With the jumpers set, the pin-1 node reaches no pin
   of a 28-pin or 24-pin part that has VPP on /OE, and no pin when JP5 is
   cut. So
   `DS_ASSERT_NO_VIOLATIONS` also checks for a stray high voltage.
5. `_shared/ds_models/*.h` holds one model per family. A model records each
   break of a datasheet rule as a violation with a rule key, a citation and a
   category (`Chip::rule()`, one record for each key).
6. `_shared/ds_harness.h` puts `delay()`, `delayMicroseconds()`, `millis()`
   and `micros()` on one virtual clock (`DsClock`). The clock calls do not
   go through fakeit, so a long poll loop does not record millions of calls.
7. `ds::run()` runs one command the way `firestarter.cpp` does. Before the
   command it sets the rail to the `vpp_mv` of the command.
   - A command with no data goes through the real dispatch of `loop()`:
     `eprom_read()`, `eprom_erase()` (refused without `FLAG_CAN_ERASE`),
     `eprom_check_chip_id()` (refused when `chip_id` is 0) or
     `op_execute_simple_operation()`. Each ACK that the firmware waits for
     gets "OK" on the serial fake.
   - A write gives configure, INIT, MAIN for each block, END, and
     `command_done()` directly, because the data frames come from the test.
   - Just before `command_done()` it records the regulator state
     (`ds::hv_on_at_end()`) and calls the `finish()` of the model, which
     checks the end of the algorithm.
   - `ds::make_handle()` takes the flags that the host database sends
     (`firestarter_app` `database.py` `convert_to_programmer`, rule
     `erase_support.erase_accepted`): `DB_FLAGS_ERASABLE` (`FLAG_CAN_ERASE`)
     for an EEPROM or Flash part, `DB_FLAGS_NONE` for a UV EPROM, an SRAM and
     algorithm 5. For algorithm 5 the `erase` command alone sets the flag
     (`flash4_erase_gate.with_erase_flag`). So a write runs the pre-erase
     that the host data asks for (28F001BX, NOR from address 0, W27C512).
8. A test asserts that the part holds the data, that the model saw no
   violation, and that the firmware reported the result that the datasheet
   requires. The helpers are `DS_ASSERT_OK(rc)`, `ds::write_pattern()` and
   `ds::assert_holds()`.

The rail of a test is the database VPP of the part, because the operator sets
the regulator to the value that the host shows.

### Pin maps

A suite drives each part with the pin map that the host sends for the
database row of that part. The maps come from
`_shared/host_pin_maps.h`. **This file is generated. Do not edit it.** The
meta repository writes it with `tools/pinmap/sync_to_subrepos.sh`, from the
`firestarter_app` chip database, for the parts in `tools/pinmap/ds_rows.toml`.
Each `HOST_<id>` holds the bus fields of the command frame (address lines,
`rw_line`, `vpp_line`, `static_high_mask`), the pin count, the size and the
pinout key of the row.

So a pin map change in the host database changes the input of the tests.
`tools/pinmap/sync_to_subrepos.sh --verify` in the meta repository shows the
change as drift. After the sync, run the suites: a known failure can start
to pass, or a test can start to fail.

A pin map that is not a database row stays in the suite. Its definition has
the comment `not a host map:` and the reason. Examples are the socket
self-test maps, the datasheet map of the AT29C256 (#277), and the 28F001BX
maps with RP# held high (#267). `--verify` fails on a `pin_map(` call in a
suite without that comment.

Some parts have no row of their own. The suites use the row that an
operator selects for them: HM6116 (the 6116 row), HM6264A (6264), HM62256B
(62256), HM628128D (628128), X2864A (X2864AP), TMS2516 (2516), 28F001BX
(P28F001BX-T), 28F010 (P28F010), HN28F101 (HN28F101P), 27011 (D27011),
MX26C1000A (MX26C1000), MX26C4000B (MX26C4000).

### Shield revisions

The socket models two shield revisions. The source is the KiCad files of
AndersBNielsen/Relatively-Universal-ROM-Programmer: rev0 `486f3d12`, rev1
`b84e9e0e`, rev2 `28e0239f`, rev21 `50a6ea4b` and rev23 `c2bd1116`. The
repository has only gerbers for Rev 2.2, so the socket takes the Rev 2.x nets
for Rev 2.2.

| | Rev 2.2 (`SHIELD_REV_2_2`, default) | Rev 0/1 (`SHIELD_REV_1`, `-D DS_SHIELD_REV01`) |
|---|---|---|
| Bus line 16 (A16) | latch bit 5 | latch bit 0, also the VPE drop |
| Bus line 20 (A17) | latch bit 4 | latch bit 4 |
| Bus line 21 (A18) | latch bit 3, also the pin-1 VPP switch | latch bit 5, through D33 to socket pin 1 |
| Bus line 22 (/RW) | latch bit 6 | latch bit 6 |
| Pin-1 VPP switch | bit 3, through JP4 | bit 3, through JP3: "32pin" to socket pin 1, "28pin" to socket pin 3, no jumper for other parts |
| VPP on socket pin 25 (DIP24) | JP4 | "Adapter required." A warning: no schematic of the adapter. |
| VCC of a 28-pin part (socket pin 30) | +5 V while bus line 20 is high, else 0 V | +5 V (JP2) |
| VCC of a 24-pin part (socket pin 28) | +5 V while bus line 13 is high, else 0 V | +5 V (JP1) |
| VCC of a 32-pin part (socket pin 32) | +5 V | +5 V |

Rev 0 and Rev 1 differ only in the voltage ladder of the VPP measurement.
The socket does not model the measurement, so one env runs both.

When the VCC pin of a part goes from 0 V to 5 V, the model gets
`Chip::vcc_switched()`. A model with a power-up time (tPUW, tINIT, tPUR,
TPU-READ, TPU-WRITE, tREC) records a FIRMWARE rule for an access in that
time. A model that loses data at VCC 0 V (a volatile SRAM) loses it. The
socket records the FIRMWARE rule `vcc_off` when /CE is low, or VPE is on a
route of the part, while the VCC pin is at 0 V: every mode in the mode table
of a part has VCC at its operating level. With VCC at 0 V the part does not
drive D0..D7.

### Rule categories

| Category | Meaning | Assertion |
|---|---|---|
| FIRMWARE | The firmware or the host database can meet the rule. | `DS_ASSERT_NO_VIOLATIONS` |
| HARDWARE | Only a shield change can meet the rule (VCC 6.25 V, 6 V, 4.2 V, 3.75 V). | `DS_WARN_HARDWARE_LIMITS`: a warning, not a failure (see "Warnings") |

A missing step does not hide a HARDWARE rule. For example, an erase with no
verify breaks `erase_verify` (FIRMWARE) and `erase_vcc` (HARDWARE).

### The limit of the virtual clock

Code runs in zero time on the host. Only explicit delays and the latch strobe
(1 us) move the clock. So a suite can check a minimum time (a pulse width, a
setup or hold time). It cannot check a maximum time that depends on the speed
of the AVR, for example t_BLC between the bytes of a page load. A minimum time
that the firmware meets only because the AVR is slow is reported as a
violation. Times in nanoseconds are not checked.

## Complete models and self-tests

Each model has a feature matrix in its parts file
(`_shared/ds_models/eprom27_parts.h` for the EPROMs,
`_shared/ds_models/eeprom28c_parts.h` for the 28C EEPROMs,
`_shared/ds_models/page_flash_parts.h` for the 5 V page flash,
`_shared/ds_models/nor_flash_parts.h` for the NOR flash,
`_shared/ds_models/intel28f_parts.h` for the 12 V Intel flash,
`_shared/ds_models/sram_parts.h` for the SRAM and F-RAM). Each row gives a
function of the part, its pages, the rule keys, the self-tests and the
firmware tests that cover it, or "not used by the firmware".

`test_ds_models` tests the testers. It does not use the firmware:

- `socket.cpp` drives the latches with physical bytes and checks the
  control-latch bits of the schematic, the VPP routes, the jumpers, the VPE
  rail, the bus lines and JP3 of the Rev 0/1 shield, the VCC of each
  revision and package, the `vcc_off` rule, the stray-voltage check, the
  high-voltage pins of each part, the read gating (also with /WE low and with
  the bus driven), `bus_contention`, the /CE-controlled and /WE-controlled
  write cycles, the bus lines in `Pins`, that `ds::run()` sets the rail and
  calls `finish()`, and the erase and chip-ID gates of the dispatch.
- `eprom27.cpp` drives the model with `_shared/ds_pins.h`, a pin-level driver
  with its own clock. Each matrix row has a reference test that does the
  function exactly as the datasheet shows (no violation, the documented
  result) and a negative test for each rule (that rule fires, with its page).
  A negative test changes one value of a reference waveform (`GTimes`,
  `MarginTimes`, `Erase`, `PrestoSteps`), so it breaks only one rule.
- `eprom27c.cpp` does the same for the 27C parts in `Memory_Datasheets/`
  folders 18, 20, 21, 23, 24 and 26. One driver takes every level and time
  from the spec, and a part list gives each part seven tests (the algorithm,
  the read, the program inhibit, VCC 5 V, VPP above the maximum, no final
  check, two pulses without a verify). Other tests cover the 27256 kind, the
  overlap pulse, the M27C256B verify and tQXGL, the M27C801 margin mode, the
  2764 standard method and its overprogram pulse at the pulse limit, and the
  identifiers. The driver and the per-part helpers are in `bench27.h`, so
  that `eprom27e.cpp` can use them too.
- `eprom27e.cpp` does the same for the paged and the electrically erasable
  27C parts in `Memory_Datasheets/` folders 19, 22 and 25: the 27011 and the
  AT27C011, the SST27SF256, -512, -010 and -020, the MX26C1000A and the
  MX26C4000B. For the 27011 and the AT27C011: the page-select write (pin 1
  at VIH, D2-D0, a /PGM pulse), the program and the read in other pages,
  and the page reset (pin 1 at VIL, or VCC below VCLR). For the SST27SF
  parts: one pulse of 20-30 us for each byte, and the chip erase with its
  setup and hold times. For the MX26C1000A: the fast algorithm and the
  On-Board algorithm with its overprogram pulse, and the erase with PROGRAM
  ALL 0, the erase verify after each pulse and one more pulse at the end.
  For the MX26C4000B: the erase verify that starts again at the failed byte.
- `eprom24.cpp` does the same for the 24-pin parts in `Memory_Datasheets/`
  folders 27-30. It covers the PD/PGM pulses of the TMS2516 and TMS2532,
  A11 on pin 18 of the TMS2532, the VPP switch rules of the AM2716, MBM2716
  and MBM2732, the fast algorithms of the NMC27C16B, NMC27C32B, AM2716B and
  AM2732B (pulse limit, overprogram pulse, final check), a pulse at a VPP
  that selects no mode, and the three supplies of the TMS2716
  (`_shared/ds_models/tms2716.h`).
- `eeprom28c.cpp` does the same for the 28C model (`Eeprom28`): reads, /WE-
  and /CE-controlled writes, page loads, DATA polling, the toggle bit, every
  SDP sequence with and without data, the software chip erase, the
  identification bytes and the chip erase with /OE at VH. It has a negative
  test for each `rule(...)` call. For the parts in `Memory_Datasheets/`
  folders 05, 06 and 31-33 it also covers the byte-write parts (the cycle
  from the /WE fall, t_WP max), t_DV, the X28C256 protected write with no
  cycle, t_WPH2 and t_DW, RDY/BUSY on pin 1 (an open-drain output), the
  X2816A with no DATA polling, and the 128-byte identification area of the
  AT28C010 and AT28C040.
- `page_flash.cpp` does the same for the page flash model (`PageFlash`):
  sector and page loads, DATA polling (during the load only on the
  SST29EE010), the toggle bit, SDP enable and disable (the AT29C010A writes
  the sector that follows the disable code), protected writes, the chip
  erase, the boot block lockout and its detection, and the software and
  hardware product ID. For the parts in `Memory_Datasheets/` folders 08-10
  it has a reference test for each function: the chip erase of the Atmel
  note (`Memory_Datasheets/04`), the AT29C256 chip erase with /OE at VH,
  the 16 KB boot blocks of the AT29C040A and W29C040, the 6-byte-only
  product ID entry of the W29C010M and W29EE011, and the AT29LV256 at VCC
  3.3 V with no SDP disable. It has a negative test for each `rule(...)`
  call.
- `nor_flash.cpp` does the same for the NOR flash model (`NorFlash`):
  program, chip erase, sector erase with the time-out window, erase suspend
  and resume, DQ7, DQ6, DQ5, DQ3 and DQ2, the reset, the software and
  hardware autoselect, protected sectors, the HY29F040A sector protect pulse
  and the SST39SF040 4 KB sectors. For the parts in `Memory_Datasheets/`
  folders 12-17 it has eight reference tests per part (program, toggle bit,
  chip erase, sector erase, software ID, lock query, hardware ID and the
  /RESET pin), and tests for the AT49F002 blocks and boot block lockout,
  the AT49F002A additional device code, the SST29SF 20h sector erase, the
  MX29F001 chip protect with and without 12 V, the MX29F002 sector
  protect, the PM29F002 lockout, the M29F040B unlock bypass and the reset
  that ends an erase, the PM39F040 block erase, the S29C51002T boot block
  lock, the W39F010 two lockout blocks, the EN29F040 configuration code and
  the A29010 A11 decode. It has a negative test for each `rule(...)` call.
- `intel28f.cpp` does the same for the 12 V Intel models. For the 28F001BX
  (`Wsm28F`): program, block erase, the status register latched at the fall
  of /OE or /CE, 70H during a program, erase suspend and resume, SR.3 to
  SR.6, a VPP drop, the boot block with /OE at VHH, the identifier by
  command and with A9 at VID, and deep power-down. For the 28F010
  (`QuickPulse28F`): Quick Pulse Programming, Quick Erase, the FFH FFH
  reset, and the identifier. For the parts in `Memory_Datasheets/` folders
  35 and 37 it has one reference test per part, and tests for the pulse
  limits per byte and per erase, the AMD 80H identifier and its one-FFH
  reset, the TMS28F010A and HN28F101 VPP switch, the identifier VPP of each
  part, the HN28F101 erase pulse maximum and auto erase, the M5M28F101A
  internal timer, auto program, auto erase and erase lockout, and the
  CAT28F001P 31H code and 10H program. For the MX26C2000B
  (`Memory_Datasheets/25`): commands only at VPPH, an erase with no 00H
  program first, the erase verify that starts again at the failed byte, the
  write lockout below VCC 4 V, tVPEL and tVCS. It has a negative test for
  each `rule(...)` call.
- `auto28f.cpp` does the same for the parts with their own algorithm. For
  the Am28F010A and Am28F020A (`Auto28F`): the embedded program and erase,
  DQ7, DQ6 and DQ5, the two Reset writes after 10H, 80H and 90H, and the
  codes that are not in the table. For the MX28F1000P, MX28F2000P and
  MX28F2000T (`Auto28F`): the auto program, chip erase and block erase with
  the load window and each block map, the 20H 20H and 60H 60H erases with
  A0H, FFH FFH, and the identifier. For the SST28SF040A (`Sst28SF`): the SDP
  sequences on A12-A0, program, sector and chip erase, Reset, and Read-ID.
  It has a negative test for each `rule(...)` call.
- `sram.cpp` does the same for the SRAM model (`Sram`): HM6264A reads,
  /CE- and /WE-controlled writes, a write with /OE low, CS2 low, the data
  retention, and
  FM16W08 address latch at the fall of /CE and its two write cycles. It also
  checks the stuck bit and the open address line. `SRAM_PART_SELFTESTS` gives
  each part of `Memory_Datasheets/` 01-03 and 38-40 the tests of its
  functions: the read and the writes, the VCC range, the data retention, the
  power-fail protection and tREC. The M48T parts also get the clock tests,
  and the F-RAM parts the /CE low time. Other tests check the M48T02 BOK, the
  M48T08 /INT and E2, the M48T59 watchdog, alarm, FT, BL and power-on
  defaults, the FM1208 D/NV modes, and the FM1608 and FM1808 power cycle. It
  has a negative test for each `rule(...)` call.
- `selftest.h` has the assertions (`ASSERT_CLEAN`, `ASSERT_RULE`,
  `ASSERT_ONLY_RULE`). `_shared/ds_pins.h` gives write cycles to the model as
  the socket does.

So a correct firmware can pass every known failure. To check that the
self-tests are not empty, switch off one `rule(...)` call in the model and
make sure that a self-test fails.

## Suites

| Protocol | Suite | Parts and datasheets | What the model checks |
|---|---|---|---|
| models | `test_ds_models` | the socket and every model | Self-tests (see above) |
| 0x06 | `test_ds_flash_nor_unlock` | Am29F040B, Am29F002BT, Am29F002NBT, HY29F040A, SST39SF040. From `Memory_Datasheets/` 12-17: AT49F002(N)(T), AT49F002A(N)(T), AT49F040, W49F002U, SST29SF512-040, Am29F010B. AMIC A29002T/U, A290021T/U, A29010, A29512, A29040. AS29F002T/B, F49B002UA, HY29F002T, M29F002T/B/NT, MBM29F002T/B, PM29F002T/B. MX29F001T/B, MX29F002(N)T/B, MX29F004T/B, MX29F022(N)T/B. EN29F010, EN29F512, EN29F040, M29F040B, M29F010B, NX29F010. PM39F010-040, S29C51002T/B, V29C51002T/B, W39F010. The specs are in `nor_flash_parts.h`. | Unlock and command decode on the address bits that the part decodes. Program, chip erase and sector erase. The sector erase time-out window and erase suspend. Data# polling, DQ5 and the reset. Commands in a running HY29F040A erase. Sector protect verify and boot sectors. In the part table, each part with a row has six operations. They are a write, a chip erase, a slow chip erase, a sector erase, the chip ID and the lock status. They use the bus that the host sends, with /RESET on pin 1. |
| 0x05 | `test_ds_flash_5v_page` | AT29C010A, W29C020C, SST29EE010. From `Memory_Datasheets/` 08-10: AT29C256, AT29C020, AT29C040A, AT29C512, W29C040, W29EE011 (specs in `page_flash_parts.h`) | The SDP code before each page. One page per load and full AT29 sectors. t_BLC and t_WC. SDP on and off. The chip erase and the boot block lockout. Product ID entry and exit with their pauses. A cycle that does not end. The AT29C256 on the pins of its datasheet. |
| 0x10 | `test_ds_flash_intel` | 28F001BX-T, 28F010. From `Memory_Datasheets/` 35 and 37: 28F020, 28F256A, 28F512, Am28F010, Am28F020, Am28F256, Am28F512, IS28F010, TMS28F010A, MBM28F010, M28F101, M28F201, HN28F101, M5M28F101A, CAT28F001P-T and -B. Other algorithms (34, 36, 37): Am28F010A, Am28F020A, MX28F1000P, MX28F2000P, MX28F2000T, SST28SF040A (specs in `intel28f_parts.h`) | 28F001BX and CAT28F001P: write state machine, commands while it is busy, the status register and its latch, block erase, boot block. 28F010 kind: Quick Pulse Programming and Quick Erase with their pulse limits, the reset, commands with VPP low, the VPP switch. M5M28F101A: the internal timer and the auto operations. Am28F0x0A and MX28F: the embedded or auto algorithm, DQ7 and DQ6, the block erase. SST28SF040A: SDP and the SuperFlash commands |
| 0x0D | `test_ds_eeprom28c` | AT28C256, AT28C64B, CAT28C64B, X2864A, Atmel "Software Chip Erase" note. From `Memory_Datasheets/` 05, 06 and 31-33: X2864A and AT28C256 (other revisions), CAT28C256, X28C256, AT28C010, AT28C040, 28C16A, AT28C16, X2816A, AT28C17, AT28C64 | SDP disable and enable sequences with and without data, the page of each load (the CAT28C64B takes the page of the last byte), t_WC, t_BLC (from the /WE fall on the X2864A), t_BLC min and tPLW, DATA polling and the toggle bit, software chip erase and t_EC, the identification bytes and the chip erase with /OE at VH. For 05, 06 and 31-33: the byte write, t_WP max and t_DV. Also t_WPH2 and t_DW, the protected write, RDY/BUSY and the parts with no DATA polling. In the part table, each part has a write and an erase, and each SDP part a lock and an unlock. They use the bus that the host sends for the row. |
| 0x07, 0x08 | `test_ds_eprom` | M27C512, M27C1001, 2764A, W27C512. From `Memory_Datasheets/` 18, 20, 21, 23, 24 and 26: AMD AM27C64, AM27C128, AM27C256, AM27C020, AM27C080. ST M27C256B, M27C801. Macronix MX27C1000A, MX27C4000A. Intel 2764, 27128. NEC uPD2764. From 19, 22 and 25: Intel 27011, Atmel AT27C011, SST27SF256, SST27SF512, SST27SF010, SST27SF020, Macronix MX26C1000A, MX26C4000B, MX26C2000B (the 28F010 command model, `intel28f.h`) | Every mode of the part, the program pulse on its pin, the AC programming times, a verify between pulses in the verify mode of the part, the pulse limit, margin mode, the overprogram pulse, the final check, the electronic signature, the electrical erase and erase verify, the voltage ranges. For the parts of folders 18-26: the 27256 kind (a /CE pulse with /OE at VIH, the verify with /CE at VIH). The overlap pulse of the AMD and Macronix /PGM parts. The NMOS standard and inteligent methods. The 1 MB parts with OE/VPP and A19 on pin 1. In the part table, each part has a write, the write at the datasheet VCC and the chip ID. For 19, 22 and 25: the 27011 page register (a write and a read in page 7) and the one-pulse SST27SF algorithm. Also the MX26C1000A On-Board algorithm, the SST27SF and MX26C erase with its erase verify, and the MX26C2000B commands |
| 0x0B | `test_ds_eprom_24pin` | 2716, 2732A, and from `Memory_Datasheets/` 27-30: TMS2516, AM2716, MBM2716, NMC27C16, NMC27C16B, AM2716B, TMS2716, 2732, ETC2732, M2732A, MBM2732, TMS2732A, NMC27C32B, AM2732B | The same model: the program pulse per byte, its polarity and width, VPP on the correct pin and its level. For the fast parts: the pulse limit, the overprogram pulse and the final check |
| 0x0E, 0x27, 0x28, 0x29 | `test_ds_sram` | HM6264A, FM16W08. From `Memory_Datasheets/` 01-03 and 38-40: HM6116, HM62256B, HM628128D. DS1245AB/Y, DS1220AB/Y, DS1225AB/Y, DS1230AB/Y/W. BQ4010(Y), BQ4011(Y), BQ4013(Y), BQ4014(Y). M48T02/12, M48T08/18, M48T35(Y), M48T59(Y), M48T128Y/V, M48T512Y/V. FM1208, FM1608, FM1808. The specs are in `sram_parts.h`. | Write and read cycles. The write is the overlap of /CE, CS2 and /WE for any /OE. The F-RAM parts latch the address at the fall of /CE. A read must send the written data to the host. The March C- RAM test against a good part, a stuck bit and an open address line. In the part table, each non-volatile part with a row has two operations: a write and read of the row, and the RAM test. A volatile part (HM6264A, HM6116, HM62256B, HM628128D) has only the RAM test: a write and a read are two commands, and the part keeps its data only while VCC is on ([#304](https://github.com/henols/firestarter/issues/304)). They use the bus that the host sends for the row. |

Run them with:

```bash
pio test -e native -f native/avr/test_ds_eprom          # one suite, known failures skipped
pio test -e native_ds_strict                             # known failures run
pio test -e native_ds_strict -f native/avr/test_ds_eprom
pio test -e native -v -f native/avr/test_ds_eprom | grep WARNING   # HARDWARE warnings
pio test -e native_ds_rev01                              # Rev 0/1 shield, known failures skipped
PLATFORMIO_BUILD_FLAGS=-DDS_KNOWN_FAILURES=1 pio test -e native_ds_rev01   # Rev 0/1, known failures run
```

The suites are in `[native_base]`. The suites that have a `DS_KNOWN_FAILURE`
are also in `native_ds_strict` and `native_ds_rev01`. `test_ds_models` has
none, so it is not there. It tests both shields in one build. The suites are
not in `native_nodevtools`.

## Warnings

A limit of the hardware is not a defect of the protocol. When the shield
cannot do the operation that the protocol must do, the test prints a
warning. It is never a known failure.

A HARDWARE rule comes from the datasheet, so the model keeps it and the test
runs it. But only a shield change can meet it, so it is a warning, not a
failure. A limit of one shield revision is a warning too. `DS_WARN_HARDWARE_LIMITS(chip, "#NNN")` prints each HARDWARE
violation as a line that starts with `WARNING (henols/firestarter #NNN,
HARDWARE)`, and the test passes. The line is a Unity `INFO` message:
`pio test -v` shows it.

```bash
pio test -e native -v -f native/avr/test_ds_eprom | grep WARNING
```

| Issue | Tests | Datasheet | Warning |
|---|---|---|---|
| [#249](https://github.com/henols/firestarter/issues/249) | `test_m27c512_write_at_the_datasheet_vcc`, `test_m27c1001_write_at_the_datasheet_vcc`, `test_2764a_write_at_the_datasheet_vcc`, `test_w27c512_erase_at_the_datasheet_vcc`, `test_nmc27c16b_write_at_the_datasheet_vcc`, `test_nmc27c32b_write_at_the_datasheet_vcc`, `test_<part>_write_at_the_datasheet_vcc` of the twelve 27C parts of `Memory_Datasheets/` 18, 20, 21, 23, 24 and 26, and of `27011`, `at27c011`, `mx26c4000` | see the issue | Program and verify at VCC 5.7-6.75 V (by part), final check at 6 V and 4.2 V, erase verify at 3.75 V. The shield supplies 5 V. |
| [#272](https://github.com/henols/firestarter/issues/272) | `test_tms2716_write` | `Memory_Datasheets/28/TMS2716.pdf` p.1-3 | VBB -5 V and VDD +12 V, and the program levels. The row also puts the VPP rail on VBB (key `vbb_positive`). The shield cannot supply the part, so every rule of the model is HARDWARE. |
| [#254](https://github.com/henols/firestarter/issues/254) | Rev 2.x only. `test_mx26c1000_check_chip_id`, `test_mx26c4000_check_chip_id`, also `test_m27c1001_check_chip_id`, `test_mx27c1000a_check_chip_id`, `test_mx27c4000a_check_chip_id` (known failures of #253) | M27C1001.pdf p.10 2.9, `Memory_Datasheets/26/MX27C1000A.pdf` p.2, p.3, `Memory_Datasheets/25/MX26C1000A.pdf` p.2, p.4, `Memory_Datasheets/25/MX26C4000B.pdf` p.3, p.5 | The identifier needs VPP = VCC on pin 1 (key `id_vpp`). On Rev 2.x pin 1 of a 32-pin part is the P1 switch output: the VPP rail or 0 V. On Rev 0/1 pin 1 follows A18 through D33, so the rule is FIRMWARE there and the tests pass. |
| (none) | Rev 0/1 only. The 24-pin tests with VPP on pin 21 (socket pin 25) | the jumper rules, "Adapter required." | No schematic of the adapter is given. The test prints `WARNING (HARDWARE, Rev 0/1)` and does not run. So the known failures of these tests (#256, #270, #271) are Rev 2.x only. |

`test_w27c512_erase_at_the_datasheet_vcc` is also a known failure for #268:
at the database rail of 12 V the erase gives no pulse.

## Findings outside the firmware

- **P28F001BX-T/-B pin map** ([#267](https://github.com/henols/firestarter/issues/267), host): pin 30 is RP# (28F001BX.pdf
  p.7 and p.8). RP# low puts the part in deep power-down. `DIP32_28F020` does
  not hold bus line 20 high, so the part does not respond.
  `test_ds_flash_intel` adds the static-high line itself. The CAT28F001P-T
  and -B rows have the same defect (`Memory_Datasheets/37/CAT28F001P.pdf`
  p.7, p.10).
- **M28F201 and M5M28F101A packages** (host database, note): the M28F201
  datasheet has no DIP package (`Memory_Datasheets/37/M28F201.pdf`). The
  M5M28F101AFP file gives the SOP, PLCC and TSOP parts, and the row is the
  DIP M5M28F101. The tests use the `DIP32_28F020` map of the rows.
- **SST28SF040A rows** (host database, note): the `SST28SF040,SST28SF040A`
  row also names the SST28SF040, and the 3.3 V row names the SST28LF040,
  SST28LF040A and SST28VF040. `Memory_Datasheets/36/SST28SF040A.pdf` covers
  only the SST28SF040A and the SST28VF040A.
- **W27C512 erase voltage** ([#268](https://github.com/henols/firestarter/issues/268), host
  database): VPE is 14 V (W27C512.pdf p.4). The row has no `erase_mv`, so the erase gets 12 V.
  `test_ds_eprom` uses the database rail. A second guard runs the erase at 14 V, so that the
  erase waveform (#255) stays covered.
- **24-pin rows** ([#270](https://github.com/henols/firestarter/issues/270), host database):
  the VPP or pulse width of nine 24-pin rows is not the datasheet value
  (see the known failures). `tools/DECODE-NOTES.md` §10 explains the 18 V
  rows.
- **TMS2716** ([#272](https://github.com/henols/firestarter/issues/272), shield): a
  three-supply part on the 2716 pin map. The shield cannot supply VBB -5 V or
  VDD +12 V, so the test gives only a warning.
- **TMS2532** (host): the `2532` row has A11 on pin 18 and PD/PGM on pin 20
  (`Memory_Datasheets/27/TMS2532.pdf` p.2). The shield drives these pins as
  /CE and /OE, and the host refuses the row. The model has self-tests only.
- **AT29C256 and AT29LV256 rows** ([#277](https://github.com/henols/firestarter/issues/277),
  host database): the pin map swaps /WE (pin 1) and A14 (pin 27). The
  AT29LV256 row also has the AT29C256 chip ID 0x1FDC. The datasheet code is
  1F/BC (`Memory_Datasheets/08/AT29LV256.pdf` p.4, p.9).
- **AT29LV256** (host): the host refuses the row, because the part needs
  VCC 3.0-3.6 V. The I/O lines must stay at or below 3.6 V (p.3), and the
  shield drives them at 5 V. The model has self-tests only.
- **Parts with no row** (note): the W29C010M and W29C512A have no row of
  their own. The `W29C010,...` and `W29C512,W29EE512` rows name other
  parts. Their models have self-tests only.
- **AT29C040 row** (note): `Memory_Datasheets/09` has the AT29C040A only.
  No file gives the AT29C040 (chip ID 0x1F5B), so it has no test.
- **Packages** (note): the W29C040 and W29C512A files give the PLCC and
  TSOP pins only. The AT29LV256 file draws the PLCC and TSOP pins only. The
  PLCC numbers of the W29C040 and W29C512A agree with the 32-pin DIP map.
- **Datasheet conflicts** (a rule takes the less strict value):
  - AT29C256: the chip erase is 10 ms (p.1). The Atmel note gives 20 ms
    max for the AT29 family. The model takes 10 ms.
  - AT29LV256 (p.2 against p.7 note 3) and AT29C040A (p.2 against p.9 note
    3): a byte that is not loaded reads FFh, or it is indeterminate. The
    model takes FFh, so a full sector is not a rule on these parts.
  - W29C040: TBLC max is 150 us in the table (p.12) and 200 us in the text
    (p.3). The model takes 200 us. The lockout byte of the last 16K is at
    3FFFFH (p.9), and the history says that A4 changed it to 7FFFF (p.20).
    The model takes both.
  - W29C512A: VDD is 5 V +-10 % (p.5) or +-5 % (p.9, p.11). The model
    takes +-10 %. The AT29C256 and AT29C512 -70 grades need +-5 %. The
    model takes the +-10 % of the other grades.
  - NMC27C16B: p.7 allows 25 pulses, Figure 1 on p.6 stops at 5. The model
    allows 25.
  - Am2716B: p.5 and p.13 give an active-high program pulse, p.6 Table 1
    gives low. The model takes the active-high pulse. VCC to program is
    6.0 V (p.5, p.12) or 5.0 V (p.11). The model accepts 4.75-6.25 V. tAH is
    2 us (p.12) or 0 (p.13). The model takes 0.
  - Intel 2732 (`Memory_Datasheets/30/2732.pdf`): the file gives VPP 25 V
    with no tolerance, no minimum pulse width and no VPP absolute maximum.
    The model has no rule for a value that the file does not give.
  - IS28F010 (`Memory_Datasheets/37/IS28F010.pdf` p.8): the flowchart box
    "Apply VPPL" before the erase is a misprint. The comment column says
    that VPP ramps to VPPH. The model takes VPPH.
  - MBM28F010: p.8 rates VPP at 14.0 V, p.9 note 2 gives 13.5 V with
    overshoot. The model takes 14.0 V.
  - M28F101: the erase limit is 1000 pulses for grade 1 and 6000 for
    grades 3 and 6 (p.17). The chip ID does not give the grade. The model
    takes 6000.
  - MX28F1000P: the text gives the block load window as "30ms" (p.9), the
    table as 30 us (p.14). The MX28F2000P and MX28F2000T text gives 30us.
    The model takes 30 us. tBAL is 100 us on the MX28F2000P and MX28F2000T
    (p.14), and the flowchart waits 200 us (p.21). The rule takes 100 us.
  - MX28F parts: VPP is rated 13.5 V (p.11), and p.13 note 2 says "must
    not exceed 14V including overshoot". The model takes 14.0 V.
- **Datasheet gaps** (no rule):
  - AT29C256: the chip erase with /OE at VH has no time. The model erases
    at once and has no time rule. The Atmel note does not say if DATA
    polling works during the chip erase. The model gives the toggle bit.
  - AT29 parts: no A9 rating apart from "all inputs 6.25 V", and the
    hardware ID needs 12.0 V +-0.5 V on A9. The model takes 12.5 V. The
    AT29LV256 gives no VCC absolute maximum.
  - Winbond parts: VHH is 12 V with no tolerance. The model takes +-0.5 V.
    The W29C010M and W29EE011 give no A9 rating. The model takes 12.5 V.
    The files do not say what a read during the page load gives, or what a
    byte of another page in the load does. The W29C040 and W29C512A give
    no TBLCO: the load ends at TBLC.
  - W29C010M: the outputs are at 3.3 V level (VOH max 3.4 V, p.9). The
    socket reads logic levels, so the model does not check this.
  - Am28F0x0A, MX28F and SST28SF040A: a code that is not in the command
    table, and a write during an operation (except the AMD Reset). The
    model ignores them.
  - Am28F0x0A: the erase time limit of DQ5 (p.31 gives 10 s without the
    pre-program). MX28F: tET of the 20H 20H erase, the data of the block
    address loads, the duration of the 60H erase.
  - HN28F101: no A9 rating apart from "all inputs 7 V" (p.7), and the
    identifier needs 11.5-12.5 V on A9 (p.5). The model has no A9 rating.
  - CAT28F001P: no block map (p.1 gives the block sizes only). The model
    uses the 28F001BX map. The file does not say that other codes are
    reserved, or which commands erase suspend takes. The model ignores
    such a write.
  - HN28F101 and M5M28F101A: no typical auto erase or auto program time
    for each poll. The model uses 1 s typical (HN28F101 p.12) and the
    M5M28F101A maximums (p.6).
  - TMS28F010A and the Am28F0x0 parts: the VPP rise and fall times are
    not modelled. The TMS28F010A gives a setup time for /E only (p.16), so
    the rule is for the rise.
- **/RESET on pin 1** ([#279](https://github.com/henols/firestarter/issues/279), host
  database): 19 rows of 256 KB parts with /RESET on pin 1 have no `nc`
  pins. The host does not drive bus line 21, so the part stays in reset. The
  N parts (`nc [1]`) have no /RESET and work.
- **Eon rows** ([#282](https://github.com/henols/firestarter/issues/282), host database):
  the EN29F512, EN29F010 and EN29F040 rows have the chip ID 0x0000.
- **NOR flash IDs and rows** (note):
  - The A29010 and the A29512 have the same codes 37h/A4h
    (`Memory_Datasheets/17/A29010.pdf` p.6, `Memory_Datasheets/17/A29512.pdf`
    p.7). The chip ID cannot tell them apart.
  - The W49F002 row also names the W49F002 and W49F002B. The
    `Memory_Datasheets/13/W49F002U.pdf` file gives the device code 0Bh for
    the W49F002U only.
  - No file gives the AT49F040T, AT49F040A, A29512A, EN29F040A,
    A29040A/B/C and M29F002BNB. Those names have no test.
  - The AT49F002A, MBM29F002 and W49F002U files give no DIP package. The
    tests use the `DIP32_SST39SF040` map of the rows.
- **NOR flash datasheet conflicts** (a rule takes the less strict value):
  - AT49F002A: p.7 note 1 gives A11-A0 for the command cycles, and note 2
    says that A11 is don't care. The model decodes A10-A0.
  - AT49F002: p.3 says that the boot block cannot be erased by a sector
    erase. p.5 note 4 says that a sector erase in MMB1 also erases PB1 and
    PB2. The model takes both.
  - Macronix MX29F002: the sector erase window is 30 us (p.8), and tBAL is
    100 us min (p.20, p.21). The model takes 30 us.
  - MX29F002: the absolute maximum table gives A9 only (p.16), but the chip
    unprotect puts VID on /OE (p.15). The model takes 13.5 V on /OE.
  - PM29F002: p.4 says read I/O0 for the lock status, Table 4 (p.7) gives
    00h and 01h. The model takes the byte.
  - The VID range and the A9 rating differ between the tables of some
    parts (for example A29002 p.4 against p.16). The model takes the wider
    range.
- **NOR flash datasheet gaps** (no rule, or a value that the model must
  have):
  - The AS29F002 and MBM29F002 files give no chip erase time. The model
    uses the sector erase time (8 s and 1 s).
  - The Macronix files give no erase suspend latency. The model suspends
    in 1 us.
  - The Am29F010B, EN29F and PM39F files do not say which address bits the
    command cycles decode. The model decodes A10-A0.
  - The V29C51002 gives no chip erase maximum (p.5). The M29F002 gives no
    block erase maximum (p.21).
- **SRAM and NV SRAM rows** (#285-#288 above, host database), and notes:
  - The 3.3 V parts (DS1230W, M48T128V, M48T512V) have rows, but the host
    refuses a 3.3 V part without `--force`. The shield gives 5 V, above
    their absolute maximum of 4.6 V (`Memory_Datasheets/40/DS1230W.pdf` p.3).
    They have self-tests only.
  - The database names the M48T35AY, not the M48T35 or M48T35Y of
    `Memory_Datasheets/39/M48T35.pdf`. Those two have self-tests only. The
    BQ401x rows name the Y parts only.
  - The host allows `write`, `read` and `verify` on a volatile SRAM row
    ([#304](https://github.com/henols/firestarter/issues/304)). Only the
    RAM test keeps the data, so the tests run only the RAM test on these
    parts.
  - The rows `DS1220`, `DS1225` and `DS1230AB,DS1230Y` do not tell the AB
    and the Y parts apart. Their VCC ranges and trip points differ. The
    tests run both specs on each row.
  - `DIP24_6116` has no static-high pin. On Rev 0/1 socket pin 28 (VCC of a
    24-pin part) comes from JP1 at 5 V. On Rev 2.x the part has no VCC
    ([#302](https://github.com/henols/firestarter/issues/302)).
- **SRAM and NV SRAM datasheet conflicts** (a rule takes the less strict
  value):
  - M48T08, M48T35, M48T512Y: the write protection ends at "VPFD (min)
    plus tREC (min)" and also at "tREC after VCC exceeds VPFD (max)". The
    model takes tREC after VPFD max.
  - M48T59: p.4 gives the clock as 8 bytes, and Table 11 (p.9) gives 16.
    The model takes 16. Alarm code 0000 (p.12) is the date match.
  - M48T02 p.13: the user sets FT "using the same method used to set the
    clock", and also "it is not necessary to set the WRITE Bit". The model
    takes both.
- **SRAM and NV SRAM datasheet gaps** (no rule, or a value that the model
  must have):
  - The Dallas DS12xx parts give no delay from VTP to the protection. The
    DS1220Y and DS1225Y give VTP typ 4.25 V only.
  - The M48T parts do not say if W, R and the "0" bits read back. The
    M48T128Y shows FT in Table 11, but no page describes it.
  - M48T59: no page says what clears WDF, or which flag bits a write
    changes.
  - The VCC slew rates and the battery-backup alarm are not modelled: the
    socket switches VCC between 0 V and 5 V at once.
- **X2864A t_BLC** (not checked): the maximum is 20 us (X2864A.pdf p.6).
  The virtual clock cannot check a maximum time.
- **SST29EE010 chip erase** (note): during the erase only the Toggle Bit is
  a valid read (SST29EE010.pdf p.3). The firmware polls DQ7. The 50 ms
  minimum wait is longer than T_SCE (20 ms), so the poll reads after the end
  of the erase.
- **27C rows** (#290 above, host database), and notes:
  - The AMD, ST and Macronix rows give VPP 13 V. That is the top of
    12.75 V +- 0.25 V, so it is not a violation.
  - The 27128 extract ends at p.9 and has no identifier codes. The row
    chip ID 8989h cannot be checked, and the suite has no chip-ID test
    for it. The uPD2764 has no identifier (p.1), and its row has the chip
    ID 0.
  - The `DIP32_27C801` rows (AM27C080, M27C801, ATMEL AT27C080) have A19
    on chip pin 1. The jumper rules cut JP5 for them, so the pin-1 VPP node
    reaches no pin. The AT27C080 datasheet is not in the folder.
  - The SST27SF rows give a pulse of 50 us (#295). The MX26C rows give
    VPP 12 V, and the MX26C2000 row uses protocol 0x08 for a part with a
    command register (#296).
  - The app refuses the 27011 and AT27C011 rows
    ([#136](https://github.com/henols/firestarter/issues/136)). The suite
    sends the rows to the firmware directly.
  - The chip ID of the MX26C2000 row passes. The firmware puts A9 at the
    row VPP of 12 V, which is in VID 11.5-12.5 V.
- **27C datasheet conflicts** (a rule takes the less strict value):
  - AM27C080: the final verify is "at VCC = VPP = 5.25 V" (p.6). The
    verify row has OE/VPP at VIL (p.7). The model takes the read with G at
    VIL at VCC 5.25 V.
  - AM27C128: autoselect has A13 = X (p.6 note), and the text says all other
    address lines at VIL (p.5). The model takes A13 = X.
  - MX27C4000A: the verify row has /CE at VIH (p.3), and the text has /CE
    at VIL (p.2). The model takes both.
  - MX27C1000A: the program inhibit text gives the pulse on /CE (p.2), and
    the flowchart gives it on /PGM (p.4). The model takes the overlap of
    /CE and /PGM low. tCES applies only to a pulse that starts on /PGM.
  - MX27C1000A, MX27C4000A: VERIFY ALL BYTES at VCC = VPP = 5.25 V (p.4),
    and 5 V +- 10 % in the text (p.2). The model checks 5.25 V +- 0.25 V,
    which includes 5 V.
  - uPD2764: VCC 6 V +- 0.25 V (p.3) and +- 5 % (p.2 footnote). The model
    takes +- 5 %.
  - 2764, 27128: at X = 15 the flowchart gives the 60 ms pulse with no
    verify before it (p.7 Figure 3). The model accepts a verify read there,
    because a read changes nothing.
  - 27011: VH is 12.0 V +- 0.5 % (p.7 note 6), and VID is 11.5-12.5 V (p.9,
    p.11). The model takes 11.5-12.5 V. p.12 note 3 gives "four" pages, and
    p.1 and p.8 give eight. The part has eight.
  - AT27C011: the p.7 text gives 1 + 10 pulses, and the flowchart 1 + 9. The
    model takes 11.
  - SST27SF: VDD 5 V +- 5 % (p.2) and +- 10 % (p.9). The model takes
    +- 10 %. The SST27SF010/020 flowchart (p.22) reads with VPP at VPPH, and
    Table 5 needs VPP at VDD or VSS for a read. The model accepts both.
  - MX26C1000A: VID 11.5-12.5 V (p.9) and "12.75V" (p.2). The model takes
    11.5-12.75 V. Figure 1 (p.4) has a third "PROGRAM ONE 25us PULSE" box
    after LAST ADDRESS. The model follows the p.2 text (one overprogram
    pulse for each byte). The erase time is "around 1sec" (p.2) and 0.5 s
    (p.6, p.10). The model takes 0.5 s.
  - MX26C4000B: the verify has /CE at VIL (p.3) and at VIH (p.5 Table 1,
    p.13). The model accepts both. The total erase time is "3s" (p.3), and
    the flowchart allows 10 pulses of 500 ms. The model takes 10 pulses.
    The program VPP is 12.5-13.0 V (p.9) and 12.5 V +- 0.25 V (p.13). The
    model takes 12.25-13.0 V.
  - MX26C2000B: Table 2 (p.13) has no identifier command, and p.3 reads the
    device ID through the command register. The model gives the codes after
    90H. p.3 says "no integrated stop timer", and p.12 note 2 says that the
    part ends the pulse widths. tWHWH2 has a minimum only. The p.16 erase
    waveform has C0H after 20H 20H, and Table 2 and p.6 have A0H. The model
    takes A0H. The p.15 waveform has the title of the p.16 waveform, and p.16 the title of p.15.
- **27C datasheet gaps** (no rule, or a value that the model must have):
  - AMD Flashrite (AM27C64, AM27C128, AM27C256, AM27C020, AM27C080): the
    files have no programming AC or DC table and no flowchart. They refer to
    the EPROM Products Data Book, which is not in the folder. The pulse
    width range, the pulse limit and the setup and hold times have no rule.
    VCC 6.25 V has no tolerance, so the model takes 6.25 V.
  - M27C256B: the VPP of CHECK ALL BYTES (6 V and 4.2 V) is not given. The
    model accepts VPP = VCC (the read row) and the read range.
  - uPD2764: no tolerance for the 4 ms and 60 ms pulses, and no tOPW,
    tVCS, tOEH or tVR. No VCC sequence note. The model checks no
    overprogram width and no VCC sequence.
  - 2764, 27128: the standard method (one 50 ms pulse per byte) has no
    verify loop, no fail path and no final check. The model checks its
    width, its VCC and the VCC of its verify (p.4).
  - 27011, AT27C011: the page-select times (tCW, tWP, tWR, tDS, tDH, tCS,
    tWH, tRST, tRAV) are in ns. The virtual clock counts microseconds, so
    no rule checks them.
  - SST27SF: TVR of the SST27SF256 and the SST27SF010/020 is 1 us. Each
    read of the test driver (`bench27.h`) comes 1 us or more after a pin
    change, so a rule can not fail. The VPP and A9 rise times (TPRT, TART, 50 ns)
    have no rule. The file has no VCC-before-VPP note.
  - MX26C1000A: no VCC-before-VPP note, and no tOEH, tVR or tVPH. VCC
    5.5-6.0 V is in no algorithm, so the model reports it as a hardware
    limit.
  - MX26C4000B: the erase pulse width (tE on the p.12 waveform) has no row.
    The model takes tER 500 ms and the p.3 text.
  - MX26C2000B: tVPPR and tVPPF (500 ns) and the write times (tWP, tAS,
    tDS) are in ns. VCC1 6.0-6.5 V (p.10) has no use in the text, and the
    waveforms (p.15, p.16) give 5 V. The model accepts both.
- **28C rows** (#258, #269, #298, #299 above, host database), and notes:
  - `Memory_Datasheets/05/X2864A.pdf` is the same scan as `X2864A.pdf`.
    `Memory_Datasheets/06/AT28C256.pdf` is Atmel 0006F, an older revision
    than `AT28C256.pdf`. The values of the -15 part are the same. The old
    cites stay.
  - The AT28C040 row has a page size of 128. The part has a 256-byte page
    (p.1, p.3). A load of 128 bytes is in one page, so the write passes.
  - `DIP28_28C64` has pin 1 as NC. On the AT28C17 and AT28C64 it is the
    RDY/BUSY output (p.3). The firmware holds bus line 15 low, so no rule
    breaks. The AT28C17 pins 2 and 23 are NC, and the map gives A12 and A11.
    The part ignores them.
  - The 28C16A row has `vdd_mv` 3300. The datasheet gives VCC 5 V +- 10 %
    (p.2), and 3.3 V only as the typical write-inhibit trip (p.6).
  - Some row names have no data in these files: AT28HC16, AT28HC16L,
    AT28C16F, AT28C17F, AT28C64F, AT28C040E, and the AT28C64B in the AT28C64
    row (ps=1). The AT28C64B has its own row with ps=64.
  - The software erase of the AT28C010 and AT28C040 uses the code of
    `AT28C_Software_Chip_Erase.pdf`. The datasheets name the erase but do
    not give the bytes.
- **28C datasheet conflicts** (a rule takes the less strict value):
  - X2864A: tWC is in the Min column (p.4), and p.6 gives typ 5 ms, max
    10 ms. The model takes 10 ms max. The p.6 waveform starts tWC at the
    first /WE fall, and p.7 when no /WE fall comes for 20 us. The model
    follows p.7.
  - X28C256: a page is two to 64 bytes (p.3) and one to 64 bytes (p.6). The
    model takes one to 64. The -35 grade (p.24) has no AC column. The
    standby current is 200 uA (p.1) and 500 uA max (p.10).
  - CAT28C256: the title says "32K-Bit" (p.1). The part is 32K x 8. tBLC
    starts at the /WE rise (p.5 note 4), and at the /CE rise in Figure 5
    (p.7). The socket ends a write at the first rise of /CE or /WE.
  - AT28C040: the identification area is "256 bytes" (p.2, p.3) at
    7FF80H-7FFFFH (128 bytes). The model takes the address range. p.8 note 4
    gives "1 to 25 bytes", and the page is 256 bytes. The model takes 256.
  - AT28C17: p.10 gives the 28S SOIC as "24-Lead", and p.9 as "28-Lead".
  - AT28C64: the p.11 ordering table of the AT28C64X has no 120 ns part, and
    the "Valid Part Numbers" table has one.
  - 28C16A: the endurance is 10^4 cycles (p.1) and 1M (p.3). It is not a
    model value.
  - X2816A: tWC is in the Min column (p.4), and p.1 gives "10ms Max". The
    model takes 10 ms max.
- **28C datasheet gaps** (no rule, or a value that the model must have):
  - The times in ns (tWP min, tAS, tAH, tDS, tDH, tOEH, tDB 50 ns) have no
    rule. The virtual clock counts microseconds.
  - The VCC sense and the /WE noise filters have no rule. The power-up
    delays (tPUW, tINIT) are rules. Most datasheets give them as typical
    values (5 ms typical), and the model uses the typical value as the
    minimum. The 28C16A and the X2816A give no power-up delay.
  - The RDY/BUSY pull-up value and its release time are not given.
  - A write during the cycle is not given on several parts. The model
    applies the `t_wc_write` rule of the AT28C256 (p.10) to them.
  - The X2864A and X2816A mass program and erase modes have no data (p.7,
    p.6).
  - The CAT28C256 tBLC min of 0.1 us is below the clock step.
  - The X28C256 gives no busy time after a protected write. The model
    gives none.
  - The SDP of the AT28C010 and AT28C040 names A0-A14 (p.8). A15-A18 are
    not given. The firmware sends 0 on them.

## Shield model gaps

- The VPE drop (latch bit 0) has no value on either revision (RV1 is a
  trimpot). The socket gives the rail value on every routed pin.
- The drop of the VCC switch transistors (MMBT3906) on Rev 2.x is not given.
  The socket gives 5 V.
- The adapter for VPP on socket pin 25 of a Rev 0/1 shield has no
  schematic. The tests of the 24-pin parts with VPP on pin 21 print a
  warning on Rev 0/1 and do not run.
- The firmware measures VPP with a different voltage ladder on Rev 0. The
  socket does not model the measurement, so the Rev 0 ladder is not tested.
- The repository has no KiCad file for Rev 2.2. The socket takes the nets
  of Rev 2.0, 2.1 and 2.3, which are the same.

## Add a suite or a part

1. Read the datasheet. Find the mode table, the command table, the program
   flow chart, and the DC and AC tables.
2. Write the feature matrix of the part in the parts file of the model
   (`_shared/ds_models/<model>_parts.h`): every function, with its pages and
   rule keys.
3. Write or extend the model in `_shared/ds_models/`. Cite the PDF page of
   each rule. Give the pins that can have a high voltage in
   `high_voltage_pins()`.
4. Add self-tests to `test_ds_models`: one reference test per matrix row and
   one negative test per rule.
5. Add a spec for the part to the parts file. In the suite, use the database
   VPP and the database flags (`DB_FLAGS_*`). For the pin map, add the part to
   `tools/pinmap/ds_rows.toml` in the meta repository and run
   `tools/pinmap/sync_to_subrepos.sh`. Then use `HOST_<id>.bus` and
   `HOST_<id>.pins` (see "Pin maps").
6. Copy `host_stubs.cpp` from an existing `test_ds_*` suite.
7. Add the suite to `test_filter` and to `shared_build_flags` (`-I`) in
   `[native_base]` in `platformio.ini`. When the suite has a
   `DS_KNOWN_FAILURE`, also add it to `[env:native_ds_strict]` and
   `[env:native_ds_rev01]`.
8. Break the handler on purpose in one place and make sure that a test
   fails. Then undo the change.
