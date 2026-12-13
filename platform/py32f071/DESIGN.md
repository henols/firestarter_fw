<p align="left"><img src="https://raw.githubusercontent.com/henols/firestarter/main/images/branding/firestarter_logo_horizontal.png" alt="Firestarter EPROM Programmer" width="400"></p>

# PY32F071 design record

This record holds the design facts for the PY32F071 port: the flash geometry, the flash map, the
configuration storage, the flash path, the USB identity and the MicroPetal Uno R1 board, which
is the only board of this port (board name `micropetal`). The [README](README.md) gives the
status, the build and the install steps.

Nobody has checked the socket operations of this port on real hardware. Each fact comes from a
Puya document, from the pinned SDK, from the MicroPetal hardware source, or from the source in
this repository, unless the text says that somebody saw it on a board.

## Flash geometry

The source is the Puya PY32F07X Reference Manual V0.2: §4.1 and §4.2.1 (p. 34), and Table 4-1
(p. 34).

| Property | Value | Reference |
|---|---|---|
| Page size | 256 bytes | RM V0.2 §4.1, §4.2.1 |
| Sector size | 8192 bytes | RM V0.2 §4.1, §4.2.1, §4.2.3.5 |
| Main flash | `0x08000000` to `0x0801FFFF`, 128 KiB, 16 sectors, 512 pages | RM V0.2 Table 4-1 |
| Sector 15 | Pages 480 to 511, `0x0801E000` to `0x0801FFFF` | RM V0.2 Table 4-1 |
| Program unit | One full page, as 64 words of 32 bits | RM V0.2 §4.2.3.2 |
| Erase units | Page (`PER`), sector (`SER`) and mass (`MER`) | RM V0.2 §4.2.3.3 to §4.2.3.5 |

The pinned SDK agrees. `platform/py32f071/CMakeLists.txt` pins `OpenPuya/PY32F071_Firmware` at
commit `0ed2f4b4d3391eccfd4491006a30295fd78e32c2`. Its header `py32f071xB.h` defines
`FLASH_PAGE_SIZE` as `0x100` and `FLASH_SECTOR_SIZE` as `0x2000`.

Do not use the "128-byte page, 4 KiB sector" figures. They are correct for the PY32F030 and
PY32F003, not for this part. The comment "Program 128bytes" in `py32f071_hal_flash.h` comes from
the smaller part. The code under it writes 64 words, which is 256 bytes.

## Flash map

`linker/PY32F071xB_FLASH.ld` reserves this map:

| Region or symbol | Origin | Length | Note |
|---|---|---|---|
| `BOOTLOADER (rx)` | `0x08000000` | `0` | Named seam only |
| `FLASH (rx)` | `0x08000000` | `120K` | The application, `0x08000000` to `0x0801DFFF`, sectors 0 to 14 |
| `CONFIG (r)` | `0x0801E000` | `8K` | Sector 15, pages 480 to 511 |
| `RAM (xrw)` | `0x20000000` | `16K` | |
| `__config_page_size` | | `256` | |
| `__config_slot_a_start` | `0x0801E000` | 256 B | Page 480 |
| `__config_slot_b_start` | `0x0801E100` | 256 B | Page 481, a different page-erase unit from slot A |
| `__config_region_end` | `0x08020000` | | |

`CONFIG` is one full sector at the top of the flash. A sector erase of the application region
therefore cannot touch it. The two slots are on different pages, so an erase of one slot cannot
change the other. 7680 B of the 8192 B sector are free. More slots can use that space, and no
address has to move.

The `BOOTLOADER` region has length 0. A non-zero length moves the application's `ORIGIN`. That is
a flash-map migration, not a resize. Each board that has firmware then needs a full re-flash over
the factory ROM loader or SWD. The vector table itself can move with no cost. The CMSIS device header declares
`__VTOR_PRESENT`, and the compiled `SystemInit` writes `SCB->VTOR` at each boot.

## Configuration storage

AVR boards keep the configuration in EEPROM. The PY32F071 keeps it in two flash slots. Each slot
holds one record, defined in `src/config_storage_dualslot.h`:

```cpp
typedef struct
{
    uint32_t magic;
    uint16_t version;
    uint16_t length;
    rurp_configuration_t configuration;
    uint32_t sequence;
    uint32_t crc32;
} StoredConfiguration;
```

- **Load.** The firmware reads both slots and keeps the valid record with the higher `sequence`.
  A failed or interrupted save leaves the previous record usable.
- **`version`.** The firmware writes the value 1. No code reads it yet. It is not
  `CONFIG_VERSION`, the `"VER06"` string inside `rurp_configuration_t`.
- **`CONFIG_MAGIC`.** The value is `0x52555250`, the ASCII characters `RURP`. The value is a
  firmware-local choice. It is not `0xFFFFFFFF`, the value of erased flash, and it is not
  `0x00000000`.

**Save.** `py32f071_hal_flash.h` accepts one program type only, `FLASH_TYPEPROGRAM_PAGE`, in
`IS_FLASH_TYPEPROGRAM`. `FLASH_Program_Page` always writes 64 words. A write that is not 32 bits
wide causes a hard fault (RM V0.2 §4.2.3.2). The firmware therefore cannot write a header or CRC
word last as a separate step. It saves in this sequence:

1. Erase the inactive slot.
2. Build the full 256-byte record, with the header and the CRC, in a 4-byte-aligned buffer.
3. Program the page in one operation. The end of that operation is the commit.

The active slot does not change during a save. An interrupted page fails its CRC check at the next
load.

**Validation order.** The firmware treats each byte from a slot as untrusted input. It checks
`magic`, then `length`, then `crc32`. Each check must pass before the next one runs. A `length`
larger than the caller's buffer fails before any copy. The CRC cannot replace this check, because
anybody who can write the flash can also write a matching CRC. The Cortex-M0+ has 16 KiB of SRAM
and the firmware configures no MPU, so no hardware stops an overflow.

**CRC32 is not a security primitive.** It finds accidental corruption only. It gives no
protection against a deliberate change.

**Erase before program.** RM V0.2 §4.2.3.2, step 2, says to read out the 64 words of a page that
holds data before you program it. `FLASH_Program_Page` does not do this. It is correct only on an
erased page, so the firmware always erases the slot first.

**Write protection.** If the write-protection option byte covers the configuration pages, the
hardware skips the page erase and sets `WRPERR` (RM V0.2 §4.5.3 and §4.2.3.3). Each HAL result
other than `HAL_OK` makes the save return `false`.

**Reset and interrupts.** RM V0.2 §4.2.3 (p. 35) says: "If a reset occurs during Flash program and
erase operations, the contents of the Flash memory are not protected." A read of the flash stalls
the bus until the operation ends. The HAL also masks interrupts during the 64-word program. No
interrupt runs during an erase or a program, USB CDC included. The program and erase operations
need HSI on. `src/main.cpp` starts HSI and uses it as the PLL source. If a later clock change stops
HSI, the configuration save stops working. The first boot of an empty board saves a record, which
stalls the CPU for one erase and one program. Nobody measured that time.

**Host side.** The ROM loader offers only a mass erase. The USB-HID ISP client in
`firestarter_app` (`py32_hid_isp.py`) therefore reads the configuration region
(`0x0801E000`, `ORIGIN(CONFIG)`) before the erase, writes it back after the erase and verifies it.
It never writes the option bytes, and it saves the whole flash to `~/.firestarter/backups/` before
the erase.

## Flash path

**Current decision:** use the chip's factory ROM loader. Custom USB CDC self-flashing is
deferred. `BOOTLOADER` remains zero-length and the application origin stays `0x08000000`; no
bootloader or flash-map migration is introduced. With BOOT0 high at reset, the ROM loader
enumerates as a USB HID device (`ffff:0448`) and speaks the Puya serial bootloader protocol
inside 64-byte HID reports. The CLI implements that protocol (`py32_hid_isp.py`, framing from
puyaisp), so a user needs no external tool. The MicroPetal Uno was flashed this way on the bench
with puyaisp. The procedure is in [the wiki Install page](https://github.com/henols/firestarter/wiki/Install#micropetal-uno-beta).

The following is a deferred long-term design, not a current implementation requirement.
This design considered three ways to write the flash, in order of priority.

1. **Self-flash bootloader over USB CDC and COBS: a deferred option.** The host sends the
   image over the serial port that it already uses, with the same COBS framing. A small bootloader
   in the reserved region writes the image to the application region. The host needs only
   `pyserial`, which the CLI already has. This bootloader does not exist yet. When it exists, it
   must never be in its own update path, it must check the application CRC before the jump, and
   an interrupted transfer must leave the board in the bootloader.
2. **Factory ROM loader over USB HID: the current path.** The ROM loader in system memory uses the
   same two USB pins as the application. BOOT0 selects it. The CLI client needs `hidapi`, which
   installs with the CLI.
3. **SWD on PA13, PA14 and nRST: the last resort.** It needs a probe and access to the board. It
   is the only path that can recover from a bad option-byte state.

## Bootloader budget

The Puya factory bootloader uses 12,032 bytes of system memory for its USART, I2C and USB
interfaces (Puya UM1503/UM1504, §1.1, Table 1-1). In a local build of this tree, the objects that a USB CDC
bootloader needs add up to about 14.6 KiB. These are the clock, flash, CherryUSB, COBS and CRC,
CDC, GPIO, NVIC, `SystemInit`, timing and startup objects. The bootloader logic itself is not in
that number. The estimate for a full bootloader is 17 to 20 KiB.

| Reservation | Result |
|---|---|
| 1 sector (8 KiB) | Too small. The USB, flash and clock objects alone are larger. |
| 2 sectors (16 KiB) | Possible only with direct register access and no HAL. Do not plan with it. |
| 3 sectors (24 KiB) | The recommended size. Reserving it moves the application `ORIGIN`, a flash-map migration. Each flashed board then needs a full re-flash over the ROM loader or SWD. |

The `BOOTLOADER` region keeps `LENGTH = 0` until a bootloader exists. The 24 KiB figure is a plan.
It carries the migration cost above.

## USB identity

`platformio.ini` sets the USB identity in `[micropetal_base]`: `custom_usb_vid` (`0x1209`),
`custom_usb_pid` (`0xFE57`), `custom_usb_manufacturer` (`Firestarter`) and `custom_usb_product`
(`Firestarter PY32F071`). The PlatformIO builder gives them to CMake as `RURP_USB_VID`,
`RURP_USB_PID`, `RURP_USB_MANUFACTURER` and `RURP_USB_PRODUCT`. CMake has no defaults for them:
it refuses to configure when one is missing. CMake also refuses a VID or PID that is not a 16-bit hex number, and a string that is not 1 to
126 printable ASCII characters. It writes the string descriptors to the generated header
`usb_strings.h` in the build directory. The host finds the board by the manufacturer string
(`FIRMWARE_USB_MANUFACTURER` in `firestarter_app`), so change both together.

The firmware writes three fields at start-up, before it registers the descriptors
(`usb_descriptors_fill()` in `usb_cdc.c`):

- **Serial number** (string 3): the 96-bit chip unique ID (`HAL_GetUIDw0/1/2()`), as 24 upper-case
  hex digits, word 0 first. Each board therefore has its own serial number, and an operating
  system can tell two boards apart.
- **Firmware version** (string 4): the `FW_VERSION` text (`<version>:<board>`), the same text that
  `CMD_FW_VERSION` and `MSG_OK_READY` send. The CDC control interface names this string as its
  `iInterface`. The host can read it without opening the port (on Linux: the `interface` file
  of the USB interface in sysfs, and `iInterface` in `lsusb -v`). The build stops if the text is
  longer than the room in the descriptor.
- **`bcdDevice`**: the version as BCD `0xJJMN` (major as two digits, minor and patch as one
  digit each). If the version does not start with `major.minor.patch`, or a part does not fit,
  the value is `0x0000`. String 4 is then the only source of the version.

`0x1209` is the pid.codes vendor ID for open-source hardware. `1209:FE57` is the PID that the
project requested from pid.codes (pull request `pidcodes/pidcodes.github.com#1456`). pid.codes has
not allocated it yet. Until it does, the PID is not known to be unique, and `usb_cdc.c` warns
about this. If pid.codes gives a different PID, change `custom_usb_pid`.

Before `FE57`, the firmware used `1209:0001`, the pid.codes PID for private testing. Before that,
the pair was `0x36B7`/`0xFFFF`. `0x36B7` belongs to Puya Semiconductor. The pair came
from the SDK USB CDC example, `usbd_cdc_if.c`, and its Windows driver file, `pycdc.inf`, at SDK
commit `0ed2f4b4d3391eccfd4491006a30295fd78e32c2`. The board then showed the vendor ID of another
company.

**Ship gate: no PY32F071 board ships, and no release advertises a USB identity, until pid.codes accepts the request for `1209:FE57`.**

pid.codes asks for public PCB design files, or a justification for a firmware-only project. The
request is firmware-only, so pid.codes can ask for more information.

This identity is the one of the Firestarter application. The factory ROM loader has its own USB
identity, `ffff:0448`, and the CLI's HID ISP client finds the loader by that pair
(`py32_hid_isp.py`).

## Socket empty before a firmware install

**Before any PY32F071 firmware install — ROM loader, SWD or otherwise — the PROM socket must be empty.**

This rule is stricter than on the AVR boards, for these reasons:

1. **Nobody measured the pin map.** The MicroPetal map comes from the board source, not from
   measurements of an assembled board.
2. **A pin can have the wrong direction.** If the firmware drives a pin as an output and the real
   board connects that pin to a PROM output, the two outputs fight. That can damage the chip on
   the first power-up. The AVR pin map has measurements from three board revisions. This map has
   none.
3. **Nobody measured the startup levels.** The safe idle at reset drives the controls before the
   clock, the ADC and USB start. The pin states during reset and in the ROM loader still need
   physical measurements.
4. **A ROM-loader install is the worst case.** The board starts with `BOOT0` high. The application
   GPIO setup does not run. The factory ROM loader sets the pins, and no Firestarter code controls
   them.

## Open questions

1. **The factory value of `nBOOT1`.** The datasheet (§2.3) and UM1504 do not give it. The option
   byte chapter of the reference manual can answer it.
2. **The D+ pull-up.** The MicroPetal Uno has a fixed pull-up on PA12. For a new board, the USB
   chapter of the reference manual can answer whether the PHY has an internal one. Do not guess.
3. **Bootloader entry.** A protocol command or the strap only. With the strap only, the BOOT0
   strap must stay reachable on every board. The ROM touch (`RURP_MICROPETAL_ROM_TOUCH`, on in
   the `micropetal` env) is the software entry. Keep the strap as the recovery path.
4. **A pid.codes request before a schematic.** The registry instructions and its FAQ do not agree.
   The project owner can ask the registry.
5. **The release asset for self-flash.** The host looks for `firestarter_<board>.hex`. A
   self-flash protocol can need a raw binary file.


## MicroPetal Uno R1 target

This target reuses the native PY32F071 backend, not an Arduino core. It targets the
**non-E PY32F071C1BU6**, with 128 KiB flash and 16 KiB SRAM. It does not target F072.
It uses the existing 48 MHz USB clock, USB CDC on PA11/PA12, flash configuration
storage and ADC backend. Firmware identity and output names are `micropetal`.

Hardware source: [MicroPetal](https://github.com/AndersBNielsen/MicroPetal),
`MicroPetal_Uno.kicad_sch` and matching PCB at commit
`0c21572f2c54b36d6858e2456d5876b644cc742c`. This is a source-level mapping, not a
record of a tested assembly. No firmware was flashed during development.

## RURP shield mapping

| Shield signal | Uno header | MicroPetal MCU |
|---|---|---|
| Data D0–D7 | D0–D7 | PB0–PB7 |
| Low address latch | D8 | PB8 |
| High address latch | D9 | PB9 |
| /OE | D10 | PB12 |
| Control latch | D11 | PB15 |
| User button | D12 | PB14, active low |
| /CE | D13 | PB13 |
| VPP divider | A2 | PA2 / ADC channel 2 |
| Shield revision detect | A3 | PA3 / ADC channel 3 |

The onboard LED is active low on PB13. BTN is on PB14. Leave JP4 and JP5 open:
they otherwise join A4/A5 to D12/D13. USB is native, not a UART bridge; do not
use the board's non-Uno-compatible UART pin pair for host communication.

## Socket operations: enabled without a hardware check

The MicroPetal build is not provisional: `platformio.ini` sets `-D RURP_PINMAP_PROVISIONAL=0`
in `[micropetal_base]`, so the firmware
accepts read, write, erase, chip ID, the SDP commands and lock status, and drives the socket.
The operator decided on 2026-12-12 to release these commands before a bench check. Nobody has
run them on an assembled board. The facts below are the hardware analysis that this decision
rests on. The [bring-up checklist](BRING-UP.md)
is the bench check that is still to do.

The owner confirms that **U4 SN65HVD230 is DNP on the F071 assembly**. Its
schematic connections to PB8/PB9 do not create a conflict when the part is not
mounted: D8/D9 are available for the RURP address latches. CAN is an F072 option,
not a populated peripheral on this F071 target.

The non-E PY32F071 datasheet specifies **1.7–5.5 V for VCC and VCCA**, with VCCA
required to match VCC (supply architecture and Table 5-4). The F071/DNP assembly
does not need conversion to 3.3 V for an absent CAN transceiver. Default JP3 1–2
(5 V VCC) and JP7 1–2 (VCCA follows VCC) are not, by themselves, a 5 V shield
compatibility blocker. The earlier populated-CAN and mandatory-3.3-V claims were
incorrect for this assembly. A board with U4 fitted is a different configuration
and must respect that part's supply and signal requirements.

The MicroPetal target now enables the existing shared revision-specific
control-register mapping and revision reporting/override. It samples A3 at 12 bits,
averages eight readings and scales to the existing 10-bit detection bands; ADC
errors report UNKNOWN rather than selecting a route. A2 supplies the legacy
Rev 0/1 discriminator.

This is software preparation, not validated hardware detection. With no shield,
floating ADC inputs can report a meaningless revision. Stock Rev 2.0–2.3 shields
all detect as the Rev 2.0 class; confirm the physical revision and use the existing
configuration override when needed. UNKNOWN and invalid revisions map to zero.
On Rev 2.x, logical A18 aliases the physical pin-1 VPP switch, A16 moves to bit 5,
and the drop bit maps to bit 0; Rev 0/1 keep their original mapping. These routes
are covered by host regressions, but physical backend/timing validation is pending.

### Bring-up safety and buffers

One `RURP_PINMAP_PROVISIONAL` flag from the env's build_flags controls the memory-command refusal
and the backend output gate. MicroPetal sets it to 0. The mechanism stays for a new board
whose pin map is not final. When the flag is 1, the backend suppresses **all socket GPIO
output writes**, including startup, voltage-monitor setup and command cleanup: D0–D7 stay
inputs, control pins stay at their reset input state, voltage monitoring is passive only and
cannot enable the regulator, and the firmware refuses every memory command. On MicroPetal,
PA2/PA3 are analog inputs and PB14 is the button input in both modes.

The physical routes, the startup and reset sequence, the ADC accuracy and the timing have not
passed a bench check. Builds and host simulation do not prove them.

The bring-up transfer buffer is 512 bytes, with a fixed 1024-byte USB RX ring.
OUT is armed only when a complete 64-byte packet fits. When the ring fills, the
endpoint NAKs until main drains enough space; no full-frame ring allocation is
needed. Host regressions cover production-sized frames and a test-only 4096-byte
stress configuration. Any larger production buffer requires a measured RAM/stack
budget. AVR sizes are unchanged.

Supply reference: [Puya PY32F071 datasheet V1.4](https://www.puyasemi.com/download_path/%E6%95%B0%E6%8D%AE%E6%89%8B%E5%86%8C/MCU%20%E5%BE%AE%E5%A4%84%E7%90%86%E5%99%A8/PY32F071%E7%B3%BB%E5%88%97%E6%95%B0%E6%8D%AE%E6%89%8B%E5%86%8C_V1.4.pdf).



### USB session ownership and recovery

The USB ISR publishes a monotonically increasing session generation on configuration and DTR transitions. It does not reset ring indices. Main applies pending resets with IRQs masked and re-arms OUT when endpoint ownership and ring space permit. TX byte enqueue and RX peek/read/snapshot are IRQ-protected. The frame emitter pins one generation across all its writes; a session change fails the frame and prevents its remaining bytes from entering the new queue. The COBS decoder and its resynchronization drain also stop at a generation change.

The emitter makes one write call for each frame segment: the header (preamble, length and id), the params and the trailer (CRC and anchor). Each call has a fixed cost (IRQ mask, session check, packet start), so one call per byte made a 64 KiB read CPU-bound. A write reads the clock only when it makes no progress. Inside a frame, the transport sends only full 64-byte IN packets, and the flush at the frame end sends the rest. A ZLP follows a full packet only when no more data is queued. Each accepted byte and each IN completion resets the 100 ms TX deadline, so a slow host that keeps reading does not cause a timeout. When the frame fails, the emitter stops. A flush first discards bytes from an earlier session. A packet from an earlier session that completes also starts the queued bytes of the new session. After a bus reset, a flush stops at once. It fails only when data stays unsent.

A stalled IN endpoint latches TX failure for the session. Reopening the CDC port (DTR transition) clears the software queues and permits a fresh frame without USB re-enumeration. A DTR change does not cancel the hardware packet already submitted: its buffer remains owned until completion, and no old-frame ZLP or further queued bytes are submitted. The host can still receive that one already-submitted packet and must resynchronize on a new valid frame. On the OUT side, the first packet that completes after a DTR edge that asserts DTR, and before main applies the reset, is kept. OUT stays disarmed (the host gets NAK) until main has discarded the old RX queue and appended that packet. Thus a command sent immediately after opening the port is not lost. A packet that completes after a DTR drop is discarded. A packet held for an earlier edge is discarded by the next edge, and SET_CONFIGURATION discards it. A read that applies a session reset returns -1 and consumes nothing, so the COBS decoder sees the new generation before it reads a byte of the new session. Each command keeps the generation of the session that sent it. If the generation changes while a command runs, the operation layer reads no more host bytes, and `loop()` ends the command with the same cleanup as a command timeout (all rails and latches off). The kept command is then read as the first command of the new session. The frame emitter drops each frame of a command from an earlier session. It checks the session after `rurp_communication_frame_begin()`: an edge before that point drops the frame, and an edge after it fails the frame in the transport. A read also stops after a chip read if the session changed, and sends no frame of that step. Frames that `command_done()` sends on the session-change path are dropped too. Limit: the reset discards the old bytes in the TX ring. The one IN packet (64 bytes or less) that the controller holds at the edge can still reach the new host. The host must resynchronize on the next valid frame. SET_CONFIGURATION resets endpoint ownership. Peak IRQ latency and actual close/reopen/reset behavior remain hardware-validation items.

The read-operation TX check is the result of the current MSG_DATA_CHUNK frame, not a stale session-wide success/failure snapshot. A failed frame aborts the operation; a diagnostic cannot reliably traverse that same failed link. The host must treat a timeout as a failed operation and reconnect, not accept partial data.

MicroPetal revision detection runs before USB enumeration, so its boot-time UNKNOWN warning is not delivered on ARM. The normal ready reply reports the effective hardware revision, including UNKNOWN when no override is set. This is not proof of physical shield identification.

Operator build/install and board-arrival procedures live in the [wiki Install page](https://github.com/henols/firestarter/wiki/Install#micropetal-uno-beta) and [bring-up checklist](BRING-UP.md), not a second per-board design record.

### MicroPetal application safe idle

MicroPetal preloads /CE and /OE high and the latch enables low before it
enables output drivers. It then writes zero to the physical control latch
with the data bus actively driven, and releases the data bus. This runs
before clock, ADC and USB initialization, independently of operation refusal.
It cannot protect reset or ROM-loader intervals; those require hardware bias.
The pin-map flag `RURP_PY32F071_SAFE_IDLE_AT_RESET 1` selects this sequence.
The board header refuses a pin map that does not define the flag.

### Development diagnostics and ROM entry

The default build enables the implemented socket commands. That is not chip programming
qualification. `RURP_DEV_TOOLS=ON` includes the shared register, address and raw ADC
diagnostics. A pre-release image has them, as on the AVR boards. CMake refuses
`RURP_DEV_TOOLS=ON` on a provisional board, because there the dev commands would report
values that the shield never received.
PY32 raw ADC uses fixed 1200 mV VREFINT, not stored AVR calibration.
`RURP_BUILD_VERSION` labels an untagged bench build. CMake does not keep it in
the cache: give it again at each configure.

`RURP_MICROPETAL_ROM_TOUCH=1` enables a 1200-baud DTR close request. The build_flags of the
`micropetal` env in `platformio.ini` set it, so the release image has it. `micropetal_optin` builds without it, so CI
compiles both configurations. The pin map must set `RURP_PY32F071_HAS_ROM_TOUCH 1`. The socket
must be empty.

The entry has two steps, because the IWDG cannot be stopped and would reset the ROM loader:

1. Main loop (`rurp_rom_boot_poll()`): it checks BOOT0 low and the ROM vectors, turns VPP off,
   puts the shield in safe idle, writes a request word and its complement to `.noinit` RAM, and
   resets the chip. A system reset stops the IWDG.
2. Next start (`rurp_rom_boot_early()`, in `main()` before the clocks, USB and the IWDG): it
   clears the request word, checks BOOT0 and the ROM vectors again, resets USB, holds D+ low for
   100 ms, resets clocks/interrupt state, and jumps to ROM.

`.noinit` is between `.bss` and the heap. The startup code does not clear it, so the word
survives a system reset. A power-up leaves random RAM, so the word and its complement must both
match. With BOOT0 high, the touch is refused and the application keeps running.

**The ROM loader leaves system memory mapped at address 0.** GO starts the application with
`SYSCFG MEM_MODE` still at system memory, and a system reset keeps it. A later reset (the touch,
the IWDG) then boots the ROM loader with no D+ pulse, and the host keeps the application's stale
enumeration. `main()` therefore maps main flash at 0 before anything else.

Bench, one MicroPetal Uno, 2026-12-13, with the IWDG on: the ROM loader stayed up for 20 s (five
IWDG periods) and still answered. Touches reached the loader in about 0.6 s, and the application
enumerated about 0.5 s after each GO, with no replug or host reset. This includes touches on an
application that GO had started, and a full install through the touch. With BOOT0 high, the touch
was refused. Keep hardware BOOT/RESET recovery.

**USB start.** Every application start holds D+ (PA12) low for 100 ms before USB starts
(`py32_usb_detach_hold()` and `py32_usb_detach_release()` in `src/usb_detach.c`, which
`jump_to_rom()` also uses). Before that, it stops and resets the USB controller,
which the ROM loader leaves running after GO. Without the pulse, the host keeps the loader's
enumeration after GO, and the CDC port appears only after a replug. With it, the port appears
about 0.5 s after an install, also while the BOOT jumper is still fitted. Every start, power-up
included, takes 100 ms longer.

## Watchdog

`rurp_watchdog_start()` starts the IWDG on the LSI clock with prescaler 32 and reload 4000. The
period is about 3.9 s, the same as the AVR watchdog. The shared firmware code already calls
`rurp_watchdog_reset()` inside each long wait. The IWDG cannot be stopped after it starts. Every
build starts it, also with `RURP_MICROPETAL_ROM_TOUCH`: the ROM touch resets the chip, which stops
the IWDG, before it enters the ROM loader (see above).

## DAC-regulated VPP (opt-in, MicroPetal only)

The CMake option `RURP_MICROPETAL_VPP_DAC` (default `OFF`) builds the MicroPetal image with the VPP
regulation driver. It has no effect on the default MicroPetal image, the AVR images or an unmodified
MicroPetal board. Those boards keep the manual potentiometer workflow. No DAC image is shipped by
default, and a modified shield is required.

**Behaviour in the firmware.** `rurp_vpp_control_mode()` returns `RURP_VPP_CONTROL_DAC` on this
build. Then:

- The EPROM write and VPP check, and the Intel flash write, call `rurp_set_vpp_target_mv()` with the
  row's `vpp_mv` (tolerance 100 mV, timeout 500 ms) before they route the rail to the socket.
- A regulation failure ends the command with an error. `--force` does not override it.
- The EPROM erase, the chip-ID check and the automatic pre-erase are refused with
  `MSG_ERR_NOT_SUPPORTED`. They need a per-operation voltage that the wire protocol does not yet
  carry. This is the open protocol work in issue #194.
- `command_done()` calls `rurp_disable_vpp_control()` after it clears the control register. The
  timeout, session-change, setup-failure and normal-end paths all end in `command_done()`.
- The dev commands `dev reg` and `dev adc` refuse the high-voltage control bits, because a raw
  register write leaves the DAC code unset.

**Not covered by software.** Issue #194 stays open for these gates. The firmware does not close
them, and ROM programming with a DAC image is not allowed until all are done on hardware, with an
empty socket first:

1. Start-up, reset, USB disconnect and bootloader entry leave the rail off.
2. A DAC fault and an ADC fault leave the rail off.
3. The ramp and the discharge times, and the load and transient behaviour.
4. The ADC accuracy over the whole range, against a meter.
5. A hardware interlock or over-voltage protection that does not depend on the firmware.
6. A native watchdog (`firestarter_fw#160`).
7. The tuning constants in `py32f071_vpp_dac.cpp` (marked as bench defaults).

The prototype range is estimated from nominal circuit values, 5.73 V to 23.11 V. Do not claim 25 V
or 27 V support.
