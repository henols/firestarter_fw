<p align="left"><img src="https://raw.githubusercontent.com/henols/firestarter/main/images/branding/firestarter_logo_horizontal.png" alt="Firestarter EPROM Programmer" width="400"></p>

# Development

This document tells you how to build and test the Firestarter firmware. You do not need it to use
Firestarter: the CLI installs the firmware. Refer to the
[Firestarter wiki](https://github.com/henols/firestarter/wiki).

## Boards

| Board | PlatformIO env | MCU | Notes |
|---|---|---|---|
| `uno` | `uno` | ATmega328P | Arduino Uno R3 with the RURP shield |
| `uno328pb` | `uno328pb` | ATmega328PB | Uno-shaped board with an ATmega328PB, pin-compatible with `uno` |
| `leonardo` | `leonardo` | ATmega32U4 | Arduino Leonardo with the RURP shield |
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
pio run -t monitor -e uno      # serial monitor at MONITOR_SPEED from platformio.ini
```

Replace `uno` with `uno328pb` or `leonardo` for the other boards. `upload` does not work for
`micropetal`: install a release image with `firestarter fw -i -b micropetal`. Additional Python
regressions under `tests/` compile and execute production firmware code:

```bash
python3 -m pytest tests/
```

[tests/README.md](tests/README.md) tells you what a test must check.

## Generated files

Do not edit these files. Change the source, run the generator, and commit the result.

| File | Source | Generator |
|---|---|---|
| `include/messages.h` | `tools/catalog/messages.toml` in the meta repository | `tools/catalog/sync_to_subrepos.sh` in the meta repository |
| `include/command_frame.h` | `tools/protocol/command_frame.toml` in the meta repository | `tools/protocol/sync_to_subrepos.sh` in the meta repository |
| `include/eprom_rows.h` | `tools/protocol/eprom_rows.toml` in the meta repository | `tools/protocol/sync_to_subrepos.sh` in the meta repository |
| `include/proto_constants.h` | `tools/protocol/protocols.toml` in the meta repository | `tools/protocol/sync_to_subrepos.sh` in the meta repository |
| `test/native/avr/test_command_decode/command_vectors.h` | `tools/protocol/command_frame.toml` in the meta repository | `tools/protocol/sync_to_subrepos.sh` in the meta repository |
| `test/native/avr/_shared/sdp_bus_config.h` | `firestarter/data/pinouts.json` in firestarter_app | `tools/gen_sdp_bus_config.py` in firestarter_app |

The meta repository [DEVELOPMENT.md](https://github.com/henols/firestarter/blob/main/DEVELOPMENT.md)
tells you how to run its generators.

## Releases

A merge to `main` publishes nothing. A release happens only when a maintainer pushes a version tag
on `main`: `X.Y.ZbN` publishes a pre-release and `X.Y.Z` a stable release, with one `.hex` file for
each board. The tag is the version; the release workflow writes it into the build. The
[release runbook](https://github.com/henols/firestarter/blob/main/RELEASING.md) tells how to make a
release.

## Pull requests

Send pull requests to this repository. Report problems in the
[project issue tracker](https://github.com/henols/firestarter/issues). The wiki
[Contributing](https://github.com/henols/firestarter/wiki/Contributing) page has the rules.
