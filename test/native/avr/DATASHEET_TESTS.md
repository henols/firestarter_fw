# Datasheet-cited test suites (`test_ds_*`)

These suites test each programming protocol against the datasheet of a real
part. A suite runs the real firmware handler. A behavioral model of the part
receives the bus cycles and checks them. The model is written from the
datasheet: the command table, the address bits that the part decodes, the
status bits, the pulse rules and the timing.

Each test names its source (file, PDF page, table or figure) in a comment and
in its assertion messages. The PDFs are in `firestarter_app/datasheets/`.
Page numbers are PDF page numbers, not the page numbers printed on the sheet.

Some tests fail because the firmware does not do what the datasheet
requires. These are the known failures (list below). A switch controls them:

| Command | `DS_KNOWN_FAILURES` | Known failures |
|---|---|---|
| `pio test -e native` (CI and release CI) | 0 (default) | Reported as `SKIPPED`, with the reason. The run passes. |
| `pio test -e native_ds_strict` | 1 | Run, and fail until the firmware is fixed. |

So a release is possible while a protocol is broken, and the work on the
firmware and the tests can continue. `build.yml` also runs
`native_ds_strict` as an informational step that does not fail the job.
`release.yml` does not run it.

## How a suite works

1. `_shared/ds_socket.inc` is the virtual socket. It owns the register I/O,
   the data bus and the /CE and /OE pins (it sets
   `HOST_STUBS_CUSTOM_REGISTER_IO` and the other opt-outs of
   `host_stubs_common.inc`). It undoes the pin map, so the model sees the
   part's own address pins, /WE or /PGM, VPP on its pin, and A9 at high
   voltage.
2. `_shared/ds_models/*.h` holds one model per family. A model records each
   break of a datasheet rule as a violation, with its citation.
3. `_shared/ds_harness.h` puts `delay()`, `delayMicroseconds()`, `millis()`
   and `micros()` on one virtual clock. It also runs one command the way
   `firestarter.cpp` does: configure, INIT, MAIN for each block, END, and
   `command_done()`.
4. A test asserts that the part holds the data, that the model saw no
   violation, that no high voltage went to a pin that is not the part's VPP
   pin, and that the firmware reported the result that the datasheet
   requires.

### The limit of the virtual clock

Code runs in zero time on the host. Only explicit delays move the clock. So
a suite can check a minimum time (a pulse width, a setup time, a write cycle
before the next command). It cannot check a maximum time that depends on the
speed of the AVR, for example t_BLC between the bytes of a page load. A
minimum time that the firmware meets only because the AVR is slow is
reported as a violation. Times in nanoseconds are not checked.

## Suites

| Protocol | Suite | Parts and datasheets | What the model checks |
|---|---|---|---|
| 0x06 | `test_ds_flash_nor_unlock` | Am29F040B, Am29F002BT, HY29F040A, SST39SF040 | Unlock and command decode on the address bits that the part decodes, program, chip erase, sector erase, Data# polling, DQ5, the reset, sector protect verify, boot sectors |
| 0x05 | `test_ds_flash_5v_page` | AT29C010A, W29C020C, SST29EE010 | AA/55/A0 before each page, one page per load, t_WC, SDP on and off, software chip erase, boot block lockout, product ID entry and exit |
| 0x10 | `test_ds_flash_intel` | 28F001BX-T, 28F010 | 28F001BX: write state machine, status register bits, block erase, boot block. 28F010: Quick Pulse Programming and Quick Erase, commands with VPP low |
| 0x0D | `test_ds_eeprom28c` | AT28C256, AT28C64B, CAT28C64B, X2864A, Atmel "Software Chip Erase" note | SDP disable and enable sequences, page size, t_WC, t_BLC min, Data# polling, software chip erase and t_EC |
| 0x07, 0x08 | `test_ds_eprom` | M27C512, M27C1001, 2764A, W27C512 | Pulse width, VPP setup, a verify between pulses, the pulse limit, /OE at VIL for the verify, the overprogram pulse, electronic signature, electrical erase |
| 0x0B | `test_ds_eprom_24pin` | 2716, 2732A | One 50 ms program pulse per byte, its polarity, VPP on the correct pin |
| 0x0E, 0x27, 0x28, 0x29 | `test_ds_sram` | HM6264A, FM16W08 | Write and read cycles, the March C- RAM test against a good part, a stuck bit and an open address line |

Run them with:

```bash
pio test -e native -f 'native/avr/test_ds_*'   # known failures skipped
pio test -e native_ds_strict                    # known failures run
pio test -e native_ds_strict -f 'native/avr/test_ds_eprom'   # one suite
```

The suites are in `[native_base]` and in `native_ds_strict`. They are not in
`native_nodevtools`.

## Known failures

Each line is a firmware behavior that the datasheet does not allow. Each test
starts with `DS_KNOWN_FAILURE("reason")` (`_shared/ds_harness.h`).

1. Fix the firmware.
2. Run `pio test -e native_ds_strict` and make sure that the test passes.
3. Remove the `DS_KNOWN_FAILURE` line and the row in this table.

Do not change a test or a model to match the firmware. If a test is wrong
against its datasheet, correct the test and cite the page.

Do not add `DS_KNOWN_FAILURE` to a test that passes. A new known failure
needs a row in this table.

| Test | Datasheet | Divergence |
|---|---|---|
| `test_am29f040b_chip_erase_that_takes_the_datasheet_maximum_succeeds` | AM29F040B.pdf p.25 | Chip erase max is 64 s. The firmware stops at 9 s (`FLASH_ERASE_TIMEOUT_MS`). |
| `test_hy29f040a_sector_erase_that_takes_the_datasheet_maximum_succeeds` | HY29F040A.pdf p.36 | Sector erase max is 15 s. The firmware stops at 9 s. |
| `test_am29f040b_polling_stops_when_dq5_reports_a_failure` | AM29F040B.pdf p.13 Figure 3 | After DQ5 = 1 the algorithm reads DQ7 once more and fails. The firmware does not read DQ5 and polls until its own timeout. |
| `test_w29c020c_lock_status_reports_a_locked_boot_block` | W29C020C.pdf p.4 and p.8 note (4), AT29C010A.pdf p.4 | FF means "locked" and FE means "can be programmed". The firmware decodes them the other way round, so a locked block is reported as unprotected. |
| `test_at29c010a_chip_id_waits_after_entry_and_exit` | AT29C010A.pdf p.12 | The part needs 10 ms after product ID entry and after exit. The firmware reads at once. |
| `test_w29c020c_chip_id_waits_after_entry` | W29C020C.pdf p.8 | The part needs 10 us after product ID entry. The firmware has no delay. |
| `test_28f001bx_erase_leaves_the_part_blank` | 28F001BX.pdf p.15 | Erase works on one block at a time. The firmware erases only the block at address 0, so the parameter blocks and the boot block keep their data. |
| `test_28f001bx_main_block_erase_that_takes_the_datasheet_maximum_succeeds` | 28F001BX.pdf p.32 | Main block erase max is 20.9 s. The firmware stops at 15 s. |
| `test_28f001bx_write_in_the_boot_block` | 28F001BX.pdf p.12 note 8 | The boot block needs RP# or /OE at VHH. The firmware never raises /OE (the shield can, with `CTRL_VPE_ENABLE`). |
| `test_28f010_write_with_quick_pulse_programming` | 28F010.pdf p.11 Figure 5 | The 28F010 has no status register. The firmware uses the 28F001BX algorithm. Most 0x10 rows are 28F010-class parts. |
| `test_28f010_erase_with_quick_erase` | 28F010.pdf p.8 Table 3, p.12 Figure 6 | The erase is 20H 20H after all bytes are 00H, then A0H verify. The firmware sends 20H D0H. |
| `test_28f010_check_chip_id` | 28F010.pdf p.8 | With VPP low the command register stays 00H. The firmware sends 90H with VPP off. |
| `test_x2864a_erase_leaves_the_part_blank_or_fails` | X2864A.pdf p.7 | The part has no software erase. The firmware writes the command bytes as data and reports success. The host does not refuse `erase` for this part. |
| `test_m27c1001_write_with_presto_ii` | M27C1001.pdf p.9, p.17 Table 11 | The pulse must be on P with E already low (tELPL 2 us). The firmware holds P low and pulses E. |
| `test_2764a_write_with_inteligent_programming` | 2764A.pdf p.5, p.8 | After a byte verifies at X pulses, one 3X ms overprogram pulse is necessary. The firmware gives none. |
| `test_w27c512_electrical_erase` | W27C512.pdf p.2 | In erase mode the data pins must be high. The firmware does not drive them. |
| `test_2716_write_with_one_50_ms_active_high_pulse` | 2716.pdf p.2, p.6 | The program pulse is CE high for 45-55 ms. CE low is "program inhibit". The firmware pulses CE low for 500 us, so the part programs in the short CE-high gaps. |
| `test_2732a_write_with_one_50_ms_pulse` | 2732A.pdf p.4, p.6 | One CE low pulse of 20-55 ms per byte. The firmware sends repeated 500 us pulses. |

## Findings outside the firmware

The suites cannot test these. They are host database or hardware items.

- **P28F001BX-T/-B pin map** (host): pin 30 is RP# (28F001BX.pdf p.7 and
  p.8). RP# low puts the part in deep power-down. `DIP32_28F020` does not
  hold bus line 20 high, so the part does not respond. `test_ds_flash_intel`
  adds the static-high line itself.
- **INTEL 2732,2732A row** (host): the row gives VPP 25 V. 2732A.pdf p.4 says
  that more than 22 V on OE/VPP damages the 2732A permanently (VPP 21 V
  +-0.5 V).
- **Raised VCC** (hardware): M27C512 and M27C1001 program at VCC 6.25 V, the
  2764A at 6.0 V, and the ST parts verify at 6 V and 4.2 V. The shield
  supplies 5 V. No test covers this.
- **X2864A t_BLC** (bench): the maximum is 20 us (X2864A.pdf p.6). A bench
  run measured about 95 us per SDP byte on another part. The virtual clock
  cannot check this.
- **SST29EE010 chip erase** (note): during the erase only the Toggle Bit is
  a valid read (SST29EE010.pdf p.3). The firmware polls DQ7. The 50 ms
  minimum wait is longer than T_SCE (20 ms), so the poll reads after the end
  of the erase.

## Add a suite or a part

1. Read the datasheet. Find the command table, the program flow chart, and
   the AC table for programming.
2. Write or extend a model in `_shared/ds_models/`. Cite the PDF page of
   each rule in the model header.
3. Add a spec for the part, with the pin map that the host sends
   (`firestarter_app` `EpromDatabase.get_bus_config`).
4. Copy `host_stubs.cpp` from an existing `test_ds_*` suite.
5. Add the suite to `test_filter` and to `shared_build_flags` (`-I`) in
   `[native_base]` in `platformio.ini`.
6. Break the handler on purpose in one place and make sure that a test
   fails. Then undo the change.
