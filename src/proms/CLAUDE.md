# CLAUDE.md — protocol handlers

The write path of the 27C rows and the notes of protocol `0x0D`. The dispatch, the handler table
and the wire protocol are in the firmware root `CLAUDE.md`.

## The three 27C rows (`0x07`, `0x08`, `0x0B`)

The three rows share one write path in `eprom.cpp`. This section gives the shared behaviour first.
The table after it gives only the differences.

**Per-byte loop.** The path applies a fixed-width pulse and then reads the byte. It repeats until
the byte matches the data or a budget ends.

**Pulse width.** The database `pulse-delay` field sets the width. The row fallback applies only
when `pulse_delay == 0`.

**Pulse pin.** The program pulse and the erase pulse are on /CE (`memory_set_data`,
`eprom_internal_erase_pulse`), with /PGM held low through the address latch. /PGM is a latch bit,
and the latches share the data bus with the part: a /PGM edge puts the latch byte on the data pins.
A datasheet that starts the pulse on /PGM with /CE already low (tCES) is therefore not met on this
shield. After /CE rises the bus holds `EPROM_DATA_HOLD_US` (tDH). VPP rises
`EPROM_VPP_CE_SETUP_US` after /CE rose (tVS), and a read sets /CE low `EPROM_VPP_RECOVERY_US`
after VPP fell (tVR, `eprom_internal_route_down`).

**Erase.** The erase row puts all address pins low and the data pins high (W27C512 p.2, W27C020
p.2); on a row with a /PGM line, address 0 also holds /PGM low. The firmware drives the data bus
to FFh after the last latch write, `EPROM_ERASE_DATA_SETUP_US` (3 µs, tDS 2 µs) before the /CE
pulse. After each 100 ms pulse an erase verify reads every byte
from address 0 (Smart Erase, W27C512 p.12, W27C020 p.11). A row with its own VPP pin reads with VPP
at VPE and A9 at logic level; any other row reads with all high-voltage routes off. A byte that does
not read FFh gives one more pulse. After `EPROM_MAX_ERASE_PULSES` (20) pulses the erase stops with
`MSG_ERR_MAX_PULSES` (`{address, pulse_count}`), and a write stops before it programs.
During the erase the firmware sends the text line `DEBUG: Erasing` every
`ERASE_KEEP_ALIVE_MS` (1000 ms), with /CE high. The host resets its 10 s response timeout on
each line and does not answer a DEBUG line. An erase verify of a 512 KiB part takes about 15 s on an
Uno. On an Uno the line is sent in communication mode, between two reads.

**VPP during the verify.** A 28-pin or 32-pin row with its own VPP pin (`using_p1_as_vpp`) reads
each per-pulse verify with VPP at the program level, as the Program Verify row of its datasheet
needs. The route goes up at the first pulse pass of a group and comes down when the group is at
target. Every other row drops the route after each pulse pass. The final verify pass reads with
the route down. One exception applies: on Rev 2.x the VPP bus line of a 32-pin part is the pin-1
VPP switch (`read_high_needs_reg_off`), so a read with the regulator on cannot hold pin 1 at VCC
level. There the route goes up before the first read of the block and stays up for every scan and
per-pulse verify read. Before the final verify pass the firmware switches off all high voltage and
waits `RURP_VPE_DISCHARGE_MS`, so the pass reads with pin 1 at the idle VPE level (VCC level), as
a plain read does. The next block then asserts the route and waits the settle time again. The
route switches only with /OE and /CE high.

**Route selection.** The function `eprom_hv_route_mask()` selects the high-voltage route from the
`vpp_path` value of the row. `eprom_check_vpp()` and the write path both call it, so the firmware
measures the same route that it applies. The option `--vpe-as-vpp` changes the route to the direct
VPE path.

**High-voltage teardown.** Each **error** exit from the write path goes through one exit wrapper.
That wrapper disables all high-voltage routes in the control register. A **successful** block
leaves the route on, so the next block does not pay the settle time again. `command_done()` disables
the route at the end of the operation.

**Programming algorithm (`FLAG_ALGORITHM_MASK`, `0x6000`).** On `0x07` and `0x08` flag bits
13–14 carry the datasheet algorithm code. The host sets it from the chip database fact
`programming.fast_algorithm`. Code 0 is the row default: `max_pulses` pulses, no overprogram
pulse. Codes 1 to `EPROM_ALGORITHM_COUNT` select a row of `EPROM_ALGORITHM_TABLE` in the generated
`include/eprom_rows.h`: `max_pulses`, `overprogram_factor` and `overprogram_at_limit`.

- A byte that verifies after X pulses gets one pulse of `overprogram_factor` × X × the pulse width
  (`eprom_internal_overprogram`), in the scan that found it. No verify follows it; the final
  verify reads it. The byte needs no second bitmask: the scan already knows X.
- At `max_pulses` with `overprogram_at_limit` (Intel 2764/27128, M5L2764K), one more pulse pass
  runs at `overprogram_factor` × `max_pulses` × the pulse width, and the scan after it is the last
  verify. A mismatch gives `MSG_ERR_MAX_PULSES`. Without it the write fails at the limit.
- `configure_eprom` refuses a code above `EPROM_ALGORITHM_COUNT` with `MSG_ERR_BAD_COMMAND`
  (`CF_REFUSE_FLAGS`) before any high voltage. Other protocols ignore the field.

**Pulse to verify.** After a pulse pass the first read waits `EPROM_PULSE_TO_VERIFY_US` (50 µs)
after /CE rose: M5L2764K tOES 20 µs, MBM27128 TPHDZ + TDZGL 50 µs. It is one wait per pass.

No 27C row uses DQ7 polling. DQ7 polling is a flash-family method.

**MARGIN MODE (`FLAG_MARGIN_MODE`, `0x1000`).** The host sets the flag for a part whose datasheet
programs in MARGIN MODE (M27C512, M27C801). On `0x07` and `0x08` the write then SETs MARGIN MODE
once per block before the first program pulse, and RESETs it after the last pulse and before the
final verify: VID on A9 (`CTRL_VPP_A9_ENABLE`), A8 high, VPP on, then one /CE pulse with A10 high
(SET) or low (RESET). VPP and A9 use the same rail. The VID maximum and the VPP minimum are both
12.50 V, so the pre-flight check of a flagged write refuses a rail above `EPROM_MARGIN_RAIL_MV`
(12.50 V), a warning with `FLAG_FORCE`, and warns on a rail below it. The edge does not follow the
`vpp_mv` of the frame. An error exit skips the RESET; the wrapper turns all high voltage off. The
flag has no effect on other protocols. The write does not raise VCC: refer to "Program-VCC limit
(accepted)".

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

**Pin 1 during a read (32-pin VPP-on-pin-1 parts).** A read drives the VPP bus line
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

**Program-VCC limit (accepted).** The four vendor algorithms raise VCC to about 6.25V during
programming. This shield cannot raise VCC. The per-byte loop gives correct timing, pulse count and
verify. It cannot give the silicon margin that the raised VCC gives. The `verify_mode` comment in
`include/eprom_params.h` names this limit.

## Protocol `0x0D` notes (AT28C and 28C-family EEPROM)

`configure_eeprom28c()` in `eeprom_28c.cpp` has a **standalone chip erase**. Its `CMD_ERASE` arm
calls `eeprom28c_erase_execute`, the datasheet Chip Erase (Chip Clear): /CE low, /OE at VH, then
/WE low for tW (AT28C16, AT28C17, AT28C64, AT28PC64, Microchip 28C04A/16A/17A/64A).

1. Without `FLAG_CAN_ERASE` it refuses with `MSG_ERR_NOT_SUPPORTED`.
2. The regulator goes on alone. When the rail cannot be measured (Rev 0 gives
   `MSG_WARN_REV0_VPP_UNSUPPORTED`, an unusable calibration gives `MSG_WARN_CALIBRATION`), the
   erase continues without a reading.
3. A rail above `AT28C_CHIP_ERASE_VH_MAX_MV` (12.5 V) is an error, a warning with `FLAG_FORCE`. A
   rail below `AT28C_CHIP_ERASE_VH_MIN_MV` (11.5 V) warns.
4. With /CE and /OE high and the data bus at FFh, `CTRL_VPE_ENABLE` switches the rail onto /OE
   (socket pin 24 for 24-, 28- and 32-pin parts). Then tS, /CE low, /WE low for tW, /WE high,
   /CE high, and the rail off. /WE is the `rw_line` bus line.
5. Every byte is read. A byte that is not FFh gives `MSG_ERR_VERIFY`.

The host sets `FLAG_CAN_ERASE` only for a `0x0D` part whose datasheet gives this Chip Erase.
Without the flag the erase is refused. The firmware does not know the part, and the operator sets
the rail. **Do not put the rail on /OE in any other `0x0D` operation.**

`write` does **no blank check** on this protocol. Each page write erases the page internally. The
host `blank` command is available as a separate step.

The firmware reports that it sent the SDP-disable sequence and how long
the sequence took. The part does not report its SDP state. A sent sequence therefore proves nothing
about the state before or after. `PROTOCOLS.md` has the full model.
