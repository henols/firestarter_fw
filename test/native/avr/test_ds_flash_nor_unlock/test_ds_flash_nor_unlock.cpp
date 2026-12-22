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
 *
 * The specs and the feature matrix are in _shared/ds_models/nor_flash_parts.h.
 */

#include <deque>

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/nor_flash_parts.h"
#include "../_shared/host_pin_maps.h"

using namespace ds;

/* Each test uses the pin map that the host sends for the database row of its
 * part (host_pin_maps.h). AM29F040B.pdf p. 4 and SST39SF0x0A.pdf p. 3 give the
 * same pins: A17 is pin 30, A18 pin 1 and /WE pin 31. */

static const NorSpec& AM29F040B = am29f040b();
static const NorSpec& AM29F002NBT = am29f002nbt();
static const NorSpec& HY29F040A = hy29f040a();
static const NorSpec& SST39SF040 = sst39sf040();

/* Known failures (DATASHEET_TESTS.md). */
#define I_ERASE_TIMEOUT "#265"
/* The defect is the firmware time limit. On the HY29F040A the reset that the
 * firmware sends after its timeout comes while the erase still runs
 * (HY29F040A.pdf p.9-10). */
#define K_ERASE_TIMEOUT "command_during_erase"
#define I_RESET "#279"       /* /RESET on pin 1 is not held high (database) */
#define I_UNLOCK "#280"      /* 5555h/2AAAh on a part that decodes 555h/2AAh on more bits */
#define I_ERASE_CMD "#281"   /* SA/30h on a part with another sector erase or none */
#define I_EON "#282"         /* the Eon manufacturer code is at 100h */
#define I_LOCK "#283"        /* the lock status read at 00002h, whole byte */
#define I_ID_PAUSE_06 "#284" /* no 10 us pause after the ID entry */
#define I_DQ5 "#266"
#define K_DQ5 ""           /* the defect is the number of status reads */

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

/* Attaches the part (no VPP pin) and gives the command as the host sends it
 * for the part's row. */
static firestarter_handle_t command(NorFlash& chip, const HostRow& row, uint8_t cmd) {
    attach(&chip, row.bus, row.pins);
    return make_handle(PROTO_FLASH_NOR_UNLOCK, cmd, row.pins, (uint32_t)chip.mem.size(), row.bus, DB_FLAGS_ERASABLE);
}

/* Programs `len` bytes of pattern() at `start` and asserts the part holds
 * them, with no datasheet rule broken. */
static void assert_write(NorFlash& chip, const HostRow& row, uint32_t start, uint32_t len, uint16_t flags) {
    firestarter_handle_t h = command(chip, row, CMD_WRITE);
    h.ctrl_flags |= flags;
    uint8_t rc = write_pattern(&h, start, len);

    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    assert_holds(chip.mem, start, len);
}

/* AM29F040B.pdf p. 12 Table 4 (Program and Chip Erase rows, note 4) and p. 13
 * Figure 3: a write from address 0 with erase erases the chip and programs
 * every byte, each Program command decoded on A10-A0. */
void test_am29f040b_write_from_0_erases_the_chip_and_programs(void) {
    NorFlash chip(AM29F040B);
    memset(chip.mem.data(), 0x00, 0x100);  /* old data, so the erase must happen */
    memset(chip.mem.data() + 0x70000, 0x12, 0x10);
    assert_write(chip, HOST_AM29F040B, 0, 128, FLAG_CAN_ERASE);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0x70000], "the chip erase must reach the last sector");
}

/* AM29F040B.pdf p. 25 "Erase and Programming Performance": the chip erase
 * time is 64 s at most (8 s typical). A part that erases within the maximum
 * is a good part, and the firmware must wait for it. */
static NorSpec slow_am29f040b() {
    NorSpec slow = AM29F040B;
    slow.chip_erase_us = 64000000ULL;  /* p.25: chip erase max */
    return slow;
}

void test_am29f040b_chip_erase_that_takes_the_datasheet_maximum_succeeds(void) {
    DS_KNOWN_FAILURE(I_ERASE_TIMEOUT, "erase timeout 9 s, AM29F040B max 64 s");
    static const NorSpec slow = slow_am29f040b();
    NorFlash slow_chip(slow);
    slow_chip.mem[0x1234] = 0x00;
    firestarter_handle_t h = command(slow_chip, HOST_AM29F040B, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    std::string msg = "AM29F040B.pdf p.25: chip erase max 64 s; the firmware gave up first. " + ids_text();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, msg.c_str());
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, slow_chip.mem[0x1234], "the part must be erased");
}

/* The guard of I_ERASE_TIMEOUT on the chip erase: only the tracked rules break. */
void test_am29f040b_slow_chip_erase_breaks_only_tracked_rules(void) {
    static const NorSpec slow = slow_am29f040b();
    NorFlash slow_chip(slow);
    firestarter_handle_t h = command(slow_chip, HOST_AM29F040B, CMD_ERASE);
    run(&h, 0, nullptr, 0);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(slow_chip, I_ERASE_TIMEOUT, K_ERASE_TIMEOUT);
    TEST_ASSERT_TRUE_MESSAGE(slow_chip.chip_erases >= 1, "non-vacuity: a Chip Erase reached the part");
}

/* AM29F040B.pdf p. 12 Table 4 (Sector Erase: SA with 30h) and p. 25 (sector
 * erase 8 s max): an erase at a non-zero address erases that 64 KB sector and
 * nothing else. */
void test_am29f040b_sector_erase_erases_only_that_sector(void) {
    NorFlash chip(AM29F040B);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, HOST_AM29F040B, CMD_ERASE);
    uint8_t rc = run(&h, 0x20000, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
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
    firestarter_handle_t h = command(chip, HOST_AM29F040B, CMD_WRITE);
    uint8_t rc = run(&h, 0, data, sizeof(data));
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "a byte that never programs must fail the write");
    TEST_ASSERT_TRUE_MESSAGE(chip.in_read_mode(), "AM29F040B.pdf p.12 Table 4 note 6: the reset must return the part to read mode");
}

/* AM29F040B.pdf p. 13 Figure 3 "Data# Polling Algorithm": when DQ7 is not
 * the datum and DQ5 = 1, the system reads DQ7 once more (note 2) and, if it is
 * still not the datum, the operation has FAILED. The firmware must stop
 * polling there, not poll on until its own time limit. */
static uint8_t dq5_write(NorFlash& chip) {
    chip.failing_addresses.insert(0);
    uint8_t data[1] = {0x5A};
    firestarter_handle_t h = command(chip, HOST_AM29F040B, CMD_WRITE);
    return run(&h, 0, data, sizeof(data));
}

void test_am29f040b_polling_stops_when_dq5_reports_a_failure(void) {
    DS_KNOWN_FAILURE(I_DQ5, "DQ5 is not read");
    NorFlash chip(AM29F040B);
    dq5_write(chip);
    char msg[160];
    snprintf(msg, sizeof(msg),
             "AM29F040B.pdf p.13 Figure 3: after DQ5 = 1 the algorithm reads DQ7 once more and fails; "
             "the firmware read %u status bytes with DQ5 = 1",
             (unsigned)chip.dq5_status_reads);
    TEST_ASSERT_TRUE_MESSAGE(chip.dq5_status_reads >= 1, "non-vacuity: the part must have shown DQ5 = 1");
    TEST_ASSERT_TRUE_MESSAGE(chip.dq5_status_reads <= 2, msg);
}

/* The guard of I_DQ5: the firmware polls the program address, fails the write
 * and resets the part. Only the number of status reads is wrong. */
void test_am29f040b_dq5_failure_breaks_only_tracked_rules(void) {
    NorFlash chip(AM29F040B);
    uint8_t rc = dq5_write(chip);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_DQ5, K_DQ5);
    TEST_ASSERT_TRUE_MESSAGE(chip.dq5_status_reads >= 1, "non-vacuity: the part must have shown DQ5 = 1");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "the write must fail");
    TEST_ASSERT_TRUE_MESSAGE(chip.in_read_mode(), "AM29F040B.pdf p.12 Table 4 note 6: the reset after DQ5 = 1");
}

/* AM29F040B.pdf p. 12 Table 4 (Sector Protect Verify: AA/55/90, then read
 * X02 in the sector: 01h protected, 00h unprotected) and p. 7 "Autoselect
 * Mode". */
void test_am29f040b_lock_status_reads_sector_protect_verify(void) {
    NorFlash chip(AM29F040B);
    chip.protected_sectors.insert(0);
    firestarter_handle_t h = command(chip, HOST_AM29F040B, CMD_LOCK_STATUS);
    run(&h, 0, nullptr, 0);
    std::vector<uint8_t> status;
    TEST_ASSERT_TRUE_MESSAGE(sent_params(MSG_DATA_PROTECTION_STATUS, &status) && status.size() >= 2,
                             ids_text().c_str());
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, status[0], "AM29F040B.pdf p.12 Table 4 note 8: 01h = protected");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, status[1], "the decode must say protected");
    DS_ASSERT_NO_VIOLATIONS(chip);
}

/* AM29F002B.pdf p. 10 Table 2: SA4 is the 8 KB sector 38000h-39FFFh of the
 * top boot block part. A sector erase there erases those 8 KB only. The
 * Am29F002NBT has no RESET# (p.6), so the row's bus (no pin 1) fits it. The
 * Am29F002BT has RESET# on pin 1: its tests are in the part table. */
void test_am29f002nbt_sector_erase_of_an_8k_boot_sector(void) {
    NorFlash chip(AM29F002NBT);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, HOST_AM29F002NBT, CMD_ERASE);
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
void test_am29f002nbt_write_in_the_boot_block(void) {
    NorFlash chip(AM29F002NBT);
    assert_write(chip, HOST_AM29F002NBT, 0x3C000, 64, 0);
}

/* HY29F040A.pdf p. 36 "Erase and Programming Performance": the sector erase
 * time is 15 s at most. */
void test_hy29f040a_sector_erase_that_takes_the_datasheet_maximum_succeeds(void) {
    DS_KNOWN_FAILURE(I_ERASE_TIMEOUT, "erase timeout 9 s, HY29F040A max 15 s");
    NorFlash chip(HY29F040A);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, HOST_HY29F040A, CMD_ERASE);
    uint8_t rc = run(&h, 0x10000, nullptr, 0);
    std::string msg = "HY29F040A.pdf p.36: sector erase max 15 s; the firmware gave up first. " + ids_text();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, msg.c_str());
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0x10000], "the sector must be erased");
}

/* The guard of I_ERASE_TIMEOUT on the sector erase: only the tracked rules break. */
void test_hy29f040a_slow_sector_erase_breaks_only_tracked_rules(void) {
    NorFlash chip(HY29F040A);
    firestarter_handle_t h = command(chip, HOST_HY29F040A, CMD_ERASE);
    run(&h, 0x10000, nullptr, 0);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_ERASE_TIMEOUT, K_ERASE_TIMEOUT);
    TEST_ASSERT_TRUE_MESSAGE(chip.sector_erases >= 1, "non-vacuity: a Sector Erase reached the part");
}

/* HY29F040A.pdf p. 7 Table 4 note 2: the part decodes A10-A0 in a command
 * cycle. */
void test_hy29f040a_write(void) {
    NorFlash chip(HY29F040A);
    assert_write(chip, HOST_HY29F040A, 0x40000, 64, 0);
}

/* SST39SF0x0A.pdf p. 8 Table 4-2 (Byte Program, Chip Erase; note 1: A14-A0)
 * and p. 11 Table 7-2 (TBP 10 us, TSCE 100 ms). */
void test_sst39sf040_write_from_0_erases_the_chip_and_programs(void) {
    NorFlash chip(SST39SF040);
    memset(chip.mem.data(), 0x00, 0x100);
    assert_write(chip, HOST_SST39SF040, 0, 128, FLAG_CAN_ERASE);
}

/* SST39SF0x0A.pdf p. 8 Table 4-2 (Sector Erase: SAX with 30H; note 3: AMS-A12
 * select the sector) and p. 11 (TSE 25 ms): one 4 KB sector only. */
void test_sst39sf040_sector_erase_erases_one_4k_sector(void) {
    NorFlash chip(SST39SF040);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, HOST_SST39SF040, CMD_ERASE);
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
    assert_write(chip, HOST_SST39SF040, 0x7FF00, 64, 0);
}

/* ------------------------------------------------------------------------
 * The parts of Memory_Datasheets folders 12-17 (and the Am29F002BT) that
 * have a row in the chip database. Each part gets the same operations, as
 * the host sends them on the pin map of the part's row (DIP32_SST39SF040):
 *
 *   write             64 bytes at the top of the part, without erase
 *   chip_erase        an erase at address 0 (the 6-cycle Chip Erase)
 *   slow_chip_erase   the same, on a part that takes the datasheet maximum
 *                     (only where the maximum is more than the model time)
 *   sector_erase      an erase at the start of sector `sec`
 *   chip_id           the chip ID with the codes of the datasheet
 *   lock_status       the lock status, with the part protected or locked
 *
 * A part operation that the firmware does not do as the datasheet shows is
 * in kNorKnown. That operation is a known failure, and it gets a guard
 * (_breaks_only_tracked_rules) that runs in every CI.
 * ---------------------------------------------------------------------- */

enum NorOp { OP_WRITE, OP_CHIP_ERASE, OP_SLOW_CHIP_ERASE, OP_SECTOR_ERASE, OP_CHIP_ID, OP_LOCK_STATUS, OP_READ, OP_COUNT };
static const char* const kNorOpName[OP_COUNT] = {"write",        "chip_erase", "slow_chip_erase", "sector_erase",
                                                 "chip_id",      "lock_status", "read"};

struct NorFwPart {
    const char* name;
    const NorSpec& (*spec)();
    const HostRow* row;         /* the part's database row */
    int sec;                    /* the sector of the sector_erase test */
    uint64_t chip_erase_max_us; /* the datasheet maximum (0: not given or not more than the model time) */
    const char* cite_max;
};

struct NorKnown {
    const char* name;
    NorOp op;
    const char* issues;
    const char* keys; /* the rule keys the issues track ("": the defect is not a rule of the model) */
    const char* reason;
};

#define ERASE_MAX(us, cite) us, cite
#define NO_ERASE_MAX 0, nullptr

static const NorFwPart kNorParts[] = {
    {"am29f002bt", am29f002bt, &HOST_AM29F002BT, 4, NO_ERASE_MAX},
    {"at49f002", at49f002, &HOST_AT49F002, 3, NO_ERASE_MAX},
    {"at49f002n", at49f002n, &HOST_AT49F002N, 1, NO_ERASE_MAX},
    {"at49f002t", at49f002t, &HOST_AT49F002T, 1, NO_ERASE_MAX},
    {"at49f002nt", at49f002nt, &HOST_AT49F002NT, 3, NO_ERASE_MAX},
    {"at49f002a", at49f002a, &HOST_AT49F002A, 3, ERASE_MAX(8000000ULL, "Memory_Datasheets/12/AT49F002A.pdf p.12: tEC max 8 s")},
    {"at49f002an", at49f002an, &HOST_AT49F002AN, 5, ERASE_MAX(8000000ULL, "Memory_Datasheets/12/AT49F002A.pdf p.12: tEC max 8 s")},
    {"at49f002at", at49f002at, &HOST_AT49F002AT, 4, ERASE_MAX(8000000ULL, "Memory_Datasheets/12/AT49F002A.pdf p.12: tEC max 8 s")},
    {"at49f002ant", at49f002ant, &HOST_AT49F002ANT, 2, ERASE_MAX(8000000ULL, "Memory_Datasheets/12/AT49F002A.pdf p.12: tEC max 8 s")},
    {"at49f040", at49f040, &HOST_AT49F040, 1, NO_ERASE_MAX},
    {"w49f002u", w49f002u, &HOST_W49F002U, 1, ERASE_MAX(1000000ULL, "Memory_Datasheets/13/W49F002U.pdf p.14: TEC max 1 s")},
    {"sst29sf512", sst29sf512, &HOST_SST29SF512, 100, ERASE_MAX(100000ULL, "Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.10: TSCE max 100 ms")},
    {"sst29sf010", sst29sf010, &HOST_SST29SF010, 513, ERASE_MAX(100000ULL, "Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.10: TSCE max 100 ms")},
    {"sst29sf020", sst29sf020, &HOST_SST29SF020, 2047, ERASE_MAX(100000ULL, "Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.10: TSCE max 100 ms")},
    {"sst29sf040", sst29sf040, &HOST_SST29SF040, 4000, ERASE_MAX(100000ULL, "Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.10: TSCE max 100 ms")},
    {"am29f010b", am29f010b, &HOST_AM29F010B, 5, ERASE_MAX(15000000ULL, "Memory_Datasheets/15/AM29F010B.pdf p.29: chip erase max 15 s")},
    {"a29002t", a29002t, &HOST_A29002T, 4, ERASE_MAX(64000000ULL, "Memory_Datasheets/16/A29002.pdf p.25: chip erase max 64 s")},
    {"a29002u", a29002u, &HOST_A29002U, 1, ERASE_MAX(64000000ULL, "Memory_Datasheets/16/A29002.pdf p.25: chip erase max 64 s")},
    {"a290021t", a290021t, &HOST_A290021T, 2, ERASE_MAX(64000000ULL, "Memory_Datasheets/16/A290021.pdf p.25: chip erase max 64 s")},
    {"a290021u", a290021u, &HOST_A290021U, 6, ERASE_MAX(64000000ULL, "Memory_Datasheets/16/A290021.pdf p.25: chip erase max 64 s")},
    {"as29f002t", as29f002t, &HOST_AS29F002T, 5, NO_ERASE_MAX},
    {"as29f002b", as29f002b, &HOST_AS29F002B, 2, NO_ERASE_MAX},
    {"f49b002ua", f49b002ua, &HOST_F49B002UA, 2, ERASE_MAX(35000000ULL, "Memory_Datasheets/16/F49B002UA.pdf p.21: chip erase max 35 s")},
    {"hy29f002t", hy29f002t, &HOST_HY29F002T, 3, ERASE_MAX(55000000ULL, "Memory_Datasheets/16/HY29F002T.pdf p.25: chip erase max 55 s")},
    {"m29f002t", m29f002t, &HOST_M29F002T, 4, ERASE_MAX(30000000ULL, "Memory_Datasheets/16/M29F002B.pdf p.19: chip erase max 30 s")},
    {"m29f002b", m29f002b, &HOST_M29F002B, 3, ERASE_MAX(30000000ULL, "Memory_Datasheets/16/M29F002B.pdf p.19: chip erase max 30 s")},
    {"m29f002nt", m29f002nt, &HOST_M29F002NT, 1, ERASE_MAX(30000000ULL, "Memory_Datasheets/16/M29F002B.pdf p.19: chip erase max 30 s")},
    {"mbm29f002t", mbm29f002t, &HOST_MBM29F002T, 6, NO_ERASE_MAX},
    {"mbm29f002b", mbm29f002b, &HOST_MBM29F002B, 4, NO_ERASE_MAX},
    {"mx29f001t", mx29f001t, &HOST_MX29F001T, 4, ERASE_MAX(24000000ULL, "Memory_Datasheets/16/MX29F001.pdf p.37: chip erase max 24 s")},
    {"mx29f001b", mx29f001b, &HOST_MX29F001B, 2, ERASE_MAX(24000000ULL, "Memory_Datasheets/16/MX29F001.pdf p.37: chip erase max 24 s")},
    {"mx29f002t", mx29f002t, &HOST_MX29F002T, 5, ERASE_MAX(24000000ULL, "Memory_Datasheets/16/MX29F002-002N.pdf p.44: chip erase max 24 s")},
    {"mx29f002b", mx29f002b, &HOST_MX29F002B, 1, ERASE_MAX(24000000ULL, "Memory_Datasheets/16/MX29F002-002N.pdf p.44: chip erase max 24 s")},
    {"mx29f002nt", mx29f002nt, &HOST_MX29F002NT, 6, ERASE_MAX(24000000ULL, "Memory_Datasheets/16/MX29F002-002N.pdf p.44: chip erase max 24 s")},
    {"mx29f002nb", mx29f002nb, &HOST_MX29F002NB, 3, ERASE_MAX(24000000ULL, "Memory_Datasheets/16/MX29F002-002N.pdf p.44: chip erase max 24 s")},
    {"mx29f004t", mx29f004t, &HOST_MX29F004T, 9, ERASE_MAX(32000000ULL, "Memory_Datasheets/16/MX29F004.pdf p.34: chip erase max 32 s")},
    {"mx29f004b", mx29f004b, &HOST_MX29F004B, 2, ERASE_MAX(32000000ULL, "Memory_Datasheets/16/MX29F004.pdf p.34: chip erase max 32 s")},
    {"mx29f022t", mx29f022t, &HOST_MX29F022T, 4, ERASE_MAX(24000000ULL, "Memory_Datasheets/16/MX29F022.pdf p.41: chip erase max 24 s")},
    {"mx29f022b", mx29f022b, &HOST_MX29F022B, 1, ERASE_MAX(24000000ULL, "Memory_Datasheets/16/MX29F022.pdf p.41: chip erase max 24 s")},
    {"mx29f022nt", mx29f022nt, &HOST_MX29F022NT, 1, ERASE_MAX(24000000ULL, "Memory_Datasheets/16/MX29F022.pdf p.41: chip erase max 24 s")},
    {"mx29f022nb", mx29f022nb, &HOST_MX29F022NB, 6, ERASE_MAX(24000000ULL, "Memory_Datasheets/16/MX29F022.pdf p.41: chip erase max 24 s")},
    {"pm29f002t", pm29f002t, &HOST_PM29F002T, 1, ERASE_MAX(500000ULL, "Memory_Datasheets/16/PM29F002.pdf p.17: chip erase max 500 ms")},
    {"pm29f002b", pm29f002b, &HOST_PM29F002B, 3, ERASE_MAX(500000ULL, "Memory_Datasheets/16/PM29F002.pdf p.17: chip erase max 500 ms")},
    {"a29010", a29010, &HOST_A29010, 2, ERASE_MAX(64000000ULL, "Memory_Datasheets/17/A29010.pdf p.24: chip erase max 64 s")},
    {"a29512", a29512, &HOST_A29512, 1, ERASE_MAX(64000000ULL, "Memory_Datasheets/17/A29512.pdf p.25: chip erase max 64 s")},
    {"a29040", a29040, &HOST_A29040, 6, ERASE_MAX(64000000ULL, "Memory_Datasheets/17/A29040.pdf p.24: chip erase max 64 s")},
    {"en29f010", en29f010, &HOST_EN29F010, 3, ERASE_MAX(35000000ULL, "Memory_Datasheets/17/EN29F010.pdf p.23: chip erase max 35 s")},
    {"en29f512", en29f512, &HOST_EN29F512, 2, ERASE_MAX(17500000ULL, "Memory_Datasheets/17/EN29F512.pdf p.23: chip erase max 17.5 s")},
    {"en29f040", en29f040, &HOST_EN29F040, 7, ERASE_MAX(35000000ULL, "Memory_Datasheets/17/EN29F040.pdf p.23: chip erase max 35 s")},
    {"m29f040b", m29f040b, &HOST_M29F040B, 4, ERASE_MAX(20000000ULL, "Memory_Datasheets/17/M29F040B.pdf p.8: chip erase max 20 s")},
    {"m29f010b", m29f010b, &HOST_M29F010B, 7, ERASE_MAX(6000000ULL, "Memory_Datasheets/17/M29F010B.pdf p.8: chip erase max 6 s")},
    {"nx29f010", nx29f010, &HOST_NX29F010, 2, ERASE_MAX(15000000ULL, "Memory_Datasheets/17/NX29F010.pdf p.20: chip erase max 15 s")},
    {"pm39f010", pm39f010, &HOST_PM39F010, 17, ERASE_MAX(100000ULL, "Memory_Datasheets/17/PM39F010-020-040.pdf p.19: chip erase max 100 ms")},
    {"pm39f020", pm39f020, &HOST_PM39F020, 40, ERASE_MAX(100000ULL, "Memory_Datasheets/17/PM39F010-020-040.pdf p.19: chip erase max 100 ms")},
    {"pm39f040", pm39f040, &HOST_PM39F040, 120, ERASE_MAX(100000ULL, "Memory_Datasheets/17/PM39F010-020-040.pdf p.19: chip erase max 100 ms")},
    {"s29c51002t", s29c51002t, &HOST_S29C51002T, 300, NO_ERASE_MAX},
    {"s29c51002b", s29c51002b, &HOST_S29C51002B, 40, NO_ERASE_MAX},
    {"v29c51002t", v29c51002t, &HOST_V29C51002T, 100, NO_ERASE_MAX},
    {"v29c51002b", v29c51002b, &HOST_V29C51002B, 500, NO_ERASE_MAX},
    {"w39f010", w39f010, &HOST_W39F010, 9, ERASE_MAX(100000ULL, "Memory_Datasheets/17/W39F010.pdf p.16: TEC max 100 ms")},
};

#undef ERASE_MAX
#undef NO_ERASE_MAX

static const NorKnown kNorKnown[] = {
    {"am29f002bt", OP_WRITE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"am29f002bt", OP_CHIP_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"am29f002bt", OP_SECTOR_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"am29f002bt", OP_CHIP_ID, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"am29f002bt", OP_LOCK_STATUS, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"am29f002bt", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002", OP_WRITE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002", OP_CHIP_ERASE, I_RESET " " I_ERASE_TIMEOUT, "reset_low", "/RESET (pin 1) is not held high; erase timeout 9 s, below the datasheet maximum"},
    {"at49f002", OP_SECTOR_ERASE, I_RESET " " I_ERASE_TIMEOUT, "reset_low", "/RESET (pin 1) is not held high; erase timeout 9 s, below the datasheet maximum"},
    {"at49f002", OP_CHIP_ID, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002", OP_LOCK_STATUS, I_RESET " " I_LOCK, "id_address reset_low", "/RESET (pin 1) is not held high; lock status at 00002h, whole byte"},
    {"at49f002", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002n", OP_CHIP_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"at49f002n", OP_SECTOR_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"at49f002n", OP_LOCK_STATUS, I_LOCK, "id_address", "lock status at 00002h, whole byte"},
    {"at49f002t", OP_WRITE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002t", OP_CHIP_ERASE, I_RESET " " I_ERASE_TIMEOUT, "reset_low", "/RESET (pin 1) is not held high; erase timeout 9 s, below the datasheet maximum"},
    {"at49f002t", OP_SECTOR_ERASE, I_RESET " " I_ERASE_TIMEOUT, "reset_low", "/RESET (pin 1) is not held high; erase timeout 9 s, below the datasheet maximum"},
    {"at49f002t", OP_CHIP_ID, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002t", OP_LOCK_STATUS, I_RESET " " I_LOCK, "id_address reset_low", "/RESET (pin 1) is not held high; lock status at 00002h, whole byte"},
    {"at49f002t", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002nt", OP_CHIP_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"at49f002nt", OP_SECTOR_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"at49f002nt", OP_LOCK_STATUS, I_LOCK, "id_address", "lock status at 00002h, whole byte"},
    {"at49f002a", OP_WRITE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002a", OP_CHIP_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002a", OP_SLOW_CHIP_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002a", OP_SECTOR_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002a", OP_CHIP_ID, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002a", OP_LOCK_STATUS, I_RESET " " I_LOCK, "id_address reset_low", "/RESET (pin 1) is not held high; lock status at 00002h, whole byte"},
    {"at49f002a", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002an", OP_LOCK_STATUS, I_LOCK, "id_address", "lock status at 00002h, whole byte"},
    {"at49f002at", OP_WRITE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002at", OP_CHIP_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002at", OP_SLOW_CHIP_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002at", OP_SECTOR_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002at", OP_CHIP_ID, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002at", OP_LOCK_STATUS, I_RESET " " I_LOCK, "id_address reset_low", "/RESET (pin 1) is not held high; lock status at 00002h, whole byte"},
    {"at49f002at", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"at49f002ant", OP_LOCK_STATUS, I_LOCK, "id_address", "lock status at 00002h, whole byte"},
    {"at49f040", OP_CHIP_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"at49f040", OP_SECTOR_ERASE, I_ERASE_CMD, "no_sector_erase", "SA/30h is not the sector erase of the part"},
    {"at49f040", OP_LOCK_STATUS, I_LOCK, "id_address", "lock status at 00002h, whole byte"},
    {"w49f002u", OP_WRITE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"w49f002u", OP_CHIP_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"w49f002u", OP_SLOW_CHIP_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"w49f002u", OP_SECTOR_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"w49f002u", OP_CHIP_ID, I_RESET " " I_ID_PAUSE_06, "id_pause reset_low", "/RESET (pin 1) is not held high; no 10 us pause after the ID entry"},
    {"w49f002u", OP_LOCK_STATUS, I_RESET " " I_LOCK " " I_ID_PAUSE_06, "id_address id_pause reset_low", "/RESET (pin 1) is not held high; lock status at 00002h, whole byte; no 10 us pause after the ID entry"},
    {"w49f002u", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"sst29sf512", OP_WRITE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"sst29sf512", OP_CHIP_ERASE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"sst29sf512", OP_SLOW_CHIP_ERASE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"sst29sf512", OP_SECTOR_ERASE, I_UNLOCK " " I_ERASE_CMD, "no_sector_erase", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh; SA/30h is not the sector erase of the part"},
    {"sst29sf512", OP_CHIP_ID, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"sst29sf512", OP_LOCK_STATUS, I_UNLOCK " " I_LOCK, "id_address", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh; lock status at 00002h, whole byte"},
    {"sst29sf010", OP_WRITE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"sst29sf010", OP_CHIP_ERASE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"sst29sf010", OP_SLOW_CHIP_ERASE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"sst29sf010", OP_SECTOR_ERASE, I_UNLOCK " " I_ERASE_CMD, "no_sector_erase", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh; SA/30h is not the sector erase of the part"},
    {"sst29sf010", OP_CHIP_ID, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"sst29sf010", OP_LOCK_STATUS, I_UNLOCK " " I_LOCK, "id_address", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh; lock status at 00002h, whole byte"},
    {"sst29sf020", OP_WRITE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"sst29sf020", OP_CHIP_ERASE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"sst29sf020", OP_SLOW_CHIP_ERASE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"sst29sf020", OP_SECTOR_ERASE, I_UNLOCK " " I_ERASE_CMD, "no_sector_erase", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh; SA/30h is not the sector erase of the part"},
    {"sst29sf020", OP_CHIP_ID, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"sst29sf020", OP_LOCK_STATUS, I_UNLOCK " " I_LOCK, "id_address", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh; lock status at 00002h, whole byte"},
    {"sst29sf040", OP_WRITE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"sst29sf040", OP_CHIP_ERASE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"sst29sf040", OP_SLOW_CHIP_ERASE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"sst29sf040", OP_SECTOR_ERASE, I_UNLOCK " " I_ERASE_CMD, "no_sector_erase", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh; SA/30h is not the sector erase of the part"},
    {"sst29sf040", OP_CHIP_ID, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"sst29sf040", OP_LOCK_STATUS, I_UNLOCK " " I_LOCK, "id_address", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh; lock status at 00002h, whole byte"},
    {"am29f010b", OP_SLOW_CHIP_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"am29f010b", OP_SECTOR_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"a29002t", OP_WRITE, I_RESET " " I_UNLOCK, "reset_low", "/RESET (pin 1) is not held high; unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29002t", OP_CHIP_ERASE, I_RESET " " I_UNLOCK, "reset_low", "/RESET (pin 1) is not held high; unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29002t", OP_SLOW_CHIP_ERASE, I_RESET " " I_UNLOCK " " I_ERASE_TIMEOUT, "reset_low", "/RESET (pin 1) is not held high; unlock at 5555h/2AAAh, the part decodes 555h/2AAh; erase timeout 9 s, below the datasheet maximum"},
    {"a29002t", OP_SECTOR_ERASE, I_RESET " " I_UNLOCK, "reset_low", "/RESET (pin 1) is not held high; unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29002t", OP_CHIP_ID, I_RESET " " I_UNLOCK, "reset_low", "/RESET (pin 1) is not held high; unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29002t", OP_LOCK_STATUS, I_RESET " " I_UNLOCK, "reset_low", "/RESET (pin 1) is not held high; unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29002t", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"a29002u", OP_WRITE, I_RESET " " I_UNLOCK, "reset_low", "/RESET (pin 1) is not held high; unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29002u", OP_CHIP_ERASE, I_RESET " " I_UNLOCK, "reset_low", "/RESET (pin 1) is not held high; unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29002u", OP_SLOW_CHIP_ERASE, I_RESET " " I_UNLOCK " " I_ERASE_TIMEOUT, "reset_low", "/RESET (pin 1) is not held high; unlock at 5555h/2AAAh, the part decodes 555h/2AAh; erase timeout 9 s, below the datasheet maximum"},
    {"a29002u", OP_SECTOR_ERASE, I_RESET " " I_UNLOCK, "reset_low", "/RESET (pin 1) is not held high; unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29002u", OP_CHIP_ID, I_RESET " " I_UNLOCK, "reset_low", "/RESET (pin 1) is not held high; unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29002u", OP_LOCK_STATUS, I_RESET " " I_UNLOCK, "reset_low", "/RESET (pin 1) is not held high; unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29002u", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"a290021t", OP_WRITE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a290021t", OP_CHIP_ERASE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a290021t", OP_SLOW_CHIP_ERASE, I_UNLOCK " " I_ERASE_TIMEOUT, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh; erase timeout 9 s, below the datasheet maximum"},
    {"a290021t", OP_SECTOR_ERASE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a290021t", OP_CHIP_ID, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a290021t", OP_LOCK_STATUS, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a290021u", OP_WRITE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a290021u", OP_CHIP_ERASE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a290021u", OP_SLOW_CHIP_ERASE, I_UNLOCK " " I_ERASE_TIMEOUT, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh; erase timeout 9 s, below the datasheet maximum"},
    {"a290021u", OP_SECTOR_ERASE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a290021u", OP_CHIP_ID, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a290021u", OP_LOCK_STATUS, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"as29f002t", OP_WRITE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"as29f002t", OP_CHIP_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"as29f002t", OP_SECTOR_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"as29f002t", OP_CHIP_ID, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"as29f002t", OP_LOCK_STATUS, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"as29f002t", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"as29f002b", OP_WRITE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"as29f002b", OP_CHIP_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"as29f002b", OP_SECTOR_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"as29f002b", OP_CHIP_ID, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"as29f002b", OP_LOCK_STATUS, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"as29f002b", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"f49b002ua", OP_SLOW_CHIP_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"f49b002ua", OP_LOCK_STATUS, I_LOCK, "id_address", "lock status at 00002h, whole byte"},
    {"hy29f002t", OP_WRITE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"hy29f002t", OP_CHIP_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"hy29f002t", OP_SLOW_CHIP_ERASE, I_RESET " " I_ERASE_TIMEOUT, "reset_low", "/RESET (pin 1) is not held high; erase timeout 9 s, below the datasheet maximum"},
    {"hy29f002t", OP_SECTOR_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"hy29f002t", OP_CHIP_ID, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"hy29f002t", OP_LOCK_STATUS, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"hy29f002t", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"m29f002t", OP_WRITE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"m29f002t", OP_CHIP_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"m29f002t", OP_SLOW_CHIP_ERASE, I_RESET " " I_ERASE_TIMEOUT, "reset_low reset_wait", "/RESET (pin 1) is not held high; erase timeout 9 s, below the datasheet maximum"},
    {"m29f002t", OP_SECTOR_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"m29f002t", OP_CHIP_ID, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"m29f002t", OP_LOCK_STATUS, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"m29f002t", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"m29f002b", OP_WRITE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"m29f002b", OP_CHIP_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"m29f002b", OP_SLOW_CHIP_ERASE, I_RESET " " I_ERASE_TIMEOUT, "reset_low reset_wait", "/RESET (pin 1) is not held high; erase timeout 9 s, below the datasheet maximum"},
    {"m29f002b", OP_SECTOR_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"m29f002b", OP_CHIP_ID, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"m29f002b", OP_LOCK_STATUS, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"m29f002b", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"m29f002nt", OP_SLOW_CHIP_ERASE, I_ERASE_TIMEOUT, "reset_wait", "erase timeout 9 s, below the datasheet maximum"},
    {"mbm29f002t", OP_WRITE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mbm29f002t", OP_CHIP_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mbm29f002t", OP_SECTOR_ERASE, I_RESET " " I_ERASE_TIMEOUT, "reset_low", "/RESET (pin 1) is not held high; erase timeout 9 s, below the datasheet maximum"},
    {"mbm29f002t", OP_CHIP_ID, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mbm29f002t", OP_LOCK_STATUS, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mbm29f002t", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mbm29f002b", OP_WRITE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mbm29f002b", OP_CHIP_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mbm29f002b", OP_SECTOR_ERASE, I_RESET " " I_ERASE_TIMEOUT, "reset_low", "/RESET (pin 1) is not held high; erase timeout 9 s, below the datasheet maximum"},
    {"mbm29f002b", OP_CHIP_ID, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mbm29f002b", OP_LOCK_STATUS, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mbm29f002b", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f001t", OP_SLOW_CHIP_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"mx29f001b", OP_SLOW_CHIP_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"mx29f002t", OP_WRITE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f002t", OP_CHIP_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f002t", OP_SLOW_CHIP_ERASE, I_RESET " " I_ERASE_TIMEOUT, "reset_low", "/RESET (pin 1) is not held high; erase timeout 9 s, below the datasheet maximum"},
    {"mx29f002t", OP_SECTOR_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f002t", OP_CHIP_ID, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f002t", OP_LOCK_STATUS, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f002t", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f002b", OP_WRITE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f002b", OP_CHIP_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f002b", OP_SLOW_CHIP_ERASE, I_RESET " " I_ERASE_TIMEOUT, "reset_low", "/RESET (pin 1) is not held high; erase timeout 9 s, below the datasheet maximum"},
    {"mx29f002b", OP_SECTOR_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f002b", OP_CHIP_ID, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f002b", OP_LOCK_STATUS, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f002b", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f002nt", OP_SLOW_CHIP_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"mx29f002nb", OP_SLOW_CHIP_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"mx29f004t", OP_SLOW_CHIP_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"mx29f004t", OP_SECTOR_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"mx29f004b", OP_SLOW_CHIP_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"mx29f004b", OP_SECTOR_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"mx29f022t", OP_WRITE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f022t", OP_CHIP_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f022t", OP_SLOW_CHIP_ERASE, I_RESET " " I_ERASE_TIMEOUT, "reset_low", "/RESET (pin 1) is not held high; erase timeout 9 s, below the datasheet maximum"},
    {"mx29f022t", OP_SECTOR_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f022t", OP_CHIP_ID, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f022t", OP_LOCK_STATUS, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f022t", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f022b", OP_WRITE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f022b", OP_CHIP_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f022b", OP_SLOW_CHIP_ERASE, I_RESET " " I_ERASE_TIMEOUT, "reset_low", "/RESET (pin 1) is not held high; erase timeout 9 s, below the datasheet maximum"},
    {"mx29f022b", OP_SECTOR_ERASE, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f022b", OP_CHIP_ID, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f022b", OP_LOCK_STATUS, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f022b", OP_READ, I_RESET, "reset_low", "/RESET (pin 1) is not held high"},
    {"mx29f022nt", OP_SLOW_CHIP_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"mx29f022nb", OP_SLOW_CHIP_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"pm29f002t", OP_LOCK_STATUS, I_LOCK, "id_address", "lock status at 00002h, whole byte"},
    {"a29010", OP_WRITE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29010", OP_CHIP_ERASE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29010", OP_SLOW_CHIP_ERASE, I_UNLOCK " " I_ERASE_TIMEOUT, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh; erase timeout 9 s, below the datasheet maximum"},
    {"a29010", OP_SECTOR_ERASE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29010", OP_CHIP_ID, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29010", OP_LOCK_STATUS, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29512", OP_WRITE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29512", OP_CHIP_ERASE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29512", OP_SLOW_CHIP_ERASE, I_UNLOCK " " I_ERASE_TIMEOUT, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh; erase timeout 9 s, below the datasheet maximum"},
    {"a29512", OP_SECTOR_ERASE, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29512", OP_CHIP_ID, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29512", OP_LOCK_STATUS, I_UNLOCK, "", "unlock at 5555h/2AAAh, the part decodes 555h/2AAh"},
    {"a29040", OP_SLOW_CHIP_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"en29f010", OP_SLOW_CHIP_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"en29f010", OP_CHIP_ID, I_EON, "", "the Eon code 1Ch is at 100h"},
    {"en29f512", OP_SLOW_CHIP_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"en29f512", OP_CHIP_ID, I_EON, "", "the Eon code 1Ch is at 100h"},
    {"en29f040", OP_SLOW_CHIP_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"en29f040", OP_CHIP_ID, I_EON, "", "the Eon code 1Ch is at 100h"},
    {"m29f040b", OP_SLOW_CHIP_ERASE, I_ERASE_TIMEOUT, "reset_wait", "erase timeout 9 s, below the datasheet maximum"},
    {"nx29f010", OP_SLOW_CHIP_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"nx29f010", OP_SECTOR_ERASE, I_ERASE_TIMEOUT, "", "erase timeout 9 s, below the datasheet maximum"},
    {"pm39f010", OP_LOCK_STATUS, I_LOCK, "id_address", "lock status at 00002h, whole byte"},
    {"pm39f020", OP_LOCK_STATUS, I_LOCK, "id_address", "lock status at 00002h, whole byte"},
    {"pm39f040", OP_LOCK_STATUS, I_LOCK, "id_address", "lock status at 00002h, whole byte"},
    {"s29c51002t", OP_LOCK_STATUS, I_LOCK, "id_address", "lock status at 00002h, whole byte"},
    {"v29c51002t", OP_LOCK_STATUS, I_LOCK, "id_address", "lock status at 00002h, whole byte"},
    {"w39f010", OP_SECTOR_ERASE, I_ERASE_CMD, "no_sector_erase", "SA/30h is not the sector erase of the part"},
    {"w39f010", OP_CHIP_ID, I_ID_PAUSE_06, "id_pause", "no 10 us pause after the ID entry"},
    {"w39f010", OP_LOCK_STATUS, I_LOCK " " I_ID_PAUSE_06, "id_address id_pause", "lock status at 00002h, whole byte; no 10 us pause after the ID entry"},
};

static const NorFwPart* g_part;
static NorOp g_op;
static const NorKnown* g_known;

static const NorKnown* known_failure(const char* name, NorOp op) {
    for (const NorKnown& k : kNorKnown) {
        if (k.name && strcmp(k.name, name) == 0 && k.op == op) {
            return &k;
        }
    }
    return nullptr;
}

/* The status the part gives: the sector, the boot block or the chip that the
 * part's lock query reads is protected. */
static void protect_for_lock_status(NorFlash& chip, const NorSpec& s) {
    switch (s.lock_query) {
        case NOR_LQ_SECTOR: chip.protected_sectors.insert(0); break;
        case NOR_LQ_CHIP: chip.chip_protected = true; break;
        case NOR_LQ_BOOT: chip.boot_locked = true; break;
        default: break;
    }
}

struct NorRun {
    uint8_t rc;
    std::vector<uint8_t> status;
    ReadResult read;
};

/* Runs operation `op` of part `p` on `chip`. */
static NorRun run_op(NorFlash& chip, const NorSpec& s, const NorFwPart& p, NorOp op) {
    NorRun r{};
    const HostRow& row = *p.row;
    switch (op) {
        case OP_WRITE: {
            firestarter_handle_t h = command(chip, row, CMD_WRITE);
            h.address = s.size - 64; /* the command frame carries the start address (command_decoder.c) */
            r.rc = write_pattern(&h, s.size - 64, 64);
            break;
        }
        case OP_CHIP_ERASE:
        case OP_SLOW_CHIP_ERASE: {
            memset(chip.mem.data(), 0x00, chip.mem.size());
            firestarter_handle_t h = command(chip, row, CMD_ERASE);
            r.rc = run(&h, 0, nullptr, 0);
            break;
        }
        case OP_SECTOR_ERASE: {
            memset(chip.mem.data(), 0x00, chip.mem.size());
            firestarter_handle_t h = command(chip, row, CMD_ERASE);
            r.rc = run(&h, s.sector_starts[p.sec], nullptr, 0);
            break;
        }
        case OP_CHIP_ID: {
            firestarter_handle_t h = command(chip, row, CMD_CHECK_CHIP_ID);
            h.chip_id = (uint16_t)(s.manufacturer_id << 8 | s.device_id);
            r.rc = run(&h, 0, nullptr, 0);
            break;
        }
        case OP_LOCK_STATUS: {
            protect_for_lock_status(chip, s);
            firestarter_handle_t h = command(chip, row, CMD_LOCK_STATUS);
            r.rc = run(&h, 0, nullptr, 0);
            sent_params(MSG_DATA_PROTECTION_STATUS, &r.status);
            break;
        }
        case OP_READ: {
            firestarter_handle_t h = command(chip, row, CMD_READ);
            h.mem_size = row.size;
            r.read = read_seeded(chip.mem, &h);
            r.rc = r.read.rc;
            break;
        }
        default: break;
    }
    elapse_us(1); /* the next command: one read after this one */
    chip.read(0, now_us());
    return r;
}

/* The bytes of sector `sec` (and of the sectors that its erase also erases)
 * are FFh. The other sectors keep their 00h. */
static void assert_sector_erase(const NorFlash& chip, const NorSpec& s, int sec) {
    for (int i = 0; i < s.sector_count; i++) {
        const bool erased = i == sec || (s.erase_groups && ((s.erase_groups[sec] >> i) & 1u));
        const uint32_t first = s.sector_starts[i];
        const uint32_t last = (i + 1 < s.sector_count ? s.sector_starts[i + 1] : s.size) - 1;
        char msg[160];
        snprintf(msg, sizeof(msg), "%s: sector %d (0x%05X) after the erase of sector %d", s.cite_erase, i,
                 (unsigned)first, sec);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(erased ? 0xFF : 0x00, chip.mem[first], msg);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(erased ? 0xFF : 0x00, chip.mem[last], msg);
    }
}

/* The datasheet result of each operation. */
static void assert_datasheet_result(const NorFlash& chip, const NorSpec& s, const NorFwPart& p, NorOp op,
                                    const NorRun& r) {
    DS_ASSERT_OK(r.rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    switch (op) {
        case OP_WRITE:
            assert_holds(chip.mem, s.size - 64, 64);
            break;
        case OP_CHIP_ERASE:
        case OP_SLOW_CHIP_ERASE:
            TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
            TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[s.size - 1]);
            break;
        case OP_SECTOR_ERASE:
            assert_sector_erase(chip, s, p.sec);
            break;
        case OP_LOCK_STATUS:
            TEST_ASSERT_TRUE_MESSAGE(r.status.size() >= 2, ids_text().c_str());
            TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, r.status[1], s.cite_id);
            break;
        case OP_READ:
            /* The Read row of the bus operations: /CE and /OE low, /WE high. */
            assert_read_matches(r.read, p.row->size, s.part);
            break;
        default: break;
    }
}

static NorSpec g_spec; /* the spec of the running test: the chip keeps a reference */

static const NorSpec& spec_for(const NorFwPart& p, NorOp op) {
    g_spec = p.spec();
    if (op == OP_SLOW_CHIP_ERASE) {
        g_spec.chip_erase_us = p.chip_erase_max_us;
    }
    return g_spec;
}

/* The test of one part operation: the datasheet result. */
static void test_part_op(void) {
    if (g_known && !(DS_KNOWN_FAILURES)) {
        static char msg[320];
        snprintf(msg, sizeof(msg), "known datasheet divergence (henols/firestarter %s): %s (run " DS_STRICT_RUN ")",
                 g_known->issues, g_known->reason);
        TEST_IGNORE_MESSAGE(msg);
    }
    const NorSpec& s = spec_for(*g_part, g_op);
    NorFlash chip(s);
    const NorRun r = run_op(chip, s, *g_part, g_op);
    if (g_op == OP_SLOW_CHIP_ERASE) {
        TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, r.rc, g_part->cite_max);
    }
    assert_datasheet_result(chip, s, *g_part, g_op, r);
}

/* The guard of a known failure: every firmware violation is one that the
 * issues track. When the time limit (I_ERASE_TIMEOUT) is the only defect, an erase
 * command reached the part (non-vacuity). */
static void test_part_op_guard(void) {
    const NorSpec& s = spec_for(*g_part, g_op);
    NorFlash chip(s);
    const NorRun r = run_op(chip, s, *g_part, g_op);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, g_known->issues, g_known->keys);
    if (strcmp(g_known->issues, I_ERASE_TIMEOUT) == 0) {
        const uint32_t erases = g_op == OP_SECTOR_ERASE ? chip.sector_erases : chip.chip_erases;
        TEST_ASSERT_TRUE_MESSAGE(erases >= 1, "non-vacuity: an erase command reached the part");
    }
}

static void run_part_tests(void) {
    static std::deque<std::string> names; /* Unity keeps the name pointers: a deque does not move them */
    for (const NorFwPart& p : kNorParts) {
        for (int op = 0; op < OP_COUNT; op++) {
            if (op == OP_SLOW_CHIP_ERASE && p.chip_erase_max_us == 0) {
                continue;
            }
            g_part = &p;
            g_op = (NorOp)op;
            g_known = known_failure(p.name, g_op);
            names.push_back(std::string("test_") + p.name + "_" + kNorOpName[op]);
            ds::run_test(test_part_op, names.back().c_str(), __LINE__);
            if (g_known) {
                names.push_back(std::string("test_") + p.name + "_" + kNorOpName[op] + "_breaks_only_tracked_rules");
                ds::run_test(test_part_op_guard, names.back().c_str(), __LINE__);
            }
        }
    }
}

/* The read of each row that has its own tests: the Read row of the bus
 * operations (/CE and /OE low, /WE high). The part holds address_pattern(),
 * the host reads the whole row, and each byte must be the byte at its
 * address. */
static void strict_read(const NorSpec& spec, const HostRow& row) {
    NorFlash chip(spec);
    firestarter_handle_t h = command(chip, row, CMD_READ);
    h.mem_size = row.size;
    const ReadResult r = read_seeded(chip.mem, &h);
    DS_ASSERT_NO_VIOLATIONS(chip);
    assert_read_matches(r, row.size, spec.part);
}

void test_am29f002nbt_read(void) {
    strict_read(AM29F002NBT, HOST_AM29F002NBT);
}
void test_am29f040b_read(void) {
    strict_read(AM29F040B, HOST_AM29F040B);
}
void test_hy29f040a_read(void) {
    strict_read(HY29F040A, HOST_HY29F040A);
}
void test_sst39sf040_read(void) {
    strict_read(SST39SF040, HOST_SST39SF040);
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv)) return r;
    UNITY_BEGIN();
    RUN_TEST(test_am29f040b_write_from_0_erases_the_chip_and_programs);
    RUN_TEST(test_am29f040b_chip_erase_that_takes_the_datasheet_maximum_succeeds);
    RUN_TEST(test_am29f040b_slow_chip_erase_breaks_only_tracked_rules);
    RUN_TEST(test_am29f040b_sector_erase_erases_only_that_sector);
    RUN_TEST(test_am29f040b_byte_that_does_not_program_fails_and_resets_the_part);
    RUN_TEST(test_am29f040b_polling_stops_when_dq5_reports_a_failure);
    RUN_TEST(test_am29f040b_dq5_failure_breaks_only_tracked_rules);
    RUN_TEST(test_am29f040b_lock_status_reads_sector_protect_verify);
    RUN_TEST(test_am29f002nbt_sector_erase_of_an_8k_boot_sector);
    RUN_TEST(test_am29f002nbt_write_in_the_boot_block);
    RUN_TEST(test_hy29f040a_sector_erase_that_takes_the_datasheet_maximum_succeeds);
    RUN_TEST(test_hy29f040a_slow_sector_erase_breaks_only_tracked_rules);
    RUN_TEST(test_hy29f040a_write);
    RUN_TEST(test_sst39sf040_write_from_0_erases_the_chip_and_programs);
    RUN_TEST(test_sst39sf040_sector_erase_erases_one_4k_sector);
    RUN_TEST(test_sst39sf040_write_at_the_top_of_the_part);
    run_part_tests();
    RUN_TEST(test_am29f002nbt_read);
    RUN_TEST(test_am29f040b_read);
    RUN_TEST(test_hy29f040a_read);
    RUN_TEST(test_sst39sf040_read);
    return UNITY_END();
}
