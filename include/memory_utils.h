/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 */

#ifndef __MEMORY_UTILS_H__
#define __MEMORY_UTILS_H__
#include "firestarter.h"
#ifdef __cplusplus
extern "C" {
#endif
#define WRITE_FLAG 0
#define READ_FLAG 1

/* Requires mem_util_set_read_high_mask() after the bus config is decoded: the
 * remap applies the rw, VPP and read-high masks that it derives. */
uint32_t mem_util_remap_address_bus(const firestarter_handle_t* handle, uint32_t address, uint8_t read_write);
/* Derives every per-command bus mask (read_high_mask, rw_high_mask,
 * vpp_high_mask, straight_mask, ctrl_keep_mask), not only the read-high one,
 * and resets the remap's cached high bits. configure_memory() and
 * dt_set_address() call it. */
void mem_util_set_read_high_mask(firestarter_handle_t* handle);
void mem_util_wait_vpe_discharged(void);
/* Shared final read-and-compare pass after pulse verification converges.
 * Required by the EPROM program path regardless of standalone commands. */
void memory_verify_execute(firestarter_handle_t* handle);
/* Resolve the exclusive operation end: region_end == 0 or > mem_size
 * means the whole device; otherwise use region_end. The clamp prevents
 * an invalid host-supplied range from extending beyond the device. */
uint32_t mem_util_operation_end(const firestarter_handle_t* handle);

/* Validate a half-open memory range without forming address + size.
 * An empty transfer at the exclusive end is valid. */
static inline bool mem_util_range_fits(uint32_t address, uint32_t size, uint32_t end) {
    return address <= end && size <= end - address;
}
void mem_util_set_address(firestarter_handle_t* handle, uint32_t address);
rurp_register_t mem_util_calculate_lsb_register(firestarter_handle_t* handle, uint32_t address);
rurp_register_t mem_util_calculate_msb_register(firestarter_handle_t* handle, uint32_t address);
rurp_register_t mem_util_calculate_top_address_register(firestarter_handle_t* handle, uint32_t address);

/*
 * 32-bit-safe microsecond delay.
 *
 * AVR's delayMicroseconds() takes a 16-bit unsigned int and its 16 MHz arm
 * computes `us <<= 2`, which overflows at 16384 -- so the accurate ceiling is
 * 16383, and any request above it produces a MUCH SHORTER delay (20000 ->
 * ~3615 us), never a longer one. [framework-arduino-avr 5.3.0
 * cores/arduino/wiring.c]
 *
 * So this splits a request into whole milliseconds via delay(), which is
 * 32-bit safe, plus a sub-millisecond remainder via delayMicroseconds().
 */
void mem_util_split_delay(uint32_t us, uint32_t* out_ms, uint16_t* out_us);
void mem_util_delay_us(uint32_t us);

/*
 * Interval of the "DEBUG:" keep-alive line during an erase. The host stops an
 * operation after 10 s without a line. An erase verify of a 512 KiB EPROM takes
 * about 15 s on an Uno, and a flash chip erase can take up to 64 s.
 */
#define ERASE_KEEP_ALIVE_MS 1000

/*
 * Sends the "DEBUG:" keep-alive line when ERASE_KEEP_ALIVE_MS have passed since
 * *last_ms, and then sets *last_ms to now. The host resets its response timeout
 * on each line, skips a DEBUG line as a response, and sends no answer to it. On
 * an Uno the UART shares pins with the data bus, so the line is sent in
 * communication mode. Call it only with /CE high.
 */
void mem_util_erase_keep_alive(uint32_t now, uint32_t* last_ms);

/* Shared VPP-mismatch report, in millivolts. Defined in src/proms/memory.cpp. */
void mem_util_report_voltage(firestarter_handle_t* handle, uint16_t measured_mv,
                              uint16_t expected_mv, uint8_t msg_id, uint8_t response_code);

/*
 * True when the firmware can measure the VPP rail. False on a Rev 0 shield,
 * which has no divider (MSG_WARN_REV0_VPP_UNSUPPORTED), and when the stored
 * divider calibration cannot be evaluated (MSG_WARN_CALIBRATION). Both set
 * RESPONSE_CODE_WARNING. On false the caller switches the rail on without a
 * measurement: an unusable calibration makes rurp_read_voltage_mv return 0,
 * which is not a reading.
 */
bool mem_util_rail_measurable(firestarter_handle_t* handle);

/*
 * Refuse a high-voltage step when the command carries no VPP (vpp_mv 0).
 * A chip with no VPP sends none, so its protocol cannot raise the rail.
 * Sends MSG_ERR_BAD_COMMAND with CF_REFUSE_MISSING_FIELD and returns true.
 * Call it before any high-voltage bit.
 */
bool mem_util_refuse_missing_vpp(firestarter_handle_t* handle);

/* Apply the common measured-VPP acceptance window and report the matching
 * error code. Shared by the EPROM, Intel flash and AT28C chip-ID paths. */
void mem_util_check_vpp_window(firestarter_handle_t* handle, uint16_t vpp_mv);
/* Check a rail reading against [low_mv, high_mv]. Above high_mv is
 * MSG_ERR_VPP_HIGH_MV with RESPONSE_CODE_ERROR, or MSG_WARN_VPP_HIGH_MV with
 * RESPONSE_CODE_WARNING under FLAG_FORCE. Below low_mv is MSG_WARN_VPP_LOW_MV.
 * The report gives expected_mv, or the crossed limit when expected_mv is 0. */
void mem_util_check_rail(firestarter_handle_t* handle, uint16_t vpp_mv, uint16_t low_mv, uint16_t high_mv,
                         uint16_t expected_mv);

/* True when this board regulates VPP with a DAC (rurp_vpp.h). */
bool mem_util_vpp_dac_active(void);

/* Brings the VPP rail to target_mv before a high-voltage route is asserted.
 * Manual board: does nothing and returns true. DAC board: runs the closed-loop
 * regulation and returns true only on RURP_VPP_OK. On any failure it reports
 * an error frame, sets RESPONSE_CODE_ERROR, leaves the rail off and returns
 * false. FLAG_FORCE never overrides a failure. */
bool mem_util_vpp_regulate(firestarter_handle_t* handle, uint16_t target_mv);

/*
 * Warn, once per voltage-gated operation, when this board has never been
 * calibrated. Its readings then carry the full per-die bandgap spread, up to
 * 10 %, which is three times the acceptance window -- so the verdict that
 * follows is not trustworthy in either direction. A warning, never a refusal:
 * it reports a limit on what the firmware knows, not a hardware fault.
 */
void mem_util_warn_if_uncalibrated(firestarter_handle_t* handle);

/*
 * Report a chip-ID mismatch. warn_only is a parameter, not an internal
 * is_flag_set(FLAG_FORCE) check, because eprom.cpp's standalone
 * CMD_CHECK_CHIP_ID path must keep refusing regardless of --force. Definition
 * lives in src/proms/memory.cpp.
 */
void mem_util_report_chip_id(firestarter_handle_t* handle, uint16_t actual, bool warn_only);

/* Read a big-endian 16-bit word, such as a chip ID, from `address` and the byte after it. */
uint16_t mem_util_read_u16_be(firestarter_handle_t* handle, uint32_t address);

/* Read the 16-bit identifier at `address` with the rail on A9 (VID). The
 * regulator goes on alone first, so a rail above the window never reaches A9.
 * With `check` and a measurable rail, a reading outside the window of
 * handle->vpp_mv is reported, and the read stops. Every path ends with all
 * high-voltage routes off. Returns false when the read stopped. */
bool mem_util_read_a9_id(firestarter_handle_t* handle, uint32_t address, bool check, uint16_t* chip_id);

/* Switch the regulator on alone and wait settle_ms. With `measure`, read the
 * rail and give the reading to `check` (for example mem_util_check_vpp_window).
 * When the check sets RESPONSE_CODE_ERROR, all high-voltage routes go off and
 * the result is false. No route to the socket is on after it returns. */
bool mem_util_regulator_up(firestarter_handle_t* handle, uint16_t settle_ms, bool measure,
                           void (*check)(firestarter_handle_t*, uint16_t));

/* Report a read-back mismatch at `address` as MSG_ERR_VERIFY and set
 * RESPONSE_CODE_ERROR. */
void mem_util_report_verify_mismatch(firestarter_handle_t* handle, uint32_t address, uint8_t expected, uint8_t observed);

/* Read the chip at handle->address + first, up to but not including + end,
 * and compare it with data_buffer[first..end). The first mismatch is reported
 * as MSG_ERR_VERIFY and gives false. */
bool mem_util_verify_buffer(firestarter_handle_t* handle, uint16_t first, uint16_t end);

static inline bool using_p1_as_vpp(const firestarter_handle_t* handle) {
    return (handle->pins == 32 && handle->bus_config.vpp_line == VPP_P1_32_DIP) ||
           (handle->pins == 28 && handle->bus_config.vpp_line == VPP_P1_28_DIP) ||
           (handle->pins == 24 && handle->bus_config.vpp_line == VPP_P21_24_DIP);
}

/*
 * True when driving the VPP bus line high also switches a VPP route onto the
 * socket. Lines 0-15 reach the socket from the address latches through a
 * Schottky diode, so they are logic levels on every revision. A line above
 * them is a control-register bit: on Rev 0/1 line 21 is the A18 latch bit,
 * and on Rev 2.x it is the same bit as the pin-1 VPP switch. A read may then
 * drive the line high only while the regulator is off and VPE is discharged.
 */
static inline bool vpp_line_switches_vpp(const firestarter_handle_t* handle) {
    uint8_t line = handle->bus_config.vpp_line;
    if (line < RURP_CTRL_ADDRESS_SHIFT) {
        return false;
    }
    rurp_register_t bit = (rurp_register_t)1 << (line - RURP_CTRL_ADDRESS_SHIFT);
#ifdef HARDWARE_REVISION
    return (rurp_map_ctrl_reg_for_hardware_revision(bit) & RURP_SOCKET_VPP_ROUTE_BITS) != 0;
#else
    return (bit & RURP_SOCKET_VPP_ROUTE_BITS) != 0;
#endif
}
#ifdef __cplusplus
}
#endif

#endif  // MEMORY_UTILS_H