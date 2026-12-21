/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Protocol 0x05 (configure_flash_5v_page) against datasheet models of the
 * Atmel AT29C010A, the Winbond W29C020C and the SST SST29EE010, and of the
 * parts of Memory_Datasheets/ folders 08-10 that have a row: AT29C256,
 * AT29C020, AT29C040A, AT29C512, W29C040 and W29EE011
 * (_shared/ds_models/page_flash.h names every source page).
 *
 * Not here: the AT29LV256 (the host refuses a 3.3 V row), and the W29C010M
 * and W29C512A (no row). Their models have self-tests only. The AT29C040
 * row has no datasheet in the repository.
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
 *
 * The specs and the feature matrix are in _shared/ds_models/page_flash_parts.h.
 * "Note 0550B" is the Atmel "Software Chip Erase" application note,
 * Memory_Datasheets/04/Atmel_AT29_Software_Chip_Erase_0550B.pdf.
 */

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/page_flash_parts.h"

using namespace ds;

/* DIP32_SST39SF040 as the host sends it for a 128 KB part: A0-A16 on bus
 * lines 0-16, /WE on line 22. AT29C010A.pdf p. 1 and SST29EE010.pdf p. 5: /WE
 * is pin 31. */
static const bus_config_t BUS_128K = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}, 22);
/* The same for a 256 KB part: A17 on bus line 20. W29C020C.pdf p. 2: A17 is
 * pin 30. */
static const bus_config_t BUS_256K = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20}, 22);

/* A 64 KB part on DIP32_SST39SF040: A0-A15 on bus lines 0-15.
 * Memory_Datasheets/09/AT29C512.pdf p.1: A15 is pin 3, pins 1, 2 and 30 are
 * NC. */
static const bus_config_t BUS_64K = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}, 22);
/* A 512 KB part: A18 on bus line 21. Memory_Datasheets/09/AT29C040A.pdf
 * p.1: A18 is pin 1, A17 pin 30. */
static const bus_config_t BUS_512K = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 21}, 22);
/* DIP28_28C256 as the host sends it for the AT29C256 row: A14 on pin 1
 * (bus line 15), /WE on pin 27 (bus line 14). */
static const bus_config_t BUS_AT29C256_ROW = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 15}, 14);
/* The AT29C256 as Memory_Datasheets/08/AT29C256.pdf p.1 draws it: /WE on
 * pin 1 (bus line 15), A14 on pin 27 (bus line 14). */
static const bus_config_t BUS_AT29C256_PART = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14}, 15);

static const PageFlashSpec& AT29C010A = at29c010a();
static const PageFlashSpec& W29C020C = w29c020c();
static const PageFlashSpec& SST29EE010 = sst29ee010();
static const PageFlashSpec& AT29C256 = at29c256();
static const PageFlashSpec& AT29C020 = at29c020();
static const PageFlashSpec& AT29C040A = at29c040a();
static const PageFlashSpec& AT29C512 = at29c512();
static const PageFlashSpec& W29C040 = w29c040();
static const PageFlashSpec& W29EE011 = w29ee011();

/* Known failures (DATASHEET_TESTS.md). */
#define I_LOCK_DECODE "#259 #260"
#define K_LOCK_DECODE "id_pause" /* #259: the decode byte; #260: no pause after the ID entry */
#define I_ID_PAUSE "#260"
#define K_ID_PAUSE "id_pause"
#define I_SHORT_ID "#278"
#define K_SHORT_ID "id_entry_short page_leave"
#define I_AT29C256_PINS "#277"
/* Rev 2.x only: VCC rises with the first address of the command (#303). */
#define I_PWR "#303"

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

/* Attaches the part (no VPP pin) and gives the command as the host sends it.
 * The database clears FLAG_CAN_ERASE for algorithm 5. Only the `erase` command
 * sets it, for that one command (firestarter_app firestarter/flash4_erase_gate.py
 * with_erase_flag). */
/* The package of the row: the AT29C256 row is DIP28_28C256, the others are
 * DIP32 maps. */
static uint8_t row_pins(const PageFlashSpec& spec) {
    return strcmp(spec.part, AT29C256.part) == 0 ? 28 : 32;
}

static firestarter_handle_t command(PageFlash& chip, const PageFlashSpec& spec, const bus_config_t& bus, uint8_t cmd) {
    attach(&chip, bus, NO_VPP, row_pins(spec));
    firestarter_handle_t h = make_handle(PROTO_FLASH_5V_PAGE, cmd, row_pins(spec), spec.size, bus,
                                         cmd == CMD_ERASE ? DB_FLAGS_ERASABLE : DB_FLAGS_NONE);
    h.page_size = (uint16_t)spec.page_size;
    return h;
}

/* The part is wired as its datasheet draws it (`part_bus`), and the firmware
 * gets the pin map of the row (`row_bus`). */
static firestarter_handle_t command_wired(PageFlash& chip, const PageFlashSpec& spec, const bus_config_t& part_bus,
                                          const bus_config_t& row_bus, uint8_t cmd) {
    firestarter_handle_t h = command(chip, spec, row_bus, cmd);
    attach(&chip, part_bus, NO_VPP, row_pins(spec));
    return h;
}

/* Writes `len` bytes of pattern() at `start` and asserts that the part holds
 * them, that no datasheet rule was broken and that the part is idle at the end
 * of the command. */
static void assert_write(const PageFlashSpec& spec, const bus_config_t& bus, uint32_t start, uint32_t len,
                         PageFlash& chip) {
    firestarter_handle_t h = command(chip, spec, bus, CMD_WRITE);
    uint8_t rc = write_pattern(&h, start, len);

    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    assert_holds(chip.mem, start, len);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(len / spec.page_size, chip.pages_stored, "one write cycle per page");
    TEST_ASSERT_TRUE_MESSAGE(chip.idle(now_us()), "the last write cycle must be over when the command ends");
}

/* The 6-byte chip erase of the part, then the wait. Every byte reads FFh and
 * the command ends with the part idle. */
static void assert_chip_erase(const PageFlashSpec& spec, const bus_config_t& bus) {
    PageFlash chip(spec);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, spec, bus, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, chip.chip_erases, spec.cite_erase);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[spec.size - 1]);
    TEST_ASSERT_TRUE_MESSAGE(chip.idle(now_us()), "the erase must be over when the command ends");
}

/* The chip ID command with the ID of the row (the manufacturer and device
 * codes of the datasheet), then one access after the command. */
static uint8_t check_chip_id(PageFlash& chip, const PageFlashSpec& spec, const bus_config_t& bus) {
    firestarter_handle_t h = command(chip, spec, bus, CMD_CHECK_CHIP_ID);
    h.chip_id = (uint16_t)(spec.manufacturer_id << 8 | spec.device_id);
    uint8_t rc = run(&h, 0, nullptr, 0);
    elapse_us(1); /* the next command: any access after the exit */
    chip.read(0, now_us());
    return rc;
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
    uint8_t data[64];
    memset(data, 0x00, sizeof(data));
    firestarter_handle_t h = command(chip, AT29C010A, BUS_128K, CMD_WRITE);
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
    TEST_ASSERT_TRUE_MESSAGE(chip.sdp_enabled, "W29C020C.pdf p.3: the part is new with SDP on");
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
    firestarter_handle_t h = command(chip, W29C020C, BUS_256K, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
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
    firestarter_handle_t h = command(chip, SST29EE010, BUS_128K, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_OK(rc);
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
    firestarter_handle_t h = command(chip, W29C020C, BUS_256K, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "W29C020C.pdf p.4: the chip erase is disabled");
    TEST_ASSERT_EQUAL_UINT32(0, chip.chip_erases);
}

/* W29C020C.pdf p. 4 and p. 8 note (4): in product ID mode, address 00002
 * reads FF when the lockout of the first 8 KB is on, FE when the block can be
 * programmed. AT29C010A.pdf p. 4 gives the same codes. A locked block must
 * be reported as locked (decode 0x01). */
static void lock_status(PageFlash& chip, std::vector<uint8_t>* params) {
    chip.lower_boot_block_locked = true;
    firestarter_handle_t h = command(chip, W29C020C, BUS_256K, CMD_LOCK_STATUS);
    run(&h, 0, nullptr, 0);
    TEST_ASSERT_TRUE_MESSAGE(sent_params(MSG_DATA_PROTECTION_STATUS, params) && params->size() >= 2,
                             ids_text().c_str());
}

void test_w29c020c_lock_status_reports_a_locked_boot_block(void) {
    DS_KNOWN_FAILURE(I_LOCK_DECODE, "boot block lock decode is inverted; no t_IDA wait");
    PageFlash chip(W29C020C);
    std::vector<uint8_t> p;
    lock_status(chip, &p);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, p[0], "the raw byte the part returned");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, p[1], "W29C020C.pdf p.8 note (4): FF = lockout on; the decode must say locked");
}

/* The guard of #259 and #260: the firmware reads the right byte. Only the
 * decode and the pause after the ID entry are wrong. */
void test_w29c020c_lock_status_breaks_only_tracked_rules(void) {
    PageFlash chip(W29C020C);
    std::vector<uint8_t> p;
    lock_status(chip, &p);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_LOCK_DECODE, K_LOCK_DECODE);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, p[0], "W29C020C.pdf p.8 note (4): the raw byte of a locked block");
    TEST_ASSERT_FALSE_MESSAGE(chip.in_id_mode(), "W29C020C.pdf p.8: the read must end with the exit");
}

/* AT29C010A.pdf p. 12 "Software Product Identification Entry": AA/55/90,
 * then PAUSE 10 mS before the ID read; the exit AA/55/F0 is followed by
 * PAUSE 10 mS. Codes 1F/D5 (note 5). */
static uint8_t at29c010a_chip_id(PageFlash& chip) {
    firestarter_handle_t h = command(chip, AT29C010A, BUS_128K, CMD_CHECK_CHIP_ID);
    h.chip_id = 0x1FD5;
    uint8_t rc = run(&h, 0, nullptr, 0);
    elapse_us(1);  /* the next command: any access after the exit */
    chip.read(0, now_us());
    return rc;
}

void test_at29c010a_chip_id_waits_after_entry_and_exit(void) {
    DS_KNOWN_FAILURE(I_ID_PAUSE, "no 10 ms t_IDA wait");
    PageFlash chip(AT29C010A);
    uint8_t rc = at29c010a_chip_id(chip);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
}

/* The guard of #260 on the AT29C010A: only the pauses are missing. */
void test_at29c010a_chip_id_breaks_only_tracked_rules(void) {
    PageFlash chip(AT29C010A);
    uint8_t rc = at29c010a_chip_id(chip);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_ID_PAUSE, K_ID_PAUSE);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_FALSE_MESSAGE(chip.in_id_mode(), "AT29C010A.pdf p.12: the command must end with the exit");
}

/* W29C020C.pdf p. 8: Pause 10 uS after product ID entry, before the read of
 * DA/45 at 00000/00001, and after the exit. */
static uint8_t w29c020c_chip_id(PageFlash& chip) {
    firestarter_handle_t h = command(chip, W29C020C, BUS_256K, CMD_CHECK_CHIP_ID);
    h.chip_id = 0xDA45;
    return run(&h, 0, nullptr, 0);
}

void test_w29c020c_chip_id_waits_after_entry(void) {
    DS_KNOWN_FAILURE(I_ID_PAUSE, "no 10 us t_IDA wait");
    PageFlash chip(W29C020C);
    uint8_t rc = w29c020c_chip_id(chip);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
}

/* The guard of #260 on the W29C020C. */
void test_w29c020c_chip_id_breaks_only_tracked_rules(void) {
    PageFlash chip(W29C020C);
    uint8_t rc = w29c020c_chip_id(chip);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_ID_PAUSE, K_ID_PAUSE);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_FALSE_MESSAGE(chip.in_id_mode(), "W29C020C.pdf p.8: the command must end with the exit");
}

/* W29C020C.pdf p. 4 "Data Polling": DQ7 shows the true data only when the
 * write cycle is complete. A part whose cycle does not end must fail the
 * write; it must not be reported as written. */
void test_w29c020c_write_cycle_that_never_ends_fails_the_write(void) {
    PageFlash chip(W29C020C);
    chip.cycle_never_ends = true;
    firestarter_handle_t h = command(chip, W29C020C, BUS_256K, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0, 128);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "the write must fail");
    TEST_ASSERT_TRUE_MESSAGE(sent(MSG_ERR_FL4_VERIFY_TIMEOUT), ids_text().c_str());
}

/* AT29C010A.pdf p. 4: the optional chip erase, "see Software Chip Erase
 * application note". Note 0550B p. 1: the 6-byte code, tEC 20 ms max. */
void test_at29c010a_chip_erase(void) {
    assert_chip_erase(AT29C010A, BUS_128K);
}

/* The parts of Memory_Datasheets/ folders 08-10 that have a row: two pages
 * at the top of the part (the highest address line), the chip erase, and the
 * chip ID with its guard. */
#define PAGE_PART_TESTS(name, SPEC, BUS, ID_ISSUES, ID_KEYS, ID_OK, ID_REASON)                         \
    void test_##name##_write(void) {                                                                \
        PageFlash chip(SPEC);                                                                       \
        assert_write(SPEC, BUS, SPEC.size - 2 * SPEC.page_size, 2 * SPEC.page_size, chip);          \
    }                                                                                               \
    void test_##name##_chip_erase(void) {                                                           \
        assert_chip_erase(SPEC, BUS);                                                               \
    }                                                                                               \
    void test_##name##_check_chip_id(void) {                                                        \
        DS_KNOWN_FAILURE(ID_ISSUES, ID_REASON);                                                      \
        PageFlash chip(SPEC);                                                                       \
        uint8_t rc = check_chip_id(chip, SPEC, BUS);                                                \
        DS_ASSERT_NO_VIOLATIONS(chip);                                                              \
        DS_ASSERT_OK(rc);                                                                           \
    }                                                                                               \
    void test_##name##_check_chip_id_breaks_only_tracked_rules(void) {                              \
        PageFlash chip(SPEC);                                                                       \
        uint8_t rc = check_chip_id(chip, SPEC, BUS);                                                \
        DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, ID_ISSUES, ID_KEYS);                                \
        TEST_ASSERT_EQUAL_MESSAGE(ID_OK, rc == RESPONSE_CODE_OK, "the result of the chip ID");      \
        TEST_ASSERT_FALSE_MESSAGE(chip.in_id_mode(), "the command must not leave the part in ID mode"); \
    }

/* Memory_Datasheets/09/AT29C020.pdf p. 10, Memory_Datasheets/09/AT29C040A.pdf p. 12, Memory_Datasheets/09/AT29C512.pdf
 * p. 10: PAUSE 10 mS after the entry and the exit. Memory_Datasheets/10/W29C040.pdf p. 8: Pause
 * 10 uS. */
PAGE_PART_TESTS(at29c020, AT29C020, BUS_256K, I_ID_PAUSE, K_ID_PAUSE, true, "no 10 ms t_IDA wait")
PAGE_PART_TESTS(at29c040a, AT29C040A, BUS_512K, I_ID_PAUSE, K_ID_PAUSE, true, "no 10 ms t_IDA wait")
PAGE_PART_TESTS(at29c512, AT29C512, BUS_64K, I_ID_PAUSE, K_ID_PAUSE, true, "no 10 ms t_IDA wait")
PAGE_PART_TESTS(w29c040, W29C040, BUS_512K, I_ID_PAUSE, K_ID_PAUSE, true, "no 10 us t_IDA wait")
/* Memory_Datasheets/10/W29EE011.pdf p. 4, p. 8: the product ID entry is
 * AA/55/80/AA/55/60 only. */
PAGE_PART_TESTS(w29ee011, W29EE011, BUS_128K, I_SHORT_ID, K_SHORT_ID, false, "AA/55/90 is not an entry of the part")

/* The lock status read of each part with boot blocks: the lower block is
 * locked. */
static void lock_status_of(const PageFlashSpec& spec, const bus_config_t& bus, std::vector<uint8_t>* params) {
    PageFlash chip(spec);
    chip.lower_boot_block_locked = true;
    firestarter_handle_t h = command(chip, spec, bus, CMD_LOCK_STATUS);
    run(&h, 0, nullptr, 0);
    TEST_ASSERT_TRUE_MESSAGE(sent_params(MSG_DATA_PROTECTION_STATUS, params) && params->size() >= 2,
                             ids_text().c_str());
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_LOCK_DECODE, K_LOCK_DECODE);
    TEST_ASSERT_FALSE_MESSAGE(chip.in_id_mode(), spec.cite_id);
}

/* Memory_Datasheets/09/AT29C020.pdf p. 4, Memory_Datasheets/09/AT29C040A.pdf p. 4,
 * Memory_Datasheets/10/W29C040.pdf p. 4 and p. 8 notes 4, 5: FF at 00002
 * means that the lower block is locked. */
void test_at29c020_at29c040a_w29c040_lock_status_reports_a_locked_boot_block(void) {
    DS_KNOWN_FAILURE(I_LOCK_DECODE, "boot block lock decode is inverted; no t_IDA wait");
    std::vector<uint8_t> p;
    lock_status_of(AT29C020, BUS_256K, &p);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, p[1], "Memory_Datasheets/09/AT29C020.pdf p.4: FF = lockout on");
    lock_status_of(AT29C040A, BUS_512K, &p);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, p[1], "Memory_Datasheets/09/AT29C040A.pdf p.4: FF = lockout on");
    lock_status_of(W29C040, BUS_512K, &p);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, p[1], "Memory_Datasheets/10/W29C040.pdf p.8 note 4: FF = lockout on");
}

/* The guard: the firmware reads the right byte of each part. */
void test_at29c020_at29c040a_w29c040_lock_status_breaks_only_tracked_rules(void) {
    std::vector<uint8_t> p;
    lock_status_of(AT29C020, BUS_256K, &p);
    TEST_ASSERT_EQUAL_HEX8(0xFF, p[0]);
    lock_status_of(AT29C040A, BUS_512K, &p);
    TEST_ASSERT_EQUAL_HEX8(0xFF, p[0]);
    lock_status_of(W29C040, BUS_512K, &p);
    TEST_ASSERT_EQUAL_HEX8(0xFF, p[0]);
}

/* Memory_Datasheets/08/AT29C256.pdf p. 1: /WE is pin 1 and A14 is pin 27.
 * The row uses DIP28_28C256, which has A14 on pin 1 and /WE on pin 27. The
 * part is wired as the datasheet draws it. Two pages at the top (A14 high). */
static uint8_t at29c256_write_on_the_part_pins(PageFlash& chip) {
    firestarter_handle_t h = command_wired(chip, AT29C256, BUS_AT29C256_PART, BUS_AT29C256_ROW, CMD_WRITE);
    return write_pattern(&h, 0x8000 - 128, 128);
}

void test_at29c256_write(void) {
    DS_KNOWN_FAILURE(I_AT29C256_PINS DS_ON_REV2(I_PWR), "the row swaps /WE (pin 1) and A14 (pin 27)");
    PageFlash chip(AT29C256);
    uint8_t rc = at29c256_write_on_the_part_pins(chip);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    assert_holds(chip.mem, 0x8000 - 128, 128);
}

/* The part without its power-up times (#303): the spec of a guard. On a
 * Rev 0/1 shield VCC is on from the start, so the times have no effect. */
static PageFlashSpec no_power_up(const PageFlashSpec& spec) {
    PageFlashSpec s = spec;
    s.t_pur_us = 0;
    s.t_puw_us = 0;
    return s;
}

/* The guard: with the pins as the row gives them on both sides, the write is
 * correct. So only the pin map is wrong. The guard part has no power-up time
 * (#303). */
void test_at29c256_write_breaks_only_tracked_rules(void) {
    const PageFlashSpec spec = no_power_up(AT29C256);
    PageFlash chip(spec);
    assert_write(spec, BUS_AT29C256_ROW, 0x8000 - 128, 128, chip);
}

/* Memory_Datasheets/08/AT29C256.pdf p. 3 and note 0550B p. 1. */
void test_at29c256_chip_erase(void) {
    DS_KNOWN_FAILURE(I_AT29C256_PINS DS_ON_REV2(I_PWR), "the row swaps /WE (pin 1) and A14 (pin 27)");
    PageFlash chip(AT29C256);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command_wired(chip, AT29C256, BUS_AT29C256_PART, BUS_AT29C256_ROW, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_UINT32(1, chip.chip_erases);
}

/* The guard: the erase is correct on the row pins (no power-up time, #303). */
void test_at29c256_chip_erase_breaks_only_tracked_rules(void) {
    assert_chip_erase(no_power_up(AT29C256), BUS_AT29C256_ROW);
}

/* Memory_Datasheets/08/AT29C256.pdf p. 10: AA/55/90, PAUSE 10 mS, 1F/DC. */
void test_at29c256_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_AT29C256_PINS " " I_ID_PAUSE DS_ON_REV2(I_PWR), "the row swaps /WE and A14; no 10 ms t_IDA wait");
    PageFlash chip(AT29C256);
    firestarter_handle_t h = command_wired(chip, AT29C256, BUS_AT29C256_PART, BUS_AT29C256_ROW, CMD_CHECK_CHIP_ID);
    h.chip_id = 0x1FDC;
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
}

/* The guard: on the row pins only the pauses are missing (#260). The guard
 * part has no power-up time (#303). */
void test_at29c256_check_chip_id_breaks_only_tracked_rules(void) {
    const PageFlashSpec spec = no_power_up(AT29C256);
    PageFlash chip(spec);
    uint8_t rc = check_chip_id(chip, spec, BUS_AT29C256_ROW);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_ID_PAUSE, K_ID_PAUSE);
    DS_ASSERT_OK(rc);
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
    RUN_TEST(test_w29c020c_lock_status_breaks_only_tracked_rules);
    RUN_TEST(test_at29c010a_chip_id_waits_after_entry_and_exit);
    RUN_TEST(test_at29c010a_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_w29c020c_chip_id_waits_after_entry);
    RUN_TEST(test_w29c020c_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_w29c020c_write_cycle_that_never_ends_fails_the_write);
    RUN_TEST(test_at29c010a_chip_erase);
    RUN_TEST(test_at29c020_write);
    RUN_TEST(test_at29c020_chip_erase);
    RUN_TEST(test_at29c020_check_chip_id);
    RUN_TEST(test_at29c020_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_at29c040a_write);
    RUN_TEST(test_at29c040a_chip_erase);
    RUN_TEST(test_at29c040a_check_chip_id);
    RUN_TEST(test_at29c040a_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_at29c512_write);
    RUN_TEST(test_at29c512_chip_erase);
    RUN_TEST(test_at29c512_check_chip_id);
    RUN_TEST(test_at29c512_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_w29c040_write);
    RUN_TEST(test_w29c040_chip_erase);
    RUN_TEST(test_w29c040_check_chip_id);
    RUN_TEST(test_w29c040_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_w29ee011_write);
    RUN_TEST(test_w29ee011_chip_erase);
    RUN_TEST(test_w29ee011_check_chip_id);
    RUN_TEST(test_w29ee011_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_at29c020_at29c040a_w29c040_lock_status_reports_a_locked_boot_block);
    RUN_TEST(test_at29c020_at29c040a_w29c040_lock_status_breaks_only_tracked_rules);
    RUN_TEST(test_at29c256_write);
    RUN_TEST(test_at29c256_write_breaks_only_tracked_rules);
    RUN_TEST(test_at29c256_chip_erase);
    RUN_TEST(test_at29c256_chip_erase_breaks_only_tracked_rules);
    RUN_TEST(test_at29c256_check_chip_id);
    RUN_TEST(test_at29c256_check_chip_id_breaks_only_tracked_rules);
    return UNITY_END();
}
