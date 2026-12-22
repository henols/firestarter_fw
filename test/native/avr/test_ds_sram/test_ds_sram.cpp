/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The SRAM protocols (0x0E, 0x27, 0x28, 0x29: configure_sram and the
 * generic read and write) against models of the Hitachi HM6264A SRAM and the
 * Cypress FM16W08 F-RAM (_shared/ds_models/sram.h).
 *
 * The write and read cycle times of both parts are in nanoseconds; the
 * virtual clock does not measure them. These tests check the bus cycles (a
 * write is /WE low with /CE, a read has /WE high) and the March C- RAM test
 * (CMD_RAM_TEST) against a good part and two faulty ones. A volatile part
 * gets only the RAM test: a write and a read are two commands, and the part
 * keeps its data only while VCC is on (#304).
 */

#include <deque>
#include <string>

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/sram_parts.h"

using namespace ds;

/* DIP28_6264 as the host sends it: A0-A12 on bus lines 0-12, /WE (pin 27) on
 * line 14, line 13 held high. HM6264A.pdf p. 2: pin 26 is CS2, which must be
 * high to select the part (p. 3 Truth Table). */
static const bus_config_t BUS_6264 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, 14, 0xFF, (uint32_t)1 << 13);

/* The HM6264A spec (sram_parts.h) with CS2 (pin 26) on bus line 13 of
 * BUS_6264. */
static const SramSpec HM6264A = [] {
    SramSpec e = hm6264a();
    e.cs2_line = 13;
    return e;
}();

/* FM16W08.pdf p.3: pin 26 is NC, the other pins are the 6264 pins. */
static const SramSpec& FM16W08 = fm16w08();

/* The bytes of every MSG_DATA_CHUNK frame of a CMD_READ, in order. */
static std::vector<uint8_t> read_back() {
    std::vector<uint8_t> ids = sent_ids();
    std::vector<std::vector<uint8_t>> params;
    captured_frame_params(&params);
    std::vector<uint8_t> out;
    for (size_t i = 0; i < ids.size() && i < params.size(); i++) {
        if (ids[i] == MSG_DATA_CHUNK) {
            out.insert(out.end(), params[i].begin(), params[i].end());
        }
    }
    return out;
}

/* A CMD_READ of len bytes from start returns pattern(). */
static void assert_reads_back(Sram& chip, uint32_t start, uint32_t len, const char* message) {
    captured_frames.clear();
    firestarter_handle_t r = make_handle(PROTO_SRAM_28PIN, CMD_READ, 28, (uint32_t)chip.cells.size(), BUS_6264,
                                         DB_FLAGS_NONE);
    uint8_t rc = run(&r, start, nullptr, 0);
    DS_ASSERT_OK(rc);
    const std::vector<uint8_t> data = read_back();
    TEST_ASSERT_TRUE_MESSAGE(data.size() >= len, ids_text().c_str());
    for (uint32_t i = 0; i < len; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), data[i], message);
    }
}

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

/* Attaches the part and gives the command as the host sends it. */
static firestarter_handle_t command(Sram& chip, uint8_t cmd) {
    attach(&chip, BUS_6264, NO_VPP, 28);
    return make_handle(PROTO_SRAM_28PIN, cmd, 28, (uint32_t)chip.cells.size(), BUS_6264, DB_FLAGS_NONE);
}

/* HM6264A.pdf p. 9: a volatile part keeps its data only while VCC is on.
 * A write and a read are two commands, so the only operation on a volatile
 * SRAM is the RAM test (#304). The RAM test covers the HM6264A read and write
 * cycles (p. 3 Truth Table, p. 7-8). */

/* March C- on a good HM6264A: every element passes. */
void test_hm6264a_ram_test_passes_on_a_good_part(void) {
    Sram chip(HM6264A);
    firestarter_handle_t h = command(chip, CMD_RAM_TEST);
    uint8_t rc = run_until_done(&h);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_FALSE_MESSAGE(sent(MSG_ERR_RAM_TEST), ids_text().c_str());
}

/* A bit stuck at 0 in one byte: March C- must report that address. */
void test_hm6264a_ram_test_finds_a_stuck_bit(void) {
    Sram chip(HM6264A);
    chip.stuck_address = 0x1234;
    chip.stuck_mask = 0x08;
    chip.stuck_value = 0x00;
    firestarter_handle_t h = command(chip, CMD_RAM_TEST);
    uint8_t rc = run_until_done(&h);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "a stuck bit must fail the RAM test");
    std::vector<uint8_t> p;
    TEST_ASSERT_TRUE_MESSAGE(sent_params(MSG_ERR_RAM_TEST, &p) && p.size() >= 6, ids_text().c_str());
    uint32_t address = ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
    TEST_ASSERT_EQUAL_HEX32_MESSAGE(0x1234, address, "the failing address");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, (uint8_t)(p[5] & 0x08), "the stuck bit reads 0");
}

/* An open address line (A5 not decoded) makes two addresses one cell. March
 * C- must fail. */
void test_hm6264a_ram_test_finds_an_open_address_line(void) {
    Sram chip(HM6264A);
    chip.open_address_bit = 0x20;
    firestarter_handle_t h = command(chip, CMD_RAM_TEST);
    uint8_t rc = run_until_done(&h);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "an open address line must fail the RAM test");
    TEST_ASSERT_TRUE_MESSAGE(sent(MSG_ERR_RAM_TEST), ids_text().c_str());
}

/* FM16W08.pdf p. 4 "Memory Operation" and p. 13 Functional Truth Table: the
 * address is latched on the falling edge of CE, and each access needs its
 * own CE cycle. The data written must read back. Same pinout as the 6264. */
void test_fm16w08_write_then_read(void) {
    Sram chip(FM16W08);
    firestarter_handle_t w = command(chip, CMD_WRITE);
    uint8_t rc = write_pattern(&w, 0x1E00, 512);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    for (uint32_t i = 0; i < 512; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), chip.at(0x1E00 + i), "FM16W08.pdf p.4: the write must store the byte");
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(512, chip.writes, "FM16W08.pdf p.13: one CE cycle per write");
    assert_reads_back(chip, 0x1E00, 512, "FM16W08.pdf p.4: the read must return the written byte");
    DS_ASSERT_NO_VIOLATIONS(chip);
}


/* ------------------------------------------------------------------------
 * THE PARTS OF Memory_Datasheets FOLDERS 01-03 AND 38-40.
 *
 * Each part with a database row gets two operations on the bus that the host
 * sends for its row:
 *   write_read  CMD_WRITE of the row size from 0, then CMD_READ: every byte
 *               reads back, and the model records no firmware violation.
 *   ram_test    CMD_RAM_TEST (March C-) on a good part: it passes, and the
 *               model records no firmware violation.
 * The database rows (chip_database.json): DIP24_6116, DIP28_6264,
 * DIP28_28C256 and DIP32_SST39SF040, the size and the protocol of each row.
 * A failing operation is an entry in kSramKnown with its issues and rule
 * keys: native skips it and runs its guard (..._breaks_only_tracked_rules).
 * ------------------------------------------------------------------------ */

/* DIP24_6116: A0-A10 on bus lines 0-10, /WE (pin 21) on line 11. pinouts.json
 * has no static-high pin: socket pin 28 (VCC of a 24-pin part) comes from JP1
 * at 5 V. Line 9 is pin 22 (A9; FM1208 D/NV). */
static const bus_config_t BUS_6116 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10}, 11);
/* DIP28_28C256: A0-A14 on bus lines 0-13 and 15 (pin 1), /WE (pin 27) on
 * line 14. */
static const bus_config_t BUS_28C256 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 15}, 14);
/* DIP32_SST39SF040 cut to the address width of the row: A0-A16 on bus lines
 * 0-16, A17 (pin 30) on line 20, A18 (pin 1) on line 21, /WE (pin 31) on
 * line 22. No static-high pin. */
static const bus_config_t BUS_32_128K = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}, 22);
static const bus_config_t BUS_32_256K = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20}, 22);
static const bus_config_t BUS_32_512K =
    pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 21}, 22);

enum SramOp { OP_WRITE_READ, OP_RAM_TEST, OP_COUNT };
static const char* const kSramOpName[OP_COUNT] = {"write_read", "ram_test"};

/* The bus lines of the part's special pins on its row's pin map. */
struct SramLines {
    int cs2;  /* CS2 or E2 */
    int dnv;  /* FM1208 D/NV */
    int irq;  /* M48T59 /IRQ/FT */
    int rst;  /* M48T59 /RST */
    int intr; /* M48T08 /INT */
};
static const SramLines NO_LINES = {-1, -1, -1, -1, -1};

struct SramFwPart {
    const char* name;
    const SramSpec& (*spec)();
    const bus_config_t* bus;
    uint8_t pins;
    uint32_t size;      /* the row size */
    uint8_t proto_rw;   /* the protocol of the (RW) row */
    uint8_t proto_test; /* the protocol of the (TEST) row, or the same row */
    SramLines lines;
};

static const SramFwPart kSramParts[] = {
    /* DIP24_6116 */
    {"hm6116", hm6116, &BUS_6116, 24, 0x800, PROTO_SRAM_24PIN, PROTO_SRAM_24PIN, NO_LINES},
    {"ds1220ab", ds1220ab, &BUS_6116, 24, 0x800, PROTO_SRAM_28PIN, PROTO_SRAM_24PIN, NO_LINES},
    {"ds1220y", ds1220y, &BUS_6116, 24, 0x800, PROTO_SRAM_28PIN, PROTO_SRAM_24PIN, NO_LINES},
    {"fm1208", fm1208, &BUS_6116, 24, 0x800, PROTO_SRAM_28PIN, PROTO_SRAM_28PIN, {-1, 9, -1, -1, -1}},
    {"m48t02", m48t02, &BUS_6116, 24, 0x800, PROTO_SRAM_28PIN, PROTO_SRAM_28PIN, NO_LINES},
    {"m48t12", m48t12, &BUS_6116, 24, 0x800, PROTO_SRAM_28PIN, PROTO_SRAM_28PIN, NO_LINES},
    /* DIP28_6264 (pin 26 on line 13, held high; pin 1 on line 15) */
    {"ds1225ab", ds1225ab, &BUS_6264, 28, 0x2000, PROTO_SRAM_28PIN, PROTO_SRAM_28PIN, NO_LINES},
    {"ds1225y", ds1225y, &BUS_6264, 28, 0x2000, PROTO_SRAM_28PIN, PROTO_SRAM_28PIN, NO_LINES},
    {"fm1608", fm1608, &BUS_6264, 28, 0x2000, PROTO_SRAM_28PIN, PROTO_SRAM_28PIN, NO_LINES},
    {"m48t08", m48t08, &BUS_6264, 28, 0x2000, PROTO_SRAM_28PIN, PROTO_SRAM_28PIN, {13, -1, -1, -1, 15}},
    {"m48t18", m48t18, &BUS_6264, 28, 0x2000, PROTO_SRAM_28PIN, PROTO_SRAM_28PIN, {13, -1, -1, -1, 15}},
    {"m48t59", m48t59, &BUS_6264, 28, 0x2000, PROTO_SRAM_28PIN, PROTO_SRAM_28PIN, {-1, -1, 13, 15, -1}},
    {"m48t59y", m48t59y, &BUS_6264, 28, 0x2000, PROTO_SRAM_28PIN, PROTO_SRAM_28PIN, {-1, -1, 13, 15, -1}},
    {"bq4010y", bq4010y, &BUS_6264, 28, 0x2000, PROTO_SRAM_28PIN, PROTO_SRAM_28PIN, NO_LINES},
    /* DIP28_28C256 */
    {"hm62256b", hm62256b, &BUS_28C256, 28, 0x8000, PROTO_SRAM_28PIN, PROTO_SRAM_28PIN, NO_LINES},
    {"ds1230ab", ds1230ab, &BUS_28C256, 28, 0x8000, PROTO_SRAM_28PIN, PROTO_SRAM_28PIN, NO_LINES},
    {"ds1230y", ds1230y, &BUS_28C256, 28, 0x8000, PROTO_SRAM_28PIN, PROTO_SRAM_28PIN, NO_LINES},
    {"fm1808", fm1808, &BUS_28C256, 28, 0x8000, PROTO_SRAM_28PIN, PROTO_SRAM_28PIN, NO_LINES},
    {"bq4011y", bq4011y, &BUS_28C256, 28, 0x8000, PROTO_SRAM_28PIN, PROTO_SRAM_28PIN, NO_LINES},
    /* DIP32_SST39SF040 (pin 30 on line 20, pin 1 on line 21) */
    {"hm628128d", hm628128d, &BUS_32_128K, 32, 0x20000, PROTO_SRAM_32PIN_NVRAM, PROTO_SRAM_32PIN_NVRAM,
     {20, -1, -1, -1, -1}},
    {"ds1245ab", ds1245ab, &BUS_32_128K, 32, 0x20000, PROTO_SRAM_32PIN, PROTO_SRAM_32PIN_NVRAM, NO_LINES},
    {"ds1245y", ds1245y, &BUS_32_128K, 32, 0x20000, PROTO_SRAM_32PIN, PROTO_SRAM_32PIN_NVRAM, NO_LINES},
    {"m48t128y", m48t128y, &BUS_32_128K, 32, 0x20000, PROTO_SRAM_32PIN, PROTO_SRAM_32PIN, NO_LINES},
    {"bq4013y", bq4013y, &BUS_32_128K, 32, 0x20000, PROTO_SRAM_32PIN, PROTO_SRAM_32PIN_NVRAM, NO_LINES},
    {"bq4014y", bq4014y, &BUS_32_256K, 32, 0x40000, PROTO_SRAM_32PIN, PROTO_SRAM_32PIN_NVRAM, NO_LINES},
    {"m48t512y", m48t512y, &BUS_32_512K, 32, 0x80000, PROTO_SRAM_32PIN, PROTO_SRAM_32PIN, NO_LINES},
};

struct SramKnown {
    const char* name;
    SramOp op;
    const char* issues;
    const char* keys; /* the rule keys the issues track ("": the defect is not a rule of the model) */
    const char* reason;
    unsigned shields; /* DS_REV2, DS_REV01 (0: every shield) */
};

/* The issues of the known failures (henols/firestarter). */
#define I_CLOCK "#285"
#define I_IRQ "#286"
#define I_CS2 "#287"
#define I_FM1208 "#288"
/* Rev 2.x only: the latch switches the VCC pin of a 24-pin and a 28-pin part
 * (DATASHEET_TESTS.md "Shield revisions"). */
#define I_VCC24 "#302"
#define I_PWR "#303"
#define R_CLOCK "the row size includes the TIMEKEEPER registers; the pattern sets bits that must be 0"
#define R_IRQ "pin 26 (/IRQ/FT, open drain) is held high"
#define R_FM1208 "the row is 2048 bytes; the part is 512 x 8 and A9 drives D/NV"
#define R_VCC24 "Rev 2.x: the DIP24_6116 row has no static-high pin 24, so the part has no VCC"
#define R_TREC "Rev 2.x: VCC rises with the first address, and /CE goes low in tREC"

/* The first entry that matches the part, the operation and the shield wins.
 * So the Rev 2.x entries come first. */
static const SramKnown kSramKnown[] = {
    /* Rev 2.x only (#302, #303). */
    {"hm6116", OP_RAM_TEST, I_VCC24, "vcc_off", R_VCC24, DS_REV2},
    {"ds1220ab", OP_WRITE_READ, I_VCC24, "vcc_off", R_VCC24, DS_REV2},
    {"ds1220ab", OP_RAM_TEST, I_VCC24, "vcc_off", R_VCC24, DS_REV2},
    {"ds1220y", OP_WRITE_READ, I_VCC24, "vcc_off", R_VCC24, DS_REV2},
    {"ds1220y", OP_RAM_TEST, I_VCC24, "vcc_off", R_VCC24, DS_REV2},
    {"fm1208", OP_WRITE_READ, I_FM1208 " " I_VCC24, "dynamic_refresh vcc_off", R_FM1208 "; " R_VCC24, DS_REV2},
    {"fm1208", OP_RAM_TEST, I_FM1208 " " I_VCC24, "dynamic_refresh vcc_off", R_FM1208 "; " R_VCC24, DS_REV2},
    {"m48t02", OP_WRITE_READ, I_CLOCK " " I_VCC24, "clock_reserved_bit vcc_off", R_CLOCK "; " R_VCC24, DS_REV2},
    {"m48t02", OP_RAM_TEST, I_CLOCK " " I_VCC24, "clock_reserved_bit vcc_off", R_CLOCK "; " R_VCC24, DS_REV2},
    {"m48t12", OP_WRITE_READ, I_CLOCK " " I_VCC24, "clock_reserved_bit vcc_off", R_CLOCK "; " R_VCC24, DS_REV2},
    {"m48t12", OP_RAM_TEST, I_CLOCK " " I_VCC24, "clock_reserved_bit vcc_off", R_CLOCK "; " R_VCC24, DS_REV2},
    {"ds1225ab", OP_WRITE_READ, I_PWR, "tREC", R_TREC, DS_REV2},
    {"ds1225ab", OP_RAM_TEST, I_PWR, "tREC", R_TREC, DS_REV2},
    {"ds1225y", OP_WRITE_READ, I_PWR, "tREC", R_TREC, DS_REV2},
    {"ds1225y", OP_RAM_TEST, I_PWR, "tREC", R_TREC, DS_REV2},
    {"bq4010y", OP_WRITE_READ, I_PWR, "tREC", R_TREC, DS_REV2},
    {"bq4010y", OP_RAM_TEST, I_PWR, "tREC", R_TREC, DS_REV2},
    {"ds1230ab", OP_WRITE_READ, I_PWR, "tREC", R_TREC, DS_REV2},
    {"ds1230ab", OP_RAM_TEST, I_PWR, "tREC", R_TREC, DS_REV2},
    {"ds1230y", OP_WRITE_READ, I_PWR, "tREC", R_TREC, DS_REV2},
    {"ds1230y", OP_RAM_TEST, I_PWR, "tREC", R_TREC, DS_REV2},
    {"bq4011y", OP_WRITE_READ, I_PWR, "tREC", R_TREC, DS_REV2},
    {"bq4011y", OP_RAM_TEST, I_PWR, "tREC", R_TREC, DS_REV2},
    {"m48t08", OP_WRITE_READ, I_CLOCK " " I_PWR, "clock_reserved_bit tREC", R_CLOCK "; " R_TREC, DS_REV2},
    {"m48t08", OP_RAM_TEST, I_CLOCK " " I_PWR, "clock_reserved_bit tREC", R_CLOCK "; " R_TREC, DS_REV2},
    {"m48t18", OP_WRITE_READ, I_CLOCK " " I_PWR, "clock_reserved_bit tREC", R_CLOCK "; " R_TREC, DS_REV2},
    {"m48t18", OP_RAM_TEST, I_CLOCK " " I_PWR, "clock_reserved_bit tREC", R_CLOCK "; " R_TREC, DS_REV2},
    {"m48t59", OP_WRITE_READ, I_CLOCK " " I_IRQ " " I_PWR, "clock_reserved_bit open_drain_driven tREC", R_CLOCK "; " R_IRQ "; " R_TREC, DS_REV2},
    {"m48t59", OP_RAM_TEST, I_CLOCK " " I_IRQ " " I_PWR, "clock_reserved_bit open_drain_driven tREC", R_CLOCK "; " R_IRQ "; " R_TREC, DS_REV2},
    {"m48t59y", OP_WRITE_READ, I_CLOCK " " I_IRQ " " I_PWR, "clock_reserved_bit open_drain_driven tREC", R_CLOCK "; " R_IRQ "; " R_TREC, DS_REV2},
    {"m48t59y", OP_RAM_TEST, I_CLOCK " " I_IRQ " " I_PWR, "clock_reserved_bit open_drain_driven tREC", R_CLOCK "; " R_IRQ "; " R_TREC, DS_REV2},
    /* Every shield. */
    {"m48t02", OP_WRITE_READ, I_CLOCK, "clock_reserved_bit", R_CLOCK},
    {"m48t02", OP_RAM_TEST, I_CLOCK, "clock_reserved_bit", R_CLOCK},
    {"m48t12", OP_WRITE_READ, I_CLOCK, "clock_reserved_bit", R_CLOCK},
    {"m48t12", OP_RAM_TEST, I_CLOCK, "clock_reserved_bit", R_CLOCK},
    {"m48t08", OP_WRITE_READ, I_CLOCK, "clock_reserved_bit", R_CLOCK},
    {"m48t08", OP_RAM_TEST, I_CLOCK, "clock_reserved_bit", R_CLOCK},
    {"m48t18", OP_WRITE_READ, I_CLOCK, "clock_reserved_bit", R_CLOCK},
    {"m48t18", OP_RAM_TEST, I_CLOCK, "clock_reserved_bit", R_CLOCK},
    {"m48t128y", OP_WRITE_READ, I_CLOCK, "clock_reserved_bit", R_CLOCK},
    {"m48t128y", OP_RAM_TEST, I_CLOCK, "clock_reserved_bit", R_CLOCK},
    {"m48t512y", OP_WRITE_READ, I_CLOCK, "clock_reserved_bit", R_CLOCK},
    {"m48t512y", OP_RAM_TEST, I_CLOCK, "clock_reserved_bit", R_CLOCK},
    {"m48t59", OP_WRITE_READ, I_CLOCK " " I_IRQ, "clock_reserved_bit open_drain_driven", R_CLOCK "; " R_IRQ},
    {"m48t59", OP_RAM_TEST, I_CLOCK " " I_IRQ, "clock_reserved_bit open_drain_driven", R_CLOCK "; " R_IRQ},
    {"m48t59y", OP_WRITE_READ, I_CLOCK " " I_IRQ, "clock_reserved_bit open_drain_driven", R_CLOCK "; " R_IRQ},
    {"m48t59y", OP_RAM_TEST, I_CLOCK " " I_IRQ, "clock_reserved_bit open_drain_driven", R_CLOCK "; " R_IRQ},
    {"hm628128d", OP_RAM_TEST, I_CS2, "", "CS2 (pin 30) stays low: the part is never selected"},
    {"fm1208", OP_WRITE_READ, I_FM1208, "dynamic_refresh", R_FM1208},
    {"fm1208", OP_RAM_TEST, I_FM1208, "dynamic_refresh", R_FM1208},
};

static const SramFwPart* g_part = nullptr;
static SramOp g_op = OP_WRITE_READ;
static const SramKnown* g_known = nullptr;
static SramSpec g_spec;

static const SramKnown* known_failure(const char* name, SramOp op) {
    for (const SramKnown& k : kSramKnown) {
        const bool on_this_shield = k.shields == 0 || ((k.shields >> ds::kBuildShield) & 1u);
        if (k.name && strcmp(k.name, name) == 0 && k.op == op && on_this_shield) {
            return &k;
        }
    }
    return nullptr;
}

/* The part's spec with the bus lines of its special pins. */
static const SramSpec& spec_for(const SramFwPart& p) {
    g_spec = p.spec();
    g_spec.cs2_line = p.lines.cs2;
    g_spec.dnv_line = p.lines.dnv;
    g_spec.irq_line = p.lines.irq;
    g_spec.rst_line = p.lines.rst;
    g_spec.int_line = p.lines.intr;
    return g_spec;
}

struct SramRun {
    uint8_t rc;
    std::vector<uint8_t> data; /* write_read: the bytes of the CMD_READ */
};

static SramRun run_op(Sram& chip, const SramFwPart& p, SramOp op) {
    SramRun r{};
    attach(&chip, *p.bus, NO_VPP, p.pins);
    if (op == OP_WRITE_READ) {
        firestarter_handle_t w = make_handle(p.proto_rw, CMD_WRITE, p.pins, p.size, *p.bus, DB_FLAGS_NONE);
        r.rc = write_pattern(&w, 0, p.size);
        if (r.rc == RESPONSE_CODE_ERROR) {
            return r;
        }
        captured_frames.clear();
        firestarter_handle_t rd = make_handle(p.proto_rw, CMD_READ, p.pins, p.size, *p.bus, DB_FLAGS_NONE);
        r.rc = run(&rd, 0, nullptr, 0);
        r.data = read_back();
    } else {
        firestarter_handle_t h = make_handle(p.proto_test, CMD_RAM_TEST, p.pins, p.size, *p.bus, DB_FLAGS_NONE);
        r.rc = run_until_done(&h);
    }
    return r;
}

/* The datasheet result: no error, no firmware violation, and the data. */
static void assert_datasheet_result(const Sram& chip, const SramFwPart& p, SramOp op, const SramRun& r) {
    DS_ASSERT_OK(r.rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    if (op == OP_WRITE_READ) {
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(p.size, (uint32_t)r.data.size(), ids_text().c_str());
        for (uint32_t i = 0; i < p.size; i++) {
            if (r.data[i] != pattern(i)) {
                static char msg[160];
                snprintf(msg, sizeof(msg), "%s: byte 0x%05X reads 0x%02X, written 0x%02X [%s]", p.name, (unsigned)i,
                         r.data[i], pattern(i), p.spec().cite_write);
                TEST_FAIL_MESSAGE(msg);
            }
        }
    } else {
        TEST_ASSERT_FALSE_MESSAGE(sent(MSG_ERR_RAM_TEST), ids_text().c_str());
    }
}

static void test_part_op(void) {
    if (g_known && !(DS_KNOWN_FAILURES)) {
        static char msg[320];
        snprintf(msg, sizeof(msg), "known datasheet divergence (henols/firestarter %s): %s (run " DS_STRICT_RUN ")",
                 g_known->issues, g_known->reason);
        TEST_IGNORE_MESSAGE(msg);
    }
    Sram chip(spec_for(*g_part));
    const SramRun r = run_op(chip, *g_part, g_op);
    assert_datasheet_result(chip, *g_part, g_op, r);
}

/* The guard of a known failure: every firmware violation is one that the
 * issues track. */
static void test_part_op_guard(void) {
    Sram chip(spec_for(*g_part));
    run_op(chip, *g_part, g_op);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, g_known->issues, g_known->keys);
}

static void run_part_tests(void) {
    static std::deque<std::string> names; /* Unity keeps the name pointers: a deque does not move them */
    for (const SramFwPart& p : kSramParts) {
        for (int op = 0; op < OP_COUNT; op++) {
            /* A volatile part (it has a VDR) keeps its data only while VCC
             * is on. A write and a read are two commands, so its only
             * operation is the RAM test (#304). */
            if (op == OP_WRITE_READ && p.spec().vdr_mv != 0) {
                continue;
            }
            g_part = &p;
            g_op = (SramOp)op;
            g_known = known_failure(p.name, g_op);
            names.push_back(std::string("test_") + p.name + "_" + kSramOpName[op]);
            UnityDefaultTestRun(test_part_op, names.back().c_str(), __LINE__);
            if (g_known) {
                names.push_back(std::string("test_") + p.name + "_" + kSramOpName[op] + "_breaks_only_tracked_rules");
                UnityDefaultTestRun(test_part_op_guard, names.back().c_str(), __LINE__);
            }
        }
    }
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_hm6264a_ram_test_passes_on_a_good_part);
    RUN_TEST(test_hm6264a_ram_test_finds_a_stuck_bit);
    RUN_TEST(test_hm6264a_ram_test_finds_an_open_address_line);
    RUN_TEST(test_fm16w08_write_then_read);
    run_part_tests();
    return UNITY_END();
}
