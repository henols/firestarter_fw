/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Protocol 0x05 (configure_flash_5v_page) against datasheet models of the
 * Atmel AT29C010A, the Winbond W29C020C and the SST SST29EE010
 * (_shared/ds_models/page_flash.h names every source page).
 *
 * Each test runs the real handler through the virtual socket and asserts what
 * the datasheet requires: the part holds the data, the part saw no break of a
 * datasheet rule, and the firmware reports the outcome. The clock checks only
 * minimum times (_shared/ds_socket.h): the time the AVR needs to run the code
 * is not on the clock, so a minimum wait that the firmware does not make with
 * a delay is reported even if the AVR is slow enough to meet it.
 *
 * The write and erase tests send no chip ID (chip_id = 0), so that the ID
 * step, which has its own tests, does not hide a write result.
 */

#include <Arduino.h>
#include <ArduinoFake.h>
#include <unity.h>

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/page_flash.h"
#include "firestarter.h"
#include "messages.h"

using namespace ds;

/* DIP32_SST39SF040 as the host sends it for a 128 KB part: A0-A16 on bus
 * lines 0-16, /WE on line 22. AT29C010A.pdf p. 1 and SST29EE010.pdf p. 5: /WE
 * is pin 31. */
static const bus_config_t BUS_128K = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}, 22);
/* The same for a 256 KB part: A17 on bus line 20. W29C020C.pdf p. 2: A17 is
 * pin 30. */
static const bus_config_t BUS_256K = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20}, 22);

static const Wiring NO_HIGH_VOLTAGE = {0, false};

/* AT29C010A.pdf p. 2 and p. 9: 128-byte sectors, t_WC 10 ms, t_BLC 150 us,
 * bytes not loaded are indeterminate. p. 12: PAUSE 10 mS after product ID
 * entry and exit; codes 1F/D5. The software chip erase is in an application
 * note that is not in the repository, so it is not modelled. */
static const PageFlashSpec AT29C010A = {"AT29C010A", "AT29C010A.pdf p.2 Program", "AT29C010A.pdf p.12",
                                        0x20000, 128, 10000, 150, 10000, 0, false, 0x1F, 0xD5, true};

/* W29C020C.pdf p. 3 and p. 12: 128-byte pages, T_WC 10 ms, T_BLC 200 us,
 * bytes not loaded become FF. p. 7: chip erase, Pause 50 mS. p. 8: Pause
 * 10 uS after product ID entry and exit; codes DA/45. */
static const PageFlashSpec W29C020C = {"W29C020C", "W29C020C.pdf p.3 Page Write Mode", "W29C020C.pdf p.8",
                                       0x40000, 128, 10000, 200, 10, 50000, true, 0xDA, 0x45, true};

/* SST29EE010.pdf p. 2 and p. 11 Table 13: 128-byte pages, T_WC 10 ms, the
 * load ends T_BLCO = 200 us after the last byte, bytes not loaded become FFH,
 * T_IDA 10 us, T_SCE 20 ms. No boot blocks. */
static const PageFlashSpec SST29EE010 = {"SST29EE010", "SST29EE010.pdf p.2 Write", "SST29EE010.pdf p.11 Table 13",
                                         0x20000, 128, 10000, 200, 10, 20000, true, 0xBF, 0x07, false};

static uint8_t pattern(uint32_t i) {
    return (uint8_t)(i * 53u + 11u);
}

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

static firestarter_handle_t handle_for(const PageFlashSpec& spec, uint8_t cmd, const bus_config_t& bus) {
    firestarter_handle_t h = make_handle(0x05, cmd, 32, spec.size, bus);
    h.page_size = (uint16_t)spec.page_size;
    return h;
}

/* Writes `len` bytes of pattern() at `start` and asserts that the part holds
 * them, that no datasheet rule was broken and that the part is idle at the end
 * of the command. */
static void assert_write(const PageFlashSpec& spec, const bus_config_t& bus, uint32_t start, uint32_t len,
                         PageFlash& chip) {
    attach(&chip, bus, NO_HIGH_VOLTAGE);
    std::vector<uint8_t> data(len);
    for (uint32_t i = 0; i < len; i++) {
        data[i] = pattern(i);
    }
    firestarter_handle_t h = handle_for(spec, CMD_WRITE, bus);
    uint8_t rc = run(&h, start, data.data(), len);

    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    for (uint32_t i = 0; i < len; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), chip.mem[start + i], "the part must hold the written byte");
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(len / spec.page_size, chip.pages_stored, "one write cycle per page");
    TEST_ASSERT_TRUE_MESSAGE(chip.idle(now_us()), "the last write cycle must be over when the command ends");
}

/* AT29C010A.pdf p. 2 "Program": the whole 128-byte sector is loaded, then
 * programmed in t_WC. p. 10: with AA/55/A0 before each sector, and note 2:
 * the part is in the data protect state after the program cycle. */
void test_at29c010a_write_of_four_sectors(void) {
    PageFlash chip(AT29C010A);
    memset(chip.mem.data(), 0x00, 0x400);
    assert_write(AT29C010A, BUS_128K, 0, 512, chip);
    TEST_ASSERT_TRUE_MESSAGE(chip.sdp_enabled, "AT29C010A.pdf p.10 note 2: data protect after the program cycle");
}

/* AT29C010A.pdf p. 2: "If a byte of data within a sector is to be changed,
 * data for the entire sector must be loaded"; p. 9 note 3: bytes not loaded
 * are indeterminate. A write that is not whole sectors must not reach the
 * part. */
void test_at29c010a_write_that_is_not_whole_sectors_is_refused(void) {
    PageFlash chip(AT29C010A);
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    attach(&chip, BUS_128K, NO_HIGH_VOLTAGE);
    uint8_t data[64];
    memset(data, 0x00, sizeof(data));
    firestarter_handle_t h = handle_for(AT29C010A, CMD_WRITE, BUS_128K);
    uint8_t rc = run(&h, 0x40, data, sizeof(data));
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "a part sector write must be refused");
    TEST_ASSERT_TRUE_MESSAGE(sent(MSG_ERR_FL4_PAGE_ALIGN), ids_text().c_str());
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, chip.write_cycles, "no write cycle may start");
    TEST_ASSERT_EQUAL_HEX8(0x5A, chip.mem[0x40]);
}

/* W29C020C.pdf p. 3: "shipped with the software data protection enabled";
 * each page load starts with AA/55/A0 (p. 6). A17 is bus line 20, so a write
 * at the top of the part checks that line. */
void test_w29c020c_write_with_sdp_enabled_at_the_top_of_the_part(void) {
    PageFlash chip(W29C020C);
    chip.sdp_enabled = true;
    memset(chip.mem.data(), 0x00, 0x20000);  /* old data in the lower half */
    assert_write(W29C020C, BUS_256K, 0x40000 - 256, 256, chip);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, chip.mem[0x1FF00], "A17 must select the upper half");
}

/* SST29EE010.pdf p. 2 "Write" and p. 6 Table 4: AA/55/A0 and up to 128
 * bytes of one page (A7-A16), then T_WC. */
void test_sst29ee010_write(void) {
    PageFlash chip(SST29EE010);
    assert_write(SST29EE010, BUS_128K, 0x1F000, 384, chip);
    TEST_ASSERT_TRUE_MESSAGE(chip.sdp_enabled, "SST29EE010.pdf p.2: the SDP write command leaves SDP on");
}

/* W29C020C.pdf p. 7: the six-byte chip erase, then "Pause 50 mS". */
void test_w29c020c_chip_erase(void) {
    PageFlash chip(W29C020C);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    attach(&chip, BUS_256K, NO_HIGH_VOLTAGE);
    firestarter_handle_t h = handle_for(W29C020C, CMD_ERASE, BUS_256K);
    uint8_t rc = run(&h, 0, nullptr, 0);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, chip.chip_erases, "W29C020C.pdf p.7: one software chip erase");
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x3FFFF]);
    TEST_ASSERT_TRUE_MESSAGE(chip.idle(now_us()), "W29C020C.pdf p.7: the erase must be over when the command ends");
}

/* SST29EE010.pdf p. 6 Table 4 (Software Chip-Erase) and p. 11 Table 13:
 * T_SCE 20 ms. */
void test_sst29ee010_chip_erase(void) {
    PageFlash chip(SST29EE010);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    attach(&chip, BUS_128K, NO_HIGH_VOLTAGE);
    firestarter_handle_t h = handle_for(SST29EE010, CMD_ERASE, BUS_128K);
    uint8_t rc = run(&h, 0, nullptr, 0);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, chip.chip_erases, "SST29EE010.pdf p.6 Table 4: one software chip erase");
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x1FFFF]);
    TEST_ASSERT_TRUE_MESSAGE(chip.idle(now_us()), "SST29EE010.pdf p.11: T_SCE must be over when the command ends");
}

/* W29C020C.pdf p. 4: "Once the boot block programming lockout feature is
 * activated, the chip erase function will be disabled." The erase must fail;
 * it must not report a blank part. */
void test_w29c020c_chip_erase_with_a_locked_boot_block_fails(void) {
    PageFlash chip(W29C020C);
    chip.upper_boot_block_locked = true;
    memset(chip.mem.data(), 0x00, chip.mem.size());
    attach(&chip, BUS_256K, NO_HIGH_VOLTAGE);
    firestarter_handle_t h = handle_for(W29C020C, CMD_ERASE, BUS_256K);
    uint8_t rc = run(&h, 0, nullptr, 0);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "W29C020C.pdf p.4: the chip erase is disabled");
    TEST_ASSERT_EQUAL_UINT32(0, chip.chip_erases);
}

/* W29C020C.pdf p. 4 and p. 8 note (4): in product ID mode, address 00002
 * reads FF when the lockout of the first 8 KB is on, FE when the block can be
 * programmed. AT29C010A.pdf p. 4 gives the same codes. A locked block must
 * be reported as locked (decode 0x01). */
void test_w29c020c_lock_status_reports_a_locked_boot_block(void) {
    DS_KNOWN_FAILURE("#259", "boot block lock decode is inverted");
    PageFlash chip(W29C020C);
    chip.lower_boot_block_locked = true;
    attach(&chip, BUS_256K, NO_HIGH_VOLTAGE);
    firestarter_handle_t h = handle_for(W29C020C, CMD_LOCK_STATUS, BUS_256K);
    run(&h, 0, nullptr, 0);
    std::vector<uint8_t> p;
    TEST_ASSERT_TRUE_MESSAGE(sent_params(MSG_DATA_PROTECTION_STATUS, &p) && p.size() >= 2, ids_text().c_str());
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, p[0], "the raw byte the part returned");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, p[1], "W29C020C.pdf p.8 note (4): FF = lockout on; the decode must say locked");
}

/* AT29C010A.pdf p. 12 "Software Product Identification Entry": AA/55/90,
 * then PAUSE 10 mS before the ID read; the exit AA/55/F0 is followed by
 * PAUSE 10 mS. Codes 1F/D5 (note 5). */
void test_at29c010a_chip_id_waits_after_entry_and_exit(void) {
    DS_KNOWN_FAILURE("#260", "no 10 ms t_IDA wait");
    PageFlash chip(AT29C010A);
    attach(&chip, BUS_128K, NO_HIGH_VOLTAGE);
    firestarter_handle_t h = handle_for(AT29C010A, CMD_CHECK_CHIP_ID, BUS_128K);
    h.chip_id = 0x1FD5;
    uint8_t rc = run(&h, 0, nullptr, 0);
    elapse_us(1);  /* the next command: any access after the exit */
    chip.read(0, now_us());
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
}

/* W29C020C.pdf p. 8: Pause 10 uS after product ID entry, before the read of
 * DA/45 at 00000/00001, and after the exit. */
void test_w29c020c_chip_id_waits_after_entry(void) {
    DS_KNOWN_FAILURE("#260", "no 10 us t_IDA wait");
    PageFlash chip(W29C020C);
    attach(&chip, BUS_256K, NO_HIGH_VOLTAGE);
    firestarter_handle_t h = handle_for(W29C020C, CMD_CHECK_CHIP_ID, BUS_256K);
    h.chip_id = 0xDA45;
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_at29c010a_write_of_four_sectors);
    RUN_TEST(test_at29c010a_write_that_is_not_whole_sectors_is_refused);
    RUN_TEST(test_w29c020c_write_with_sdp_enabled_at_the_top_of_the_part);
    RUN_TEST(test_sst29ee010_write);
    RUN_TEST(test_w29c020c_chip_erase);
    RUN_TEST(test_sst29ee010_chip_erase);
    RUN_TEST(test_w29c020c_chip_erase_with_a_locked_boot_block_fails);
    RUN_TEST(test_w29c020c_lock_status_reports_a_locked_boot_block);
    RUN_TEST(test_at29c010a_chip_id_waits_after_entry_and_exit);
    RUN_TEST(test_w29c020c_chip_id_waits_after_entry);
    return UNITY_END();
}
