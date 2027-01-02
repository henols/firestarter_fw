<p align="left"><img src="https://raw.githubusercontent.com/henols/firestarter/main/images/branding/firestarter_logo_horizontal.png" alt="Firestarter EPROM Programmer" width="400"></p>

# Programming protocols

This is the developer reference for the protocol handlers in `src/proms/`. The user description of
each protocol is on the [Chip Database](https://github.com/henols/firestarter/wiki/Chip-Database)
wiki page.

## Purpose

The host sends the chip's `algorithm` value in each command. That value is the minipro
`protocol_id` of the chip. The firmware stores it in `handle->protocol` and dispatches on it only.
`configure_memory()` in `src/proms/memory.cpp` selects the handler. The protocol constants are in
`include/proto_constants.h`. An unknown value goes to `configure_not_implemented()`, which returns
`MSG_ERR_PROTOCOL_NOT_IMPLEMENTED` and changes no hardware state.

The firmware has no verify command and no blank-check command. The host reads
the chip back and compares the data. Some write paths also read back each byte or page. The
sections below say where.

## Overview

| Protocol | Name | Handler (`src/proms/`) | VPP and VCC |
|---|---|---|---|
| `0x05` | `PROTO_FLASH_5V_PAGE` | `configure_flash_5v_page()`, `flash_5v_page.cpp` | 5 V only. No control-register voltage bit. |
| `0x06` | `PROTO_FLASH_NOR_UNLOCK` | `configure_flash_nor_unlock()`, `flash_nor_unlock.cpp` | 5 V only. No control-register voltage bit. |
| `0x07` | `PROTO_EPROM_28PIN` | `configure_eprom()`, `eprom.cpp` | VPP through the drop resistor. |
| `0x08` | `PROTO_EPROM_32PIN` | `configure_eprom()`, `eprom.cpp` | VPP through the drop resistor. |
| `0x0B` | `PROTO_EPROM_24PIN` | `configure_eprom()`, `eprom.cpp` | Direct VPE rail. |
| `0x0D` | `PROTO_EEPROM_PARALLEL` | `configure_eeprom28c()`, `eeprom_28c.cpp` | 5 V write. The chip-ID read puts VPP on A9. The chip erase puts VPP on /OE. |
| `0x0E` | `PROTO_SRAM_32PIN` | `configure_sram()`, `sram.cpp` | 5 V only. |
| `0x10` | `PROTO_FLASH_INTEL` | `configure_flash_intel()`, `flash_intel.cpp` | VPP regulator on socket pin 1. |
| `0x27` | `PROTO_SRAM_24PIN` | `configure_sram()`, `sram.cpp` | 5 V only. |
| `0x28` | `PROTO_SRAM_28PIN` | `configure_sram()`, `sram.cpp` | 5 V only. |
| `0x29` | `PROTO_SRAM_32PIN_NVRAM` | `configure_sram()`, `sram.cpp` | 5 V only. |

The control-register bits named below are in `include/rurp_pinout.h`. [PINOUTS.md](PINOUTS.md)
shows the bit layout.

## How to read this page

This page tells what each handler does and in which order. It does not give the waits, timeouts,
pulse counts or voltage limits: they are constants in the handler file, and they can change. The
message IDs are in the generated `include/messages.h`.

## `0x05`: 5 V page-write flash

- **Write.** The host sends the page size. The page size must be a power of two, and the start
  address and the length must align to the page, or the firmware refuses the write. At the start
  of each page, the firmware sends the unlock `5555<-AA, 2AAA<-55, 5555<-A0` and loads the page.
  It then reads the last byte of the page until it matches, with a timeout.
- **Erase.** None. The chip erases each page when it writes it. A standalone erase gets
  `MSG_ERR_NOT_SUPPORTED`.
- **Chip ID and lock status.** ID mode is `AA, 55, 90`; the ID is at `0x0000` and `0x0001`; `AA, 55,
  F0` leaves it. Lock status is the boot-block byte at `0x0002` in ID mode (Winbond W29C020C
  datasheet).
- **ID-mode timing.** After the entry and after the exit, the firmware pauses for
  `FLASH_ID_PAUSE_MS`. The firmware sends only the three-byte entry `AA, 55, 90`.
- **Boot-block decode.** The firmware decodes `0xFF` as unlocked (`0x00`) and `0xFE` as locked
  (`0x01`).

## `0x06`: AMD and SST unlock-sequence flash

- **Write.** For each byte: the unlock `5555<-AA, 2AAA<-55, 5555<-A0`, the byte, then a DQ7 poll
  with a timeout.
- **Erase.** At address 0, the six-byte chip erase that ends with `5555<-10`. At another address,
  the sector erase that ends with `<address><-30`. A write erases first when the host sets
  `FLAG_CAN_ERASE` and not `FLAG_SKIP_ERASE`.
- **Chip ID and lock status.** The same ID mode as `0x05`. Lock status is the sector-protection
  byte at `0x0002` in ID mode (AMD Am29F040B datasheet). It shows the lowest sector only.
  The firmware compares the full byte: `0x00` is unprotected, `0x01` is protected, and each other
  value gives the decode `0xFF` with a warning.
- **Command-cycle addresses.** Each `5555` and `2AAA` cycle above goes to `555` and `2AA` when the
  host sets `FLAG_UNLOCK_555` (`0x800`). The host sets it for a part whose datasheet gives the
  cycles at 555h/2AAh and that compares address bits above A10 in them (SST29SF, AMIC A29002,
  A290021, A29010, A29512). A part that compares only A10-A0 accepts both. The program byte and the
  `<address><-30` cycle of a sector erase do not change. `0x05` ignores the flag.

## `0x07`, `0x08` and `0x0B`: UV-EPROM and electrically erasable EPROM

The three protocols share `configure_eprom()`. The values that differ between them are in
`src/proms/eprom_params.cpp`: the pin count, the verify mode and the VPP path (`0x07` and `0x08`
use the drop resistor, `0x0B` the direct VPE rail). The pulse budget (`max_pulses`,
`energy_cap_us` and the default pulse width) comes from the generated `include/eprom_rows.h`.
Its source is `tools/protocol/eprom_rows.toml` in the meta repository. Refer to
[DEVELOPMENT.md](DEVELOPMENT.md#generated-files).

**VPP route.** `eprom_hv_route_mask()` selects the route in this order:

1. `FLAG_VPE_AS_VPP` (host option `--vpe-as-vpp`) selects the direct VPE rail.
2. `VPP_PATH_DIRECT_VPE` selects the direct VPE rail.
3. A requested VPP above what the drop resistor can give selects the direct VPE rail.
4. All other cases use the regulator with the drop resistor.

`CTRL_VPE_ENABLE` switches the rail onto the OE/VPP line of the chip. `CTRL_VPP_P1_ENABLE` takes
its place when VPP goes to socket pin 1. A jumper on the shield connects that switch to the socket
pin. The [Shield Revisions](https://github.com/henols/firestarter/wiki/Shield-Revisions) wiki page
gives the jumper settings.

**VPP check.** Before a write, an erase or a chip ID, the firmware switches the route on, lets it
settle, and measures the rail on A2 without connecting it to the socket.
`mem_util_check_vpp_window()` in `src/proms/memory.cpp` compares it with the requested VPP: too
high is an error (a warning with `--force`), too low is a warning. The limits are the
`RURP_VPP_*` defines in `include/rurp_pinout.h`. Rev 0 cannot measure the rail, so the firmware
skips the check and warns. A read never switches a high-voltage route on.

**Write.** One block at a time:

1. Switch the route on, if it is off. A good block leaves it on for the next block.
2. Read each byte of the block that is not `0xFF`, and mark each byte that does not match.
3. Switch `CTRL_VPE_ENABLE` on, if it is off. Pulse CE low on each marked byte for the pulse
   width, with /PGM held low.
4. Wait `EPROM_PULSE_TO_VERIFY_US` (50 µs), then read the marked bytes again. Repeat steps 3 and
   4 until all bytes match.

**Program pulse pin.** The program pulse is on /CE. On a row with a /PGM line, /PGM stays low
through the address latch for the full write. /PGM is a latch bit, and the latches share the data
bus with the part: each /PGM latch edge puts the latch byte on the data pins of the part. A
datasheet that gives the program pulse on /PGM with /CE already low (tCES, tELPL) is therefore not
met on this shield.

**Waits around the pulse.** After /CE rises, the address and the data hold `EPROM_DATA_HOLD_US`
(3 µs, tDH 2 µs) before the next latch write. VPP rises `EPROM_VPP_CE_SETUP_US` (3 µs, tVS 2 µs)
after /CE rose. After VPP falls, the next read sets /CE low `EPROM_VPP_RECOVERY_US` (3 µs, tVR
2 µs) later. After the last pulse of a pass, the first read sets /OE low
`EPROM_PULSE_TO_VERIFY_US` (50 µs) or more after /CE rose (M5L2764K tOES 20 µs, MBM27128 TPHDZ +
TDZGL 50 µs).

**VPP during the verify.** A 28-pin or 32-pin row with its own VPP pin (`using_p1_as_vpp`) reads
each verify of step 4 with VPP at the program level, as the Program Verify row of its datasheet
needs. The route goes up at the first pulse of a group and comes down when the group is at target.
Every other row switches `CTRL_VPE_ENABLE` off after each step 3, so it reads with OE/VPP low. The
final verify reads with the route down. One exception applies: on Rev 2.x the VPP bus line of a
32-pin part is the pin-1 VPP switch, so a read with the regulator on cannot hold pin 1 at VCC level.
There the route goes up before the first read of the block and stays up for every read of step 4.
Before the final verify the firmware switches off all high voltage and waits `RURP_VPE_DISCHARGE_MS`
(200 ms), so the final verify reads with pin 1 at the idle VPE level (VCC level). The next block
then pays the route settle time again. The route switches only with /OE and /CE high.

After `max_pulses` the write fails with `MSG_ERR_MAX_PULSES`. On `0x0B`, a pulse total that
reaches `energy_cap_us` fails with `MSG_ERR_ENERGY_CAP`. The datasheet source of each budget value
is in `tests/golden/eprom_params_citations.json`.

**Programming algorithm (`FLAG_ALGORITHM_MASK`, `0x6000`).** On `0x07` and `0x08` the host sends
the datasheet algorithm of the part as a code in flag bits 13–14. The host takes it from the chip
database fact `programming.fast_algorithm`. Code 0 is the row default: `max_pulses` pulses and no
overprogram pulse. The other codes select a row of `EPROM_ALGORITHM_TABLE` in `eprom_rows.h`
(meta `tools/protocol/eprom_rows.toml`):

| Code | Name | Pulses | Overprogram pulse | At the limit |
|---|---|---|---|---|
| 1 | `x25_3x` | 25 | 3X | `MSG_ERR_MAX_PULSES` |
| 2 | `x15_4x` | 15 | 4X | One pulse of 4 × 15 × the width, then a verify |
| 3 | `x20_1x` | 20 | 1X | `MSG_ERR_MAX_PULSES` |

A byte that verifies after X pulses gets one overprogram pulse of factor × X × the pulse width,
in the same scan, with no verify after it. The final verify reads it. With `x15_4x` a byte that is
still bad after 15 pulses gets the long pulse and one verify; a mismatch then gives
`MSG_ERR_MAX_PULSES`. A code above `EPROM_ALGORITHM_COUNT` is refused before any high voltage with
`MSG_ERR_BAD_COMMAND` (`CF_REFUSE_FLAGS`). Other protocols ignore the field.

**Verify.** With `VERIFY_PER_PULSE_PLUS_FINAL`, the firmware reads the full block once more after
the loop. `0x0B` does no final pass. The host sets `FLAG_SKIP_FINAL_VERIFY` for `write --verify`,
because it reads the region back itself.

**Erase.** Only when the host sets `FLAG_CAN_ERASE`. For an electrically erasable part, the
firmware puts VPE on A9 and on OE/VPP. All address pins are low, and on a row with a /PGM line
address 0 also holds /PGM low. The data bus is driven to FFh after the last latch write,
`EPROM_ERASE_DATA_SETUP_US` (3 µs) before the pulse, and the pulse is on CE, so no latch changes
the data pins during it. A datasheet that gives the erase pulse on /PGM with /CE already low
(tCES) is not met on this shield, for the reason of the program pulse. After
each 100 ms pulse an erase verify reads every byte from address 0: with VPP at VPE and A9 at logic
level on a row with its own VPP pin, with all routes off on any other row. A failed byte gives one
more pulse, up to `EPROM_MAX_ERASE_PULSES` (20). Then the erase fails with `MSG_ERR_MAX_PULSES`. A
write erases first, unless the host sets `FLAG_SKIP_ERASE`, and stops when the erase fails. During
the erase verify the firmware sends the text line `DEBUG: Erasing` every
`ERASE_KEEP_ALIVE_MS` (1000 ms), so the host response timeout (10 s) does not expire.

**Chip ID.** The regulator without the drop resistor, VPP on A9, then a read of `0x0000` and
`0x0001`.

## `0x0D`: 5 V parallel EEPROM

- **Write init.** If the database gives a chip ID, the firmware checks it first, with VPP on A9.
  Then it sends the SDP disable `AA, 55, 80, AA, 55, 20` to `5555`/`2AAA` (the host option
  `--skip-sdp-unlock` omits it), waits the write cycle time, and polls the DQ6 toggle bit. The chip
  does not report its SDP state, so a sent sequence does not prove the state before or after it.
- **Write.** A page at a time, from the `page-size` field (a default when the value is not valid).
  After the last byte of a page, a DQ7 poll with a timeout, then a read-back of the page. No blank
  check: the chip erases each page when it writes it.
- **Erase.** The datasheet Chip Erase (Chip Clear). The firmware switches the regulator on and
  measures the rail. It refuses a rail above 12.5 V, also with `FLAG_FORCE`, and warns below
  11.5 V (VH, 12.0 V +/- 0.5 V). Rev 0 cannot measure the rail, so it refuses. With /CE and /OE
  high and the data bus at FFh, it switches the rail onto /OE (socket pin 24), waits 5 µs, sets /CE
  low and /WE low for 20 ms, sets /WE high, waits 5 µs, sets /CE high, waits 10 ms, and switches
  the rail off. Then it reads every byte. A byte that is not FFh gives `MSG_ERR_VERIFY`. Always the
  full chip. The firmware erases only with `FLAG_CAN_ERASE`.
- **SDP commands.** `CMD_SDP_UNLOCK` sends the SDP disable. `CMD_SDP_LOCK` sends
  `5555<-AA, 2AAA<-55, 5555<-A0`.

> [!WARNING]
> The chip erase puts VH on /OE. The host sets `FLAG_CAN_ERASE` on `0x0D` only for a part whose
> datasheet gives this mode and rates /OE for VH. A part without that rating can be damaged.

## `0x10`: Intel 28F command-register flash

- **VPP.** `CTRL_VPP_REGULATOR_ENABLE | CTRL_VPP_P1_ENABLE`, then the same rail check as the
  EPROM protocols. If the check fails, VPP goes off before the handler returns.
- **Write.** For each byte: `0x40`, the data byte, then a status-register poll for bit 7, with a
  timeout. Status bit 4 is a program error, status bit 3 a VPP error.
- **Erase.** `0x20`, then `0xD0` to address 0, then a status-register poll with a timeout. A write
  erases first when the host sets `FLAG_CAN_ERASE` and not `FLAG_SKIP_ERASE`.
- **End.** The operation ends with `0xFF` (read-array mode) and VPP off.
- **Chip ID.** No command is written: a part without a status register decodes a command only
  with VPP at VPPH. The firmware switches the regulator on alone, checks the rail, then puts it
  on A9 (`CTRL_VPP_A9_ENABLE`, VID) with pin 1 at a logic level, reads `0x0000` and `0x0001`, and
  switches the regulator and A9 off. A row with no `vpp_mv` is measured against
  `FLASH_INTEL_A9_ID_MV` (12 V). A write refuses a row with no `vpp_mv` first, then checks the
  chip ID before the rail goes to pin 1.

## `0x0E`, `0x27`, `0x28` and `0x29`: SRAM, NVRAM and FRAM

`configure_sram()` uses the common memory functions in `memory.cpp`. It never switches on the VPP
regulator. A write holds WE low and pulses CE; a read holds WE high and sets OE and CE low. There
is no erase.

**Second chip select.** Some parts have a second chip select that must be high for each access:
CS2 or E2. The firmware does not know about this pin. The host sets its bus line in the
`static_high_mask` of the frame, from the `static-high-pins` of the pin map, and the firmware sets
that line high on each address write. A line that is not in the mask stays low.

**Timekeeper parts.** The firmware operates an M48T timekeeper NVRAM as an SRAM. A write or a RAM
test of the full address range also writes the clock registers in the highest bytes.

## Pulse width and program VCC

`write --pulse-us` sets the pulse width. The command frame carries it with no clamp.
`configure_eprom()` refuses a pulse that is too wide with `MSG_ERR_PULSE_TOO_WIDE`, before any
high voltage is on.

The vendor EPROM algorithms verify at a raised VCC to check the cell margin. The shield cannot
raise VCC, so the firmware verifies at the normal VCC.

The shield supplies 5 V VCC to the chip. A 24-pin chip has its VCC pin on socket pin 28, which is
bus line 13. On a Rev 2.x shield, that socket pin is at +5 V only while bus line 13 is high, so
the host puts line 13 in the `static_high_mask` of each 24-pin pin map. On a Rev 0 or Rev 1
shield, jumper JP1 supplies the pin. The frame has no VCC value, so the firmware does not know the
VCC of the chip. The host refuses a chip whose VCC is below 4.5 V, unless the operator gives
`--force`. With `--force` the host also sets `FLAG_FORCE` in the frame. `FLAG_FORCE` does not
change the VCC.

In the firmware, `FLAG_FORCE` changes these errors into warnings:

- A chip ID that does not match, in the chip-ID check before an operation. The standalone chip-ID
  check (`CMD_CHECK_CHIP_ID`) of `0x07`, `0x08`, `0x0B` and `0x0D` stays an error. On `0x05`,
  `0x06` and `0x10` the standalone check also gives a warning.
- A VPP rail above its window. The MARGIN MODE refusal of a rail above 12.50 V stays an error.
- On `0x0D`, a chip size too small for the A9 chip-ID read (`MSG_ERR_MEM_SIZE_TOO_SMALL` becomes
  `MSG_WARN_MEM_SIZE_TOO_SMALL`).

On a DAC board, `0x07`, `0x08` and `0x0B` refuse a write that asks for a chip-ID check. With
`FLAG_FORCE` they do the write and skip the chip-ID check. `FLAG_FORCE` does not override the
DAC-board refusal of the erase before a write, or of a standalone erase or chip-ID check that has
no operation voltage (`FLAG_OP_VOLTAGE`). It never overrides a failure of the VPP regulator.

A part that programs in MARGIN MODE (M27C512, M27C801) gets `FLAG_MARGIN_MODE` (`0x1000`) from
the host. The `0x07`/`0x08` write then sets MARGIN MODE before the first program pulse of each
block and resets it after the last pulse. VID on A9 and VPP come from the same rail, so the host
asks for 12.50 V, the one value in both ranges. Before any high voltage goes to A9, the firmware
refuses a rail above 12.50 V, also with `--force`, and warns on a rail below 12.50 V.

## Protocol IDs that the firmware does not implement

- **`0x11`, `0x2A`, `0x2B` and `0x2C`** are FWH and GAL/PLD protocols. The RURP bus cannot drive
  them. They go to `configure_not_implemented()`.
- **`0x35` and `0x39`** go to the `0x05` handler. No database chip uses them.
- **All other values**, `0` included, go to `configure_not_implemented()`.
