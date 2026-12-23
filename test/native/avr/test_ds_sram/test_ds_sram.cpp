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
 * The model is wired to the socket as the DIP pinout of its datasheet shows
 * (ds::wiring); the firmware gets the bus of the part's host row. A row that
 * puts an address line on a wrong pin gives wrong data. The pin-map tests
 * compare each row with the pinout (ds::assert_pin_map). A part with no DIP
 * pinout in its datasheet (FM16W08) is wired with its row.
 *
 * The write and read cycle times of the parts are in nanoseconds. The
 * virtual clock does not measure them. These tests check the bus cycles and
 * the data in both directions: after a write the part holds each byte that
 * the host sent, and after a read the host has each byte that the part
 * holds. No SRAM datasheet defines a RAM test, so the suite has none.
 *
 * A non-volatile part gets a write, then a read of the same data. A volatile
 * part keeps its data only while VCC is on, and a write and a read are two
 * commands. So it gets a write (the data that it held when VCC went
 * off) and a read of its own (seeded data: the datasheet gives no content
 * after power-up).
 */

#include <deque>
#include <initializer_list>
#include <string>

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/sram_parts.h"
#include "../_shared/host_pin_maps.h"

using namespace ds;

/* FM16W08.pdf p.3: the 28-pin SOIC only, so the model has the row's
 * wiring. */
static const SramSpec& FM16W08 = fm16w08();
/* HM6264A.pdf p.2 Pin Arrangement: CS2 on pin 26. */
static const SramSpec& HM6264A = hm6264a();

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

/* Attaches the part with its datasheet wiring and gives the command as the
 * host sends it for the part's row. */
static firestarter_handle_t command(Sram& chip, const SramSpec& spec, const HostRow& row, uint8_t cmd) {
    attach(&chip, ds::wiring(spec, row), row.pins);
    return make_handle(PROTO_SRAM_28PIN, cmd, row.pins, (uint32_t)chip.cells.size(), row.bus, DB_FLAGS_NONE);
}

/* FM16W08.pdf p. 4 "Memory Operation" and p. 13 Functional Truth Table: the
 * address is latched on the falling edge of CE, and each access needs its
 * own CE cycle. The data written must read back. Same pinout as the 6264. */
void test_fm16w08_write_then_read(void) {
    Sram chip(FM16W08);
    firestarter_handle_t w = command(chip, FM16W08, HOST_FM16W08, CMD_WRITE);
    uint8_t rc = write_pattern(&w, 0x1E00, 512);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    for (uint32_t i = 0; i < 512; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), chip.at(0x1E00 + i), "FM16W08.pdf p.4: the write must store the byte");
    }
    assert_reads_back(chip, HOST_FM16W08, 0x1E00, 512, "FM16W08.pdf p.4: the read must return the written byte");
    DS_ASSERT_NO_VIOLATIONS(chip);
}

/* HM6264A.pdf p.2 Pin Arrangement: the 6264 row puts A0-A12, /WE and the
 * high CS2 on the pins of the datasheet. */
void test_hm6264a_pin_map_matches_the_datasheet(void) {
    ds::assert_pin_map(HM6264A, HOST_HM6264A);
}


/* ------------------------------------------------------------------------
 * THE PARTS OF Memory_Datasheets FOLDERS 01-03 AND 38-40.
 *
 * Each part with a database row gets its operations: the firmware gets the
 * bus that the host sends for the row, and the model is wired as its DIP
 * pinout shows. The data is address_pattern(), so a wrong address line
 * gives wrong data:
 *   pin_map     the row agrees with the DIP pinout (ds::assert_pin_map); a
 *               part with no DIP pinout has no pin_map operation.
 *   write_read  (non-volatile) CMD_WRITE of the row size from 0, then
 *               CMD_READ: every byte reads back.
 *   write       (volatile) CMD_WRITE of the row size from 0: the part held
 *               every byte when VCC went off.
 *   read        (volatile) CMD_READ of the row: the host gets every byte that
 *               the part holds.
 * In each data operation, the model records no firmware violation.
 * The database rows (chip_database.json): DIP24_6116, DIP28_6264,
 * DIP28_NVRAM_8K, DIP28_28C256, DIP32_SRAM_CS2 and DIP32_SRAM, the size and
 * the protocol of each row.
 * A failing operation is an entry in kSramKnown with its issues and rule
 * keys: native skips it and runs its guard (..._breaks_only_tracked_rules).
 * ------------------------------------------------------------------------ */

/* The firmware gets the pin map that the host sends for the part's row
 * (host_pin_maps.h). The model is wired as its DIP pinout shows (ds::wiring),
 * and the bus lines of its special pins (CS2 or E2, FM1208 D/NV, M48T59
 * /IRQ/FT and /RST, M48T08 /INT) are the socket lines of their DIP pins
 * (socket_lines() in sram.h). A part with no row of its own runs on the
 * generic row that an operator selects for it. */

struct SramFwPart {
    const char* name;
    const SramSpec& (*spec)();
    const HostRow* row; /* the part's database row: its pin map and pin count */
    uint32_t size;      /* the row size */
    uint8_t proto;      /* the protocol of the (RW) row */
};

static const SramFwPart kSramParts[] = {
    /* 2K x 8, 24 pins (DIP24_6116) */
    {"ds1220ab", ds1220ab, &HOST_DS1220AB, 0x800, PROTO_SRAM_28PIN},
    {"ds1220y", ds1220y, &HOST_DS1220Y, 0x800, PROTO_SRAM_28PIN},
    {"fm1208", fm1208, &HOST_FM1208, 0x800, PROTO_SRAM_28PIN},
    {"m48t02", m48t02, &HOST_M48T02, 0x800, PROTO_SRAM_28PIN},
    {"m48t12", m48t12, &HOST_M48T12, 0x800, PROTO_SRAM_28PIN},
    /* 8K x 8, 28 pins (DIP28_NVRAM_8K, DIP28_6264) */
    {"ds1225ab", ds1225ab, &HOST_DS1225AB, 0x2000, PROTO_SRAM_28PIN},
    {"ds1225y", ds1225y, &HOST_DS1225Y, 0x2000, PROTO_SRAM_28PIN},
    {"fm1608", fm1608, &HOST_FM1608, 0x2000, PROTO_SRAM_28PIN},
    {"m48t08", m48t08, &HOST_M48T08, 0x2000, PROTO_SRAM_28PIN},
    {"m48t18", m48t18, &HOST_M48T18, 0x2000, PROTO_SRAM_28PIN},
    {"m48t59", m48t59, &HOST_M48T59, 0x2000, PROTO_SRAM_28PIN},
    {"m48t59y", m48t59y, &HOST_M48T59Y, 0x2000, PROTO_SRAM_28PIN},
    {"bq4010y", bq4010y, &HOST_BQ4010Y, 0x2000, PROTO_SRAM_28PIN},
    /* 32K x 8, 28 pins (DIP28_28C256) */
    {"ds1230ab", ds1230ab, &HOST_DS1230AB, 0x8000, PROTO_SRAM_28PIN},
    {"ds1230y", ds1230y, &HOST_DS1230Y, 0x8000, PROTO_SRAM_28PIN},
    {"fm1808", fm1808, &HOST_FM1808, 0x8000, PROTO_SRAM_28PIN},
    {"bq4011y", bq4011y, &HOST_BQ4011Y, 0x8000, PROTO_SRAM_28PIN},
    /* The volatile parts: the rows of 0x27, 0x28 and 0x29. */
    {"hm6116", hm6116, &HOST_HM6116, 0x800, PROTO_SRAM_24PIN},
    {"hm62256b", hm62256b, &HOST_HM62256B, 0x8000, PROTO_SRAM_28PIN},
    {"hm628128d", hm628128d, &HOST_HM628128D, 0x20000, PROTO_SRAM_32PIN_NVRAM},
    /* 128K to 512K x 8, 32 pins (DIP32_SRAM_CS2, DIP32_SRAM) */
    {"ds1245ab", ds1245ab, &HOST_DS1245AB, 0x20000, PROTO_SRAM_32PIN},
    {"ds1245y", ds1245y, &HOST_DS1245Y, 0x20000, PROTO_SRAM_32PIN},
    {"m48t128y", m48t128y, &HOST_M48T128Y, 0x20000, PROTO_SRAM_32PIN},
    {"bq4013y", bq4013y, &HOST_BQ4013Y, 0x20000, PROTO_SRAM_32PIN},
    {"bq4014y", bq4014y, &HOST_BQ4014Y, 0x40000, PROTO_SRAM_32PIN},
    {"m48t512y", m48t512y, &HOST_M48T512Y, 0x80000, PROTO_SRAM_32PIN},
};

/* The operations. A non-volatile part: write_read and read. A volatile part
 * keeps its data only while VCC is on, and a write and a read are two
 * commands, so it gets a write and a read. Each part with a DIP pinout also
 * gets the pin-map check. */
enum SramOp { OP_WRITE_READ, OP_WRITE, OP_READ, OP_PIN_MAP };
static const char* const kSramOpName[] = {"write_read", "write", "read", "pin_map_matches_the_datasheet"};
#define OPS(...) ops_mask({__VA_ARGS__})
static constexpr unsigned ops_mask(std::initializer_list<SramOp> ops) {
    unsigned m = 0;
    for (SramOp op : ops) m |= 1u << op;
    return m;
}
#define DATA_OPS OPS(OP_WRITE_READ, OP_WRITE, OP_READ)

struct SramKnown {
    const char* name;
    const char* issues;
    const char* keys; /* the rule keys the issues track ("": the defect is not a rule of the model) */
    const char* reason;
    unsigned shields; /* DS_REV2, DS_REV01 (0: every shield) */
    unsigned ops;     /* the operations (0: DATA_OPS) */
};

/* The issues of the known failures (henols/firestarter). */
#define I_CLOCK "#285"
#define I_FM1208 "#288"
/* Rev 2.x only: the latch switches the VCC pin of a 24-pin and a 28-pin part
 * (DATASHEET_TESTS.md "Shield revisions"). */
#define I_PWR "#303"
#define R_CLOCK "the row size includes the TIMEKEEPER registers; the pattern sets bits that must be 0"
#define R_CLOCK_READ "the row size includes the TIMEKEEPER registers; the flags register reads its flags"
#define R_FM1208 "the row is 2048 bytes; the part is 512 x 8 and A9 drives D/NV"
#define R_FM1208_PINS "the row maps A9 to D/NV (pin 22) and A10 to an NC pin (pin 19)"
#define R_TREC "Rev 2.x: VCC rises with the first address, and /CE goes low in tREC"

/* The first entry that matches the part and the shield wins.
 * So the Rev 2.x entries come first. */
static const SramKnown kSramKnown[] = {
    /* Rev 2.x only (I_PWR). */
    {"ds1220ab", I_PWR, "tREC", R_TREC, DS_REV2},
    {"ds1220y", I_PWR, "tREC", R_TREC, DS_REV2},
    {"m48t02", I_CLOCK " " I_PWR, "clock_reserved_bit tREC", R_CLOCK "; " R_TREC, DS_REV2},
    {"m48t12", I_CLOCK " " I_PWR, "clock_reserved_bit tREC", R_CLOCK "; " R_TREC, DS_REV2},
    {"ds1225ab", I_PWR, "tREC", R_TREC, DS_REV2},
    {"ds1225y", I_PWR, "tREC", R_TREC, DS_REV2},
    {"bq4010y", I_PWR, "tREC", R_TREC, DS_REV2},
    {"ds1230ab", I_PWR, "tREC", R_TREC, DS_REV2},
    {"ds1230y", I_PWR, "tREC", R_TREC, DS_REV2},
    {"bq4011y", I_PWR, "tREC", R_TREC, DS_REV2},
    {"m48t08", I_CLOCK " " I_PWR, "clock_reserved_bit tREC", R_CLOCK "; " R_TREC, DS_REV2},
    {"m48t18", I_CLOCK " " I_PWR, "clock_reserved_bit tREC", R_CLOCK "; " R_TREC, DS_REV2},
    {"m48t59", I_CLOCK " " I_PWR, "clock_reserved_bit tREC", R_CLOCK "; " R_TREC, DS_REV2},
    {"m48t59y", I_CLOCK " " I_PWR, "clock_reserved_bit tREC", R_CLOCK "; " R_TREC, DS_REV2},
    /* Every shield. */
    {"m48t02", I_CLOCK, "clock_reserved_bit", R_CLOCK, 0, OPS(OP_WRITE_READ)},
    {"m48t12", I_CLOCK, "clock_reserved_bit", R_CLOCK, 0, OPS(OP_WRITE_READ)},
    {"m48t08", I_CLOCK, "clock_reserved_bit", R_CLOCK, 0, OPS(OP_WRITE_READ)},
    {"m48t18", I_CLOCK, "clock_reserved_bit", R_CLOCK, 0, OPS(OP_WRITE_READ)},
    {"m48t128y", I_CLOCK, "clock_reserved_bit", R_CLOCK, 0, OPS(OP_WRITE_READ)},
    {"m48t512y", I_CLOCK, "clock_reserved_bit", R_CLOCK, 0, OPS(OP_WRITE_READ)},
    {"m48t59", I_CLOCK, "clock_reserved_bit", R_CLOCK, 0, OPS(OP_WRITE_READ)},
    {"m48t59", I_CLOCK, "", R_CLOCK_READ, 0, OPS(OP_READ)},
    {"m48t59y", I_CLOCK, "clock_reserved_bit", R_CLOCK, 0, OPS(OP_WRITE_READ)},
    {"m48t59y", I_CLOCK, "", R_CLOCK_READ, 0, OPS(OP_READ)},
    {"fm1208", I_FM1208, "dynamic_refresh", R_FM1208},
    {"fm1208", I_FM1208, "", R_FM1208_PINS, 0, OPS(OP_PIN_MAP)},
};

static const SramFwPart* g_part = nullptr;
static const SramKnown* g_known = nullptr;
static SramSpec g_spec;

static const SramKnown* known_failure(const char* name, SramOp op) {
    for (const SramKnown& k : kSramKnown) {
        const bool on_this_shield = k.shields == 0 || ((k.shields >> ds::kBuildShield) & 1u);
        const bool this_op = (((k.ops ? k.ops : DATA_OPS) >> op) & 1u) != 0;
        if (k.name && strcmp(k.name, name) == 0 && on_this_shield && this_op) {
            return &k;
        }
    }
    return nullptr;
}

/* The shared operation tests (_shared/ds_shared.h): the groups that
 * scripts/ds_shared_groups.py found in the trace run. */
static const std::vector<ds::SharedGroup> kShared = {
    {"write_read", "m48t02", {"m48t12"}},
    {"write_read", "ds1225ab", {"bq4010y"}},
    {"write_read", "m48t08", {"m48t18"}},
    {"write_read", "m48t59", {"m48t59y"}},
    {"write_read", "ds1230ab", {"ds1230y"}},
    {"write_read", "ds1245ab", {"ds1245y", "bq4013y"}},
    {"read", "m48t02", {"m48t12"}},
    {"read", "ds1225ab", {"bq4010y"}},
    {"read", "m48t08", {"m48t18"}},
    {"read", "m48t59", {"m48t59y"}},
    {"read", "ds1230ab", {"ds1230y"}},
    {"read", "fm1808", {"hm62256b"}},
    {"read", "ds1245ab", {"ds1245y", "m48t128y", "bq4013y"}},
};

static const SramFwPart* find_part(const char* name) {
    for (const SramFwPart& p : kSramParts) {
        if (strcmp(p.name, name) == 0) return &p;
    }
    return nullptr;
}

/* The part table gives the part the operation. A non-volatile part: write_read
 * and read. A volatile part: write and read. */
static bool has_op(const SramFwPart& p, int op) {
    if (op == OP_PIN_MAP) return p.spec().pinout.cite != nullptr;
    const bool volatile_part = p.spec().retention;
    return !((op == OP_WRITE_READ && volatile_part) || (op == OP_WRITE && !volatile_part));
}

static int op_of(const char* name) {
    for (int op = 0; op <= OP_PIN_MAP; op++) {
        if (strcmp(kSramOpName[op], name) == 0) return op;
    }
    return -1;
}

/* All that run_op() sends to the firmware or attaches for the operation, and
 * the known failure entry. */
static std::string share_key(const SramFwPart& p, SramOp op) {
    const SramKnown* k = known_failure(p.name, op);
    ds::ShareKey key;
    key.row(*p.row).add(ds::wiring(p.spec(), *p.row)).add((uint64_t)op).add((uint64_t)p.size).add((uint64_t)p.proto);
    key.add(k ? k->issues : "").add(k ? k->keys : "");
    return key.bytes();
}

/* Each part of the groups has the operation in the part table. */
static void test_shared_groups_name_part_operations(void) {
    ds::assert_groups_name_parts(kShared, [](const char* name, const char* op) {
        const SramFwPart* p = find_part(name);
        return p && op_of(op) >= 0 && has_op(*p, op_of(op));
    });
}

/* The part's spec with the socket lines of its special pins. */
static const SramSpec& spec_for(const SramFwPart& p) {
    g_spec = socket_lines(p.spec());
    return g_spec;
}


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
    attach(&chip, ds::wiring(p.spec(), *p.row), p.row->pins);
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

/* The row puts each address line, /WE and each line that it holds high on
 * the pin that the DIP pinout of the part's datasheet gives (the cite of
 * the spec's pinout). */
static void ignore_known_failure(void) {
    if (g_known && !(DS_KNOWN_FAILURES)) {
        static char msg[320];
        snprintf(msg, sizeof(msg), "known datasheet divergence (henols/firestarter %s): %s (run " DS_STRICT_RUN ")",
                 g_known->issues, g_known->reason);
        TEST_IGNORE_MESSAGE(msg);
    }
}

static void test_part_pin_map(void) {
    ignore_known_failure();
    ds::assert_pin_map(g_part->spec(), *g_part->row);
}

static void test_part_op(void) {
    ignore_known_failure();
    if (const ds::SharedGroup* g = ds::shared_lead(kShared, g_part->name, kSramOpName[g_op])) {
        ds::assert_shared(*g, [](const char* name) { return share_key(*find_part(name), g_op); });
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
    RUN_TEST(test_shared_groups_name_part_operations);
    for (const SramFwPart& p : kSramParts) {
        g_part = &p;
        if (has_op(p, OP_PIN_MAP)) {
            g_known = known_failure(p.name, OP_PIN_MAP);
            names.push_back(std::string("test_") + p.name + "_" + kSramOpName[OP_PIN_MAP]);
            ds::run_test(test_part_pin_map, names.back().c_str(), __LINE__);
        }
        for (int op = 0; op < OP_PIN_MAP; op++) {
            if (!has_op(p, op)) {
                continue;
            }
            /* A member of a shared group has no test of its own. The trace
             * run (DS_TRACE) runs every part, to find the groups. */
            if (!DS_TRACE && ds::shared_member(kShared, p.name, kSramOpName[op])) {
                continue;
            }
            g_op = (SramOp)op;
            g_known = known_failure(p.name, g_op);
            names.push_back(std::string("test_") + p.name + "_" + kSramOpName[op]);
            if (DS_TRACE) ds::trace_part_op(p.name, kSramOpName[op], share_key(p, g_op));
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
    RUN_TEST(test_hm6264a_pin_map_matches_the_datasheet);
    run_part_tests();
    return UNITY_END();
}
