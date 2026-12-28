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


#include "../_shared/ds_part_table.h"
#include "../_shared/ds_models/nor_flash_parts.h"
#include "../_shared/host_pin_maps.h"

using namespace ds;

/* Each test gives the firmware the pin map that the host sends for the
 * database row of its part (host_pin_maps.h). The part is wired to the
 * socket as the DIP drawing of its datasheet shows (NorSpec::pinout,
 * ds::wiring): a row that differs from the datasheet gives wrong data. A
 * part whose datasheet has no DIP package is wired with the row. */

static const NorSpec& AM29F040B = am29f040b();
static const NorSpec& AM29F002NBT = am29f002nbt();
static const NorSpec& HY29F040A = hy29f040a();
static const NorSpec& SST39SF040 = sst39sf040();

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

/* The command of the part's row, as the host sends it, with the part wired
 * as its datasheet shows. The part has no VPP pin. */
static Target row(const NorSpec& spec, const HostRow& r) {
    return row_target(PROTO_FLASH_NOR_UNLOCK, r, DB_FLAGS_ERASABLE).wired(wiring(spec, r));
}

/* A write from address 0 with FLAG_CAN_ERASE: the chip erase, then the
 * program of `len` bytes. After a pass the part holds the bytes, and every
 * other byte is FFh. */
static void write_from_0_with_erase(NorFlash& chip, const HostRow& r, uint32_t len, const char* cite) {
    const uint8_t rc =
        base_write(chip, row(chip.spec(), r).flags(FLAG_CAN_ERASE), 0, len, Expect().no_data().source(cite));
    if (rc != RESPONSE_CODE_ERROR) {
        for (uint32_t a = 0; a < chip.mem.size(); a++) {
            TEST_ASSERT_EQUAL_HEX8_MESSAGE(a < len ? pattern(a) : 0xFF, chip.mem[a], cite);
        }
    }
}

/* AM29F040B.pdf p. 12 Table 4 (Program and Chip Erase rows, note 4) and p. 13
 * Figure 3: a write from address 0 with erase erases the chip and programs
 * every byte, each Program command decoded on A10-A0. Old data in the first
 * and the last sector, so the erase must reach both. */
void test_am29f040b_write_from_0_erases_the_chip_and_programs(void) {
    NorFlash chip(AM29F040B);
    memset(chip.mem.data(), 0x00, 0x100);
    memset(chip.mem.data() + 0x70000, 0x12, 0x10);
    write_from_0_with_erase(chip, HOST_AM29F040B, 128, "AM29F040B.pdf p.12 Table 4: the chip erase, then the program");
}

/* AM29F040B.pdf p. 25 "Erase and Programming Performance": the chip erase
 * time is 64 s at most (8 s typical). A part that erases within the maximum
 * is a good part, and the firmware must wait for it. */
void test_am29f040b_chip_erase_that_takes_the_datasheet_maximum_succeeds(void) {
    NorSpec slow = AM29F040B;
    slow.chip_erase_us = 64000000ULL; /* p.25: chip erase max */
    NorFlash chip(slow);
    base_erase(chip, row(slow, HOST_AM29F040B), 0x00,
               Expect().source("AM29F040B.pdf p.25: chip erase max 64 s; the firmware gave up first"));
}

/* AM29F040B.pdf p. 12 Table 4 (Sector Erase: SA with 30h) and p. 25 (sector
 * erase 8 s max): an erase at a non-zero address erases that 64 KB sector and
 * nothing else. */
void test_am29f040b_sector_erase_erases_only_that_sector(void) {
    NorFlash chip(AM29F040B);
    base_erase(chip, row(AM29F040B, HOST_AM29F040B), 0x00, Expect().no_data(), 0x20000);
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
    base_write(chip, row(AM29F040B, HOST_AM29F040B), 0, 8,
               Expect().fails().source("a byte that never programs must fail the write"));
    TEST_ASSERT_TRUE_MESSAGE(chip.in_read_mode(), "AM29F040B.pdf p.12 Table 4 note 6: the reset must return the part to read mode");
}

/* AM29F040B.pdf p. 13 Figure 3 "Data# Polling Algorithm": when DQ7 is not
 * the datum and DQ5 = 1, the system reads DQ7 once more (note 2) and, if it is
 * still not the datum, the operation has FAILED. The firmware must stop
 * polling there, not poll on until its own time limit. The write of one byte
 * that does not program must fail, and the reset (Table 4 note 6) must return
 * the part to read mode. */
void test_am29f040b_polling_stops_when_dq5_reports_a_failure(void) {
    NorFlash chip(AM29F040B);
    chip.failing_addresses.insert(0);
    base_write(chip, row(AM29F040B, HOST_AM29F040B), 0, 1,
               Expect().fails().source("the write must fail"));
    TEST_ASSERT_TRUE_MESSAGE(chip.dq5_status_reads >= 1, "non-vacuity: the part must have shown DQ5 = 1");
    TEST_ASSERT_TRUE_MESSAGE(chip.in_read_mode(), "AM29F040B.pdf p.12 Table 4 note 6: the reset after DQ5 = 1");
    char msg[160];
    snprintf(msg, sizeof(msg),
             "AM29F040B.pdf p.13 Figure 3: after DQ5 = 1 the algorithm reads DQ7 once more and fails; "
             "the firmware read %u status bytes with DQ5 = 1",
             (unsigned)chip.dq5_status_reads);
    TEST_ASSERT_TRUE_MESSAGE(chip.dq5_status_reads <= 2, msg);
}

/* AM29F040B.pdf p. 12 Table 4 (Sector Protect Verify: AA/55/90, then read
 * X02 in the sector: 01h protected, 00h unprotected) and p. 7 "Autoselect
 * Mode". */
void test_am29f040b_lock_status_reads_sector_protect_verify(void) {
    NorFlash chip(AM29F040B);
    chip.protected_sectors.insert(0);
    const std::vector<uint8_t> status = base_lock_status(chip, row(AM29F040B, HOST_AM29F040B));
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, status[0], "AM29F040B.pdf p.12 Table 4 note 8: 01h = protected");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, status[1], "the decode must say protected");
}

/* AM29F002B.pdf p. 10 Table 2: SA4 is the 8 KB sector 38000h-39FFFh of the
 * top boot block part. A sector erase there erases those 8 KB only. The
 * Am29F002NBT has no RESET# (p.6), so the row's bus (no pin 1) fits it. The
 * Am29F002BT has RESET# on pin 1: its tests are in the part table. */
void test_am29f002nbt_sector_erase_of_an_8k_boot_sector(void) {
    NorFlash chip(AM29F002NBT);
    base_erase(chip, row(AM29F002NBT, HOST_AM29F002NBT), 0x00, Expect().no_data(), 0x38000);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x38000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x39FFF]);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, chip.mem[0x37FFF], "SA3 must stay programmed");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, chip.mem[0x3A000], "SA5 must stay programmed");
}

/* AM29F002B.pdf p. 17 Table 5 note 4: A17-A11 are don't care in command
 * cycles, so a write at the top of the 256 KB part still decodes. */
void test_am29f002nbt_write_in_the_boot_block(void) {
    NorFlash chip(AM29F002NBT);
    base_write(chip, row(AM29F002NBT, HOST_AM29F002NBT), 0x3C000, 64);
}

/* HY29F040A.pdf p. 36 "Erase and Programming Performance": the sector erase
 * time is 15 s at most. */
void test_hy29f040a_sector_erase_that_takes_the_datasheet_maximum_succeeds(void) {
    NorFlash chip(HY29F040A);
    const Expect e = Expect().source("HY29F040A.pdf p.36: sector erase max 15 s; the firmware gave up first");
    const uint8_t rc = base_erase(chip, row(HY29F040A, HOST_HY29F040A), 0x00, Expect(e).no_data(), 0x10000);
    if (check_data(e, rc)) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0x10000], "the sector must be erased");
    }
}

/* HY29F040A.pdf p. 7 Table 4 note 2: the part decodes A10-A0 in a command
 * cycle. */
void test_hy29f040a_write(void) {
    NorFlash chip(HY29F040A);
    base_write(chip, row(HY29F040A, HOST_HY29F040A), 0x40000, 64);
}

/* SST39SF0x0A.pdf p. 8 Table 4-2 (Byte Program, Chip Erase; note 1: A14-A0)
 * and p. 11 Table 7-2 (TBP 10 us, TSCE 100 ms). */
void test_sst39sf040_write_from_0_erases_the_chip_and_programs(void) {
    NorFlash chip(SST39SF040);
    memset(chip.mem.data(), 0x00, 0x100);
    write_from_0_with_erase(chip, HOST_SST39SF040, 128, "SST39SF0x0A.pdf p.8 Table 4-2: the chip erase, then the program");
}

/* SST39SF0x0A.pdf p. 8 Table 4-2 (Sector Erase: SAX with 30H; note 3: AMS-A12
 * select the sector) and p. 11 (TSE 25 ms): one 4 KB sector only. */
void test_sst39sf040_sector_erase_erases_one_4k_sector(void) {
    NorFlash chip(SST39SF040);
    base_erase(chip, row(SST39SF040, HOST_SST39SF040), 0x00, Expect().no_data(), 0x7F000);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x7F000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x7FFFF]);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, chip.mem[0x7EFFF], "the 4 KB sector below must stay programmed");
}

/* SST39SF0x0A.pdf p. 8 Table 4-2 note 1: A14-A0 are decoded, so the SST part
 * needs the full 5555H/2AAAH addresses. A write high in the part checks that
 * A15-A18 of the command cycles do not change the decode. */
void test_sst39sf040_write_at_the_top_of_the_part(void) {
    NorFlash chip(SST39SF040);
    base_write(chip, row(SST39SF040, HOST_SST39SF040), 0x7FF00, 64);
}

/* ------------------------------------------------------------------------
 * The parts of Memory_Datasheets folders 12-17 (and the Am29F002BT) that
 * have a row in the chip database. Each part gets the same operations, as
 * the host sends them on the pin map of the part's row (DIP32_SST39SF040).
 * A part that has its own tests above gets only the operations of its
 * `ops` mask:
 *
 *   write             64 bytes at the top of the part, without erase
 *   chip_erase        an erase at address 0 (the 6-cycle Chip Erase)
 *   slow_chip_erase   the same, on a part that takes the datasheet maximum
 *                     (only where the maximum is more than the model time)
 *   sector_erase      an erase at the start of sector `sec`
 *   chip_id           the chip ID with the codes of the datasheet
 *   lock_status       the lock status, with the part protected or locked
 *   read              the Read row of the bus operations (/CE and /OE low,
 *                     /WE high): the part holds address_pattern(), the host
 *                     reads the whole row, and each byte must be the byte at
 *                     its address
 *
 * Each operation is followed by one read, as the next command makes it.
 * Each operation runs once for each chip group (_shared/ds_groups.json).
 * ---------------------------------------------------------------------- */

enum NorOp {
    OP_WRITE,
    OP_CHIP_ERASE,
    OP_SLOW_CHIP_ERASE,
    OP_SECTOR_ERASE,
    OP_CHIP_ID,
    OP_LOCK_STATUS,
    OP_READ,
    OP_COUNT
};
static const char* const kNorOpName[OP_COUNT] = {"write",   "chip_erase",  "slow_chip_erase", "sector_erase",
                                                 "chip_id", "lock_status", "read"};

struct NorFwPart {
    const char* name;
    const NorSpec& (*spec)();
    const HostRow* row;         /* the part's database row */
    int sec;                    /* the sector of the sector_erase test */
    uint64_t chip_erase_max_us; /* the datasheet maximum (0: not given or not more than the model time) */
    const char* cite_max;
    unsigned ops; /* the operations of the part, a bit for each NorOp (0: every operation) */
};

#define ERASE_MAX(us, cite) us, cite
#define NO_ERASE_MAX 0, nullptr
#define OPS_READ (1u << OP_READ)

static const NorFwPart kNorParts[] = {
    {"am29f002bt", am29f002bt, &HOST_AM29F002BT, 4, NO_ERASE_MAX},
    {"am29f002bb", am29f002bb, &HOST_AM29F002BB, 4, NO_ERASE_MAX},
    {"am29f002nbb", am29f002nbb, &HOST_AM29F002NBB, 4, NO_ERASE_MAX},
    {"at49f002", at49f002, &HOST_AT49F002, 3, NO_ERASE_MAX},
    {"at49f002n", at49f002n, &HOST_AT49F002N, 1, NO_ERASE_MAX},
    {"at49f002t", at49f002t, &HOST_AT49F002T, 1, NO_ERASE_MAX},
    {"at49f002nt", at49f002nt, &HOST_AT49F002NT, 3, NO_ERASE_MAX},
    {"at49f002a", at49f002a, &HOST_AT49F002A, 3, ERASE_MAX(8000000ULL, "Memory_Datasheets/12/AT49F002A.pdf p.12: tEC max 8 s")},
    {"at49f002an", at49f002an, &HOST_AT49F002AN, 5, ERASE_MAX(8000000ULL, "Memory_Datasheets/12/AT49F002A.pdf p.12: tEC max 8 s")},
    {"at49f002at", at49f002at, &HOST_AT49F002AT, 4, ERASE_MAX(8000000ULL, "Memory_Datasheets/12/AT49F002A.pdf p.12: tEC max 8 s")},
    {"at49f002ant", at49f002ant, &HOST_AT49F002ANT, 2, ERASE_MAX(8000000ULL, "Memory_Datasheets/12/AT49F002A.pdf p.12: tEC max 8 s")},
    {"at49f001", at49f001, &HOST_AT49F001, 3, NO_ERASE_MAX},
    {"at49f001t", at49f001t, &HOST_AT49F001T, 1, NO_ERASE_MAX},
    {"at49f001a", at49f001a, &HOST_AT49F001A, 3, ERASE_MAX(5000000ULL, "Memory_Datasheets/12/AT49F001A.pdf p.11: tEC max 5 s")},
    {"at49f001at", at49f001at, &HOST_AT49F001AT, 1, ERASE_MAX(5000000ULL, "Memory_Datasheets/12/AT49F001A.pdf p.11: tEC max 5 s")},
    {"at49f040", at49f040, &HOST_AT49F040, 1, NO_ERASE_MAX},
    {"at49f040t", at49f040t, &HOST_AT49F040T, 0, NO_ERASE_MAX},
    {"sst39sf010a", sst39sf010a, &HOST_SST39SF010A, 5, ERASE_MAX(100000ULL, "SST39SF0x0A.pdf p.11: TSCE max 100 ms")},
    {"sst39sf020a", sst39sf020a, &HOST_SST39SF020A, 40, ERASE_MAX(100000ULL, "SST39SF0x0A.pdf p.11: TSCE max 100 ms")},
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
    {"a29001t", a29001t, &HOST_A29001T, 4, ERASE_MAX(64000000ULL, "Memory_Datasheets/16/A29001.pdf p.25: chip erase max 64 s")},
    {"a29001u", a29001u, &HOST_A29001U, 1, ERASE_MAX(64000000ULL, "Memory_Datasheets/16/A29001.pdf p.25: chip erase max 64 s")},
    {"a290011t", a290011t, &HOST_A290011T, 4, ERASE_MAX(64000000ULL, "Memory_Datasheets/16/A29001.pdf p.25: chip erase max 64 s")},
    {"a290011u", a290011u, &HOST_A290011U, 1, ERASE_MAX(64000000ULL, "Memory_Datasheets/16/A29001.pdf p.25: chip erase max 64 s")},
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
    {"s29c51001t", s29c51001t, &HOST_S29C51001T, 100, NO_ERASE_MAX},
    {"s29c51001b", s29c51001b, &HOST_S29C51001B, 200, NO_ERASE_MAX},
    {"f29c51001t", f29c51001t, &HOST_F29C51001T, 100, NO_ERASE_MAX},
    {"f29c51001b", f29c51001b, &HOST_F29C51001B, 200, NO_ERASE_MAX},
    {"im29f001t", im29f001t, &HOST_IM29F001T, 100, ERASE_MAX(3000000ULL, "Memory_Datasheets/47/IM29F001.pdf p.7: tWHWH3 max 3 s")},
    {"im29f001b", im29f001b, &HOST_IM29F001B, 200, ERASE_MAX(3000000ULL, "Memory_Datasheets/47/IM29F001.pdf p.7: tWHWH3 max 3 s")},
    {"v29c51001t", v29c51001t, &HOST_V29C51001T, 100, NO_ERASE_MAX},
    {"v29c51001b", v29c51001b, &HOST_V29C51001B, 200, NO_ERASE_MAX},
    {"s29c51004t", s29c51004t, &HOST_S29C51004T, 300, NO_ERASE_MAX},
    {"s29c51004b", s29c51004b, &HOST_S29C51004B, 40, NO_ERASE_MAX},
    {"f29c51004t", f29c51004t, &HOST_F29C51004T, 300, NO_ERASE_MAX},
    {"f29c51004b", f29c51004b, &HOST_F29C51004B, 40, NO_ERASE_MAX},
    {"v29c51004t", v29c51004t, &HOST_V29C51004T, 300, NO_ERASE_MAX},
    {"v29c51004b", v29c51004b, &HOST_V29C51004B, 40, NO_ERASE_MAX},
    {"w39f010", w39f010, &HOST_W39F010, 9, ERASE_MAX(100000ULL, "Memory_Datasheets/17/W39F010.pdf p.16: TEC max 100 ms")},
    /* AM29F002B.pdf p.6 Connection Diagrams (PDIP), pin 1 NC on the Am29F002NB. */
    {"am29f002nbt", am29f002nbt, &HOST_AM29F002NBT, 0, NO_ERASE_MAX, OPS_READ},
    /* AM29F040B.pdf p.4 Connection Diagrams (PDIP). */
    {"am29f040b", am29f040b, &HOST_AM29F040B, 0, NO_ERASE_MAX, OPS_READ},
    /* HY29F040A.pdf p.3 Pin Connection (PDIP). */
    {"hy29f040a", hy29f040a, &HOST_HY29F040A, 0, NO_ERASE_MAX, OPS_READ},
    /* SST39SF0x0A.pdf p.3 Figure 2-1 (32-lead PDIP): A18 on pin 1, A17 on pin 30. */
    {"sst39sf040", sst39sf040, &HOST_SST39SF040, 0, NO_ERASE_MAX, OPS_READ},
};

#undef ERASE_MAX
#undef NO_ERASE_MAX
#undef OPS_READ

/* The part table gives the part the operation. */
static bool has_op(const NorFwPart& p, int op) {
    if (p.ops != 0 && (p.ops & (1u << op)) == 0) return false;
    if (op == OP_SLOW_CHIP_ERASE && p.chip_erase_max_us == 0) return false;
    return true;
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

/* One operation of a part. */
static void part_test(const NorFwPart& p, int op) {
    NorSpec spec = p.spec();
    if (op == OP_SLOW_CHIP_ERASE) {
        spec.chip_erase_us = p.chip_erase_max_us;
    }
    NorFlash chip(spec);
    const Target t = row(spec, *p.row).then_read();
    Expect e;
    switch (op) {
        case OP_WRITE: base_write(chip, t, spec.size - 64, 64, e); break;
        case OP_CHIP_ERASE: base_erase(chip, t, 0x00, e.source(spec.cite_erase)); break;
        case OP_SLOW_CHIP_ERASE: base_erase(chip, t, 0x00, e.source(p.cite_max)); break;
        case OP_SECTOR_ERASE: {
            const uint8_t rc = base_erase(chip, t, 0x00, Expect(e).no_data(), spec.sector_starts[p.sec]);
            if (check_data(e, rc)) {
                assert_sector_erase(chip, spec, p.sec);
            }
            break;
        }
        case OP_CHIP_ID: base_chip_id(chip, t, (uint16_t)(spec.manufacturer_id << 8 | spec.device_id), e); break;
        case OP_LOCK_STATUS: {
            protect_for_lock_status(chip, spec);
            const std::vector<uint8_t> status = base_lock_status(chip, t, e);
            if (e.data) {
                TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, status[1], spec.cite_id);
            }
            break;
        }
        case OP_READ: base_read(chip, t, read_cite(spec), e); break;
        default: break;
    }
}

static void run_part_tests(void) {
    run_part_table(kNorParts, kNorOpName, OP_COUNT, has_op, part_test, __LINE__);
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv, ds::FIRMWARE_SUITE)) return r;
    UNITY_BEGIN();
    RUN_GROUP_TEST(test_am29f040b_write_from_0_erases_the_chip_and_programs, HOST_AM29F040B, "write");
    RUN_GROUP_TEST(test_am29f040b_chip_erase_that_takes_the_datasheet_maximum_succeeds, HOST_AM29F040B, "chip_erase");
    RUN_GROUP_TEST(test_am29f040b_sector_erase_erases_only_that_sector, HOST_AM29F040B, "sector_erase");
    RUN_GROUP_TEST(test_am29f040b_byte_that_does_not_program_fails_and_resets_the_part, HOST_AM29F040B, "write");
    RUN_GROUP_TEST(test_am29f040b_polling_stops_when_dq5_reports_a_failure, HOST_AM29F040B, "write");
    RUN_GROUP_TEST(test_am29f040b_lock_status_reads_sector_protect_verify, HOST_AM29F040B, "lock_status");
    RUN_GROUP_TEST(test_am29f002nbt_sector_erase_of_an_8k_boot_sector, HOST_AM29F002NBT, "sector_erase");
    RUN_GROUP_TEST(test_am29f002nbt_write_in_the_boot_block, HOST_AM29F002NBT, "write");
    RUN_GROUP_TEST(test_hy29f040a_sector_erase_that_takes_the_datasheet_maximum_succeeds, HOST_HY29F040A, "sector_erase");
    RUN_GROUP_TEST(test_hy29f040a_write, HOST_HY29F040A, "write");
    RUN_GROUP_TEST(test_sst39sf040_write_from_0_erases_the_chip_and_programs, HOST_SST39SF040, "write");
    RUN_GROUP_TEST(test_sst39sf040_sector_erase_erases_one_4k_sector, HOST_SST39SF040, "sector_erase");
    RUN_GROUP_TEST(test_sst39sf040_write_at_the_top_of_the_part, HOST_SST39SF040, "write");
    run_part_tests();
    report_untested_groups();
    return ds::end_tests();
}
