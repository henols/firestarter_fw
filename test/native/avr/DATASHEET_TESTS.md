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

Each part with a database row has a write and a read in its suite
(`test_<part>_read`). These two checks find a wrong pin map, a wrong select
line or a wrong mode only if the model decodes its pins as the datasheet
does. So the spec of each part holds the truth table of its datasheet (see
"Truth tables").

## Errors and warnings

A test that breaks a FIRMWARE rule fails. The suites keep no list of
known failures: each failure shows the firmware against the datasheet, and
has an open issue (see "Findings"). One switch selects what a broken rule
does:

| Command | A FIRMWARE rule that the run breaks |
|---|---|
| `pio test -e native_ds` (error mode, the default) | The test fails. The Unity `FAIL` message starts with the chip group. |
| `pio test -v -e native_ds -a "-W"` (warning mode) | The test prints a `WARNING` line and passes. |

The warning line is `WARNING: <group> (<test>): <message>`. The group id
starts with the operation (see "Chip groups"). The message names the part,
the rule and the datasheet page. A test that is not in a chip group gives
its name only. pio shows the warning lines only with `-v`. A HARDWARE rule is
a warning in both modes (see "Warnings").

`-W` applies only to the firmware suites: their `main()` gives
`ds::FIRMWARE_SUITE` to `ds::select_tests()`. The self-tests of
`test_ds_models` test the test bench (the socket, the models, the groups
reader, the `-c` matcher and the shield rule). That suite gives
`ds::SELF_TEST_SUITE`, so each of its failures fails in both modes, and in
the release too.

A row check (`RUN_ROW_CHECK`, `_shared/ds_filter.h`) of a firmware suite also
fails in both modes. It holds a value of the suite's own rows that no
datasheet rule catches: the program pulse of FM27C010 and FM27C040 is 50 µs
(Figure 1), and a 100 µs pulse is still inside tPW (45-105 µs). A row check
runs once, with no chip group and no shield suffix.

Before a test runs, the suite prints `RUN: <test name>`. The output of a
test comes when the test ends, so after a crash this line names the test.

After its tests run, a suite exits with 0, also when a test fails. pio counts
the failures from the Unity output and shows the suite as `FAILED`, and
`pio test` exits with 1. pio reads a nonzero exit code that is a signal number
as a signal (25 as `SIGXFSZ`) and adds an `ERRORED` case, so the exit code
does not give the failures. To run a suite without pio, build it with
`pio test -e native_ds -f native/avr/<suite> --without-testing` and run
`.pio/build/native_ds/firestarter_native`: the Unity summary line
(`N Tests M Failures K Ignored`) gives the failures. A program argument that
is not valid stops the suite with exit code 100, and pio shows
`Program errored with 100 code`.

The suites run only on request and in the release of a beta or a stable tag
(`3.3.1b1`, `3.3.1`). `pio test -e native`, `build.yml`, a pull request and
the release of an rc tag do not run them. The release runs them in warning
mode, so a broken rule does not stop the release. Before that, the release
runs `tools/dsgroups/ds_groups.py --check` of the meta repository: a groups
file that differs from the chip database stops the release (see "Chip
groups").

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
   category (`Chip::rule()`, one record for each key). The assertion
   message gives each violation as `[t=<time> us] {<rule key>} <rule>`. After
   six violations it gives only the keys of the others, after `... more:`.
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
   - The NOR suite (`test_ds_flash_nor_unlock`) also adds `FLAG_UNLOCK_555`
     when the key of the test's chip group has it in `flags`
     (`ChipGroup::flags`). The host sets it for a 0x06 row whose
     `programming.unlock_addresses` is 555h/2AAh.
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
     no violation, `RESPONSE_CODE_OK` and the data. `.warn(issue)` reports
     the HARDWARE limits of the run first (see "Warnings"). `.fails()` and `.any()` give
     the result that the datasheet requires.
   - `ds::check()` makes the assertions in one order: the warning, the
     violations, then the response code.
   - A test for one bus configuration or one scenario sets up only what is
     special to it (for example the pulses that a byte needs, or SDP on), and
     then calls a base test.
   The part table of a suite (`_shared/ds_part_table.h`, `ds::run_part_table()`)
   makes `test_<part>_<op>` for each chip group of each operation of the
   suite (see "Chip groups").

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

`LOGIC_HIGH` is the VCC of the datasheet, also for a 3.3 V part. The tests
run each part at its datasheet VCC. The shield supplies 5 V, and the CLI
runs a row with a VCC below 4.5 V only with `--force`. The supply is a
matter of the hardware, not of the firmware, so the tests do not copy that
refusal and send no `FLAG_FORCE` for it. `FLAG_FORCE` does not change VCC.
It changes how the firmware handles four refusals:

- Three refusals become warnings: a chip ID that does not agree, a VPP rail
  above its window (`mem_util_check_vpp_window` in `src/proms/memory.cpp`),
  and a memory size below 64 bytes before the 0x0D chip ID read
  (`eeprom28c_check_chip_id` in `src/proms/eeprom_28c.cpp`).
- One refusal is lifted: on a board with a DAC-regulated VPP
  (`mem_util_vpp_dac_active()`), the firmware refuses a 27C write that asks
  for a chip ID check. With `FLAG_FORCE` the write runs, with no warning
  (`configure_eprom` in `src/proms/eprom.cpp`). On that board the write never
  does the chip ID check.

The rail has one level at a time. The latch bits select it:

| Q7 (regulator) | Q0 (VPE_TO_VPP) | Rail |
|---|---|---|
| off | any | `LOGIC_HIGH` (+5 V through L1 and D1) |
| on | on | `VPP` |
| on | off | `VPE` |

The drop resistor path (Q0) cannot give more than 17.5 V
(`kDropDividerMaxVppMv` in `_shared/ds_socket.h`): the boost converter of the
shield cannot make more on that path. The socket takes no value from the
firmware. For a part with a datasheet program VPP above 17.5 V, the shield gives VPP with the rail at the VPE level. For such a part
the socket reports the rail at `VPE` on the VPP pin of the part as `VPP`.
The model gives the minimum of the datasheet VPP range
(`Chip::vpp_min_mv()`; for an EPROM `EpromSpec::vpp_min_mv`, with the
datasheet page). The value comes only from the datasheet, not from the
database or the firmware. A9 and every other pin keep `VPE`. A part at or
below 17.5 V, or with no value, gets the strict rule: `VPE` on the VPP pin
is `VPE`.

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
change as drift. After the sync, also run `tools/dsgroups/sync_to_subrepos.sh`,
because the chip groups come from the same database. Then run the suites: a
failing test can start to pass, or a test can start to fail.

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
The pinouts and the socket table are in `_shared/ds_pinouts.h`. **This file
is generated. Do not edit it.** The meta repository writes it with
`tools/pinmap/sync_pinouts.sh` from `tools/pinmap/pinouts.toml`. A part
spec takes its pinout from the generated `PINOUT_<id>()`.
`_shared/ds_models/pinout.h` has the format and the pin names. The socket
table gives the bus line of each socket pin. It comes from
`RURP_Rev2.3.kicad_sch` (`firestarter_app`
`datasheets/Memory_Datasheets/07`): the socket U5, the latches U2, U3 and
U4, and the nets between them. A self-test makes sure that the table agrees
with the socket model.

- `part_bus()` gives the bus of the datasheet wiring. `ds::wiring(spec, row)`
  gives that bus, or the row bus for a part whose datasheet has no DIP
  drawing.
- The suites do not compare the row pin map with the pinout. The app test
  `tests/test_datasheet_pinouts.py` (`firestarter_app`) does that for each
  database row that a pinout names, from the same `pinouts.toml`.

Pin names that need a note:

- `VCC` is also a VDD that is the only supply (SST and Winbond parts).
- `PD` and `CS` are TI inputs (`Memory_Datasheets/27/TMS2516.pdf` p.2 mode
  table). PD/PGM selects the part as /CE does, so the /CE net takes it. /CS
  disables the outputs as /OE does, so the /OE net takes it.
- `Pinout::window` gives the bytes that the address pins reach when a page
  register selects the rest of the part (the 27011 and AT27C011: A0-A13,
  16 KB pages).

These datasheets give no DIP drawing. Their parts have no pinout, and the
model uses the row bus:

- NOR flash: AT49F002A, AT49F002AN, AT49F002AT, AT49F002ANT, HY29F002T,
  MBM29F002T and MBM29F002B.
- Page flash: W29C040, W29C512A, AT29C257, W29EE512 and AT29LV256.
- SRAM: FM16W08. The HM6116 file is a scan, and pins 22 and 23 cannot be
  read.

A spec field that names a line of the part (for example `reset_line` or
`rp_line`) must agree with the pinout. A self-test checks each one.

### Chip groups

Many chips make the same bus cycles for one operation and have the same
specs for it. The part tables run the tests of each operation once for each
chip group, not once for each part. All members of a group have exactly the
same specs for those tests, so each result applies to every chip of the
group. To test one chip, run the tests of each group that has the chip
(`-c`). A failure names the operation and the group.

- `_shared/ds_groups.json` holds the groups. **This file is generated. Do
  not edit it.** The meta repository writes it with
  `tools/dsgroups/sync_to_subrepos.sh`, from the `firestarter_app` chip
  database and `tools/dsgroups/ds_ops.toml`. `ds_groups.py --check` fails
  when the file differs from what the database gives.
- A group holds the chips of one protocol that get the same command, and the
  same decisions of the host and the firmware, for one operation: the row
  facts that `ds_ops.toml` names for that operation. For a read, these are
  the protocol, the pin count, the pinout, the size and the bus. A write or
  an erase also adds the VPP, the pulse, the page size, the flags, the chip
  ID and the operation voltages. On 0x0D, SDP (`protect-on-after`) is also
  a fact, and on SRAM, `non-volatile`. A group also has one datasheet
  model, or none (see below). So a chip can be in a different group for each
  operation.
- A row that the CLI refuses (for example AT27C011: its pin map reaches 16 KB
  of its 128 KB) is in groups too. Its tests show what the firmware does with
  the row.
- A row with a VCC below 4.5 V is grouped as any other row. The CLI runs it
  only with `--force`, but `FLAG_FORCE` does not change VCC, so the key does
  not record it.
- A member names its chip. A row has a member for each name that the CLI
  takes for it. An alias without its mode annotation (`DS1230AB` for
  `DS1230AB(RW)`) is a member name when the CLI resolves that name to the
  row. The group id is `<operation>:<first chip>`.
- The datasheet model of a member is the row of the meta file
  `tools/pinmap/ds_rows.toml` whose chip name selects the member name. Such a
  member names its `HOST_<id>` row (`host_pin_maps.h`) in `hosts`, and the
  model is in the key of its groups (`"model"`). So two parts with the same
  row facts and different datasheets (X2816A and 28C16A) are in different
  groups. A group has at most one model, and a model has one group for each
  operation (self-test `test_each_group_of_the_suites_has_at_most_one_model`).
- A `[[same_spec]]` entry of `ds_rows.toml` puts a part into the group of
  another model `as`, for the operations that it names (`ops`). Each entry
  cites the datasheet pages that give the two parts the same rules
  (`cite`). The part is a model (its `chip` is a row id) or a name with no
  model (its `chip` is a database name). A model keeps its `hosts`, and the
  group names it in `same_spec`, with the cite. The key holds the model `as`.
  The generator stops when the row facts of the part and of `as` differ, or
  when an entry is not correct. Give an entry only when a datasheet in
  `firestarter_app/datasheets/` gives the same rules: never to make two
  different models share a group.
- A member with no model has unknown specs: an alias that no `ds_rows.toml`
  chip names (AT28HC256 on the AT28C256 row), or a name that selects two
  models (DS1220(RW): DS1220AB and DS1220Y have different tREC). It is only
  in groups without a model, and those groups have no test.
- `_shared/ds_groups.h` reads the file. The environment variable
  `DS_GROUPS_JSON` gives another path. A missing or bad file stops the run.
- Each test of a suite runs in one group: the group of the host row of its
  part and its operation. The part table (`ds::run_part_table()`) finds the
  group of each part and operation, and runs the test as
  `test_<part>_<operation>`, against the model of the part. A scenario test
  names its host row and its operation:
  `RUN_GROUP_TEST(test_am29f040b_sector_erase_erases_only_that_sector, HOST_AM29F040B, "sector_erase")`,
  or `ds::run_named()` for a scenario with generated arguments. A group can
  have more than one test of its operation (a part table test and scenario
  tests), and they all run against that model. A test of another host row in
  a group that already has a test fails (`a group has one model`): one model
  cannot stand for another. A host row in the `same_spec` of the group is
  the exception: its tests run in the group against its own model, with the
  tests of the group model. A model in `same_spec` is not counted as a
  second model of the group by the self-test.
- A test with no group runs no checks and fails with the cause (`-W` makes
  it a warning): `no chip group: <op> is not an operation of protocol 0xNN`
  (an operation name that `ds_ops.toml` does not have), or `no chip group: no
  chip name of the database has the model of HOST_<id>` (DS1220AB and
  DS1220Y, which share the name DS1220(RW)).
- A group with no part in a suite has no datasheet model. The suite does
  not fail for it. At the end, the suite prints one line for each protocol:
  `WARNING: N chip groups of protocol 0xNN have no datasheet model`. With
  `-c`, it prints each such group of the chip. So a new chip in the
  database joins a group, and needs no model to do so.
- The self-tests of `test_ds_models` are not grouped.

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

Each test runs on Rev 2.2. It also runs on Rev 0/1 when the result can
differ (`_shared/ds_shields.h`): when the run uses a route that is not the
same on the two shields. That is bus line 16 or 21 (A16, A18 and the pin-1
VPP switch), the switched VCC of a 24-pin or 28-pin part, the VPP route to
socket pin 25, or latch bit Q0 (the VPE drop, on Rev 0/1 also A16).
`attach()` and the control latch record the use
(`ds::shield_route_used()`), and `ds::routes_differ()` compares the two
shield maps. With only the Rev 0/1 runs selected (`-f rev01`), the test runs
on Rev 2.2 first, without a result, to find its routes. The name of the run ends in the shield:
`test_m27c512_read_rev22` and `test_m27c512_read_rev01`. `RUN_TEST` and the
part tables add the suffix.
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
  folders 27-30 and 47. It covers the PD/PGM pulses of the TMS2516 and
  TMS2532, A11 on pin 18 of the TMS2532, the VPP switch rules of the AM2716,
  MBM2716, MBM2732 and MBM2732A, the pulse widths of the NMC2732, NMC27C32
  and NMC27C32H, the fast algorithms of the NMC27C16B, NMC27C32B, AM2716B and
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
  35, 37 and 48 it has one reference test per part, and tests for the pulse
  limits per byte and per erase, the AMD 80H identifier and its one-FFH
  reset, the TMS28F010A and HN28F101 VPP switch, the identifier VPP of each
  part, the HN28F101 erase pulse maximum and auto erase, the M5M28F101A
  internal timer, auto program, auto erase and erase lockout, the
  CAT28F001P 31H code and 10H program, the ST M28F256 erase with no pulse
  limit, the Intel M28F256 80-pulse erase limit and its 80H identifier
  (90H is reserved), and the IS28F020 tVPEL. For the MX26C2000B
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
  each part of `Memory_Datasheets/` 01-03, 38-40, 46 and 47 the tests of its
  functions: the read and the writes, the data retention, the power-fail
  protection and tREC. The M48T parts also get the clock tests,
  and the F-RAM parts the /CE low time. Other tests check the M48T02,
  M48T35AY and M48Z35AY BOK, the M48T35AY century bit, the M48T08 /INT and
  E2, the M48Z59 RST and E2, the W2464 CS2, the M48T59 watchdog, alarm, FT,
  BL and power-on defaults, the FM1208 D/NV modes, and the FM1608 and FM1808 power cycle. It
  has a negative test for each `rule(...)` call.
- `selftest.h` has the assertions (`ASSERT_CLEAN`, `ASSERT_RULE`,
  `ASSERT_ONLY_RULE`). `_shared/ds_pins.h` gives write cycles to the model as
  the socket does.

So a correct firmware can pass every test. To check that the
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
| 0x06 | `test_ds_flash_nor_unlock` | Am29F040B, Am29F002BT, Am29F002NBT, HY29F040A, SST39SF040. From `Memory_Datasheets/` 12-17: AT49F001(T), AT49F001A(T), AT49F002(N)(T), AT49F002A(N)(T), AT49F040, W49F002U, SST29SF512-040, Am29F010B. AMIC A29001T/U, A29002T/U, A290021T/U, A29010, A29512, A29040. AS29F002T/B, F49B002UA, HY29F002T, M29F002T/B/NT, MBM29F002T/B, PM29F002T/B. MX29F001T/B, MX29F002(N)T/B, MX29F004T/B, MX29F022(N)T/B. EN29F010, EN29F512, EN29F040, M29F040B, M29F010B, NX29F010. PM39F010-040, S29C51002T/B, V29C51002T/B, W39F010. From `Memory_Datasheets/` 47: S29C51001T/B, F29C51001T/B, V29C51001T/B, S29C51004T/B, F29C51004T/B, V29C51004T/B, AT49F040T. From the files above: A290011T/U (`Memory_Datasheets/16/A29001.pdf`), Am29F002BB and Am29F002NBB (`AM29F002B.pdf`), SST39SF010A and SST39SF020A (`SST39SF0x0A.pdf`). The specs are in `nor_flash_parts.h`. | Unlock and command decode on the address bits that the part decodes. Program, chip erase and sector erase. The sector erase time-out window and erase suspend. Data# polling, DQ5 and the reset. Commands in a running HY29F040A erase. Sector protect verify and boot sectors. In the part table, each part with a row has seven operations. They are a write, a read, a chip erase, a slow chip erase, a sector erase, the chip ID and the lock status. They use the bus that the host sends. The Am29F002NBT, Am29F040B, HY29F040A and SST39SF040 have their own tests, so the table gives them only the read. |
| 0x05 | `test_ds_flash_5v_page` | AT29C010A, W29C020C, SST29EE010. From `Memory_Datasheets/` 08-10: AT29C256, AT29C020, AT29C040A, AT29C512, W29C010, W29C040, W29EE011. From `Memory_Datasheets/08` and `47`: AT29C257, AT29LV256, SST29EE020, SST29EE512, W29C011A, W29C020, W29C022, W29C042, W29EE012, W29EE512 (specs in `page_flash_parts.h`) | The SDP code before each page. One page per load and full AT29 sectors. t_BLC and t_WC. SDP on and off. The chip erase and the boot block lockout. Product ID entry and exit with their pauses. A cycle that does not end. A read of each row. |
| 0x10 | `test_ds_flash_intel` | 28F001BX-T, 28F010. From `Memory_Datasheets/` 35 and 37: 28F020, 28F256A, 28F512, Am28F010, Am28F020, Am28F256, Am28F512, IS28F010, TMS28F010A, MBM28F010, M28F101, HN28F101, CAT28F001P-T and -B. From 48: CAT28F010, CAT28F020, CAT28F512, IS28F020, ST M28F256 and M28F512, Intel M28F256, and the 28F001BX-B. Other algorithms (34, 36, 37): Am28F010A, Am28F020A, MX28F1000P, MX28F2000P, MX28F2000T, SST28SF040A (specs in `intel28f_parts.h`) | 28F001BX and CAT28F001P: write state machine, commands while it is busy, the status register and its latch, block erase, boot block. 28F010 kind: Quick Pulse Programming and Quick Erase with their pulse limits, the reset, commands with VPP low, the VPP switch. Am28F0x0A and MX28F: the embedded or auto algorithm, DQ7 and DQ6, the block erase. SST28SF040A: SDP and the SuperFlash commands. A read of each row, with the pin map that the host sends |
| 0x0D | `test_ds_eeprom28c` | AT28C256, AT28C64B, CAT28C64B, X2864A, Atmel "Software Chip Erase" note. From `Memory_Datasheets/` 05, 06, 31-33, 44 and 48: X2864A and AT28C256 (other revisions), CAT28C256, X28C256, AT28C010, AT28C040, 28C16A, AT28C16, X2816A, AT28C17, AT28C64, 28C04A and 28C04AF, AT28C04 and AT28C04F, XL2804A, 28C16AF, 28C17A and 28C17AF, AT28C16E, AT28C17E, AT28C64E, AT28C256F, UPD28C04, X2804A, CAT28C512, WE128K8, WE256K8, WE512K8, 28C64A and 28C64AF, AT28HC64B and AT28HC64BF, X28HC64, X2816B and X2816C, X28C64, X28256, X28C010, and from the 1990 Atmel Data Book AT28HC16, AT28HC64, AT28PC64, AT28HC256L and AT28MC010, and the Catalyst CAT28C16A, CAT28C17A, CAT28C64A, CAT28C65, CAT28C257 and CAT28C010, the ST M28C64, M28C64A, M28256 and M28010, the Samsung KM28C64, KM28C64A and KM28C65A, the NEC uPD28C64 and uPD28C256, the Hitachi HN58C256AP and the White WME128K8. AT28C256E, AT28C010E and X2804AI use the spec of their base part, and AT28C04E uses the AT28C04F spec, and AT28HC256, AT28HC256E and AT28HC256F use the specs of AT28C256 and AT28C256F. AT28C16F, AT28C17F and AT28C64F use the specs of AT28C16E, AT28C17E and AT28C64E. AT28HC16L, AT28HC64L, AT28PC64E and CAT28C16AI use the spec of their base part. X28C64(NonStandard) and X28HC64(NonStandard) use the specs of X28C64 and X28HC64. AT28C64B(Non-Standard) uses the AT28C64B spec with one-byte pages | SDP disable and enable sequences with and without data, the page of each load (the CAT28C64B takes the page of the last byte), t_WC, t_BLC (from the /WE fall on the Xicor page parts, from the first byte of the load on the AT28HC64 and AT28PC64), t_BLC min and tPLW, DATA polling and the toggle bit, software chip erase and t_EC, the identification bytes and the chip erase with /OE at VH. For 05, 06 and 31-33: the byte write, t_WP max and t_DV. Also t_WPH2 and t_DW, the SDP state of each block (WE modules and AT28MC010), the protected write, RDY/BUSY and the parts with no DATA polling. Also the ST status bits (DQ5 page-load timer, DQ6 toggle), the uPD28C256 erase pulse (tEWP) and t_WPH. In the part table, each part has a write, a read and an erase, and each SDP part a lock and an unlock. They use the bus that the host sends for the row. |
| 0x07, 0x08 | `test_ds_eprom` | M27C512, M27C1001, 2764A, W27C512. From `Memory_Datasheets/` 18, 20, 21, 23, 24 and 26: AMD AM27C64, AM27C128, AM27C256, AM27C020, AM27C080. ST M27C256B, M27C801. Macronix MX27C1000A, MX27C4000A. Intel 2764, 27128. NEC uPD2764. From 19, 22 and 25: Intel 27011, Atmel AT27C011, SST27SF256, SST27SF512, SST27SF010, SST27SF020, Macronix MX26C1000A, MX26C4000B, MX26C2000B (the 28F010 command model, `intel28f.h`). From 47: ST M27C2001, M27C4001. AMD AM27C010, AM27H010, AM27C040. Macronix MX27C1000, MX27C2000, MX27C4000, MX27C2000A, MX27C8000, MX27C8000A. Atmel AT27C010, AT27C020, AT27C040, AT27C080 (the AT27C010L name uses the AT27C010 model). Texas Instruments TMS27C010A, TMS27C020, TMS27C040 (the TMS27PC and SMJ27C names use these models). National NM27C010, NM27C020, NM27C040. Fairchild FM27C010, FM27C040. Intel 27C010. Winbond W27C010, W27C020, W27E040 (W27E010 and W27E020 use the W27C010 and W27C020 models). Hitachi HN482764G | Every mode of the part, the program pulse on its pin, the AC programming times, a verify between pulses in the verify mode of the part, the pulse limit, margin mode, the overprogram pulse, the final check, the electronic signature, the electrical erase and erase verify, the level of each pin in each mode. For the parts of folders 18-26 and 47: the 27256 kind (a /CE pulse with /OE at VIH, the verify with /CE at VIH). The overlap pulse of the AMD and Macronix /PGM parts. The NMOS standard and inteligent methods. The 1 MB parts with OE/VPP and A19 on pin 1. The Atmel Rapid Programming algorithm (one pulse without a verify, then at most 10 more with a verify). In the part table, each part has a write, a read and the chip ID. For 19, 22 and 25: the 27011 page register (a write in page 7, and the read of all pages) and the one-pulse SST27SF algorithm. Also the MX26C1000A On-Board algorithm, the SST27SF and MX26C erase with its erase verify, and the MX26C2000B commands |
| 0x0B | `test_ds_eprom_24pin` | 2716, 2732A, and from `Memory_Datasheets/` 27-30: TMS2516, AM2716, MBM2716, NMC27C16, NMC27C16B, AM2716B, TMS2716, TMS2532 (a read with a HARDWARE warning), 2732, ETC2732, M2732A, MBM2732, TMS2732A, NMC27C32B, AM2732B, and from 47: M2716, M2732A (Intel), M2732 (from the Intel M2732A sheet), MBM2732A, NMC2732, NMC27C32, NMC27C32H | The same model: the program pulse per byte, its polarity and width, VPP on the correct pin and its level. For the fast parts: the pulse limit, the overprogram pulse and the final check. A read of each row |
| 0x0E, 0x28, 0x29 | `test_ds_sram` | FM16W08. From `Memory_Datasheets/` 38-40: DS1245AB/Y, DS1220AB/Y, DS1225AB/Y, DS1230AB/Y/W. BQ4010(Y), BQ4011(Y), BQ4013(Y), BQ4014(Y). M48T02/12, M48T08/18, M48T35(Y), M48T59(Y), M48T128Y/V, M48T512Y/V. FM1208, FM1608, FM1808. From folder 46: DS1249AB/Y, DS1250AB/Y, BQ4015Y. From folder 47: M48T129Y, M48T35AY, M48Z08Y, M48Z35AY, M48Z35V, M48Z59(Y), M48Z128Y, M48Z129Y, M48Z512Y, W24256, W2464. From folders 01-03: HM6116, HM62256B, HM628128D, and HM6264A (self-tests only). From folder 48: W24010. The specs are in `sram_parts.h`. The (TEST) rows of 0x29, DS1245AB(TEST), DS1245Y(TEST), BQ4013YMA(TEST) and BQ4014YMA(TEST), use the datasheets and specs of their (RW) rows. | Write and read cycles. The write is the overlap of /CE, CS2 and /WE for any /OE. The F-RAM parts latch the address at the fall of /CE. A read must send the written data to the host. In the part table, each non-volatile part with a row has a write and read of the row, and a read of seeded data. It uses the bus that the host sends for the row. A volatile part keeps its data only while VCC is on, and a write and a read are two commands ([#304](https://github.com/henols/firestarter/issues/304)). So each volatile part has a write and a read. The write test checks the data that the part held when VCC went off. The read test writes data into the cells first, because the datasheet gives no content after power-up. No SRAM datasheet defines a RAM test, so the suite has none. |

Run them with:

```bash
pio test -e native_ds                                    # every suite, error mode
pio test -v -e native_ds -a "-W"                         # warning mode, as the release runs it
pio test -e native_ds -f native/avr/test_ds_eprom        # one suite
pio test -e native_ds -a "-c 27C512"                     # one chip in every suite
pio test -v -e native_ds -a "-c 27C128@MICROCHIP -W"     # one chip of one manufacturer, warning mode
pio test -e native_ds -v -f native/avr/test_ds_eprom | grep WARNING   # the warnings
```

A program argument (`-a`) selects the tests in a suite by name
(`_shared/ds_filter.h`):

```bash
pio test -e native_ds -f native/avr/test_ds_eprom -a "-f m27c512"         # names that include m27c512
pio test -e native_ds -a "-f m27c1001,2764a"                               # a comma list
pio test -e native_ds -a "-f test_*_check_chip_id"                         # * is any run of characters
pio test -e native_ds -f native/avr/test_ds_eprom -a "-n test_m27c512_check_chip_id"   # one test, on each shield
pio test -e native_ds -a "-f rev01"                                        # the Rev 0/1 runs only
pio test -e native_ds -a "-x rev01"                                        # all but the Rev 0/1 runs
pio test -v -e native_ds -f native/avr/test_ds_eprom -a "-l -f m27c512"    # list the names, run none
```

The options `-f`, `-x` and `-n` match the name of the test only, not the
file of the suite. `-n NAME` selects `NAME`, `NAME_rev22` and `NAME_rev01`.
The filter also selects the generated names of the part tables (for example
`test_at49f040_chip_id`) and the self-tests in `test_ds_models`.

`-c NAME` selects the tests of each chip group that has the chip, in every
suite. The case is not important.
`@MANUFACTURER` is optional, and a prefix of the manufacturer is
sufficient. A name that no group has stops each suite with
`no chip group has NAME`. `-c` does not select the self-tests of
`test_ds_models`.

A test must agree with each option. `-l` and `-W` can be in any position.
pio shows the list only with `-v`. A test that the options do not select is
not counted.

The suites are in `[env:native_ds]`, not in `[native_base]`, so
`pio test -e native` does not run them. The suites are not in
`native_nodevtools`.

## Warnings

A limit of the hardware is not a defect of the protocol. When the shield
cannot do the operation that the protocol must do, the test prints a
warning, with and without `-W`.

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
| [#250](https://github.com/henols/firestarter/issues/250) | `test_m27c512_write`, `test_m27c512_byte_that_needs_three_pulses_programs`, `test_m27c512_byte_that_never_programs_fails_after_25_pulses`, `test_m27c801_write` | M27C512.pdf p.7 Figure 4, p.14 Table 12, `Memory_Datasheets/23/M27C801.pdf` p.9 Figure 8, p.7 Table 10 | PRESTO IIB sets MARGIN MODE before the first pulse (key `margin`). MARGIN MODE needs VPP on G and VPE on A9 at the same time. The shield has one rail. |
| [#263](https://github.com/henols/firestarter/issues/263) | `test_28f001bx_boot_block_write`, `test_cat28f001p_b_boot_block_write` | 28F001BX.pdf p.12 note 8, p.18, `Memory_Datasheets/37/CAT28F001P.pdf` p.10 | A boot block program or erase needs VPP on the VPP pin and VHH (VPE) on /OE at the same time (key `boot_block_rail`). The shield has one rail and no route to RP#. The firmware must report the failed operation. |
| [#272](https://github.com/henols/firestarter/issues/272) | `test_tms2716_write`, the app pin-map test of `TMS2716` | `Memory_Datasheets/28/TMS2716.pdf` p.1-3 | VBB -5 V and VDD +12 V are not levels of the shield, and the program levels need them (keys `supplies`, `program_levels`). The shield cannot supply the part, so every rule of the model is HARDWARE. No row can serve pins 19-21. Pin 20 (A10) is on socket pin 24, the /OE net. Pins 19 and 21 are VDD and VBB. |
| [#415](https://github.com/henols/firestarter/issues/415) | `test_tms2532_read` | `Memory_Datasheets/27/TMS2532.pdf` p.1, p.6 | Pin 18 is A11 and pin 20 is PD/PGM, and the shield drives them as /CE and /OE (key `control_pins`). The part has no chip select: it drives D0-D7 while the shield loads its address latches with /CE high (key `no_chip_select`). The host refuses the `2532` row, so the test gives the firmware the row without A11 (a map that is not a host map). The read gets the half at A11 = 0 two times. |
| [#254](https://github.com/henols/firestarter/issues/254) | Rev 2.x only. `test_mx26c1000_check_chip_id`, `test_mx26c4000_check_chip_id`, also `test_m27c1001_check_chip_id`, `test_mx27c1000a_check_chip_id`, `test_mx27c4000a_check_chip_id` and `test_hn28f101_check_chip_id` | M27C1001.pdf p.10 2.9, `Memory_Datasheets/26/MX27C1000A.pdf` p.2, p.3, `Memory_Datasheets/25/MX26C1000A.pdf` p.2, p.4, `Memory_Datasheets/25/MX26C4000B.pdf` p.3, p.5, `Memory_Datasheets/37/HN28F101.pdf` p.18 | The identifier needs VPP = VCC on pin 1 (key `id_vpp`). On Rev 2.x pin 1 of a 32-pin part is the P1 switch output: the VPP rail or 0 V. On Rev 0/1 pin 1 follows A18 through D33, so the rule is FIRMWARE there and the tests pass. |
| (none) | Rev 0/1 only. The 24-pin tests with VPP on pin 21 (socket pin 25) | the Rev 0 and Rev 1 schematics | No route of the shield reaches socket pin 25 (the host jumper rules say "Not supported on this revision."). The test prints `WARNING (HARDWARE)` and does not run. |

## Findings

Each test that fails in error mode (no `-W`) has an open issue in
`henols/firestarter`. The issue gives the datasheet rule, the chip group of
each failing test and the steps to close it. A test can fail on the rules of
more than one issue. The table comes from a run of the suites on `main`
(c9020c1), on both shields. When a fix makes the tests of an issue pass,
remove its row. When a new rule fails, open an issue and add a row.

| Issue | Cause | Suite | Failing tests | Finding |
|---|---|---|---|---|
| [#347](https://github.com/henols/firestarter/issues/347) | firmware | `test_ds_eprom`, `test_ds_eprom_24pin` | `test_m27c512_byte_that_needs_three_pulses_programs`, `test_m27c512_byte_that_never_programs_fails_after_25_pulses`; `test_<part>_write` of `27011`, `2764a`, `at27c011`, `at27c080`, `m27c1001`, `m27c256b`, `m27c512`, `m27c801`, `mx26c1000`, `mx26c4000`, `mx27c1000`, `mx27c1000a`, `mx27c2000`, `mx27c4000a`, `mx27c8000`, `mx27c8000a`, `sst27sf010`, `sst27sf020`, `sst27sf256`, `sst27sf512`; `test_<part>_write_at_25us` of `sst27sf010`, `sst27sf256`, `sst27sf512`; `test_<part>_write_in_page_7` of `27011`, `at27c011`; in `test_ds_eprom_24pin`, `test_<part>_write` of `2732a`, `m2732`, `m2732a`, `m2732a_intel`, `nmc2732`, `nmc2732_nsc`, `nmc27c32`, `nmc27c32h` | EPROM (0x07, 0x08, 0x0B): data, address and VPP change too soon after a program pulse (tDH, tAH, VPP recovery) |
| [#348](https://github.com/henols/firestarter/issues/348) | firmware | `test_ds_eprom` | `test_<part>_erase` of `sst27sf010`, `sst27sf020`, `w27c010`, `w27c020`; `test_<part>_write` of `27011`, `2764a`, `am27c010`, `am27c020`, `am27c128`, `am27c256`, `am27c64`, `am27h010`, `at27c010`, `at27c011`, `at27c020`, `i27c010`, `m27c1001`, `m27c2001`, `m27c256b`, `mx26c1000`, `mx26c4000`, `mx27c1000a`, `mx27c2000a`, `mx27c4000a`, `fm27c010`, `nm27c010`, `nm27c020`, `sst27sf010`, `sst27sf020`, `tms27c010a`, `tms27c020`, `w27c010`, `w27c020`; `test_sst27sf010_write_at_25us`; `test_<part>_write_in_page_7` of `27011`, `at27c011` | EPROM (0x07, 0x08): the program pulse starts on /CE with /PGM already low, and the verify runs with VPP off |
| [#349](https://github.com/henols/firestarter/issues/349) | firmware | `test_ds_eprom` | `test_<part>_erase` of `mx26c1000`, `mx26c4000`, `sst27sf010`, `sst27sf020`, `sst27sf256`, `sst27sf512`, `w27c512`, `w27e040`; `test_<part>_write` of `mx26c1000`, `mx26c4000`, `w27e040`; `test_<part>_write_at_25us` of `sst27sf256`, `sst27sf512` | EPROM erase (0x07, 0x08): no erase verify of every byte (on W27C010, W27C020 and W27E040 also not with VPP at VPE), and the Winbond erase pulse has wrong address and data pins |
| [#350](https://github.com/henols/firestarter/issues/350) | firmware | `test_ds_eeprom28c` | `test_<part>_erase` of `28c04a`, `28c04af`, `28c16a`, `28c16af`, `28c17a`, `28c17af`, `28c64a`, `28c64af`, `at28c04`, `at28c04f`, `at28c16`, `at28c16e`, `at28c17`, `at28c17e`, `at28c64`, `at28c64b_ns`, `at28c64e`, `at28hc16`, `at28hc256l`, `at28hc64`, `at28hc64b`, `at28hc64bf`, `at28mc010`, `at28pc64`, `cat28c010`, `cat28c16a`, `cat28c17a`, `cat28c256`, `cat28c257`, `cat28c512`, `cat28c64a`, `cat28c65`, `hn58c256ap`, `km28c64`, `km28c64a`, `km28c65a`, `m28256`, `m28c64`, `m28c64a`, `upd28c04`, `upd28c64`, `wme128k8`, `x2804a`, `x2816a`, `x2816b`, `x2816c`, `x28256`, `x2864a`, `x28c010`, `x28c256`, `x28c64`, `x28hc64`, `xl2804a` | 28C EEPROM (0x0D): the erase sends the software chip-erase sequence to parts that have none |
| [#352](https://github.com/henols/firestarter/issues/352) | firmware | `test_ds_flash_intel` | `test_28f001bx_main_block_erase_that_takes_the_datasheet_maximum_succeeds` | 28F001BX (0x10): erase timeout 15 s, datasheet maximum 20.9 s |
| [#353](https://github.com/henols/firestarter/issues/353) | firmware | none: the write and erase tests of these parts fail first on #377 | 28F010-class flash (0x10): the firmware runs the 28F001BX write and erase algorithm on parts that have no status register |
| [#354](https://github.com/henols/firestarter/issues/354) | firmware | `test_ds_flash_nor_unlock` | `test_am29f040b_chip_erase_that_takes_the_datasheet_maximum_succeeds`, `test_hy29f040a_sector_erase_that_takes_the_datasheet_maximum_succeeds`; `test_<part>_chip_erase` of `at49f002`, `at49f002n`, `at49f002nt`, `at49f002t`, `at49f040`, `at49f040t`; `test_<part>_sector_erase` of `am29f010b`, `at49f002`, `at49f002n`, `at49f002nt`, `at49f002t`, `mbm29f002b`, `mbm29f002t`, `mx29f004b`, `mx29f004t`, `nx29f010`; `test_<part>_slow_chip_erase` of `a29040`, `am29f010b`, `en29f010`, `en29f040`, `en29f512`, `f49b002ua`, `hy29f002t`, `m29f002b`, `m29f002nt`, `m29f002t`, `m29f040b`, `mx29f001b`, `mx29f001t`, `mx29f002b`, `mx29f002nb`, `mx29f002nt`, `mx29f002t`, `mx29f004b`, `mx29f004t`, `mx29f022b`, `mx29f022nb`, `mx29f022nt`, `mx29f022t`, `nx29f010` | NOR flash (0x06): the 9 s erase timeout is shorter than the datasheet maximum |
| [#355](https://github.com/henols/firestarter/issues/355) | firmware | `test_ds_flash_nor_unlock` | `test_am29f040b_polling_stops_when_dq5_reports_a_failure` | NOR flash (0x06): DQ5 (exceeded timing limits) is not read |
| [#356](https://github.com/henols/firestarter/issues/356) | firmware | `test_ds_flash_intel` | `test_sst28sf040a_erase`; `test_sst28sf040a_write` | SST28SF040A (0x10): no SuperFlash 28SF algorithm (SDP unprotect, 10H program, sector erase) |
| [#357](https://github.com/henols/firestarter/issues/357) | firmware | `test_ds_flash_5v_page` | `test_<part>_check_chip_id` of `w29c011a`, `w29ee011`, `w29ee012` | W29C011A, W29EE011, W29EE012 (0x05): the chip ID uses AA/55/90; the part has only the 6-byte product ID entry |
| [#358](https://github.com/henols/firestarter/issues/358) | firmware | `test_ds_flash_nor_unlock` | `test_<part>_chip_erase` of `a290011t`, `a290011u`, `a290021t`, `a290021u`, `a29002t`, `a29002u`, `a29010`, `a29512`, `sst29sf010`, `sst29sf020`, `sst29sf040`, `sst29sf512`; `test_<part>_chip_id` of `a290011t`, `a290011u`, `a290021t`, `a290021u`, `a29002t`, `a29002u`, `a29010`, `a29512`, `sst29sf010`, `sst29sf020`, `sst29sf040`, `sst29sf512`; `test_<part>_lock_status` of `a290011t`, `a290011u`, `a290021t`, `a290021u`, `a29002t`, `a29002u`, `a29010`, `a29512`, `sst29sf010`, `sst29sf020`, `sst29sf040`, `sst29sf512`; `test_<part>_sector_erase` of `a290011t`, `a290011u`, `a290021t`, `a290021u`, `a29002t`, `a29002u`, `a29010`, `a29512`, `sst29sf010`, `sst29sf020`, `sst29sf040`, `sst29sf512`; `test_<part>_slow_chip_erase` of `a290011t`, `a290011u`, `a290021t`, `a290021u`, `a29002t`, `a29002u`, `a29010`, `a29512`, `sst29sf010`, `sst29sf020`, `sst29sf040`, `sst29sf512`; `test_<part>_write` of `a290011t`, `a290011u`, `a290021t`, `a290021u`, `a29002t`, `a29002u`, `a29010`, `a29512`, `sst29sf010`, `sst29sf020`, `sst29sf040`, `sst29sf512` | SST29SF512-040, A29002, A290021, A29010, A29512 (0x06): unlock cycles at 5555h/2AAAh; the parts decode 555h/2AAh |
| [#359](https://github.com/henols/firestarter/issues/359) | firmware | `test_ds_flash_nor_unlock` | `test_<part>_sector_erase` of `at49f040`, `at49f040t`, `w39f010` | W39F010, AT49F040 (0x06): sector erase sends SA/30h; the parts need another command or have no sector erase |
| [#360](https://github.com/henols/firestarter/issues/360) | database | `test_ds_flash_nor_unlock` | `test_<part>_chip_id` of `en29f010`, `en29f040`, `en29f512` | EN29F512, EN29F010, EN29F040 rows: chip ID 0x0000; the Eon manufacturer code 1Ch is at 100h, not at 0 |
| [#361](https://github.com/henols/firestarter/issues/361) | firmware | `test_ds_flash_nor_unlock` | `test_<part>_lock_status` of `at49f002`, `at49f002a`, `at49f002an`, `at49f002ant`, `at49f002at`, `at49f002n`, `at49f002nt`, `at49f002t`, `at49f040`, `at49f040t`, `f29c51001t`, `f29c51004t`, `f49b002ua`, `pm29f002t`, `pm39f010`, `pm39f020`, `pm39f040`, `s29c51001t`, `s29c51002t`, `s29c51004t`, `sst39sf010a`, `sst39sf020a`, `v29c51002t`, `v29c51004t`, `w39f010`, `w49f002u` | NOR flash (0x06): lock status reads 00002h and compares the whole byte |
| [#363](https://github.com/henols/firestarter/issues/363) | database | `test_ds_sram` | `test_<part>_write_read` of `m48t02`, `m48t08`, `m48t12`, `m48t128y`, `m48t129y`, `m48t18`, `m48t35ay` (Rev 0/1 run, `_rev01`), `m48t512y`, `m48t59`, `m48t59y` | M48T TIMEKEEPER rows: a write or RAM test of the whole row writes the clock registers |
| [#364](https://github.com/henols/firestarter/issues/364) | database | `test_ds_sram` | `test_fm1208_pin_map_matches_the_datasheet`; `test_fm1208_read`; `test_fm1208_write_read` | FM1208 row: 2048 bytes on DIP24_6116; the part is 512 x 8 and pin 22 is D/NV |
| [#365](https://github.com/henols/firestarter/issues/365) | firmware | `test_ds_eprom` | `test_<part>_write` of `at27c011`, `sst27sf256`, `sst27sf512`; `test_at27c011_write_in_page_7` | EPROM (0x07, 0x08): more program pulses than the datasheet algorithm allows (AT27C010, AT27C011, AT27C020, FM27C010, NM27C010, NM27C020, SST27SF256, SST27SF512, TMS27C010A, TMS27C020) |
| [#366](https://github.com/henols/firestarter/issues/366) | database | `test_ds_eprom` | `test_<part>_check_chip_id` of `2764`, `m27c256b_2` | INTEL 2764 and ST M27C256B(2) rows: the chip IDs are not the datasheet codes |
| [#367](https://github.com/henols/firestarter/issues/367) | firmware | `test_ds_eprom` | `test_<part>_write` of `am27c040`, `am27c256`, `at27c040`, `fm27c040`, `m27c256b`, `m27c4001`, `mx26c4000`, `mx27c4000`, `mx27c4000a`, `nm27c040`, `tms27c040` | EPROM (0x07, 0x08): bus contention when VPP switches on with /OE low (AM27C256, M27C256B, MX26C4000, MX27C4000A) |
| [#368](https://github.com/henols/firestarter/issues/368) | firmware | `test_ds_eprom` | `test_<part>_write` of `mx26c1000`, `mx26c4000`, `mx27c1000a`, `mx27c4000a` | EPROM (0x08, VPP on pin 1): reads during the write have pin 1 (VPP) at 0 V; the read needs VPP = VCC |
| [#369](https://github.com/henols/firestarter/issues/369) | firmware | `test_ds_eprom` | `test_<part>_read` of `27011`, `at27c011` | 27011, AT27C011 (0x07): the page register is never written, so every access is in page 0 |
| [#370](https://github.com/henols/firestarter/issues/370) | database | `test_ds_eprom` | `test_<part>_write` of `sst27sf010`, `sst27sf020`, `sst27sf256`, `sst27sf512` | SST27SF256, SST27SF512, SST27SF010, SST27SF020 rows: pulse 50 us, TPW is 20-30 us |
| [#371](https://github.com/henols/firestarter/issues/371) | database | `test_ds_eprom` | `test_mx26c2000_erase`; `test_mx26c2000_write` | MX26C2000 row (0x08): the MX26C2000B needs the 28F010 commands |
| [#372](https://github.com/henols/firestarter/issues/372) | firmware | `test_ds_eprom` | `test_<part>_erase` of `mx26c1000`, `mx26c4000`, `sst27sf010`, `sst27sf020`, `sst27sf256`, `sst27sf512`; `test_<part>_write` of `mx26c1000`, `mx26c4000`, `sst27sf010`, `sst27sf020`, `sst27sf256`, `sst27sf512`; `test_<part>_write_at_25us` of `sst27sf010`, `sst27sf256`, `sst27sf512` | SST27SF and MX26C erase (0x07, 0x08): VPP and A9 fall too soon, /CE pulse on the /PGM parts, erase pulse width, no PROGRAM ALL 0 |
| [#373](https://github.com/henols/firestarter/issues/373) | firmware | `test_ds_eeprom28c` | `test_x28c256_write`; `test_<part>_write` of `x2816b`, `x2816c`, `x28256`, `x28c010`, `x28c64` | X28C256 (0x0D): the next page load starts 5 us after the poll, tDW is 10 us |
| [#374](https://github.com/henols/firestarter/issues/374) | firmware | `test_ds_eeprom28c` | `test_x2804a_write`, `test_x2816a_write`, `test_xl2804a_write` | X2816A, X2804A, XL2804A (0x0D): the parts have no DATA polling, the DQ7 poll reads the floating bus. For the X2804A this is an inference: `X2804A.pdf` p.1 (features) and p.2 (mode selection) give no DATA polling, and p.4 note 7 names polling with no method |
| [#375](https://github.com/henols/firestarter/issues/375) | firmware | `test_ds_eeprom28c`, `test_ds_eprom`, `test_ds_flash_5v_page`, `test_ds_sram` | `test_at28c256_sdp_lock_enables_protection`, `test_at28c256_sdp_unlock_disables_protection`, `test_at28c256_unaligned_write_keeps_each_load_in_one_page`, `test_at28c256_write_of_two_host_blocks_at_the_top_of_the_part`, `test_at28c256_write_with_sdp_on_writes_two_pages`, `test_at28c64b_write_with_sdp_on_and_13_address_bits`, `test_cat28c64b_write_with_32_byte_pages`; `test_at29c256_check_chip_id`; `test_<part>_chip_erase` of `at28c256_software`, `at29c256`; `test_<part>_erase` of `at28c04`, `at28c04f`, `at28c16`, `at28c16e`, `at28c17`, `at28c17e`, `at28c256f`, `at28c64`, `at28c64b_ns`, `at28c64e`, `at28hc16`, `at28hc256l`, `at28hc64`, `at28hc64b`, `at28hc64bf`, `at28pc64`, `cat28c16a`, `cat28c17a`, `cat28c256`, `cat28c257`, `cat28c64a`, `cat28c65`, `km28c64`, `km28c64a`, `km28c65a`, `m28256`, `m28c64`, `m28c64a`, `x2816b`, `x2816c`, `x28256`, `x28c256`, `x28c64`, `x28hc64`, `xl2804a`; `test_<part>_read` of `bq4010y`, `bq4011y`, `cat28c257`, `ds1230ab`, `ds1230y`, `m48t02`, `m48t08`, `m48t12`, `m48t18`, `m48t35ay`, `m48t59`, `m48t59y`, `m48z08y`, `m48z35ay`, `sst27sf256`, `sst27sf512`, `x2816b`, `x2816c`, `x28256`, `x28c256`, `x28c64`, `x28hc64`; `test_<part>_sdp_lock` of `at28c256f`, `at28c64b_ns`, `at28hc256l`, `at28hc64b`, `at28hc64bf`, `cat28c256`, `cat28c257`, `km28c64a`, `km28c65a`, `m28256`, `m28c64`, `m28c64a`, `x28256`, `x28c256`, `x28c64`, `x28hc64`; `test_<part>_sdp_unlock` of `at28c256f`, `at28c64b_ns`, `at28hc256l`, `at28hc64b`, `at28hc64bf`, `cat28c256`, `cat28c257`, `km28c64a`, `km28c65a`, `m28256`, `m28c64`, `m28c64a`, `x28256`, `x28c256`, `x28c64`, `x28hc64`; `test_<part>_write` of `at28c04`, `at28c04f`, `at28c16`, `at28c16e`, `at28c17`, `at28c17e`, `at28c256f`, `at28c64`, `at28c64b_ns`, `at28c64e`, `at28hc16`, `at28hc256l`, `at28hc64`, `at28hc64b`, `at28hc64bf`, `at28pc64`, `at29c256`, `cat28c16a`, `cat28c17a`, `cat28c256`, `cat28c257`, `cat28c64a`, `cat28c65`, `km28c64`, `km28c64a`, `km28c65a`, `m28256`, `m28c64`, `m28c64a`, `x2816b`, `x2816c`, `x28256`, `x28c256`, `x28c64`, `x28hc64`, `xl2804a`; `test_<part>_write_read` of `bq4010y`, `bq4011y`, `ds1230ab`, `ds1230y`, `m48t02`, `m48t08`, `m48t12`, `m48t18`, `m48t35ay` (Rev 2.2 run, `_rev22`), `m48t59`, `m48t59y`, `m48z08y`, `m48z35ay` | Rev 2.x: the firmware switches on the VCC of a 24-pin or 28-pin part and accesses it at once (tPUW, tPUR, tINIT, tREC) |
| [#376](https://github.com/henols/firestarter/issues/376) | firmware | `test_ds_eprom_24pin` | `test_<part>_write` of `am2716b`, `am2732b`, `nmc27c16b`, `nmc27c32b`, `nmc27c32b_nsc` | 24-pin EPROMs (0x0B) with a datasheet VPP of 17.5 V or less: the program pulse runs with the rail at VPE, not VPP |
| [#376](https://github.com/henols/firestarter/issues/376) | firmware | `test_ds_eprom_24pin` | `test_<part>_write` of `2716`, `am2716`, `etc2732`, `m2716`, `mbm2716`, `mbm2732`, `mbm2732a`, `nmc27c16`, `tms2516`, `tms2732a` | EPROMs with a datasheet VPP above 17.5 V (0x0B): the rules that #376 lists under "Rules that this failure hides" (the 2716 CE-high pulse, the 24-pin tPW, tDH, tAH). On Rev 2.2 the 2716-kind parts (`2716`, `am2716`, `m2716`, `mbm2716`, `nmc27c16`, `tms2516`) also break `tDS`, `tOES` and `vpp_drop` |
| [#458](https://github.com/henols/firestarter/issues/458) | firmware | `test_ds_eprom_24pin` | `test_<part>_write_rev22` of `am2716`, `mbm2716` | AM2716, MBM2716 (0x0B), Rev 2.2: VPP switches to the program level with /OE and CE/PGM high, before the first program pulse (key `vpp_switch`). A bench check of the VPP pin decides if this is a firmware defect |
| [#459](https://github.com/henols/firestarter/issues/459) | firmware | `test_ds_eprom` | `test_<part>_write` of `2764`, `27128`, `hn482764g`, `upd2764` | 2764, 27128, uPD2764, HN482764G (0x07): the write breaks `tCES`, `tDH` and `max_pulses`; all but uPD2764 also break `tOPW` |
| [#377](https://github.com/henols/firestarter/issues/377) | firmware | `test_ds_flash_intel` | `test_28f001bx_main_block_erase_that_takes_the_datasheet_maximum_succeeds`, `test_28f010_write_with_quick_pulse_programming`; `test_<part>_boot_block_write` of `28f001bx`, `28f001bx_b`, `cat28f001p_b`; `test_<part>_erase` of `28f001bx`, `28f001bx_b`, `28f010_erase_with_quick`, `am28f010`, `am28f010a`, `am28f020`, `am28f020a`, `am28f256`, `am28f512`, `cat28f001p_t`, `cat28f010`, `cat28f020`, `cat28f512`, `hn28f101`, `is28f010`, `is28f020`, `m28f101`, `m28f256`, `m28f256_intel`, `m28f512`, `mbm28f010`, `mx28f1000p`, `mx28f2000p`, `mx28f2000t`, `p28f020`, `p28f256a`, `p28f512`, `tms28f010a`; `test_<part>_write` of `28f001bx`, `28f001bx_b`, `28f001bx_program_error_fails_the`, `am28f010`, `am28f010a`, `am28f020`, `am28f020a`, `am28f256`, `am28f512`, `cat28f001p_t`, `cat28f010`, `cat28f020`, `cat28f512`, `hn28f101`, `is28f010`, `is28f020`, `m28f101`, `m28f256`, `m28f256_intel`, `m28f512`, `mbm28f010`, `mx28f1000p`, `mx28f2000p`, `mx28f2000t`, `p28f020`, `p28f256a`, `p28f512`, `tms28f010a` | 28F flash (0x10): each program and erase runs with the rail at VPE, not VPP |
| [#378](https://github.com/henols/firestarter/issues/378) | database | `test_ds_sram` | `test_<part>_read` of `ds1220ab`, `ds1220y`, `ds1225ab`, `ds1225y`; `test_<part>_write_read` of `ds1220ab`, `ds1220y`, `ds1225ab`, `ds1225y` | DS1220(RW), DS1225(RW) rows: one name for two datasheets (AB and Y) with different tREC |
| [#405](https://github.com/henols/firestarter/issues/405) | database | none: no suite is written for these rows | AT27BV010/020/040 and AT27LV010A/020A/040A (and the AT27BV/AT27LV aliases of the same rows) program at 12.0 V; the datasheets give 13.0 V |
| [#407](https://github.com/henols/firestarter/issues/407) | database | none: no suite is written for these rows | EN27C010, HT27C010/020/040, CY27C010/CY27H010, A27020, MSM27C201/401 and WS27C010L have a programming supply that differs from the datasheet |
| [#408](https://github.com/henols/firestarter/issues/408) | database | none: no suite is written for these rows | W27L010, W27L01, W27L02 and NM27LV010 read at 5 V; the datasheets give a 3.3 V supply |
| [#409](https://github.com/henols/firestarter/issues/409) | database | none: no suite is written for this row | the MBM27C1001 row has ID 0x04E5; the datasheet signature is 04h E6h |
| [#410](https://github.com/henols/firestarter/issues/410) | database | none: no suite is written for these rows | UPD27C1001A/2001/4001, HN27C101G, HN27C4001G and PT28C020 have programming values that differ from the datasheets |
| [#411](https://github.com/henols/firestarter/issues/411) | firmware | none: the model has no Data Latch row | MBM27C4001 programs the data that /OE low with /CE high latches; the 27C write path has no latch step |
| [#426](https://github.com/henols/firestarter/issues/426) | firmware | `test_ds_eeprom28c` | `test_<part>_erase` of `we128k8`, `we256k8`, `we512k8`; `test_<part>_sdp_lock` of `at28mc010`, `we128k8`, `we256k8`, `we512k8`; `test_<part>_sdp_unlock` of `at28mc010`, `we128k8`, `we256k8`, `we512k8`; `test_<part>_write` of `at28mc010`, `we128k8`, `we256k8`, `we512k8` | WE128K8, WE256K8, WE512K8, AT28MC010 (0x0D): the SDP code reaches block 0 only, and the SDP wait polls a toggle bit the WE parts do not have |
| [#430](https://github.com/henols/firestarter/issues/430) | database | none: no 32-pin spec can stand for the part | M48T513Y, M48T513V rows: `DIP32_SRAM` for a 36-pin module |
| [#435](https://github.com/henols/firestarter/issues/435) | database | `test_ds_eeprom28c` | `test_at28c64b_ns_write` | AT28C64B(Non-Standard) row (0x0D): no SDP disable; an AT28C64B with SDP on is not written |
| [#438](https://github.com/henols/firestarter/issues/438) | database | `test_ds_eeprom28c` | `test_km28c64_write` | KM28C64 row (0x0D): SDP sequences on a part without SDP write the command bytes as data |
| [#439](https://github.com/henols/firestarter/issues/439) | firmware | `test_ds_eeprom28c` | `test_upd28c256_erase` | 28C EEPROM (0x0D): the erase of the uPD28C256 sends no tEWP pulse after the erase code |
| [#444](https://github.com/henols/firestarter/issues/444) | database | `test_ds_sram` | `test_<part>_read` of `m48z59`, `m48z59y`; `test_<part>_write_read` of `m48z59`, `m48z59y` | M48Z59, M48Z59Y rows: `DIP28_NVRAM_8K` does not hold pin 26 (E2) high, so the part is not selected |
| [#450](https://github.com/henols/firestarter/issues/450) | firmware | `test_ds_flash_5v_page` | `test_<part>_lock_status` of `at29c020`, `at29c040a`, `w29c020`, `w29c020c`, `w29c022`, `w29c040`, `w29c042` | 5 V page flash (0x05): boot block lock status is decoded the wrong way (AT29C, W29C) |

### Rule keys of the 0x08 parts from folder 47

The table below gives the finding of each rule key that the failing
`test_ds_eprom` tests of the 0x08 parts from `Memory_Datasheets/47` print.
Each key has one finding. Each of these tests is in the row of one finding in
the table above: the finding of the first rule key in the message of its Rev 0/1
run. A test can also print the keys of other findings. The second table below
gives all the keys of each test.

| Rule key | Finding |
|---|---|
| `tDH`, `tVR` | [#347](https://github.com/henols/firestarter/issues/347) |
| `tCES`, `verify_mode` | [#348](https://github.com/henols/firestarter/issues/348) |
| `erase_pins`, `erase_verify`, `erase_verify_mode` | [#349](https://github.com/henols/firestarter/issues/349) |
| `max_pulses` | [#365](https://github.com/henols/firestarter/issues/365) |
| `bus_contention` | [#367](https://github.com/henols/firestarter/issues/367) |
| `vpp_level` | [#368](https://github.com/henols/firestarter/issues/368) |

The rule keys that each of these tests prints. The first key is the key of the
row of the test in the findings table. The Rev 2.2 run
(`_rev22`) prints all the keys of the row. The Rev 0/1 run (`_rev01`) prints
the same keys, but not `vpp_level`:

| Test | Rule keys |
|---|---|
| `test_am27c010_write` | `verify_mode` |
| `test_am27c040_write` | `bus_contention`, `verify_mode` |
| `test_am27h010_write` | `verify_mode`, `vpp_level` |
| `test_at27c010_write` | `tCES`, `tDH`, `verify_mode`, `max_pulses` |
| `test_at27c020_write` | `tCES`, `tDH`, `verify_mode`, `max_pulses` |
| `test_at27c040_write` | `bus_contention`, `tDH`, `verify_mode` |
| `test_at27c080_write` | `tDH` |
| `test_fm27c010_write` | `tCES`, `tDH`, `verify_mode`, `max_pulses` |
| `test_fm27c040_write` | `bus_contention`, `tDH`, `verify_mode` |
| `test_i27c010_write` | `tCES`, `tDH`, `verify_mode`, `vpp_level` |
| `test_m27c2001_write` | `tCES`, `tDH`, `verify_mode` |
| `test_m27c4001_write` | `bus_contention`, `tDH`, `verify_mode` |
| `test_mx27c1000_write` | `tDH`, `verify_mode`, `vpp_level` |
| `test_mx27c2000_write` | `tDH`, `verify_mode`, `vpp_level` |
| `test_mx27c2000a_write` | `tCES`, `tDH`, `verify_mode`, `vpp_level` |
| `test_mx27c4000_write` | `bus_contention`, `tDH`, `verify_mode`, `vpp_level` |
| `test_mx27c8000_write` | `tDH`, `tVR` |
| `test_mx27c8000a_write` | `tDH`, `tVR` |
| `test_nm27c010_write` | `tCES`, `tDH`, `verify_mode`, `max_pulses` |
| `test_nm27c020_write` | `tCES`, `tDH`, `verify_mode`, `max_pulses` |
| `test_nm27c040_write` | `bus_contention`, `tDH`, `verify_mode` |
| `test_tms27c010a_write` | `tCES`, `tDH`, `verify_mode`, `max_pulses`, `vpp_level` |
| `test_tms27c020_write` | `tCES`, `tDH`, `verify_mode`, `max_pulses` |
| `test_tms27c040_write` | `bus_contention`, `tDH`, `verify_mode` |
| `test_w27c010_erase` | `tCES`, `erase_pins`, `erase_verify` |
| `test_w27c010_write` | `tCES`, `erase_pins`, `erase_verify_mode`, `tDH`, `verify_mode`, `erase_verify`, `vpp_level` |
| `test_w27c020_erase` | `tCES`, `erase_pins`, `erase_verify` |
| `test_w27c020_write` | `tCES`, `erase_pins`, `erase_verify_mode`, `tDH`, `verify_mode`, `erase_verify`, `vpp_level` |
| `test_w27e040_erase` | `erase_pins`, `erase_verify` |
| `test_w27e040_write` | `erase_pins`, `erase_verify_mode`, `bus_contention`, `tDH`, `verify_mode`, `erase_verify`, `vpp_level` |

## Findings outside the firmware

- **NM27C020 chip ID** (host database, note): `Memory_Datasheets/47/NM27C020.pdf`
  p.11 gives the code as 8F8E in the text, and as 8Fh 07h in Table 2. The
  row and the model use the Table 2 code, 0x8F07.
- **SST28SF040A rows** (host database, note): the `SST28SF040,SST28SF040A`
  row also names the SST28SF040, and the 3.3 V row names the SST28LF040,
  SST28LF040A and SST28VF040. `Memory_Datasheets/36/SST28SF040A.pdf` covers
  only the SST28SF040A and the SST28VF040A. `Memory_Datasheets/48/SST28SF040.pdf`
  gives the same commands, codes and maximum times (p.6, p.9, p.11), so the
  SST28SF040 uses the SST28SF040A model.
- **IS28F020 row** ([#427](https://github.com/henols/firestarter/issues/427), host database): the row gives
  the chip ID 0xD5BD. `Memory_Datasheets/48/IS28F020.pdf` p.4 gives D5H and
  B4H. The tests use the datasheet codes.
- **M28F256 (Intel) row** ([#428](https://github.com/henols/firestarter/issues/428), host database): the row
  gives VPP 12000 mV. `Memory_Datasheets/48/M28F256-INTEL.pdf` p.14 gives
  VPPH 12.50-13.00 V.
- **TMS28F010B, TMS28F020, M28F201 and M5M28F101A** (host database, note):
  `Memory_Datasheets/48/TMS28F010B.pdf`, `48/TMS28F020.pdf`,
  `37/M28F201.pdf` and `37/M5M28F101AFP.pdf` give the PLCC, TSOP and SOP
  packages only. The ZIF socket takes DIP parts only, so the chip database
  does not list these names (`tools/no_dip_names.json` of `firestarter_app`),
  and they have no host row and no firmware tests. The M28F201 and
  M5M28F101A specs stay in `intel28f_parts.h` for the model self-tests.
  `Memory_Datasheets/Missing.txt` records the missing DIP drawing.
- **0x10 names with no datasheet** (note): `Memory_Datasheets/Missing.txt`
  lists the CAT28F256, M28F010, M28F512B, M5M28F101 and TMS28F010 (no
  suffix). These groups have no model. The M5M28F101A and TMS28F010A sheets
  do not name the part without the suffix, so they do not show that it has
  the same timings and codes.
- **SST28LF040, SST28LF040A, SST28VF040 and SST28VF040A** (note): the rows
  give VCC 3.3 V (`Memory_Datasheets/48/SST28SF040.pdf` p.5: 3.0-3.6 V for
  the 28LF040 and 2.7-3.6 V for the 28VF040). They have no row in
  `tools/pinmap/ds_rows.toml`, so their groups have no model.
- **24-pin rows** ([#376](https://github.com/henols/firestarter/issues/376), host database): the pulse width of some
  24-pin rows is not the datasheet value. #376 holds this rule under "Rules
  that this failure hides". The write tests of the parts with a datasheet
  VPP of 17.5 V or less stop first at the program pulse with the rail at
  VPE. The VPP and the pulse width of the part table of
  `test_ds_eprom_24pin` are the database values of the chip group: a write
  test fails when they differ.
- **NMC27C32Q** (note): `Memory_Datasheets/Missing.txt` lists no sheet for the
  NMC27C32Q: the National sheets give order numbers without the Q suffix. The
  part has its own database row with the decoded values, because no sheet
  shows that it has the rules of the NMC27C32. It has no model and is not
  tested. Its groups (`write:MBM27C32`, `read:27C32A`) have no model.
- **NMC27C32 and NMC27C32H pulse count** (accepted, firmware): the sheet
  gives one program pulse for each byte, 50 ms for the NMC27C32 and 10 ms
  for the NMC27C32H, then a verify. It gives no second pulse for a byte that
  does not verify (`Memory_Datasheets/47/NMC27C32.pdf` p.7). The 0x0B row
  applies one more pulse to a byte that does not verify, until the energy
  cap of 50 ms. The NMC27C32 therefore gets one pulse. The NMC27C32H can get
  five 10 ms pulses on a byte that does not program. Only a byte that already
  failed gets a second pulse, and the total is not more than the one pulse
  of the NMC27C32.
- **TMS2716** ([#272](https://github.com/henols/firestarter/issues/272), shield): a
  three-supply part on the 2716 pin map. The shield cannot supply VBB -5 V or
  VDD +12 V, so the test gives only a warning.
- **TMS2532** ([#415](https://github.com/henols/firestarter/issues/415), shield
  and host): the `2532` row has A11 on pin 18 and PD/PGM on pin 20
  (`Memory_Datasheets/27/TMS2532.pdf` p.1, p.2). The shield drives these pins
  as /CE and /OE, and the host refuses the row. `test_tms2532_read` reads the
  part through the shield with the row without A11 and prints the HARDWARE
  rules as a warning (see Warnings). The test is not in a chip group, because
  the host gives no pin map for the row: `ds_coverage.py` shows `2532` as
  untested until the shield can drive the row and the host accepts it.
- **AT29LV256** (shield): the part needs VCC 3.0-3.6 V
  (`Memory_Datasheets/08/AT29LV256.pdf` p.4), and the I/O lines must stay at
  or below 3.6 V (p.3). The tests run the part at that VCC. The shield
  supplies 5 V, so the CLI runs the row only with `--force`.
- **Parts with no row** (note): the W29C010M and W29C512A have no row of
  their own. The `W29C010,...` and `W29C512,W29EE512` rows name other
  parts. Their models have self-tests only.
- **Page-flash names with no datasheet** (note): `Memory_Datasheets/47` has
  the sheets of the exact part names only. AT29BV040, AT29LV040, W29C011,
  W29C512, W29EE010 and the three AE29F parts have no file
  (`Missing.txt`), so they have no test. W29C512 shares its row with the
  W29EE512, which has its own model. The W29C010 has its own file
  (`Memory_Datasheets/10/W29C010.pdf`), model and row.
- **3 V page flash** (note): the AT29BV, AT29LV and SST29LE/VE parts need
  VCC 3.0-3.6 V. Their sheets are in `Memory_Datasheets/47`. Apart from the
  AT29LV256, they have no row in `tools/pinmap/ds_rows.toml` and no model. The Atmel note `Memory_Datasheets/04/Atmel_AT29_Programming_0510.pdf`
  gives the AT29BV040 and AT29LV040 device ID (3B) and sector size (512
  bytes) only.
- **AT29C040 row** (note): `Memory_Datasheets/09` has the AT29C040A only.
  The Atmel note `Memory_Datasheets/04/Atmel_AT29_Programming_0510.pdf`
  gives the AT29C040 device ID (5B), sector size (512 bytes) and tWC
  (10 ms), but no pinout, AC table or mode table. A model needs those, so
  the AT29C040 has no test.
- **Packages** (note): the W29C040, W29C512A and W29EE512 files give the PLCC
  and TSOP pins only. The AT29LV256 and AT29C257 files draw the PLCC (and
  for the AT29LV256 the TSOP) pins only. The PLCC numbers of the W29C040,
  W29C512A and AT29C257 agree with the 32-pin DIP map.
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
  - W29C020 and W29C022: the byte load cycle time is 150 us in the table
    (p.12) and 200 us in the text (p.3). The model takes 200 us, as for the
    W29C040. The id mask is A1-A17 in the mode table and A1-A16 in the
    product ID note. The model takes A1-A16, as for the W29C020C.
  - W29C010: TBLC max is 150 us in the table (p.11) and 200 us in the text
    (p.3). The model takes 200 us, as for the W29C040.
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
- **Eon rows** ([#360](https://github.com/henols/firestarter/issues/360), host database):
  the EN29F512, EN29F010 and EN29F040 rows have the chip ID 0x0000.
- **NOR flash IDs and rows** (note):
  - The A29010 and the A29512 have the same codes 37h/A4h
    (`Memory_Datasheets/17/A29010.pdf` p.6, `Memory_Datasheets/17/A29512.pdf`
    p.7). The chip ID cannot tell them apart.
  - The W49F002 row also names the W49F002 and W49F002B. The
    `Memory_Datasheets/13/W49F002U.pdf` file gives the device code 0Bh for
    the W49F002U only.
  - No spec is written yet for the AT49F040A, A29512A, EN29F040A,
    A29040A/B/C and M29F002BNB. Those names have no test.
  - The AT49F002A, HY29F002T, MBM29F002 and V29C51004 files give no DIP
    package. Their
    tests use the bus of the row (see "Pinouts and the socket").
  - The `lock_status` tests of the SST39SF010A, SST39SF020A,
    S/F/V29C51001T and S/F/V29C51004T fail with the
    [#361](https://github.com/henols/firestarter/issues/361) rule: the
    firmware reads 00002h. `SST39SF0x0A.pdf` p.8 Table 4-2 note 5 gives
    codes only at 00000h and 00001h (AMS-A1 = 0), and no lock status. The
    T parts give the boot block status with the upper address pins VIH
    (p.11 Table 3, 3CXX2h in the text), not at 00002h. The V29C51001T
    Table 3 gives the upper pins as don't care, so its test passes.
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
  - S/F/V29C51001 and S/F/V29C51004: the p.11 text gives the boot block
    status at 3CXX2h (top) or 0CXX2h (bottom). Table 3 gives A0 low, A1 high,
    A2-A13 don't care, and the upper address pins VIH (top) or VIL
    (bottom). The model takes Table 3. The V29C51001 Table 3 gives the upper
    pins as don't care. The 4 Mbit Table 3 does not name A18, so the model
    takes A18 as don't care.
  - S/F/V29C51004: p.1 ("1K bytes per Sector, 512 Sectors") and the p.9
    text give 512 sectors of 1 KB, so the 16 KB boot block is 16 sectors.
    The p.9 drawing gives "16KB Boot Block = 32 Sectors", the label of the
    S29C51002 drawing (512-byte sectors, `Memory_Datasheets/17/S29C51002.pdf`
    p.9). The model takes 1 KB.
- **NOR flash datasheet gaps** (no rule, or a value that the model must
  have):
  - The AS29F002 and MBM29F002 files give no chip erase time. The model
    uses the sector erase time (8 s and 1 s).
  - The Macronix files give no erase suspend latency. The model suspends
    in 1 us.
  - The Am29F010B, EN29F and PM39F files do not say which address bits the
    command cycles decode. The model decodes A10-A0.
  - The V29C51002, S/F/V29C51001, F29C51004 and V29C51004 give no chip
    erase maximum (p.5). The M29F002 gives no block erase maximum (p.21).
- **M48T TIMEKEEPER rows** ([#363](https://github.com/henols/firestarter/issues/363), host database): the rows give
  the full size of the part, so a write or a RAM test of the whole row writes
  the clock registers.
- **FM1208 row** ([#364](https://github.com/henols/firestarter/issues/364), host database): the row gives 2048 bytes on
  `DIP24_6116`. The part is 512 x 8, and pin 22 is D/NV.
- **M48Z59 and M48Z59Y rows** ([#444](https://github.com/henols/firestarter/issues/444), host database): the rows
  use `DIP28_NVRAM_8K`, which does not hold pin 26 high. Pin 26 is E2
  (`Memory_Datasheets/47/M48Z59.pdf` p.2), so the part is not selected.
- **SRAM and NV SRAM rows** (notes):
  - The 3.3 V parts DS1230W, M48T128V, M48T512V and M48Z35V are tested at
    their datasheet VCC. The shield supplies 5 V, above the absolute maximum
    of 4.6 V of the first three (`Memory_Datasheets/40/DS1230W.pdf` p.3,
    `Memory_Datasheets/39/M48T128Y.pdf` p.4,
    `Memory_Datasheets/39/M48T512Y.pdf` p.4). The M48Z35V operates at
    3.0-3.6 V (`Memory_Datasheets/47/M48Z35V.pdf` p.3 Table 3). The CLI runs
    these rows only with `--force`.
  - The other 3.3 V names of 0x0E have no row in
    `tools/pinmap/ds_rows.toml`: BQ4013LYMA, BQ4014LYMA, BQ4015LYMA,
    DS1245W, DS1249W, DS1250W, M48T129V, M48T513V, M48Z128V, M48Z129V and
    M48Z512V. Their groups have no model.
  - The M48T513Y is a 36-pin module (`Memory_Datasheets/47/M48T513Y.pdf`
    p.1, p.5 Figure 4), and its rows use a 32-pin pin map
    ([#430](https://github.com/henols/firestarter/issues/430), host
    database). It has no spec.
  - The DS1249Y and the DS1250Y are in the groups of the DS1249AB and the
    DS1250AB (`[[same_spec]]`): one datasheet gives each pair. The DS1249
    and the DS1250 have different VCC limits and tPD, so they have separate
    specs.
  - M48T129Y and M48Z129Y: pin 1 is the open-drain RST and pin 30 the
    open-drain IRQ/FT (M48T129Y) or BL (M48Z129Y). Their rows use
    `DIP32_NVRAM_128K`, which does not hold pin 30 high.
  - The database names the M48T35AY, not the M48T35 or M48T35Y of
    `Memory_Datasheets/39/M48T35.pdf`. Those two have self-tests only. The
    M48T35AY has its own spec (`Memory_Datasheets/47/M48T35AY.pdf`), with
    the BOK flag and the century bits CEB and CB. The BQ401x rows name the
    Y parts only.
  - The names 61256 and 6164 are generic JEDEC names with no manufacturer,
    so no datasheet gives their rules. They have no spec. No datasheet of
    the 3.3 V M48Z59V is in the library, so it has no spec.
  - The host allows `write`, `read` and `verify` on a volatile SRAM row
    ([#304](https://github.com/henols/firestarter/issues/304)). The part
    keeps its data only while VCC is on, so the suite tests the write and the
    read of these parts in two commands.
  - The names `DS1220(RW)` and `DS1225(RW)` each select one row for two
    datasheets, the AB and the Y part, and the rules of the two parts are
    different ([#378](https://github.com/henols/firestarter/issues/378),
    host database). These names have no chip group, so the tests of the
    DS1220AB, DS1220Y, DS1225AB and DS1225Y fail with `no chip group`. One
    datasheet gives the DS1230AB and the DS1230Y, so `DS1230AB(RW)` is in the
    groups of the DS1230AB.
- **SRAM and NV SRAM datasheet conflicts** (a rule takes the less strict
  value):
  - M48T08, M48T35, M48T512Y, M48T35AY, M48Z35AY, M48Z35V, M48Z08Y: the write
    protection ends at "VPFD (min) plus tREC (min)" and also at "tREC after
    VCC exceeds VPFD (max)". The model takes tREC after VPFD max.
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
  - M48Z129Y: BL warns of the battery end-of-life (p.1, p.4). No page gives
    when the part checks the battery, so the model sets BL from the battery
    at once. The M48T129Y checks at power-up and about every 24 hours
    (p.18); the model checks at power-up.
  - M48T129Y: the century register (1FFF1h) does not count, and the 512 Hz
    calibration is not modelled.
  - The VCC slew rates and the battery-backup alarm are not modelled: the
    socket switches VCC between LOGIC_LOW and LOGIC_HIGH at once.
- **X2864A t_BLC** (not checked): the maximum is 20 us (X2864A.pdf p.6).
  The virtual clock cannot check a maximum time.
- **SST29EE010 chip erase** (note): during the erase only the Toggle Bit is
  a valid read (SST29EE010.pdf p.3). The firmware polls DQ7. The 50 ms
  minimum wait is longer than T_SCE (20 ms), so the poll reads after the end
  of the erase.
- **INTEL 2764 and ST M27C256B(2) rows** ([#366](https://github.com/henols/firestarter/issues/366), host database):
  the chip IDs are not the datasheet codes.
- **27C rows** (notes):
  - The 27128 extract ends at p.9 and has no identifier codes. The row
    chip ID 8989h cannot be checked, and the suite has no chip-ID test
    for it. The uPD2764 has no identifier (p.1), and its row has the chip
    ID 0.
  - The HN482764G has no identifier (Memory_Datasheets/47/HN482764G.pdf
    p.1), and its row has the chip ID 0. The sheet covers HN482764G-2,
    HN482764G and HN482764G-3. The non-G HN482764 rows and HN482764G-4
    have no full datasheet in the folder.
  - The `DIP32_27C801` rows (AM27C080, M27C801, ATMEL AT27C080) have A19
    on chip pin 1. Their VPP is on /OE, so no rail route connects to pin 1.
    The AT27C080 datasheet is not in the folder.
  - The SST27SF rows give a pulse of 50 us ([#370](https://github.com/henols/firestarter/issues/370)). The MX26C2000
    row uses protocol 0x08 for a part with a command register
    ([#371](https://github.com/henols/firestarter/issues/371)).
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
  - HN482764G: the flowchart gives a pulse limit S of 10 to 15. The model
    takes 15. The Program row of the mode table has /OE X, and the
    waveform shows /OE at VIH. The model accepts any /OE level.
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
- **28C rows** (notes):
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
  - `Memory_Datasheets/44/AT28C04.pdf` is one sheet for the AT28C04, the
    AT28C04E and the AT28C04F. The E and the F have the same tWC (200 us max,
    p.5). The E has a higher endurance (p.9), which is not a model value, so
    the AT28C04E row runs as the AT28C04F.
  - The XL2804A row has `vcc_mv` 5000, the datasheet VCC of 5 V +- 5 %
    (p.4). A datasheet override in the app database sets it.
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
  - XL2804A: the Mode Selection table (p.3) gives /WE at VIH for the chip
    erase, and the text gives a byte write with /OE at VH. The table refers
    to EXEL for the details.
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
  - The XL2804A chip erase (/OE at VH, 15 V to 18 V, p.3, p.4) has no timing.
    The model has no chip erase, so a high voltage on any pin is `stray_hv`.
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
   datasheet into a `[[pinout]]` entry of `tools/pinmap/pinouts.toml` in the
   meta repository, with the database names of the part in `chips`, and run
   `tools/pinmap/sync_pinouts.sh`. Set the `pinout` of the spec to the
   generated `PINOUT_<id>()`.
5. Add a spec for the part to the parts file. In the suite, use the database
   VPP and the database flags (`DB_FLAGS_*`). For the pin map, add the part to
   `tools/pinmap/ds_rows.toml` in the meta repository and run
   `tools/pinmap/sync_to_subrepos.sh`. Give the firmware `HOST_<id>.bus`,
   and attach the model with `ds::wiring(spec, HOST_<id>)` (see "Pinouts
   and the socket").
6. Copy `host_stubs.cpp` from an existing `test_ds_*` suite. Include
   `_shared/ds_part_table.h`. Give the part a row in the part table of the
   suite, with a `ds::row_target()`. A scenario test does its own setup and
   then calls a base test of `_shared/ds_base.h` (see "How a suite works").
   Do not write a new read, write, erase or chip ID check in the suite.
7. Run `tools/dsgroups/sync_to_subrepos.sh` in the meta repository, so
   that the groups name the new host row. A test with no group fails.
8. Add the suite to the `test_filter` of `[env:native_ds]` and to
   `shared_build_flags` (`-I`) in `[native_base]` in `platformio.ini`.
9. Break the handler on purpose in one place and make sure that a test
   fails. Then undo the change.
