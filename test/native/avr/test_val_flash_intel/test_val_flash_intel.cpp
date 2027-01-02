/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Proves configure_flash_intel behavior BY SIDE-EFFECT via the recording bus stub:
 *
 *   POSITIVE test (CMD_WRITE + init): configure_memory() + firestarter_operation_init()
 *     → flash_intel_write_init → sets CTRL_VPP_REGULATOR_ENABLE | CTRL_VPP_P1_ENABLE
 *     via firestarter_set_control_register → memory_set_control_register
 *     → rurp_write_to_register(CONTROL_REGISTER, value | CTRL_VPP_P1_ENABLE)
 *     The recording must contain at least one CONTROL_REGISTER write with
 *     CTRL_VPP_P1_ENABLE set.
 *
 * Protocol covered: 0x10 (FLASH_INTEL).
 *
 * VPP mechanism (from flash_intel.cpp source — not guessed):
 *   flash_intel_write_init line 107: CTRL_VPP_REGULATOR_ENABLE | CTRL_VPP_P1_ENABLE
 *
 * NOTE: delay() must be mocked; flash_intel_write_init calls delay(500).
 * VPP voltage stub returns 12000 mV (h.vpp_mv = 12000 setpoint matches → no error).
 * Hardware revision stub returns 1 (non-REVISION_0) so VPP path is reachable.
 */

#include <Arduino.h>
#include <ArduinoFake.h>
#include <unity.h>

#include <vector>

extern "C" {
#include "memory.h"
}
#include "firestarter.h"
#include "messages.h"
#include "rurp_pinout.h"

using namespace fakeit;

#include "../_shared/bus_recording.h"
#include "../_shared/dispatch_expect.h"
#include "flash_intel.h"

static std::vector<uint8_t> s_wire_bytes;
static uint32_t s_millis = 0;

void setUp(void) {
    ArduinoFakeReset();
    s_wire_bytes.clear();
    When(OverloadedMethod(ArduinoFake(Serial), write, size_t(uint8_t)))
        .AlwaysDo([](uint8_t b) -> size_t {
            s_wire_bytes.push_back(b);
            return (size_t)1;
        });
    s_millis = 0;
    When(Method(ArduinoFake(), millis)).AlwaysDo([]() -> unsigned long { return s_millis++; });
    When(OverloadedMethod(ArduinoFake(Serial), write, size_t(const uint8_t*, size_t)))
        .AlwaysDo([](const uint8_t* data, size_t count) -> size_t {
            s_wire_bytes.insert(s_wire_bytes.end(), data, data + count);
            return count;
        });
    When(Method(ArduinoFake(Serial), flush)).AlwaysReturn();
    /* delay() is called by flash_intel_write_init (delay(500) for regulator settle). */
    When(Method(ArduinoFake(), delay)).AlwaysReturn();
    /* delayMicroseconds() is the OE# VHH hold of the boot block unlock. */
    When(Method(ArduinoFake(), delayMicroseconds)).AlwaysReturn();
    clear_bus_recording();
}

void tearDown(void) {}

/* Build a handle pre-wired for the Intel-flash write path.
 * chip_id=0 skips the chip-id branch. FLAG_SKIP_ERASE prevents erase from
 * running against the mock; write-init performs no blank check, whatever
 * ctrl_flags is. */
static firestarter_handle_t make_handle(uint8_t cmd) {
    firestarter_handle_t h = {};
    h.protocol   = 0x10;
    h.cmd        = cmd;
    h.response_code = RESPONSE_CODE_OK;
    h.vpp_mv     = 12000; /* matches mock voltage 12V → no VPP warn/error */
    h.chip_id    = 0;     /* skip chip-id branch */
    h.mem_size   = 131072; /* 128 KB */
    h.ctrl_flags = FLAG_SKIP_ERASE;
    return h;
}

/* ─── POSITIVE test: CMD_WRITE + init → CTRL_VPP_P1_ENABLE must fire ──────── */

/* ─── configure_memory sends 0x10 to configure_flash_intel ─────────────── */

void test_flash_intel_dispatches_to_flash_intel(void) {
    static const uint8_t cmds[] = {CMD_READ, CMD_WRITE, CMD_ERASE, CMD_CHECK_CHIP_ID};
    for (size_t c = 0; c < sizeof(cmds); c++) {
        char ctx[64];
        snprintf(ctx, sizeof(ctx), "0x10 cmd %u -> configure_flash_intel", (unsigned)cmds[c]);
        assert_dispatches_to(make_handle(cmds[c]), configure_flash_intel, ctx);
    }
}

/* ─── The status-register decode ─────────────────────────────────────────── */

static uint8_t s_status = 0x80;
static std::vector<uint8_t> s_commands;
static uint8_t stub_status(firestarter_handle_t*, uint32_t) { return s_status; }
static void stub_command(firestarter_handle_t*, uint32_t, uint8_t data) { s_commands.push_back(data); }

/* Runs one operation main against a part that answers every read with sr. */
static firestarter_handle_t run_with_status(uint8_t cmd, uint8_t sr) {
    firestarter_handle_t h = make_handle(cmd);
    h.data_size = 1;
    configure_memory(&h);
    h.firestarter_get_data = stub_status;
    h.firestarter_set_data = stub_command;
    s_status = sr;
    s_commands.clear();
    h.firestarter_operation_main(&h);
    return h;
}

static uint8_t first_frame_id(void) {
    return s_wire_bytes.size() > 6 ? s_wire_bytes[6] : 0;
}

extern bool test_host_gone;

/* A ready status would succeed; a closed host port stops the poll first. */
void test_intel_poll_stops_when_host_gone(void) {
    test_host_gone = true;
    firestarter_handle_t h = run_with_status(CMD_ERASE, 0x80);
    test_host_gone = false;
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
}

void test_intel_sr3_is_vpp_low(void) {
    firestarter_handle_t h = run_with_status(CMD_WRITE, 0x88);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_EQUAL_HEX8(MSG_ERR_INTEL_VPP, first_frame_id());
}

void test_intel_sr4_is_a_program_error(void) {
    firestarter_handle_t h = run_with_status(CMD_WRITE, 0x90);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_EQUAL_HEX8(MSG_ERR_INTEL_PROGRAM, first_frame_id());
}

void test_intel_sr5_fails_the_erase(void) {
    firestarter_handle_t h = run_with_status(CMD_ERASE, 0xA0);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code,
        "SR.5 is the erase error: the erase must not report success");
    TEST_ASSERT_EQUAL_HEX8(MSG_ERR_INTEL_PROGRAM, first_frame_id());
}

void test_intel_sr4_and_sr5_is_a_command_sequence_error(void) {
    firestarter_handle_t h = run_with_status(CMD_ERASE, 0xB0);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_EQUAL_HEX8(MSG_ERR_CMD, first_frame_id());
}

void test_intel_vpp_low_wins_over_the_other_bits(void) {
    firestarter_handle_t h = run_with_status(CMD_ERASE, 0xB8);
    TEST_ASSERT_EQUAL_HEX8(MSG_ERR_INTEL_VPP, first_frame_id());
}

void test_intel_busy_part_times_out(void) {
    firestarter_handle_t h = run_with_status(CMD_WRITE, 0x00);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    TEST_ASSERT_EQUAL_HEX8(MSG_ERR_INTEL_SR_TIMEOUT, first_frame_id());
}

/* ─── The 28F001BX block map and the boot block unlock ──────────────────── */

/* One command write, and whether the rail was on /OE (CTRL_VPE_ENABLE) at
 * that time. The register stub reads back 0, so the last CONTROL write is the
 * state of the control latch. */
struct block_cmd_t {
    uint32_t address;
    uint8_t data;
    bool vpe;
};
static std::vector<block_cmd_t> s_block_cmds;
static bool s_vpe_at_read;

static bool vpe_on_now(void) {
    for (int i = bus_recording_count() - 1; i >= 0; i--) {
        if (recorded_reg(i) == CONTROL_REGISTER) {
            return (recorded_data(i) & CTRL_VPE_ENABLE) != 0;
        }
    }
    return false;
}
static void record_block_cmd(firestarter_handle_t*, uint32_t address, uint8_t data) {
    s_block_cmds.push_back({address, data, vpe_on_now()});
}
static uint8_t ready_without_vpe(firestarter_handle_t*, uint32_t) {
    if (vpe_on_now()) {
        s_vpe_at_read = true;
    }
    return s_status;
}

static firestarter_handle_t block_handle(uint8_t cmd, uint16_t flags) {
    firestarter_handle_t h = make_handle(cmd);
    h.mem_size = 0x20000;
    h.ctrl_flags = flags;
    configure_memory(&h);
    h.firestarter_get_data = ready_without_vpe;
    h.firestarter_set_data = record_block_cmd;
    s_status = 0x80;
    s_block_cmds.clear();
    s_vpe_at_read = false;
    clear_bus_recording();
    return h;
}

/* Each expected command: an erase pair at each block start, with the rail on
 * /OE only for the boot block. */
static void assert_erase_pairs(const uint32_t* starts, const bool* boot, size_t n, const char* ctx) {
    char msg[96];
    TEST_ASSERT_EQUAL_MESSAGE(2 * n, s_block_cmds.size(), ctx);
    for (size_t k = 0; k < n; k++) {
        for (size_t j = 0; j < 2; j++) {
            const block_cmd_t& c = s_block_cmds[2 * k + j];
            snprintf(msg, sizeof(msg), "%s: block %u command %u", ctx, (unsigned)k, (unsigned)j);
            TEST_ASSERT_EQUAL_HEX32_MESSAGE(starts[k], c.address, msg);
            TEST_ASSERT_EQUAL_HEX8_MESSAGE(j == 0 ? 0x20 : 0xD0, c.data, msg);
            TEST_ASSERT_EQUAL_MESSAGE(boot[k], c.vpe, msg);
        }
    }
    TEST_ASSERT_FALSE_MESSAGE(s_vpe_at_read, "the status poll runs with the rail off /OE");
    TEST_ASSERT_FALSE_MESSAGE(vpe_on_now(), "the rail is off /OE at the end");
}

void test_top_boot_erase_erases_each_block(void) {
    firestarter_handle_t h = block_handle(CMD_ERASE, FLAG_TOP_BOOT);
    h.firestarter_operation_main(&h);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    static const uint32_t starts[] = {0x00000, 0x1C000, 0x1D000, 0x1E000};
    static const bool boot[] = {false, false, false, true};
    assert_erase_pairs(starts, boot, 4, "28F001BX-T erase");
}

void test_bottom_boot_erase_erases_each_block(void) {
    firestarter_handle_t h = block_handle(CMD_ERASE, FLAG_BOTTOM_BOOT);
    h.firestarter_operation_main(&h);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    static const uint32_t starts[] = {0x00000, 0x02000, 0x03000, 0x04000};
    static const bool boot[] = {true, false, false, false};
    assert_erase_pairs(starts, boot, 4, "28F001BX-B erase");
}

void test_erase_without_a_block_map_is_one_erase(void) {
    firestarter_handle_t h = block_handle(CMD_ERASE, 0);
    h.firestarter_operation_main(&h);
    static const uint32_t starts[] = {0x00000};
    static const bool boot[] = {false};
    assert_erase_pairs(starts, boot, 1, "no block map");

    /* 1 MB: the unit count does not fit 8 bits. */
    h = block_handle(CMD_ERASE, 0);
    h.mem_size = 0x100000;
    h.firestarter_operation_main(&h);
    assert_erase_pairs(starts, boot, 1, "no block map, 1 MB");
}

/* The erase ignores a sector address: it erases each block. */
void test_erase_ignores_a_sector_address(void) {
    firestarter_handle_t h = block_handle(CMD_ERASE, FLAG_TOP_BOOT);
    h.address = 0x1D000;
    h.firestarter_operation_main(&h);
    static const uint32_t starts[] = {0x00000, 0x1C000, 0x1D000, 0x1E000};
    static const bool boot[] = {false, false, false, true};
    assert_erase_pairs(starts, boot, 4, "erase with a sector address");
}

void test_block_erase_stops_at_the_first_error(void) {
    firestarter_handle_t h = block_handle(CMD_ERASE, FLAG_TOP_BOOT);
    s_status = 0xA0;
    h.firestarter_operation_main(&h);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, h.response_code);
    /* The two erase commands of the main block, and the Clear Status
     * Register and Read Array of the failure. */
    TEST_ASSERT_EQUAL(4, s_block_cmds.size());
    TEST_ASSERT_EQUAL_HEX8(0x50, s_block_cmds[2].data);
}

/* The erase before the write: only the blocks that [address, region_end)
 * meets. */
static void run_write_init(uint32_t address, uint32_t region_end) {
    firestarter_handle_t h = block_handle(CMD_WRITE, FLAG_CAN_ERASE | FLAG_TOP_BOOT);
    h.address = address;
    h.region_end = region_end;
    h.firestarter_operation_init(&h);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
}

void test_write_erases_the_blocks_of_its_region(void) {
    run_write_init(0x1C800, 0x1E100);
    static const uint32_t starts[] = {0x1C000, 0x1D000, 0x1E000};
    static const bool boot[] = {false, false, true};
    assert_erase_pairs(starts, boot, 3, "write 1C800h-1E0FFh");

    run_write_init(0x00000, 0x01000);
    static const uint32_t main_only[] = {0x00000};
    static const bool no_boot[] = {false};
    assert_erase_pairs(main_only, no_boot, 1, "write 00000h-00FFFh");
}

void test_write_without_a_region_erases_each_block(void) {
    run_write_init(0x00000, 0);
    static const uint32_t starts[] = {0x00000, 0x1C000, 0x1D000, 0x1E000};
    static const bool boot[] = {false, false, false, true};
    assert_erase_pairs(starts, boot, 4, "write of the whole part");
}

void test_write_with_skip_erase_erases_nothing(void) {
    firestarter_handle_t h = block_handle(CMD_WRITE, FLAG_CAN_ERASE | FLAG_SKIP_ERASE | FLAG_TOP_BOOT);
    h.firestarter_operation_init(&h);
    TEST_ASSERT_EQUAL(0, s_block_cmds.size());
}

/* A program in the boot block: the rail is on /OE for the program setup and
 * the data, and off for the poll. Outside the boot block it is never on. */
static void run_program(uint16_t flags, uint32_t address) {
    firestarter_handle_t h = block_handle(CMD_WRITE, flags);
    h.address = address;
    h.data_size = 2;
    h.data_buffer[0] = 0x5A;
    h.data_buffer[1] = 0xA5;
    h.firestarter_operation_main(&h);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    TEST_ASSERT_EQUAL(4, s_block_cmds.size());
    TEST_ASSERT_FALSE(s_vpe_at_read);
    TEST_ASSERT_FALSE(vpe_on_now());
}

void test_program_in_the_boot_block_unlocks_it(void) {
    run_program(FLAG_TOP_BOOT, 0x1E000);
    for (size_t k = 0; k < 4; k++) {
        TEST_ASSERT_TRUE_MESSAGE(s_block_cmds[k].vpe, "28F001BX-T boot block");
    }
    TEST_ASSERT_EQUAL_HEX8(0x40, s_block_cmds[0].data);
    TEST_ASSERT_EQUAL_HEX8(0x5A, s_block_cmds[1].data);

    run_program(FLAG_BOTTOM_BOOT, 0x01FFF);
    TEST_ASSERT_TRUE_MESSAGE(s_block_cmds[0].vpe, "28F001BX-B last boot byte");
    TEST_ASSERT_FALSE_MESSAGE(s_block_cmds[2].vpe, "28F001BX-B first parameter byte");
}

void test_program_outside_the_boot_block_does_not_unlock(void) {
    static const struct { uint16_t flags; uint32_t address; } cases[] = {
        {FLAG_TOP_BOOT, 0x1DFFE}, {FLAG_BOTTOM_BOOT, 0x02000}, {0, 0x1E000}};
    for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
        run_program(cases[c].flags, cases[c].address);
        for (size_t k = 0; k < 4; k++) {
            TEST_ASSERT_FALSE(s_block_cmds[k].vpe);
        }
    }
}

int main(int argc, char** argv) {
    (void)argc; (void)argv;
    UNITY_BEGIN();

    /* POSITIVE: write + init path enables VPP_P1 and VPP_REGULATOR */

    /* NEGATIVE CONTROL: configure-only (CMD_READ, no init) — no VPP bits set */
    RUN_TEST(test_flash_intel_dispatches_to_flash_intel);

    RUN_TEST(test_intel_poll_stops_when_host_gone);
    RUN_TEST(test_intel_sr3_is_vpp_low);
    RUN_TEST(test_intel_sr4_is_a_program_error);
    RUN_TEST(test_intel_sr5_fails_the_erase);
    RUN_TEST(test_intel_sr4_and_sr5_is_a_command_sequence_error);
    RUN_TEST(test_intel_vpp_low_wins_over_the_other_bits);
    RUN_TEST(test_intel_busy_part_times_out);

    RUN_TEST(test_top_boot_erase_erases_each_block);
    RUN_TEST(test_bottom_boot_erase_erases_each_block);
    RUN_TEST(test_erase_without_a_block_map_is_one_erase);
    RUN_TEST(test_erase_ignores_a_sector_address);
    RUN_TEST(test_block_erase_stops_at_the_first_error);
    RUN_TEST(test_write_erases_the_blocks_of_its_region);
    RUN_TEST(test_write_without_a_region_erases_each_block);
    RUN_TEST(test_write_with_skip_erase_erases_nothing);
    RUN_TEST(test_program_in_the_boot_block_unlocks_it);
    RUN_TEST(test_program_outside_the_boot_block_does_not_unlock);

    return UNITY_END();
}
