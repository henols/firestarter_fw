<p align="left"><img src="https://raw.githubusercontent.com/henols/firestarter/main/images/branding/firestarter_logo_horizontal.png" alt="Firestarter EPROM Programmer" width="400"></p>

# Firestarter on PY32F071 (MicroPetal Uno)

This target builds the shared Firestarter PROM handlers and the command protocol for the Puya
PY32F071 microcontroller. It replaces the Arduino with a native hardware backend. The only board
is the MicroPetal Uno R1, with the board name `micropetal`. The design record for the flash map,
the configuration storage, the flash path and the MicroPetal pin map is in
[DESIGN.md](DESIGN.md).

The operator procedures are in the wiki: [MicroPetal installation](https://github.com/henols/firestarter/wiki/MicroPetal-Uno)
and the [bring-up checklist](https://github.com/henols/firestarter/wiki/MicroPetal-Bring-up).

## Status

- The board is beta only. A stable CLI does not offer the `micropetal` board, and only a
  pre-release of the firmware has the `firestarter_micropetal.hex` image.
- CI builds the image. `py32f071.yml` builds it on each branch push, and on pull requests that
  change ARM paths. `release.yml` attaches `firestarter_micropetal.hex` to each pre-release, built
  with the dev tools. An ARM build failure in `release.yml` cannot stop the AVR assets.
- **The socket commands are enabled, but nobody has checked them on real hardware.** Read, write,
  erase, chip ID, the SDP commands and lock status all drive the socket. The operator decided to
  release them before a bench check. Do the [bring-up checklist](https://github.com/henols/firestarter/wiki/MicroPetal-Bring-up)
  before you put a chip in the socket.

## What the port contains

- A CMake and Ninja build with the GNU Arm toolchain, and a pinned Puya PY32F071 SDK.
- The PY32F071 CMSIS startup code and vector table.
- A 48 MHz system clock from the internal HSI oscillator and the PLL. USB needs this clock.
- USB CDC serial through CherryUSB. The target does not define `SERIAL_ON_IO`.
- Millisecond timing from SysTick, and microsecond delays from TIM3.
- A safe idle at reset: `/CE` and `/OE` high, the latch enables low and the control latch
  cleared, before the clock, the ADC and USB start.
- An eight-bit data bus on one GPIO port. A read takes one `IDR` snapshot. A write is one `BSRR`
  store.
- A 12-bit ADC voltage reading, corrected with the internal VREFINT reference.
- Shield revision detection on A3, as on the AVR boards.
- Configuration storage in two flash slots. [DESIGN.md](DESIGN.md) describes it.

## Pin map

The MicroPetal pin map is in `include/boards/micropetal_pinmap.h`. The table of shield signals
is in [DESIGN.md](DESIGN.md#rurp-shield-mapping). CMake selects the header from the board name,
and sets the `RURP_PINMAP_PROVISIONAL` flag. The flag is 0 for MicroPetal. The mechanism stays
for a new board whose pin map is not final.

## Build

Run from the repository root:

```sh
pio run -e micropetal
PLATFORMIO_BUILD_FLAGS="-D DEV_TOOLS=1" pio run -e micropetal   # as in a pre-release image
```

The build needs cmake, ninja and the GNU Arm toolchain with newlib on `PATH`. The `micropetal`
env uses the local PlatformIO platform in `pio/`. Its builder runs this CMake project, so CI, a
release and a local build make the image the same way. It writes an ELF, BIN, HEX, linker map and
`compile_commands.json` to `.pio/build/micropetal/`, and clones the SDK once into
`.pio/py32f071_deps/`. It passes the version from the git tags (`version_from_git.py`) to CMake.
`pio run -e micropetal_optin` and `pio run -e micropetal_vpp_dac` build the opt-in features that
CI checks. `upload` is not supported. Only `firestarter_micropetal.hex` goes into a release.

PlatformIO is the only supported build. CMake holds the sources, the chip and the toolchain.
`platformio.ini` holds the firmware defines (`MONITOR_SPEED`, `HARDWARE_REVISION`,
`DATA_BUFFER_SIZE`, `RURP_PINMAP_PROVISIONAL`, `RURP_HAS_HOST_SESSIONS`,
`RURP_MICROPETAL_ROM_TOUCH`) in the build_flags of the `micropetal*` envs and of `[env]`, as for
the AVR envs, and the USB identity in the `custom_usb_*` options of `[micropetal_base]`. The
builder gives them to CMake. A plain `cmake` configure
without them stops with an error.

`micropetal` is the default `RURP_BOARD`. `-D DEV_TOOLS=1` adds the development diagnostics. The host
installer finds a release asset by the name `firestarter_<board>.hex`, where `<board>` is the
board name that the firmware reports.

## Install

> [!WARNING]
> **Before any firmware install, the PROM socket must be empty.** During the install the factory
> ROM loader controls the pins, not Firestarter. [DESIGN.md](DESIGN.md) gives the full reason.

1. Install a pre-release of the CLI that knows the `micropetal` board:
   `pip install --pre firestarter`, or with pipx, `pipx install --force --pip-args=--pre firestarter`.
   It installs `hidapi`.
2. Remove the chip from the socket.
3. Set BOOT0 high and reset the board. The PY32F071 ROM loader then starts as a USB HID device
   (`ffff:0448`).
4. Run `firestarter fw -i -b micropetal`. A pre-release CLI installs pre-release firmware by
   default.
5. Set BOOT0 low and reset the board, so that it starts the new firmware.

The CLI talks to the ROM loader itself, so you do not need a vendor tool. It keeps the
configuration region and the option bytes, and it saves the whole flash to
`~/.firestarter/backups/` before the mass erase.

The board name was renamed to `micropetal`. A board that has an older image still reports the old
name, which the CLI does not know any more. Install it again with the steps above.

## Flash path

See [the design record](DESIGN.md#flash-path) for the detail. The ways to write the flash are:

1. The factory ROM loader over USB HID. This is the path that the CLI supports.
2. A self-flash bootloader over the USB CDC link. This is a deferred option. It does not
   exist yet.
3. SWD, as the last resort.

## Before you connect a chip

Before you connect a PROM or apply a programming voltage, measure these items with test equipment:

- The startup pin levels.
- All data values from `0x00` to `0xFF` on the data bus.
- Each change of bus direction and each control signal.
- The USB framing and the voltage readings.
- All PROM timing.
