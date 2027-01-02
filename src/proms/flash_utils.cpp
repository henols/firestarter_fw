/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 */

#include "flash_utils.h"
#include "proto_constants.h"
#include "rurp_platform.h"
#include "rurp_serial_port.h"
#include "memory_utils.h"
#include "rurp_shield.h"
#include "rurp_pinout.h"
#include "logging_id.h"
#include "timeout_utils.h"
#include <stdio.h>
#include "rurp_platform_compat.h"

void fu_flash_flip_data(firestarter_handle_t* handle, uint32_t address, uint8_t data);

const byte_flip_t FLASH_ENABLE_ID[3] PROGMEM = {
    {0x5555, 0xAA},
    {0x2AAA, 0x55},
    {0x5555, 0x90},
};
const byte_flip_t FLASH_DISABLE_ID[3] PROGMEM = {
    {0x5555, 0xAA},
    {0x2AAA, 0x55},
    {0x5555, 0xF0},
};
const byte_flip_t FLASH_ERASE[6] PROGMEM = {
    {0x5555, 0xAA},
    {0x2AAA, 0x55},
    {0x5555, 0x80},
    {0x5555, 0xAA},
    {0x2AAA, 0x55},
    {0x5555, 0x10},
};
const byte_flip_t FLASH_ENABLE_WRITE[3] PROGMEM = {
    {0x5555, 0xAA},
    {0x2AAA, 0x55},
    {0x5555, 0xA0},
};

const byte_flip_t FLASH_ENABLE_WRITE_PROTECTION[3] PROGMEM = {
    {0x5555, 0xAA},
    {0x2AAA, 0x55},
    {0x5555, 0xA0},
};
const byte_flip_t FLASH_DISABLE_WRITE_PROTECTION[6] PROGMEM = {
    {0x5555, 0xAA},
    {0x2AAA, 0x55},
    {0x5555, 0x80},
    {0x5555, 0xAA},
    {0x2AAA, 0x55},
    {0x5555, 0x20},
};

// Copies the PROGMEM table to the stack first, so the emit loop below runs
// exactly as it does for a RAM table. A table longer than the buffer sends
// nothing: a cut-off command sequence is worse than none.
bool flash_util_copy_P(byte_flip_t* dst, const byte_flip_t* src_P, size_t size) {
    if (size > FLASH_COMMAND_MAX_LEN) {
        return false;
    }
    memcpy_P(dst, src_P, size * sizeof(byte_flip_t));
    return true;
}

// The command tables hold only the cycle addresses 5555h and 2AAAh, and the
// low 11 bits of these are 555h and 2AAh.
bool flash_util_load_command_P(firestarter_handle_t* handle, byte_flip_t* dst, const byte_flip_t* src_P, size_t size) {
    if (!flash_util_copy_P(dst, src_P, size)) {
        return false;
    }
    if (handle->protocol == PROTO_FLASH_NOR_UNLOCK && is_flag_set(FLAG_UNLOCK_555)) {
        for (size_t i = 0; i < size; i++) {
            dst[i].address &= 0x07FF;
        }
    }
    return true;
}

void flash_util_byte_flipping_P(firestarter_handle_t* handle, const byte_flip_t* byte_flips_P, size_t size) {
    byte_flip_t byte_flips[FLASH_COMMAND_MAX_LEN];
    if (!flash_util_load_command_P(handle, byte_flips, byte_flips_P, size)) {
        return;
    }
    flash_util_byte_flipping(handle, byte_flips, size);
}

void flash_util_byte_flipping(firestarter_handle_t* handle, const byte_flip_t* byte_flips, size_t size) {

    handle->firestarter_set_control_register(handle, CTRL_READ_WRITE, 0);
    for (size_t i = 0; i < size; i++) {
        fu_flash_flip_data(handle, byte_flips[i].address, byte_flips[i].byte);
    }
    handle->firestarter_set_control_register(handle, CTRL_READ_WRITE, 0);
}

// The watchdog and the host are checked before the first poll, and all the
// checks run every FLASH_POLL_CHECK_EVERY polls: a poll takes microseconds.
// The clock is not read when polls is 0: at the first poll a timeout cannot
// expire. A wait of more than ERASE_KEEP_ALIVE_MS sends the keep-alive line,
// between two polls, with /CE high. flash_utils.h describes the DQ5 check.
#define FLASH_POLL_CHECK_EVERY 8U
bool flash_util_wait_ready(firestarter_handle_t* handle, uint32_t address, uint8_t expected, uint16_t timeout_ms) {
    const uint32_t started_ms = (uint32_t)RURP_MILLIS();
    uint32_t keep_alive_ms = started_ms;
    const uint8_t dq5_mask =
        (handle->protocol == PROTO_FLASH_NOR_UNLOCK && is_flag_set(FLAG_DQ5_FAIL)) ? FLASH_DQ5 : 0;
    uint8_t dq5_seen = 0;
    uint8_t matches = 0;
    for (uint8_t polls = 0;; polls++) {
        if (polls % FLASH_POLL_CHECK_EVERY == 0) {
            rurp_watchdog_reset();  // A chip erase can poll for longer than the period.
            if (rurp_serial_port_host_gone()) {
                return false;
            }
            if (polls != 0) {
                const uint32_t now = (uint32_t)RURP_MILLIS();
                if (fs_timeout_expired(started_ms, timeout_ms, now)) {
                    return false;
                }
                mem_util_erase_keep_alive(now, &keep_alive_ms);
            }
        }
        const uint8_t status = handle->firestarter_get_data(handle, address);
        if (((status ^ expected) & FLASH_DQ7) == 0) {
            if (++matches == 2) {
                return true;
            }
            dq5_seen = 0;
        } else {
            if (dq5_seen) {
                return false;
            }
            dq5_seen = status & dq5_mask;
            matches = 0;
        }
    }
}

// A failed program or erase can leave an AMD-style part outside read mode
// until it sees a reset. AA/55/F0 is that reset, and it is also the SST
// Software ID exit, so one sequence covers both families.
static void flash_util_fail(firestarter_handle_t* handle) {
    handle->response_code = RESPONSE_CODE_ERROR;
    flash_execute_command(FLASH_DISABLE_ID);
}

bool flash_util_wait_program(firestarter_handle_t* handle, uint32_t address, uint8_t expected) {
    if (flash_util_wait_ready(handle, address, expected, FLASH_PROGRAM_TIMEOUT_MS)) {
        return true;
    }
    LOG_ERROR_ID(MSG_ERR_OP_TIMEOUT);
    flash_util_fail(handle);
    return false;
}

bool flash_util_wait_erase(firestarter_handle_t* handle, uint32_t address) {
    if (!flash_util_wait_ready(handle, address, 0xFF, FLASH_ERASE_TIMEOUT_MS)) {
        LOG_ERROR_ID(MSG_ERR_OP_TIMEOUT);
        flash_util_fail(handle);
        return false;
    }
    // DQ7 only says the algorithm ended. The polled byte must also read
    // erased, or the erase did not reach it (a protected sector, a locked
    // boot block, or a command the part did not accept).
    uint8_t value = handle->firestarter_get_data(handle, address);
    if (value == 0xFF) {
        return true;
    }
    uint8_t _b[4];
    _b[0] = (uint8_t)((address >> 16) & 0xFF);
    _b[1] = (uint8_t)((address >> 8) & 0xFF);
    _b[2] = (uint8_t)(address & 0xFF);
    _b[3] = value;
    LOG_ERROR_ID_BYTES(MSG_ERR_NOT_BLANK, _b, 4);
    flash_util_fail(handle);
    return false;
}

void flash_util_chip_erase(firestarter_handle_t* handle) {
    LOG_DEBUG_ID_SUB(DBG_CHIP_ERASE);
    flash_execute_command(FLASH_ERASE);
    RURP_DELAY_MS(FLASH_CHIP_ERASE_MIN_MS);
    flash_util_wait_erase(handle, 0);
}

// Command cycles take the same address path as a data write: the upper
// address lines and the chip's bus remapping both apply. Only the strobe is
// different -- a bare CE pulse, with no settle delay and no pulse width. The
// pulse is at least RURP_WRITE_PULSE_MIN() long.
void fu_flash_flip_data(firestarter_handle_t* handle, uint32_t address, uint8_t data) {
    rurp_set_data_output();
    handle->firestarter_set_address(handle, mem_util_remap_address_bus(handle, address, WRITE_FLAG));
    rurp_write_data_buffer(data);
    rurp_chip_input();
    rurp_chip_enable();
    RURP_WRITE_PULSE_MIN();
    rurp_chip_disable();
}

/* Shared AMD/JEDEC chip-ID read: FLASH_ENABLE_ID → pause → read
 * 0x0000/0x0001 → FLASH_DISABLE_ID → pause. Used by flash_nor_unlock and
 * flash_5v_page. */
uint16_t flash_util_get_chip_id(firestarter_handle_t* handle) {
    flash_execute_command(FLASH_ENABLE_ID);
    RURP_DELAY_MS(FLASH_ID_PAUSE_MS);
    uint16_t chip_id = mem_util_read_u16_be(handle, 0x0000);
    flash_execute_command(FLASH_DISABLE_ID);
    RURP_DELAY_MS(FLASH_ID_PAUSE_MS);
    return chip_id;
}

/* Read an arbitrary AMD/JEDEC ID-mode byte for protection checks, with the
 * same entry, pause, read, exit and pause as the chip-ID read. */
uint8_t flash_util_read_in_id_mode(firestarter_handle_t* handle, uint32_t address) {
    flash_execute_command(FLASH_ENABLE_ID);
    RURP_DELAY_MS(FLASH_ID_PAUSE_MS);
    uint8_t data = handle->firestarter_get_data(handle, address);
    flash_execute_command(FLASH_DISABLE_ID);
    RURP_DELAY_MS(FLASH_ID_PAUSE_MS);
    return data;
}

/* CMD_LOCK_STATUS: read one ID-mode byte and report the raw byte plus a decode,
 * 0x00 for `clear_val`, 0x01 for `set_val`. An unrecognised raw value is an
 * observation for the host to classify, not an error the firmware can judge:
 * the decode is 0xFF with a WARNING, and the DATA frame still carries the raw
 * byte. Never coerce it into 0x00 or 0x01. */
void flash_util_report_protection(firestarter_handle_t* handle, uint32_t address, uint8_t clear_val, uint8_t set_val) {
    uint8_t raw = flash_util_read_in_id_mode(handle, address);
    uint8_t _b[2];
    _b[0] = raw;
    handle->response_code = RESPONSE_CODE_OK;
    if (raw == clear_val) {
        _b[1] = 0x00;
    } else if (raw == set_val) {
        _b[1] = 0x01;
    } else {
        _b[1] = 0xFF;
        handle->response_code = RESPONSE_CODE_WARNING;
    }
    LOG_DATA_ID_BYTES(MSG_DATA_PROTECTION_STATUS, _b, 2);
}

void flash_util_check_chip_id_execute(firestarter_handle_t* handle) {
    uint16_t chip_id = flash_util_get_chip_id(handle);
    mem_util_report_chip_id(handle, chip_id, is_flag_set(FLAG_FORCE));
}

void flash_util_check_chip_id_init(firestarter_handle_t* handle) {
    if (handle->chip_id > 0) {
        flash_util_check_chip_id_execute(handle);
    }
}
