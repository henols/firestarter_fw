/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 */

#include "flash_intel.h"

#include "rurp_platform.h"
#include "rurp_serial_port.h"

#include "firestarter.h"
#include "logging_id.h"
#include "memory_utils.h"
#include "operation_utils.h"
#include "rurp_shield.h"
#include "rurp_pinout.h"
#include "timeout_utils.h"

void flash_intel_write_init(firestarter_handle_t* handle);
void flash_intel_erase_init(firestarter_handle_t* handle);
void flash_intel_write_execute(firestarter_handle_t* handle);
void flash_intel_erase_execute(firestarter_handle_t* handle);
void flash_intel_cleanup(firestarter_handle_t* handle);
void flash_intel_check_chip_id(firestarter_handle_t* handle);
static bool flash_intel_poll_sr(firestarter_handle_t* handle, uint16_t timeout_ms);

#define FLASH_INTEL_HV_MASK (CTRL_VPP_REGULATOR_ENABLE | CTRL_VPP_P1_ENABLE)
#define FLASH_INTEL_ID_HV_MASK (CTRL_VPP_REGULATOR_ENABLE | CTRL_VPP_A9_ENABLE)
// The identifier needs A9 at VID, 11.50 V to 13.00 V (28F010.pdf p.15, DC
// characteristics). A row without a VPP pin carries no vpp_mv, so this is the
// target the chip-ID step measures the rail against.
#define FLASH_INTEL_A9_ID_MV 12000

// Brings the program voltage up for a write or an erase. Returns true when the
// caller may continue with the rail on socket pin 1, and false when it refused.
//
// The regulator alone is asserted first and measured. Only a reading inside
// the VPP window adds the pin 1 route, so an over-voltage rail never reaches
// the socket. On a refusal both bits are cleared, because the END phase does
// not run after an init that fails.
//
// Rev 0 cannot measure the rail: the helper warns and asserts both bits
// without a reading, and skips the calibration refusal, as eprom_check_vpp
// does.
static bool flash_intel_vpp_up(firestarter_handle_t* handle) {
    LOG_DEBUG_ID_SUB(DBG_CHECK_VPP_INTEL);
    if (mem_util_refuse_missing_vpp(handle)) {
        return false;
    }
#ifdef HARDWARE_REVISION
    if (rurp_get_hardware_revision() == REVISION_0) {
        LOG_FAIL_ID(handle, MSG_WARN_REV0_VPP_UNSUPPORTED);
        handle->firestarter_set_control_register(handle, FLASH_INTEL_HV_MASK, 1);
        RURP_DELAY_MS(500);
        return true;
    }
#endif
    // Pre-flight, before the regulator is asserted: an unusable calibration
    // would read 0 mV and only raise a low-side WARNING.
    if (mem_util_refuse_bad_calibration(handle)) {
        return false;
    }
    mem_util_warn_if_uncalibrated(handle);  // see eprom_check_vpp for why
    // DAC board: regulate to the target first. Erase uses the same rail as
    // programming on this family, so one target covers both.
    if (!mem_util_vpp_regulate(handle, handle->vpp_mv)) {
        return false;
    }
    handle->firestarter_set_control_register(handle, CTRL_VPP_REGULATOR_ENABLE, 1);
    RURP_DELAY_MS(500);
    uint16_t vpp_mv = rurp_read_voltage_mv();
    LOG_DEBUG_ID_SUB_U16(DBG_CHECKING_VPP_VOLTAGE, vpp_mv);
    mem_util_check_vpp_window(handle, vpp_mv);
    if (handle->response_code == RESPONSE_CODE_ERROR) {
        handle->firestarter_set_control_register(handle, FLASH_INTEL_HV_MASK, 0);
        return false;
    }
    handle->firestarter_set_control_register(handle, CTRL_VPP_P1_ENABLE, 1);
    return true;
}

void configure_flash_intel(firestarter_handle_t* handle) {
    LOG_DEBUG_ID_SUB(DBG_CONFIGURING_INTEL_FLASH);
    handle->firestarter_operation_end = flash_intel_cleanup;
    switch (handle->cmd) {
        case CMD_WRITE:
            handle->firestarter_operation_init = flash_intel_write_init;
            handle->firestarter_operation_main = flash_intel_write_execute;
            break;
        case CMD_ERASE:
            handle->firestarter_operation_init = flash_intel_erase_init;
            handle->firestarter_operation_main = flash_intel_erase_execute;
            break;
        case CMD_CHECK_CHIP_ID:
            handle->firestarter_operation_init = NULL;
            handle->firestarter_operation_end = NULL;
            handle->firestarter_operation_main = flash_intel_check_chip_id;
            break;
    }
}

// The chip ID runs before the rail goes to pin 1: the identifier needs VPP at a
// logic level, and the ID switches its own rail off on every path. A row
// without a vpp_mv is refused first, before the ID raises A9.
void flash_intel_write_init(firestarter_handle_t* handle) {
    if (mem_util_refuse_missing_vpp(handle)) {
        return;
    }
    if (handle->chip_id > 0) {
        flash_intel_check_chip_id(handle);
        if (handle->response_code == RESPONSE_CODE_ERROR) {
            return;
        }
    }
    if (!flash_intel_vpp_up(handle)) {
        return;
    }
    if (is_flag_set(FLAG_CAN_ERASE) && !is_flag_set(FLAG_SKIP_ERASE)) {
        flash_intel_erase_execute(handle);
        if (handle->response_code == RESPONSE_CODE_ERROR) {
            handle->firestarter_set_control_register(handle, FLASH_INTEL_HV_MASK, 0);
        }
    }
}

void flash_intel_erase_init(firestarter_handle_t* handle) {
    flash_intel_vpp_up(handle);
}

void flash_intel_write_execute(firestarter_handle_t* handle) {
    for (uint32_t i = 0; i < handle->data_size; i++) {
        uint32_t address = handle->address + i;
        uint8_t data = handle->data_buffer[i];
        handle->firestarter_set_data(handle, address, 0x40);  // program setup
        handle->firestarter_set_data(handle, address, data);  // program data
        if (!flash_intel_poll_sr(handle, 150)) {
            return;
        }
    }
}

// The rail is already up: erase_init or write_init measured it first.
void flash_intel_erase_execute(firestarter_handle_t* handle) {
    handle->firestarter_set_data(handle, 0, 0x20);  // erase setup
    handle->firestarter_set_data(handle, 0, 0xD0);  // erase confirm
    if (!flash_intel_poll_sr(handle, 15000)) {
        return;
    }
    LOG_DEBUG_ID_SUB(DBG_ERASE_COMPLETE);
}

void flash_intel_cleanup(firestarter_handle_t* handle) {
    handle->firestarter_set_data(handle, 0, 0xFF);  // reset to read array mode
    handle->firestarter_set_control_register(handle, FLASH_INTEL_HV_MASK, 0);
}

// Intel status register [28F001BX, "Status Register Definitions"; the same
// layout on the 28F008SA and 28F800B5]:
//   SR.7 (0x80) write state machine ready
//   SR.5 (0x20) erase error
//   SR.4 (0x10) program error -- SR.4 and SR.5 together: command sequence error
//   SR.3 (0x08) VPP low, the operation aborted
// The error bits stay set until a Clear Status Register (0x50), so a failure
// clears them before it returns the part to read-array mode; otherwise the
// next operation would read the old error as its own.
#define INTEL_SR_READY 0x80
#define INTEL_SR_ERASE_ERROR 0x20
#define INTEL_SR_PROGRAM_ERROR 0x10
#define INTEL_SR_VPP_LOW 0x08
#define INTEL_CMD_CLEAR_STATUS 0x50
#define INTEL_CMD_READ_ARRAY 0xFF

static bool flash_intel_poll_sr(firestarter_handle_t* handle, uint16_t timeout_ms) {
    const uint32_t started_ms = (uint32_t)RURP_MILLIS();
    uint8_t msg_id = MSG_ERR_INTEL_SR_TIMEOUT;
    while (!fs_timeout_expired(started_ms, (uint32_t)timeout_ms, (uint32_t)RURP_MILLIS())) {
        rurp_watchdog_reset();  // An erase can poll for longer than the period.
        if (rurp_serial_port_host_gone()) {
            break;
        }
        uint8_t sr = handle->firestarter_get_data(handle, 0);
        if (sr & INTEL_SR_READY) {
            // VPP low first: it is the cause when it is set with the others.
            if (sr & INTEL_SR_VPP_LOW) {
                msg_id = MSG_ERR_INTEL_VPP;
            } else if ((sr & (INTEL_SR_ERASE_ERROR | INTEL_SR_PROGRAM_ERROR)) ==
                       (INTEL_SR_ERASE_ERROR | INTEL_SR_PROGRAM_ERROR)) {
                msg_id = MSG_ERR_CMD;
            } else if (sr & (INTEL_SR_ERASE_ERROR | INTEL_SR_PROGRAM_ERROR)) {
                // The catalog has one id for both: "Intel flash: program error".
                msg_id = MSG_ERR_INTEL_PROGRAM;
            } else {
                return true;
            }
            handle->firestarter_set_data(handle, 0, INTEL_CMD_CLEAR_STATUS);
            break;
        }
    }
    LOG_FAIL_ID(handle, msg_id);
    handle->firestarter_set_data(handle, 0, INTEL_CMD_READ_ARRAY);
    return false;
}

// Reads the intelligent identifier with A9 at VID, VPP at a logic level and A0
// selecting the code: 00000H gives the manufacturer, 00001H the device
// (28F010.pdf p.7 Table 2). No command is written. A part without a status
// register decodes a command only with VPP at VPPH, and with VPP low its
// command register stays at read array (28F010.pdf p.8), so a 90H write
// would read array data.
//
// The regulator is asserted alone and measured before A9 is raised, so an
// over-voltage rail never reaches the socket. The pin 1 route stays off. Rev 0
// cannot measure the rail, so it skips the measurement. A row without a
// vpp_mv measures against FLASH_INTEL_A9_ID_MV; handle->vpp_mv is restored
// before return, so a later write or erase still refuses that row.
void flash_intel_check_chip_id(firestarter_handle_t* handle) {
    LOG_DEBUG_ID_SUB(DBG_CHECK_CHIP_ID);
    bool measure = true;
#ifdef HARDWARE_REVISION
    if (rurp_get_hardware_revision() == REVISION_0) {
        measure = false;
    }
#endif
    if (measure && mem_util_refuse_bad_calibration(handle)) {
        return;
    }
    const uint16_t row_vpp_mv = handle->vpp_mv;
    if (handle->vpp_mv == 0) {
        handle->vpp_mv = FLASH_INTEL_A9_ID_MV;
    }
    bool rail_ok = mem_util_vpp_regulate(handle, handle->vpp_mv);
    if (rail_ok) {
        handle->firestarter_set_control_register(handle, CTRL_VPP_REGULATOR_ENABLE, 1);
        RURP_DELAY_MS(50);
        if (measure) {
            uint16_t vpp_mv = rurp_read_voltage_mv();
            LOG_DEBUG_ID_SUB_U16(DBG_CHECKING_VPP_VOLTAGE, vpp_mv);
            mem_util_check_vpp_window(handle, vpp_mv);
            rail_ok = handle->response_code != RESPONSE_CODE_ERROR;
        }
    }
    handle->vpp_mv = row_vpp_mv;
    if (!rail_ok) {
        handle->firestarter_set_control_register(handle, FLASH_INTEL_ID_HV_MASK, 0);
        return;
    }
    handle->firestarter_set_control_register(handle, CTRL_VPP_A9_ENABLE, 1);
    RURP_DELAY_MS(100);
    uint16_t chip_id = mem_util_read_u16_be(handle, 0x0000);
    handle->firestarter_set_control_register(handle, FLASH_INTEL_ID_HV_MASK, 0);
    mem_util_report_chip_id(handle, chip_id, is_flag_set(FLAG_FORCE));
}
