/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 */

#include "memory.h"

#include "rurp_platform.h"
#include <stdint.h>

#include "eprom.h"
#include "flash_nor_unlock.h"
#include "flash_5v_page.h"
#include "flash_intel.h"
#include "eeprom_28c.h"
#include "logging_id.h"
#include "memory_utils.h"
#include "command_frame.h"
#include "not_implemented.h"
#include "operation_utils.h"
#include "proto_constants.h"
#include "rurp_shield.h"
#include "rurp_voltage_math.h"
#include "rurp_vpp.h"
#include "rurp_pinout.h"
#include "rurp_serial_port.h"
#if RURP_STREAMED_READ
#include "rurp_serial_utils.h"
#endif
#include "sram.h"

#ifndef min
#define min(a, b) ((a) < (b) ? (a) : (b))
#endif

// AVR delayMicroseconds() accurate ceiling. See mem_util_delay_us and
// mem_util_split_delay below.
#define MEM_UTIL_DELAY_US_MAX 16383UL

void memory_read_execute(firestarter_handle_t* handle);
void memory_write_execute(firestarter_handle_t* handle);
void memory_verify_execute(firestarter_handle_t* handle);

void memory_set_control_register(firestarter_handle_t* handle, rurp_register_t bit, bool state);
bool memory_get_control_register(firestarter_handle_t* handle, rurp_register_t bit);
uint8_t memory_get_data(firestarter_handle_t* handle, uint32_t address);
void memory_set_data(firestarter_handle_t* handle, uint32_t address, uint8_t data);
static bool mem_util_vcc_is_switched(const firestarter_handle_t* handle);

void configure_memory(firestarter_handle_t* handle) {
    LOG_DEBUG_ID_SUB(DBG_CONFIGURING_MEMORY);
    handle->firestarter_operation_init = NULL;
    handle->firestarter_operation_main = NULL;
    handle->firestarter_operation_end = NULL;

    switch (handle->cmd) {
        case CMD_READ:
            handle->firestarter_operation_main = memory_read_execute;
            break;
        case CMD_WRITE:
            handle->firestarter_operation_main = memory_write_execute;
            break;
    }

    handle->firestarter_get_data = memory_get_data;
    handle->firestarter_set_data = memory_set_data;

    handle->firestarter_set_address = mem_util_set_address;

    handle->firestarter_set_control_register = memory_set_control_register;
    handle->firestarter_get_control_register = memory_get_control_register;

    // Pick the handler first. A protocol that reaches no handler is refused
    // before the bus is touched. FWH and GAL/PLD (0x11, 0x2A-0x2C) are
    // infeasible on RURP; every other unrecognised value, including 0, takes
    // the same refusal. Dispatch trusts only handle->protocol.
    void (*configure)(firestarter_handle_t*) = NULL;
    if (handle->protocol == PROTO_FLASH_INTEL) {
        configure = configure_flash_intel;
    } else if (handle->protocol == PROTO_EEPROM_PARALLEL) {
        configure = configure_eeprom28c;
    } else if (handle->protocol == PROTO_FLASH_NOR_UNLOCK) {
        configure = configure_flash_nor_unlock;
    } else if (handle->protocol == PROTO_FLASH_5V_PAGE || handle->protocol == PROTO_PHANTOM_0x35 || handle->protocol == PROTO_PHANTOM_0x39) {
        configure = configure_flash_5v_page;
    } else if (handle->protocol == PROTO_EPROM_28PIN || handle->protocol == PROTO_EPROM_32PIN || handle->protocol == PROTO_EPROM_24PIN) {
        configure = configure_eprom;
    } else if (handle->protocol == PROTO_SRAM_32PIN || handle->protocol == PROTO_SRAM_24PIN ||
               handle->protocol == PROTO_SRAM_28PIN || handle->protocol == PROTO_SRAM_32PIN_NVRAM) {
        configure = configure_sram;
    }
    if (configure == NULL) {
        configure_not_implemented(handle);
        return;
    }

    mem_util_set_read_high_mask(handle);
    if (handle->cmd == CMD_READ && handle->bus_config.read_high_needs_reg_off) {
        mem_util_wait_vpe_discharged();
    }
    // Address 0 with the static-high lines, which every access of the command
    // drives. On Rev 2.x one of them can be the VCC line of a 24-pin part.
    mem_util_set_address(handle, handle->bus_config.static_high_mask);
    if (mem_util_vcc_is_switched(handle)) {
        RURP_DELAY_MS(RURP_SWITCHED_VCC_POWER_UP_MS);
    }
    configure(handle);
}

void memory_set_control_register(firestarter_handle_t* handle, rurp_register_t bit, bool state) {
    rurp_register_t control_register = rurp_read_from_register(CONTROL_REGISTER);
    rurp_register_t data = state ? control_register | (bit) : control_register & ~(bit);
    rurp_write_to_register(CONTROL_REGISTER, data);
}

bool memory_get_control_register(firestarter_handle_t* handle, rurp_register_t bit) {
    rurp_register_t control_register = rurp_read_from_register(CONTROL_REGISTER);
    return control_register & bit;
}
rurp_register_t mem_util_calculate_lsb_register(firestarter_handle_t* handle, uint32_t address) {
    return address & 0xFF;
}

rurp_register_t mem_util_calculate_msb_register(firestarter_handle_t* handle, uint32_t address) {
    return ((address >> 8) & 0xFF);
}

#ifdef HARDWARE_REVISION
/* True on a Rev 2.0, 2.1, 2.2 or 2.3 shield: the four revisions with the same
 * control-register layout. Only these values match, not a range that could
 * take in an untested future revision. */
static bool mem_util_is_rev2_class(void) {
    return (uint8_t)(rurp_get_hardware_revision() - REVISION_2_0) <= (REVISION_2_3 - REVISION_2_0);
}
#endif

/* True when the VCC pin of the part follows a bus line: a 24-pin or 28-pin
 * part on a Rev 2.x shield. The first address write of a command then powers
 * the part up. */
static bool mem_util_vcc_is_switched(const firestarter_handle_t* handle) {
#ifdef HARDWARE_REVISION
    return handle->pins < 32 && mem_util_is_rev2_class();
#else
    (void)handle;
    return false;
#endif
}

/* The control-register bits that every address write preserves. It depends
 * only on the pin count and the hardware revision, so it is derived once per
 * command (mem_util_set_read_high_mask), not on every byte. */
static rurp_register_t mem_util_ctrl_keep_mask(const firestarter_handle_t* handle) {
    // CTRL_VPE_ENABLE, CTRL_VPP_P1_ENABLE, CTRL_VPP_A9_ENABLE and CTRL_VPP_REGULATOR_ENABLE are
    // always preserved. Every address write writes CONTROL_REGISTER on every byte, for both the
    // pulse and the verify; this mask is what carries the route bit across that write.
    rurp_register_t mask = CTRL_VPP_A9_ENABLE | CTRL_VPE_ENABLE | CTRL_VPP_P1_ENABLE | CTRL_VPP_REGULATOR_ENABLE;
    // CTRL_VPP_VPE_DROP_ENABLE selects a VPP LEVEL -- VPE dropped through the
    // resistor to ~13 V -- and nothing else. Do NOT exclude pins >= 32 from the
    // preserve: 32-pin parts with VPP on pin 1 are handled with a jumper, so
    // excluding the bit silently programs 0x08 on the UN-DROPPED rail.
    //
    // For pins < 32 the drop bit is preserved unconditionally on every revision.
    // For pins >= 32 the preserve is gated on hardware revision ALONE, and the
    // gate is necessary: on Rev 0 / Rev 1,
    // rurp_map_ctrl_reg_for_hardware_revision() maps CTRL_VPP_VPE_DROP_ENABLE and
    // CTRL_ADDRESS_LINE_16 onto the SAME physical bit, so preserving the drop bit
    // there would force physical A16 permanently high. On Rev 2-class they are
    // distinct bits and do not interfere.
    if (handle->pins < 32) {
        mask |= CTRL_VPP_VPE_DROP_ENABLE;
    }
#ifdef HARDWARE_REVISION
    // This arm reaches every 32-pin protocol on Rev 2-class (0x0E, 0x29, 0x10, 32-pin
    // flash), not just the EPROM family. None of them sets the drop bit, so the
    // preserve introduces nothing. Unknown and older hardware revisions keep the
    // conservative bit stripping.
    else if (mem_util_is_rev2_class()) {
        mask |= CTRL_VPP_VPE_DROP_ENABLE;
    }
#endif
    return mask;
}

rurp_register_t mem_util_calculate_top_address_register(firestarter_handle_t* handle, uint32_t address) {
    rurp_register_t top_address = ((uint32_t)address >> RURP_CTRL_ADDRESS_SHIFT) &(CTRL_ADDRESS_LINE_16 | CTRL_ADDRESS_LINE_17 | CTRL_ADDRESS_LINE_18 | CTRL_READ_WRITE);
    // ctrl_keep_mask (mem_util_ctrl_keep_mask) carries the VPP route bits
    // across this write.
    top_address |= rurp_read_from_register(CONTROL_REGISTER) & handle->bus_config.ctrl_keep_mask;

    if (handle->pins == 28) {
        top_address |= CTRL_ADDRESS_LINE_17;
    }
    return top_address;
}

// Applies the VPP acceptance window to a measured reading. HIGH is a refusal
// above target + max(500 mV, 3 %), downgraded to a warning by FLAG_FORCE. LOW is
// a warning below 95 % of target.
void mem_util_check_rail(firestarter_handle_t* handle, uint16_t vpp_mv, uint16_t low_mv, uint16_t high_mv,
                         uint16_t expected_mv) {
    if (vpp_mv > high_mv) {
        // HIGH stays a hard error unless FLAG_FORCE: an over-set rail damages
        // the part, where an under-set one only fails to program.
        bool force = is_flag_set(FLAG_FORCE);
        mem_util_report_voltage(handle, vpp_mv, expected_mv ? expected_mv : high_mv,
                                force ? MSG_WARN_VPP_HIGH_MV : MSG_ERR_VPP_HIGH_MV,
                                force ? RESPONSE_CODE_WARNING : RESPONSE_CODE_ERROR);
    } else if (vpp_mv < low_mv) {
        mem_util_report_voltage(handle, vpp_mv, expected_mv ? expected_mv : low_mv, MSG_WARN_VPP_LOW_MV,
                                RESPONSE_CODE_WARNING);
    }
}

void mem_util_check_vpp_window(firestarter_handle_t* handle, uint16_t vpp_mv) {
    uint32_t target = (uint32_t)handle->vpp_mv;
    uint32_t headroom = target * RURP_VPP_HIGH_HEADROOM_PCT / 100;
    if (headroom < RURP_VPP_HIGH_HEADROOM_FLOOR_MV) {
        headroom = RURP_VPP_HIGH_HEADROOM_FLOOR_MV;
    }
    mem_util_check_rail(handle, vpp_mv, (uint16_t)(target * (100 - RURP_VPP_LOW_TOLERANCE_PCT) / 100),
                        (uint16_t)(target + headroom), handle->vpp_mv);
}

/* Bench defaults: +/-100 mV, 500 ms for the whole regulation. */
#define MEM_VPP_DAC_TOLERANCE_MV 100
#define MEM_VPP_DAC_TIMEOUT_MS   500

bool mem_util_vpp_dac_active(void) {
    return rurp_vpp_control_mode() == RURP_VPP_CONTROL_DAC;
}

bool mem_util_vpp_regulate(firestarter_handle_t* handle, uint16_t target_mv) {
    if (!mem_util_vpp_dac_active()) {
        return true;
    }
    rurp_vpp_result_t result = rurp_set_vpp_target_mv(target_mv, MEM_VPP_DAC_TOLERANCE_MV, MEM_VPP_DAC_TIMEOUT_MS);
    if (result == RURP_VPP_OK) {
        return true;
    }
    // The regulator has already switched the boost off; the explicit call also
    // parks the DAC at its safe code however the seam failed.
    rurp_disable_vpp_control();
    switch (result) {
        case RURP_VPP_OUT_OF_RANGE:
            LOG_ERROR_ID(MSG_ERR_OUT_OF_RANGE);
            break;
        case RURP_VPP_TIMEOUT:
            LOG_ERROR_ID(MSG_ERR_TIMEOUT);
            break;
        case RURP_VPP_OVERVOLTAGE:
            LOG_DATA_ID_U16_U16(MSG_ERR_VPP_HIGH_MV, rurp_read_voltage_mv(), target_mv);
            break;
        default:  // manual-required, ADC, DAC and abort failures
            LOG_ERROR_ID(MSG_ERR_NOT_SUPPORTED);
            break;
    }
    handle->response_code = RESPONSE_CODE_ERROR;
    return false;
}

void mem_util_warn_if_uncalibrated(firestarter_handle_t* handle) {
#if RURP_HAS_BANDGAP_CAL
    rurp_configuration_t* cfg = rurp_get_config();
    if (cfg->bandgap_mv != (uint16_t)RURP_BANDGAP_NOMINAL_MV) {
        return;
    }
    LOG_FAIL_ID(handle, MSG_WARN_NOT_CALIBRATED);
#else
    // No calibration exists to do, so there is nothing to warn about.
    (void)handle;
#endif
}

bool mem_util_rail_measurable(firestarter_handle_t* handle) {
#ifdef HARDWARE_REVISION
    if (rurp_get_hardware_revision() == REVISION_0) {
        LOG_FAIL_ID(handle, MSG_WARN_REV0_VPP_UNSUPPORTED);
        return false;
    }
#endif
    rurp_configuration_t* cfg = rurp_get_config();
    if (rurp_calibration_is_plausible((uint32_t)cfg->r1, (uint32_t)cfg->r2,
                                      rurp_reference_mv(cfg->bandgap_mv))) {
        return true;
    }
    LOG_DATA_ID_U32_U32(MSG_WARN_CALIBRATION, cfg->r1, cfg->r2);
    handle->response_code = msg_response_code(MSG_WARN_CALIBRATION);
    return false;
}

bool mem_util_refuse_missing_vpp(firestarter_handle_t* handle) {
    if (handle->vpp_mv != 0) {
        return false;
    }
    LOG_FAIL_ID_U8(handle, MSG_ERR_BAD_COMMAND, CF_REFUSE_MISSING_FIELD);
    return true;
}

/* Shared VPP-mismatch report: [measured_mv u16 BE][expected_mv u16 BE].
 * The host formats the millivolts. */
void mem_util_report_voltage(firestarter_handle_t* handle, uint16_t measured_mv,
                              uint16_t expected_mv, uint8_t msg_id, uint8_t response_code) {
    LOG_DATA_ID_U16_U16(msg_id, measured_mv, expected_mv);
    handle->response_code = response_code;
}

/* Shared chip-ID-mismatch report:
 *   [actual_id_hi u8][actual_id_lo u8][expected_id_hi u8][expected_id_lo u8]
 *
 * Matching ids emit nothing.
 *
 * Severity is the CALLER's decision, passed as warn_only, and must stay that
 * way: eprom.cpp's standalone CMD_CHECK_CHIP_ID path refuses unconditionally,
 * independent of FLAG_FORCE, while eprom_generic_init derives warn_only from
 * it. Folding is_flag_set(FLAG_FORCE) in here would make the standalone check
 * start honouring --force, which it must not.
 *
 * The id and the response_code both derive from that one boolean, so they
 * cannot be transposed -- unlike mem_util_report_voltage, which takes them
 * separately because its under-voltage arm needs a pairing the over-voltage
 * arm does not. */
void mem_util_report_chip_id(firestarter_handle_t* handle, uint16_t actual, bool warn_only) {
    if (actual == handle->chip_id) {
        return;
    }
    LOG_DATA_ID_U16_U16(warn_only ? MSG_WARN_CHIP_ID_MISMATCH : MSG_ERR_CHIP_ID_MISMATCH, actual, handle->chip_id);
    handle->response_code = warn_only ? RESPONSE_CODE_WARNING : RESPONSE_CODE_ERROR;
}

void mem_util_split_delay(uint32_t us, uint32_t* out_ms, uint16_t* out_us) {
    if (us <= MEM_UTIL_DELAY_US_MAX) {
        *out_ms = 0;
        *out_us = (uint16_t)us;  // <= 16383, fits and is accurate
        return;
    }
    *out_ms = us / 1000UL;
    *out_us = (uint16_t)(us % 1000UL);  // <= 999, always under the ceiling
}

void mem_util_delay_us(uint32_t us) {
    uint32_t ms;
    uint16_t rem;
    mem_util_split_delay(us, &ms, &rem);
    if (ms) {
        RURP_DELAY_MS(ms);  // unsigned long -- 32-bit safe
    }
    if (rem) {
        RURP_DELAY_US(rem);
    }
}

static const char ERASE_KEEP_ALIVE_LINE[] PROGMEM = "DEBUG: Erasing\r\n";

// noinline: the three erase waits share one copy. An inlined part of it costs
// flash in each wait.
__attribute__((noinline)) void mem_util_erase_keep_alive(uint32_t now, uint32_t* last_ms) {
    if (now - *last_ms < ERASE_KEEP_ALIVE_MS) {
        return;
    }
    *last_ms = now;
    uint8_t line[sizeof(ERASE_KEEP_ALIVE_LINE) - 1];
    memcpy_P(line, ERASE_KEEP_ALIVE_LINE, sizeof(line));
    rurp_set_communication_mode();
    rurp_serial_port_write(line, sizeof(line));
    rurp_serial_port_flush();
    rurp_set_programmer_mode();
}

/* The address fast path. After a full address write, set_address_top and
 * set_address_msb hold bits 16-23 and 8-15 of the bus address (24 lines), and
 * set_address_ctrl the control register that the write left.
 * The control register takes only the address bits from 16 up
 * (mem_util_calculate_top_address_register), and the calculation is
 * idempotent for one set of top bits (top = A | (ctrl & keep) | P, so feeding
 * its result back gives the same value). So while the top bits are the same
 * and the control cache holds what the full write left, the control write is
 * skipped: the LSB is written, and the MSB when it changed or the MSB cache
 * holds another byte (a sequential read writes only the LSB, a command cycle
 * at 5555h or 2AAAh writes both).
 * mem_util_set_read_high_mask() clears the key, because the keep mask and the
 * pin count can change with each command. */
static bool set_address_valid = false;
static uint8_t set_address_top = 0;
static uint8_t set_address_msb = 0;
static rurp_register_t set_address_ctrl = 0;

// The full address write: LSB, MSB, then the control register. noinline keeps
// its register saves out of the hit path of mem_util_set_address().
static __attribute__((noinline)) void mem_util_set_address_full(firestarter_handle_t* handle, uint32_t address) {
    uint8_t lsb = mem_util_calculate_lsb_register(handle, address);
    rurp_write_to_register(LEAST_SIGNIFICANT_BYTE, lsb);

    uint8_t msb = mem_util_calculate_msb_register(handle, address);
    rurp_write_to_register(MOST_SIGNIFICANT_BYTE, msb);

    rurp_register_t top_address = mem_util_calculate_top_address_register(handle, address);
    rurp_write_to_register(CONTROL_REGISTER, top_address);

    set_address_top = (uint8_t)(address >> 16);
    set_address_msb = msb;
    set_address_ctrl = rurp_read_from_register(CONTROL_REGISTER);
    set_address_valid = true;

#ifdef DEBUG_ADDRESS
    LOG_DEBUG_ID_SUB_U8_U8_U8(DBG_TOP_MSB_LSB, (uint8_t)top_address, msb, lsb);
#endif
}

void mem_util_set_address(firestarter_handle_t* handle, uint32_t address) {
#ifdef DEBUG_ADDRESS
    LOG_DEBUG_ID_SUB_U24(DBG_ADDRESS, address);
#endif
    const uint8_t top = (uint8_t)(address >> 16);
    const uint8_t msb = (uint8_t)(address >> 8);
    if (set_address_valid && top == set_address_top &&
        rurp_read_from_register(CONTROL_REGISTER) == set_address_ctrl) {
        rurp_write_to_register(LEAST_SIGNIFICANT_BYTE, mem_util_calculate_lsb_register(handle, address));
        if (msb != set_address_msb || rurp_read_from_register(MOST_SIGNIFICANT_BYTE) != msb) {
            rurp_write_to_register(MOST_SIGNIFICANT_BYTE, msb);
            set_address_msb = msb;
        }
        return;
    }
    mem_util_set_address_full(handle, address);
}

#if RURP_STREAMED_READ
#ifdef SERIAL_ON_IO
#error "RURP_STREAMED_READ needs a board whose serial port does not share the data bus"
#endif
// Bytes read from the chip between two serial writes: one USB packet.
#define STREAM_READ_PIECE 64

// noinline: in its own function the read loop keeps handle, address and buf
// in registers across the get_data call.
static __attribute__((noinline)) void memory_read_piece(firestarter_handle_t* handle, uint32_t address, char* buf, uint16_t count) {
    for (uint16_t i = 0; i < count; i++) {
        buf[i] = (char)handle->firestarter_get_data(handle, address + i);
    }
}
#endif

// Reads one chunk, up to a whole buffer, and stops at the end of the
// operation's region. With RURP_STREAMED_READ the chunk goes out as one
// MSG_DATA_CHUNK frame while it is read: the header first, then each piece as
// soon as it is read, then the CRC. The serial port sends each piece while the
// next one is read. The frame has the same bytes as the buffered path, which
// the caller sends after this function returns.
void memory_read_execute(firestarter_handle_t* handle) {
    const uint32_t op_end = mem_util_operation_end(handle);
    if (handle->address > op_end) {
        handle->data_size = 0;
        LOG_FAIL_ID(handle, MSG_ERR_OUT_OF_RANGE);
        return;
    }
    const uint32_t remaining = op_end - handle->address;
    const uint16_t n = (uint16_t)min(remaining, (uint32_t)DATA_BUFFER_SIZE);
    handle->data_size = n;
    LOG_DEBUG_ID_SUB_U24(DBG_READING_FROM_ADDRESS, handle->address);
#if RURP_STREAMED_READ
    LOG_DATA_ID(MSG_DATA_SENDING);
    // rurp_frame_stream_begin() refuses the frame when the host reopened the
    // port during the command.
    bool ok = rurp_frame_stream_begin(MSG_DATA_CHUNK, n);
    if (ok) {
        for (uint16_t off = 0; ok && off < n; off += STREAM_READ_PIECE) {
            const uint16_t piece = n - off < STREAM_READ_PIECE ? n - off : STREAM_READ_PIECE;
            char* const dst = handle->data_buffer + off;
            memory_read_piece(handle, handle->address + off, dst, piece);
            ok = rurp_frame_stream_write((const uint8_t*)dst, piece);
        }
        rurp_frame_stream_end(ok);
    }
    if (!ok) {
        handle->response_code = RESPONSE_CODE_ERROR;
    }
#else
    for (uint16_t i = 0; i < n; i++) {
        handle->data_buffer[i] = (char)handle->firestarter_get_data(handle, handle->address + i);
    }
#endif
}

uint8_t memory_get_data(firestarter_handle_t* handle, uint32_t address) {
    /*
     * /OE stays high while the programmer drives D0-D7: the address latches
     * take their bytes from the data bus. With VPP on, a 27C part in program
     * verify drives D0-D7 when /OE is low, also with /CE high. The chip may
     * drive the bus only between rurp_chip_output() and rurp_chip_input().
     */
    rurp_chip_input();
    address = mem_util_remap_address_bus(handle, address, READ_FLAG);

    handle->firestarter_set_address(handle, address);
    rurp_set_data_input();
    rurp_chip_output();

    /*
     * Address-settling delay: time from address-set to /CE assertion.
     * Zero-ambiguity: 0 = no settling delay (explicit zero — a valid test
     * point). Knob: "read-settling-delay" JSON field -> handle->read_settling_us.
     * Read-timing cap: value already clamped at parse time (READ_TIMING_MAX_US=1000µs);
     * guard here catches any future path that bypasses the parser.
     * Note: values < 3µs are below delayMicroseconds() accuracy on 16 MHz AVR
     * (Pitfall 5) — the sweep should start at 3µs for clean step response.
     */
    if (handle->read_settling_us) {
        uint32_t settling = handle->read_settling_us > 1000UL ? 1000UL : handle->read_settling_us;
        RURP_DELAY_US(settling);
    }

    rurp_chip_enable();

    /*
     * Read-strobe pulse width: time /CE is asserted before data latch.
     * Zero-ambiguity: 0 = use firmware default 3µs (preserves current behaviour
     * when the host does not set the param). Knob: "read-strobe-us" JSON field
     * -> handle->read_strobe_us.
     * Read-timing cap: clamped at parse time; secondary guard here for safety.
     */
    uint32_t strobe = handle->read_strobe_us ? handle->read_strobe_us : (uint32_t)RURP_DEFAULT_READ_STROBE_US;
    if (strobe > 1000UL) strobe = 1000UL;   /* read-timing secondary guard */
    RURP_DELAY_US(strobe);

    uint8_t data = rurp_read_data_buffer();
    rurp_chip_disable();
    rurp_chip_input();

    return data;
}

void memory_write_execute(firestarter_handle_t* handle) {
    if (handle->data_size > DATA_BUFFER_SIZE ||
        !mem_util_range_fits(handle->address, handle->data_size,
                             mem_util_operation_end(handle))) {
        LOG_FAIL_ID(handle, MSG_ERR_OUT_OF_RANGE);
        return;
    }
    for (uint32_t i = 0; i < handle->data_size; i++) {
        handle->firestarter_set_data(handle, handle->address + i, handle->data_buffer[i]);
    }
}

void memory_set_data(firestarter_handle_t* handle, uint32_t address, uint8_t data) {
    rurp_chip_input();
    address = mem_util_remap_address_bus(handle, address, WRITE_FLAG);

    handle->firestarter_set_address(handle, address);
    rurp_write_data_buffer(data);
    RURP_DELAY_US(3);  // Needed for slower address changes like slow ROMs and "Power through address lines"
    rurp_chip_enable();
    RURP_WRITE_PULSE_MIN();  // A pulse_delay of 0 is a write pulse too.
    mem_util_delay_us(handle->pulse_delay);
    rurp_chip_disable();
}

void memory_verify_execute(firestarter_handle_t* handle) {
    if (handle->data_size > DATA_BUFFER_SIZE ||
        !mem_util_range_fits(handle->address, handle->data_size, handle->mem_size)) {
        LOG_FAIL_ID(handle, MSG_ERR_OUT_OF_RANGE);
        return;
    }
    mem_util_verify_buffer(handle, 0, handle->data_size);
}

bool mem_util_verify_buffer(firestarter_handle_t* handle, uint16_t first, uint16_t end) {
    for (uint16_t i = first; i < end; i++) {
        const uint8_t expected = (uint8_t)handle->data_buffer[i];
        const uint32_t address = handle->address + i;
        const uint8_t observed = handle->firestarter_get_data(handle, address);
        if (observed != expected) {
            mem_util_report_verify_mismatch(handle, address, expected, observed);
            return false;
        }
    }
    return true;
}

uint16_t mem_util_read_u16_be(firestarter_handle_t* handle, uint32_t address) {
    uint16_t value = handle->firestarter_get_data(handle, address) << 8;
    return value | handle->firestarter_get_data(handle, address + 1);
}

// Every high-voltage bit: the regulator, the drop resistor and each route to
// the socket.
#define MEM_UTIL_HV_ALL_OFF_MASK (EPROM_HV_ALL_OFF_MASK | CTRL_VPP_P1_ENABLE)

// noinline: the rail-up paths of the 28C and Intel flash handlers share one
// copy.
__attribute__((noinline)) bool mem_util_regulator_up(firestarter_handle_t* handle, uint16_t settle_ms, bool measure,
                                                     void (*check)(firestarter_handle_t*, uint16_t)) {
    handle->firestarter_set_control_register(handle, CTRL_VPP_REGULATOR_ENABLE, 1);
    RURP_DELAY_MS(settle_ms);
    if (measure) {
        const uint16_t vpp_mv = rurp_read_voltage_mv();
        LOG_DEBUG_ID_SUB_U16(DBG_CHECKING_VPP_VOLTAGE, vpp_mv);
        check(handle, vpp_mv);
        if (handle->response_code == RESPONSE_CODE_ERROR) {
            handle->firestarter_set_control_register(handle, MEM_UTIL_HV_ALL_OFF_MASK, 0);
            return false;
        }
    }
    return true;
}

bool mem_util_read_a9_id(firestarter_handle_t* handle, uint32_t address, bool check, uint16_t* chip_id) {
    if (!mem_util_regulator_up(handle, 50, check && mem_util_rail_measurable(handle), mem_util_check_vpp_window)) {
        return false;
    }
    handle->firestarter_set_control_register(handle, CTRL_VPP_A9_ENABLE, 1);
    RURP_DELAY_MS(100);
    *chip_id = mem_util_read_u16_be(handle, address);
    handle->firestarter_set_control_register(handle, MEM_UTIL_HV_ALL_OFF_MASK, 0);
    return true;
}

// noinline: every caller shares one copy of the frame build.
__attribute__((noinline)) void mem_util_report_verify_mismatch(firestarter_handle_t* handle, uint32_t address, uint8_t expected, uint8_t observed) {
    uint8_t _b[5] = {
        expected,
        observed,
        (uint8_t)((address >> 16) & 0xFF),
        (uint8_t)((address >> 8) & 0xFF),
        (uint8_t)(address & 0xFF),
    };
    LOG_FAIL_ID_BYTES(handle, MSG_ERR_VERIFY, _b, 5);
}

// Utility functions

/* The bus bits for the address bits above the straight-through lines, for
 * the last such bits seen, with the per-command VPP and static-high lines.
 * Sequential access changes the key only once per 2^matching_lines addresses,
 * so the line loop and its variable shifts run that rarely instead of on
 * every byte. mem_util_set_read_high_mask() sets it for key 0, once per
 * command. */
static uint32_t remap_high_key;
static uint32_t remap_high_value;

// noinline: inlined, its loop makes the per-byte hit path save and restore
// most registers on every call.
static __attribute__((noinline)) uint32_t remap_high_bits(const bus_config_t* config, uint32_t high) {
    uint32_t reorg_address = config->address_mask & high;
    if (config->address_lines[0] != 0xFF) {
        // AVR has no barrel shifter, so the source bit moves one place per line
        // instead of being shifted into place from bit 0 each time.
        uint32_t source_bit = 1UL << config->matching_lines;
        for (int i = config->matching_lines; i < ADDRESS_LINES_SIZE && config->address_lines[i] != 0xFF;
             i++, source_bit <<= 1) {
            uint32_t line_bit = (uint32_t)1 << config->address_lines[i];
            reorg_address &= ~line_bit;
            if (high & source_bit) {
                reorg_address |= line_bit;
            }
        }
    }
    // After the loop, as before the cache: a VPP or static-high line that is
    // also an address line stays high.
    return reorg_address | config->vpp_high_mask | config->static_high_mask;
}

uint32_t mem_util_remap_address_bus(const firestarter_handle_t* handle, uint32_t address, uint8_t read_write) {
    // A pointer, not a copy: this runs on every byte, and a copy of the
    // struct cost about 300 cycles per call on AVR.
    const bus_config_t* config = &handle->bus_config;
    const uint32_t high = address & ~config->straight_mask;
    if (high != remap_high_key) {
        remap_high_key = high;
        remap_high_value = remap_high_bits(config, high);
    }
    uint32_t reorg_address = (address & config->straight_mask) | remap_high_value;
    if (read_write) {
        reorg_address |= config->rw_high_mask;
    }
    // Read the register cache directly: dt_set_address() gets here without
    // configure_memory(), so the handle's control-register getter is NULL.
    if (read_write == READ_FLAG && config->read_high_mask) {
        rurp_register_t ctrl = rurp_read_from_register(CONTROL_REGISTER);
        rurp_register_t blocking = config->read_high_needs_reg_off
                                       ? CTRL_VPP_P1_ENABLE | CTRL_VPP_REGULATOR_ENABLE
                                       : CTRL_VPP_P1_ENABLE;
        if (!(ctrl & blocking)) {
            reorg_address |= config->read_high_mask;
        }
    }
    return reorg_address;
}

/* Derive the per-command bus masks the per-byte remap and the address write
 * apply, and reset the remap's cached high bits. Set once per command, so the
 * per-byte path does no variable shifts and no hardware-revision lookup.
 *
 * P1-VPP parts need that pin at VCC level during reads, so a read drives the
 * VPP line high. On Rev 2.x line 21 is also the pin-1 VPP switch, so the high
 * level is VPE: about 4.8 V while the regulator is off. read_high_needs_reg_off
 * makes the per-byte remap hold the line low while the regulator is on (the
 * chip-ID read and every read in the write path, where only the program route
 * switches VPP onto pin 1). Any other VPP line is always driven high. */
void mem_util_set_read_high_mask(firestarter_handle_t* handle) {
    bus_config_t* config = &handle->bus_config;
    uint8_t line = config->vpp_line;
    bool p1_vpp = line != 0xFF && using_p1_as_vpp(handle);
    config->read_high_mask = p1_vpp ? (uint32_t)1 << line : 0;
    config->read_high_needs_reg_off = p1_vpp && vpp_line_switches_vpp(handle);
    config->vpp_high_mask = line != 0xFF && !p1_vpp ? (uint32_t)1 << line : 0;
    config->rw_high_mask = config->rw_line != 0xFF ? (uint32_t)1 << config->rw_line : 0;
    // A frame with no address lines passes the low 16 bits straight through.
    config->straight_mask = config->address_lines[0] == 0xFF ? 0xFFFFUL
                                                             : (1UL << config->matching_lines) - 1;
    config->ctrl_keep_mask = mem_util_ctrl_keep_mask(handle);
    set_address_valid = false;
    remap_high_key = 0;
    remap_high_value = remap_high_bits(config, 0);
}

/* Wait until VPE has fallen from the last regulator-on level to the idle level,
 * so a read that switches VPE onto pin 1 never puts a programming voltage there. */
void mem_util_wait_vpe_discharged(void) {
    uint32_t elapsed = (uint32_t)RURP_MILLIS() - rurp_get_regulator_off_ms();
    if (elapsed < RURP_VPE_DISCHARGE_MS) {
        RURP_DELAY_MS(RURP_VPE_DISCHARGE_MS - elapsed);
    }
}

/* Resolve the operation end in one place and clamp invalid region ends to
 * mem_size; zero denotes a whole-device operation. */
uint32_t mem_util_operation_end(const firestarter_handle_t* handle) {
    if (handle->region_end == 0 || handle->region_end > handle->mem_size) {
        return handle->mem_size;
    }
    return handle->region_end;
}
