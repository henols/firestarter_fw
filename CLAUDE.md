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
`documents/`, `images/`, `.vscode/` or `.editorconfig/`. It runs the three test commands of
"Tests" below, in that order, then `pio run` three times: plain, with `-D DEV_TOOLS=1`, and with
`-D RAM_TEST=0`.

`release.yml` runs the same tests, then builds the configuration that the tag asks for.

**The MicroPetal builds with PlatformIO too, but only when you name its env.** `pio run -e
micropetal` uses the local platform in `platform/py32f071/pio/`, whose builder runs the CMake
project in `platform/py32f071/`. The firmware defines of the MicroPetal (`MONITOR_SPEED`,
`HARDWARE_REVISION`, `DATA_BUFFER_SIZE`, `RURP_HAS_HOST_SESSIONS`, `RURP_STREAMED_READ`, `RURP_MICROPETAL_ROM_TOUCH`) are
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
   value (for example `0x34`). It returns `MSG_ERR_PROTOCOL_NOT_IMPLEMENTED` (`0xBB`) and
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
| `0x07` | `PROTO_EPROM_28PIN` | `eprom.cpp` | Drop-resistor route | 28-pin UV-EPROM. Refer to `src/proms/CLAUDE.md`. |
| `0x08` | `PROTO_EPROM_32PIN` | `eprom.cpp` | Drop-resistor route | 32-pin UV-EPROM. Refer to `src/proms/CLAUDE.md`. |
| `0x0B` | `PROTO_EPROM_24PIN` | `eprom.cpp` | Direct VPE route | 24-pin UV-EPROM. The pulse is /CE low, or CE/PGM high with `FLAG_CE_PULSE_HIGH` (`0x800`). Refer to `src/proms/CLAUDE.md`. |
| `0x0D` | `PROTO_EEPROM_PARALLEL` | `eeprom_28c.cpp` | None for a write. A9 for the chip ID, /OE (`CTRL_VPE_ENABLE`) for the chip erase | SDP disable, then DQ7 page poll. Refer to `src/proms/CLAUDE.md`. |
| `0x0E`, `0x27`, `0x28`, `0x29` | `PROTO_SRAM_32PIN`, `_24PIN`, `_28PIN`, `_32PIN_NVRAM` | `sram.cpp`, `march.cpp` | None (5V) | Generic read and write. `CMD_RAM_TEST` (`18`) runs March C- on all four protocols, once for each data background (`0x00`, `0x55`, `0x33`, `0x0F`). It stops at the first failure and sends `MSG_ERR_RAM_TEST` (`0xC5`) with the element (`background × 6 + element`, 0-23), address, expected value and value read. The firmware cannot tell a non-volatile row from a volatile one. The host warns that the stored data is lost on a non-volatile part, and runs the test. |
| `0x06` | `PROTO_FLASH_NOR_UNLOCK` | `flash_nor_unlock.cpp` | None (5V) | AMD unlock. Chip erase, or sector erase at a non-zero address. Each program and erase waits on DQ7, and on DQ5 with `FLAG_DQ5_FAIL` (`0x1000`). A write at a non-zero address does not erase. The command cycles go to 5555h/2AAAh, or to 555h/2AAh when the host sets `FLAG_UNLOCK_555` (`0x800`, `flash_util_load_command_P`). |
| `0x05` | `PROTO_FLASH_5V_PAGE` | `flash_5v_page.cpp` | None (5V) | Page write, then DQ7 poll. Software chip erase. With `FLAG_BOOT_BLOCK_LOCKOUT`, the erase and the write first read the boot block lockout in ID mode (00002h, and 14 below the top). A lock refuses the erase with `MSG_ERR_FL4_BOOT_BLOCK_LOCKED` (a warning with `FLAG_FORCE`). A write warns once and reads each chunk back after its last page, so a page in a locked block fails with `MSG_ERR_VERIFY`, or with `MSG_ERR_FL4_VERIFY_TIMEOUT` when its DQ7 poll times out first. |
| `0x35` | `PROTO_PHANTOM_0x35` | `flash_5v_page.cpp` | None (5V) | Phantom. No database chips. The upstream label names an ITE EC MCU. |
| `0x39` | `PROTO_PHANTOM_0x39` | `flash_5v_page.cpp` | None (5V) | Phantom. No database chips. No upstream algorithm constant exists. |
| `0x10` | `PROTO_FLASH_INTEL` | `flash_intel.cpp` | Regulator on pin 1 (`CTRL_VPP_P1_ENABLE`), routed only after the rail measures in the window; also on /OE (`CTRL_VPE_ENABLE`) for a boot block command | Command register, status-register poll. Block erase with the 28F001BX map under `FLAG_TOP_BOOT` (`0x800`) or `FLAG_BOTTOM_BOOT` (`0x1000`). |

### Handler details

`src/proms/CLAUDE.md` holds the write path of the three 27C rows (`0x07`, `0x08`, `0x0B`) and the
notes of protocol `0x0D`. It loads when you work in `src/proms/`. These rules apply everywhere:

- **The `0x0D` erase is the datasheet Chip Erase, with VH (12 V) on /OE.** The host sets
  `FLAG_CAN_ERASE` only for a part whose datasheet gives this mode. The firmware puts the rail on /OE only inside
  `CMD_ERASE` with that flag. A rail above VH max is an error, a warning with `FLAG_FORCE`. When
  the rail cannot be measured (Rev 0, or an unusable calibration), the erase warns and runs. No
  other `0x0D` operation puts the rail on /OE.
- **Refuse only what the shield cannot do.** A voltage check that fails is an error that
  `FLAG_FORCE` turns into a warning. When the rail cannot be measured, `mem_util_rail_measurable()`
  warns and the operation runs without the check.
- Each error exit of the 27C write path goes through the one exit wrapper that turns off all
  high-voltage routes. Keep it that way.

### Wire Protocol

The host sends each command as one binary command frame, framed as COBS with a CRC8, at 250000
baud. `cmd_decode()` in `src/command_decoder.c` decodes the frame into `firestarter_handle_t`:

```
[0xF5 magic][version u8][cmd u8][flags u16 BE][length u16 BE][payload]
```

Each multi-byte field is big-endian. `cf_payload_kind()` gives the payload of each command: the
58-byte memory payload, the 14-byte config payload, or no payload. A command that the table does not
name carries no payload. The dispatch switch then refuses it with `MSG_ERR_UNKNOWN_CMD`.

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

### Operation-Setup Ack (`MSG_OK_READY`)

`init_programmer_framed` in `src/firestarter.cpp` sends this ack after it parses a command. The ack
is one byte blob. Its length tells the host which fields it contains:

```
[buffer_size u16 BE][hw_revision u8][ver_len u8][ver bytes]
```

`src/hardware_operations.cpp` and `src/dev_tools.cpp` send a short form that holds `buffer_size`
only.

- **`buffer_size`** — the data chunk size for this command, 2 bytes. The host reads it from every
  ack and sends chunks of exactly this size. `fs_ready_chunk_size()` in `include/ready_chunk.h`
  sets it:
  - `0x05`, `0x35`, `0x39` and `0x0D`: `DATA_BUFFER_SIZE` rounded down to whole pages. A chunk
    then never splits a page. The `0x05` page write refuses a block that is not whole pages.
  - All other protocols, and the short form: `DATA_BUFFER_SIZE`.

  `DATA_BUFFER_SIZE` is 1024 on `uno` and `uno328pb`, 1536 on `leonardo`, 4096 on `micropetal`
  and 512 by default. It must be a multiple of 512, the largest page (a `static_assert` in
  `src/firestarter.cpp`).
- **`hw_revision` and `ver`** — the hardware-revision byte, then the firmware-version string. The
  string length changes with the board name. **Read `ver` at the offset that `ver_len` gives, never
  at a fixed index.** The host cannot connect to a firmware build that does not send this field.
  `_probe_port` in `firestarter_app` raises `FirmwareOutdatedError`.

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
- `include/messages.h` — **a generated file. Do not edit it.** It holds message IDs only. The source
  of truth is `tools/catalog/messages.toml` in the meta repository. Codegen runs only there. To change
  a message, edit `messages.toml`, run the codegen in the meta repository, and sync the result here.

### Constants

`CTRL_VPP_VPE_DROP_ENABLE` in `rurp_pinout.h` is `0x01` in a build without `HARDWARE_REVISION`
and `0x100` in a build with it.

Control flag `FLAG_UNLOCK_555` (`0x800`) applies to protocol `0x06` only. The host sets it from
the chip database fact `programming.unlock_addresses`.

On protocol `0x06` bit `0x1000` is `FLAG_DQ5_FAIL` (on `0x07`/`0x08` it is `FLAG_MARGIN_MODE`). The
host sets it from the chip database fact `programming.dq5_fail`. The poll then stops when DQ5 is 1
and DQ7 is still wrong on the next read. `flash_util_wait_ready` reads DQ5 only on `0x06`.

On protocol `0x05` the same bit is `FLAG_BOOT_BLOCK_LOCKOUT`. The host sets it from the chip database
fact `programming.boot_block_lockout` (datasheet: two boot blocks, status at 00002h and 14 below the
top in software product-ID mode). Only such a part defines those ID-mode addresses, so without the
flag the `0x05` handler never reads them.

On protocol `0x0B` the same bit is `FLAG_CE_PULSE_HIGH`. The host sets it from the chip database
fact `programming.ce_pulse_high` (datasheet: an active-high program pulse on CE/PGM with /OE high, as
on the 2716). CE/PGM is then low between the pulses and while VPP switches.

On protocol `0x10` bit `0x800` is `FLAG_TOP_BOOT` and bit `0x1000` is `FLAG_BOTTOM_BOOT`. The host
calculates them from the device code of the chip ID (28F001BX: 94h top, 95h bottom); the database
has no field for them. With one of them, the erase erases each block of the 28F001BX map, the write
erases the blocks of its region, and a command in the boot block has the rail on /OE.

Control flag `0x08` in `firestarter.h` is **reserved. Never reuse it.** Shipped hosts still send it. `constants.py` in `firestarter_app` records the same reservation.

`firestarter_app/firestarter/constants.py` duplicates these values. Change both sides together.

Control flag `FLAG_MARGIN_MODE` (`0x1000`) applies to protocols `0x07` and `0x08` only. The host
sets it from the chip database fact `programming.margin_mode`. On a part without MARGIN MODE, the
SET and RESET steps are program pulses, so a write with the flag runs only after it read and matched
the chip ID: a chip-ID mismatch is an error also with `FLAG_FORCE`. Without a chip ID, or on a DAC
board (no chip-ID read during a write), `configure_eprom` refuses the write with
`MSG_ERR_NOT_SUPPORTED`.

Control flag field `FLAG_ALGORITHM_MASK` (`0x6000`, shift 13) applies to protocols `0x07` and
`0x08` only. It holds the datasheet programming algorithm code. The host sets it from the chip
database fact `programming.fast_algorithm`. The codes are generated into `include/eprom_rows.h`
(`EPROM_ALGORITHM_*`) from the meta `tools/protocol/eprom_rows.toml`.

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
R1 board (`micropetal`), the only board of the port. `platform/py32f071/README.md` gives the status and points to it.

Treat `DESIGN.md` as design documentation, not a test oracle. Changes to flash geometry, the
configuration region or hardware assumptions require review against the actual linker and
firmware, plus an appropriate executable test. Neither comment presence nor matching prose
is evidence of correct hardware behavior.

**When you change a fact in `DESIGN.md`, update the linker script or source in the same commit.**

## Tests

```bash
pio test -e native              # the Unity suites in test/native/avr/, with dev tools
pio test -e native_nodevtools   # the suites whose behaviour depends on DEV_TOOLS or RAM_TEST
pytest tests/ -v                # host tests that compile and run production code
pio run                         # build the AVR images
```

The Unity suites under `test/native/avr/` run on the host through PlatformIO `platform = native`.
They need no AVR board. These three commands test the firmware itself: dispatch, refusals,
messages, address remapping, limits and high-voltage safety. They do not test that a handler
drives a chip as its datasheet tells.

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

### Chip protocol tests

The tests of the chip protocols are in `henols/firestarter_protocol_tests` (the meta submodule
`firestarter_protocol_tests/`). `ptest` compiles the real handlers of `src/proms/` and the shield
register code of a firmware checkout for the computer. Only the board functions below them are
replaced. Each operation of each protocol then runs against datasheet models of the baseline chips,
on the three RURP shield profiles. A model reports each datasheet rule that the handler breaks
(a signal level, a setup or hold time, a pulse width, the pin that gets the high voltage), and the
test compares the memory of the chip and the result with the expected ones.

```bash
cd ../firestarter_protocol_tests
./ptest all                                   # every protocol and operation, on ../firestarter_fw
./ptest 0x07 write --chip W27C512 --shield rev2.2-2.3
./ptest all --fw /path/to/worktree            # a firmware checkout in another place
```

- Run `./ptest all` before and after a change in `src/proms/` or in the shield code, and compare
  the two `report/report.md` files. Each failure there names the rule, the datasheet page, the
  expected and the actual behaviour, and the last bus cycles.
- The exit code is 1 when a test is FAIL. LIMITED means that only rules that no firmware can meet
  on that shield are broken. UNSUPPORTED means that the test cannot run on that shield.
- No CI of this repository runs it. The `firmware.yml` workflow of the protocol tests repository
  (manual) runs it on a branch, tag or commit of this repository.
- A FAIL is a firmware bug or a wrong host row. Never change a model or a test there to make the
  firmware pass.
- The models check signals, not voltages, and the clock is virtual. The tests cannot find a wrong
  voltage or a maximum time that depends on the speed of the microcontroller. A chip on the bench
  is the proof for those.

### Add a native test suite

1. Put the `test_*.cpp` files in `test/native/avr/<dirname>/`.
2. Add `native/avr/<dirname>` to the `test_filter` list in `[native_base]`. `pio test` does not see
   a suite that is not in this list.
3. Add `-I test/native/avr/<dirname>` to `shared_build_flags` in `[native_base]`.
4. Add stubs to the suite's `host_stubs.cpp` only if the suite calls more `rurp_*` functions.

Both lists are in `[native_base]`, so one entry in each list adds the suite to `[env:native]`.
`[env:native_nodevtools]` has its own `test_filter` with only the suites whose behaviour depends on
`DEV_TOOLS` or `RAM_TEST`. Add a suite there too only if it does.
