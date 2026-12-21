/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Protocol 0x06 (configure_flash_nor_unlock) against datasheet models of the
 * AMD Am29F040B, Am29F002BT, Hyundai HY29F040A and SST SST39SF040
 * (_shared/ds_models/nor_flash.h names every source page).
 *
 * Each test runs the real handler through the virtual socket and asserts what
 * the datasheet requires: the part holds the data, the part saw no break of a
 * datasheet rule, and the firmware reports the outcome. The clock checks only
 * minimum times (_shared/ds_socket.h).
 */

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/nor_flash.h"

using namespace ds;

/* DIP32_SST39SF040 as the host sends it: A0-A16 on bus lines 0-16, A17 on 20,
 * A18 on 21, /WE on 22. AM29F040B.pdf p. 4 and SST39SF0x0A.pdf p. 3 give the
 * same pins: A17 is pin 30, A18 pin 1 and /WE pin 31. */
static const bus_config_t BUS_512K = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 21}, 22);
/* The same pin map for a 256 KB part: no A18. */
static const bus_config_t BUS_256K = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20}, 22);

/* AM29F040B.pdf p. 7 Table 2: eight uniform 64 KB sectors, selected by A18-A16. */
static const uint32_t SECTORS_8X64K[] = {0x00000, 0x10000, 0x20000, 0x30000,
                                         0x40000, 0x50000, 0x60000, 0x70000};

/* AM29F002B.pdf p. 10 Table 2, top boot block: SA0-SA2 64 KB, SA3 32 KB,
 * SA4 and SA5 8 KB, SA6 16 KB. */
static const uint32_t SECTORS_002BT[] = {0x00000, 0x10000, 0x20000, 0x30000, 0x38000, 0x3A000, 0x3C000};

/* SST39SF0x0A.pdf p. 4 Table 2-1: AMS-A12 select a 4 KB sector. */
static const std::vector<uint32_t> SECTORS_SST_4K = [] {
    std::vector<uint32_t> starts(128);
    for (uint32_t i = 0; i < starts.size(); i++) {
        starts[i] = i * 0x1000;
    }
    return starts;
}();

/* AM29F040B.pdf p. 12 Table 4: unlock cycles at 555/2AA, and note 4: A18-A11
 * are don't care, so the part decodes A10-A0. p. 25: byte program 300 us max,
 * sector erase 8 s max, chip erase 64 s max (typical 8 s). */
static NorSpec AM29F040B = {
    "Am29F040B", "AM29F040B.pdf p.13 Figure 3", 0x80000, 0x7FF, 0x555, 0x2AA,
    SECTORS_8X64K, 8, 0x01, 0xA4, true,
    300, 300, 8000000ULL, 8000000ULL, 50, 0};

/* AM29F002B.pdf p. 17 Table 5 note 4: A17-A11 are don't care. p. 35: byte
 * program 300 us max, sector erase 8 s max, chip erase typical 7 s. */
static NorSpec AM29F002BT = {
    "Am29F002BT", "AM29F002B.pdf p.18 Figure 4", 0x40000, 0x7FF, 0x555, 0x2AA,
    SECTORS_002BT, 7, 0x01, 0xB0, true,
    300, 300, 8000000ULL, 7000000ULL, 50, 0};

/* HY29F040A.pdf p. 5 Table 3: eight 64 KB sectors. p. 7 Table 4: unlock at 5555H/2AAAH, note 2: A15-A11 are
 * don't care, so the part decodes A10-A0. p. 36: sector erase 15 s max, chip
 * erase 120 s max. */
static NorSpec HY29F040A = {
    "HY29F040A", "HY29F040A.pdf p.16 Data Polling", 0x80000, 0x7FF, 0x555, 0x2AA,
    SECTORS_8X64K, 8, 0xAD, 0xA4, true,
    300, 300, 15000000ULL, 8000000ULL, 50, 0};

/* SST39SF0x0A.pdf p. 8 Table 4-2: unlock at 5555H/2AAAH, note 1: address
 * format A14-A0. p. 11 Table 7-2: TBP 10 us, TSE 25 ms, TSCE 100 ms. SST parts
 * have no DQ5 (p. 6 lists DQ7 and DQ6 only). */
static NorSpec SST39SF040 = {
    "SST39SF040", "SST39SF0x0A.pdf p.6 3.6", 0x80000, 0x7FFF, 0x5555, 0x2AAA,
    SECTORS_SST_4K.data(), 128, 0xBF, 0xB7, false,
    10, 10, 25000ULL, 100000ULL, 0, 1};

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

/* Attaches the part (no VPP pin) and gives the command as the host sends it. */
static firestarter_handle_t command(NorFlash& chip, const bus_config_t& bus, uint8_t cmd) {
    attach(&chip, bus, NO_VPP);
    return make_handle(PROTO_FLASH_NOR_UNLOCK, cmd, 32, (uint32_t)chip.mem.size(), bus, DB_FLAGS_ERASABLE);
}

/* Programs `len` bytes of pattern() at `start` and asserts the part holds
 * them, with no datasheet rule broken. */
static void assert_write(NorFlash& chip, const bus_config_t& bus, uint32_t start, uint32_t len, uint16_t flags) {
    firestarter_handle_t h = command(chip, bus, CMD_WRITE);
    h.ctrl_flags |= flags;
    uint8_t rc = write_pattern(&h, start, len);

    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(len, chip.programs_started, "one Program command per byte");
    assert_holds(chip.mem, start, len);
    TEST_ASSERT_TRUE_MESSAGE(chip.in_read_mode(), "the part must be back in read mode");
}

/* AM29F040B.pdf p. 12 Table 4 (Program and Chip Erase rows, note 4) and p. 13
 * Figure 3: a write from address 0 with erase erases the chip and programs
 * every byte, each Program command decoded on A10-A0. */
void test_am29f040b_write_from_0_erases_the_chip_and_programs(void) {
    NorFlash chip(AM29F040B);
    memset(chip.mem.data(), 0x00, 0x100);  /* old data, so the erase must happen */
    memset(chip.mem.data() + 0x70000, 0x12, 0x10);
    assert_write(chip, BUS_512K, 0, 128, FLAG_CAN_ERASE);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, chip.chip_erases, "AM29F040B.pdf p.12 Table 4: one Chip Erase (AA/55/80/AA/55/10)");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0x70000], "the chip erase must reach the last sector");
}

/* AM29F040B.pdf p. 25 "Erase and Programming Performance": the chip erase
 * time is 64 s at most (8 s typical). A part that erases within the maximum
 * is a good part, and the firmware must wait for it. */
void test_am29f040b_chip_erase_that_takes_the_datasheet_maximum_succeeds(void) {
    DS_KNOWN_FAILURE("#265", "erase timeout 9 s, AM29F040B max 64 s");
    NorSpec slow = AM29F040B;
    slow.chip_erase_us = 64000000ULL;
    NorFlash slow_chip(slow);
    slow_chip.mem[0x1234] = 0x00;
    firestarter_handle_t h = command(slow_chip, BUS_512K, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    std::string msg = "AM29F040B.pdf p.25: chip erase max 64 s; the firmware gave up first. " + ids_text();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, msg.c_str());
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, slow_chip.mem[0x1234], "the part must be erased");
}

/* AM29F040B.pdf p. 12 Table 4 (Sector Erase: SA with 30h) and p. 25 (sector
 * erase 8 s max): an erase at a non-zero address erases that 64 KB sector and
 * nothing else. */
void test_am29f040b_sector_erase_erases_only_that_sector(void) {
    NorFlash chip(AM29F040B);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, BUS_512K, CMD_ERASE);
    uint8_t rc = run(&h, 0x20000, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, chip.sector_erases, "AM29F040B.pdf p.12 Table 4: one Sector Erase");
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x20000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x2FFFF]);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, chip.mem[0x1FFFF], "the sector below must stay programmed");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, chip.mem[0x30000], "the sector above must stay programmed");
}

/* AM29F040B.pdf p. 13 Figure 3 and p. 14 "DQ5: Exceeded Timing Limits": a
 * byte that does not program sets DQ5. The write must fail, and the reset
 * command (Table 4 note 6) must return the part to read mode. */
void test_am29f040b_byte_that_does_not_program_fails_and_resets_the_part(void) {
    NorFlash chip(AM29F040B);
    chip.failing_addresses.insert(3);
    uint8_t data[8] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x08};
    firestarter_handle_t h = command(chip, BUS_512K, CMD_WRITE);
    uint8_t rc = run(&h, 0, data, sizeof(data));
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "a byte that never programs must fail the write");
    TEST_ASSERT_TRUE_MESSAGE(sent(MSG_ERR_OP_TIMEOUT), ids_text().c_str());
    TEST_ASSERT_TRUE_MESSAGE(chip.in_read_mode(), "AM29F040B.pdf p.12 Table 4 note 6: the reset must return the part to read mode");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(4, chip.programs_started, "no Program command after the failing byte");
}

/* AM29F040B.pdf p. 13 Figure 3 "Data# Polling Algorithm": when DQ7 is not
 * the datum and DQ5 = 1, the system reads DQ7 once more (note 2) and, if it is
 * still not the datum, the operation has FAILED. The firmware must stop
 * polling there, not poll on until its own time limit. */
void test_am29f040b_polling_stops_when_dq5_reports_a_failure(void) {
    DS_KNOWN_FAILURE("#266", "DQ5 is not read");
    NorFlash chip(AM29F040B);
    chip.failing_addresses.insert(0);
    uint8_t data[1] = {0x5A};
    firestarter_handle_t h = command(chip, BUS_512K, CMD_WRITE);
    run(&h, 0, data, sizeof(data));
    char msg[160];
    snprintf(msg, sizeof(msg),
             "AM29F040B.pdf p.13 Figure 3: after DQ5 = 1 the algorithm reads DQ7 once more and fails; "
             "the firmware read %u status bytes with DQ5 = 1",
             (unsigned)chip.dq5_status_reads);
    TEST_ASSERT_TRUE_MESSAGE(chip.dq5_status_reads >= 1, "non-vacuity: the part must have shown DQ5 = 1");
    TEST_ASSERT_TRUE_MESSAGE(chip.dq5_status_reads <= 2, msg);
}

/* AM29F040B.pdf p. 12 Table 4 (Sector Protect Verify: AA/55/90, then read
 * X02 in the sector: 01h protected, 00h unprotected) and p. 7 "Autoselect
 * Mode". */
void test_am29f040b_lock_status_reads_sector_protect_verify(void) {
    NorFlash chip(AM29F040B);
    chip.protected_sectors.insert(0);
    firestarter_handle_t h = command(chip, BUS_512K, CMD_LOCK_STATUS);
    run(&h, 0, nullptr, 0);
    std::vector<uint8_t> status;
    TEST_ASSERT_TRUE_MESSAGE(sent_params(MSG_DATA_PROTECTION_STATUS, &status) && status.size() >= 2,
                             ids_text().c_str());
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, status[0], "AM29F040B.pdf p.12 Table 4 note 8: 01h = protected");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, status[1], "the decode must say protected");
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_TRUE_MESSAGE(chip.in_read_mode(), "AM29F040B.pdf p.9: the reset must exit autoselect mode");
}

/* AM29F002B.pdf p. 10 Table 2: SA4 is the 8 KB sector 38000h-39FFFh of the
 * top boot block part. A sector erase there erases those 8 KB only. */
void test_am29f002bt_sector_erase_of_an_8k_boot_sector(void) {
    NorFlash chip(AM29F002BT);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, BUS_256K, CMD_ERASE);
    uint8_t rc = run(&h, 0x38000, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x38000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x39FFF]);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, chip.mem[0x37FFF], "SA3 must stay programmed");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, chip.mem[0x3A000], "SA5 must stay programmed");
}

/* AM29F002B.pdf p. 17 Table 5 note 4: A17-A11 are don't care in command
 * cycles, so a write at the top of the 256 KB part still decodes. */
void test_am29f002bt_write_in_the_boot_block(void) {
    NorFlash chip(AM29F002BT);
    assert_write(chip, BUS_256K, 0x3C000, 64, 0);
}

/* HY29F040A.pdf p. 36 "Erase and Programming Performance": the sector erase
 * time is 15 s at most. */
void test_hy29f040a_sector_erase_that_takes_the_datasheet_maximum_succeeds(void) {
    DS_KNOWN_FAILURE("#265", "erase timeout 9 s, HY29F040A max 15 s");
    NorFlash chip(HY29F040A);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, BUS_512K, CMD_ERASE);
    uint8_t rc = run(&h, 0x10000, nullptr, 0);
    std::string msg = "HY29F040A.pdf p.36: sector erase max 15 s; the firmware gave up first. " + ids_text();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, msg.c_str());
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0x10000], "the sector must be erased");
}

/* HY29F040A.pdf p. 7 Table 4 note 2: the part decodes A10-A0 in a command
 * cycle. */
void test_hy29f040a_write(void) {
    NorFlash chip(HY29F040A);
    assert_write(chip, BUS_512K, 0x40000, 64, 0);
}

/* SST39SF0x0A.pdf p. 8 Table 4-2 (Byte Program, Chip Erase; note 1: A14-A0)
 * and p. 11 Table 7-2 (TBP 10 us, TSCE 100 ms). */
void test_sst39sf040_write_from_0_erases_the_chip_and_programs(void) {
    NorFlash chip(SST39SF040);
    memset(chip.mem.data(), 0x00, 0x100);
    assert_write(chip, BUS_512K, 0, 128, FLAG_CAN_ERASE);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, chip.chip_erases, "SST39SF0x0A.pdf p.8 Table 4-2: one Chip Erase");
}

/* SST39SF0x0A.pdf p. 8 Table 4-2 (Sector Erase: SAX with 30H; note 3: AMS-A12
 * select the sector) and p. 11 (TSE 25 ms): one 4 KB sector only. */
void test_sst39sf040_sector_erase_erases_one_4k_sector(void) {
    NorFlash chip(SST39SF040);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, BUS_512K, CMD_ERASE);
    uint8_t rc = run(&h, 0x7F000, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x7F000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x7FFFF]);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, chip.mem[0x7EFFF], "the 4 KB sector below must stay programmed");
}

/* SST39SF0x0A.pdf p. 8 Table 4-2 note 1: A14-A0 are decoded, so the SST part
 * needs the full 5555H/2AAAH addresses. A write high in the part checks that
 * A15-A18 of the command cycles do not change the decode. */
void test_sst39sf040_write_at_the_top_of_the_part(void) {
    NorFlash chip(SST39SF040);
    assert_write(chip, BUS_512K, 0x7FF00, 64, 0);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_am29f040b_write_from_0_erases_the_chip_and_programs);
    RUN_TEST(test_am29f040b_chip_erase_that_takes_the_datasheet_maximum_succeeds);
    RUN_TEST(test_am29f040b_sector_erase_erases_only_that_sector);
    RUN_TEST(test_am29f040b_byte_that_does_not_program_fails_and_resets_the_part);
    RUN_TEST(test_am29f040b_polling_stops_when_dq5_reports_a_failure);
    RUN_TEST(test_am29f040b_lock_status_reads_sector_protect_verify);
    RUN_TEST(test_am29f002bt_sector_erase_of_an_8k_boot_sector);
    RUN_TEST(test_am29f002bt_write_in_the_boot_block);
    RUN_TEST(test_hy29f040a_sector_erase_that_takes_the_datasheet_maximum_succeeds);
    RUN_TEST(test_hy29f040a_write);
    RUN_TEST(test_sst39sf040_write_from_0_erases_the_chip_and_programs);
    RUN_TEST(test_sst39sf040_sector_erase_erases_one_4k_sector);
    RUN_TEST(test_sst39sf040_write_at_the_top_of_the_part);
    return UNITY_END();
}
