<p align="left"><img src="https://raw.githubusercontent.com/henols/firestarter/main/images/branding/firestarter_logo_horizontal.png" alt="Firestarter EPROM Programmer" width="400"></p>

# MicroPetal board-arrival checklist

Status: **firmware install and USB tested on one board; socket not measured**. The
firmware install over the ROM loader, the ROM touch and the USB connection work on one
MicroPetal Uno (fw 3.3.2b6, CLI 3.3.1b8, 2026-12-13). The released `micropetal` image
enables the socket commands, but nobody has checked them on real hardware. The firmware does not stop a socket operation for you. Do sections 1 to 3
before you put a chip in the socket.

## 1. Identify and retain the exact build

Record the firmware release that you install (for example `3.3.2b6`). The CLI installs
`firestarter_micropetal.hex` from that GitHub pre-release. For SWD inspection and
RAM/stack investigation, build the same tag from source to get the ELF and MAP. Refer
to [Build](README.md#build).

To run the host tests against a local build, build with `pio run -e micropetal`
(it writes the compile database), then run:

```sh
FIRESTARTER_PY32_COMPILE_COMMANDS="$PWD/.pio/build/micropetal/compile_commands.json" \
python3 -m pytest tests/test_py32_*.py tests/test_micropetal_*.py -v
```

Use a complete GNU Arm toolchain including newlib (the Homebrew compiler-only
package may lack standard headers). CI uses Ubuntu's gcc-arm-none-eabi package.

## 2. Board alone — shield disconnected

- Confirm PY32F071C1BU6, U4 CAN transceiver DNP, JP4/JP5 open, JP3 1–2 and
  JP7 1–2 as described in [DESIGN.md](DESIGN.md#micropetal-uno-r1-target). Record assembly/photos.
- Inspect for shorts. Measure VCC and VCCA and verify they match.
- With the shield disconnected and socket empty, install the firmware with
  `firestarter fw -i -b micropetal`, as in
  [Install the firmware for the first time](https://github.com/henols/firestarter/wiki/MicroPetal-Uno#install-the-firmware-for-the-first-time).
  A new board needs the BOOT shunt for this first install. J3 **3–4** is BOOT;
  **5–6 shorts the supply**. Remove BOOT with power off before application boot.
  Keep a known-good image and factory-ISP/SWD recovery available.
- Use a pre-release CLI, 3.3.1b8 or later. CLI 3.3.1b7 knows the `micropetal`
  board but does not send the ROM touch. An older CLI does not know the board.
- Record USB enumeration, OS/device path, firmware build and board identity.
  The ROM loader is `ffff:0448` (USB HID). The firmware is `1209:0001`, with the
  manufacturer string `Firestarter` and the product string
  `Firestarter PY32F071`. A build with other `custom_usb_*` values in
  `platformio.ini` shows those values.
- On the selected serial port, run the read-only commands:

  ```sh
  firestarter --port /dev/ACTUAL_PORT fw
  firestarter --port /dev/ACTUAL_PORT config
  firestarter --port /dev/ACTUAL_PORT hw
  ```

  Identity must be `micropetal`, with the buffer size specified in the current
  [design record](DESIGN.md). An ADC-derived revision with
  **no shield attached is meaningless**, not a passed detection test.
- Repeat connect/disconnect, reset and USB reconfiguration. After a reset, the
  firmware holds D+ low for 100 ms, so the host must see a new USB connection
  without a replug. Check configuration survives a power cycle.
- Check the ROM touch, socket empty: `firestarter fw -i --force -b micropetal`.
  The CLI must restart the board in its ROM loader without the BOOT shunt, install,
  and show `The programmer restarted with the new firmware.` Then
  `firestarter hw` must get an answer. Do this check before you install firmware
  without the ROM touch (3.3.2b5 or earlier): after that, the next install needs
  the BOOT shunt again. Check button input with a debugger/diagnostic harness;
  no extra GPIO-driving diagnostic firmware is included.
- Inspect reset/startup pin states with a scope/logic analyzer. D0–D7 and socket
  control outputs must remain high impedance; PB13's LED must not be mistaken
  for an independently controllable status LED (it shares /CE).

## 3. Empty-socket instrumentation

Keep the socket empty for all of this section. Shield latches can keep an old state,
so confirm that CE/OE are inactive and the latches are clear after reset, before
you run a command that switches on a voltage route.

| Check | Required evidence (all currently not run) |
|---|---|
| Revision detect | A3 raw voltage/count versus VCCA; physical PCB revision; detected/effective override. Stock 2.0–2.3 share the 2.0 detect class. Test ADC failure/UNKNOWN. |
| Data and latches | Every data value, input/output turnaround, inactive CE/OE during latch changes, latch setup/hold at 48 MHz. |
| Physical routes | Compare logical register, mapped byte, and actual socket pins per revision. Rev 2 A18 aliases pin-1 VPP; do not assume it is a harmless address line. |
| Supply/ADC | Meter VCC/VCCA and divider input; validate ADC scaling/reference and compare passive rail readings. Generic host `cal` assumes AVR's nominal bandgap; do not treat it as verified ARM calibration. |
| Reset/interruptions | Power-on, reset, host disconnect and interrupted operations: no unintended VPP/VPE enable. ARM watchdog is still unimplemented. |
| Transport | Production-sized COBS/CRC round trips (larger blocks only in a separately budgeted validation build), sustained transfers, delayed/stopped IN reads, DTR close/reopen after latched TX failure, reset/reconfigure mid-frame. No truncated frame accepted. Do not open the port at 1200 baud for these tests: a DTR drop at 1200 baud is the ROM touch, and the board restarts in its ROM loader. |
| RAM/timing | Measure peak stack/RAM headroom and USB ISR interaction; static linker headroom is not a peak measurement. |

Record meter readings at socket pin 1, A9 and relevant VPP/VPE contacts, jumper
positions, waveform captures and exact build hashes. Do not count simulation as
physical validation. A fresh empty-socket confirmation is required before any
flash or route probe; no chip may be present for this stage.

## 4. First chip — only after empty-socket acceptance

Put a chip in the socket only after you record the measured route, voltage and
timing evidence for the shield revision that you use. Start with a known expendable read-only part, confirm its read-supply conditions,
and compare two complete dumps by exact length and SHA-256 against a known image.
Validate programming/erase separately; a repeatable read proves neither.
