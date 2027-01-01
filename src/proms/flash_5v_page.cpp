/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 */

#include "flash_5v_page.h"

#include "rurp_platform.h"

#include "firestarter.h"
#include "flash_utils.h"
#include "logging_id.h"
#include "memory_utils.h"
#include "operation_utils.h"
#include "rurp_pinout.h"

#define FLASH_5V_PAGE_SIZE_MAX 512

// The page write cycle is 10 ms at most on the 0x05 parts (AT29C, W29C,
// SST29EE). The bound leaves room for that and for the polling reads.
#define FLASH_5V_PAGE_WRITE_TIMEOUT_MS 50U

// The internal write starts only when the byte-load window (tBLC, 200 us at
// most on these parts) closes with no new byte. Before that a read can return
// the old array byte, whose DQ7 may already equal the new one, so the poll
// starts after the window.
#define FLASH_5V_PAGE_TBLC_US 300U

// Boot block lockout detection, in software product-ID mode: 00002h gives the
// lower boot block, the address 14 below the top gives the upper one. FFh: the
// block is locked and cannot be programmed. FEh: the block can be programmed.
// A lock on either block disables the chip erase. [AT29C010A.pdf p.4,
// W29C020C.pdf p.4] The Atmel parts give the upper address as FFFF2h: the
// address pins above the top of the part do not exist, so it is the same
// byte.
#define FLASH_5V_PAGE_UPPER_STATUS_BELOW_TOP 14UL

// A boot block of the part in the write in progress is locked.
static bool flash_5v_page_write_locked;

static bool flash_5v_page_mask(uint16_t requested, uint32_t* out_mask) {
    if (requested == 0) {
        return false;
    }
    if (requested <= FLASH_5V_PAGE_SIZE_MAX && (requested & (requested - 1)) == 0) {
        *out_mask = (uint32_t)requested - 1;
        return true;
    }
    return false;
}

void flash_5v_page_write_init(firestarter_handle_t* handle);
void flash_5v_page_write_execute(firestarter_handle_t* handle);
static bool flash_5v_page_wait_for_page_write(firestarter_handle_t* handle, uint32_t address, uint8_t expected);

void configure_flash_5v_page(firestarter_handle_t* handle) {
    LOG_DEBUG_ID_SUB(DBG_CONFIGURING_FLASH4);
    switch (handle->cmd) {
        case CMD_WRITE:
            handle->firestarter_operation_init = flash_5v_page_write_init;
            handle->firestarter_operation_main = flash_5v_page_write_execute;
            break;
        case CMD_CHECK_CHIP_ID:
            handle->firestarter_operation_init = NULL;
            handle->firestarter_operation_main = flash_util_check_chip_id_execute;
            break;
        // Software chip erase: the W29C020C "Software Chip Erase"
        // command, which the AT29C and SST29EE parts share, at the same
        // 5555/2AAA unlock addresses as this protocol's page writes. Address 0
        // must read 0xFF afterwards. A locked boot block disables the chip
        // erase, so the init reads the lock first.
        case CMD_ERASE:
            handle->firestarter_operation_init = flash_5v_page_write_init;
            handle->firestarter_operation_main = flash_util_chip_erase;
            break;
        // A second query arm, modelled on CMD_CHECK_CHIP_ID just above.
        // Unlike flash_nor_unlock.cpp, this
        // file assigns no firestarter_operation_init before the switch, so
        // this arm does not null it -- there is nothing to null. The 0x01
        // force ctrl flag is deliberately not read on this path, for the
        // same reason flash_nor_unlock.cpp's CMD_LOCK_STATUS arm states:
        // elsewhere that bit means "downgrade a chip-ID mismatch to a
        // warning", this read performs no chip-ID check, and honouring the
        // bit here would give one flag two unrelated meanings.
        case CMD_LOCK_STATUS:
            handle->firestarter_operation_main = flash_5v_page_read_protection_execute;
            break;
    }
}

// The init of the write and the erase. The erase first checks the chip ID when
// the host sends one. With FLAG_BOOT_BLOCK_LOCKOUT it then reads the boot block
// lockout in ID mode. Only a part with boot blocks defines the two
// status addresses (a part without them defines only 00000h and 00001h
// [AT29C256.pdf p.10]). A lock sends the address of the block: 0 for the lower
// block, the top address for the upper one; the upper status is read only when
// the lower block is not locked. On an erase without FLAG_FORCE it
// is an error, and an init error ends the command before the erase cycles.
// Otherwise it is a warning, and a write reads each chunk back.
void flash_5v_page_write_init(firestarter_handle_t* handle) {
    if (handle->cmd == CMD_ERASE) {
        flash_util_check_chip_id_init(handle);
    }
    if (handle->response_code == RESPONSE_CODE_ERROR) {
        return;
    }
    // Flash4 auto-erases each page, so requiring a blank chip before a
    // write would reject valid operations.
    flash_5v_page_write_locked = false;
    if (!is_flag_set(FLAG_BOOT_BLOCK_LOCKOUT)) {
        return;
    }
    uint32_t block = 0;
    if (flash_util_read_in_id_mode(handle, FLASH_5V_PAGE_BOOT_BLOCK_STATUS_ADDR) != FLASH_5V_PAGE_BOOT_BLOCK_LOCKED) {
        block = handle->mem_size - 1;
        if (flash_util_read_in_id_mode(handle, block + 1 - FLASH_5V_PAGE_UPPER_STATUS_BELOW_TOP) !=
            FLASH_5V_PAGE_BOOT_BLOCK_LOCKED) {
            return;
        }
    }
    flash_5v_page_write_locked = true;
    uint8_t id = MSG_WARN_FL4_BOOT_BLOCK_LOCKED;
    if (handle->cmd == CMD_ERASE && !is_flag_set(FLAG_FORCE)) {
        id = MSG_ERR_FL4_BOOT_BLOCK_LOCKED;
    }
    LOG_ID_U24(id, block);
    handle->response_code = msg_response_code(id);
}

void flash_5v_page_write_execute(firestarter_handle_t* handle) {
    uint32_t page_mask;
    if (!flash_5v_page_mask(handle->page_size, &page_mask)) {
        LOG_FAIL_ID_U16(handle, MSG_ERR_FL4_PAGE_SIZE, handle->page_size);
        return;
    }
    if ((handle->address & page_mask) != 0 || (handle->data_size & page_mask) != 0) {
        uint8_t _b[5];
        _b[0] = (uint8_t)((handle->address >> 16) & 0xFF);
        _b[1] = (uint8_t)((handle->address >> 8) & 0xFF);
        _b[2] = (uint8_t)(handle->address & 0xFF);
        _b[3] = (uint8_t)((handle->data_size >> 8) & 0xFF);
        _b[4] = (uint8_t)(handle->data_size & 0xFF);
        LOG_FAIL_ID_BYTES(handle, MSG_ERR_FL4_PAGE_ALIGN, _b, 5);
        return;
    }
    for (uint32_t i = 0; i < handle->data_size; i++) {
        uint32_t address = handle->address + i;
        uint8_t expected = handle->data_buffer[i];

        /* SDP 3-byte unlock at the start of each page load (AMD/JEDEC SDP).
         * W29C040 ships with Software Data Protection enabled; without this
         * sequence the page-buffer write is silently rejected.
         * Call per-page-START (not per-byte) — calling per-byte would abort
         * the current page load and restart it after each byte. */
        if ((address & page_mask) == 0) {
            flash_execute_command(FLASH_ENABLE_WRITE);
        }

        handle->firestarter_set_data(handle, address, expected);

        if (((address + 1) & page_mask) == 0) {
            if (!flash_5v_page_wait_for_page_write(handle, address, expected)) {
                return;
            }
        }
    }
    // A page in a locked boot block keeps its data, and DQ7 of the old byte can
    // equal DQ7 of the new one. After the last cycle true data is valid on all
    // outputs [AT29C010A.pdf p.3], so the chunk is read back.
    if (flash_5v_page_write_locked) {
        mem_util_verify_buffer(handle, 0, handle->data_size);
    }
}

// Waits for the page write, by DQ7 polling the last byte loaded. Only DQ7
// says the cycle is done; the other outputs may still be invalid when it
// flips, so the byte itself is not compared -- the host verify does that.
static bool flash_5v_page_wait_for_page_write(firestarter_handle_t* handle, uint32_t address, uint8_t expected) {
    RURP_DELAY_US(FLASH_5V_PAGE_TBLC_US);
    if (flash_util_wait_ready(handle, address, expected, FLASH_5V_PAGE_WRITE_TIMEOUT_MS)) {
        return true;
    }
    uint8_t _b[5];
    _b[0] = (uint8_t)expected;
    _b[1] = (uint8_t)((address >> 16) & 0xFF);
    _b[2] = (uint8_t)((address >> 8) & 0xFF);
    _b[3] = (uint8_t)(address & 0xFF);
    _b[4] = handle->firestarter_get_data(handle, address);
    LOG_FAIL_ID_BYTES(handle, MSG_ERR_FL4_VERIFY_TIMEOUT, _b, 5);
    return false;
}

// CMD_LOCK_STATUS for the 0x05 Winbond Product-ID boot-block family. Reads the
// boot-block status byte through the shared AMD/JEDEC ID-mode helper and
// reports the raw byte plus a firmware decode.
//
// A 5 V read: flash_util_read_in_id_mode only enters and exits ID mode, so no
// VPP/VPE control-register bit is written on this path.
//
// Deliberately does NOT emit MSG_WARN_FL4_BOOT_BLOCK_LOCKED on the
// reads-as-locked branch. That id's format string says "not programmable ...
// write forced" -- worded for a write-path failure, not a status read that
// wrote nothing. The DATA frame below already carries the observation.
void flash_5v_page_read_protection_execute(firestarter_handle_t* handle) {
    flash_util_report_protection(handle, FLASH_5V_PAGE_BOOT_BLOCK_STATUS_ADDR,
                                 FLASH_5V_PAGE_BOOT_BLOCK_UNLOCKED, FLASH_5V_PAGE_BOOT_BLOCK_LOCKED);
}
