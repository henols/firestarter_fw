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

#include <deque>
#include <initializer_list>
#include <string>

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
static const PageFlashSpec& AT29C020 = at29c020();
static const PageFlashSpec& AT29C040A = at29c040a();
static const PageFlashSpec& W29C040 = w29c040();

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

/* ------------------------------------------------------------------------
 * The part operations. Each part of kPageParts gets a test for each
 * operation in its `ops`:
 *   write          write_len bytes of pattern() at write_start: the part
 *                  holds them, and no datasheet rule was broken
 *   chip_erase     the 6-byte chip erase of a part that holds 00h: each
 *                  byte reads FFh
 *   check_chip_id  the chip ID command with chip_id (the manufacturer and
 *                  device codes of the datasheet), then one access
 *   read           the part holds address_pattern(), the host reads the
 *                  whole row, and each byte must be the byte at its address
 *                  (the Read row of the operating modes: /CE and /OE low,
 *                  /WE high)
 *   pin_map_matches_the_datasheet
 *                  each address line, /WE and each line that the row holds
 *                  high is on the pin that the DIP drawing of the datasheet
 *                  gives (ds::assert_pin_map). The W29C040 has no DIP
 *                  package.
 *
 * AT29LV256, W29C010M and W29C512A have no row.
 *
 * A part operation that the firmware does not do as the datasheet shows is
 * in kPageKnown, with its guard (_breaks_only_tracked_rules). The guard runs
 * in every CI.
 * ---------------------------------------------------------------------- */

enum PageOp { OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ, OP_PIN_MAP, OP_COUNT };
static const char* const kPageOpName[OP_COUNT] = {"write", "chip_erase", "check_chip_id", "read",
                                                  "pin_map_matches_the_datasheet"};
#define OPS(...) ops_mask({__VA_ARGS__})
static constexpr unsigned ops_mask(std::initializer_list<PageOp> ops) {
    unsigned m = 0;
    for (PageOp op : ops) m |= 1u << op;
    return m;
}

struct PagePart {
    const char* name;
    const PageFlashSpec& (*spec)();
    const HostRow* row; /* the part's database row */
    unsigned ops;       /* OPS(...): the part operations of the part */
    uint32_t write_start;
    uint32_t write_len;
    const char* write_sdp_cite;  /* SDP is on after the write (nullptr: not checked) */
    const char* erase_cite;      /* the message of the FFh checks (nullptr: the spec's cite_erase) */
    const char* erase_idle_cite; /* the erase is over when the command ends (nullptr: not checked) */
    uint16_t chip_id;            /* manufacturer << 8 | device */
};

static const PagePart kPageParts[] = {
    /* AT29C010A.pdf p. 4: the optional chip erase, "see Software Chip Erase
     * application note". Note 0550B p. 1: the 6-byte code, tEC 20 ms max.
     * AT29C010A.pdf p.1 Pin Configurations (DIP Top View). */
    {"at29c010a", at29c010a, &HOST_AT29C010A, OPS(OP_CHIP_ERASE, OP_READ, OP_PIN_MAP), 0, 0, nullptr, nullptr,
     nullptr, 0},
    /* W29C020C.pdf p. 7: the six-byte chip erase, then "Pause 50 mS".
     * W29C020C.pdf p.2 Pin Configurations (32-pin DIP). */
    {"w29c020c", w29c020c, &HOST_W29C020C, OPS(OP_CHIP_ERASE, OP_READ, OP_PIN_MAP), 0, 0, nullptr, nullptr,
     "W29C020C.pdf p.7: the erase must be over when the command ends", 0},
    /* SST29EE010.pdf p. 2 "Write" and p. 6 Table 4: AA/55/A0 and up to 128
     * bytes of one page (A7-A16), then T_WC.
     * SST29EE010.pdf p. 6 Table 4 (Software Chip-Erase) and p. 11 Table 13:
     * T_SCE 20 ms.
     * SST29EE010.pdf p.5 Figure 2 (32-pin PDIP). */
    {"sst29ee010", sst29ee010, &HOST_SST29EE010, OPS(OP_WRITE, OP_CHIP_ERASE, OP_READ, OP_PIN_MAP), 0x1F000, 384,
     "SST29EE010.pdf p.2: the SDP write command leaves SDP on", "SST29EE010.pdf p.6 Table 4", nullptr, 0},

    /* The parts of Memory_Datasheets/ folders 08-10 that have a row: two
     * pages at the top of the part (the highest address line), the chip
     * erase, and the chip ID with its guard. */

    /* Memory_Datasheets/09/AT29C020.pdf p. 10: PAUSE 10 mS after the entry
     * and the exit.
     * Memory_Datasheets/09/AT29C020.pdf p.1 Pin Configurations (DIP Top View). */
    {"at29c020", at29c020, &HOST_AT29C020,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ, OP_PIN_MAP), 0x40000 - 2 * 256, 2 * 256, nullptr,
     nullptr, nullptr, 0x1FDA},
    /* Memory_Datasheets/09/AT29C040A.pdf p. 12: PAUSE 10 mS after the entry
     * and the exit.
     * Memory_Datasheets/09/AT29C040A.pdf p.1 Pin Configurations (DIP Top View). */
    {"at29c040a", at29c040a, &HOST_AT29C040A,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ, OP_PIN_MAP), 0x80000 - 2 * 256, 2 * 256, nullptr,
     nullptr, nullptr, 0x1FA4},
    /* Memory_Datasheets/09/AT29C512.pdf p. 10: PAUSE 10 mS after the entry
     * and the exit.
     * Memory_Datasheets/09/AT29C512.pdf p.1 Pin Configurations (DIP Top View). */
    {"at29c512", at29c512, &HOST_AT29C512,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ, OP_PIN_MAP), 0x10000 - 2 * 128, 2 * 128, nullptr,
     nullptr, nullptr, 0x1F5D},
    /* Memory_Datasheets/10/W29C040.pdf p. 8: Pause 10 uS. */
    {"w29c040", w29c040, &HOST_W29C040, OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ),
     0x80000 - 2 * 256, 2 * 256, nullptr, nullptr, nullptr, 0xDA46},
    /* Memory_Datasheets/10/W29EE011.pdf p. 4, p. 8: the product ID entry is
     * AA/55/80/AA/55/60 only.
     * Memory_Datasheets/10/W29EE011.pdf p.2 Pin Configurations (32-pin DIP). */
    {"w29ee011", w29ee011, &HOST_W29EE011,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ, OP_PIN_MAP), 0x20000 - 2 * 128, 2 * 128, nullptr,
     nullptr, nullptr, 0xDAC1},
    /* Memory_Datasheets/08/AT29C256.pdf p. 1: /WE is pin 1 and A14 is pin 27.
     * Two pages at the top (A14 high).
     * Memory_Datasheets/08/AT29C256.pdf p. 3 and note 0550B p. 1: the chip
     * erase.
     * Memory_Datasheets/08/AT29C256.pdf p. 10: AA/55/90, PAUSE 10 mS, 1F/DC.
     * Memory_Datasheets/08/AT29C256.pdf p.1 Pin Configurations (DIP Top View). */
    {"at29c256", at29c256, &HOST_AT29C256,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ, OP_PIN_MAP), 0x8000 - 128, 128, nullptr, nullptr,
     nullptr, 0x1FDC},
};

/* The guard of a known failure. */
enum PageGuard {
    GUARD_TRACKED_OK,             /* only violations that the issues track; no error */
    GUARD_TRACKED,                /* only violations that the issues track; the result is not checked */
    GUARD_NO_POWER_UP,            /* the part with no power-up times: the datasheet result */
    GUARD_NO_POWER_UP_TRACKED_OK, /* the part with no power-up times: only tracked violations; no error */
};

struct PageKnown {
    const char* name;
    PageOp op;
    const char* issues; /* the issues of the operation test */
    const char* reason;
    unsigned shields; /* the shields of the known failure: DS_REV2, DS_REV01 (0: every shield) */
    PageGuard guard;
    const char* guard_issues; /* the issues of the guard */
    const char* keys;         /* the rule keys that guard_issues track */
};

static const PageKnown kPageKnown[] = {
    {"at29c020", OP_CHECK_CHIP_ID, I_ID_PAUSE, "no 10 ms t_IDA wait", 0, GUARD_TRACKED_OK, I_ID_PAUSE, K_ID_PAUSE},
    {"at29c040a", OP_CHECK_CHIP_ID, I_ID_PAUSE, "no 10 ms t_IDA wait", 0, GUARD_TRACKED_OK, I_ID_PAUSE, K_ID_PAUSE},
    {"at29c512", OP_CHECK_CHIP_ID, I_ID_PAUSE, "no 10 ms t_IDA wait", 0, GUARD_TRACKED_OK, I_ID_PAUSE, K_ID_PAUSE},
    {"w29c040", OP_CHECK_CHIP_ID, I_ID_PAUSE, "no 10 us t_IDA wait", 0, GUARD_TRACKED_OK, I_ID_PAUSE, K_ID_PAUSE},
    {"w29ee011", OP_CHECK_CHIP_ID, I_SHORT_ID, "AA/55/90 is not an entry of the part", 0, GUARD_TRACKED, I_SHORT_ID,
     K_SHORT_ID},
    /* On a Rev 0/1 shield the operation test runs. The guard runs on each
     * shield. */
    {"at29c256", OP_WRITE, I_PWR, R_PWR, DS_REV2, GUARD_NO_POWER_UP, I_PWR, ""},
    {"at29c256", OP_CHIP_ERASE, I_PWR, R_PWR, DS_REV2, GUARD_NO_POWER_UP, I_PWR, ""},
    {"at29c256", OP_CHECK_CHIP_ID, I_ID_PAUSE DS_ON_REV2(I_PWR), "no 10 ms t_IDA wait after the ID entry", 0,
     GUARD_NO_POWER_UP_TRACKED_OK, I_ID_PAUSE, K_ID_PAUSE},
};

static const PagePart* g_part = nullptr;
static PageOp g_op = OP_WRITE;
static const PageKnown* g_known = nullptr;

/* The known failure entry of the part operation, on any shield. */
static const PageKnown* known_failure(const char* name, PageOp op) {
    for (const PageKnown& k : kPageKnown) {
        if (strcmp(k.name, name) == 0 && k.op == op) {
            return &k;
        }
    }
    return nullptr;
}

static bool known_on_this_shield(const PageKnown& k) {
    return k.shields == 0 || ((k.shields >> ds::kBuildShield) & 1u);
}

/* The shared operation tests (_shared/ds_shared.h): the groups that
 * scripts/ds_shared_groups.py found in the trace run. */
static const std::vector<ds::SharedGroup> kShared = {
    {"chip_erase", "at29c010a", {"sst29ee010", "w29ee011"}},
    {"chip_erase", "at29c040a", {"w29c040"}},
    {"read", "at29c010a", {"sst29ee010", "w29ee011"}},
    {"read", "at29c040a", {"w29c040"}},
};

static const PagePart* find_part(const char* name) {
    for (const PagePart& p : kPageParts) {
        if (strcmp(p.name, name) == 0) return &p;
    }
    return nullptr;
}

/* The part table gives the part the operation. */
static bool has_op(const PagePart& p, int op) {
    return op >= 0 && op < OP_COUNT && ((p.ops >> op) & 1u) != 0;
}

static int op_of(const char* name) {
    for (int op = 0; op < OP_COUNT; op++) {
        if (strcmp(kPageOpName[op], name) == 0) return op;
    }
    return -1;
}

/* All that run_op() sends to the firmware or attaches for the operation, the
 * checks of the row, and the known failure entry. */
static std::string share_key(const PagePart& p, PageOp op) {
    const PageFlashSpec& s = p.spec();
    const PageKnown* k = known_failure(p.name, op);
    ds::ShareKey key;
    key.row(*p.row).add(ds::wiring(s, *p.row)).add((uint64_t)op).add((uint64_t)s.size).add((uint64_t)s.page_size);
    if (op == OP_WRITE) {
        key.add((uint64_t)p.write_start).add((uint64_t)p.write_len).add((uint64_t)(p.write_sdp_cite != nullptr));
    }
    if (op == OP_CHIP_ERASE) key.add((uint64_t)(p.erase_idle_cite != nullptr));
    if (op == OP_CHECK_CHIP_ID) key.add((uint64_t)p.chip_id);
    key.add(k ? k->issues : "").add(k ? k->guard_issues : "").add(k ? k->keys : "");
    key.add((uint64_t)(k ? k->shields : 0)).add((uint64_t)(k ? k->guard : 0));
    return key.bytes();
}

/* Each part of the groups has the operation in the part table. */
static void test_shared_groups_name_part_operations(void) {
    ds::assert_groups_name_parts(kShared, [](const char* name, const char* op) {
        const PagePart* p = find_part(name);
        return p && has_op(*p, op_of(op));
    });
}

static ReadResult read_row(PageFlash& chip, const PageFlashSpec& spec, const HostRow& row) {
    attach(&chip, wiring(spec, row), row.pins);
    firestarter_handle_t h = make_handle(PROTO_FLASH_5V_PAGE, CMD_READ, row.pins, row.size, row.bus, DB_FLAGS_NONE);
    return read_seeded(chip.mem, &h);
}

struct PageRun {
    uint8_t rc;
    ReadResult read;
};

/* Runs operation `op` of part `p` on `chip`. */
static PageRun run_op(PageFlash& chip, const PageFlashSpec& s, const PagePart& p, PageOp op) {
    PageRun r{};
    const HostRow& row = *p.row;
    switch (op) {
        case OP_WRITE: {
            firestarter_handle_t h = command(chip, s, row, CMD_WRITE);
            r.rc = write_pattern(&h, p.write_start, p.write_len);
            break;
        }
        case OP_CHIP_ERASE: {
            memset(chip.mem.data(), 0x00, chip.mem.size());
            firestarter_handle_t h = command(chip, s, row, CMD_ERASE);
            r.rc = run(&h, 0, nullptr, 0);
            break;
        }
        case OP_CHECK_CHIP_ID: {
            firestarter_handle_t h = command(chip, s, row, CMD_CHECK_CHIP_ID);
            h.chip_id = p.chip_id;
            r.rc = run_then_access(chip, &h);
            break;
        }
        case OP_READ:
            r.read = read_row(chip, s, row);
            r.rc = r.read.rc;
            break;
        default: break;
    }
    return r;
}

/* The datasheet result of each operation. */
static void assert_datasheet_result(PageFlash& chip, const PageFlashSpec& s, const PagePart& p, PageOp op,
                                    const PageRun& r) {
    switch (op) {
        case OP_WRITE:
            DS_ASSERT_OK(r.rc);
            DS_ASSERT_NO_VIOLATIONS(chip);
            assert_holds(chip.mem, p.write_start, p.write_len);
            if (p.write_sdp_cite) {
                TEST_ASSERT_TRUE_MESSAGE(chip.sdp_enabled, p.write_sdp_cite);
            }
            break;
        case OP_CHIP_ERASE: {
            const char* cite = p.erase_cite ? p.erase_cite : s.cite_erase;
            DS_ASSERT_OK(r.rc);
            DS_ASSERT_NO_VIOLATIONS(chip);
            TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0], cite);
            TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[s.size - 1], cite);
            if (p.erase_idle_cite) {
                TEST_ASSERT_TRUE_MESSAGE(chip.idle(now_us()), p.erase_idle_cite);
            }
            break;
        }
        case OP_CHECK_CHIP_ID:
            DS_ASSERT_NO_VIOLATIONS(chip);
            DS_ASSERT_OK(r.rc);
            break;
        case OP_READ:
            DS_ASSERT_NO_VIOLATIONS(chip);
            assert_read_matches(r.read, p.row->size, read_cite(s));
            break;
        default: break;
    }
}

/* The part without its power-up times (I_PWR): the spec of a guard. On a
 * Rev 0/1 shield VCC is on from the start, so the times have no effect. */
static PageFlashSpec no_power_up(const PageFlashSpec& spec) {
    PageFlashSpec s = spec;
    s.t_pur_us = 0;
    s.t_puw_us = 0;
    return s;
}

/* The test of one part operation: the datasheet result. */
static void test_part_op(void) {
    if (g_known && known_on_this_shield(*g_known) && !(DS_KNOWN_FAILURES)) {
        static char msg[320];
        snprintf(msg, sizeof(msg), "known datasheet divergence (henols/firestarter %s): %s (run " DS_STRICT_RUN ")",
                 g_known->issues, g_known->reason);
        TEST_IGNORE_MESSAGE(msg);
    }
    if (const ds::SharedGroup* g = ds::shared_lead(kShared, g_part->name, kPageOpName[g_op])) {
        ds::assert_shared(*g, [](const char* name) { return share_key(*find_part(name), g_op); });
    }
    const PageFlashSpec& s = g_part->spec();
    if (g_op == OP_PIN_MAP) {
        /* The pinout cite: PageFlashSpec::pinout of the part (page_flash_parts.h). */
        assert_pin_map(s, *g_part->row);
        return;
    }
    PageFlash chip(s);
    const PageRun r = run_op(chip, s, *g_part, g_op);
    assert_datasheet_result(chip, s, *g_part, g_op, r);
}

/* The guard of a known failure. GUARD_TRACKED_OK and GUARD_TRACKED: each
 * firmware violation is one that the issues track. GUARD_NO_POWER_UP: the
 * part with no power-up time (I_PWR) gives the datasheet result, so only the
 * wait after VCC rises is missing. */
static void test_part_op_guard(void) {
    const bool no_pu = g_known->guard == GUARD_NO_POWER_UP || g_known->guard == GUARD_NO_POWER_UP_TRACKED_OK;
    const PageFlashSpec s = no_pu ? no_power_up(g_part->spec()) : g_part->spec();
    PageFlash chip(s);
    const PageRun r = run_op(chip, s, *g_part, g_op);
    if (g_known->guard == GUARD_NO_POWER_UP) {
        assert_datasheet_result(chip, s, *g_part, g_op, r);
        return;
    }
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, g_known->guard_issues, g_known->keys);
    if (g_known->guard != GUARD_TRACKED) {
        DS_ASSERT_OK(r.rc);
    }
}

static void run_part_tests(void) {
    static std::deque<std::string> names; /* Unity keeps the name pointers: a deque does not move them */
    RUN_TEST(test_shared_groups_name_part_operations);
    for (const PagePart& p : kPageParts) {
        for (int op = 0; op < OP_COUNT; op++) {
            if (!has_op(p, op)) {
                continue;
            }
            /* A member of a shared group has no test of its own. The trace
             * run (DS_TRACE) runs every part, to find the groups. */
            if (!DS_TRACE && ds::shared_member(kShared, p.name, kPageOpName[op])) {
                continue;
            }
            g_part = &p;
            g_op = (PageOp)op;
            g_known = known_failure(p.name, g_op);
            names.push_back(std::string("test_") + p.name + "_" + kPageOpName[op]);
            if (DS_TRACE) ds::trace_part_op(p.name, kPageOpName[op], share_key(p, g_op));
            ds::run_test(test_part_op, names.back().c_str(), __LINE__);
            if (g_known) {
                names.push_back(std::string("test_") + p.name + "_" + kPageOpName[op] + "_breaks_only_tracked_rules");
                ds::run_test(test_part_op_guard, names.back().c_str(), __LINE__);
            }
        }
    }
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv)) return r;
    UNITY_BEGIN();
    RUN_TEST(test_at29c010a_write_of_four_sectors);
    RUN_TEST(test_at29c010a_partial_sector_write);
    RUN_TEST(test_w29c020c_write_with_sdp_enabled_at_the_top_of_the_part);
    RUN_TEST(test_w29c020c_chip_erase_with_a_locked_boot_block_fails);
    RUN_TEST(test_w29c020c_lock_status_reports_a_locked_boot_block);
    RUN_TEST(test_w29c020c_lock_status_breaks_only_tracked_rules);
    RUN_TEST(test_at29c010a_chip_id_waits_after_entry_and_exit);
    RUN_TEST(test_at29c010a_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_w29c020c_chip_id_waits_after_entry);
    RUN_TEST(test_w29c020c_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_w29c020c_write_cycle_that_never_ends_fails_the_write);
    RUN_TEST(test_at29c020_at29c040a_w29c040_lock_status_reports_a_locked_boot_block);
    RUN_TEST(test_at29c020_at29c040a_w29c040_lock_status_breaks_only_tracked_rules);
    run_part_tests();
    return UNITY_END();
}
