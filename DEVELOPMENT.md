<p align="left"><img src="https://raw.githubusercontent.com/henols/firestarter/main/images/branding/firestarter_logo_horizontal.png" alt="Firestarter EPROM Programmer" width="400"></p>

# Development

This document tells you how to build and test the Firestarter firmware. You do not need it to use
Firestarter: the CLI installs the firmware. Refer to the
[Firestarter wiki](https://github.com/henols/firestarter/wiki).

## Boards

| Board | PlatformIO env | MCU | Notes |
|---|---|---|---|
| `uno` | `uno` | ATmega328P | Arduino Uno R3 with the RURP shield, 1024-byte data buffer |
| `uno328pb` | `uno328pb` | ATmega328PB | Uno-shaped board with an ATmega328PB, pin-compatible with `uno`, 1024-byte data buffer |
| `leonardo` | `leonardo` | ATmega32U4 | Arduino Leonardo with the RURP shield, 1536-byte data buffer |
| `micropetal` | `micropetal` | PY32F071 | MicroPetal Uno R1 with the RURP shield. Beta only. The env runs the CMake project in `platform/py32f071`. Refer to [platform/py32f071/README.md](platform/py32f071/README.md) |

The firmware sends its board name when the CLI connects. The CLI uses that name to find the file
`firestarter_<board>.hex` in a release.

## Build, test and flash

The PlatformIO default builds `uno`, `uno328pb` and `leonardo`. The MicroPetal is beta only and
needs the GNU Arm toolchain, so it builds only when you name its env.

```bash
pio run                        # build all three AVR boards
pio run -e uno                 # build one board
pio run -e micropetal          # build the MicroPetal (needs cmake, ninja, arm-none-eabi-gcc)
pio test -e native             # unit tests on the host
pio test -e native_nodevtools  # unit tests without the dev commands
pio run -t upload -e uno       # flash a connected board
pio run -t monitor -e uno      # serial monitor, 250000 baud
```

Replace `uno` with `uno328pb` or `leonardo` for the other boards. `upload` does not work for
`micropetal`: install a release image with `firestarter fw -i -b micropetal`. Additional Python
regressions under `tests/` compile and execute production firmware code:

```bash
python3 -m pytest tests/
```

Tests assert observable results from compiled code, rather than the spelling of source
comments, exact file hashes or Git history.

## Releases

A push to `beta` publishes a pre-release with one `.hex` file for each board. A push to `main`
publishes a stable release when the version in `include/version.h` has no tag yet. The
[release runbook](https://github.com/henols/firestarter/blob/main/RELEASING.md) has the details.

## Pull requests

Send pull requests to this repository. Report problems in the
[project issue tracker](https://github.com/henols/firestarter/issues). The wiki
[Contributing](https://github.com/henols/firestarter/wiki/Contributing) page has the rules.
