/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 */

#include "eprom.h"

#include "rurp_platform.h"
#include "rurp_serial_port.h"

#include "firestarter.h"
#include "eprom_params.h"
#include "eprom_rows.h"
#include "logging_id.h"
#include "memory_utils.h"
#include "rurp_shield.h"
#include "rurp_pinout.h"
#include "operation_utils.h"
#include "proto_constants.h"
#include "command_frame.h"


void eprom_erase_execute(firestarter_handle_t* handle);

void eprom_write_init(firestarter_handle_t* handle);
void eprom_write_execute(firestarter_handle_t* handle);
void eprom_check_chip_id_init(firestarter_handle_t* handle);
void eprom_check_chip_id_execute(firestarter_handle_t* handle);

uint16_t eprom_get_chip_id(firestarter_handle_t* handle);

void eprom_check_vpp(firestarter_handle_t* handle);

void eprom_internal_check_chip_id(firestarter_handle_t* handle, uint8_t error_code);
void eprom_internal_erase(firestarter_handle_t* handle);

void eprom_internal_set_control_register(firestarter_handle_t* handle, rurp_register_t bit, bool cmd);
static void (*ep_set_control_register)(struct firestarter_handle*, rurp_register_t, bool);

void eprom_generic_init(firestarter_handle_t* handle);

static_assert(FLAG_ALGORITHM_MASK == EPROM_ALGORITHM_FLAG_MASK && FLAG_ALGORITHM_SHIFT == EPROM_ALGORITHM_FLAG_SHIFT,
              "firestarter.h and eprom_rows.h must give the same algorithm field");
static_assert(EPROM_ALGORITHM_COUNT <= (EPROM_ALGORITHM_FLAG_MASK >> EPROM_ALGORITHM_FLAG_SHIFT),
              "every algorithm code must fit the flag field");

/* The datasheet programming algorithm of a 0x07 or 0x08 write
 * (EPROM_ALGORITHM_TABLE, eprom_rows.h). */
typedef struct {
    uint8_t max_pulses;           /* initial pulses per byte (X) before the limit */
    uint8_t overprogram_factor;   /* a byte that verifies after X pulses: one pulse of factor * X * width */
    uint8_t overprogram_at_limit; /* 1: at the limit one pulse of factor * max_pulses * width, then a verify */
} eprom_algorithm_t;

static const eprom_algorithm_t EPROM_ALGORITHMS[EPROM_ALGORITHM_COUNT] PROGMEM = EPROM_ALGORITHM_TABLE;

/* The algorithm code of the command flags. 0: the row default. Other
 * protocols ignore the flags. */
static uint8_t eprom_internal_algorithm_code(firestarter_handle_t* handle) {
    if (handle->protocol != PROTO_EPROM_28PIN && handle->protocol != PROTO_EPROM_32PIN) {
        return 0;
    }
    return (uint8_t)((handle->ctrl_flags & FLAG_ALGORITHM_MASK) >> FLAG_ALGORITHM_SHIFT);
}

static bool eprom_internal_margin_mode(firestarter_handle_t* handle) {
    return is_flag_set(FLAG_MARGIN_MODE) &&
           (handle->protocol == PROTO_EPROM_28PIN || handle->protocol == PROTO_EPROM_32PIN);
}

static bool eprom_internal_margin_write(firestarter_handle_t* handle) {
    return handle->cmd == CMD_WRITE && eprom_internal_margin_mode(handle);
}

/* A chip-ID mismatch stops the operation unless --force. On a part without
 * MARGIN MODE, the SET and RESET MARGIN MODE steps are program pulses, so a
 * mismatch of a margin-mode write stops it also with --force. */
static inline __attribute__((always_inline)) bool eprom_internal_chip_id_mismatch_is_error(firestarter_handle_t* handle) {
    return !is_flag_set(FLAG_FORCE) || eprom_internal_margin_write(handle);
}

void configure_eprom(firestarter_handle_t* handle) {
    LOG_DEBUG_ID_SUB(DBG_CONFIGURING_EPROM);

    // A margin-mode write runs only after it read and matched the chip ID of
    // the part (eprom_internal_chip_id_mismatch_is_error), so it is refused
    // without a chip ID.
    bool refuse = handle->chip_id == 0 && eprom_internal_margin_write(handle);

    // DAC regulation has no validated erase or chip-ID voltage unless the host
    // supplies one (FLAG_OP_VOLTAGE: vpp_mv is that operation's voltage).
    // Refuse a standalone erase or chip-ID without it, and the automatic
    // pre-erase of a write, before any handler or high-voltage bit exists.
    // --force does not override this. A write that asks for a chip-ID check
    // is refused when a mismatch would be an error: --force skips the check
    // (eprom_generic_init), but a margin-mode write cannot skip it.
    if (mem_util_vpp_dac_active()) {
        refuse = refuse ||
                 ((handle->cmd == CMD_ERASE || handle->cmd == CMD_CHECK_CHIP_ID) && !is_flag_set(FLAG_OP_VOLTAGE)) ||
                 (handle->cmd == CMD_WRITE &&
                  ((is_flag_set(FLAG_CAN_ERASE) && !is_flag_set(FLAG_SKIP_ERASE)) ||
                   (handle->chip_id > 0 && eprom_internal_chip_id_mismatch_is_error(handle))));
    }
    if (refuse) {
        handle->firestarter_operation_init = NULL;
        handle->firestarter_operation_main = NULL;
        handle->firestarter_operation_end = NULL;
        LOG_ERROR_ID(MSG_ERR_NOT_SUPPORTED);
        handle->response_code = RESPONSE_CODE_ERROR;
        return;
    }

    // Only the commands that drive high voltage get an init. A read (and the
    // host's blank check, which is a read) never routes VPP to the socket, so
    // it must not fail on a rail it does not use.
    switch (handle->cmd) {
        case CMD_WRITE:
            handle->firestarter_operation_init = eprom_write_init;
            handle->firestarter_operation_main = eprom_write_execute;
            break;
        case CMD_ERASE:
            handle->firestarter_operation_init = eprom_generic_init;
            handle->firestarter_operation_main = eprom_erase_execute;
            break;
        case CMD_CHECK_CHIP_ID:
            handle->firestarter_operation_init = eprom_check_chip_id_init;
            handle->firestarter_operation_main = eprom_check_chip_id_execute;
            break;
    }

    ep_set_control_register = handle->firestarter_set_control_register;
    handle->firestarter_set_control_register = eprom_internal_set_control_register;

    // Default pulse width when the host sends none. eprom_rows.h is generated
    // from the meta repo's eprom_rows.toml; the host's write timeout uses the
    // same values.
    if (handle->pulse_delay == 0) {
        switch (handle->protocol) {
            case PROTO_EPROM_32PIN: handle->pulse_delay = EPROM_ROW_08_FALLBACK_PULSE_US; break;
            case PROTO_EPROM_24PIN: handle->pulse_delay = EPROM_ROW_0B_FALLBACK_PULSE_US; break;
            default:                handle->pulse_delay = EPROM_ROW_07_FALLBACK_PULSE_US; break;
        }
    }

    // Both refusals below run AFTER the fallback
    // switch above resolves pulse_delay: a pulse_delay of 0 would otherwise
    // compare as "not greater than the cap" vacuously, letting an
    // unresolved default slip past the protocol check.

    // Refusal 1: an unrecognised protocol fails closed
    // here rather than falling back to &EPROM_PARAMS[0], which would route
    // 13V through the drop resistor for an unknown part.
    const eprom_params_t* row = eprom_params_for(handle->protocol);
    if (row == NULL) {
        LOG_FAIL_ID_U8(handle, MSG_ERR_PROTOCOL_NOT_IMPLEMENTED, (uint8_t)handle->protocol);
        return;
    }

    // Refusal 2: a pulse wider than EPROM_PULSE_MAX_US, or wider than this row's
    // program-energy budget, is refused pre-flight, before any high voltage is
    // enabled, and never silently clamped -- a clamped pulse no longer matches
    // what the caller asked for, and then reports as a verify failure.
    //
    // energy_cap_us > 0 is mandatory: 0 means UNCAPPED, not "cap at zero". An
    // unguarded compare refuses every 0x07/0x08 pulse -- both ship 0.
    uint32_t energy_cap_us = pgm_read_dword(&row->energy_cap_us);
    if (handle->pulse_delay > EPROM_PULSE_MAX_US ||
        (energy_cap_us > 0 && handle->pulse_delay > energy_cap_us)) {
        LOG_FAIL_ID_U32(handle, MSG_ERR_PULSE_TOO_WIDE, handle->pulse_delay);
        return;
    }

    // Refusal 3: an algorithm code that EPROM_ALGORITHM_TABLE does not have.
    if (eprom_internal_algorithm_code(handle) > EPROM_ALGORITHM_COUNT) {
        LOG_FAIL_ID_U8(handle, MSG_ERR_BAD_COMMAND, CF_REFUSE_FLAGS);
        return;
    }
}

void eprom_check_chip_id_init(firestarter_handle_t* handle) {
    eprom_check_vpp(handle);
}

void eprom_check_chip_id_execute(firestarter_handle_t* handle) {
    LOG_DEBUG_ID_SUB(DBG_CHECK_CHIP_ID);
    eprom_internal_check_chip_id(handle, RESPONSE_CODE_ERROR);
}

void eprom_erase_execute(firestarter_handle_t* handle) {
    LOG_DEBUG_ID_SUB(DBG_ERASE);
    eprom_internal_erase(handle);
}

/*
 * Wrapped so the single-exit clear covers every exit of this body.
 * eprom_internal_erase is the only write-path code that raises A9 together
 * with VPE, and each of its exits turns all high-voltage routes off. A failed
 * erase sets RESPONSE_CODE_ERROR, so the write stops before it programs.
 */
static void eprom_internal_write_init_body(firestarter_handle_t* handle) {
    eprom_generic_init(handle);
    if (handle->response_code == RESPONSE_CODE_ERROR) {
        return;
    }

    if (is_flag_set(FLAG_CAN_ERASE)) {
        if (!is_flag_set(FLAG_SKIP_ERASE)) {
            eprom_internal_erase(handle);
        } else {
            LOG_INFO_ID(MSG_INFO_SKIPPING_ERASE);
        }
    }
}

/*
 * Single-exit wrapper: whichever exit the body takes, control returns HERE,
 * and this is the only place that decides whether to clear the shared HV
 * composite. Structural, so a `return` added inside the body later cannot
 * bypass it. Conditional on RESPONSE_CODE_ERROR -- see eprom_write_execute's
 * wrapper below for why it must not be unconditional.
 */
void eprom_write_init(firestarter_handle_t* handle) {
    eprom_internal_write_init_body(handle);
    if (handle->response_code == RESPONSE_CODE_ERROR) {
        handle->firestarter_set_control_register(handle, EPROM_HV_ALL_OFF_MASK, 0);
    }
}

/*
 * The single place a per-byte program-budget failure is reported: disables the
 * VPP route, packs a 4-byte big-endian {addr_hi, addr_mid, addr_lo,
 * pulse_count} payload matching MSG_ERR_MAX_PULSES / MSG_ERR_ENERGY_CAP, emits
 * it, and sets response_code.
 */
static void eprom_internal_report_budget_failure(firestarter_handle_t* handle, uint32_t address, uint8_t pulse_count, uint8_t msg_id) {
    handle->firestarter_set_control_register(handle, EPROM_HV_ALL_OFF_MASK, 0);
    uint8_t _b[4];
    _b[0] = (uint8_t)((address >> 16) & 0xFF);
    _b[1] = (uint8_t)((address >> 8)  & 0xFF);
    _b[2] = (uint8_t)( address        & 0xFF);
    _b[3] = pulse_count;
    LOG_FAIL_ID_BYTES(handle, msg_id, _b, 4);
}

/*
 * Resolves which high-voltage route to assert for the current handle. Called
 * from both the write body and eprom_check_vpp. Declared in eprom.h (exposed,
 * not file-static) so a native test can drive it directly.
 *
 * Resolution order, exactly:
 *   1. FLAG_VPE_AS_VPP -> CTRL_VPP_REGULATOR_ENABLE. Checked FIRST because it
 *      is a human override (25V NMOS parts, the manual-pot workflow) set by
 *      no database entry, so it wins over the table with no table read. Step 4
 *      below also raises the undropped rail when handle->vpp_mv exceeds the
 *      drop path's ceiling.
 *   2. row == NULL -> EPROM_HV_ROUTE_MASK, failing closed toward the
 *      drop-resistor path -- a regulated ~13V rather than an unregulated rail.
 *   3. row->vpp_path, read ONLY via pgm_read_byte (a direct read compiles and
 *      silently returns RAM garbage on AVR): VPP_PATH_DIRECT_VPE ->
 *      CTRL_VPP_REGULATOR_ENABLE; anything else, including unrecognised
 *      values, falls through to step 4 rather than returning
 *      EPROM_HV_ROUTE_MASK outright.
 *   4. handle->vpp_mv > RURP_VPP_DROP_PATH_MAX_DELIVERABLE_MV ->
 *      CTRL_VPP_REGULATOR_ENABLE; otherwise EPROM_HV_ROUTE_MASK, failing
 *      closed toward the drop path.
 */
rurp_register_t eprom_hv_route_mask(firestarter_handle_t* handle) {
    // DAC board: the drop resistor is never used, the regulated rail is.
    if (mem_util_vpp_dac_active()) {
        return CTRL_VPP_REGULATOR_ENABLE;
    }
    if (is_flag_set(FLAG_VPE_AS_VPP)) {
        return CTRL_VPP_REGULATOR_ENABLE;
    }
    const eprom_params_t* row = eprom_params_for(handle->protocol);
    if (row == NULL) {
        return EPROM_HV_ROUTE_MASK;
    }
    if (pgm_read_byte(&row->vpp_path) == VPP_PATH_DIRECT_VPE) {
        return CTRL_VPP_REGULATOR_ENABLE;
    }
    if (handle->vpp_mv > RURP_VPP_DROP_PATH_MAX_DELIVERABLE_MV) {
        return CTRL_VPP_REGULATOR_ENABLE;
    }
    return EPROM_HV_ROUTE_MASK;
}

/* FLAG_CE_PULSE_HIGH on 0x0B: CE/PGM is low between the program pulses and
 * while VPP switches, and the program pulse takes it high. */
static bool eprom_internal_ce_pulse_high(const firestarter_handle_t* handle) {
    return handle->protocol == PROTO_EPROM_24PIN && is_flag_set(FLAG_CE_PULSE_HIGH);
}

/* /OE high for a VPP switch. /CE is high, or low for a part with
 * FLAG_CE_PULSE_HIGH: there /CE high with /OE high and VPP on is a program
 * pulse (2716.pdf p.2 Table 1, Program Inhibit row). */
static void eprom_internal_vpp_switch_lines(firestarter_handle_t* handle) {
    rurp_chip_input();
    if (eprom_internal_ce_pulse_high(handle)) {
        rurp_chip_enable();
    }
}

/* Switch the program route onto the socket and wait for VPP to settle. The
 * route switches only with /OE high and /CE in its idle state, and VPP rises
 * tVS after the switch lines are set. */
static void eprom_internal_route_up(firestarter_handle_t* handle) {
    eprom_internal_vpp_switch_lines(handle);
    RURP_DELAY_US(EPROM_VPP_CE_SETUP_US);
    handle->firestarter_set_control_register(handle, CTRL_VPE_ENABLE, 1);
    RURP_DELAY_US(EPROM_VPP_SETUP_US);
}

/* Switch the program route off the socket. The next read sets /CE low tVR
 * after VPP fell. */
static void eprom_internal_route_down(firestarter_handle_t* handle) {
    eprom_internal_vpp_switch_lines(handle);
    handle->firestarter_set_control_register(handle, CTRL_VPE_ENABLE, 0);
    RURP_DELAY_US(EPROM_VPP_RECOVERY_US);
}

/*
 * SET (set == true) or RESET MARGIN MODE: VID on A9, A8 high, VPP on the VPP
 * pin, then one /CE pulse with A10 high (SET) or low (RESET). M27C512 p.14
 * Table 12 and p.15 Figure 8, M27C801 p.7 Table 10 and p.8 Figure 6. The rail
 * is up (regulator and route mask on). The sequence ends with VPP and A9 off.
 */
static void eprom_internal_margin_step(firestarter_handle_t* handle, bool set) {
    rurp_chip_input();
    // A9 gets the rail before VPP (tA9HVPH), so VPP comes down first.
    handle->firestarter_set_control_register(handle, CTRL_VPE_ENABLE, 0);
    uint32_t address = (1UL << 8) | (set ? (1UL << 10) : 0);
    handle->firestarter_set_address(handle, mem_util_remap_address_bus(handle, address, WRITE_FLAG));
    RURP_DELAY_US(EPROM_MARGIN_STEP_US);
    handle->firestarter_set_control_register(handle, CTRL_VPP_A9_ENABLE, 1);
    RURP_DELAY_US(EPROM_MARGIN_STEP_US);
    eprom_internal_route_up(handle);
    rurp_chip_enable();
    mem_util_delay_us(handle->pulse_delay);
    rurp_chip_disable();
    RURP_DELAY_US(EPROM_MARGIN_STEP_US);
    handle->firestarter_set_control_register(handle, CTRL_VPE_ENABLE, 0);
    RURP_DELAY_US(EPROM_MARGIN_STEP_US);
    handle->firestarter_set_control_register(handle, CTRL_VPP_A9_ENABLE, 0);
}

/* The program pulse of a part with FLAG_CE_PULSE_HIGH: the address and the
 * data with /OE high and /CE low (Program Inhibit), then /CE high for the
 * pulse width and low again. 2716.pdf p.2 Table 1 and p.6 A.C. Programming:
 * tAS, tDS and tOES 2 us before the pulse. */
static void __attribute__((noinline)) eprom_internal_ce_high_pulse(firestarter_handle_t* handle, uint32_t address,
                                                                   uint8_t data) {
    rurp_chip_input();
    rurp_chip_enable();
    handle->firestarter_set_address(handle, mem_util_remap_address_bus(handle, address, WRITE_FLAG));
    rurp_write_data_buffer(data);
    RURP_DELAY_US(3);  // tAS, tDS and tOES
    rurp_chip_disable();
    mem_util_delay_us(handle->pulse_delay);
    rurp_chip_enable();
}

/* The program pulse of the block: /CE low (memory_set_data), or CE/PGM high
 * with FLAG_CE_PULSE_HIGH. */
typedef void (*eprom_pulse_fn)(firestarter_handle_t*, uint32_t, uint8_t);

static eprom_pulse_fn eprom_internal_pulse_fn(firestarter_handle_t* handle) {
    return eprom_internal_ce_pulse_high(handle) ? eprom_internal_ce_high_pulse : handle->firestarter_set_data;
}

/* One program pulse of `data` at `address`, then the data and address hold
 * tDH before the next latch write changes the data bus. */
static inline __attribute__((always_inline)) void eprom_internal_program_pulse(firestarter_handle_t* handle, eprom_pulse_fn pulse,
                                                                               uint32_t address, uint8_t data) {
    pulse(handle, address, data);
    RURP_DELAY_US(EPROM_DATA_HOLD_US);
}

/* The overprogram pulse of a byte that verified after X pulses: one pulse
 * of `multiple` (factor * X) times the pulse width. The route goes up for it
 * if it is down (vpp_on false) and comes down after it. The next read of the
 * part comes EPROM_PULSE_TO_VERIFY_US after the pulse. */
static void __attribute__((noinline)) eprom_internal_overprogram(firestarter_handle_t* handle, uint32_t address,
                                                                 uint8_t data, uint16_t multiple, bool vpp_on) {
    rurp_watchdog_reset();
    if (!vpp_on) {
        eprom_internal_route_up(handle);
    }
    const uint32_t org_delay = handle->pulse_delay;
    handle->pulse_delay = org_delay * multiple;
    // Only 0x07 and 0x08 have an algorithm code, and FLAG_CE_PULSE_HIGH is a
    // 0x0B flag, so an overprogram pulse is always /CE low.
    eprom_internal_program_pulse(handle, handle->firestarter_set_data, address, data);
    handle->pulse_delay = org_delay;
    RURP_DELAY_US(EPROM_PULSE_TO_VERIFY_US);
    if (!vpp_on) {
        RURP_DELAY_US(EPROM_VPP_HOLD_US);
        eprom_internal_route_down(handle);
    }
}

/* The public write wrapper owns high-voltage shutdown, including early
 * exits from this internal body. */
static void eprom_internal_write_execute_body(firestarter_handle_t* handle) {
    const eprom_params_t* row = eprom_params_for(handle->protocol);
    if (row == NULL) {
        // configure_eprom already refuses an unknown protocol, so this is
        // unreachable. It fails closed before any route is asserted.
        LOG_FAIL_ID_U8(handle, MSG_ERR_PROTOCOL_NOT_IMPLEMENTED, (uint8_t)handle->protocol);
        return;
    }
    // Select the program-voltage route once per block using the protocol.
    if (handle->firestarter_get_control_register(handle, CTRL_VPP_REGULATOR_ENABLE) == 0) {
        // DAC board: re-verify the target every time the route comes back up.
        if (!mem_util_vpp_regulate(handle, handle->vpp_mv)) {
            return;
        }
        handle->firestarter_set_control_register(handle, eprom_hv_route_mask(handle), 1);
        RURP_DELAY_MS(500);  // settle stays amortised once per block
    }

    // Do NOT add a pins>=32 clear here. mem_util_calculate_top_address_register's
    // revision-gated preserve mask lets CTRL_VPP_VPE_DROP_ENABLE survive a 32-pin
    // block's set_address() on Rev 2-class hardware; an explicit clear would strip
    // the very bit asserted above, on every revision.

    uint32_t energy_cap_us      = pgm_read_dword(&row->energy_cap_us);
    uint8_t  max_pulses         = pgm_read_byte(&row->max_pulses);
    uint8_t  overprogram_factor = 0;
    // The pulse passes allowed: max_pulses, plus the overprogram pass at the
    // limit of an algorithm with overprogram_at_limit.
    uint8_t  pass_limit = max_pulses;
    const uint8_t algorithm = eprom_internal_algorithm_code(handle);
    if (algorithm) {
        const eprom_algorithm_t* a = &EPROM_ALGORITHMS[algorithm - 1];
        max_pulses = pgm_read_byte(&a->max_pulses);
        overprogram_factor = pgm_read_byte(&a->overprogram_factor);
        pass_limit = max_pulses + pgm_read_byte(&a->overprogram_at_limit);
    }
    uint8_t  verify_mode        = pgm_read_byte(&row->verify_mode);
    uint32_t org_delay = handle->pulse_delay;
    // A 28- or 32-pin part with its own VPP pin verifies with /PGM high and VPP
    // still at the program level (Program Verify row of the mode table). A part
    // whose VPP pin is also /OE verifies with /OE low, so its route comes down
    // for every verify read.
    const bool vpp_in_verify =
        (handle->protocol == PROTO_EPROM_28PIN || handle->protocol == PROTO_EPROM_32PIN) && using_p1_as_vpp(handle);
    // On Rev 2.x the VPP bus line of a 32-pin part is the pin-1 VPP switch. With
    // the regulator on, a read cannot drive that line to VCC level, so pin 1
    // would be at 0 V. Every read of the program loop then runs with the
    // program route up (Program Verify row of the mode table).
    const bool reads_need_route = vpp_in_verify && handle->bus_config.read_high_needs_reg_off;
    bool vpp_on = false;
    // MARGIN MODE is set once per block, before its first program pulse, and
    // reset after its last. A block with no byte to program sends neither.
    const bool margin_mode = eprom_internal_margin_mode(handle);
    const eprom_pulse_fn pulse = eprom_internal_pulse_fn(handle);
    bool margin_set = false;
    // Per-byte progress state is absent on UART-shared Uno targets.
#ifndef SERIAL_ON_IO
    uint32_t last_emit_ms = RURP_MILLIS();
    // Progress uses the operation's exclusive end, not necessarily chip size.
    const uint32_t op_end = mem_util_operation_end(handle);
#endif

    /*
     * PASS-BATCHED program loop: a scan pass and a pulse pass, alternating.
     *   SCAN: read every byte still short of its target and flag it in
     *         `pending`. This read is also the post-pulse verify for the
     *         previous pass, so the read count per byte is unchanged.
     *   PULSE: strobe every flagged byte at org_delay.
     *
     * The batching is the point: asserting the route per BYTE costs 1100 us of
     * settle each time -- 1531 us/byte, ~106 s for a 64 KiB device, measured. One
     * settle per block instead of 1024 of them.
     *
     * Pulse and verify invariants:
     *   - A 0xFF target is never read and never pulsed; an already-matching byte
     *     is read once and never pulsed.
     *   - The pulse width of a pulse pass is org_delay, never grown. The one
     *     exception is the pass after max_pulses of an algorithm with
     *     overprogram_at_limit: its width is factor * max_pulses * org_delay,
     *     and the scan after it is the last verify.
     *   - The overprogram pulse of a datasheet algorithm (the flags) is one
     *     pulse of factor * X * org_delay right after the verify that
     *     converges the byte (X = `pulses` <= max_pulses).
     *   - `pulses` is the per-BYTE count, not a pass counter: every flagged byte
     *     is strobed exactly once per pulse pass.
     *   - max_pulses / energy_cap_us are tested only AFTER a failed verify and
     *     after the converged-early break, so a byte converging on its last
     *     permitted pulse still succeeds.
     *   - `pending` is deliberately NOT cleared between passes, so the scan can
     *     distinguish "was flagged, now matches" (converged this pass, cleared
     *     so the next pass skips it) from "never flagged" (matched all along).
     *
     * The route is held up for the whole pulse pass, so every strobe after the
     * first sees a settled rail. With vpp_in_verify the route goes up at the
     * first pulse pass of a group and comes down when the group is at target,
     * so each verify read sees VPP at the program level. Otherwise it comes
     * down after every pulse pass, so OE/VPP is fully down for each verify read.
     * With reads_need_route the route goes up before the first read of the
     * block and stays up through every group. The final verify pass always
     * reads with the route down.
     *
     * GROUPS. The loop runs over one EPROM_PROGRAM_GROUP of the block at a time,
     * each group with its own passes, pulse count and energy total. Every count
     * above is per byte, so grouping changes none of them; it adds one route
     * settle per pass for each group after the first. `pending` is a stack
     * bitmask of EPROM_PROGRAM_GROUP/8 bytes, so the stack cost does not grow
     * with DATA_BUFFER_SIZE. No static RAM.
     */
    static_assert(EPROM_PROGRAM_GROUP > 0 && EPROM_PROGRAM_GROUP % 8 == 0,
                  "EPROM_PROGRAM_GROUP must be a positive multiple of 8");
    const uint16_t block_len = (uint16_t)handle->data_size;
    uint8_t pending[EPROM_PROGRAM_GROUP / 8];
    for (uint16_t base = 0; base < block_len; base += EPROM_PROGRAM_GROUP) {
        const uint16_t group_len = (uint16_t)(block_len - base) < EPROM_PROGRAM_GROUP
                                       ? (uint16_t)(block_len - base)
                                       : (uint16_t)EPROM_PROGRAM_GROUP;
        memset(pending, 0, sizeof(pending));
        uint8_t pulses = 0;
        uint32_t accumulated = 0;

        for (;;) {
            uint16_t remaining = 0;
            uint32_t first_bad = handle->address + base;
            for (uint16_t i = 0; i < group_len; i++) {
                const uint8_t mask = (uint8_t)(1u << (i & 7));
                const bool was_pending = (pending[i >> 3] & mask) != 0;
                // After the first pass (pulses != 0), re-read ONLY the bytes the previous
                // pulse pass actually strobed. This is what keeps the per-byte
                // read count identical to the per-byte loop this replaces
                // (1 skip-check read + one verify read per pulse + the final
                // pass): a converged or never-flagged byte is never read again.
                if (pulses && !was_pending) {
                    continue;
                }
                uint8_t expected = (uint8_t)handle->data_buffer[base + i];

            /*
             * Intra-block write progress. Compiled in on leonardo and native ONLY.
             *
             * On uno/uno328pb the whole loop runs inside one programmer-mode window, and
             * rurp_set_programmer_mode() tears the UART down for its duration. The Uno's
             * rurp_log_id() override defers rather than emits while com_mode is false,
             * into a 4-slot buffer; a 5th deferred frame is silently DROPPED. That
             * dropped slot would be one a subsequent MSG_ERR_MAX_PULSES frame needs,
             * turning a program FAILURE into a host transport timeout. Hence a
             * COMPILE-time guard, not a runtime one -- this site has no handle->cmd it
             * could test.
             *
             * Payload is (absolute chip address, op_end), where op_end is the
             * operation's end -- equal to mem_size for a whole-device operation
             * and to the region end for a bounded one. The second field denotes the
             * operation's range end, not necessarily the device size.
             *
             * Placed BEFORE the skips below so the cadence is independent of how many
             * bytes are skipped. The unsigned-difference form means a millis() rollover
             * cannot stall it.
             */
#ifndef SERIAL_ON_IO
            // Gated on `first_pass`: the scan pass restarts at i == 0 every pass, so
            // emitting from a later pass would send a LOWER address than one already sent
            // and the host's write bar would visibly rewind. The first pass walks the
            // block in ascending order exactly once, which is the monotonicity the host
            // relies on.
            if (pulses == 0 &&
                (uint32_t)(RURP_MILLIS() - last_emit_ms) >= EPROM_PROGRESS_EMIT_INTERVAL_MS) {
                last_emit_ms = RURP_MILLIS();
                LOG_DATA_ID_U32_U32(MSG_DATA_PROGRESS, handle->address + base + i, op_end);
            }
#endif
                // Skips, before any pulse. 0xFF checked first, without a
                // read: an already-erased target never needs a pulse on a UV
                // EPROM (erased state is all-ones; programming only clears bits).
                if (expected == 0xFF) {
                    continue;
                }
                const uint32_t addr = handle->address + base + i;
                if (reads_need_route && !vpp_on) {
                    eprom_internal_route_up(handle);
                    vpp_on = true;
                }
                if (handle->firestarter_get_data(handle, addr) == expected) {
                    if (was_pending) {
                        // Converged on this pass, after exactly `pulses` pulses.
                        pending[i >> 3] &= (uint8_t)~mask;
                        // The overprogram pulse of the algorithm: factor * X
                        // times the pulse width, with no verify after it. The
                        // final verify pass reads the byte.
                        if (overprogram_factor && pulses <= max_pulses) {
                            eprom_internal_overprogram(handle, addr, expected,
                                                       (uint16_t)overprogram_factor * pulses, vpp_on);
                        }
                    }
                    continue;
                }
                if (!was_pending) {
                    pending[i >> 3] |= mask;
                }
                if (!remaining) {
                    first_bad = addr;
                }
                remaining++;
            }
            if (!remaining) {
                if (vpp_on && !reads_need_route) {
                    eprom_internal_route_down(handle);
                    vpp_on = false;
                }
                break;  // whole group at target
            }
            // Budgets are checked only AFTER a failed verify (the scan above),
            // so a byte that converges on its last permitted pulse succeeds
            // instead of failing at the boundary.
            if (pulses >= pass_limit) {
                eprom_internal_report_budget_failure(handle, first_bad, pulses, MSG_ERR_MAX_PULSES);
                return;
            }
            // energy_cap_us == 0 means UNCAPPED (eprom_params.h) -- without
            // this guard, 0x07/0x08 (both ship energy_cap_us == 0) would
            // abort after their very first pulse.
            if (energy_cap_us && accumulated >= energy_cap_us) {
                eprom_internal_report_budget_failure(handle, first_bad, pulses, MSG_ERR_ENERGY_CAP);
                return;
            }

            // PULSE pass. The route assert is required: without it the program pulse
            // fires with the 12 V rail generated but never switched onto the part, so
            // no cell changes and every byte exhausts max_pulses. The route switches
            // only with /OE and /CE high.
            if (margin_mode && !margin_set) {
                eprom_internal_margin_step(handle, true);
                margin_set = true;
                vpp_on = false;
            }
            if (!vpp_on) {
                eprom_internal_route_up(handle);
                vpp_on = vpp_in_verify;
            }
            // The pass after max_pulses (overprogram_at_limit only): each byte
            // that did not verify gets one pulse of factor * max_pulses times
            // the pulse width. The scan after it is the last verify.
            if (pulses == max_pulses) {
                handle->pulse_delay = org_delay * ((uint16_t)overprogram_factor * max_pulses);
            }
            for (uint16_t i = 0; i < group_len; i++) {
                // A pass over a full group at a wide pulse runs far past the
                // watchdog period.
                rurp_watchdog_reset();
                if (rurp_serial_port_host_gone()) {
                    // The host closed the port. No frame: nobody reads it.
                    // The single-exit wrapper turns all HV routes off. The
                    // next frame sets pulse_delay again.
                    handle->response_code = RESPONSE_CODE_ERROR;
                    return;
                }
                if (pending[i >> 3] & (uint8_t)(1u << (i & 7))) {
                    eprom_internal_program_pulse(handle, pulse, handle->address + base + i,
                                                 (uint8_t)handle->data_buffer[base + i]);
                }
            }
            handle->pulse_delay = org_delay;
            // The next read (the verify scan) comes tOES after the last pulse.
            RURP_DELAY_US(EPROM_PULSE_TO_VERIFY_US);
            if (!vpp_on) {
                RURP_DELAY_US(EPROM_VPP_HOLD_US);
                eprom_internal_route_down(handle);
            }
            pulses++;
            accumulated += org_delay;  // pulse widths only
        }
    }

    // RESET MARGIN MODE after the last pulse and before the final read. An
    // error exit above skips it (FAIL exit of the flowchart); the wrapper turns
    // all high voltage off.
    if (margin_set) {
        eprom_internal_margin_step(handle, false);
        vpp_on = false;
    }

    // verify_mode: 0x07/0x08 ship VERIFY_PER_PULSE_PLUS_FINAL -- one more
    // full-block read-and-compare pass through memory_verify_execute. 0x0B
    // ships VERIFY_PER_PULSE -- no final pass. FLAG_SKIP_FINAL_VERIFY drops
    // the pass when the host reads the region back itself (write --verify).
    if (verify_mode == VERIFY_PER_PULSE_PLUS_FINAL && !is_flag_set(FLAG_SKIP_FINAL_VERIFY)) {
        // The final compare reads with VPP at VCC level. On Rev 2.x a 32-pin
        // part gets VCC level on pin 1 only through the idle VPE rail, so the
        // regulator goes off and VPE discharges first. The next block then
        // asserts the route and settles again.
        if (reads_need_route) {
            rurp_chip_input();
            handle->firestarter_set_control_register(handle, EPROM_HV_ALL_OFF_MASK, 0);
            vpp_on = false;
            mem_util_wait_vpe_discharged();
        }
        memory_verify_execute(handle);
    }
    if (vpp_on) {
        eprom_internal_route_down(handle);
    }
}

/*
 * Single-exit wrapper. Whichever of the body's four error exits is taken (row
 * NULL, MAX_PULSES, ENERGY_CAP, VERIFY) or the success fall-through, control
 * returns HERE, and this is the ONLY place deciding whether to clear the
 * shared composite -- structural, so a later `return` inside the body cannot
 * bypass it.
 *
 * Conditional on RESPONSE_CODE_ERROR, NOT unconditional. An unconditional
 * disable re-arms the once-per-block guard above and re-pays RURP_DELAY_MS(500) on the
 * next block too -- roughly 64 s added to a 64 K Uno write. A successful block
 * must leave the route asserted, except where the final verify needs the
 * regulator off (reads_need_route).
 *
 * The operation-level disable is command_done(), which zeroes CONTROL_REGISTER
 * on every command exit regardless.
 */
void eprom_write_execute(firestarter_handle_t* handle) {
    eprom_internal_write_execute_body(handle);
    if (handle->response_code == RESPONSE_CODE_ERROR) {
        handle->firestarter_set_control_register(handle, EPROM_HV_ALL_OFF_MASK, 0);
    }
}


uint16_t eprom_get_chip_id(firestarter_handle_t* handle) {
    LOG_DEBUG_ID_SUB(DBG_GET_CHIP_ID);
    handle->firestarter_set_control_register(handle, CTRL_VPP_REGULATOR_ENABLE, 1);
    RURP_DELAY_MS(50);

    handle->firestarter_set_control_register(handle, CTRL_VPP_A9_ENABLE, 1);
    RURP_DELAY_MS(100);
    uint16_t chip_id = mem_util_read_u16_be(handle, 0x0000);
    handle->firestarter_set_control_register(handle, EPROM_HV_ALL_OFF_MASK, 0);
    return chip_id;
}

void eprom_check_vpp(firestarter_handle_t* handle) {
    LOG_DEBUG_ID_SUB(DBG_CHECK_VPP);
    if (mem_util_refuse_missing_vpp(handle)) {
        return;
    }
    // Rev 0 or an unusable calibration: the write runs without the check.
    if (!mem_util_rail_measurable(handle)) {
        return;
    }

    // The verdict below is only as good as the instrument. On a board that
    // has never been calibrated the reading carries the full per-die bandgap
    // spread, up to 10 %, against a window of 3-5 % -- so say so rather than
    // present the verdict as if it meant something.
    mem_util_warn_if_uncalibrated(handle);

    // DAC board: regulate to the target before any route is asserted.
    if (!mem_util_vpp_regulate(handle, handle->vpp_mv)) {
        return;
    }

    // Route selection via eprom_hv_route_mask, as in the write body.
    handle->firestarter_set_control_register(handle, eprom_hv_route_mask(handle), 1);

    RURP_DELAY_MS(100);
    uint16_t vpp_mv = rurp_read_voltage_mv();
    LOG_DEBUG_ID_SUB_U16(DBG_CHECKING_VPP_VOLTAGE, vpp_mv);
    if (eprom_internal_margin_write(handle)) {
        // MARGIN MODE puts the rail on A9 too, so the limit is the VID maximum
        // (EPROM_MARGIN_RAIL_MV). Above it is an error, a warning with
        // FLAG_FORCE. Below the VPP minimum is a warning.
        if (vpp_mv > EPROM_MARGIN_RAIL_MV) {
            bool force = is_flag_set(FLAG_FORCE);
            mem_util_report_voltage(handle, vpp_mv, EPROM_MARGIN_RAIL_MV,
                                    force ? MSG_WARN_VPP_HIGH_MV : MSG_ERR_VPP_HIGH_MV,
                                    force ? RESPONSE_CODE_WARNING : RESPONSE_CODE_ERROR);
        } else if (vpp_mv < EPROM_MARGIN_RAIL_MV) {
            mem_util_report_voltage(handle, vpp_mv, EPROM_MARGIN_RAIL_MV, MSG_WARN_VPP_LOW_MV,
                                    RESPONSE_CODE_WARNING);
        }
    } else {
        mem_util_check_vpp_window(handle, vpp_mv);
    }
    handle->firestarter_set_control_register(handle, EPROM_HV_ALL_OFF_MASK, 0);
}

/*
 * One erase pulse (Erase Mode row: W27C512 p.2, W27C020 p.2). VPE is on A9
 * and on the VPP pin, all address pins are low and the data pins are high.
 * Address 0 also holds /PGM low on a row with a /PGM line. Each latch write
 * puts its byte on the data bus, so the data bus is driven to FFh after the
 * last latch write, and the pulse is on /CE: no latch changes while /CE is
 * low.
 */
static void eprom_internal_erase_pulse(firestarter_handle_t* handle) {
    rurp_chip_input();
    handle->firestarter_set_address(handle, 0x0000);
    handle->firestarter_set_control_register(handle, CTRL_VPP_A9_ENABLE | CTRL_VPE_ENABLE, 1);
    RURP_DELAY_MS(100);
    rurp_write_data_buffer(0xFF);
    RURP_DELAY_US(EPROM_ERASE_DATA_SETUP_US);
    rurp_chip_enable();
    /* The ERASE pulse width, not the per-byte program width the host sends: the
     * program width is far below the erase pulse minimum and only partially
     * erases the part. include/eprom.h's EPROM_ERASE_PULSE_US has the bounds.
     * Routed through mem_util_delay_us because 100000 us is far over the AVR
     * delayMicroseconds ceiling. */
    mem_util_delay_us(EPROM_ERASE_PULSE_US);
    rurp_chip_disable();
    // Address and data stay unchanged for the hold time after the pulse.
    RURP_DELAY_US(EPROM_VPP_HOLD_US);
}

/*
 * Erase verify of every byte, from address 0. Returns the first address that
 * does not read FFh, or mem_size when all bytes are erased.
 */
static uint32_t eprom_internal_erase_verify(firestarter_handle_t* handle, uint32_t* keep_alive_ms) {
    for (uint32_t addr = 0; addr < handle->mem_size; addr++) {
        if ((addr & 0xFF) == 0) {
            rurp_watchdog_reset();
            mem_util_erase_keep_alive((uint32_t)RURP_MILLIS(), keep_alive_ms);
        }
        if (handle->firestarter_get_data(handle, addr) != 0xFF) {
            return addr;
        }
    }
    return handle->mem_size;
}

/*
 * Smart Erase (W27C512 p.12, W27C020 p.11): an erase pulse, then an erase
 * verify of every byte. A failed verify gives one more pulse, up to
 * EPROM_MAX_ERASE_PULSES. Every exit turns all high-voltage routes off: the
 * budget report does it before it returns.
 */
void eprom_internal_erase(firestarter_handle_t* handle) {
    LOG_DEBUG_ID_SUB(DBG_INTERNAL_ERASE);
    rurp_chip_input();
    handle->firestarter_set_control_register(handle, CTRL_VPP_REGULATOR_ENABLE, 1);  // Enable regulator without dropping resistor
    RURP_DELAY_MS(100);
    // Erase Verify row: a part with its own VPP pin reads with VPP still at
    // VPE and A9 at logic level (W27C020 p.2). A part with VPP on /OE reads
    // with /OE low, so VPE comes off it too (W27C512 p.2).
    const rurp_register_t verify_off =
        using_p1_as_vpp(handle) ? CTRL_VPP_A9_ENABLE : (CTRL_VPP_A9_ENABLE | CTRL_VPE_ENABLE);
    uint8_t pulses = 0;
    uint32_t keep_alive_ms = RURP_MILLIS();
    for (;;) {
        eprom_internal_erase_pulse(handle);
        pulses++;
        handle->firestarter_set_control_register(handle, verify_off, 0);
        RURP_DELAY_US(EPROM_VPP_SETUP_US);
        const uint32_t first_bad = eprom_internal_erase_verify(handle, &keep_alive_ms);
        if (first_bad >= handle->mem_size) {
            break;
        }
        if (pulses >= EPROM_MAX_ERASE_PULSES) {
            eprom_internal_report_budget_failure(handle, first_bad, pulses, MSG_ERR_MAX_PULSES);
            return;
        }
    }
    handle->firestarter_set_control_register(handle, EPROM_HV_ALL_OFF_MASK, 0);
}

void eprom_generic_init(firestarter_handle_t* handle) {
    eprom_check_vpp(handle);
    if (handle->response_code == RESPONSE_CODE_ERROR) {
        return;
    }
    // The chip-ID read needs a voltage a DAC board does not regulate; configure_eprom
    // let this write through only under --force, so the check is skipped.
    if (handle->chip_id > 0 && !mem_util_vpp_dac_active()) {
        eprom_internal_check_chip_id(handle, eprom_internal_chip_id_mismatch_is_error(handle) ? RESPONSE_CODE_ERROR
                                                                                              : RESPONSE_CODE_WARNING);
    }
}

// error_code stays a PARAMETER: the two callers disagree on policy by design.
// The standalone CMD_CHECK_CHIP_ID entry passes RESPONSE_CODE_ERROR
// unconditionally so it refuses regardless of --force, while eprom_generic_init
// passes a FLAG_FORCE-derived value. Do not fold the flag test inward.
void eprom_internal_check_chip_id(firestarter_handle_t* handle, uint8_t error_code) {
    LOG_DEBUG_ID_SUB(DBG_CHECK_CHIP_ID);
    uint16_t chip_id = eprom_get_chip_id(handle);
    mem_util_report_chip_id(handle, chip_id, error_code == RESPONSE_CODE_WARNING);
}
// Use this function to set the control register and flip CTRL_VPE_ENABLE bit to CTRL_VPE_ENABLE or CTRL_VPP_P1_ENABLE
void eprom_internal_set_control_register(firestarter_handle_t* handle, rurp_register_t bit, bool state) {
    if (bit & CTRL_VPE_ENABLE && using_p1_as_vpp(handle)) {
        bit &= ~CTRL_VPE_ENABLE;
        bit |= CTRL_VPP_P1_ENABLE;
    }
    ep_set_control_register(handle, bit, state);
}
