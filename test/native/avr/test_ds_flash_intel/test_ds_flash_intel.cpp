/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Protocol 0x10 (configure_flash_intel) against datasheet models of the
 * Intel 28F001BX-T (status-register algorithm) and the Intel 28F010
 * (Quick Pulse Programming and Quick Erase). _shared/ds_models/intel28f.h
 * names every source page.
 *
 * The chip database gives protocol 0x10 to 39 rows. P28F001BX-T and -B are
 * 28F001BX parts. Most of the others (AM28F010, P28F010, CAT28F010,
 * TMS28F010 and more) are 28F010-class parts with no write state machine:
 * they need the 28F010 algorithm.
 *
 * Each test runs the real handler through the virtual socket and asserts what
 * the datasheet requires. The clock checks only minimum times
 * (_shared/ds_socket.h).
 */

#include <Arduino.h>
#include <ArduinoFake.h>
#include <unity.h>

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/intel28f.h"
#include "firestarter.h"
#include "messages.h"

using namespace ds;

/* DIP32_28F020 as the host sends it: A0-A16 on bus lines 0-16, /WE on line
 * 22, VPP on line 21 (socket pin 1). 28F001BX.pdf p. 8 shows both pinouts:
 * pin 1 VPP, pin 31 WE#. */
static const bus_config_t BUS_28F010 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}, 22, 21);

/* The same pin map with pin 30 (bus line 20) held high. 28F001BX.pdf p. 7:
 * pin 30 is RP#, and RP# low puts the part in deep power-down. The host pin
 * map for P28F001BX-T/-B does not hold it high; that is a host database
 * finding (DATASHEET_TESTS.md), so this suite gives the part the level the
 * datasheet requires and tests the firmware. */
static const bus_config_t BUS_28F001BX =
    pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}, 22, 21, (uint32_t)1 << 20);

static const Wiring VPP_ON_PIN_1 = {CTRL_VPP_P1_ENABLE, false};
/* 28F001BX.pdf p. 12 note 8: the boot block also accepts /OE at VHH. */
static const Wiring VPP_ON_PIN_1_OR_OE = {CTRL_VPP_P1_ENABLE, false, CTRL_VPE_ENABLE};

/* 28F001BX.pdf p. 12 Table 2 note 5: device code 94H (-T). p. 31 tWHQV1 15 us.
 * p. 32 10.7 typical erase: boot and parameter 2.1 s, main 3.8 s. */
static const Wsm28FSpec P28F001BX_T = {"28F001BX-T", 0x20000, true, 0x94, 15, 2100000ULL, 2100000ULL, 3800000ULL};

/* 28F010.pdf p. 8: manufacturer 89H, device B4H. */
static const QuickPulse28FSpec P28F010 = {"28F010", 0x20000, 0x89, 0xB4};

void setUp(void) {
    install_fakes();
    set_rail_mv(12000);
}

void tearDown(void) {}

static firestarter_handle_t handle_for(uint32_t size, uint8_t cmd, const bus_config_t& bus) {
    firestarter_handle_t h = make_handle(0x10, cmd, 32, size, bus);
    h.vpp_mv = 12000;
    return h;
}

static uint8_t pattern(uint32_t i) {
    return (uint8_t)(i * 71u + 13u);
}

static uint8_t write_pattern(firestarter_handle_t* h, uint32_t start, uint32_t len) {
    std::vector<uint8_t> data(len);
    for (uint32_t i = 0; i < len; i++) {
        data[i] = pattern(i);
    }
    return run(h, start, data.data(), len);
}

/* 28F001BX.pdf p. 14 Table 3 (40H + PD), p. 19 Figure 8: program, poll SR.7,
 * check SR.3 and SR.4, and return to read array (FFH) with VPP off. */
void test_28f001bx_write_programs_each_byte(void) {
    Wsm28F chip(P28F001BX_T);
    attach(&chip, BUS_28F001BX, VPP_ON_PIN_1);
    firestarter_handle_t h = handle_for(P28F001BX_T.size, CMD_WRITE, BUS_28F001BX);
    uint8_t rc = write_pattern(&h, 0x100, 256);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    for (uint32_t i = 0; i < 256; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), chip.mem[0x100 + i], "the part must hold the written byte");
    }
    TEST_ASSERT_TRUE_MESSAGE(chip.in_read_array_mode(), "28F001BX.pdf p.19 Figure 8: end in read array mode");
    /* No end-state check: the 28F001BX datasheet gives no rule for VPP when
     * the command ends, and command_done() switches the regulator off. */
}

/* 28F001BX.pdf p. 14 "Intelligent Identifier Command": 90H, then 89H at
 * 00000H and 94H at 00001H; it works with VPP low. */
void test_28f001bx_check_chip_id(void) {
    Wsm28F chip(P28F001BX_T);
    attach(&chip, BUS_28F001BX, VPP_ON_PIN_1);
    firestarter_handle_t h = handle_for(P28F001BX_T.size, CMD_CHECK_CHIP_ID, BUS_28F001BX);
    h.chip_id = 0x8994;
    uint8_t rc = run(&h, 0, nullptr, 0);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_TRUE_MESSAGE(chip.in_read_array_mode(), "28F001BX.pdf p.14: a valid command ends identifier mode");
}

/* 28F001BX.pdf p. 15 4.5: "Erase is executed one block at a time", with an
 * address in the block (BA). p. 11 Figure 6: the -T part has four blocks;
 * p. 12 note 8: the boot block needs RP# or /OE at VHH. An erase of the
 * part must leave every block blank, or fail. */
void test_28f001bx_erase_leaves_the_part_blank(void) {
    DS_KNOWN_FAILURE("#261", "only the block at address 0 is erased");
    Wsm28F chip(P28F001BX_T);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    attach(&chip, BUS_28F001BX, VPP_ON_PIN_1_OR_OE);
    firestarter_handle_t h = handle_for(P28F001BX_T.size, CMD_ERASE, BUS_28F001BX);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_NO_VIOLATIONS(chip);
    if (rc == RESPONSE_CODE_ERROR) {
        return;
    }
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0x00000], "main block (28F001BX.pdf p.11 Figure 6)");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0x1C000], "28F001BX.pdf p.15: one block per erase; parameter block 1C000 is not erased");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0x1D000], "28F001BX.pdf p.15: one block per erase; parameter block 1D000 is not erased");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0x1E000], "28F001BX.pdf p.15: one block per erase; boot block 1E000 is not erased");
}

/* 28F001BX.pdf p. 32 10.7 "Erase and Programming Performance": main block
 * erase 20.9 s max. A part that erases within the maximum is a good part. */
void test_28f001bx_main_block_erase_that_takes_the_datasheet_maximum_succeeds(void) {
    DS_KNOWN_FAILURE("#262", "erase timeout 15 s, max 20.9 s");
    Wsm28FSpec slow = P28F001BX_T;
    slow.main_erase_us = 20900000ULL;
    Wsm28F chip(slow);
    memset(chip.mem.data(), 0x00, 0x100);
    attach(&chip, BUS_28F001BX, VPP_ON_PIN_1_OR_OE);
    firestarter_handle_t h = handle_for(slow.size, CMD_ERASE, BUS_28F001BX);
    uint8_t rc = run(&h, 0, nullptr, 0);
    std::string msg = "28F001BX.pdf p.32: main block erase max 20.9 s; the firmware gave up first. " + ids_text();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, msg.c_str());
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
}

/* 28F001BX.pdf p. 12 Table 2 note 8: "Program or erase the boot block by
 * holding RP# at VHH or toggling OE# to VHH". p. 4 (revision -006): with RP#
 * at VIH a boot block program sets the program status bit. The shield can
 * put the regulated rail on /OE (CTRL_VPE_ENABLE). */
void test_28f001bx_write_in_the_boot_block(void) {
    DS_KNOWN_FAILURE("#263", "/OE is never raised to VHH");
    Wsm28F chip(P28F001BX_T);
    attach(&chip, BUS_28F001BX, VPP_ON_PIN_1_OR_OE);
    firestarter_handle_t h = handle_for(P28F001BX_T.size, CMD_WRITE, BUS_28F001BX);
    uint8_t rc = write_pattern(&h, 0x1E000, 16);
    std::string msg = "28F001BX.pdf p.12 note 8: the boot block needs RP# or /OE at VHH. " + ids_text();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, msg.c_str());
    DS_ASSERT_NO_VIOLATIONS(chip);
    for (uint32_t i = 0; i < 16; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), chip.mem[0x1E000 + i], "the part must hold the written byte");
    }
}

/* 28F001BX.pdf p. 16 Table 4: SR.3 = 1, "VPP Low Detect; Operation Abort".
 * The write must fail with the VPP message, clear the status register (50H)
 * and return to read array. */
void test_28f001bx_vpp_low_status_fails_the_write(void) {
    Wsm28F chip(P28F001BX_T);
    chip.vpp_pin_open = true;
    attach(&chip, BUS_28F001BX, VPP_ON_PIN_1);
    firestarter_handle_t h = handle_for(P28F001BX_T.size, CMD_WRITE, BUS_28F001BX);
    uint8_t rc = write_pattern(&h, 0, 4);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "28F001BX.pdf p.16 Table 4: SR.3 = VPP low");
    TEST_ASSERT_TRUE_MESSAGE(sent(MSG_ERR_INTEL_VPP), ids_text().c_str());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, chip.programs, "no program after the failure");
    TEST_ASSERT_TRUE_MESSAGE(chip.in_read_array_mode(), "end in read array mode");
    /* No end-state check: the 28F001BX datasheet gives no rule for VPP when
     * the command ends, and command_done() switches the regulator off. */
}

/* 28F001BX.pdf p. 19 Figure 8: SR.4 = 1 is "Byte Program Error". */
void test_28f001bx_program_error_fails_the_write(void) {
    Wsm28F chip(P28F001BX_T);
    chip.failing_addresses.insert(2);
    attach(&chip, BUS_28F001BX, VPP_ON_PIN_1);
    firestarter_handle_t h = handle_for(P28F001BX_T.size, CMD_WRITE, BUS_28F001BX);
    uint8_t rc = write_pattern(&h, 0, 8);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "28F001BX.pdf p.19 Figure 8: SR.4 = byte program error");
    TEST_ASSERT_TRUE_MESSAGE(sent(MSG_ERR_INTEL_PROGRAM), ids_text().c_str());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(3, chip.programs, "no program after the failing byte");
    TEST_ASSERT_TRUE_MESSAGE(chip.in_read_array_mode(), "end in read array mode");
}

/* 28F010.pdf p. 11 Figure 5 "Quick Pulse Programming Algorithm": 40H, PA/PD,
 * wait tWHWH1 (10 us), C0H (Program Verify), wait tWHGL, read and compare,
 * up to 25 pulses; then 00H (read). The part has no status register. */
void test_28f010_write_with_quick_pulse_programming(void) {
    DS_KNOWN_FAILURE("#264", "28F001BX algorithm used on a 28F010");
    QuickPulse28F chip(P28F010);
    attach(&chip, BUS_28F010, VPP_ON_PIN_1);
    firestarter_handle_t h = handle_for(P28F010.size, CMD_WRITE, BUS_28F010);
    uint8_t rc = write_pattern(&h, 0x100, 16);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    for (uint32_t i = 0; i < 16; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), chip.mem[0x100 + i], "28F010.pdf p.11 Figure 5: the byte must program");
    }
}

/* 28F010.pdf p. 12 Figure 6 "Quick Erase Algorithm": program every byte to
 * 00H, then 20H 20H, wait tWHWH2 (9.5 ms), A0H at the address to verify,
 * wait tWHGL, read FFH, up to 1000 pulses. p. 8 Table 3: the erase command is
 * 20H then 20H. */
void test_28f010_erase_with_quick_erase(void) {
    DS_KNOWN_FAILURE("#264", "20H D0H sent, 28F010 needs 20H 20H");
    QuickPulse28F chip(P28F010);
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    attach(&chip, BUS_28F010, VPP_ON_PIN_1);
    firestarter_handle_t h = handle_for(P28F010.size, CMD_ERASE, BUS_28F010);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0], "28F010.pdf p.12 Figure 6: the part must be erased");
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x1FFFF]);
}

/* 28F010.pdf p. 8: "When low voltage is applied to the VPP pin, the contents
 * of the command register default to 00H, enabling read-only operations."
 * The 90H identifier command needs VPP high (or A9 at VID, p. 7 Table 2).
 * The ID must read 89H/B4H. */
void test_28f010_check_chip_id(void) {
    DS_KNOWN_FAILURE("#264", "90H sent with VPP low");
    QuickPulse28F chip(P28F010);
    memset(chip.mem.data(), 0x00, 2);
    attach(&chip, BUS_28F010, {CTRL_VPP_P1_ENABLE, true});
    firestarter_handle_t h = handle_for(P28F010.size, CMD_CHECK_CHIP_ID, BUS_28F010);
    h.chip_id = 0x89B4;
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_NO_VIOLATIONS(chip);
    std::string msg = "28F010.pdf p.8: with VPP low the 90H command is not decoded. " + ids_text();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, msg.c_str());
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_28f001bx_write_programs_each_byte);
    RUN_TEST(test_28f001bx_check_chip_id);
    RUN_TEST(test_28f001bx_erase_leaves_the_part_blank);
    RUN_TEST(test_28f001bx_main_block_erase_that_takes_the_datasheet_maximum_succeeds);
    RUN_TEST(test_28f001bx_write_in_the_boot_block);
    RUN_TEST(test_28f001bx_vpp_low_status_fails_the_write);
    RUN_TEST(test_28f001bx_program_error_fails_the_write);
    RUN_TEST(test_28f010_write_with_quick_pulse_programming);
    RUN_TEST(test_28f010_erase_with_quick_erase);
    RUN_TEST(test_28f010_check_chip_id);
    return UNITY_END();
}
