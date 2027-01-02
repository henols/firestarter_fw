/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 */

#ifndef __FIRESTARTER_H__
#define __FIRESTARTER_H__

#include <stdbool.h>
#include <stdint.h>

#include "rurp_shield.h"

#ifndef DATA_BUFFER_SIZE
#define DATA_BUFFER_SIZE 512
#endif

// Value semantics for DEV_TOOLS, shared so the directive means the same thing
// on every target. Under a presence-based #ifdef, DEV_TOOLS=0 would enable
// dev tools on ARM.
//
// Must stay inside the include guard.
//
// This default is not in scope in include/dev_tools.h or src/dev_tools.cpp,
// which test DEV_TOOLS before including anything. They are correct anyway,
// because an undefined identifier evaluates to 0 in a preprocessor #if.
#ifndef DEV_TOOLS
#define DEV_TOOLS 0
#endif

// The March C- RAM test (CMD_RAM_TEST, march.cpp). It is on by default, so
// every stable and pre-release image has it. -D RAM_TEST=0 drops it (about
// 720 B of flash on AVR); the firmware then refuses CMD_RAM_TEST with
// MSG_ERR_UNKNOWN_CMD. Value semantics, as DEV_TOOLS.
#ifndef RAM_TEST
#define RAM_TEST 1
#endif

/* CMD_FRAME_MAX: largest frame payload the transport accepts (bytes).
 * A binary command frame is at most CF_HEADER_SIZE + CF_MEMORY_SIZE (65 B).
 * Equals DATA_BUFFER_SIZE — the decoder's internal overflow cap.
 * Mirrors CMD_FRAME_MAX in the host's constants.py. */
#define CMD_FRAME_MAX DATA_BUFFER_SIZE

/* FW identity string: "<version>:<board>" only.
 * The chunk size for the command (DATA_BUFFER_SIZE, rounded down to whole
 * pages for page families; see ready_chunk.h) is advertised as a u16 bytes
 * param on every MSG_OK_READY ack. */

#define TIMEOUT_MS 1000

#define CMD_IDLE 0
#define CMD_READ 1
#define CMD_WRITE 2
#define CMD_ERASE 3

// Wire command 4 is reserved. Do not reuse it: a host can still send this
// ordinal, which must return UNKNOWN_CMD instead of invoking an unrelated
// operation.

#define CMD_CHECK_CHIP_ID 5

// Wire command 6 is reserved. Do not reuse it: a host can still send this
// ordinal, which must return UNKNOWN_CMD instead of invoking an unrelated
// operation.

#if DEV_TOOLS
#define CMD_DEV_ADDRESS 7
#define CMD_DEV_REGISTER 8

// CMD_DEV_ADC exists only under -D DEV_TOOLS, which a pre-release build
// injects and the stable build does not. Ordinals 4 and 6 are reserved and
// must never be reused. It is not a memory command: it configures no protocol
// handler and is absent from is_memory_cmd() below.
#define CMD_DEV_ADC 17
#endif

// Standalone SDP (Software Data Protection) enable/disable commands on
// protocol 0x0D (eeprom_28c.cpp). Unlike CMD_READ/CMD_WRITE/etc they carry
// no payload and no MAIN/END round-trip. Both sit above CMD_DEV_ADDRESS (7),
// so admission to configure_memory() is decided by is_memory_cmd() (below)
// and not by an ordinal range.
// Both defines are unconditional: they are user-facing operations in every
// build.
#define CMD_SDP_UNLOCK 9
#define CMD_SDP_LOCK 10

#define CMD_READ_VPP 11
#define CMD_READ_VPE 12
#define CMD_FW_VERSION 13
#define CMD_CONFIG 14
#define CMD_HW_VERSION 15

// CMD_LOCK_STATUS is a memory command: the protection-status read is issued
// through handle->firestarter_get_data, a protocol-handler function pointer
// only configure_memory() sets, so it needs a protocol handler as
// CMD_READ/CMD_WRITE/etc do.
#define CMD_LOCK_STATUS 16

// CMD_RAM_TEST runs a March C- test on a volatile SRAM (march.cpp). It is a
// memory command: the test reads and writes through the protocol handler's
// get/set data pointers. Only configure_sram() installs its main callback, so
// every other protocol is refused with MSG_ERR_NOT_SUPPORTED. The ordinal is
// defined in every build; RAM_TEST decides if the firmware implements it.
#define CMD_RAM_TEST 18

// Access-control gate: this decides which commands may call configure_memory()
// and so configure the hardware bus. configure_eprom(), reachable only
// through this gate, enables the 12 V VPP boost regulator, a hazard on a 5 V
// part. Admitting a command here is a hardware-safety decision.
//
// It lists the memory commands by name instead of testing an ordinal range.
// firestarter.cpp (the admission test in parse_command) uses this predicate and
// does not list the set again.
//
// Hard constraints:
//  - No preprocessor conditional in this function's body. All eight named
//    macros are unconditionally defined. CMD_RAM_TEST is admitted only when
//    RAM_TEST is non-zero, so a build without the test never configures the
//    bus for it.
//  - static inline, in this header. [env:native]'s build_src_filter compiles
//    only src/proms/, rurp_serial_utils.cpp and command_decoder.c, so a
//    definition elsewhere would not link into the native test binary.
//  - It must not name CMD_DEV_ADDRESS or CMD_DEV_REGISTER: they do not exist
//    in a build without DEV_TOOLS.
static inline bool is_memory_cmd(uint8_t cmd) {
    switch (cmd) {
        case CMD_READ:
        case CMD_WRITE:
        case CMD_ERASE:
        case CMD_CHECK_CHIP_ID:
        case CMD_SDP_UNLOCK:
        case CMD_SDP_LOCK:
        case CMD_LOCK_STATUS:
            return true;
        case CMD_RAM_TEST:
            return RAM_TEST != 0;
        default:
            return false;
    }
}

#define RESPONSE_CODE_OK 1
// Not used. Do not reuse this value.
#define RESPONSE_CODE_DATA 3
#define RESPONSE_CODE_WARNING 2
#define RESPONSE_CODE_ERROR 0

// Control flags
#define FLAG_FORCE 0x01
#define FLAG_CAN_ERASE 0x02
#define FLAG_SKIP_ERASE 0x04

// Wire control flag 0x08 is reserved. Do not reuse it: a host may still
// transmit this bit, so it must not get a different control meaning.

#define FLAG_VPE_AS_VPP 0x10

#define FLAG_OUTPUT_ENABLE 0x20
#define FLAG_CHIP_ENABLE 0x40

#define FLAG_VERBOSE 0x80

// Declines the SDP (Software Data Protection) auto-unlock command sequence
// on protocol 0x0D (eeprom_28c.cpp), so a write against an SDP-protected
// AT28C part will not land. The firmware reports this with
// MSG_WARN_SDP_UNLOCK_SKIPPED.
#define FLAG_SKIP_SDP_UNLOCK 0x100

// Skips the final full-block verify pass of a VERIFY_PER_PULSE_PLUS_FINAL
// EPROM row (0x07/0x08). The host sets it for `write --verify`, which reads
// the whole region back itself. The per-pulse verify still runs: the
// programming algorithm needs it.
#define FLAG_SKIP_FINAL_VERIFY 0x200

// The host asserts that vpp_mv in this frame is the validated voltage for
// THIS operation (an erase or a chip-ID read), not the programming voltage.
// A DAC-regulated board (RURP_HAS_VPP_DAC) refuses a standalone erase or
// chip-ID command without it; a manual board ignores the bit. A frame cannot
// change voltage mid-command, so a write still refuses a pre-erase or chip-ID
// check on a DAC board.
#define FLAG_OP_VOLTAGE 0x400

// Protocol 0x06 sends the 5555h and 2AAAh cycles of each command sequence at
// 555h and 2AAh. The host sets it for a part whose datasheet gives the command
// cycles at 555h/2AAh and that compares address bits above A10 in them.
// Other protocols ignore it.
#define FLAG_UNLOCK_555 0x800

// The same bit on protocol 0x05: the part has two boot blocks with a
// programming lockout, and the lockout status in software product-ID mode at
// 00002h and 14 below the top. The host sets it from the datasheet. Only such
// a part defines those ID-mode addresses, so without the flag the 0x05 erase
// and write do not read them.
#define FLAG_BOOT_BLOCK_LOCKOUT 0x800

// The same bit on protocol 0x0B: the part programs with an active-high pulse
// on CE/PGM and /OE high. Between the pulses CE/PGM is low (Program Inhibit),
// and VPP switches only with CE/PGM low: with /OE high, CE/PGM high and VPP
// at the program level the part programs. The host sets it for a part whose
// datasheet gives this program mode.
#define FLAG_CE_PULSE_HIGH 0x800

// The same bit on protocol 0x10: the part has the 28F001BX block map with the
// boot block at the top. FLAG_BOTTOM_BOOT is the mirror. From the top: an
// 8 KB boot block, two 4 KB parameter blocks, and the main block. An erase
// erases each block. A write erases each block that its region meets. The
// boot block programs and erases only with /OE at VHH: the rail goes to /OE
// before the setup command and leaves it after the confirm. The host sets the
// bit from the device code of the chip ID. Without FLAG_TOP_BOOT or
// FLAG_BOTTOM_BOOT the erase is one block erase at address 0.
#define FLAG_TOP_BOOT 0x800

// A protocol 0x07 or 0x08 write sets MARGIN MODE before the first program
// pulse of each block and resets it after the last pulse. The host sets it for
// a part whose programming flowchart has the SET and RESET MARGIN MODE steps.
// The write needs a chip ID, reads it first and stops on a mismatch also with
// FLAG_FORCE. Other protocols and other commands ignore it.
#define FLAG_MARGIN_MODE 0x1000

// The same bit on protocol 0x06: DQ5 is the exceeded-timing-limits bit of the
// part. When DQ7 is not the datum and DQ5 is 1, the poll reads DQ7 once more,
// and the operation failed when DQ7 is still not the datum. The host sets it
// for a part whose datasheet gives this Data# Polling algorithm. Without the
// flag the poll does not read DQ5: on some parts it is not defined during a
// program.
#define FLAG_DQ5_FAIL 0x1000

// The same bit on protocol 0x10: the 28F001BX block map with the boot block at
// the bottom (see FLAG_TOP_BOOT).
#define FLAG_BOTTOM_BOOT 0x1000

// Bits 0x6000: the datasheet programming algorithm of a protocol 0x07 or 0x08
// write, a code of EPROM_ALGORITHM_TABLE in eprom_rows.h. 0 is the row default:
// the max_pulses of the row and no overprogram pulse. The host sets it for a
// part whose database row names the algorithm. Other protocols and other
// commands ignore it.
#define FLAG_ALGORITHM_MASK 0x6000
#define FLAG_ALGORITHM_SHIFT 13

#define is_flag_set(flag) \
    ((handle->ctrl_flags & flag) == flag)

#define ADDRESS_LINES_SIZE 20

typedef struct bus_config {
    uint8_t address_lines[ADDRESS_LINES_SIZE];  // Array mapping address lines
    uint32_t address_mask;                      // Mask for address lines
    uint8_t matching_lines;                     // Number of matching address lines
    uint8_t rw_line;                            // RW line mapping
    uint8_t vpp_line;                           // VPP line mapping
    uint8_t read_high_needs_reg_off;            // read_high_mask also switches VPE onto the socket (Rev 2.x line 21)
    uint32_t static_high_mask;                  // Bus lines unconditionally driven HIGH (e.g. CE2, tied-high NC pins)
    uint32_t read_high_mask;                    // P1-VPP line driven HIGH for a read; set by mem_util_set_read_high_mask()
    uint32_t rw_high_mask;                      // rw_line driven HIGH for a read; set by mem_util_set_read_high_mask()
    uint32_t vpp_high_mask;                     // non-P1 VPP line, always HIGH; set by mem_util_set_read_high_mask()
    uint32_t straight_mask;                     // address bits that map An to bus line n; set by mem_util_set_read_high_mask()
    rurp_register_t ctrl_keep_mask;             // control bits each address write preserves; set by mem_util_set_read_high_mask()
} bus_config_t;

typedef struct firestarter_handle {
    uint8_t cmd;
    uint8_t operation_state;
    uint8_t response_code;
    uint8_t protocol;            /* largest dispatched value is 0x39 (PROTO_PHANTOM_0x39),
                                   * which fits uint8_t */
    uint8_t pins;
    uint32_t mem_size;
    uint32_t address;
    uint16_t vpp_mv;
    uint32_t pulse_delay;
    uint32_t read_settling_us;   /* address-settling delay before /CE assert (µs; 0 = no settling delay) */
    uint32_t read_strobe_us;     /* /CE read-strobe pulse width (µs; 0 = use default 3µs) */
    uint16_t ctrl_flags;         /* highest flag bits are 0x6000 (FLAG_ALGORITHM_MASK). A flag above
                                   * 0xFFFF needs this field widened. */
    uint16_t chip_id;
    uint16_t page_size;          /* per-chip page-write size delivered by the host over the wire;
                                   * 0 = absent. Written by every memory command frame,
                                   * exactly like chip_id above. */
    uint32_t region_end;         /* absolute, EXCLUSIVE end address of the operation's region,
                                   * delivered by the host over the wire; 0 = absent. Unlike
                                   * page_size above, absent means the WHOLE DEVICE -- the
                                   * inversion is deliberate: page_size guards a destructive
                                   * write, so refusing on absence is the safe direction, while
                                   * this field guards a relaxation of an existing check, so
                                   * falling back to the stricter whole-device behaviour is the
                                   * safe direction instead. Written by every memory command frame,
                                   * exactly like page_size above. */
    char data_buffer[DATA_BUFFER_SIZE];
    uint32_t data_size;
    bus_config_t bus_config;

    void (*firestarter_operation_init)(struct firestarter_handle*);
    void (*firestarter_operation_main)(struct firestarter_handle*);
    void (*firestarter_operation_end)(struct firestarter_handle*);

    void (*firestarter_set_data)(struct firestarter_handle*, uint32_t, uint8_t);
    uint8_t (*firestarter_get_data)(struct firestarter_handle*, uint32_t);

    void (*firestarter_set_address)(struct firestarter_handle*, uint32_t);

    void (*firestarter_set_control_register)(struct firestarter_handle*, rurp_register_t, bool);
    bool (*firestarter_get_control_register)(struct firestarter_handle*, rurp_register_t);

} firestarter_handle_t;

#if RURP_HAS_HOST_SESSIONS
/* True when the host session changed after the active command was read. The
 * host reopened the port or the device was reconfigured. */
bool fs_session_changed(void);
#else
static inline bool fs_session_changed(void) { return false; }
#endif

#endif  // __FIRESTARTER_H__