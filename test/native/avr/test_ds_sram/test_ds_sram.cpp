/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The SRAM protocols (configure_sram and the generic read and write)
 * against models of the Cypress FM16W08 F-RAM and the parts of the part
 * table (_shared/ds_models/sram.h).
 *
 * The write and read cycle times of the parts are in nanoseconds; the
 * virtual clock does not measure them. These tests check the bus cycles and
 * the data in both directions: after a write the part holds each byte that
 * the host sent, and after a read the host has each byte that the part
 * holds. No SRAM datasheet defines a RAM test, so the suite has none.
 *
 * A non-volatile part gets a write, then a read of the same data. A volatile
 * part keeps its data only while VCC is on, and a write and a read are two
 * commands (#304). So it gets a write (the data that it held when VCC went
 * off) and a read of its own (seeded data: the datasheet gives no content
 * after power-up).
 */

#include <deque>
#include <string>

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/sram_parts.h"
#include "../_shared/host_pin_maps.h"

using namespace ds;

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
static void assert_reads_back(Sram& chip, const HostRow& row, uint32_t start, uint32_t len, const char* message) {
    captured_frames.clear();
    firestarter_handle_t r = make_handle(PROTO_SRAM_28PIN, CMD_READ, row.pins, (uint32_t)chip.cells.size(), row.bus,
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

/* Attaches the part and gives the command as the host sends it for the
 * part's row. */
static firestarter_handle_t command(Sram& chip, const HostRow& row, uint8_t cmd) {
    attach(&chip, row.bus, row.pins);
    return make_handle(PROTO_SRAM_28PIN, cmd, row.pins, (uint32_t)chip.cells.size(), row.bus, DB_FLAGS_NONE);
}

/* FM16W08.pdf p. 4 "Memory Operation" and p. 13 Functional Truth Table: the
 * address is latched on the falling edge of CE, and each access needs its
 * own CE cycle. The data written must read back. Same pinout as the 6264. */
void test_fm16w08_write_then_read(void) {
    Sram chip(FM16W08);
    firestarter_handle_t w = command(chip, HOST_FM16W08, CMD_WRITE);
    uint8_t rc = write_pattern(&w, 0x1E00, 512);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    for (uint32_t i = 0; i < 512; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), chip.at(0x1E00 + i), "FM16W08.pdf p.4: the write must store the byte");
    }
    assert_reads_back(chip, HOST_FM16W08, 0x1E00, 512, "FM16W08.pdf p.4: the read must return the written byte");
    DS_ASSERT_NO_VIOLATIONS(chip);
}


/* ------------------------------------------------------------------------
 * THE PARTS OF Memory_Datasheets FOLDERS 01-03 AND 38-40.
 *
 * Each part with a database row gets its operations on the bus that the host
 * sends for its row. The data is address_pattern(), so a wrong address line
 * gives wrong data:
 *   write_read  (non-volatile) CMD_WRITE of the row size from 0, then
 *               CMD_READ: every byte reads back.
 *   write       (volatile) CMD_WRITE of the row size from 0: the part held
 *               every byte when VCC went off.
 *   read        (volatile) CMD_READ of the row: the host gets every byte that
 *               the part holds.
 * In each, the model records no firmware violation.
 * The database rows (chip_database.json): DIP24_6116, DIP28_6264,
 * DIP28_28C256 and DIP32_SST39SF040, the size and the protocol of each row.
 * A failing operation is an entry in kSramKnown with its issues and rule
 * keys: native skips it and runs its guard (..._breaks_only_tracked_rules).
 * ------------------------------------------------------------------------ */

/* Each part runs on the pin map that the host sends for its row
 * (host_pin_maps.h). On DIP24_6116 socket pin 28 (VCC of a 24-pin part) comes
 * from JP1 at 5 V, and line 9 is pin 22 (A9; FM1208 D/NV). On
 * DIP32_SST39SF040, A17 (pin 30) is line 20 and A18 (pin 1) line 21. A part
 * with no row of its own runs on the generic row that an operator selects
 * for it. */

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
    const HostRow* row; /* the part's database row: its pin map and pin count */
    uint32_t size;      /* the row size */
    uint8_t proto;      /* the protocol of the (RW) row */
    SramLines lines;
};

static const SramFwPart kSramParts[] = {
    /* DIP24_6116 */
    {"ds1220ab", ds1220ab, &HOST_DS1220AB, 0x800, PROTO_SRAM_28PIN, NO_LINES},
    {"ds1220y", ds1220y, &HOST_DS1220Y, 0x800, PROTO_SRAM_28PIN, NO_LINES},
    {"fm1208", fm1208, &HOST_FM1208, 0x800, PROTO_SRAM_28PIN, {-1, 9, -1, -1, -1}},
    {"m48t02", m48t02, &HOST_M48T02, 0x800, PROTO_SRAM_28PIN, NO_LINES},
    {"m48t12", m48t12, &HOST_M48T12, 0x800, PROTO_SRAM_28PIN, NO_LINES},
    /* DIP28_6264 (pin 26 on line 13, held high; pin 1 on line 15) */
    {"ds1225ab", ds1225ab, &HOST_DS1225AB, 0x2000, PROTO_SRAM_28PIN, NO_LINES},
    {"ds1225y", ds1225y, &HOST_DS1225Y, 0x2000, PROTO_SRAM_28PIN, NO_LINES},
    {"fm1608", fm1608, &HOST_FM1608, 0x2000, PROTO_SRAM_28PIN, NO_LINES},
    {"m48t08", m48t08, &HOST_M48T08, 0x2000, PROTO_SRAM_28PIN, {13, -1, -1, -1, 15}},
    {"m48t18", m48t18, &HOST_M48T18, 0x2000, PROTO_SRAM_28PIN, {13, -1, -1, -1, 15}},
    {"m48t59", m48t59, &HOST_M48T59, 0x2000, PROTO_SRAM_28PIN, {-1, -1, 13, 15, -1}},
    {"m48t59y", m48t59y, &HOST_M48T59Y, 0x2000, PROTO_SRAM_28PIN, {-1, -1, 13, 15, -1}},
    {"bq4010y", bq4010y, &HOST_BQ4010Y, 0x2000, PROTO_SRAM_28PIN, NO_LINES},
    /* DIP28_28C256 */
    {"ds1230ab", ds1230ab, &HOST_DS1230AB, 0x8000, PROTO_SRAM_28PIN, NO_LINES},
    {"ds1230y", ds1230y, &HOST_DS1230Y, 0x8000, PROTO_SRAM_28PIN, NO_LINES},
    {"fm1808", fm1808, &HOST_FM1808, 0x8000, PROTO_SRAM_28PIN, NO_LINES},
    {"bq4011y", bq4011y, &HOST_BQ4011Y, 0x8000, PROTO_SRAM_28PIN, NO_LINES},
    /* The volatile parts: the rows of 0x27, 0x28 and 0x29. */
    {"hm6116", hm6116, &HOST_HM6116, 0x800, PROTO_SRAM_24PIN, NO_LINES},
    {"hm62256b", hm62256b, &HOST_HM62256B, 0x8000, PROTO_SRAM_28PIN, NO_LINES},
    {"hm628128d", hm628128d, &HOST_HM628128D, 0x20000, PROTO_SRAM_32PIN_NVRAM, {20, -1, -1, -1, -1}},
    /* DIP32_SST39SF040 (pin 30 on line 20, pin 1 on line 21) */
    {"ds1245ab", ds1245ab, &HOST_DS1245AB, 0x20000, PROTO_SRAM_32PIN, NO_LINES},
    {"ds1245y", ds1245y, &HOST_DS1245Y, 0x20000, PROTO_SRAM_32PIN, NO_LINES},
    {"m48t128y", m48t128y, &HOST_M48T128Y, 0x20000, PROTO_SRAM_32PIN, NO_LINES},
    {"bq4013y", bq4013y, &HOST_BQ4013Y, 0x20000, PROTO_SRAM_32PIN, NO_LINES},
    {"bq4014y", bq4014y, &HOST_BQ4014Y, 0x40000, PROTO_SRAM_32PIN, NO_LINES},
    {"m48t512y", m48t512y, &HOST_M48T512Y, 0x80000, PROTO_SRAM_32PIN, NO_LINES},
};

struct SramKnown {
    const char* name;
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

/* The first entry that matches the part and the shield wins.
 * So the Rev 2.x entries come first. */
static const SramKnown kSramKnown[] = {
    /* Rev 2.x only (#302, #303). */
    {"hm6116", I_VCC24, "vcc_off", R_VCC24, DS_REV2},
    {"ds1220ab", I_VCC24, "vcc_off", R_VCC24, DS_REV2},
    {"ds1220y", I_VCC24, "vcc_off", R_VCC24, DS_REV2},
    {"fm1208", I_FM1208 " " I_VCC24, "dynamic_refresh vcc_off", R_FM1208 "; " R_VCC24, DS_REV2},
    {"m48t02", I_CLOCK " " I_VCC24, "clock_reserved_bit vcc_off", R_CLOCK "; " R_VCC24, DS_REV2},
    {"m48t12", I_CLOCK " " I_VCC24, "clock_reserved_bit vcc_off", R_CLOCK "; " R_VCC24, DS_REV2},
    {"ds1225ab", I_PWR, "tREC", R_TREC, DS_REV2},
    {"ds1225y", I_PWR, "tREC", R_TREC, DS_REV2},
    {"bq4010y", I_PWR, "tREC", R_TREC, DS_REV2},
    {"ds1230ab", I_PWR, "tREC", R_TREC, DS_REV2},
    {"ds1230y", I_PWR, "tREC", R_TREC, DS_REV2},
    {"bq4011y", I_PWR, "tREC", R_TREC, DS_REV2},
    {"m48t08", I_CLOCK " " I_PWR, "clock_reserved_bit tREC", R_CLOCK "; " R_TREC, DS_REV2},
    {"m48t18", I_CLOCK " " I_PWR, "clock_reserved_bit tREC", R_CLOCK "; " R_TREC, DS_REV2},
    {"m48t59", I_CLOCK " " I_IRQ " " I_PWR, "clock_reserved_bit open_drain_driven tREC", R_CLOCK "; " R_IRQ "; " R_TREC, DS_REV2},
    {"m48t59y", I_CLOCK " " I_IRQ " " I_PWR, "clock_reserved_bit open_drain_driven tREC", R_CLOCK "; " R_IRQ "; " R_TREC, DS_REV2},
    /* Every shield. */
    {"hm628128d", I_CS2, "", "CS2 (pin 30) stays low: the part is never selected"},
    {"m48t02", I_CLOCK, "clock_reserved_bit", R_CLOCK},
    {"m48t12", I_CLOCK, "clock_reserved_bit", R_CLOCK},
    {"m48t08", I_CLOCK, "clock_reserved_bit", R_CLOCK},
    {"m48t18", I_CLOCK, "clock_reserved_bit", R_CLOCK},
    {"m48t128y", I_CLOCK, "clock_reserved_bit", R_CLOCK},
    {"m48t512y", I_CLOCK, "clock_reserved_bit", R_CLOCK},
    {"m48t59", I_CLOCK " " I_IRQ, "clock_reserved_bit open_drain_driven", R_CLOCK "; " R_IRQ},
    {"m48t59y", I_CLOCK " " I_IRQ, "clock_reserved_bit open_drain_driven", R_CLOCK "; " R_IRQ},
    {"fm1208", I_FM1208, "dynamic_refresh", R_FM1208},
};

static const SramFwPart* g_part = nullptr;
static const SramKnown* g_known = nullptr;
static SramSpec g_spec;

static const SramKnown* known_failure(const char* name) {
    for (const SramKnown& k : kSramKnown) {
        const bool on_this_shield = k.shields == 0 || ((k.shields >> ds::kBuildShield) & 1u);
        if (k.name && strcmp(k.name, name) == 0 && on_this_shield) {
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

/* The operations. A non-volatile part: write_read. A volatile part keeps
 * its data only while VCC is on, and a write and a read are two commands
 * (#304), so it gets a write and a read of its own. */
enum SramOp { OP_WRITE_READ, OP_WRITE, OP_READ };
static const char* const kSramOpName[] = {"write_read", "write", "read"};

struct SramRun {
    uint8_t rc;
    std::vector<uint8_t> sent; /* the bytes that the host wrote */
    ReadResult read;           /* the CMD_READ */
};

static uint8_t write_row(const SramFwPart& p, SramRun* r) {
    r->sent.resize(p.size);
    for (uint32_t i = 0; i < p.size; i++) {
        r->sent[i] = address_pattern(i);
    }
    firestarter_handle_t w = make_handle(p.proto, CMD_WRITE, p.row->pins, p.size, p.row->bus, DB_FLAGS_NONE);
    return run(&w, 0, r->sent.data(), p.size);
}

static SramRun run_op(Sram& chip, const SramFwPart& p, SramOp op) {
    SramRun r{};
    attach(&chip, p.row->bus, p.row->pins);
    if (op != OP_READ) {
        r.rc = write_row(p, &r);
        if (op == OP_WRITE || r.rc == RESPONSE_CODE_ERROR) {
            return r;
        }
    }
    firestarter_handle_t rd = make_handle(p.proto, CMD_READ, p.row->pins, p.size, p.row->bus, DB_FLAGS_NONE);
    if (op == OP_READ) {
        /* The datasheet gives no data after power-up: any content is valid. */
        r.read = read_seeded(chip.cells, &rd);
    } else {
        captured_frames.clear();
        r.read.rc = run(&rd, 0, nullptr, 0);
        r.read.held = r.sent;
        r.read.got = read_back();
    }
    r.rc = r.read.rc;
    return r;
}

/* The datasheet result: no error, no firmware violation, and the data. A
 * write: the part held each byte that the host sent, at its address, while
 * VCC was on. A read: the host got each byte that the part holds. */
static void assert_datasheet_result(const Sram& chip, const SramFwPart& p, SramOp op, const SramRun& r) {
    DS_ASSERT_OK(r.rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    const char* cite = p.spec().truth.cite ? p.spec().truth.cite : p.spec().cite_write;
    if (op == OP_WRITE) {
        const std::vector<uint8_t>& held = chip.held();
        for (uint32_t i = 0; i < p.size; i++) {
            const uint8_t got = held[i % held.size()];
            if (got != r.sent[i]) {
                static char msg[200];
                snprintf(msg, sizeof(msg), "%s: the part holds %02Xh at %05Xh, the host wrote %02Xh [%s]", p.name, got,
                         (unsigned)i, r.sent[i], cite);
                TEST_FAIL_MESSAGE(msg);
            }
        }
        return;
    }
    assert_read_matches(r.read, p.size, cite);
}

static SramOp g_op = OP_WRITE_READ;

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
        g_part = &p;
        g_known = known_failure(p.name);
        const bool volatile_part = p.spec().retention;
        for (int op = 0; op < 3; op++) {
            if ((op == OP_WRITE_READ) == volatile_part) {
                continue;
            }
            g_op = (SramOp)op;
            names.push_back(std::string("test_") + p.name + "_" + kSramOpName[op]);
            ds::run_test(test_part_op, names.back().c_str(), __LINE__);
            if (g_known) {
                names.push_back(std::string("test_") + p.name + "_" + kSramOpName[op] + "_breaks_only_tracked_rules");
                ds::run_test(test_part_op_guard, names.back().c_str(), __LINE__);
            }
        }
    }
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv)) return r;
    UNITY_BEGIN();
    RUN_TEST(test_fm16w08_write_then_read);
    run_part_tests();
    return UNITY_END();
}
