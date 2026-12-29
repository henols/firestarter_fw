/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Protocol 0x05 (configure_flash_5v_page) against datasheet models of the
 * Atmel AT29C010A, the Winbond W29C020C and the SST SST29EE010, and of the
 * parts of Memory_Datasheets/ folders 08-10 that have a row: AT29C256,
 * AT29C020, AT29C040A, AT29C512, W29C010, W29C040 and W29EE011
 * (_shared/ds_models/page_flash.h names every source page).
 *
 * Not here: the W29C010M and W29C512A (no row). Their models have
 * self-tests only. The AT29C040 row has no datasheet in the repository.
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

#include <initializer_list>
#include <vector>

#include "../_shared/ds_part_table.h"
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

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

/* The command of a row as the host sends it: the pin map and the page size,
 * with the part (no VPP pin) connected as its datasheet draws it. The
 * database clears FLAG_CAN_ERASE for algorithm 5. Only the `erase` command
 * sets it, for that one command (firestarter_app
 * firestarter/flash4_erase_gate.py with_erase_flag). */
static Target row_of(const PageFlashSpec& spec, const HostRow& row) {
    return row_target(PROTO_FLASH_5V_PAGE, row, DB_FLAGS_NONE)
        .page((uint16_t)spec.page_size)
        .erase_with(DB_FLAGS_ERASABLE)
        .wired(wiring(spec, row));
}

/* AT29C010A.pdf p. 2 "Program": the whole 128-byte sector is loaded, then
 * programmed in t_WC. p. 10: with AA/55/A0 before each sector, and note 2:
 * the part is in the data protect state after the program cycle. */
void test_at29c010a_write_of_four_sectors(void) {
    PageFlash chip(AT29C010A);
    memset(chip.mem.data(), 0x00, 0x400);
    base_write(chip, row_of(AT29C010A, HOST_AT29C010A), 0, 512);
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
    firestarter_handle_t h = command(chip, row_of(AT29C010A, HOST_AT29C010A), CMD_WRITE);
    const uint8_t rc = run(&h, 0x40, data, sizeof(data));
    check(chip, rc, Expect().any());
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
    memset(chip.mem.data(), 0x00, 0x20000); /* old data in the lower half */
    base_write(chip, row_of(W29C020C, HOST_W29C020C), 0x40000 - 256, 256);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, chip.mem[0x1FF00], "A17 must select the upper half");
}

/* W29C020C.pdf p. 4: "Once the boot block programming lockout feature is
 * activated, the chip erase function will be disabled." The erase must fail;
 * it must not report a blank part. */
void test_w29c020c_chip_erase_with_a_locked_boot_block_fails(void) {
    PageFlash chip(W29C020C);
    chip.upper_boot_block_locked = true;
    base_erase(chip, row_of(W29C020C, HOST_W29C020C), 0x00,
               Expect().fails().source("W29C020C.pdf p.4: the chip erase is disabled"));
}

/* W29C020C.pdf p. 4 "Data Polling": DQ7 shows the true data only when the
 * write cycle is complete. A part whose cycle does not end must fail the
 * write; it must not be reported as written. */
void test_w29c020c_write_cycle_that_never_ends_fails_the_write(void) {
    PageFlash chip(W29C020C);
    chip.cycle_never_ends = true;
    base_write(chip, row_of(W29C020C, HOST_W29C020C), 0, 128, Expect().fails().source("the write must fail"));
}

/* ------------------------------------------------------------------------
 * The part operations. Each part of kPageParts gets a test for each
 * operation in its `ops`:
 *   write          write_len bytes of pattern() at write_start (base_write):
 *                  the part holds them, and no datasheet rule was broken
 *   chip_erase     the 6-byte chip erase of a part that holds 00h
 *                  (base_erase): each byte reads FFh
 *   check_chip_id  the chip ID command with chip_id (the manufacturer and
 *                  device codes of the datasheet), then one access
 *                  (base_chip_id)
 *   read           the part holds address_pattern(), the host reads the
 *                  whole row, and each byte must be the byte at its address
 *                  (the Read row of the operating modes: /CE and /OE low,
 *                  /WE high) (base_read)
 *   lock_status    the lock status command of a part whose lower boot block
 *                  is locked, then one access (base_lock_status): the
 *                  firmware sends the raw byte (FFh: locked) and the decode
 *                  01h (locked)
 *
 * W29C010M and W29C512A have no row.
 *
 * Each operation runs once for each chip group (_shared/ds_groups.json).
 * ---------------------------------------------------------------------- */

enum PageOp { OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ, OP_LOCK_STATUS, OP_COUNT };
static const char* const kPageOpName[OP_COUNT] = {"write", "chip_erase", "check_chip_id", "read", "lock_status"};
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
    const char* lock_cite;       /* the message of the decode check of lock_status */
    const char* lock_raw_cite;   /* the message of the raw byte check of lock_status (nullptr: not checked) */
};

static const PagePart kPageParts[] = {
    /* AT29C010A.pdf p. 4: the optional chip erase, "see Software Chip Erase
     * application note". Note 0550B p. 1: the 6-byte code, tEC 20 ms max.
     * AT29C010A.pdf p. 12 "Software Product Identification Entry": AA/55/90,
     * then PAUSE 10 mS before the ID read; the exit AA/55/F0 is followed by
     * PAUSE 10 mS. Codes 1F/D5 (note 5).
     * AT29C010A.pdf p.1 Pin Configurations (DIP Top View). */
    {"at29c010a", at29c010a, &HOST_AT29C010A, OPS(OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ), 0, 0,
     nullptr, nullptr, nullptr, 0x1FD5, nullptr, nullptr},
    /* W29C020C.pdf p. 7: the six-byte chip erase, then "Pause 50 mS".
     * W29C020C.pdf p. 8: Pause 10 uS after product ID entry, before the read
     * of DA/45 at 00000/00001, and after the exit.
     * W29C020C.pdf p. 4 and p. 8 note (4): in product ID mode, address 00002
     * reads FF when the lockout of the first 8 KB is on, FE when the block
     * can be programmed. AT29C010A.pdf p. 4 gives the same codes. A locked
     * block must be reported as locked (decode 0x01).
     * W29C020C.pdf p.2 Pin Configurations (32-pin DIP). */
    {"w29c020c", w29c020c, &HOST_W29C020C, OPS(OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ, OP_LOCK_STATUS),
     0, 0, nullptr, nullptr, "W29C020C.pdf p.7: the erase must be over when the command ends", 0xDA45,
     "W29C020C.pdf p.8 note (4): FF = lockout on; the decode must say locked",
     "W29C020C.pdf p.8 note (4): the raw byte of a locked block"},
    /* SST29EE010.pdf p. 2 "Write" and p. 6 Table 4: AA/55/A0 and up to 128
     * bytes of one page (A7-A16), then T_WC.
     * SST29EE010.pdf p. 6 Table 4 (Software Chip-Erase) and p. 11 Table 13:
     * T_SCE 20 ms.
     * SST29EE010.pdf p.5 Figure 2 (32-pin PDIP). */
    {"sst29ee010", sst29ee010, &HOST_SST29EE010, OPS(OP_WRITE, OP_CHIP_ERASE, OP_READ), 0x1F000, 384,
     "SST29EE010.pdf p.2: the SDP write command leaves SDP on", "SST29EE010.pdf p.6 Table 4", nullptr, 0, nullptr,
     nullptr},

    /* The parts of Memory_Datasheets/ folders 08-10 that have a row: two
     * pages at the top of the part (the highest address line), the chip
     * erase, and the chip ID. */

    /* Memory_Datasheets/09/AT29C020.pdf p. 10: PAUSE 10 mS after the entry
     * and the exit.
     * Memory_Datasheets/09/AT29C020.pdf p. 4: FF at 00002 means that the
     * lower boot block is locked.
     * Memory_Datasheets/09/AT29C020.pdf p.1 Pin Configurations (DIP Top View). */
    {"at29c020", at29c020, &HOST_AT29C020,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ, OP_LOCK_STATUS), 0x40000 - 2 * 256, 2 * 256,
     nullptr, nullptr, nullptr, 0x1FDA, "Memory_Datasheets/09/AT29C020.pdf p.4: FF = lockout on", nullptr},
    /* Memory_Datasheets/09/AT29C040A.pdf p. 12: PAUSE 10 mS after the entry
     * and the exit.
     * Memory_Datasheets/09/AT29C040A.pdf p. 4: FF at 00002 means that the
     * lower boot block is locked.
     * Memory_Datasheets/09/AT29C040A.pdf p.1 Pin Configurations (DIP Top View). */
    {"at29c040a", at29c040a, &HOST_AT29C040A,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ, OP_LOCK_STATUS), 0x80000 - 2 * 256, 2 * 256,
     nullptr, nullptr, nullptr, 0x1FA4, "Memory_Datasheets/09/AT29C040A.pdf p.4: FF = lockout on", nullptr},
    /* Memory_Datasheets/09/AT29C512.pdf p. 10: PAUSE 10 mS after the entry
     * and the exit.
     * Memory_Datasheets/09/AT29C512.pdf p.1 Pin Configurations (DIP Top View). */
    {"at29c512", at29c512, &HOST_AT29C512,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ), 0x10000 - 2 * 128, 2 * 128, nullptr,
     nullptr, nullptr, 0x1F5D, nullptr, nullptr},
    /* Memory_Datasheets/10/W29C040.pdf p. 8: Pause 10 uS.
     * Memory_Datasheets/10/W29C040.pdf p. 4 and p. 8 notes 4, 5: FF at 00002
     * means that the lower boot block is locked. */
    {"w29c040", w29c040, &HOST_W29C040, OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ, OP_LOCK_STATUS),
     0x80000 - 2 * 256, 2 * 256, nullptr, nullptr, nullptr, 0xDA46,
     "Memory_Datasheets/10/W29C040.pdf p.8 note 4: FF = lockout on", nullptr},
    /* Memory_Datasheets/10/W29C010.pdf p. 8: the 3-byte and the 6-byte
     * product ID entry, Pause 10 mS.
     * Memory_Datasheets/10/W29C010.pdf p.2 Pin Configurations (32-pin DIP). */
    {"w29c010", w29c010, &HOST_W29C010,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ), 0x20000 - 2 * 128, 2 * 128, nullptr,
     nullptr, nullptr, 0xDAC1, nullptr, nullptr},
    /* Memory_Datasheets/10/W29EE011.pdf p. 4, p. 8: the product ID entry is
     * AA/55/80/AA/55/60 only.
     * Memory_Datasheets/10/W29EE011.pdf p.2 Pin Configurations (32-pin DIP). */
    {"w29ee011", w29ee011, &HOST_W29EE011,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ), 0x20000 - 2 * 128, 2 * 128, nullptr,
     nullptr, nullptr, 0xDAC1, nullptr, nullptr},
    /* Memory_Datasheets/08/AT29C256.pdf p. 1: /WE is pin 1 and A14 is pin 27.
     * Two pages at the top (A14 high).
     * Memory_Datasheets/08/AT29C256.pdf p. 3 and note 0550B p. 1: the chip
     * erase.
     * Memory_Datasheets/08/AT29C256.pdf p. 10: AA/55/90, PAUSE 10 mS, 1F/DC.
     * Memory_Datasheets/08/AT29C256.pdf p.1 Pin Configurations (DIP Top View). */
    {"at29c256", at29c256, &HOST_AT29C256,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ), 0x8000 - 128, 128, nullptr, nullptr,
     nullptr, 0x1FDC, nullptr, nullptr},

    /* The parts of Memory_Datasheets/ folders 08 and 47 whose model is the
     * only model of its row: two pages at the top of the part, the chip
     * erase, the chip ID and the read. A part with boot blocks also has the
     * lock status. */

    /* Memory_Datasheets/08/AT29C257.pdf p. 10: AA/55/90, PAUSE 10 mS, 1F/DC.
     * The sheet draws a PLCC only: the test wires the row bus. */
    {"at29c257", at29c257, &HOST_AT29C257,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ), 0x8000 - 2 * 64, 2 * 64, nullptr, nullptr,
     nullptr, 0x1FDC, nullptr, nullptr},
    /* Memory_Datasheets/08/AT29LV256.pdf p. 1, p. 2: 64-byte sectors. Two
     * sectors at the top (A14 high).
     * Memory_Datasheets/08/AT29LV256.pdf p. 9: AA/55/90, PAUSE 20 mS, 1F/BC.
     * Memory_Datasheets/08/AT29LV256.pdf p. 4: VCC 3.3 V +-0.3 V. The test
     * runs the part at that VCC.
     * The sheet draws a PLCC and a TSOP only: the test wires the row bus. */
    {"at29lv256", at29lv256, &HOST_AT29LV256,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ), 0x8000 - 2 * 64, 2 * 64, nullptr, nullptr,
     nullptr, 0x1FBC, nullptr, nullptr},
    /* Memory_Datasheets/47/SST29EE020.pdf p. 4 Table 1: BF/10.
     * Memory_Datasheets/47/SST29EE020.pdf p.5 Figure 3 (32-pin PDIP). */
    {"sst29ee020", sst29ee020, &HOST_SST29EE020,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ), 0x40000 - 2 * 128, 2 * 128,
     "Memory_Datasheets/47/SST29EE020.pdf p.2: the SDP write command leaves SDP on",
     "Memory_Datasheets/47/SST29EE020.pdf p.6 Table 4", nullptr, 0xBF10, nullptr, nullptr},
    /* Memory_Datasheets/47/SST29EE512.pdf p. 4 Table 1: BF/5D.
     * Memory_Datasheets/47/SST29EE512.pdf p.5 Figure 3 (32-pin PDIP). */
    {"sst29ee512", sst29ee512, &HOST_SST29EE512,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ), 0x10000 - 2 * 128, 2 * 128,
     "Memory_Datasheets/47/SST29EE512.pdf p.2: the SDP write command leaves SDP on",
     "Memory_Datasheets/47/SST29EE512.pdf p.6 Table 4", nullptr, 0xBF5D, nullptr, nullptr},
    /* Memory_Datasheets/47/W29C011A.pdf p. 8: the product ID entry is
     * AA/55/80/AA/55/60 only, Pause 10 uS.
     * Memory_Datasheets/47/W29C011A.pdf p.2 Pin Configurations (32-pin DIP). */
    {"w29c011a", w29c011a, &HOST_W29C011A,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ), 0x20000 - 2 * 128, 2 * 128, nullptr, nullptr,
     nullptr, 0xDAC1, nullptr, nullptr},
    /* Memory_Datasheets/47/W29C020.pdf p. 8: Pause 10 uS after the entry.
     * Memory_Datasheets/47/W29C020.pdf p. 4 and p. 8: FF at 00002 means that
     * the lower boot block is locked. */
    {"w29c020", w29c020, &HOST_W29C020,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ, OP_LOCK_STATUS), 0x40000 - 2 * 128, 2 * 128,
     nullptr, nullptr, nullptr, 0xDA45, "Memory_Datasheets/47/W29C020.pdf p.8: FF = lockout on", nullptr},
    /* Memory_Datasheets/47/W29C022.pdf p. 8: Pause 10 mS after the entry.
     * Memory_Datasheets/47/W29C022.pdf p. 4 and p. 8: FF at 00002 means that
     * the lower boot block is locked. */
    {"w29c022", w29c022, &HOST_W29C022,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ, OP_LOCK_STATUS), 0x40000 - 2 * 128, 2 * 128,
     nullptr, nullptr, nullptr, 0xDA45, "Memory_Datasheets/47/W29C022.pdf p.8: FF = lockout on", nullptr},
    /* Memory_Datasheets/47/W29C042.pdf p. 8: Pause 10 uS after the entry.
     * Memory_Datasheets/47/W29C042.pdf p. 4 and p. 8: FF at 00002 means that
     * the lower boot block is locked. */
    {"w29c042", w29c042, &HOST_W29C042,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ, OP_LOCK_STATUS), 0x80000 - 2 * 256, 2 * 256,
     nullptr, nullptr, nullptr, 0xDA46, "Memory_Datasheets/47/W29C042.pdf p.8: FF = lockout on", nullptr},
    /* Memory_Datasheets/47/W29EE012.pdf p. 8: the product ID entry is
     * AA/55/80/AA/55/60 only, Pause 10 uS.
     * Memory_Datasheets/47/W29EE012.pdf p.2 Pin Configurations (32-pin DIP). */
    {"w29ee012", w29ee012, &HOST_W29EE012,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ), 0x20000 - 2 * 128, 2 * 128, nullptr, nullptr,
     nullptr, 0xDAC1, nullptr, nullptr},
    /* Memory_Datasheets/47/W29EE512.pdf p. 8: Pause 10 uS after the entry.
     * The sheet draws a PLCC and a TSOP only: the test wires the row bus. */
    {"w29ee512", w29ee512, &HOST_W29EE512,
     OPS(OP_WRITE, OP_CHIP_ERASE, OP_CHECK_CHIP_ID, OP_READ), 0x10000 - 2 * 128, 2 * 128, nullptr, nullptr,
     nullptr, 0xDAC8, nullptr, nullptr},
};

/* The part table gives the part the operation. */
static bool has_op(const PagePart& p, int op) {
    return op >= 0 && op < OP_COUNT && ((p.ops >> op) & 1u) != 0;
}

/* The test of one part operation. */
static void part_test(const PagePart& p, int op) {
    const PageFlashSpec& spec = p.spec();
    PageFlash chip(spec);
    const Target t = row_of(spec, *p.row);
    const Expect e;
    switch (op) {
        case OP_WRITE: {
            const uint8_t rc = base_write(chip, t, p.write_start, p.write_len, e);
            if (p.write_sdp_cite && check_data(e, rc)) {
                TEST_ASSERT_TRUE_MESSAGE(chip.sdp_enabled, p.write_sdp_cite);
            }
            break;
        }
        case OP_CHIP_ERASE: {
            const uint8_t rc = base_erase(chip, t, 0x00, Expect(e).source(p.erase_cite ? p.erase_cite : spec.cite_erase));
            if (p.erase_idle_cite && check_data(e, rc)) {
                TEST_ASSERT_TRUE_MESSAGE(chip.idle(now_us()), p.erase_idle_cite);
            }
            break;
        }
        case OP_CHECK_CHIP_ID: base_chip_id(chip, Target(t).then_read(), p.chip_id, e); break;
        case OP_READ: base_read(chip, t, read_cite(spec), e); break;
        case OP_LOCK_STATUS: {
            chip.lower_boot_block_locked = true;
            const std::vector<uint8_t> status = base_lock_status(chip, Target(t).then_read(), e);
            if (p.lock_raw_cite) {
                TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, status[0], p.lock_raw_cite);
            }
            TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, status[1], p.lock_cite);
            break;
        }
        default: break;
    }
}

static void run_part_tests(void) {
    run_part_table(kPageParts, kPageOpName, OP_COUNT, has_op, part_test, __LINE__);
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv, ds::FIRMWARE_SUITE)) return r;
    UNITY_BEGIN();
    RUN_GROUP_TEST(test_at29c010a_write_of_four_sectors, HOST_AT29C010A, "write");
    RUN_GROUP_TEST(test_at29c010a_partial_sector_write, HOST_AT29C010A, "write");
    RUN_GROUP_TEST(test_w29c020c_write_with_sdp_enabled_at_the_top_of_the_part, HOST_W29C020C, "write");
    RUN_GROUP_TEST(test_w29c020c_chip_erase_with_a_locked_boot_block_fails, HOST_W29C020C, "chip_erase");
    RUN_GROUP_TEST(test_w29c020c_write_cycle_that_never_ends_fails_the_write, HOST_W29C020C, "write");
    run_part_tests();
    report_untested_groups();
    return ds::end_tests();
}
