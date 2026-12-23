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
#include "../_shared/host_pin_maps.h"

using namespace ds;

/* The pin maps are the rows of the host database (_shared/host_pin_maps.h).
 * Each test connects the part as the DIP pinout of its spec draws it
 * (ds::wiring) and gives the firmware the row, so a wrong row gives wrong
 * data. The W29C040 datasheet has no DIP package: that part is connected
 * with its row. */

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
#define K_LOCK_DECODE "id_pause" /* the decode byte, and no pause after the ID entry */
#define I_ID_PAUSE "#260"
#define K_ID_PAUSE "id_pause"
#define I_SHORT_ID "#278"
#define K_SHORT_ID "id_entry_short page_leave"
/* Rev 2.x only: VCC rises with the first address of the command (I_PWR). */
#define I_PWR "#303"
#define R_PWR "VCC rises with the first address of the command, and the first write comes before tPUW"

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

/* Attaches the part (no VPP pin) as its datasheet draws it and gives the
 * command as the host sends it, with the pin map of the row. The database
 * clears FLAG_CAN_ERASE for algorithm 5. Only the `erase` command sets it,
 * for that one command (firestarter_app firestarter/flash4_erase_gate.py
 * with_erase_flag). */
/* `row` is the database row of the part: its pin map and its package. */
static firestarter_handle_t command(PageFlash& chip, const PageFlashSpec& spec, const HostRow& row, uint8_t cmd) {
    attach(&chip, wiring(spec, row), row.pins);
    firestarter_handle_t h = make_handle(PROTO_FLASH_5V_PAGE, cmd, row.pins, spec.size, row.bus,
                                         cmd == CMD_ERASE ? DB_FLAGS_ERASABLE : DB_FLAGS_NONE);
    h.page_size = (uint16_t)spec.page_size;
    return h;
}

/* Writes `len` bytes of pattern() at `start` and asserts that the part holds
 * them and that no datasheet rule was broken. */
static void assert_write(const PageFlashSpec& spec, const HostRow& row, uint32_t start, uint32_t len,
                         PageFlash& chip) {
    firestarter_handle_t h = command(chip, spec, row, CMD_WRITE);
    uint8_t rc = write_pattern(&h, start, len);

    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    assert_holds(chip.mem, start, len);
}

/* The 6-byte chip erase of the part. Every byte reads FFh. */
static void assert_chip_erase(const PageFlashSpec& spec, const HostRow& row) {
    PageFlash chip(spec);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, spec, row, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0], spec.cite_erase);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[spec.size - 1], spec.cite_erase);
}

/* Runs the command, then one access, as the next command makes it. The model
 * checks the pause after the last cycle (the product ID exit) only at the
 * next access. */
static uint8_t run_then_access(PageFlash& chip, firestarter_handle_t* h) {
    uint8_t rc = run(h, 0, nullptr, 0);
    elapse_us(1);
    chip.read(0, now_us());
    return rc;
}

/* The chip ID command with the ID of the row (the manufacturer and device
 * codes of the datasheet), then one access after the command. */
static uint8_t check_chip_id(PageFlash& chip, const PageFlashSpec& spec, const HostRow& row) {
    firestarter_handle_t h = command(chip, spec, row, CMD_CHECK_CHIP_ID);
    h.chip_id = (uint16_t)(spec.manufacturer_id << 8 | spec.device_id);
    return run_then_access(chip, &h);
}

/* AT29C010A.pdf p. 2 "Program": the whole 128-byte sector is loaded, then
 * programmed in t_WC. p. 10: with AA/55/A0 before each sector, and note 2:
 * the part is in the data protect state after the program cycle. */
void test_at29c010a_write_of_four_sectors(void) {
    PageFlash chip(AT29C010A);
    memset(chip.mem.data(), 0x00, 0x400);
    assert_write(AT29C010A, HOST_AT29C010A, 0, 512, chip);
    TEST_ASSERT_TRUE_MESSAGE(chip.sdp_enabled, "AT29C010A.pdf p.10 note 2: data protect after the program cycle");
}

/* AT29C010A.pdf p. 2: "If a byte of data within a sector is to be changed,
 * data for the entire sector must be loaded"; p. 9 note 3: bytes not loaded
 * are indeterminate. A write of 0x40-0x7F, the upper half of sector 0, must
 * not make the bytes 0x00-0x3F indeterminate (sector_not_full). Bytes
 * 0x40-0x7F hold the data, or keep the old byte when the write fails. */
void test_at29c010a_partial_sector_write(void) {
    PageFlash chip(AT29C010A);
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    uint8_t data[64];
    memset(data, 0x00, sizeof(data));
    firestarter_handle_t h = command(chip, AT29C010A, HOST_AT29C010A, CMD_WRITE);
    run(&h, 0x40, data, sizeof(data));
    DS_ASSERT_NO_VIOLATIONS(chip);
    for (uint32_t a = 0; a < 0x40; a++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x5A, chip.mem[a], "AT29C010A.pdf p.2: a byte outside the write must not change");
    }
    for (uint32_t a = 0x40; a < 0x80; a++) {
        TEST_ASSERT_TRUE_MESSAGE(chip.mem[a] == 0x00 || chip.mem[a] == 0x5A, "the new byte or the old byte");
    }
}

/* W29C020C.pdf p. 3: "shipped with the software data protection enabled";
 * each page load starts with AA/55/A0 (p. 6). A17 is bus line 20, so a write
 * at the top of the part checks that line. */
void test_w29c020c_write_with_sdp_enabled_at_the_top_of_the_part(void) {
    PageFlash chip(W29C020C);
    TEST_ASSERT_TRUE_MESSAGE(chip.sdp_enabled, "W29C020C.pdf p.3: the part is new with SDP on");
    memset(chip.mem.data(), 0x00, 0x20000);  /* old data in the lower half */
    assert_write(W29C020C, HOST_W29C020C, 0x40000 - 256, 256, chip);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, chip.mem[0x1FF00], "A17 must select the upper half");
}

/* SST29EE010.pdf p. 2 "Write" and p. 6 Table 4: AA/55/A0 and up to 128
 * bytes of one page (A7-A16), then T_WC. */
void test_sst29ee010_write(void) {
    PageFlash chip(SST29EE010);
    assert_write(SST29EE010, HOST_SST29EE010, 0x1F000, 384, chip);
    TEST_ASSERT_TRUE_MESSAGE(chip.sdp_enabled, "SST29EE010.pdf p.2: the SDP write command leaves SDP on");
}

/* W29C020C.pdf p. 7: the six-byte chip erase, then "Pause 50 mS". */
void test_w29c020c_chip_erase(void) {
    PageFlash chip(W29C020C);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, W29C020C, HOST_W29C020C, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x3FFFF]);
    TEST_ASSERT_TRUE_MESSAGE(chip.idle(now_us()), "W29C020C.pdf p.7: the erase must be over when the command ends");
}

/* SST29EE010.pdf p. 6 Table 4 (Software Chip-Erase) and p. 11 Table 13:
 * T_SCE 20 ms. */
void test_sst29ee010_chip_erase(void) {
    PageFlash chip(SST29EE010);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, SST29EE010, HOST_SST29EE010, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0], "SST29EE010.pdf p.6 Table 4");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0x1FFFF], "SST29EE010.pdf p.6 Table 4");
}

/* W29C020C.pdf p. 4: "Once the boot block programming lockout feature is
 * activated, the chip erase function will be disabled." The erase must fail;
 * it must not report a blank part. */
void test_w29c020c_chip_erase_with_a_locked_boot_block_fails(void) {
    PageFlash chip(W29C020C);
    chip.upper_boot_block_locked = true;
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, W29C020C, HOST_W29C020C, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "W29C020C.pdf p.4: the chip erase is disabled");
}

/* W29C020C.pdf p. 4 and p. 8 note (4): in product ID mode, address 00002
 * reads FF when the lockout of the first 8 KB is on, FE when the block can be
 * programmed. AT29C010A.pdf p. 4 gives the same codes. A locked block must
 * be reported as locked (decode 0x01). */
static void lock_status(PageFlash& chip, const PageFlashSpec& spec, const HostRow& row, std::vector<uint8_t>* params) {
    chip.lower_boot_block_locked = true;
    firestarter_handle_t h = command(chip, spec, row, CMD_LOCK_STATUS);
    run_then_access(chip, &h);
    TEST_ASSERT_TRUE_MESSAGE(sent_params(MSG_DATA_PROTECTION_STATUS, params) && params->size() >= 2,
                             ids_text().c_str());
}

void test_w29c020c_lock_status_reports_a_locked_boot_block(void) {
    DS_KNOWN_FAILURE(I_LOCK_DECODE, "boot block lock decode is inverted; no t_IDA wait");
    PageFlash chip(W29C020C);
    std::vector<uint8_t> p;
    lock_status(chip, W29C020C, HOST_W29C020C, &p);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, p[0], "the raw byte the part returned");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, p[1], "W29C020C.pdf p.8 note (4): FF = lockout on; the decode must say locked");
}

/* The guard of I_LOCK_DECODE: the firmware reads the right byte. Only the
 * decode and the pause after the ID entry are wrong. */
void test_w29c020c_lock_status_breaks_only_tracked_rules(void) {
    PageFlash chip(W29C020C);
    std::vector<uint8_t> p;
    lock_status(chip, W29C020C, HOST_W29C020C, &p);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_LOCK_DECODE, K_LOCK_DECODE);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, p[0], "W29C020C.pdf p.8 note (4): the raw byte of a locked block");
}

/* AT29C010A.pdf p. 12 "Software Product Identification Entry": AA/55/90,
 * then PAUSE 10 mS before the ID read; the exit AA/55/F0 is followed by
 * PAUSE 10 mS. Codes 1F/D5 (note 5). */

void test_at29c010a_chip_id_waits_after_entry_and_exit(void) {
    DS_KNOWN_FAILURE(I_ID_PAUSE, "no 10 ms t_IDA wait");
    PageFlash chip(AT29C010A);
    uint8_t rc = check_chip_id(chip, AT29C010A, HOST_AT29C010A);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
}

/* The guard of I_ID_PAUSE on the AT29C010A: only the pauses are missing. */
void test_at29c010a_chip_id_breaks_only_tracked_rules(void) {
    PageFlash chip(AT29C010A);
    uint8_t rc = check_chip_id(chip, AT29C010A, HOST_AT29C010A);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_ID_PAUSE, K_ID_PAUSE);
    DS_ASSERT_OK(rc);
}

/* W29C020C.pdf p. 8: Pause 10 uS after product ID entry, before the read of
 * DA/45 at 00000/00001, and after the exit. */

void test_w29c020c_chip_id_waits_after_entry(void) {
    DS_KNOWN_FAILURE(I_ID_PAUSE, "no 10 us t_IDA wait");
    PageFlash chip(W29C020C);
    uint8_t rc = check_chip_id(chip, W29C020C, HOST_W29C020C);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
}

/* The guard of I_ID_PAUSE on the W29C020C. */
void test_w29c020c_chip_id_breaks_only_tracked_rules(void) {
    PageFlash chip(W29C020C);
    uint8_t rc = check_chip_id(chip, W29C020C, HOST_W29C020C);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_ID_PAUSE, K_ID_PAUSE);
    DS_ASSERT_OK(rc);
}

/* W29C020C.pdf p. 4 "Data Polling": DQ7 shows the true data only when the
 * write cycle is complete. A part whose cycle does not end must fail the
 * write; it must not be reported as written. */
void test_w29c020c_write_cycle_that_never_ends_fails_the_write(void) {
    PageFlash chip(W29C020C);
    chip.cycle_never_ends = true;
    firestarter_handle_t h = command(chip, W29C020C, HOST_W29C020C, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0, 128);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "the write must fail");
}

/* AT29C010A.pdf p. 4: the optional chip erase, "see Software Chip Erase
 * application note". Note 0550B p. 1: the 6-byte code, tEC 20 ms max. */
void test_at29c010a_chip_erase(void) {
    assert_chip_erase(AT29C010A, HOST_AT29C010A);
}

/* The parts of Memory_Datasheets/ folders 08-10 that have a row: two pages
 * at the top of the part (the highest address line), the chip erase, and the
 * chip ID with its guard. */
#define PAGE_PART_TESTS(name, SPEC, ROW, ID_ISSUES, ID_KEYS, ID_OK, ID_REASON)                         \
    void test_##name##_write(void) {                                                                \
        PageFlash chip(SPEC);                                                                       \
        assert_write(SPEC, ROW, SPEC.size - 2 * SPEC.page_size, 2 * SPEC.page_size, chip);          \
    }                                                                                               \
    void test_##name##_chip_erase(void) {                                                           \
        assert_chip_erase(SPEC, ROW);                                                               \
    }                                                                                               \
    void test_##name##_check_chip_id(void) {                                                        \
        DS_KNOWN_FAILURE(ID_ISSUES, ID_REASON);                                                      \
        PageFlash chip(SPEC);                                                                       \
        uint8_t rc = check_chip_id(chip, SPEC, ROW);                                                \
        DS_ASSERT_NO_VIOLATIONS(chip);                                                              \
        DS_ASSERT_OK(rc);                                                                           \
    }                                                                                               \
    void test_##name##_check_chip_id_breaks_only_tracked_rules(void) {                              \
        PageFlash chip(SPEC);                                                                       \
        uint8_t rc = check_chip_id(chip, SPEC, ROW);                                                \
        DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, ID_ISSUES, ID_KEYS);                                \
        if (ID_OK) {                                                                                \
            DS_ASSERT_OK(rc);                                                                       \
        }                                                                                           \
    }

/* Memory_Datasheets/09/AT29C020.pdf p. 10, Memory_Datasheets/09/AT29C040A.pdf p. 12, Memory_Datasheets/09/AT29C512.pdf
 * p. 10: PAUSE 10 mS after the entry and the exit. Memory_Datasheets/10/W29C040.pdf p. 8: Pause
 * 10 uS. */
PAGE_PART_TESTS(at29c020, AT29C020, HOST_AT29C020, I_ID_PAUSE, K_ID_PAUSE, true, "no 10 ms t_IDA wait")
PAGE_PART_TESTS(at29c040a, AT29C040A, HOST_AT29C040A, I_ID_PAUSE, K_ID_PAUSE, true, "no 10 ms t_IDA wait")
PAGE_PART_TESTS(at29c512, AT29C512, HOST_AT29C512, I_ID_PAUSE, K_ID_PAUSE, true, "no 10 ms t_IDA wait")
PAGE_PART_TESTS(w29c040, W29C040, HOST_W29C040, I_ID_PAUSE, K_ID_PAUSE, true, "no 10 us t_IDA wait")
/* Memory_Datasheets/10/W29EE011.pdf p. 4, p. 8: the product ID entry is
 * AA/55/80/AA/55/60 only. */
PAGE_PART_TESTS(w29ee011, W29EE011, HOST_W29EE011, I_SHORT_ID, K_SHORT_ID, false, "AA/55/90 is not an entry of the part")

/* The parts with boot blocks, for the lock status read with the lower block
 * locked. Memory_Datasheets/09/AT29C020.pdf p. 4, Memory_Datasheets/09/AT29C040A.pdf p. 4,
 * Memory_Datasheets/10/W29C040.pdf p. 4 and p. 8 notes 4, 5: FF at 00002
 * means that the lower block is locked. */
struct LockPart {
    const PageFlashSpec& spec;
    const HostRow& row;
    const char* cite;
};
static const LockPart kLockParts[] = {
    {AT29C020, HOST_AT29C020, "Memory_Datasheets/09/AT29C020.pdf p.4: FF = lockout on"},
    {AT29C040A, HOST_AT29C040A, "Memory_Datasheets/09/AT29C040A.pdf p.4: FF = lockout on"},
    {W29C040, HOST_W29C040, "Memory_Datasheets/10/W29C040.pdf p.8 note 4: FF = lockout on"},
};

void test_at29c020_at29c040a_w29c040_lock_status_reports_a_locked_boot_block(void) {
    DS_KNOWN_FAILURE(I_LOCK_DECODE, "boot block lock decode is inverted; no t_IDA wait");
    for (const LockPart& lp : kLockParts) {
        PageFlash chip(lp.spec);
        std::vector<uint8_t> p;
        lock_status(chip, lp.spec, lp.row, &p);
        DS_ASSERT_NO_VIOLATIONS(chip);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, p[1], lp.cite);
    }
}

/* The guard: the firmware reads the right byte of each part. */
void test_at29c020_at29c040a_w29c040_lock_status_breaks_only_tracked_rules(void) {
    for (const LockPart& lp : kLockParts) {
        PageFlash chip(lp.spec);
        std::vector<uint8_t> p;
        lock_status(chip, lp.spec, lp.row, &p);
        DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_LOCK_DECODE, K_LOCK_DECODE);
        TEST_ASSERT_EQUAL_HEX8(0xFF, p[0]);
    }
}

/* Memory_Datasheets/08/AT29C256.pdf p. 1: /WE is pin 1 and A14 is pin 27.
 * Two pages at the top (A14 high). */
static uint8_t at29c256_write_on_the_part_pins(PageFlash& chip) {
    firestarter_handle_t h = command(chip, AT29C256, HOST_AT29C256, CMD_WRITE);
    return write_pattern(&h, 0x8000 - 128, 128);
}

void test_at29c256_write(void) {
    DS_KNOWN_FAILURE_ON(DS_REV2, I_PWR, R_PWR);
    PageFlash chip(AT29C256);
    uint8_t rc = at29c256_write_on_the_part_pins(chip);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    assert_holds(chip.mem, 0x8000 - 128, 128);
}

/* The part without its power-up times (I_PWR): the spec of a guard. On a
 * Rev 0/1 shield VCC is on from the start, so the times have no effect. */
static PageFlashSpec no_power_up(const PageFlashSpec& spec) {
    PageFlashSpec s = spec;
    s.t_pur_us = 0;
    s.t_puw_us = 0;
    return s;
}

/* The guard: the part with no power-up time (I_PWR). The write is correct,
 * so only the wait after VCC rises is missing. */
void test_at29c256_write_breaks_only_tracked_rules(void) {
    const PageFlashSpec spec = no_power_up(AT29C256);
    PageFlash chip(spec);
    assert_write(spec, HOST_AT29C256, 0x8000 - 128, 128, chip);
}

/* Memory_Datasheets/08/AT29C256.pdf p. 3 and note 0550B p. 1. */
void test_at29c256_chip_erase(void) {
    DS_KNOWN_FAILURE_ON(DS_REV2, I_PWR, R_PWR);
    PageFlash chip(AT29C256);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, AT29C256, HOST_AT29C256, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x7FFF]);
}

/* The guard: the erase is correct with no power-up time (I_PWR). */
void test_at29c256_chip_erase_breaks_only_tracked_rules(void) {
    assert_chip_erase(no_power_up(AT29C256), HOST_AT29C256);
}

/* Memory_Datasheets/08/AT29C256.pdf p. 10: AA/55/90, PAUSE 10 mS, 1F/DC. */
void test_at29c256_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_ID_PAUSE DS_ON_REV2(I_PWR), "no 10 ms t_IDA wait after the ID entry");
    PageFlash chip(AT29C256);
    firestarter_handle_t h = command(chip, AT29C256, HOST_AT29C256, CMD_CHECK_CHIP_ID);
    h.chip_id = 0x1FDC;
    uint8_t rc = run_then_access(chip, &h);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
}

/* The guard: only the pauses are missing (I_ID_PAUSE). The guard part has no
 * power-up time (I_PWR). */
void test_at29c256_check_chip_id_breaks_only_tracked_rules(void) {
    const PageFlashSpec spec = no_power_up(AT29C256);
    PageFlash chip(spec);
    uint8_t rc = check_chip_id(chip, spec, HOST_AT29C256);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_ID_PAUSE, K_ID_PAUSE);
    DS_ASSERT_OK(rc);
}

/* ------------------------------------------------------------------------
 * The read of each row. The part holds address_pattern(), the host reads
 * the whole row, and each byte must be the byte at its address (the Read
 * row of the operating modes: /CE and /OE low, /WE high). AT29LV256,
 * W29C010M and W29C512A have no row.
 *
 * The pin map of each row with a DIP pinout: each address line, /WE and
 * each line that the row holds high is on the pin that the DIP drawing of
 * the datasheet gives (ds::assert_pin_map). The W29C040 has no DIP package.
 * ---------------------------------------------------------------------- */

static ReadResult read_row(PageFlash& chip, const PageFlashSpec& spec, const HostRow& row) {
    attach(&chip, wiring(spec, row), row.pins);
    firestarter_handle_t h = make_handle(PROTO_FLASH_5V_PAGE, CMD_READ, row.pins, row.size, row.bus, DB_FLAGS_NONE);
    return read_seeded(chip.mem, &h);
}

static void strict_read(const PageFlashSpec& spec, const HostRow& row) {
    PageFlash chip(spec);
    const ReadResult r = read_row(chip, spec, row);
    DS_ASSERT_NO_VIOLATIONS(chip);
    assert_read_matches(r, row.size, read_cite(spec));
}

void test_at29c010a_read(void) {
    strict_read(at29c010a(), HOST_AT29C010A);
}
/* AT29C010A.pdf p.1 Pin Configurations (DIP Top View). */
void test_at29c010a_pin_map_matches_the_datasheet(void) {
    assert_pin_map(at29c010a(), HOST_AT29C010A);
}
void test_w29c020c_read(void) {
    strict_read(w29c020c(), HOST_W29C020C);
}
/* W29C020C.pdf p.2 Pin Configurations (32-pin DIP). */
void test_w29c020c_pin_map_matches_the_datasheet(void) {
    assert_pin_map(w29c020c(), HOST_W29C020C);
}
void test_sst29ee010_read(void) {
    strict_read(sst29ee010(), HOST_SST29EE010);
}
/* SST29EE010.pdf p.5 Figure 2 (32-pin PDIP). */
void test_sst29ee010_pin_map_matches_the_datasheet(void) {
    assert_pin_map(sst29ee010(), HOST_SST29EE010);
}
void test_at29c020_read(void) {
    strict_read(at29c020(), HOST_AT29C020);
}
/* Memory_Datasheets/09/AT29C020.pdf p.1 Pin Configurations (DIP Top View). */
void test_at29c020_pin_map_matches_the_datasheet(void) {
    assert_pin_map(at29c020(), HOST_AT29C020);
}
void test_at29c040a_read(void) {
    strict_read(at29c040a(), HOST_AT29C040A);
}
/* Memory_Datasheets/09/AT29C040A.pdf p.1 Pin Configurations (DIP Top View). */
void test_at29c040a_pin_map_matches_the_datasheet(void) {
    assert_pin_map(at29c040a(), HOST_AT29C040A);
}
void test_at29c512_read(void) {
    strict_read(at29c512(), HOST_AT29C512);
}
/* Memory_Datasheets/09/AT29C512.pdf p.1 Pin Configurations (DIP Top View). */
void test_at29c512_pin_map_matches_the_datasheet(void) {
    assert_pin_map(at29c512(), HOST_AT29C512);
}
void test_w29ee011_read(void) {
    strict_read(w29ee011(), HOST_W29EE011);
}
/* Memory_Datasheets/10/W29EE011.pdf p.2 Pin Configurations (32-pin DIP). */
void test_w29ee011_pin_map_matches_the_datasheet(void) {
    assert_pin_map(w29ee011(), HOST_W29EE011);
}
void test_w29c040_read(void) {
    strict_read(w29c040(), HOST_W29C040);
}
void test_at29c256_read(void) {
    strict_read(at29c256(), HOST_AT29C256);
}
/* Memory_Datasheets/08/AT29C256.pdf p.1 Pin Configurations (DIP Top View). */
void test_at29c256_pin_map_matches_the_datasheet(void) {
    assert_pin_map(at29c256(), HOST_AT29C256);
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv)) return r;
    UNITY_BEGIN();
    RUN_TEST(test_at29c010a_write_of_four_sectors);
    RUN_TEST(test_at29c010a_partial_sector_write);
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
    RUN_TEST(test_at29c010a_read);
    RUN_TEST(test_at29c010a_pin_map_matches_the_datasheet);
    RUN_TEST(test_w29c020c_read);
    RUN_TEST(test_w29c020c_pin_map_matches_the_datasheet);
    RUN_TEST(test_sst29ee010_read);
    RUN_TEST(test_sst29ee010_pin_map_matches_the_datasheet);
    RUN_TEST(test_at29c020_read);
    RUN_TEST(test_at29c020_pin_map_matches_the_datasheet);
    RUN_TEST(test_at29c040a_read);
    RUN_TEST(test_at29c040a_pin_map_matches_the_datasheet);
    RUN_TEST(test_at29c512_read);
    RUN_TEST(test_at29c512_pin_map_matches_the_datasheet);
    RUN_TEST(test_w29ee011_read);
    RUN_TEST(test_w29ee011_pin_map_matches_the_datasheet);
    RUN_TEST(test_w29c040_read);
    RUN_TEST(test_at29c256_read);
    RUN_TEST(test_at29c256_pin_map_matches_the_datasheet);
    return UNITY_END();
}
