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

// CTRL_VPE_ENABLE puts the rail on /OE for the boot block. It is in the mask,
// so the cleanup and each refusal also take the rail off /OE.
#define FLASH_INTEL_HV_MASK (CTRL_VPP_REGULATOR_ENABLE | CTRL_VPP_P1_ENABLE | CTRL_VPE_ENABLE)
// The identifier needs A9 at VID, 11.50 V to 13.00 V (28F010.pdf p.15, DC
// characteristics). A row without a VPP pin carries no vpp_mv, so this is the
// target the chip-ID step measures the rail against.
#define FLASH_INTEL_A9_ID_MV 12000

// The 28F001BX block map (28F001BX.pdf p.11 Figures 6 and 7): an 8 KB boot
// block, two 4 KB parameter blocks and the main block. FLAG_TOP_BOOT puts the
// boot block at the top, FLAG_BOTTOM_BOOT at the bottom.
#define FLASH_INTEL_BOOT_UNITS 2
#define FLASH_INTEL_PARAMETER_BLOCKS 2
#define FLASH_INTEL_MAP_UNITS (FLASH_INTEL_BOOT_UNITS + FLASH_INTEL_PARAMETER_BLOCKS)
// OE# at VHH at least 480 ns before the Program or Erase Setup command, and at
// least 480 ns after the confirm (28F001BX.pdf p.18, 8.1.1).
#define FLASH_INTEL_VHH_HOLD_US 1

// Brings the program voltage up for a write or an erase. Returns true when the
// caller may continue with the rail on socket pin 1, and false when it refused.
//
// The regulator alone is asserted first and measured. Only a reading inside
// the VPP window adds the pin 1 route, so an over-voltage rail never reaches
// the socket. On a refusal both bits are cleared, because the END phase does
// not run after an init that fails.
//
// When the rail cannot be measured (Rev 0, or an unusable calibration), the
// helper warns and asserts both bits without a reading.
static bool flash_intel_vpp_up(firestarter_handle_t* handle) {
    LOG_DEBUG_ID_SUB(DBG_CHECK_VPP_INTEL);
    if (mem_util_refuse_missing_vpp(handle)) {
        return false;
    }
    if (!mem_util_rail_measurable(handle)) {
        handle->firestarter_set_control_register(handle, FLASH_INTEL_HV_MASK, 1);
        RURP_DELAY_MS(500);
        return true;
    }
    mem_util_warn_if_uncalibrated(handle);  // see eprom_check_vpp for why
    // DAC board: regulate to the target first. Erase uses the same rail as
    // programming on this family, so one target covers both.
    if (!mem_util_vpp_regulate(handle, handle->vpp_mv)) {
        return false;
    }
    if (!mem_util_regulator_up(handle, 500, true, mem_util_check_vpp_window)) {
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

// The block map counts in 4 KB units: a unit is an address >> 12. The shift
// by 8 is a byte move on AVR, and the rest is a 16-bit shift; a 32-bit shift
// by 12 is a loop.
static inline uint16_t flash_intel_unit(uint32_t address) {
    return (uint16_t)(address >> 8) >> 4;
}

// Writes the two cycles of a command at `address`: the setup, then the confirm
// or the data. Then polls the status register; false on an error or a
// timeout. The boot block programs and erases only with OE# at VHH
// (28F001BX.pdf p.12 note 8, p.18). The rail is at VPPH, and VHH has the same
// range (p.26). In the boot block the rail goes onto /OE (socket pin 24) with
// /OE driven high, and it leaves /OE before the status poll drives /OE low.
static bool __attribute__((noinline)) flash_intel_command(firestarter_handle_t* handle, uint32_t address,
                                                          uint8_t setup, uint8_t second, uint16_t timeout_ms) {
    const uint16_t unit = flash_intel_unit(address);
    bool unlock = false;
    if (is_flag_set(FLAG_TOP_BOOT)) {
        unlock = unit >= flash_intel_unit(handle->mem_size) - FLASH_INTEL_BOOT_UNITS;
    } else if (is_flag_set(FLAG_BOTTOM_BOOT)) {
        unlock = unit < FLASH_INTEL_BOOT_UNITS;
    }
    if (unlock) {
        rurp_chip_input();
        handle->firestarter_set_control_register(handle, CTRL_VPE_ENABLE, 1);
        RURP_DELAY_US(FLASH_INTEL_VHH_HOLD_US);
    }
    handle->firestarter_set_data(handle, address, setup);
    handle->firestarter_set_data(handle, address, second);
    if (unlock) {
        RURP_DELAY_US(FLASH_INTEL_VHH_HOLD_US);
        handle->firestarter_set_control_register(handle, CTRL_VPE_ENABLE, 0);
    }
    return flash_intel_poll_sr(handle, timeout_ms);
}

// An erase erases each block of the part, the boot block included. The erase
// before a write erases each block that the region of the write meets. The
// blocks are erased in address order, and the first error stops the erase.
// The rail is already up: erase_init or write_init measured it.
void flash_intel_erase_execute(firestarter_handle_t* handle) {
    const uint16_t units = flash_intel_unit(handle->mem_size);
    uint16_t first = 0;
    uint16_t last = units - 1;
    if (handle->cmd == CMD_WRITE) {
        first = flash_intel_unit(handle->address);
        last = flash_intel_unit(mem_util_operation_end(handle) - 1);
    }
    // The parameter blocks follow the first block of the map: the main block of
    // a top-boot part, the boot block of a bottom-boot part. A part without
    // FLAG_TOP_BOOT or FLAG_BOTTOM_BOOT is one block.
    uint16_t parameter = units;
    if (is_flag_set(FLAG_TOP_BOOT)) {
        parameter = units - FLASH_INTEL_MAP_UNITS;
    } else if (is_flag_set(FLAG_BOTTOM_BOOT)) {
        parameter = FLASH_INTEL_BOOT_UNITS;
    }
    // From the block that holds the first unit, block by block.
    for (uint16_t unit = first; unit <= last;) {
        uint16_t start = 0;
        uint16_t end = parameter;
        if (unit >= parameter) {
            start = unit;
            end = unit + 1;
            if ((uint16_t)(unit - parameter) >= FLASH_INTEL_PARAMETER_BLOCKS) {
                start = parameter + FLASH_INTEL_PARAMETER_BLOCKS;
                end = units;
            }
        }
        // Erase setup and erase confirm.
        if (!flash_intel_command(handle, (uint32_t)start << 12, 0x20, 0xD0, FLASH_INTEL_ERASE_TIMEOUT_MS)) {
            return;
        }
        unit = end;
    }
    LOG_DEBUG_ID_SUB(DBG_ERASE_COMPLETE);
}

// The chip ID runs before the rail goes to pin 1: the identifier needs VPP at a
// logic level, and the ID switches its own rail off on every path. A row
// without a vpp_mv is refused first, before the ID raises A9. The erase before
// the write erases only the blocks that the region of the write meets.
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
        // Program setup and the data.
        if (!flash_intel_command(handle, address, 0x40, handle->data_buffer[i], 150)) {
            return;
        }
    }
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

// A poll of more than ERASE_KEEP_ALIVE_MS sends the keep-alive line, between
// two status reads, with /CE high.
static bool flash_intel_poll_sr(firestarter_handle_t* handle, uint16_t timeout_ms) {
    const uint32_t started_ms = (uint32_t)RURP_MILLIS();
    uint32_t keep_alive_ms = started_ms;
    uint8_t msg_id = MSG_ERR_INTEL_SR_TIMEOUT;
    for (;;) {
        const uint32_t now = (uint32_t)RURP_MILLIS();
        if (fs_timeout_expired(started_ms, (uint32_t)timeout_ms, now)) {
            break;
        }
        mem_util_erase_keep_alive(now, &keep_alive_ms);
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
// over-voltage rail never reaches the socket. The pin 1 route stays off. When
// the rail cannot be measured (Rev 0, or an unusable calibration), the check
// skips the measurement. A row without a
// vpp_mv measures against FLASH_INTEL_A9_ID_MV; handle->vpp_mv is restored
// before return, so a later write or erase still refuses that row.
void flash_intel_check_chip_id(firestarter_handle_t* handle) {
    LOG_DEBUG_ID_SUB(DBG_CHECK_CHIP_ID);
    const uint16_t row_vpp_mv = handle->vpp_mv;
    if (handle->vpp_mv == 0) {
        handle->vpp_mv = FLASH_INTEL_A9_ID_MV;
    }
    uint16_t chip_id;
    const bool read = mem_util_vpp_regulate(handle, handle->vpp_mv) && mem_util_read_a9_id(handle, 0x0000, true, &chip_id);
    handle->vpp_mv = row_vpp_mv;
    if (read) {
        mem_util_report_chip_id(handle, chip_id, is_flag_set(FLAG_FORCE));
    }
}
