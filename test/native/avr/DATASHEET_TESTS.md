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

## Four rules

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
   revisions"), and the bus line of each socket pin from the host pin-map
   contract (`pin_conversions` in `firestarter_app`). It takes the routes of
   the board, not the jumper settings (see "Routes").
4. **Every assertion comes from a datasheet or a schematic.** A rule of the
   firmware design is not a rule of the part. So a test does not check:
   - a message ID or the fields of a message.
   - the state of the regulator and the routes when the command ends.
   - that the part is idle, or in a mode, when the command ends, unless the
     datasheet flow has that step.
   - the number of commands or cycles that the firmware uses, unless the
     datasheet algorithm gives it.
   - a refusal by the firmware.

   A test can check the result of the datasheet flow. Examples: the data in
   the part, the pass or fail at the end of a flowchart, and the meaning of a
   status byte. A non-vacuity check (the command reached the part) is a test
   check, not a rule.

## Data in both directions

A protocol test checks the data in the part:

- After a write, the model must hold each byte that the host sent. Each
  byte outside the range of the write must keep its old value
  (`assert_holds()` in `_shared/ds_harness.h`). A datasheet flow that
  erases first gives the erase result outside the range.
- After a read, the host must get each byte that the model holds. The test
  writes `address_pattern()` into the cells (`read_seeded()`). A change of
  one address bit changes the byte, so a stuck or swapped address line
  gives wrong data.

Each part with a database row has a write and a read test in its suite
(`test_<part>_read`). These two checks find a wrong pin map, a wrong select
line or a wrong mode only if the model decodes its pins as the datasheet
does. So the spec of each part holds the truth table of its datasheet (see
"Truth tables").

## Known failures

A test that the system fails is a known failure. Its assertions stay strict.
Each known failure has an issue in `henols/firestarter`, and its first line is
`DS_KNOWN_FAILURE("#NNN", "reason")` (`_shared/ds_harness.h`). The part
table of a suite (`_shared/ds_part_table.h`) has a list of `ds::Known`
entries instead: each entry gives the part, the operation, the issues, the
rule keys, the reason, the shields and how the guard checks the run. The
table skips the test of that entry in the same way, and the entry also makes
its guard. A switch controls these tests:

| Command | `DS_KNOWN_FAILURES` | Known failures |
|---|---|---|
| `pio test -e native_ds` (beta release CI) | 0 (default) | Reported as `IGNORED`, with the issue and the reason. The run passes. |
| `pio test -e native_ds_strict` (beta release CI, informational) | 1 | Run, and fail until the fix. |

The suites run only on request and in the release of a beta tag (`3.3.1b1`).
`pio test -e native`, `build.yml` and the release of an rc or a stable tag
do not run them. In the beta release, a failure of `native_ds` stops the
release. The strict run is an informational step that does not fail the
job. So a release is possible while a protocol is
broken, and the work on the firmware continues.

Each test runs once on each shield revision (see "Shield revisions"). Some
known failures occur on one shield revision only. Such a known failure is a
`ds::Known` entry with its shields (`DS_REV2`, `DS_REV01`, 0 for every
shield):

- On the shields of the entry, the test is skipped and its guard runs. On
  each other shield the test runs as a normal test and must pass, and the
  guard does not run.
- Use it for a defect that software can fix. A limit that only a shield
  change can remove is a warning (see "Warnings").
- When more than one entry matches the part, the operation and the shield,
  the test has the issues, the rule keys and the reasons of each entry. So a
  Rev 2.x entry gives only what Rev 2.x adds. The first entry that matches
  gives the guard (`Known::guard`), so the entry for every shield comes
  first.
- A scenario test with its own name uses `ds::run_known()` with a `Known`
  list (for example the AT28C256 scenarios of `test_ds_eeprom28c`).

### Guard tests

A skipped test cannot see a regression. So each known-failure scenario also
has a guard test (`..._breaks_only_tracked_rules`) that runs in every run of the suites. The
guard runs the same scenario and asserts:

- that each FIRMWARE violation has a rule key that the issue tracks
  (`DS_ASSERT_ONLY_TRACKED_VIOLATIONS`). A new violation fails the guard.
- non-vacuity: the command reached the part (for example a program pulse,
  an Erase Confirm or a data byte).
- the response code, only where the datasheet gives the result: OK when the
  flow passes, `RESPONSE_CODE_ERROR` when the flowchart ends at FAIL. A
  guard does not keep a result that comes from the defect.
- the parts of the datasheet flow that the firmware does correctly (for
  example exactly 25 pulses before FAIL).

The guard does not replace the strict test.

The guards of #303 (the power-up time on Rev 2.x) in `test_ds_eeprom28c`
and `test_ds_flash_5v_page` run the scenario again on a part that has no
power-up time (`ds::no_power_up(spec)`, and `Known::repaired` in a part
table). Then they make every assertion of the strict test. So a
guard shows that the firmware does all other steps correctly. The SRAM
guards of #303 check the rule key `tREC`.

### To fix a known failure

1. Fix the firmware (or the database row, or the shield).
2. Run `pio test -e native_ds_strict -a "-n <test name>"` and make sure that the test passes.
3. Remove the `DS_KNOWN_FAILURE` line (or the `ds::Known` entry) and the row
   in the table below. Remove the rule keys of the issue from the guard.
   Close the issue.

Do not add `DS_KNOWN_FAILURE` to a test that passes. A new known failure
needs an issue and a row in this table. A HARDWARE rule is not a known
failure: it is a warning (see "Warnings" below). Each known failure must
have a FIRMWARE cause, that is, a defect that the firmware or the host
database can fix.

| Issue | Tests | Datasheet | Divergence |
|---|---|---|---|
| [#251](https://github.com/henols/firestarter/issues/251) | the M27C512 writes, `test_m27c1001_write`, `test_2764a_write`, `test_m2732a_write`, `test_nmc27c32b_write`, `test_nmc27c32b_nsc_write`, `test_am2732b_write`, `test_m27c256b_write`, `test_m27c801_write`, `test_mx27c1000a_write`, `test_mx27c4000a_write`, `test_<part>_write` of `2764`, `27128`, `upd2764`. Also `test_<part>_write` and `test_<part>_write_in_page_7` of `27011`, `at27c011`, `test_<part>_write` of `sst27sf256`-`020`, and `test_<part>_write` of `mx26c1000`, `mx26c4000` (the SST27SF parts also key `tAH`) | `Memory_Datasheets/19/27011.pdf` p.11, `Memory_Datasheets/19/AT27C011.pdf` p.6, `Memory_Datasheets/22/SST27SF256-512-010-020.pdf` p.11, `Memory_Datasheets/25/MX26C1000A.pdf` p.10, `Memory_Datasheets/25/MX26C4000B.pdf` p.13. Also `Memory_Datasheets/18/M27C256B.pdf` p.18 Table 11, `Memory_Datasheets/23/M27C801.pdf` p.8 Table 11, `Memory_Datasheets/26/MX27C1000A.pdf` p.7, `Memory_Datasheets/21/2764.pdf` p.8, M27C512.pdf p.16 Table 13, M27C1001.pdf p.17 Table 11, 2764A.pdf p.8, `Memory_Datasheets/30/M2732A.pdf` p.6, `Memory_Datasheets/30/NMC27C32B.pdf` p.5, `Memory_Datasheets/29/AM2716B-AM2732B.pdf` p.12 | tDH and tVR are 2 us. The next latch write changes the data pins 1 us after the pulse, and no delay guarantees 2 us. The SST27SF parts have tAH and tDH 1 us. The firmware changes the address and the data pins less than 1 us after the pulse. |
| [#252](https://github.com/henols/firestarter/issues/252) | `test_m27c1001_write`, `test_2764a_write`, key `verify_mode` only: `test_<part>_write` of `am27c256`, `m27c256b`, `am27c128`, `am27c64`, `am27c020`, `mx27c1000a`, `mx27c4000a`, both keys: `test_<part>_write` of `2764`, `27128`, `upd2764`. Both keys also: `test_<part>_write` and `test_<part>_write_in_page_7` of `27011`, `at27c011`, `test_<part>_write` and `test_<part>_erase` of `sst27sf010`, `sst27sf020`. Key `verify_mode` only: `test_<part>_write` of `mx26c1000`, `mx26c4000` | M27C1001.pdf p.9, p.10, p.17 Table 11, 2764A.pdf p.5, p.8, p.9, the verify row of each part in `Memory_Datasheets/18`, `19`, `20`, `21`, `22`, `24`, `25`, `26` | The pulse must be on /PGM with /CE already low (2 us). The firmware holds /PGM low and pulses /CE, so no byte programs. The verify needs VPP at the program level, the firmware switches VPP off. The 2764A also needs a 3X ms overprogram pulse (#289). The AMD and Macronix /PGM parts accept the pulse on /CE with PGM# low, because the program row is CE# and PGM# at VIL. So they break only `verify_mode`. The 27011, the AT27C011 and the SST27SF010/020 need the pulse on /PGM (tCES 2 us or 1 us). On the SST27SF010/020 the erase pulse is on /PGM too, so the erase does not erase. The MX26C parts break only `verify_mode`. |
| [#255](https://github.com/henols/firestarter/issues/255) | `test_w27c512_erase`, `test_<part>_erase` of `sst27sf256`-`020`, `mx26c1000`, `mx26c4000` (keys `erase_verify`, `erase_verify_mode`), the SST27SF writes, `test_mx26c1000_write`, `test_mx26c4000_write` | W27C512.pdf p.2, p.12, `Memory_Datasheets/22/SST27SF256-512-010-020.pdf` p.7, p.20-22, `Memory_Datasheets/25/MX26C1000A.pdf` p.6, `Memory_Datasheets/25/MX26C4000B.pdf` p.7 | The data pins must be high during the erase pulse, and an erase verify reads every byte. The firmware leaves the control-latch byte on the bus and does not verify. Smart Erase also gives a pulse only after a failed verify, and ends with a compare of all bytes to FF at 5 V. The SST27SF and MX26C erases also end with a read of every byte (the MX26C parts in the erase verify mode). The waveform of their erase pulse is #297. |
| [#256](https://github.com/henols/firestarter/issues/256) | `test_2716_write`, `test_tms2516_write`, `test_am2716_write`, `test_mbm2716_write`, `test_nmc27c16_write`, `test_nmc27c16b_write`, `test_am2716b_write` | 2716.pdf p.2, p.6, and the parts in `Memory_Datasheets/27` and `29` | The program pulse is CE high (PD/PGM high on the TMS2516). CE low is "program inhibit". The firmware pulses CE low for 500 us, so the part programs in the short CE-high gaps. |
| [#257](https://github.com/henols/firestarter/issues/257) | `test_2732a_write`, `test_m2732a_write` (guards, key `tPW`) | 2732A.pdf p.4, p.6, and `Memory_Datasheets/30/M2732A.pdf` p.6 | One program pulse of 20-55 ms (M2732A: 45-55 ms). The rows give 500 us. |
| [#270](https://github.com/henols/firestarter/issues/270) | `test_etc2732_write`, `test_mbm2732_write`, `test_tms2732a_write`, `test_nmc27c32b_nsc_write`, `test_nmc27c32b_write`, `test_am2732b_write`, `test_nmc27c16b_write`, `test_am2716b_write` (guards, key `tPW`) | the parts in `Memory_Datasheets/29` and `30` | The pulse width of the row is not the datasheet tPW. The AM2716, MBM2716 and NMC27C16 rows also have the wrong width, but their tests stop first at the pulse polarity (#256). |
| [#271](https://github.com/henols/firestarter/issues/271) | `test_nmc27c16b_write`, `test_am2716b_write`, `test_nmc27c32b_write`, `test_nmc27c32b_nsc_write`, `test_am2732b_write` | `Memory_Datasheets/29/NMC27C16B.pdf` p.6-7, `Memory_Datasheets/29/AM2716B-AM2732B.pdf` p.5, p.11, `Memory_Datasheets/30/NMC27C32B.pdf` p.6-7 | A fast algorithm: at most 25 (National) or 15 (AMD) pulses, the AMD overprogram pulse, and a verify of all bytes at VCC 5 V. Protocol 0x0B has no pulse limit for these parts, no overprogram pulse and no final check. |
| [#265](https://github.com/henols/firestarter/issues/265) | `test_am29f040b_chip_erase_that_takes_the_datasheet_maximum_succeeds`, `test_hy29f040a_sector_erase_that_takes_the_datasheet_maximum_succeeds` (guards: `test_am29f040b_slow_chip_erase_breaks_only_tracked_rules`, `test_hy29f040a_slow_sector_erase_breaks_only_tracked_rules`, key `command_during_erase`) | AM29F040B.pdf p.25, HY29F040A.pdf p.9-10, p.36 | Erase max is 64 s and 15 s. The firmware stops at 9 s (`FLASH_ERASE_TIMEOUT_MS`). After the timeout the firmware sends AA/55/F0. The HY29F040A takes a command in a running sector erase as a reset, and the data of the sectors is then not defined. |
| [#265](https://github.com/henols/firestarter/issues/265) (part table) | the part table of `test_ds_flash_nor_unlock`: `test_<part>_slow_chip_erase` of 30 parts, `test_<part>_sector_erase` of 10 parts and `test_<part>_chip_erase` of 5 parts. its `ds::Known` list has them (guards `..._breaks_only_tracked_rules`, key `reset_wait` on the M29F002 and M29F040B) | the erase maximum of each part (see the issue) | The maximum is 10 s to 64 s. The firmware stops at 9 s. On the M29F002 and M29F040B it then reads 3 us after the reset, and a reset that ends an erase needs 10 us. |
| [#280](https://github.com/henols/firestarter/issues/280) | every operation of `sst29sf512`, `sst29sf010`, `sst29sf020`, `sst29sf040`, `a29002t`, `a29002u`, `a290021t`, `a290021u`, `a29010`, `a29512` (guards `..._breaks_only_tracked_rules`, no key) | `Memory_Datasheets/14/SST29SF512-010-020-040.pdf` p.7, `Memory_Datasheets/16/A29002.pdf` p.11 note 4, `Memory_Datasheets/17/A29010.pdf` p.11 note 4 | The parts decode 555h/2AAh on A14-A0 (SST) or A11-A0 (AMIC). The firmware sends 5555h/2AAAh, and the part sees no command. |
| [#281](https://github.com/henols/firestarter/issues/281) | `test_<part>_sector_erase` of `sst29sf512`, `sst29sf010`, `sst29sf020`, `sst29sf040`, `w39f010`, `at49f040` (guards `..._breaks_only_tracked_rules`, key `no_sector_erase`) | `Memory_Datasheets/14/SST29SF512-010-020-040.pdf` p.7, `Memory_Datasheets/17/W39F010.pdf` p.8, p.10, `Memory_Datasheets/12/AT49F040.pdf` p.3 | The sector erase is SAX/20h (SST29SF) or PA/50h (W39F010). The AT49F040 has no sector erase. The firmware sends SA/30h. |
| [#282](https://github.com/henols/firestarter/issues/282) | `test_en29f010_chip_id`, `test_en29f512_chip_id`, `test_en29f040_chip_id` (guards `..._breaks_only_tracked_rules`, no key) | `Memory_Datasheets/17/EN29F010.pdf` p.5 and the same page of the EN29F512 and EN29F040 | The Eon code 1Ch is at 100h, and 000h gives 7Fh. The rows have the chip ID 0x0000, and the firmware reads at 0 and 1. |
| [#283](https://github.com/henols/firestarter/issues/283) | `test_<part>_lock_status` of the AT49F002 and AT49F002A parts, `at49f040`, `w49f002u`, `sst29sf512`-`040`, `f49b002ua`, `pm29f002t`, `pm39f010`-`040`, `s29c51002t`, `v29c51002t`, `w39f010` (guards `..._breaks_only_tracked_rules`, key `id_address`) | the lock status page of each part (see the issue) | The firmware reads 00002h and compares the whole byte to 01h. A top boot part has its status at 3C002h. Some parts have no lock status read. Some parts define only DQ0 (or DQ0 and DQ1). |
| [#284](https://github.com/henols/firestarter/issues/284) | `test_w39f010_chip_id`, `test_w39f010_lock_status`, `test_w49f002u_chip_id`, `test_w49f002u_lock_status` (guards `..._breaks_only_tracked_rules`, key `id_pause`) | `Memory_Datasheets/17/W39F010.pdf` p.13, `Memory_Datasheets/13/W49F002U.pdf` p.10 | A 10 us pause after the product ID entry and exit. The firmware reads after about 7 us. #260 is the same defect in protocol 0x05. |
| [#285](https://github.com/henols/firestarter/issues/285) | `test_<part>_write_read` of `m48t02`, `m48t12`, `m48t08`, `m48t18`, `m48t59`, `m48t59y`, `m48t128y`, `m48t512y` (guards `..._breaks_only_tracked_rules`, key `clock_reserved_bit`). `test_m48t59_read` and `test_m48t59y_read` (guards) | `Memory_Datasheets/39/M48T02.pdf` p.12, and Table 11 of each part | The top 8 bytes (16 on the M48T59) are the TIMEKEEPER registers. The row size includes them, so the write puts pattern bytes there. The pattern sets bits that must be 0, stops or starts the clock, and the bytes do not read back. A read of the M48T59 row also reads the flags register at 1FF0h, which holds its flags and not the seeded byte. |
| [#288](https://github.com/henols/firestarter/issues/288) | `test_fm1208_write_read` (guards, key `dynamic_refresh`), `test_fm1208_pin_map_matches_the_datasheet` | `Memory_Datasheets/40/FM1208.pdf` p.1-3, p.7-8 | The row gives 2048 bytes. The part is 512 x 8, and pin 22 (A9 on `DIP24_6116`) is D/NV. The writes above 1FFh wrap, and half of them go to the dynamic store, which needs a refresh every 1 ms. |
| [#289](https://github.com/henols/firestarter/issues/289) | `test_2764_write`, `test_27128_write`, `test_upd2764_write` (keys `max_pulses`, `tOPW`, `overprogram`), `test_at27c011_write`, `test_at27c011_write_in_page_7` (key `max_pulses`), `test_mx26c1000_write` (key `overprogram`) | `Memory_Datasheets/21/2764.pdf` p.7 Figure 3, p.8, `Memory_Datasheets/21/27128.pdf` p.7, p.8, `Memory_Datasheets/21/UPD2764.pdf` p.3, `Memory_Datasheets/19/AT27C011.pdf` p.7, `Memory_Datasheets/25/MX26C1000A.pdf` p.2, p.4 | At most 15 pulses of 1 ms, and a 4X ms overprogram pulse after a good verify. After 15 pulses, one 60 ms pulse and a verify. Protocol 0x07 gives 25 pulses (`eprom_rows.toml`) of the database width and no overprogram pulse. The AT27C011 algorithm gives at most 11 pulses. At VCC 5 V the MX26C1000A uses the On-Board algorithm, which ends with one 25 us overprogram pulse. |
| [#290](https://github.com/henols/firestarter/issues/290) | `test_2764_check_chip_id`, `test_m27c256b_2_check_chip_id` (guards, no key) | `Memory_Datasheets/21/2764.pdf` p.10 Table 2, `Memory_Datasheets/18/M27C256B.pdf` p.11 Table 3 | The 2764 row has the chip ID 8908h (the datasheet gives 89h 02h). The M27C256B(2) row has 158Ch (the datasheet gives 20h 8Dh). |
| [#291](https://github.com/henols/firestarter/issues/291) | `test_am27c256_write`, `test_m27c256b_write`, `test_mx27c4000a_write` (guards, key `bus_contention`), `test_mx26c4000_write` | `Memory_Datasheets/18/AM27C256.pdf` p.6, `Memory_Datasheets/18/M27C256B.pdf` p.11 Table 2, `Memory_Datasheets/26/MX27C4000A.pdf` p.3, `Memory_Datasheets/25/MX26C4000B.pdf` p.5 | The program verify row is /CE at VIH, /OE at VIL and VPP on: the outputs are on. The firmware switches VPP on with /OE low while the shield drives D0-D7, for about 1 ms. |
| [#293](https://github.com/henols/firestarter/issues/293) | `test_mx27c1000a_write`, `test_mx27c4000a_write`, `test_mx26c1000_write`, `test_mx26c4000_write` (guards, key `vpp_level`) | `Memory_Datasheets/26/MX27C1000A.pdf` p.3, `Memory_Datasheets/26/MX27C4000A.pdf` p.3, `Memory_Datasheets/25/MX26C1000A.pdf` p.4, `Memory_Datasheets/25/MX26C4000B.pdf` p.5 | The read row is VPP = VCC. The scan reads of the write have pin 1 at 0 V. |
| [#294](https://github.com/henols/firestarter/issues/294) | `test_<part>_write_in_page_7`, `test_<part>_read` of `27011`, `at27c011`. Each has a guard `..._breaks_only_tracked_rules`. The read guards track no key. The write guards track the keys of #251, #252 and (AT27C011) #289 | `Memory_Datasheets/19/27011.pdf` p.7 Table 1, p.8 Table 2, `Memory_Datasheets/19/AT27C011.pdf` p.2 | The part has 8 pages of 16 KB and the address pins A0-A13. A page-select write (pin 1 at VIH, /CE and /PGM low, /OE high, the page on D2-D0) selects the page. The firmware never writes the page register, so a write or a read above 3FFFh goes to page 0. The app refuses the 27011 rows ([#136](https://github.com/henols/firestarter/issues/136)). |
| [#295](https://github.com/henols/firestarter/issues/295) | `test_<part>_write` of `sst27sf256`-`020` (guards, keys `tPW`, `max_pulses`), `test_<part>_write_at_25us_breaks_only_tracked_rules` | `Memory_Datasheets/22/SST27SF256-512-010-020.pdf` p.11 Table 16, p.20-22 | TPW is 20-30 us, one pulse for each byte. The rows give 50 us. The model programs nothing with a pulse that is too long, so the firmware gives more pulses and the write fails after 25. At 25 us the SST27SF256 and SST27SF512 writes program, and only #297, #255 and #251 stay. |
| [#296](https://github.com/henols/firestarter/issues/296) | `test_mx26c2000_write`, `test_mx26c2000_erase` (guards, keys `vpp_level`, `reserved_command`) | `Memory_Datasheets/25/MX26C2000B.pdf` p.3, p.4, p.5, p.10, p.12 | The MX26C2000B has a command register (the 28F010 commands with VPP at VPPH), but its row uses the 27C pulses of protocol 0x08. The erase step writes with the rail at VPE (`vpp_level`). The program step gives the data bytes to the command register (`reserved_command`). The chip ID of the MX26C2000 row passes. |
| [#297](https://github.com/henols/firestarter/issues/297) | `test_<part>_erase` of `sst27sf256`-`020` (guards, keys `tVPH`, `tA9H`, `tCES`, `tCEH`), `test_<part>_erase` and `test_<part>_write` of `mx26c1000`, `mx26c4000` (keys `tPWE`, `tA9H`, `preprogram`), the SST27SF writes | `Memory_Datasheets/22/SST27SF256-512-010-020.pdf` p.7 Table 5, p.11, p.19, `Memory_Datasheets/25/MX26C1000A.pdf` p.6 Figure 3, p.10, `Memory_Datasheets/25/MX26C4000B.pdf` p.3, p.12 Table 2 | VPP and A9 must stay at the erase level 1 us after the pulse (TVPH, TA9H). On the MX26C4000B, A9 must stay 2 us after /CE rises (tEHA9L). The firmware switches every HV route off with the end of the pulse. The SST27SF010/020 erase is a PGM# pulse with CE# low (TCES, TCEH). The MX26C erase pulse is 0.5 s (MX26C1000A) or 500 ms (MX26C4000B). The MX26C1000A needs PROGRAM ALL 0 first, and one more pulse after the erase verify passes. The firmware gives one /CE pulse of 100 ms, and nothing erases. |
| [#310](https://github.com/henols/firestarter/issues/310) | The 24-pin writes: `test_2716_write`, `test_tms2516_write`, `test_am2716_write`, `test_mbm2716_write`, `test_nmc27c16_write`, `test_nmc27c16b_write`, `test_am2716b_write`, `test_2732_write`, `test_2732a_write`, `test_m2732a_write`, `test_etc2732_write`, `test_mbm2732_write`, `test_tms2732a_write`, `test_nmc27c32b_write`, `test_nmc27c32b_nsc_write`, `test_am2732b_write`. Also `test_2764_write`, `test_27128_write`, `test_upd2764_write` (guards, key `mode`) | the program row of each part | The program pulse needs VPP on the VPP pin. Protocol 0x0B switches the regulator on without the drop bit (`eprom.cpp`). Protocol 0x07 does the same for a row VPP above 17.38 V. So the rail is at VPE. With VPP at VPE the pulse selects no mode. |
| [#266](https://github.com/henols/firestarter/issues/266) | `test_am29f040b_polling_stops_when_dq5_reports_a_failure` (guard: `test_am29f040b_dq5_failure_breaks_only_tracked_rules`, no key) | AM29F040B.pdf p.13 Figure 3 | After DQ5 = 1 the algorithm reads DQ7 once more and fails. The firmware does not read DQ5 and polls until its own timeout. |
| [#259](https://github.com/henols/firestarter/issues/259) | `test_w29c020c_lock_status`, `test_at29c020_lock_status`, `test_at29c040a_lock_status`, `test_w29c040_lock_status` (guards: `test_w29c020c_lock_status_breaks_only_tracked_rules`, `test_<part>_lock_status_breaks_only_tracked_rules`, key `id_pause` of #260) | W29C020C.pdf p.4 and p.8 note (4), AT29C010A.pdf p.4, `Memory_Datasheets/09/AT29C020.pdf` p.4, `Memory_Datasheets/09/AT29C040A.pdf` p.4, `Memory_Datasheets/10/W29C040.pdf` p.8 | FF means "locked" and FE means "can be programmed". The firmware decodes them the other way. |
| [#260](https://github.com/henols/firestarter/issues/260) | `test_at29c010a_check_chip_id`, `test_w29c020c_check_chip_id`, `test_w29c020c_lock_status`, `test_<part>_check_chip_id` (`at29c020`, `at29c040a`, `at29c512`, `w29c040`, `at29c256`), `test_at29c020_lock_status`, `test_at29c040a_lock_status`, `test_w29c040_lock_status` (guards: `test_at29c010a_check_chip_id_breaks_only_tracked_rules`, `test_w29c020c_check_chip_id_breaks_only_tracked_rules`, `test_<part>_check_chip_id_breaks_only_tracked_rules`, key `id_pause`) | AT29C010A.pdf p.12; W29C020C.pdf p.8, and the parts in `Memory_Datasheets/08`, `09` and `10` | 10 ms (the AT29 parts) or 10 us (the Winbond parts) after product ID entry and exit. The firmware reads at once. The lock status read (`flash_util_read_in_id_mode`) has the same defect. |
| [#261](https://github.com/henols/firestarter/issues/261) | `test_28f001bx_erase`, `test_cat28f001p_t_erase` (guards: `test_28f001bx_erase_breaks_only_tracked_rules`, `test_cat28f001p_t_erase_breaks_only_tracked_rules`, no key) | 28F001BX.pdf p.15, `Memory_Datasheets/37/CAT28F001P.pdf` p.9 | Erase works on one block at a time. The firmware erases only the block at address 0. |
| [#262](https://github.com/henols/firestarter/issues/262) | `test_28f001bx_main_block_erase_that_takes_the_datasheet_maximum_succeeds` (guard: `test_28f001bx_slow_erase_breaks_only_tracked_rules`, key `command_while_busy`) | 28F001BX.pdf p.14, p.32 | Main block erase max is 20.9 s. The firmware stops at 15 s. Then it writes FFH while the WSM erases, and the part does not recognize it. |
| [#264](https://github.com/henols/firestarter/issues/264) | `test_28f010_write_with_quick_pulse_programming`, `test_28f010_erase_with_quick_erase`, `test_28f010_check_chip_id` (guards: `test_28f010_write_breaks_only_tracked_rules`, `test_28f010_erase_breaks_only_tracked_rules`, `test_28f010_check_chip_id_breaks_only_tracked_rules`, keys `erase_setup` and `reserved_command`). Each part in `Memory_Datasheets/35` and `37` has the same tests: `test_<part>_write`, `test_<part>_erase`, `test_<part>_check_chip_id` and their three guards. The parts are `p28f020`, `p28f256a`, `p28f512`, `am28f010`, `am28f020`, `am28f256`, `am28f512`, `is28f010`, `tms28f010a`, `mbm28f010`, `m28f101`, `m28f201`, `hn28f101`, `m5m28f101a`. The M5M28F101A write has the key `erase_setup` only. | 28F010.pdf p.8 Table 3, p.11 Figure 5, p.12 Figure 6, and the command table and flowcharts of each part | The 28F010 has no status register. The firmware uses the 28F001BX algorithm, sends 20H D0H for erase, and sends 90H with VPP off. On the M5M28F101A, 50H is Auto Program (p.3). |
| [#273](https://github.com/henols/firestarter/issues/273) | `test_hn28f101_write`, `test_hn28f101_erase` (guards: `test_hn28f101_write_breaks_only_tracked_rules`, `test_hn28f101_erase_breaks_only_tracked_rules`, key `vpp_switch`) | `Memory_Datasheets/37/HN28F101.pdf` p.12 note 1 | CE, OE and WE must be high while VPP switches. The firmware switches VPP with /WE low. |
| [#274](https://github.com/henols/firestarter/issues/274) | `test_am28f010a_write`, `test_am28f010a_erase`, `test_am28f010a_check_chip_id`, the same for `am28f020a` (guards `..._breaks_only_tracked_rules`, no key) | `Memory_Datasheets/34/AM28F010A.pdf` and `Memory_Datasheets/34/AM28F020A.pdf` p.11 Table 3, p.12-17 | An embedded algorithm: 10H or 50H program, 30H 30H erase, DQ7, DQ6 and DQ5. The firmware sends the 28F001BX codes, which are not in the table, and reads the array as a status register. It sends 90H with VPP off. |
| [#275](https://github.com/henols/firestarter/issues/275) | `test_mx28f1000p_write`, `test_mx28f1000p_erase`, `test_mx28f1000p_check_chip_id`, the same for `mx28f2000p` and `mx28f2000t` (guards `..._breaks_only_tracked_rules`, key `t_bal` for write and erase) | `Memory_Datasheets/37/MX28F1000P.pdf`, `Memory_Datasheets/37/MX28F2000P.pdf`, `Memory_Datasheets/37/MX28F2000T.pdf` p.6 Table 1, p.9-10, p.14, p.21 | An auto algorithm with DQ7 and DQ6 and no status register. 20H D0H erases one block, and the poll must wait tBAL. The firmware polls at once, erases only the block at address 0, and reads FFH as "VPP low". It sends 90H with VPP off. |
| [#311](https://github.com/henols/firestarter/issues/311) | Every write and erase of protocol 0x10. The WSM parts: `test_28f001bx_write`, `test_28f001bx_erase`, `test_28f001bx_main_block_erase_that_takes_the_datasheet_maximum_succeeds`, `test_28f001bx_boot_block_write`, `test_28f001bx_program_error_fails_the_write`. Also `test_cat28f001p_t_write`, `test_cat28f001p_t_erase`, `test_cat28f001p_b_boot_block_write`. The other parts: `test_28f010_write_with_quick_pulse_programming`, `test_28f010_erase_with_quick_erase`. Also `test_<part>_write` and `test_<part>_erase` of the 28F010-kind parts (#264), `am28f010a`, `am28f020a`, `mx28f1000p`, `mx28f2000p`, `mx28f2000t`. Each has a guard (key `vpp_level`). | the bus operations table of each part: a write needs VPP at VPPH | `flash_intel.cpp` switches the regulator and P1 on without the drop bit, so the rail is at VPE. A write cycle needs VPP at VPPH (VPP). The WSM parts flag the program or erase (`vpp_level`). The 28F010-kind and auto parts ignore each command write. So these tests also show the command defects (#264, #274, #275) only after this fix. |
| [#276](https://github.com/henols/firestarter/issues/276) | `test_sst28sf040a_write`, `test_sst28sf040a_erase` (guards `..._breaks_only_tracked_rules`, no key) | `Memory_Datasheets/36/SST28SF040A.pdf` p.2-3, p.6 Table 4 | A 5 V SuperFlash: SDP unprotect with seven reads, 10H program, 20H D0H sector erase, DQ7 and DQ6. Protocol 0x10 has no such algorithm, and the firmware refuses a row with no VPP. The host refuses the row ([#154](https://github.com/henols/firestarter/issues/154)). |
| [#278](https://github.com/henols/firestarter/issues/278) | `test_w29ee011_check_chip_id` (guard: `test_w29ee011_check_chip_id_breaks_only_tracked_rules`, keys `id_entry_short` and `page_leave`) | `Memory_Datasheets/10/W29EE011.pdf` p.4, p.8 | The product ID entry is AA/55/80/AA/55/60 only. The firmware sends AA/55/90. The part takes the three bytes as data, and the firmware reads the array. |
| [#258](https://github.com/henols/firestarter/issues/258) | `test_x2864a_erase` (guard: `test_x2864a_erase_breaks_only_tracked_rules`, key `page_leave`). `test_<part>_erase` of `cat28c256` (no key), `x28c256` (key `page_leave`), `28c16a`, `at28c16`, `x2816a`, `at28c17`, `at28c64` (key `t_wc_write`) (guards `..._breaks_only_tracked_rules`) | X2864A.pdf p.6-7, `Memory_Datasheets/06/CAT28C256.pdf` p.9-10, `Memory_Datasheets/06/X28C256.pdf` p.6-8, `Memory_Datasheets/32/`, `Memory_Datasheets/33/` | The part has no software erase. The firmware writes the command bytes as data and reports success. On the X2864A and X28C256 the code bytes are one load in two pages. On a byte-write part each code byte starts a write cycle, and the next byte comes during the cycle. The 28C16A, AT28C16, AT28C17 and AT28C64 have a chip clear with /OE at 12 V (28C16A p.5, AT28C16 p.7, AT28C17 p.7, AT28C64 p.7). |
| [#298](https://github.com/henols/firestarter/issues/298) | `test_x28c256_write` (guard: `test_x28c256_write_breaks_only_tracked_rules`, key `t_dw`) | `Memory_Datasheets/06/X28C256.pdf` p.13, p.15 | tDW (10 us min) starts at the status read that shows the end of the cycle, and ends at the next /WE fall. The firmware starts the next page load 5 us after that read. |
| [#299](https://github.com/henols/firestarter/issues/299) | `test_x2816a_write` (guard: `test_x2816a_write_breaks_only_tracked_rules`, no key) | `Memory_Datasheets/32/X2816A.pdf` p.1, p.4, p.6 | The part has no DATA polling. During the cycle the outputs are high Z. The DQ7 poll reads FFh, so a byte with bit 7 set matches at once. The read-back during the cycle fails, so the write fails. The guard checks only that a write that passes holds the data. |
| [#303](https://github.com/henols/firestarter/issues/303) | Rev 2.x only. 0x0D: the write, erase and unlock tests of the AT28C256, AT28C64B and CAT28C64B, `test_<part>_write` of `cat28c256`, `at28c16`, `at28c17`, `at28c64`, `test_x28c256_read`, `test_cat28c256_sdp_lock`, `test_<part>_sdp_unlock` of `cat28c256`, `x28c256` (each with a guard that runs without the power-up time). Also in the lists of `test_x28c256_write`, `test_at28c256_sdp_lock_enables_protection`, `test_x28c256_sdp_lock` and of `test_<part>_erase` of `cat28c256`, `x28c256`, `at28c16`, `at28c17`, `at28c64`. The AT29C256 tests (0x05). 0x07: `test_<part>_read` of `sst27sf256`, `sst27sf512` (key `tPUR`). The SRAM part table: `ds1220ab`, `ds1220y`, `ds1225ab`, `ds1225y`, `bq4010y`, `ds1230ab`, `ds1230y`, `bq4011y`, and in the lists of `m48t02`, `m48t12`, `m48t08`, `m48t18`, `m48t59`, `m48t59y` (key `tREC`). | AT28C256.pdf p.10, AT28C64B.pdf p.4, CAT28C64B.pdf p.6, `Memory_Datasheets/06/X28C256.pdf` p.11, `Memory_Datasheets/06/CAT28C256.pdf` p.5, `Memory_Datasheets/08/AT29C256.pdf` p.3, `Memory_Datasheets/22/SST27SF256-512-010-020.pdf` p.10 (TPU-READ), the tREC of each NV SRAM | On Rev 2.x the VCC of a 28-pin part follows A17 (line 20). The VCC of a 24-pin part follows A13 (line 13). The firmware sets that line with the first address of a command. Then it writes at once: before tPUW or tINIT, or with /CE low in tREC. The firmware can wait for these times. |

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
   such as CS2), data, /CE, /OE, /WE or /PGM, and the level of VCC, VPP,
   /OE and A9 (see "Voltages").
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
2. `ds::attach(chip, bus, pins)` puts a model in the socket. `pins` is the
   package of the row (24, 28 or 32). A fourth argument gives the shield.
   The default is `ds::current_shield()`, the shield of the test run (see
   "Shield revisions"). The part
   gives the pin of its VPP (`Chip::vpp_pin()`), and the socket connects the
   route that reaches that pin (see "Routes"). `attach()` also resets the
   clock, the latches, every pin and the rail.
3. The latch bits select the level of the rail (see "Voltages"). The VCC
   pin of the part is LOGIC_HIGH or LOGIC_LOW as the shield revision
   supplies it (see "Shield revisions").
4. The part, not the test, gives the pins that can have a high voltage
   (`Chip::high_voltage_pins()`: `HV_A9`, `HV_OE`). For example, the M27C512
   allows A9 at VID for its identifier and for margin mode. When the rail is
   at VPP or VPE on a route that is not the VPP route, that the part does
   not allow, and that reaches a pin of the part, the socket records the
   FIRMWARE violation `stray_hv`. A jumper route reaches only the VPP pin of
   the part, so it never gives a stray level. So `DS_ASSERT_NO_VIOLATIONS`
   also checks for a stray high voltage.
5. `_shared/ds_models/*.h` holds one model per family. A model records each
   break of a datasheet rule as a violation with a rule key, a citation and a
   category (`Chip::rule()`, one record for each key).
6. `_shared/ds_harness.h` puts `delay()`, `delayMicroseconds()`, `millis()`
   and `micros()` on one virtual clock (`DsClock`). The clock calls do not
   go through fakeit, so a long poll loop does not record millions of calls.
7. `ds::run()` runs one command the way `firestarter.cpp` does. Before the
   command it sets the reading of the VPP measurement to the `vpp_mv` of the
   command, so the firmware check of the rail passes. The socket does not
   model the measurement.
   - A command with no data goes through the real dispatch of `loop()`:
     `eprom_read()`, `eprom_erase()`, `eprom_check_chip_id()` or
     `op_execute_simple_operation()`. Each ACK that the firmware waits for
     gets "OK" on the serial fake.
   - A write gives configure, INIT, MAIN for each block, END, and
     `command_done()` directly, because the data frames come from the test.
   - Just before `command_done()` it calls the `finish()` of the model, which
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
   requires. Each type of operation has one base test in
   `_shared/ds_base.h`: `ds::base_write()`, `ds::base_read()`,
   `ds::base_erase()`, `ds::base_chip_id()`, `ds::base_lock_status()` and
   `ds::base_command()`. Every suite uses them, so an operation has the same
   checks in each suite.
   - `ds::Target` is the bus configuration of the command: the protocol,
     the package, the pin map that the host sends (`bus`), the wiring of the
     part (`part_bus`, default `bus`), the sizes, the flags, VPP, the pulse
     and the page. `ds::row_target(protocol, HOST_<id>, DB_FLAGS_*)` makes
     one from a host row.
   - `ds::Expect` is what the run must show. The default is a strict test:
     no violation, `RESPONSE_CODE_OK` and the data. `Expect::guard(issues,
     keys)` makes the check of a guard. `.warn(issue)` reports the HARDWARE
     limits of the run first (see "Warnings"). `.fails()` and `.any()` give
     the result that the datasheet requires.
   - `ds::check()` makes the assertions in one order: the warning, the
     violations, then the response code.
   - A test for one bus configuration or one scenario sets up only what is
     special to it (for example the pulses that a byte needs, or SDP on), and
     then calls a base test.
   The part table of a suite (`_shared/ds_part_table.h`, `ds::run_part_table()`)
   makes `test_<part>_<op>` for each part and each operation of the suite.

A test sends the database VPP of the row, as the host does. The firmware
selects the level of the rail from the command (for example `eprom.cpp`
`eprom_hv_route_mask`).

### Voltages

A pin is at one of four levels (`ds::Level`, `_shared/ds_socket.h`). In the
tests each level always has the datasheet value for the pin and the mode.

| Level | Datasheet names |
|---|---|
| `LOGIC_LOW` | VIL, VSS, 0 V |
| `LOGIC_HIGH` | VIH, VCC |
| `VPP` | the program voltage (VPP, VPPH) |
| `VPE` | the other high voltages: VID, VHH, the erase voltage |

The voltage values, the diode drops, the rise, fall and settle times of the
rail, and the VPP measurement are not modelled. A model checks only which
level a pin has in each mode. A datasheet voltage that is not one of the
four (for example VBB -5 V and VDD +12 V of the TMS2716) is a HARDWARE rule.

The rail has one level at a time. The latch bits select it:

| Q7 (regulator) | Q0 (VPE_TO_VPP) | Rail |
|---|---|---|
| off | any | `LOGIC_HIGH` (+5 V through L1 and D1) |
| on | on | `VPP` |
| on | off | `VPE` |

On Rev 0/1, Q0 is also A16 (bus line 16). A mode that needs VPP on one pin
and VPE on another pin at the same time (for example the 28F001BX boot
block, or the M27C512 margin mode) is a HARDWARE rule.

### Routes

A pin gets the rail when the board has a route to that pin, with or without
a jumper. The tests do not use the jumper settings, and they do not check
the host jumper rules (`jumper_table.py`). A jumper route connects only to
the VPP pin of the part (`Chip::vpp_pin()`). Every other jumper is open.

| Route | Rev 2.2 | Rev 0/1 |
|---|---|---|
| /OE (socket pin 24) | Q2 (VPE_ENABLE) | Q2 |
| A9 (socket pin 26) | Q1 (A9_VPP_ENABLE) | Q1 |
| The P1 node (Q3, P1_VPP_ENABLE) | socket pin 1 (JP5), 3 or 25 (JP4) | socket pin 1 or 3 (JP3) |

The socket pin of a chip pin is chip pin + (32 - pins) / 2. When a P1 route
pin is not at the rail, it has the logic level of its bus line (socket pin 1:
line 21, 3: line 15, 25: line 11). A level that a pin needs but that no route
can give it is a HARDWARE warning. An example is VPP on socket pin 25 on a
Rev 0/1 shield.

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
self-test maps. `--verify` fails on a `pin_map(` call in a
suite without that comment.

Some parts have no row of their own. The suites use the row that an
operator selects for them: X2864A (X2864AP), TMS2516 (2516), 28F001BX
(P28F001BX-T), 28F010 (P28F010), HN28F101 (HN28F101P), 27011 (D27011),
MX26C1000A (MX26C1000), MX26C4000B (MX26C4000).

### Pinouts and the socket

A suite connects the model to the socket as the datasheet of the part
shows. It gives the firmware the bus of the row. So a row that puts a line
on a wrong pin gives wrong data in the read and write tests.

The spec of each part has a `pinout` field: the DIP drawing of its
datasheet, pin by pin, with the file, the page and the figure in `cite`.
`_shared/ds_models/pinout.h` has the format, the pin names, the socket table
and the check. The socket table gives the bus line of each socket pin. It
comes from `RURP_Rev2.3.kicad_sch` (`firestarter_app`
`datasheets/Memory_Datasheets/07`): the socket U5, the latches U2, U3 and
U4, and the nets between them. A self-test makes sure that the table agrees
with the socket model.

- `part_bus()` gives the bus of the datasheet wiring. `ds::wiring(spec, row)`
  gives that bus, or the row bus for a part whose datasheet has no DIP
  drawing.
- `check_pinout()` compares a row with the pinout. Each address line of the
  row must go to the pin with that address. Each address pin of the part
  must have a line. `rw_line` must go to /WE or /PGM, and `vpp_line` to VPP.
  A line that the row holds high must go to a pin that is high in a read
  (VCC, RESET#, RP#, CS2, /WE, /PGM, VPP or NC). RESET#, RP# and CS2 must be
  held high. The socket pins of /CE, /OE, D0-D7, GND and VCC must have those
  pins.
- `test_<part>_pin_map_matches_the_datasheet` runs the check for each part
  with a row. The message names each pin that differs.
- No row can serve a pin that sits on a fixed net of the socket with another
  function, or a supply that the shield does not have (VBB, or VDD next to
  VCC). A difference at such a pin is a HARDWARE warning with its shield
  issue (see "Warnings"). Every other difference fails the test.

Pin names that need a note:

- `VCC` is also a VDD that is the only supply (SST and Winbond parts).
- `PD` and `CS` are TI inputs (`Memory_Datasheets/27/TMS2516.pdf` p.2 mode
  table). PD/PGM selects the part as /CE does, so the /CE net takes it. /CS
  disables the outputs as /OE does, so the /OE net takes it.
- `Pinout::window` gives the bytes that the address pins reach when a page
  register selects the rest of the part (the 27011 and AT27C011: A0-A13,
  16 KB pages).

These datasheets give no DIP drawing. Their parts have no pinout, no
pin-map test, and the model uses the row bus:

- NOR flash: AT49F002A, AT49F002AN, AT49F002AT, AT49F002ANT, HY29F002T,
  MBM29F002T and MBM29F002B.
- Page flash: W29C040, AT29LV256 and W29C512A.
- Intel flash: M28F201 and M5M28F101A (see "Findings outside the firmware").
- SRAM: FM16W08. The HM6116 file is a scan, and pins 22 and 23 cannot be
  read.

A spec field that names a line of the part (for example `reset_line` or
`rp_line`) must agree with the pinout. A self-test checks each one.

### Shared operation tests

Many parts make the same bus cycles for one operation. For example, a read
depends only on the size and the address lines of the row. A trace run finds
these parts, and the part tables run one test for each group.

- The trace: a build with `-DDS_TRACE=1` (`_shared/ds_trace.h`) hashes each
  change of the socket pins with its time, each byte that the shield reads,
  and each frame to the host. `ds::run_test()` writes one line for each test
  to the file that `DS_TRACE_OUT` names. A trace build runs every part
  operation, also the members of the groups.
- The share key (`_shared/ds_shared.h`): all that a part operation sends to
  the firmware or attaches to the socket. That is the row, the datasheet
  wiring, the values of the part table and the known failure entry.
- A group: the parts of one suite and operation with the same trace and the
  same share key on each shield. Each test runs on each shield, so the trace
  has one line for each shield. `scripts/ds_shared_groups.py` finds the
  groups and prints them as the `kShared` list of each suite.
- The part table (`ds::run_part_table()` with a `ds::Sharing`) skips the
  members and makes the lead's check. The share key of a part operation has
  the `ds::Known` entry of the shield of the test.
- In a group, only the lead (the first part in the table) runs the test, and
  its guard. The members have no test for that operation. So the datasheet
  limits of a member for that operation are not checked.
- The lead's test first checks that each member still has the lead's share
  key. A member with another key (for example after a change of its row)
  fails the lead's test. `test_shared_groups_name_part_operations` checks
  that each part of the lists has the operation in the part table.
- Pin-map tests, chip ID tests and the tests that are not in a part table
  are not shared.

The lists have 118 groups. Their 261 members have no test of their own:
110 reads, 43 writes, 40 lock status reads, 28 chip erases, 18 slow chip
erases, 12 erases, 7 NV SRAM write and read tests, 2 sector erases and 1 SDP
lock. The NOR suite has 170 of them.

To make the groups again, run the trace build of the suites in strict mode
(so the known failures run too), and compare the lists with the trace:

```bash
rm -f /tmp/trace.txt
PLATFORMIO_BUILD_FLAGS=-DDS_TRACE=1 DS_TRACE_OUT=/tmp/trace.txt pio test -e native_ds_strict \
    -f '*test_ds_eprom' -f '*test_ds_eprom_24pin' -f '*test_ds_eeprom28c' -f '*test_ds_flash_5v_page' \
    -f '*test_ds_flash_intel' -f '*test_ds_flash_nor_unlock' -f '*test_ds_sram'
python3 scripts/ds_shared_groups.py /tmp/trace.txt --check   # each difference
python3 scripts/ds_shared_groups.py /tmp/trace.txt           # the new kShared lists
```

### Shield revisions

The socket models two shield revisions. The source is the KiCad files of
AndersBNielsen/Relatively-Universal-ROM-Programmer: rev0 `486f3d12`, rev1
`b84e9e0e`, rev2 `28e0239f`, rev21 `50a6ea4b` and rev23 `c2bd1116`. The
repository has only gerbers for Rev 2.2, so the socket takes the Rev 2.x nets
for Rev 2.2.

| | Rev 2.2 (`SHIELD_REV_2_2`) | Rev 0/1 (`SHIELD_REV_1`) |
|---|---|---|
| Bus line 16 (A16) | latch bit 5 | latch bit 0, also the VPE drop |
| Bus line 20 (A17) | latch bit 4 | latch bit 4 |
| Bus line 21 (A18) | latch bit 3, also the pin-1 VPP switch | latch bit 5, through D33 to socket pin 1 |
| Bus line 22 (/RW) | latch bit 6 | latch bit 6 |
| The rail | Q7 off: `LOGIC_HIGH`. Q7 on: `VPP` with Q0, else `VPE` | the same. Q0 is also A16 |
| P1 node routes (bit 3) | socket pin 1 (JP5), 3 or 25 (JP4) | socket pin 1 or 3 (JP3) |
| VPP on socket pin 25 (DIP24) | JP4 | No route. A HARDWARE warning: the test does not run. |
| VCC of a 28-pin part (socket pin 30) | +5 V while bus line 20 is high, else 0 V | +5 V (JP2) |
| VCC of a 24-pin part (socket pin 28) | +5 V while bus line 13 is high, else 0 V | +5 V (JP1) |
| VCC of a 32-pin part (socket pin 32) | +5 V | +5 V |

Rev 0 and Rev 1 differ only in the voltage ladder of the VPP measurement.
The socket does not model the measurement, so one shield model covers both.

Each test runs once on each shield in one build (`_shared/ds_shields.h`).
The name of the run ends in the shield: `test_m27c512_read_rev22` and
`test_m27c512_read_rev01`. `RUN_TEST` and the part tables add the suffix.
The names in this file have no suffix. `test_ds_models` gives the shield to
each self-test itself, so its tests run once and have no suffix.

When the VCC pin of a part goes from LOGIC_LOW to LOGIC_HIGH, the model
gets `Chip::vcc_switched()`. A model with a power-up time (tPUW, tINIT,
tPUR, TPU-READ, TPU-WRITE, tREC) records a FIRMWARE rule for an access in
that time. A model that loses data with VCC off (a volatile SRAM) loses it.
The socket records the FIRMWARE rule `vcc_off` when /CE is low, or the rail
is on a route of the part, while the VCC pin is LOGIC_LOW: every mode in the
mode table of a part has VCC at its operating level. With VCC off the part
does not drive D0..D7.

### Rule categories

| Category | Meaning | Assertion |
|---|---|---|
| FIRMWARE | The firmware or the host database can meet the rule. | `DS_ASSERT_NO_VIOLATIONS` |
| HARDWARE | Only a shield change can meet the rule. Examples: a level that is not one of the four, a level with no route to the pin, VPP and VPE at the same time. | `DS_WARN_HARDWARE_LIMITS`: a warning, not a failure (see "Warnings") |

A HARDWARE rule does not hide a FIRMWARE rule. For example, a boot block
write of the 28F001BX breaks `boot_block_rail` (HARDWARE), and the firmware
must still report the failed program.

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
  control-latch bits of the schematic, the level of the rail for each latch
  state (on Rev 0/1, Q0 is also A16), each route of each revision (the P1
  node to socket pins 1, 3 and 25, /OE and A9), the VPP pin of each part,
  the bus lines of the Rev 0/1 shield, the VCC of each revision and package,
  the `vcc_off` rule, the stray-voltage check, the high-voltage pins of each
  part, the read gating (also with /WE low and with the bus driven),
  `bus_contention`, the /CE-controlled and /WE-controlled write cycles, the
  bus lines in `Pins`, and that `ds::run()` sets the rail reading and calls
  `finish()`.
- `eprom27.cpp` drives the model with `_shared/ds_pins.h`, a pin-level driver
  with its own clock. Each matrix row has a reference test that does the
  function exactly as the datasheet shows (no violation, the documented
  result) and a negative test for each rule (that rule fires, with its page).
  A negative test changes one value of a reference waveform (`GTimes`,
  `MarginTimes`, `Erase`, `PrestoSteps`), so it breaks only one rule.
- `eprom27c.cpp` does the same for the 27C parts in `Memory_Datasheets/`
  folders 18, 20, 21, 23, 24 and 26. One driver takes every level and time
  from the spec, and a part list gives each part five tests (the algorithm,
  the read, the program inhibit, no final check, two pulses without a
  verify). Other tests cover the 27256 kind, the
  overlap pulse, the M27C256B verify and tQXGL, the M27C801 margin mode, the
  2764 standard method and its overprogram pulse at the pulse limit, and the
  identifiers. The driver and the per-part helpers are in `bench27.h`, so
  that `eprom27e.cpp` can use them too.
- `eprom27e.cpp` does the same for the paged and the electrically erasable
  27C parts in `Memory_Datasheets/` folders 19, 22 and 25: the 27011 and the
  AT27C011, the SST27SF256, -512, -010 and -020, the MX26C1000A and the
  MX26C4000B. For the 27011 and the AT27C011: the page-select write (pin 1
  at VIH, D2-D0, a /PGM pulse), the program and the read in other pages,
  and the page reset (pin 1 at VIL, or VCC off). For the SST27SF
  parts: one pulse of 20-30 us for each byte, and the chip erase with its
  setup and hold times. For the MX26C1000A: the fast algorithm and the
  On-Board algorithm with its overprogram pulse, and the erase with PROGRAM
  ALL 0, the erase verify after each pulse and one more pulse at the end.
  For the MX26C4000B: the erase verify that starts again at the failed byte.
- `eprom24.cpp` does the same for the 24-pin parts in `Memory_Datasheets/`
  folders 27-30. It covers the PD/PGM pulses of the TMS2516 and TMS2532,
  A11 on pin 18 of the TMS2532, the VPP switch rules of the AM2716, MBM2716
  and MBM2732, the fast algorithms of the NMC27C16B, NMC27C32B, AM2716B and
  AM2732B (pulse limit, overprogram pulse, final check), a pulse with VPP
  at VPE, which selects no mode, and the three supplies of the TMS2716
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
  product ID entry of the W29C010M and W29EE011, and the AT29LV256 with no
  SDP disable. It has a negative test for each `rule(...)`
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
  program first, the erase verify that starts again at the failed byte,
  tVPEL and tVCS. It has a negative test for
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
  functions: the read and the writes, the data retention, the power-fail
  protection and tREC. The M48T parts also get the clock tests,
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

### Truth tables

The spec of each part has a `truth` field. It is the mode table of the
datasheet (the bus operations, the mode selection or the truth table), row
by row. Its `cite` gives the file, the page and the table.
`_shared/ds_models/truth_table.h` has the format and `check_truth_table()`.

Each pin level is L, H, VPP, VPE or X. The check sets each X to L and to H.
When a row with fewer X values also gives a combination, the check uses
that row. For each row the check drives the pins of the model, and makes
sure that:

- the outputs are on only in a read, verify or identifier row.
- a read, verify or identifier row gives the cell or the identifier code.
- the model writes, programs or erases only in a write, program or erase
  row.
- an erase row changes 00h to FFh.
- only a row that the datasheet does not allow gives a rule violation.
- a row with VCC at L switches VCC off.

Some rows come after bus cycles: for example a NOR flash software ID row
comes after the ID command. The `before` hook of the family adapter writes
those cycles at the idle levels, before the row. A NOR flash table also has
the hardware autoselect rows (A9 at VID) and the reset rows (RESET# low: the
part ignores reads and writes, and the outputs are off).

`test_<part>_truth_table` in `test_ds_models` runs the check for each part.
When the model and the table do not agree, correct the model. Do not change
a table to agree with a model or with the firmware. A model must also not be
stricter than its datasheet. A row that the file does not give completely
(for example the 27128 identifier codes) is not in the table.

## Suites

| Protocol | Suite | Parts and datasheets | What the model checks |
|---|---|---|---|
| models | `test_ds_models` | the socket and every model | Self-tests (see above) |
| 0x06 | `test_ds_flash_nor_unlock` | Am29F040B, Am29F002BT, Am29F002NBT, HY29F040A, SST39SF040. From `Memory_Datasheets/` 12-17: AT49F002(N)(T), AT49F002A(N)(T), AT49F040, W49F002U, SST29SF512-040, Am29F010B. AMIC A29002T/U, A290021T/U, A29010, A29512, A29040. AS29F002T/B, F49B002UA, HY29F002T, M29F002T/B/NT, MBM29F002T/B, PM29F002T/B. MX29F001T/B, MX29F002(N)T/B, MX29F004T/B, MX29F022(N)T/B. EN29F010, EN29F512, EN29F040, M29F040B, M29F010B, NX29F010. PM39F010-040, S29C51002T/B, V29C51002T/B, W39F010. The specs are in `nor_flash_parts.h`. | Unlock and command decode on the address bits that the part decodes. Program, chip erase and sector erase. The sector erase time-out window and erase suspend. Data# polling, DQ5 and the reset. Commands in a running HY29F040A erase. Sector protect verify and boot sectors. In the part table, each part with a row has seven operations. They are a write, a read, a chip erase, a slow chip erase, a sector erase, the chip ID and the lock status. They use the bus that the host sends. A part with a DIP drawing also has a pin-map test. The Am29F002NBT, Am29F040B, HY29F040A and SST39SF040 have their own tests, so the table gives them only the read and the pin map. |
| 0x05 | `test_ds_flash_5v_page` | AT29C010A, W29C020C, SST29EE010. From `Memory_Datasheets/` 08-10: AT29C256, AT29C020, AT29C040A, AT29C512, W29C040, W29EE011 (specs in `page_flash_parts.h`) | The SDP code before each page. One page per load and full AT29 sectors. t_BLC and t_WC. SDP on and off. The chip erase and the boot block lockout. Product ID entry and exit with their pauses. A cycle that does not end. A read and a pin-map test of each row. |
| 0x10 | `test_ds_flash_intel` | 28F001BX-T, 28F010. From `Memory_Datasheets/` 35 and 37: 28F020, 28F256A, 28F512, Am28F010, Am28F020, Am28F256, Am28F512, IS28F010, TMS28F010A, MBM28F010, M28F101, M28F201, HN28F101, M5M28F101A, CAT28F001P-T and -B. Other algorithms (34, 36, 37): Am28F010A, Am28F020A, MX28F1000P, MX28F2000P, MX28F2000T, SST28SF040A (specs in `intel28f_parts.h`) | 28F001BX and CAT28F001P: write state machine, commands while it is busy, the status register and its latch, block erase, boot block. 28F010 kind: Quick Pulse Programming and Quick Erase with their pulse limits, the reset, commands with VPP low, the VPP switch. M5M28F101A: the internal timer and the auto operations. Am28F0x0A and MX28F: the embedded or auto algorithm, DQ7 and DQ6, the block erase. SST28SF040A: SDP and the SuperFlash commands. A read of each row, with the pin map that the host sends |
| 0x0D | `test_ds_eeprom28c` | AT28C256, AT28C64B, CAT28C64B, X2864A, Atmel "Software Chip Erase" note. From `Memory_Datasheets/` 05, 06 and 31-33: X2864A and AT28C256 (other revisions), CAT28C256, X28C256, AT28C010, AT28C040, 28C16A, AT28C16, X2816A, AT28C17, AT28C64 | SDP disable and enable sequences with and without data, the page of each load (the CAT28C64B takes the page of the last byte), t_WC, t_BLC (from the /WE fall on the X2864A), t_BLC min and tPLW, DATA polling and the toggle bit, software chip erase and t_EC, the identification bytes and the chip erase with /OE at VH. For 05, 06 and 31-33: the byte write, t_WP max and t_DV. Also t_WPH2 and t_DW, the protected write, RDY/BUSY and the parts with no DATA polling. In the part table, each part has a write, a read and an erase, and each SDP part a lock and an unlock. They use the bus that the host sends for the row. |
| 0x07, 0x08 | `test_ds_eprom` | M27C512, M27C1001, 2764A, W27C512. From `Memory_Datasheets/` 18, 20, 21, 23, 24 and 26: AMD AM27C64, AM27C128, AM27C256, AM27C020, AM27C080. ST M27C256B, M27C801. Macronix MX27C1000A, MX27C4000A. Intel 2764, 27128. NEC uPD2764. From 19, 22 and 25: Intel 27011, Atmel AT27C011, SST27SF256, SST27SF512, SST27SF010, SST27SF020, Macronix MX26C1000A, MX26C4000B, MX26C2000B (the 28F010 command model, `intel28f.h`) | Every mode of the part, the program pulse on its pin, the AC programming times, a verify between pulses in the verify mode of the part, the pulse limit, margin mode, the overprogram pulse, the final check, the electronic signature, the electrical erase and erase verify, the level of each pin in each mode. For the parts of folders 18-26: the 27256 kind (a /CE pulse with /OE at VIH, the verify with /CE at VIH). The overlap pulse of the AMD and Macronix /PGM parts. The NMOS standard and inteligent methods. The 1 MB parts with OE/VPP and A19 on pin 1. In the part table, each part has a write, a read and the chip ID. For 19, 22 and 25: the 27011 page register (a write in page 7, and the read of all pages) and the one-pulse SST27SF algorithm. Also the MX26C1000A On-Board algorithm, the SST27SF and MX26C erase with its erase verify, and the MX26C2000B commands |
| 0x0B | `test_ds_eprom_24pin` | 2716, 2732A, and from `Memory_Datasheets/` 27-30: TMS2516, AM2716, MBM2716, NMC27C16, NMC27C16B, AM2716B, TMS2716, 2732, ETC2732, M2732A, MBM2732, TMS2732A, NMC27C32B, AM2732B | The same model: the program pulse per byte, its polarity and width, VPP on the correct pin and its level. For the fast parts: the pulse limit, the overprogram pulse and the final check. A read of each row |
| 0x0E, 0x28 | `test_ds_sram` | FM16W08. From `Memory_Datasheets/` 38-40: DS1245AB/Y, DS1220AB/Y, DS1225AB/Y, DS1230AB/Y/W. BQ4010(Y), BQ4011(Y), BQ4013(Y), BQ4014(Y). M48T02/12, M48T08/18, M48T35(Y), M48T59(Y), M48T128Y/V, M48T512Y/V. FM1208, FM1608, FM1808. From folders 01-03: HM6116, HM62256B, HM628128D, and HM6264A (self-tests only). The specs are in `sram_parts.h`. | Write and read cycles. The write is the overlap of /CE, CS2 and /WE for any /OE. The F-RAM parts latch the address at the fall of /CE. A read must send the written data to the host. In the part table, each non-volatile part with a row has a write and read of the row, and a read of seeded data. It uses the bus that the host sends for the row. A volatile part keeps its data only while VCC is on, and a write and a read are two commands ([#304](https://github.com/henols/firestarter/issues/304)). So each volatile part has a write and a read. The write test checks the data that the part held when VCC went off. The read test writes data into the cells first, because the datasheet gives no content after power-up. No SRAM datasheet defines a RAM test, so the suite has none. |

Run them with:

```bash
pio test -e native_ds                                    # every suite, known failures skipped
pio test -e native_ds -f native/avr/test_ds_eprom       # one suite
pio test -e native_ds_strict                             # known failures run
pio test -e native_ds_strict -f native/avr/test_ds_eprom
pio test -e native_ds -v -f native/avr/test_ds_eprom | grep WARNING   # HARDWARE warnings
```

A program argument (`-a`) selects the tests in a suite by name
(`_shared/ds_filter.h`):

```bash
pio test -e native_ds -f native/avr/test_ds_eprom -a "-f m27c512"         # names that include m27c512
pio test -e native_ds_strict -a "-f m27c1001,2764a"                        # a comma list
pio test -e native_ds -a "-f test_*_check_chip_id"                         # * is any run of characters
pio test -e native_ds -f native/avr/test_ds_eprom -a "-n test_m27c512_check_chip_id"   # one test, both shields
pio test -e native_ds -a "-f rev01"                                        # the Rev 0/1 runs only
pio test -e native_ds -a "-x breaks_only_tracked_rules"                    # all but the guards
pio test -v -e native_ds -f native/avr/test_ds_eprom -a "-l -f m27c512"    # list the names, run none
```

The options match the name of the test only, not the file of the suite. `-l`
can be in any position. pio shows the list only with `-v`. `-n NAME`
selects `NAME`, `NAME_rev22` and `NAME_rev01`. The filter also
selects the generated names of the part tables (for example
`test_at49f040_chip_id`) and the self-tests in `test_ds_models`. A test that
the filter does not select is not counted.

The suites are in `[env:native_ds]`, not in `[native_base]`, so
`pio test -e native` does not run them. The suites that have a
`DS_KNOWN_FAILURE` are also in `native_ds_strict`. `test_ds_models` has
none, so it is not there. The suites are not in `native_nodevtools`.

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
pio test -e native_ds -v -f native/avr/test_ds_eprom | grep WARNING
```

| Issue | Tests | Datasheet | Warning |
|---|---|---|---|
| [#250](https://github.com/henols/firestarter/issues/250) | `test_m27c512_write`, `test_m27c512_byte_that_needs_three_pulses_programs`, `test_m27c512_byte_that_never_programs_fails_after_25_pulses`, `test_m27c801_write` and their guards | M27C512.pdf p.7 Figure 4, p.14 Table 12, `Memory_Datasheets/23/M27C801.pdf` p.9 Figure 8, p.7 Table 10 | PRESTO IIB sets MARGIN MODE before the first pulse (key `margin`). MARGIN MODE needs VPP on G and VPE on A9 at the same time. The shield has one rail. |
| [#263](https://github.com/henols/firestarter/issues/263) | `test_28f001bx_boot_block_write`, `test_cat28f001p_b_boot_block_write` and their guards | 28F001BX.pdf p.12 note 8, p.18, `Memory_Datasheets/37/CAT28F001P.pdf` p.10 | A boot block program or erase needs VPP on the VPP pin and VHH (VPE) on /OE at the same time (key `boot_block_rail`). The shield has one rail and no route to RP#. The firmware must report the failed operation. |
| [#272](https://github.com/henols/firestarter/issues/272) | `test_tms2716_write`, `test_tms2716_pin_map_matches_the_datasheet` | `Memory_Datasheets/28/TMS2716.pdf` p.1-3 | VBB -5 V and VDD +12 V are not levels of the shield, and the program levels need them (keys `supplies`, `program_levels`). The shield cannot supply the part, so every rule of the model is HARDWARE. No row can serve pins 19-21. Pin 20 (A10) is on socket pin 24, the /OE net. Pins 19 and 21 are VDD and VBB. |
| [#254](https://github.com/henols/firestarter/issues/254) | Rev 2.x only. `test_mx26c1000_check_chip_id`, `test_mx26c4000_check_chip_id`, also `test_m27c1001_check_chip_id`, `test_mx27c1000a_check_chip_id`, `test_mx27c4000a_check_chip_id` | M27C1001.pdf p.10 2.9, `Memory_Datasheets/26/MX27C1000A.pdf` p.2, p.3, `Memory_Datasheets/25/MX26C1000A.pdf` p.2, p.4, `Memory_Datasheets/25/MX26C4000B.pdf` p.3, p.5 | The identifier needs VPP = VCC on pin 1 (key `id_vpp`). On Rev 2.x pin 1 of a 32-pin part is the P1 switch output: the VPP rail or 0 V. On Rev 0/1 pin 1 follows A18 through D33, so the rule is FIRMWARE there and the tests pass. |
| (none) | Rev 0/1 only. The 24-pin tests with VPP on pin 21 (socket pin 25) | the Rev 0 and Rev 1 schematics | No route of the shield reaches socket pin 25 (the host jumper rules say "Not supported on this revision."). The test prints `WARNING (HARDWARE)` and does not run. So the known failures of these tests are Rev 2.x only. |

## Findings outside the firmware

- **M28F201 and M5M28F101A packages** (host database, note): the M28F201
  datasheet has no DIP package (`Memory_Datasheets/37/M28F201.pdf`). The
  M5M28F101AFP file gives the SOP, PLCC and TSOP parts, and the row is the
  DIP M5M28F101. The tests use the `DIP32_28F020` map of the rows.
- **SST28SF040A rows** (host database, note): the `SST28SF040,SST28SF040A`
  row also names the SST28SF040, and the 3.3 V row names the SST28LF040,
  SST28LF040A and SST28VF040. `Memory_Datasheets/36/SST28SF040A.pdf` covers
  only the SST28SF040A and the SST28VF040A.
- **24-pin rows** ([#270](https://github.com/henols/firestarter/issues/270), host database):
  the pulse width of the 24-pin rows is not the datasheet value (see the
  known failures).
- **TMS2716** ([#272](https://github.com/henols/firestarter/issues/272), shield): a
  three-supply part on the 2716 pin map. The shield cannot supply VBB -5 V or
  VDD +12 V, so the test gives only a warning.
- **TMS2532** (host): the `2532` row has A11 on pin 18 and PD/PGM on pin 20
  (`Memory_Datasheets/27/TMS2532.pdf` p.2). The shield drives these pins as
  /CE and /OE, and the host refuses the row. The model has self-tests only.
- **AT29LV256 row** ([#277](https://github.com/henols/firestarter/issues/277),
  host database): the row has the AT29C256 chip ID 0x1FDC. The datasheet
  code is 1F/BC (`Memory_Datasheets/08/AT29LV256.pdf` p.4, p.9).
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
  - NMC27C16B: p.7 allows 25 pulses, Figure 1 on p.6 stops at 5. The model
    allows 25.
  - Am2716B: p.5 and p.13 give an active-high program pulse, p.6 Table 1
    gives low. The model takes the active-high pulse. tAH is 2 us (p.12) or
    0 (p.13). The model takes 0.
  - Intel 2732 (`Memory_Datasheets/30/2732.pdf`): the file gives no
    minimum pulse width. The model has no rule for a value that the file
    does not give.
  - IS28F010 (`Memory_Datasheets/37/IS28F010.pdf` p.8): the flowchart box
    "Apply VPPL" before the erase is a misprint. The comment column says
    that VPP ramps to VPPH. The model takes VPPH.
  - M28F101: the erase limit is 1000 pulses for grade 1 and 6000 for
    grades 3 and 6 (p.17). The chip ID does not give the grade. The model
    takes 6000.
  - MX28F1000P: the text gives the block load window as "30ms" (p.9), the
    table as 30 us (p.14). The MX28F2000P and MX28F2000T text gives 30us.
    The model takes 30 us. tBAL is 100 us on the MX28F2000P and MX28F2000T
    (p.14), and the flowchart waits 200 us (p.21). The rule takes 100 us.
- **Datasheet gaps** (no rule):
  - AT29C256: the chip erase with /OE at VH has no time. The model erases
    at once and has no time rule. The Atmel note does not say if DATA
    polling works during the chip erase. The model gives the toggle bit.
  - Winbond parts: the files do not say what a read during the page load gives, or what a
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
  - The AT49F002A, HY29F002T and MBM29F002 files give no DIP package. Their
    tests use the bus of the row (see "Pinouts and the socket").
- **NOR flash datasheet conflicts** (a rule takes the less strict value):
  - AT49F002A: p.7 note 1 gives A11-A0 for the command cycles, and note 2
    says that A11 is don't care. The model decodes A10-A0.
  - AT49F002: p.3 says that the boot block cannot be erased by a sector
    erase. p.5 note 4 says that a sector erase in MMB1 also erases PB1 and
    PB2. The model takes both.
  - Macronix MX29F002: the sector erase window is 30 us (p.8), and tBAL is
    100 us min (p.20, p.21). The model takes 30 us.
  - PM29F002: p.4 says read I/O0 for the lock status, Table 4 (p.7) gives
    00h and 01h. The model takes the byte.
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
- **SRAM and NV SRAM rows** (#285 and #288 above, host database), and notes:
  - The 3.3 V parts (DS1230W, M48T128V, M48T512V) have rows, but the host
    refuses a 3.3 V part without `--force`. The shield gives 5 V, above
    their absolute maximum of 4.6 V (`Memory_Datasheets/40/DS1230W.pdf` p.3).
    They have self-tests only.
  - The database names the M48T35AY, not the M48T35 or M48T35Y of
    `Memory_Datasheets/39/M48T35.pdf`. Those two have self-tests only. The
    BQ401x rows name the Y parts only.
  - The host allows `write`, `read` and `verify` on a volatile SRAM row
    ([#304](https://github.com/henols/firestarter/issues/304)). The part
    keeps its data only while VCC is on, so the suite tests the write and the
    read of these parts in two commands.
  - The rows `DS1220`, `DS1225` and `DS1230AB,DS1230Y` do not tell the AB
    and the Y parts apart. The tests run both specs on each row.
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
    socket switches VCC between LOGIC_LOW and LOGIC_HIGH at once.
- **X2864A t_BLC** (not checked): the maximum is 20 us (X2864A.pdf p.6).
  The virtual clock cannot check a maximum time.
- **SST29EE010 chip erase** (note): during the erase only the Toggle Bit is
  a valid read (SST29EE010.pdf p.3). The firmware polls DQ7. The 50 ms
  minimum wait is longer than T_SCE (20 ms), so the poll reads after the end
  of the erase.
- **27C rows** (#290 above, host database), and notes:
  - The 27128 extract ends at p.9 and has no identifier codes. The row
    chip ID 8989h cannot be checked, and the suite has no chip-ID test
    for it. The uPD2764 has no identifier (p.1), and its row has the chip
    ID 0.
  - The `DIP32_27C801` rows (AM27C080, M27C801, ATMEL AT27C080) have A19
    on chip pin 1. Their VPP is on /OE, so no rail route connects to pin 1.
    The AT27C080 datasheet is not in the folder.
  - The SST27SF rows give a pulse of 50 us (#295). The MX26C2000 row uses
    protocol 0x08 for a part with a command register (#296).
  - The app refuses the 27011 and AT27C011 rows
    ([#136](https://github.com/henols/firestarter/issues/136)). The suite
    sends the rows to the firmware directly.
  - The chip ID of the MX26C2000 row passes.
- **27C datasheet conflicts** (a rule takes the less strict value):
  - AM27C080: the final verify is "at VCC = VPP = 5.25 V" (p.6). The
    verify row has OE/VPP at VIL (p.7). The model takes the read with G at
    VIL.
  - AM27C128: autoselect has A13 = X (p.6 note), and the text says all other
    address lines at VIL (p.5). The model takes A13 = X.
  - MX27C4000A: the verify row has /CE at VIH (p.3), and the text has /CE
    at VIL (p.2). The model takes both.
  - MX27C1000A: the program inhibit text gives the pulse on /CE (p.2), and
    the flowchart gives it on /PGM (p.4). The model takes the overlap of
    /CE and /PGM low. tCES applies only to a pulse that starts on /PGM.
  - 2764, 27128: at X = 15 the flowchart gives the 60 ms pulse with no
    verify before it (p.7 Figure 3). The model accepts a verify read there,
    because a read changes nothing.
  - 27011: p.12 note 3 gives "four" pages, and p.1 and p.8 give eight. The
    part has eight.
  - AT27C011: the p.7 text gives 1 + 10 pulses, and the flowchart 1 + 9. The
    model takes 11.
  - SST27SF: the SST27SF010/020 flowchart (p.22) reads with VPP at VPPH,
    and Table 5 needs VPP at VDD or VSS for a read. The model accepts both.
  - MX26C1000A: Figure 1 (p.4) has a third "PROGRAM ONE 25us PULSE" box
    after LAST ADDRESS. The model follows the p.2 text (one overprogram
    pulse for each byte). The erase time is "around 1sec" (p.2) and 0.5 s
    (p.6, p.10). The model takes 0.5 s.
  - MX26C4000B: the verify has /CE at VIL (p.3) and at VIH (p.5 Table 1,
    p.13). The model accepts both. The total erase time is "3s" (p.3), and
    the flowchart allows 10 pulses of 500 ms. The model takes 10 pulses.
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
    The read row has "VPP X", so the model accepts any level on VPP in a
    read.
  - M27C256B: the VPP of CHECK ALL BYTES is not given. The model accepts
    VPP = VCC (the read row).
  - uPD2764: no tolerance for the 4 ms and 60 ms pulses, and no tOPW,
    tVCS, tOEH or tVR. No VCC sequence note. The model checks no
    overprogram width and no VCC sequence.
  - 2764, 27128: the standard method (one 50 ms pulse per byte) has no
    verify loop, no fail path and no final check. The model checks its
    width (p.4).
  - 27011, AT27C011: the page-select times (tCW, tWP, tWR, tDS, tDH, tCS,
    tWH, tRST, tRAV) are in ns. The virtual clock counts microseconds, so
    no rule checks them.
  - SST27SF: TVR of the SST27SF256 and the SST27SF010/020 is 1 us. Each
    read of the test driver (`bench27.h`) comes 1 us or more after a pin
    change, so a rule can not fail. The VPP and A9 rise times (TPRT, TART, 50 ns)
    have no rule. The file has no VCC-before-VPP note.
  - MX26C1000A: no VCC-before-VPP note, and no tOEH, tVR or tVPH. The fast
    and the On-Board algorithms differ only in VCC, which is always correct.
    So an overprogram pulse selects On-Board, and a byte that never
    verified can end at FAIL after 20 pulses.
  - MX26C4000B: the erase pulse width (tE on the p.12 waveform) has no row.
    The model takes tER 500 ms and the p.3 text.
  - MX26C2000B: tVPPR and tVPPF (500 ns) and the write times (tWP, tAS,
    tDS) are in ns.
- **28C rows** (#258, #298, #299 above, host database), and notes:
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

- Rev 2.0 and Rev 2.1 are not modelled. Their JP4 has no pole to socket pin
  25, so on those boards a 24-pin part with VPP on pin 21 has no route (as
  on Rev 0/1). All other routes are the same as on Rev 2.3.
- The repository has no KiCad file for Rev 2.2. The socket takes the nets
  of Rev 2.3 for Rev 2.2.
- Rev 0/1 has no route to socket pin 25. The tests of the 24-pin parts with
  VPP on pin 21 print a warning on Rev 0/1 and do not run.
- The firmware measures VPP with a different voltage ladder on Rev 0. The
  socket does not model the measurement, so the Rev 0 ladder is not tested.

## Add a suite or a part

1. Read the datasheet. Find the mode table, the command table, the program
   flow chart, and the DC and AC tables.
2. Write the feature matrix of the part in the parts file of the model
   (`_shared/ds_models/<model>_parts.h`): every function, with its pages and
   rule keys.
3. Write or extend the model in `_shared/ds_models/`. Cite the PDF page of
   each rule. Give the pins that can have a high voltage in
   `high_voltage_pins()`, and the VPP pin in `vpp_pin()`. Use the four
   levels (see "Voltages"): a spec gives the level of each pin in each mode,
   not a voltage range.
4. Add self-tests to `test_ds_models`: one reference test per matrix row and
   one negative test per rule. Copy the truth table of the datasheet into
   the spec, and add `test_<part>_truth_table`. Copy the DIP drawing of the
   datasheet into the `pinout` of the spec.
5. Add a spec for the part to the parts file. In the suite, use the database
   VPP and the database flags (`DB_FLAGS_*`). For the pin map, add the part to
   `tools/pinmap/ds_rows.toml` in the meta repository and run
   `tools/pinmap/sync_to_subrepos.sh`. Give the firmware `HOST_<id>.bus`,
   attach the model with `ds::wiring(spec, HOST_<id>)`, and add
   `test_<part>_pin_map_matches_the_datasheet` (see "Pinouts and the
   socket").
6. Copy `host_stubs.cpp` from an existing `test_ds_*` suite. Include
   `_shared/ds_part_table.h`. Give the part a row in the part table of the
   suite, with a `ds::row_target()`. A scenario test does its own setup and
   then calls a base test of `_shared/ds_base.h` (see "How a suite works").
   Do not write a new read, write, erase or chip ID check in the suite.
7. Add the suite to the `test_filter` of `[env:native_ds]` and to
   `shared_build_flags` (`-I`) in `[native_base]` in `platformio.ini`. When
   the suite has a
   `DS_KNOWN_FAILURE`, also add it to `[env:native_ds_strict]`.
8. Break the handler on purpose in one place and make sure that a test
   fails. Then undo the change.
