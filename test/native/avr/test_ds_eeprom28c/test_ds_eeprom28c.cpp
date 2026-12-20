/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Protocol 0x0D (configure_eeprom28c) against datasheet models of the Atmel
 * AT28C256 and AT28C64B, the Catalyst CAT28C64B and the Xicor X2864A
 * (_shared/ds_models/eeprom28c.h names every source page).
 *
 * Each test runs the real handler through the virtual socket and asserts what
 * the datasheet requires: the part holds the data, the part saw no break of a
 * datasheet rule, and the firmware reports the outcome. The clock checks only
 * minimum times (_shared/ds_socket.h). The maximum t_BLC (150 us on the
 * AT28C256, 20 us on the X2864A) depends on the speed of the AVR and is not
 * checked here.
 *
 * No chip-ID test: AT28C256.pdf p. 11 "Device Identification" describes 64
 * user bytes at 7FC0H-7FFFH with A9 at 12 V, not a manufacturer code, and no
 * 0x0D row in the chip database enables chip_id_check.
 */

#include <Arduino.h>
#include <ArduinoFake.h>
#include <unity.h>

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/eeprom28c.h"
#include "firestarter.h"
#include "messages.h"

using namespace ds;

/* DIP28_28C256 as the host sends it: A0-A13 on bus lines 0-13, A14 on line 15,
 * /WE on line 14. AT28C256.pdf p. 4: A14 is pin 1, /WE pin 27. */
static const bus_config_t BUS_32K = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 15}, 14);
/* DIP28_28C64: A0-A12 on bus lines 0-12, /WE on line 14. AT28C64B.pdf p. 2 and
 * X2864A.pdf p. 1: pin 1 is not an address (RDY/BUSY or NC). */
static const bus_config_t BUS_8K = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, 14);

static const Wiring NO_HIGH_VOLTAGE = {0, false};

/* AT28C256.pdf p. 6: 64-byte page. p. 14 Table 6-4: t_WC 10 ms max, t_BLC
 * 150 us max. AT28C_Software_Chip_Erase.pdf p. 1: t_EC 20 ms max. */
static const Eeprom28Spec AT28C256 = {"AT28C256", "AT28C256.pdf p.10 Device Operation", 0x8000, 64, 10000, 150, 0,
                                      true, true, 20000};

/* AT28C64B.pdf p. 3: 64-byte page (A6-A12). p. 9: t_WC 10 ms, t_BLC 150 us.
 * p. 10: SDP at 1555H/0AAAH, the 13 address bits of the part. */
static const Eeprom28Spec AT28C64B = {"AT28C64B", "AT28C64B.pdf p.3 Page Write", 0x2000, 64, 10000, 150, 0,
                                      true, false, 0};

/* CAT28C64B.pdf p. 8: 32-byte page (A5-A12). p. 6: t_WC 5 ms, t_BLC 100 us
 * max. p. 10-11 Figures 9 and 10: SDP at 1555/0AAA. */
static const Eeprom28Spec CAT28C64B = {"CAT28C64B", "CAT28C64B.pdf p.8 Page Write", 0x2000, 32, 5000, 100, 0,
                                       true, false, 0};

/* X2864A.pdf p. 6: t_WC 10 ms max, t_BLC 3 us min and 20 us max. p. 7: a
 * 16-byte page (A4-A12); write protection is noise protection, VCC sense and
 * write inhibit only. The part has no SDP and no software chip erase. */
static const Eeprom28Spec X2864A = {"X2864A", "X2864A.pdf p.7 Page Write Operation", 0x2000, 16, 10000, 20, 3,
                                    false, false, 0};

static uint8_t pattern(uint32_t i) {
    return (uint8_t)(i * 29u + 3u);
}

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

static firestarter_handle_t handle_for(const Eeprom28Spec& spec, uint8_t cmd, const bus_config_t& bus) {
    firestarter_handle_t h = make_handle(0x0D, cmd, 28, spec.size, bus);
    h.page_size = (uint16_t)spec.page_size;
    return h;
}

/* Writes `len` bytes of pattern() at `start` and asserts that the part holds
 * them, that no datasheet rule was broken and that the part is idle at the end
 * of the command. */
static void assert_write(const Eeprom28Spec& spec, const bus_config_t& bus, uint32_t start, uint32_t len,
                         uint16_t flags, Eeprom28& chip) {
    attach(&chip, bus, NO_HIGH_VOLTAGE);
    std::vector<uint8_t> data(len);
    for (uint32_t i = 0; i < len; i++) {
        data[i] = pattern(i);
    }
    firestarter_handle_t h = handle_for(spec, CMD_WRITE, bus);
    h.ctrl_flags = flags;
    uint8_t rc = run(&h, start, data.data(), len);

    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    for (uint32_t i = 0; i < len; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), chip.mem[start + i], "the part must hold the written byte");
    }
    TEST_ASSERT_TRUE_MESSAGE(chip.idle(now_us()), "the last write cycle must be over when the command ends");
}

/* AT28C256.pdf p. 10 "Software Data Protection" and p. 17 6.12: with SDP
 * enabled, the part stores nothing until the six-byte disable sequence runs.
 * p. 10: each page load is one write cycle. A 128-byte write is one disable
 * cycle and two page cycles. */
void test_at28c256_write_disables_sdp_and_writes_two_pages(void) {
    Eeprom28 chip(AT28C256);
    chip.sdp_enabled = true;
    assert_write(AT28C256, BUS_32K, 0, 128, 0, chip);
    TEST_ASSERT_FALSE_MESSAGE(chip.sdp_enabled, "AT28C256.pdf p.17 6.12: the disable sequence must leave SDP off");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(3, chip.write_cycles, "AT28C256.pdf p.10: one disable cycle and one cycle per page");
}

/* AT28C256.pdf p. 10 "Page Write": all bytes of one load must have the same
 * A14-A6. A write that starts in the middle of a page must end each load at
 * the page boundary. */
void test_at28c256_unaligned_write_keeps_each_load_in_one_page(void) {
    Eeprom28 chip(AT28C256);
    assert_write(AT28C256, BUS_32K, 0x30, 100, 0, chip);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1 + 3, chip.write_cycles, "AT28C256.pdf p.10: 0x30-0x3F, 0x40-0x7F, 0x80-0x93");
}

/* AT28C256.pdf p. 4: pin 1 is A14 (bus line 15 in DIP28_28C256). A write of
 * two host blocks at the top of the part checks the A14 line and the page
 * loads that cross a host block. */
void test_at28c256_write_of_two_host_blocks_at_the_top_of_the_part(void) {
    Eeprom28 chip(AT28C256);
    memset(chip.mem.data(), 0x00, 0x4000);  /* old data in the lower half */
    assert_write(AT28C256, BUS_32K, 0x8000 - 1024, 1024, 0, chip);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, chip.mem[0x3C00], "A14 must select the upper half, not the lower");
}

/* AT28C64B.pdf p. 10 "Software Data Protection Algorithm": 1555H/0AAAH on
 * A12-A0. The firmware sends 5555/2AAA; the part decodes only A12-A0. */
void test_at28c64b_write_disables_sdp_on_13_address_bits(void) {
    Eeprom28 chip(AT28C64B);
    chip.sdp_enabled = true;
    assert_write(AT28C64B, BUS_8K, 0x100, 256, 0, chip);
    TEST_ASSERT_FALSE_MESSAGE(chip.sdp_enabled, "AT28C64B.pdf p.10: the disable sequence must leave SDP off");
}

/* CAT28C64B.pdf p. 8: "from 1 to 32 bytes" per page write, A5-A12 select the
 * page. p. 6: t_WC 5 ms, t_BLC 100 us. p. 11 Figure 10: SDP disable. */
void test_cat28c64b_write_with_32_byte_pages(void) {
    Eeprom28 chip(CAT28C64B);
    chip.sdp_enabled = true;
    assert_write(CAT28C64B, BUS_8K, 0x1F00, 256, 0, chip);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1 + 8, chip.write_cycles, "CAT28C64B.pdf p.8: one disable cycle and 8 pages of 32");
}

/* X2864A.pdf p. 7: no SDP; "two to sixteen bytes" per page, A4-A12 must not
 * change. p. 6: t_BLC min 3 us. The host sends FLAG_SKIP_SDP_UNLOCK for a part
 * without SDP. */
void test_x2864a_write_with_16_byte_pages(void) {
    Eeprom28 chip(X2864A);
    assert_write(X2864A, BUS_8K, 0x0000, 96, FLAG_SKIP_SDP_UNLOCK, chip);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(6, chip.write_cycles, "X2864A.pdf p.7: 96 bytes are 6 pages of 16");
}

/* X2864A.pdf p. 7: the part has no software command decoder and no software
 * chip erase ("Mass chip program and erase modes ... Additional information
 * is available from Xicor"). An erase command must either leave the part
 * blank or fail. It must not report success and leave the old data, or write
 * the command bytes into the array. */
void test_x2864a_erase_leaves_the_part_blank_or_fails(void) {
    DS_KNOWN_FAILURE("#258", "X2864A has no software erase");
    Eeprom28 chip(X2864A);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    attach(&chip, BUS_8K, NO_HIGH_VOLTAGE);
    firestarter_handle_t h = handle_for(X2864A, CMD_ERASE, BUS_8K);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    if (rc == RESPONSE_CODE_ERROR) {
        return;
    }
    char msg[200];
    snprintf(msg, sizeof(msg),
             "X2864A.pdf p.7: no software chip erase. The firmware reported success; 0x0000=0x%02X 0x1555=0x%02X "
             "0x0AAA=0x%02X",
             chip.mem[0], chip.mem[0x1555], chip.mem[0x0AAA]);
    for (uint32_t a = 0; a < chip.mem.size(); a++) {
        if (chip.mem[a] != 0xFF) {
            TEST_FAIL_MESSAGE(msg);
        }
    }
}

/* AT28C_Software_Chip_Erase.pdf p. 1: the six-byte code AA/55/80/AA/55/10 at
 * 5555/2AAA erases every byte to FFH in t_EC (20 ms max), and note 2: no byte
 * load is allowed until the erase cycle ends. AT28C256.pdf p. 11 "Optional
 * Chip Erase Mode" refers to this note. */
void test_at28c256_software_chip_erase(void) {
    Eeprom28 chip(AT28C256);
    chip.sdp_enabled = true;
    memset(chip.mem.data(), 0x00, chip.mem.size());
    attach(&chip, BUS_32K, NO_HIGH_VOLTAGE);
    firestarter_handle_t h = handle_for(AT28C256, CMD_ERASE, BUS_32K);
    uint8_t rc = run(&h, 0, nullptr, 0);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, chip.chip_erases, "AT28C_Software_Chip_Erase.pdf p.1: one software chip erase");
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x5555]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x7FFF]);
    TEST_ASSERT_TRUE_MESSAGE(chip.idle(now_us()),
                             "AT28C_Software_Chip_Erase.pdf p.1 note 2: t_EC must be over when the command ends");
}

/* AT28C256.pdf p. 16 6.11 note 2: AA/55/A0 at 5555/2AAA/5555 turns SDP on
 * at the end of the write cycle, even with no data loaded. The lock must not
 * write data. */
void test_at28c256_sdp_lock_enables_protection(void) {
    Eeprom28 chip(AT28C256);
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    attach(&chip, BUS_32K, NO_HIGH_VOLTAGE);
    firestarter_handle_t h = handle_for(AT28C256, CMD_SDP_LOCK, BUS_32K);
    uint8_t rc = run(&h, 0, nullptr, 0);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    elapse_us(20000);
    TEST_ASSERT_TRUE_MESSAGE(chip.idle(now_us()), "the enable write cycle must end");
    TEST_ASSERT_TRUE_MESSAGE(chip.sdp_enabled, "AT28C256.pdf p.16 6.11 note 2: SDP must be on");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x5A, chip.mem[0x5555], "AT28C256.pdf p.10: command data is not written");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x5A, chip.mem[0x2AAA], "AT28C256.pdf p.10: command data is not written");
}

/* AT28C256.pdf p. 17 6.12 note 2: the six-byte sequence turns SDP off at the
 * end of the write period, even with no data loaded. */
void test_at28c256_sdp_unlock_disables_protection(void) {
    Eeprom28 chip(AT28C256);
    chip.sdp_enabled = true;
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    attach(&chip, BUS_32K, NO_HIGH_VOLTAGE);
    firestarter_handle_t h = handle_for(AT28C256, CMD_SDP_UNLOCK, BUS_32K);
    uint8_t rc = run(&h, 0, nullptr, 0);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    TEST_ASSERT_TRUE_MESSAGE(chip.idle(now_us()), "the disable write cycle must be over when the command ends");
    TEST_ASSERT_FALSE_MESSAGE(chip.sdp_enabled, "AT28C256.pdf p.17 6.12 note 2: SDP must be off");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x5A, chip.mem[0x5555], "AT28C256.pdf p.10: command data is not written");
}

/* AT28C256.pdf p. 10 "DATA Polling": when the write cycle ends, true data is
 * on all outputs. A byte that did not store reads back its old value, and the
 * write must fail. */
void test_at28c256_byte_that_does_not_store_fails_the_write(void) {
    Eeprom28 chip(AT28C256);
    chip.stuck_addresses.insert(0x05);
    attach(&chip, BUS_32K, NO_HIGH_VOLTAGE);
    std::vector<uint8_t> data(64);
    for (uint32_t i = 0; i < 64; i++) {
        data[i] = pattern(i);
    }
    firestarter_handle_t h = handle_for(AT28C256, CMD_WRITE, BUS_32K);
    uint8_t rc = run(&h, 0, data.data(), (uint32_t)data.size());
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "a byte that did not store must fail the write");
    TEST_ASSERT_TRUE_MESSAGE(sent(MSG_ERR_VERIFY), ids_text().c_str());
}

/* AT28C256.pdf p. 10 "DATA Polling" and p. 14 Table 6-4 (t_WC 10 ms max): a
 * part whose write cycle does not end shows the complement of DQ7 for ever.
 * The write must fail; it must not wait for ever or report success. */
void test_at28c256_write_cycle_that_never_ends_fails_the_write(void) {
    Eeprom28 chip(AT28C256);
    chip.cycle_never_ends = true;
    attach(&chip, BUS_32K, NO_HIGH_VOLTAGE);
    uint8_t data[4] = {0x01, 0x02, 0x03, 0x04};
    firestarter_handle_t h = handle_for(AT28C256, CMD_WRITE, BUS_32K);
    h.ctrl_flags = FLAG_SKIP_SDP_UNLOCK;
    uint8_t rc = run(&h, 0, data, sizeof(data));
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "a write cycle that never ends must fail the write");
    TEST_ASSERT_TRUE_MESSAGE(sent(MSG_ERR_EEPROM_TIMEOUT), ids_text().c_str());
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_at28c256_write_disables_sdp_and_writes_two_pages);
    RUN_TEST(test_at28c256_unaligned_write_keeps_each_load_in_one_page);
    RUN_TEST(test_at28c256_write_of_two_host_blocks_at_the_top_of_the_part);
    RUN_TEST(test_at28c64b_write_disables_sdp_on_13_address_bits);
    RUN_TEST(test_cat28c64b_write_with_32_byte_pages);
    RUN_TEST(test_x2864a_write_with_16_byte_pages);
    RUN_TEST(test_x2864a_erase_leaves_the_part_blank_or_fails);
    RUN_TEST(test_at28c256_software_chip_erase);
    RUN_TEST(test_at28c256_sdp_lock_enables_protection);
    RUN_TEST(test_at28c256_sdp_unlock_disables_protection);
    RUN_TEST(test_at28c256_byte_that_does_not_store_fails_the_write);
    RUN_TEST(test_at28c256_write_cycle_that_never_ends_fails_the_write);
    return UNITY_END();
}
