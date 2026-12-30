# CLAUDE.md — Firestarter Firmware

This repository holds the Arduino C++ firmware for the Firestarter EPROM programmer. PlatformIO
builds it.

## What CI runs

Three workflows exist. Read the trigger before you decide that CI tested a commit.

| Workflow | Fires on | Publishes |
|---|---|---|
| `build.yml` | A push to any branch, and every pull request | Nothing. It is CI only. |
| `release.yml` | A push of a version tag `X.Y.Z`, `X.Y.ZbN` or `X.Y.ZrcN` on `main` | **A GitHub release.** Every release has four images: `uno`, `uno328pb`, `leonardo` and the PY32F071 image `micropetal`. A `b`/`rc` tag gives a pre-release with dev tools. A plain tag gives a stable release marked Latest, without dev tools. A failed build of any image fails the release. |
| `py32f071.yml` | A push to any branch, and pull requests that touch ARM paths | Nothing. It is the ARM build gate and never continues on error. It builds the PlatformIO envs `micropetal`, `micropetal_optin` and `micropetal_vpp_dac`. |

**Only a version tag publishes.** A merge to `main` publishes nothing. To make a release, use the
`release` skill of the meta repository. A commit that carries the binary command frame cannot be
tagged below `CF_MIN_FEATURE` (`3.3`): the meta release script and `release.yml` both refuse it.
The firmware releases independently of `firestarter_app`.

**The version comes from the tag.** `version_from_git.py` (a `pre:` extra_script) defines `VERSION`
from `git describe`: the tag itself on a tagged commit, `<next>.devN` between tags. With no release
tag in reach, the fallback in `include/version.h` (`0.0.0`) applies. `release.yml` also writes the
tag into `include/version.h` before it builds, because the CMake build of the PY32F071 port reads the header.

`build.yml` ignores a commit that touches only `**.md`, `**.sh`, `.gitignore`, `docs/`,
`documents/`, `images/`, `.vscode/` or `.editorconfig/`. It runs these steps in this order:

1. `pio test -e native`.
2. `pio test -e native_nodevtools` (no dev tools and no RAM test).
3. `pytest tests/ -v` (host compile-and-run regression tests).
4. `pio run` three times: plain, with `-D DEV_TOOLS=1`, and with `-D RAM_TEST=0`.

`release.yml` runs the same tests, then builds the configuration that the tag asks for. For a beta
or a stable tag (`3.3.1b1`, `3.3.1`), not an rc, it also checks the chip groups of the datasheet
suites (`ds_groups.py --check` of the meta repository, which stops the release on drift), and runs
the suites in warning mode (`pio test -v -e native_ds -a "-W"`), so a broken rule does not stop the
release.

**The MicroPetal builds with PlatformIO too, but only when you name its env.** `pio run -e
micropetal` uses the local platform in `platform/py32f071/pio/`, whose builder runs the CMake
project in `platform/py32f071/`. The firmware defines of the MicroPetal (`MONITOR_SPEED`,
`HARDWARE_REVISION`, `DATA_BUFFER_SIZE`, `RURP_HAS_HOST_SESSIONS`, `RURP_MICROPETAL_ROM_TOUCH`) are
in the build_flags of `platformio.ini`, and the USB identity is in its `custom_usb_*` options. `CMakeLists.txt` has no defaults for them.
The builder gives every `-D` to CMake, so `PLATFORMIO_BUILD_FLAGS` works as for AVR. CMake keeps
only the sources, the chip, the toolchain and the options that select sources
(`RURP_MICROPETAL_VPP_DAC`, and `RURP_DEV_TOOLS` from `-D DEV_TOOLS=1`). A plain `cmake` configure
stops with an error. The `micropetal*` envs are not in `default_envs`, because they need the GNU
Arm toolchain. The composite action `.github/actions/build-py32f071` installs the toolchain and
runs `pio run -e <env>`; both `py32f071.yml` and `release.yml` call it, and neither continues on
error. On ARM the linker removes the `firestarter_dev_tools_image` marker, so `release.yml` checks
the dev-tools setting of the `micropetal` image by the `dt_set_registers` symbol in its ELF. The image is
`.pio/build/<env>/firestarter_micropetal.hex`.

**Both test trees exercise code behavior.** `test/` holds the PlatformIO Unity suites. `tests/`
holds Python harness tests that compile and execute production code or preprocess production
safety guards. Do not add tests that enforce comments, exact source snippets, line numbers,
Git blob hashes, commit ancestry, design-record prose, or historical development decisions.
Both trees run in `build.yml`. No CI job runs a `pio` environment other than `native` and
`native_nodevtools`.

### Which channel ships dev tools

The shared `[env]` block in `platformio.ini` does not enable dev tools. For a pre-release tag,
`release.yml` sets `PLATFORMIO_BUILD_FLAGS` to `-D DEV_TOOLS=1` for its `pio run`. Each pre-release
image therefore implements `CMD_DEV_ADDRESS` (`7`) and `CMD_DEV_REGISTER` (`8`). The host commands
`firestarter dev addr` and `firestarter dev reg` need them. For a stable tag it sets no such flag,
so a stable image refuses both commands.

**`platformio.ini` tells you what a local build does. It does not tell you what ships.** To build
a local image that matches a pre-release artifact, run:

```bash
PLATFORMIO_BUILD_FLAGS="-D DEV_TOOLS=1" pio run -e leonardo
```

A plain `pio run` gives a stable-configured image. That image answers the two dev commands with an
unknown-command error. It still reports the version that `version_from_git.py` derives.

CI checks both directions. `build.yml` builds both configurations and fails if either image has
the wrong dev-command set. `release.yml` checks the same for the images it publishes, and checks
that each image carries the tag as its version string.

### The RAM test build flag

`RAM_TEST` (default `1`, value semantics like `DEV_TOOLS`) compiles in `CMD_RAM_TEST` (`18`), the
March C- test in `src/proms/march.cpp`. Every stable and pre-release image has it. `-D RAM_TEST=0`
drops it and saves about 720 B of flash on AVR. That build does not admit command 18 in
`is_memory_cmd()` and answers it with `MSG_ERR_UNKNOWN_CMD`. `build.yml` checks for the
`march_execute` symbol in both directions.

## Comments and messages

Comments, docstrings and messages say what the code does now, and the hardware, datasheet or
protocol facts that it depends on. Do not put decision logs in them: no planning, decision or
phase tags, no references to planning documents, no change history ("no longer", "previously",
"moved from"), no rejected alternatives, and no issue numbers. That history belongs in the commit
message and the pull request. A reserved ID gets a rule, not its history: "Do not reuse this ID."

## Architecture

### Protocol Dispatch

The firmware dispatches **only** on `handle->protocol`. It reads that value from the `protocol`
field of the command frame (the host's `algorithm` key). No second dispatch axis exists. The
`protocol` value alone sets the electrical identity of a chip family.

The SRAM protocols (`0x0E`, `0x27`, `0x28`, `0x29`) therefore go to `configure_sram`, never to
`configure_eprom`. This is important because `configure_eprom` enables the 12V VPP boost regulator.
That voltage is a hazard to a 5V SRAM part.

Dispatch uses the named `PROTO_<NAME>` constants in `include/proto_constants.h`. Each value is equal
to the raw hex dispatch key that it names. `PROTOCOLS.md` is the source of
truth for the name set.

**Before the protocol chain**, a `switch (handle->cmd)` sets the main operation for `CMD_READ` and
`CMD_WRITE`. The firmware has no standalone verify or blank-check command. The project reserves
their wire ordinals, 6 and 4. Never reuse them. `include/firestarter.h` records the reserved
ordinals.

`configure_memory` in `src/proms/memory.cpp` dispatches in this order. Keep this list the same as
the code:

1. `PROTO_FLASH_INTEL` (`0x10`) → `configure_flash_intel()`. Intel 28F command-register flash.
2. `PROTO_EEPROM_PARALLEL` (`0x0D`) → `configure_eeprom28c()`. AT28C-series 5V EEPROM, page write.
3. `PROTO_FLASH_NOR_UNLOCK` (`0x06`) → `configure_flash_nor_unlock()`. AMD unlock flash, sector
   erase.
4. `PROTO_FLASH_5V_PAGE` (`0x05`), `PROTO_PHANTOM_0x35` and `PROTO_PHANTOM_0x39` →
   `configure_flash_5v_page()`. Page-write flash. Only `0x05` has database chips. The two phantom
   values have no chips. The host database pipeline does not emit them.
5. `PROTO_EPROM_28PIN` (`0x07`), `PROTO_EPROM_32PIN` (`0x08`) and `PROTO_EPROM_24PIN` (`0x0B`) →
   `configure_eprom()`. The UV-EPROM family.
6. `PROTO_SRAM_32PIN` (`0x0E`), `PROTO_SRAM_24PIN` (`0x27`), `PROTO_SRAM_28PIN` (`0x28`) and
   `PROTO_SRAM_32PIN_NVRAM` (`0x29`) → `configure_sram()`. This arm never enables the VPP regulator.
7. All other values → `configure_not_implemented()`. This catches FWH (`0x11`) and GAL/PLD (`0x2A`,
   `0x2B`, `0x2C`), which RURP hardware cannot drive, `protocol == 0` and each unknown
   value (`0x34`, removed in henols/firestarter#224, is one). It returns `MSG_ERR_PROTOCOL_NOT_IMPLEMENTED` (`0xBB`) and
   changes no hardware state.

`configure_memory` selects the handler before it touches the bus. It writes address 0 to the
address registers only for a protocol that steps 1 to 6 accept, and then calls the handler.

**Fail-closed rule.** Step 7 sends each named-infeasible, unknown or zero value to
`configure_not_implemented()`, before any register write. No other dispatch path exists for them.

### Algorithm Handlers

The `PROTO_` token is the number. A token name changes no dispatch and no value. All handler files
are in `src/proms/`.

| Protocol | `PROTO_` token | File | VPP | Behaviour |
|---|---|---|---|---|
| `0x07` | `PROTO_EPROM_28PIN` | `eprom.cpp` | Drop-resistor route | 28-pin UV-EPROM. Refer to the 27C section. |
| `0x08` | `PROTO_EPROM_32PIN` | `eprom.cpp` | Drop-resistor route | 32-pin UV-EPROM. Refer to the 27C section. |
| `0x0B` | `PROTO_EPROM_24PIN` | `eprom.cpp` | Direct VPE route | 24-pin UV-EPROM. Refer to the 27C section. |
| `0x0D` | `PROTO_EEPROM_PARALLEL` | `eeprom_28c.cpp` | None (5V) | SDP disable, then DQ7 page poll. Refer to the 0x0D section. |
| `0x0E`, `0x27`, `0x28`, `0x29` | `PROTO_SRAM_32PIN`, `_24PIN`, `_28PIN`, `_32PIN_NVRAM` | `sram.cpp`, `march.cpp` | None (5V) | Generic read and write. `CMD_RAM_TEST` (`18`) runs March C- on all four protocols, once for each data background (`0x00`, `0x55`, `0x33`, `0x0F`). It stops at the first failure and sends `MSG_ERR_RAM_TEST` (`0xC5`) with the element (`background × 6 + element`, 0-23), address, expected value and value read. The firmware cannot tell a non-volatile row from a volatile one. The host warns that the stored data is lost on a non-volatile part, and runs the test. |
| `0x06` | `PROTO_FLASH_NOR_UNLOCK` | `flash_nor_unlock.cpp` | None (5V) | AMD unlock. Chip erase, or sector erase at a non-zero address. Each program and erase waits on DQ7. A write at a non-zero address does not erase. The command cycles go to 5555h/2AAAh, or to 555h/2AAh when the host sets `FLAG_UNLOCK_555` (`0x800`, `flash_util_load_command_P`). |
| `0x05` | `PROTO_FLASH_5V_PAGE` | `flash_5v_page.cpp` | None (5V) | Page write, then DQ7 poll. Software chip erase. |
| `0x35` | `PROTO_PHANTOM_0x35` | `flash_5v_page.cpp` | None (5V) | Phantom. No database chips. The upstream label names an ITE EC MCU. |
| `0x39` | `PROTO_PHANTOM_0x39` | `flash_5v_page.cpp` | None (5V) | Phantom. No database chips. No upstream algorithm constant exists. |
| `0x10` | `PROTO_FLASH_INTEL` | `flash_intel.cpp` | Regulator on pin 1 (`CTRL_VPP_P1_ENABLE`), routed only after the rail measures in the window | Command register, status-register poll. |

### The three 27C rows (`0x07`, `0x08`, `0x0B`)

The three rows share one write path in `eprom.cpp`. This section gives the shared behaviour first.
The table after it gives only the differences.

**Per-byte loop.** The path applies a fixed-width pulse and then reads the byte. It repeats until
the byte matches the data or a budget ends.

**Pulse width.** The database `pulse-delay` field sets the width. The row fallback applies only
when `pulse_delay == 0`.

**Pulse pin.** The program pulse is on /CE (`memory_set_data`), with /PGM held low through the
address latch. /PGM is a latch bit, and the latches share the data bus with the part: a /PGM edge
puts the latch byte on the data pins while /CE is low. The erase pulse of a row with a /PGM line
(`bus_config.rw_line` not `0xFF`) is on /PGM, inside a window where /CE is already low:
/CE falls `EPROM_PGM_CE_SETUP_US` (3 µs) before /PGM falls and rises the same time after /PGM
rises. The data pins are don't-care in the erase row of these parts.

**VPP during the verify.** A 28-pin or 32-pin row with its own VPP pin (`using_p1_as_vpp`) reads
each per-pulse verify with VPP at the program level, as the Program Verify row of its datasheet
needs. The route goes up at the first pulse pass of a group and comes down when the group is at
target. Every other row drops the route after each pulse pass. The final verify pass always reads
with the route down. The route switches only with /OE and /CE high.

**Route selection.** The function `eprom_hv_route_mask()` selects the high-voltage route from the
`vpp_path` value of the row. `eprom_check_vpp()` and the write path both call it, so the firmware
measures the same route that it applies. The option `--vpe-as-vpp` changes the route to the direct
VPE path.

**High-voltage teardown.** Each **error** exit from the write path goes through one exit wrapper.
That wrapper disables all high-voltage routes in the control register. A **successful** block
leaves the route on, so the next block does not pay the settle time again. `command_done()` disables
the route at the end of the operation. This hardware-level teardown sequence still needs a
focused executable regression test; source text checks must not substitute for one.

**No overprogram.** The firmware has no overprogram (margin) pulse. No 27C row uses DQ7 polling.
DQ7 polling is a flash-family method.

**Progress inside a block.** The per-byte loop sends `MSG_DATA_PROGRESS` (`0xE0`). A timer at
`EPROM_PROGRESS_EMIT_INTERVAL_MS` (1000 ms) controls the send. A byte count does not. The payload
is the absolute chip address and the operation end address. Two code paths send `0xE0`: this loop,
and `march_execute()` in `march.cpp` (refer to "The RAM test progress frame" below). Two limits
apply to this loop:

- **EPROM path only.** Flash, EEPROM (`0x0D`), SRAM and all other families send progress once per
  block.
- **`leonardo` and native only.** On `SERIAL_ON_IO` targets (`uno`, `uno328pb`) the send and its
  `last_emit_ms` state compile out. This is a hardware limit:
  1. `rurp_set_programmer_mode()` stops the UART for the full programmer-mode window.
  2. The Uno `rurp_log_id` override then holds frames in a 4-slot buffer (`include/deferred_log.h`).
  3. When that buffer is full, an error, control or data frame replaces the newest INFO or WARN
     frame. A new INFO or WARN frame, or any frame when no INFO or WARN frame is held, is lost
     without an error.
  4. A progress frame per byte would fill the buffer with frames that must not be lost, so a later
     `MSG_ERR_MAX_PULSES` frame could still be lost and a program failure would become a host
     transport timeout.

  The `test_messages` suite tests the buffer rule in `deferred_log.h`. Native tests do not compile
  `src/boards/uno_rurp_shield.cpp`, and the capture stub lacks its `com_mode` gate. Verify the
  behavior on the target board before changing this path.

**The RAM test progress frame.** `march_execute()` sends one `MSG_DATA_PROGRESS` frame per batch
callback (`MARCH_BATCH_SIZE` addresses), on every target, `uno` and `uno328pb` included. The last
batch reports the total. The host does not ack these frames. The rule that keeps this safe on
`SERIAL_ON_IO` targets: **one `march_execute()` callback sends at most one frame.** A batch that
finds a bad cell sends `MSG_ERR_RAM_TEST` and returns before the progress send. A second frame in
the same callback could fill the 4-slot buffer and lose `MSG_ERR_RAM_TEST`. Verify the behavior on
the target board before you change either sender.

Per-row differences:

| | `0x07` | `0x08` | `0x0B` |
|---|---|---|---|
| Pins | 28 | 32 | 24 |
| `vpp_path` | `VPP_PATH_DROP_RESISTOR` | `VPP_PATH_DROP_RESISTOR` | `VPP_PATH_DIRECT_VPE` |
| Fallback width | 1000µs | 100µs | 500µs |
| `verify_mode` | `VERIFY_PER_PULSE_PLUS_FINAL` | `VERIFY_PER_PULSE_PLUS_FINAL` | `VERIFY_PER_PULSE` |
| `max_pulses` | 25 | 25 | 255 |
| `energy_cap_us` | 0 (no cap) | 0 (no cap) | 50000 (50 ms) |
| `--vpe-as-vpp` | Changes the route to direct VPE | Changes the route to direct VPE | No effect. The route is already direct. |

The table is in `src/proms/eprom_params.cpp`, and `configure_eprom()` in `eprom.cpp` applies the
fallback widths. `max_pulses`, `energy_cap_us` and the fallback widths come from the generated
`include/eprom_rows.h` (meta `tools/protocol/eprom_rows.toml`).

`VERIFY_PER_PULSE_PLUS_FINAL` reads the full array one more time after the loop is complete. A
mismatch in that pass sends `MSG_ERR_VERIFY` (`0xAF`) with the same 5-byte payload that
`memory_verify_execute` uses. `VERIFY_PER_PULSE` reads each byte after each pulse and does no final
pass. `FLAG_SKIP_FINAL_VERIFY` (`0x200`) drops the final pass: the host sets it for
`write --verify`, which reads the whole region back itself. The per-pulse verify always runs.

**Error IDs per row:**

- `MSG_ERR_MAX_PULSES` (`0xBD`) can occur on all three rows.
- `MSG_ERR_ENERGY_CAP` (`0xBE`) needs `energy_cap_us > 0`. It can occur on `0x0B` only.
- The pre-flight refusal `MSG_ERR_PULSE_TOO_WIDE` (`0xAE`) can occur on all three rows for a pulse
  above `EPROM_PULSE_MAX_US` (65535µs). On `0x0B` it also occurs for a pulse above `energy_cap_us`.

**The `0x0B` energy cap.** Each shipped pulse width divides 50000µs exactly. 200µs, 500µs and 1000µs
give 250, 100 and 50 pulses. With an arbitrary `--pulse-us` value `w`, the total at failure is
less than `energy_cap_us + w`. The largest possible total is 99998µs, from two pulses at
`w = 49999`. At `w = energy_cap_us` only one pulse can occur.

**The `0x08` drop bit.** The drop bit selects the VPP *level*. It does not select a route.

- On Rev 2-class hardware (`REVISION_2_0`, `_2_1`, `_2_2`, `_2_3`) the bit stays set through each
  `set_address()` of the block.
- On Rev 0 and Rev 1 the firmware clears the bit after the first `set_address()`. The two logical
  bits share one physical line on that hardware.

The preserve mask (`mem_util_ctrl_keep_mask` in `memory.cpp`, derived once per command into
`bus_config.ctrl_keep_mask`) uses the hardware revision only, inside `#ifdef HARDWARE_REVISION`.
`eprom.cpp` has no `handle->pins >= 32` clear.

The firmware turns on the pin-1 VPP switch (the Q8 collector). Jumpers, not the firmware, connect
that switch to the socket:

- Rev 0/1: JP3 connects it to socket pin 1 ("32pin") or socket pin 3 ("28pin").
- Rev 2.x: JP5 is a solder jumper that ships bridged. It connects the switch to socket pin 1. That is
  pin 1 of a 32-pin part, so JP4 stays open. JP4's common pad is also socket pin 1. On Rev 2.2 and
  later, the pole toward the board edge joins it to socket pin 3 (28-pin pin 1). The pole toward
  the ZIF socket joins it to socket pin 25 (24-pin pin 21). The Rev 2.0/2.1 "Closed" position is
  inferred to reach socket pin 3. It is not measured.

**Pin 1 during a read (32-pin VPP-on-pin-1 parts, issue #142).** A read drives the VPP bus line
high, because these parts need VPP at VCC level in read mode. On Rev 2.x, line 21 is the pin-1
switch itself, so the read puts VPE on pin 1. With the regulator off, +5 V holds VPE at about
4.8 V through L1 and D1. Two rules apply:

- The read drives line 21 high only while `CTRL_VPP_REGULATOR_ENABLE` is off
  (`read_high_needs_reg_off`). The chip-ID read and the reads in the write path do not drive it
  high. In the write path only the program route puts VPP on pin 1 (refer to "VPP during the
  verify").
- A `CMD_READ` waits until `RURP_VPE_DISCHARGE_MS` (200 ms) has passed since the regulator was
  last switched off (`rurp_get_regulator_off_ms()`), so that C9 can discharge.

On Rev 0/1, line 21 is the A18 latch bit, which reaches pin 1 through D33 as a logic level, so no
wait is necessary.

The host table `firestarter_app/firestarter/jumper_table.py` gives the setting for each pin map.
Only the control-register stream shows the `0x08` route. No test on a real part shows it. This is not a claim that `0x08` VPP is
correct on silicon.

**Program-VCC limit (accepted).** The four vendor algorithms raise VCC to about 6.25V during
programming. This shield cannot raise VCC. The per-byte loop gives correct timing, pulse count and
verify. It cannot give the silicon margin that the raised VCC gives. The `verify_mode` comment in
`include/eprom_params.h` names this limit.

### Protocol `0x0D` notes (AT28C and 28C-family EEPROM)

`configure_eeprom28c()` in `eeprom_28c.cpp` has a **standalone chip erase**. Its `CMD_ERASE` arm
calls `eeprom28c_erase_execute`. That function sends the **software** six-byte chip-erase sequence
from the Atmel application note "Software Chip Erase" (Rev. 0544B-10/98):

```
5555<-AA, 2AAA<-55, 5555<-80, 5555<-AA, 2AAA<-55, 5555<-10
```

The erase uses the same timed write function as the SDP sequences:

1. An SDP-disable sequence runs first.
2. The six-byte erase sequence runs.
3. An unconditional `RURP_DELAY_MS(AT28C_TEC_MAX_MS)` follows. This is the 20 ms `tEC`, with no poll.

The six writes are inline, not a `.data` table, so the erase uses 0 bytes of RAM. No sector erase
exists.

**Do not implement the datasheet *hardware* Chip Erase mode.** It needs **12V on OE, pin 22** of
`DIP28_28C256`, and that voltage damages a 5V part. Do not add that 12V path from the datasheet. For the same reason, algorithm 5
never gets `FLAG_CAN_ERASE`. No firmware function implements the 12V path.

`write` does **no blank check** on this protocol. Each page write erases the page internally. The
host `blank` command is available as a separate step.

**Only software tests prove this code.** `0x0D` stays `UNVERIFIED`. No test shows that the write
path works on a real part. The firmware reports that it sent the SDP-disable sequence and how long
the sequence took. The part does not report its SDP state. A sent sequence therefore proves nothing
about the state before or after. `PROTOCOLS.md` has the full model.

### Wire Protocol

The host sends each command as one binary command frame, framed as COBS with a CRC8, at 250000
baud. `cmd_decode()` in `src/command_decoder.c` decodes the frame into `firestarter_handle_t`:

```
[0xF5 magic][version u8][cmd u8][flags u16 BE][length u16 BE][payload]
```

Each multi-byte field is big-endian. `cf_payload_kind()` gives the payload of each command: the
58-byte memory payload, the 14-byte config payload, or no payload. A command that the table does not
name carries no payload. The dispatch switch then refuses it with `MSG_ERR_UNKNOWN_CMD`, as before.

**`include/command_frame.h` is a generated file. Do not edit it.** The source of truth is
`tools/protocol/command_frame.toml` in the meta repository. Codegen runs only there. The same run
writes `test/native/avr/test_command_decode/command_vectors.h`. The host test suite encodes the same
frames.

The memory payload carries every command parameter, so no value can stay from an earlier command.
A command without a memory payload clears `protocol` and `pulse_delay`, so no field of an earlier
chip stays in the handle.
`0` still means "not sent": `pulse_delay` `0` selects the handler default, `region_end` `0` means
the whole device, `chip_id` `0` skips the ID check. `0xFF` in a bus-line field means "no line".

The decoder checks the full frame before it writes any handle field. The refusals are:

- `MSG_ERR_BAD_FRAME` (`0xA0`): the frame is shorter than the header, or the magic is wrong. A
  JSON-era host gets this answer, because its first byte is `{`.
- `MSG_ERR_FRAME_VERSION` (`0xC3`), with `CF_VERSION` as its parameter: the magic is right and the
  frame version is not `CF_VERSION`. The host compares the parameter with its own frame version to
  find the older side. Every later frame version must answer a mismatch the same way.
- `MSG_ERR_BAD_COMMAND` (`0xC2`), with a `CF_REFUSE_*` reason code: an undefined flag bit, a
  length that does not agree with the command, an address line outside bus lines 0–23, a duplicate
  address line, a gap in the address lines, a control or static-high line outside the bus, a read
  timing above 1000 µs, a `vpp_mv` above 25000, a start address past the end, an unknown config
  value (this includes the retired calibration `vcc` bit, `0x08`), or a `rev` that is not 0–5 or
  255. A memory command (`is_memory_cmd()`) also needs a non-zero `mem_size`, `protocol` and `pins`.
  `vpp_mv` 0 is valid: a chip with no VPP sends none. Each high-voltage step (the 27C pre-flight
  `eprom_check_vpp`, the `0x10` `flash_intel_vpp_up`) refuses a `vpp_mv` of 0 with the same
  `MISSING_FIELD` code (`mem_util_refuse_missing_vpp`). The `0x0D` and `0x10` chip-ID steps
  measure their rail against `AT28C_A9_ID_MV` and `FLASH_INTEL_A9_ID_MV` (12 V, the datasheet A9
  identification voltage) when the frame has no `vpp_mv`.

Before the binary protocol, the JSON parser clamped the read timings to 1000 µs. The decoder
refuses them. It also refuses the bus-line values that the JSON parser used as unchecked shift
counts (issue #115).

### Operation-Setup Ack (`MSG_OK_READY`)

`init_programmer_framed` in `src/firestarter.cpp` sends this ack after it parses a command. The ack
is one byte blob. Its length tells the host which fields it contains:

```
[buffer_size u16 BE][hw_revision u8][ver_len u8][ver bytes][vcc_mv u16 BE]
```

`src/hardware_operations.cpp` and `src/dev_tools.cpp` send a short form that holds `buffer_size`
only.

- **`buffer_size`** — the data chunk size for this command, 2 bytes. The host reads it from every
  ack and sends chunks of exactly this size. `fs_ready_chunk_size()` in `include/ready_chunk.h`
  sets it:
  - `0x05`, `0x35`, `0x39` and `0x0D`: `DATA_BUFFER_SIZE` rounded down to whole pages. A chunk
    then never splits a page. The `0x05` page write refuses a block that is not whole pages.
  - All other protocols, and the short form: `DATA_BUFFER_SIZE`.

  `DATA_BUFFER_SIZE` is 1280 on `uno` and `uno328pb`, 1792 on `leonardo`, and 512 by default. It
  need not be a multiple of 512, but it must be at least 512, the largest page.
- **`hw_revision` and `ver`** — the hardware-revision byte, then the firmware-version string. The
  string length changes with the board name. **Read `ver` at the offset that `ver_len` gives, never
  at a fixed index.** The host cannot connect to a firmware build that does not send this field.
  `_probe_port` in `firestarter_app` raises `FirmwareOutdatedError`.
- **`vcc_mv`** — the board supply that `rurp_read_vcc_mv()` measures, after `ver`. It is 0 when the
  reading fails. The host compares it with the operating VCC of the chip, and refuses a mismatch
  before it sends the operation-start ack. A host that finds no `vcc_mv` assumes a 5 V supply.

The ack has no write-time budget. The host calculates the worst-case time per block itself
(`firestarter/write_budget.py` in `firestarter_app`), from the protocol, the pulse width and
`buffer_size`. `max_pulses`, `energy_cap_us` and the fallback pulse widths come from
`include/eprom_rows.h`, which the meta repository generates from `tools/protocol/eprom_rows.toml`
together with the host's `eprom_rows.py`. **`include/eprom_rows.h` is a generated file. Do not edit
it.** Change the values in `eprom_rows.toml` and run the meta sync.

The catalog entry for `MSG_OK_READY` is a variable-length byte blob (`param_bytes = -1`). A new
field at the end of the ack therefore needs no catalog edit and no codegen run.

**`--pulse-us` and the wire.** The host option `firestarter write --pulse-us N` accepts `1..65535`.
That range copies minipro, where `-o pulse=N` is a `uint16`. **It is not a wire limit.**
The frame carries `pulse-delay` as a `uint32_t` with no clamp. The firmware limit is the
pre-flight refusal `MSG_ERR_PULSE_TOO_WIDE` (`0xAE`) in `configure_eprom`. It runs before any high
voltage is on. It refuses a pulse above `EPROM_PULSE_MAX_US` (65535µs) on every row, and a pulse
above `energy_cap_us` on the `0x0B` row. The host range never reaches the first limit, so the host
copies no table value to prevent it.

### Bandgap Calibration

The host calculates the calibration. `hw_get_config` sends `MSG_OK_CFG` with the stored bandgap
and the raw bandgap ADC count. The firmware takes that count in programmer mode, because every
voltage measurement is taken in that mode. `firestarter cal --vcc` calculates
`bandgap_mv = meter_mv * count / 1024`, refuses a result outside 1000–1200 mV, and writes the result
with the config `bg` value. The firmware refuses a stored bandgap outside the same window
(`rurp_config_commit`). On the PY32F071 port the count is 0, and the decoder refuses `bg`.

### Platform Layer

Shared code (`src/proms/`, the `src/*.cpp` files and `src/boards/rurp_serial_utils.cpp`) must not
include `<Arduino.h>`. It uses two seams:

- **Timing:** `RURP_MILLIS()`, `RURP_MICROS()`, `RURP_DELAY_MS()` and `RURP_DELAY_US()` from
  `include/rurp_platform.h`.
- **Serial:** the `rurp_serial_port_*` functions in `include/rurp_serial_port.h`.

Arduino is the AVR backend only. It stays in the AVR board files, in
`src/boards/rurp_serial_port_arduino.cpp` and in the AVR branch of `include/rurp_revision_adc.h`.
The py32f071 backend is `platform/py32f071/src/serial_port.cpp` and `timing.cpp`.

On host builds, `rurp_platform.h` includes `<Arduino.h>`, which is a test fake there. The `RURP_*`
macros then call `millis()`, `delay()` and the other Arduino names, so ArduinoFake can stub them.

### Key Files

- `include/command_frame.h` — **a generated file. Do not edit it.** The frame layout and limits.
- `test/native/avr/_shared/host_pin_maps.h` — **a generated file. Do not edit it.** The host pin
  maps of the datasheet suites. The meta repository writes it with `tools/pinmap/sync_to_subrepos.sh`
  from the `firestarter_app` chip database.
- `test/native/avr/_shared/ds_pinouts.h` — **a generated file. Do not edit it.** The datasheet DIP
  pinouts (`PINOUT_<id>()`) and the socket table of the datasheet suites. The meta repository writes it
  with `tools/pinmap/sync_pinouts.sh` from `tools/pinmap/pinouts.toml`.
- `include/messages.h` — **a generated file. Do not edit it.** It holds message IDs only. The source
  of truth is `tools/catalog/messages.toml` in the meta repository. Codegen runs only there. To change
  a message, edit `messages.toml`, run the codegen in the meta repository, and sync the result here.

### Constants

`CTRL_VPP_VPE_DROP_ENABLE` in `rurp_pinout.h` is `0x01` in a build without `HARDWARE_REVISION`
and `0x100` in a build with it.

Control flag `FLAG_UNLOCK_555` (`0x800`) applies to protocol `0x06` only. The host sets it from
the chip database fact `programming.unlock_addresses`.

Control flag `0x08` in `firestarter.h` is **reserved. Never reuse it.** It was the skip-blank-check
flag. Shipped hosts still send it. `constants.py` in `firestarter_app` records the same reservation.

`firestarter_app/firestarter/constants.py` duplicates these values. Change both sides together.

### Hardware Revision Detection

The shield has no pull-up on A3: Rev 2.x has R41 to ground, and Rev 0/1 has nothing. A3 on a
Rev 0/1 shield therefore floats, and **a floating ADC input reads any value**, also the mid band.
Detection reads A3 two times through `rurp_read_revision_adc10(divider, pull_up, out)`:

1. With the internal pull-up on. At or above `ADC_A3_PULLUP_OPEN_MIN`, nothing drives A3: Rev 0/1.
   A2, also read with the pull-up on, selects Rev 1 (`< 1000`) or Rev 0.
2. Otherwise with the pull-up off (high-Z). The bands (200, 220, 600) identify the **A3-net
   composition**, not the R41 value: R41 only, to ground → low band; an external pull-up → mid
   band; high → `REVISION_UNKNOWN`.

Never read A3 without the pull-up to decide Rev 0/1. Each board backend returns the pin high-Z with
no pull-up, because A2 is also the VPP measurement input. On the PY32F071 the pull-up reading puts
the pin in digital-input mode with its pull-up while the ADC samples it.

The `ADC_A3_PULLUP_OPEN_MIN` and `ADC_BAND_R41_*` defines in `rurp_pinout.h` are the source of truth for these thresholds. The
"Revision detection" section of `PINOUTS.md` names these defines, not their values. If you
rename or add a band, update that section in the same change.

### PY32F071 Design Record

`platform/py32f071/DESIGN.md` is the one design record for the port. It holds the flash map and
config storage, the three-tier flash path, the flash budget, the USB identity and the MicroPetal Uno
R1 board (`micropetal`), the only board of the port. The project owner tested its socket commands on a
MicroPetal Uno before the board went to the stable channel. `platform/py32f071/README.md` gives the status and points to it.

Treat `DESIGN.md` as design documentation, not a test oracle. Changes to flash geometry, the
configuration region or hardware assumptions require review against the actual linker and
firmware, plus an appropriate executable test. Neither comment presence nor matching prose
is evidence of correct hardware behavior.

**When you change a fact in `DESIGN.md`, update the linker script or source in the same commit.**

## Native (Host) Test Environment

The Unity suites under `test/native/avr/` run on the host through PlatformIO `platform = native`.
They need no AVR board.

### Configuration

`[native_base]` in `platformio.ini` holds the shared settings. `[env:native]` and
`[env:native_nodevtools]` both use `extends = native_base`. `[env:native]` adds `-D DEV_TOOLS=1`.
`[env:native_nodevtools]` adds `-D RAM_TEST=0`.

The handlers still call `rurp_*` hardware functions and use `LOG_*_MSG` PROGMEM strings. Each suite
has a `host_stubs.cpp` with no-op versions of these symbols. Shared stub code and shared test data
are in `test/native/avr/_shared/`.

The `test_dispatch` suite compares the three operation pointers that `configure_memory` sets with
the pointers that the expected `configure_<family>()` sets (`_shared/dispatch_expect.h`), and checks
`handle->response_code`. It never checks register side effects, so no-op stubs are sufficient for it.

### Datasheet-cited suites (`test_ds_*`)

The `test_ds_*` suites test each programming protocol against the datasheet of a real part. A
suite runs the real handler. A virtual socket (`_shared/ds_socket.inc`, with the real register code
under test) gives the pin levels to a behavioral model of the part
(`_shared/ds_models/`). The model records each break of a datasheet rule, with its rule key, its
PDF page and its category (FIRMWARE or HARDWARE). The PDFs are in `firestarter_app/datasheets/`.

**The datasheets are the only ground truth.** A test, a model and the socket take no value from
the firmware and no bench or `dev test` result. The socket takes the shield from the schematics in
`document/` and the KiCad files. A pin is at one of four levels (`LOGIC_LOW`, `LOGIC_HIGH`, `VPP`,
`VPE`), and each level always has the datasheet value. The latch bits select the rail level. A pin
gets the rail when the board has a route to it: the tests do not use the jumper settings.

**A datasheet rule is a hard rule, and a model is complete.** Never change a model or a test to
match the firmware. A model implements every function of its part, also the ones that the firmware
does not use. A test that breaks a FIRMWARE rule fails. With `-a "-W"` it prints
`WARNING: <group> (<test>): <message>` and passes. A HARDWARE rule is a warning in both modes.
`-W` applies only to a suite that gives `ds::FIRMWARE_SUITE` to `ds::select_tests()`: a failure of
the `test_ds_models` self-tests fails in both modes. Do not add a list of known failures. The suites run only on request (`pio test -e native_ds`) and in the
release of a beta or a stable tag: `pio test -e native` and `build.yml` do not run them.

Each operation runs once for each chip group of `_shared/ds_groups.json`. **That file is
generated. Do not edit it.** The meta repository writes it with `tools/dsgroups/sync_to_subrepos.sh`
from the app chip database. A test runs on Rev 2.2 (`_rev22`), and on Rev 0/1 (`_rev01`) only when
it uses a route that differs between the shields (`_shared/ds_shields.h`). `-a "-c NAME"` runs the
groups and the pin map of one chip; `-a "-f NAME"` runs only the tests whose name includes NAME
(`_shared/ds_filter.h`). `test_ds_models` tests the socket and the models with a pin-level driver
(`_shared/ds_pins.h`), without the firmware. The options, the chip groups, the rule categories, the
limit of the virtual clock and the steps to add a part are in `test/native/avr/DATASHEET_TESTS.md`. Each type of operation has one base
test (`_shared/ds_base.h`), and each suite has a part table (`_shared/ds_part_table.h`): a suite
does not write its own read, write, erase or chip ID check.

### Add a native test suite

1. Put the `test_*.cpp` files in `test/native/avr/<dirname>/`.
2. Add `native/avr/<dirname>` to the `test_filter` list in `[native_base]`. `pio test` does not see
   a suite that is not in this list.
3. Add `-I test/native/avr/<dirname>` to `shared_build_flags` in `[native_base]`.
4. Add stubs to the suite's `host_stubs.cpp` only if the suite calls more `rurp_*` functions.

Both lists are in `[native_base]`, so one entry in each list adds the suite to `[env:native]`.
`[env:native_nodevtools]` has its own `test_filter` with only the suites whose behaviour depends on
`DEV_TOOLS` or `RAM_TEST`. Add a suite there too only if it does.
