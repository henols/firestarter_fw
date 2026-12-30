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
 * puts an address line on a wrong pin gives wrong data. A part with no DIP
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

#include <string>

#include "../_shared/ds_part_table.h"
#include "../_shared/ds_models/sram_parts.h"
#include "../_shared/host_pin_maps.h"

using namespace ds;

/* FM16W08.pdf p.3: the 28-pin SOIC only, so the model has the row's
 * wiring. */
static const SramSpec& FM16W08 = fm16w08();

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

/* FM16W08.pdf p. 4 "Memory Operation" and p. 13 Functional Truth Table: the
 * address is latched on the falling edge of CE, and each access needs its
 * own CE cycle. The data written must read back: a CMD_READ of the written
 * bytes returns pattern(). Same pinout as the 6264. */
void test_fm16w08_write_then_read(void) {
    Sram chip(FM16W08);
    const Target t = row_target(PROTO_SRAM_28PIN, HOST_FM16W08, DB_FLAGS_NONE).wired(wiring(FM16W08, HOST_FM16W08));
    base_write(chip, t, 0x1E00, 512, Expect().source("FM16W08.pdf p.4: the write must store the byte"));
    captured_frames.clear();
    firestarter_handle_t r = next_command(chip, t, CMD_READ);
    r.mem_size = (uint32_t)chip.cells.size();
    check(chip, run(&r, 0x1E00, nullptr, 0), Expect());
    const std::vector<uint8_t> data = read_back();
    TEST_ASSERT_TRUE_MESSAGE(data.size() >= 512, ids_text().c_str());
    for (uint32_t i = 0; i < 512; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), data[i], "FM16W08.pdf p.4: the read must return the written byte");
    }
}

/* ------------------------------------------------------------------------
 * THE PARTS OF Memory_Datasheets FOLDERS 01-03 AND 38-40.
 *
 * Each part with a database row gets its operations: the firmware gets the
 * bus that the host sends for the row, and the model is wired as its DIP
 * pinout shows. The data is address_pattern(), so a wrong address line
 * gives wrong data:
 *   write_read  (non-volatile) CMD_WRITE of the row size from 0, then
 *               CMD_READ: every byte reads back.
 *   write       (volatile) CMD_WRITE of the row size from 0: the part held
 *               every byte when VCC went off.
 *   read        (volatile) CMD_READ of the row (base_read): the host gets
 *               every byte that the part holds.
 * In each data operation, the model records no firmware violation.
 * The database rows (chip_database.json): DIP24_6116, DIP28_6264,
 * DIP28_NVRAM_8K, DIP28_28C256, DIP32_SRAM_CS2, DIP32_NVRAM_128K and
 * DIP32_SRAM, the size and
 * the protocol of each row.
 * Each data operation runs once for each chip group (_shared/ds_groups.json).
 * ------------------------------------------------------------------------ */

/* The firmware gets the pin map that the host sends for the part's row
 * (host_pin_maps.h). The model is wired as its DIP pinout shows (ds::wiring),
 * and the bus lines of its special pins (CS2 or E2, FM1208 D/NV, M48T59 and
 * M48T129Y /IRQ/FT and /RST, M48Z129Y and M48Z59 /RST, M48Z129Y BL, M48T08 /INT) are the socket lines of their DIP pins
 * (socket_lines() in sram.h). A part with no row of its own runs on the
 * generic row that an operator selects for it. */

struct SramFwPart {
    const char* name;
    const SramSpec& (*spec)();
    const HostRow* row; /* the part's database row: its pin map and pin count */
    uint32_t size;      /* the row size */
    uint8_t proto;      /* the protocol of the row */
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
    {"m48z08y", m48z08y, &HOST_M48Z08Y, 0x2000, PROTO_SRAM_28PIN},
    {"m48z59", m48z59, &HOST_M48Z59, 0x2000, PROTO_SRAM_28PIN},
    {"m48z59y", m48z59y, &HOST_M48Z59Y, 0x2000, PROTO_SRAM_28PIN},
    /* 32K x 8, 28 pins (DIP28_28C256) */
    {"ds1230ab", ds1230ab, &HOST_DS1230AB, 0x8000, PROTO_SRAM_28PIN},
    {"ds1230y", ds1230y, &HOST_DS1230Y, 0x8000, PROTO_SRAM_28PIN},
    {"fm1808", fm1808, &HOST_FM1808, 0x8000, PROTO_SRAM_28PIN},
    {"bq4011y", bq4011y, &HOST_BQ4011Y, 0x8000, PROTO_SRAM_28PIN},
    {"m48t35ay", m48t35ay, &HOST_M48T35AY, 0x8000, PROTO_SRAM_28PIN},
    {"m48z35ay", m48z35ay, &HOST_M48Z35AY, 0x8000, PROTO_SRAM_28PIN},
    {"m48z35v", m48z35v, &HOST_M48Z35V, 0x8000, PROTO_SRAM_28PIN},
    {"ds1230w", ds1230w, &HOST_DS1230W, 0x8000, PROTO_SRAM_28PIN},
    /* The volatile parts: the rows of 0x27, 0x28 and 0x29. */
    {"hm6116", hm6116, &HOST_HM6116, 0x800, PROTO_SRAM_24PIN},
    {"hm62256b", hm62256b, &HOST_HM62256B, 0x8000, PROTO_SRAM_28PIN},
    {"w24256", w24256, &HOST_W24256, 0x8000, PROTO_SRAM_28PIN},
    {"w2464", w2464, &HOST_W2464, 0x2000, PROTO_SRAM_28PIN},
    {"hm628128d", hm628128d, &HOST_HM628128D, 0x20000, PROTO_SRAM_32PIN_NVRAM},
    {"w24010", w24010, &HOST_W24010, 0x20000, PROTO_SRAM_32PIN_NVRAM},
    /* The (TEST) rows of 0x29: the datasheets of the (RW) rows. */
    {"bq4013y_test", bq4013y, &HOST_BQ4013Y_TEST, 0x20000, PROTO_SRAM_32PIN_NVRAM},
    {"bq4014y_test", bq4014y, &HOST_BQ4014Y_TEST, 0x40000, PROTO_SRAM_32PIN_NVRAM},
    {"ds1245ab_test", ds1245ab, &HOST_DS1245AB_TEST, 0x20000, PROTO_SRAM_32PIN_NVRAM},
    /* 128K to 512K x 8, 32 pins (DIP32_SRAM_CS2, DIP32_NVRAM_128K, DIP32_SRAM) */
    {"ds1245ab", ds1245ab, &HOST_DS1245AB, 0x20000, PROTO_SRAM_32PIN},
    {"ds1245y", ds1245y, &HOST_DS1245Y, 0x20000, PROTO_SRAM_32PIN},
    {"m48t128y", m48t128y, &HOST_M48T128Y, 0x20000, PROTO_SRAM_32PIN},
    {"m48t128v", m48t128v, &HOST_M48T128V, 0x20000, PROTO_SRAM_32PIN},
    {"bq4013y", bq4013y, &HOST_BQ4013Y, 0x20000, PROTO_SRAM_32PIN},
    {"bq4014y", bq4014y, &HOST_BQ4014Y, 0x40000, PROTO_SRAM_32PIN},
    {"m48t512y", m48t512y, &HOST_M48T512Y, 0x80000, PROTO_SRAM_32PIN},
    {"m48t512v", m48t512v, &HOST_M48T512V, 0x80000, PROTO_SRAM_32PIN},
    {"m48t129y", m48t129y, &HOST_M48T129Y, 0x20000, PROTO_SRAM_32PIN},
    {"m48z128y", m48z128y, &HOST_M48Z128Y, 0x20000, PROTO_SRAM_32PIN},
    {"m48z129y", m48z129y, &HOST_M48Z129Y, 0x20000, PROTO_SRAM_32PIN},
    {"ds1249ab", ds1249ab, &HOST_DS1249AB, 0x40000, PROTO_SRAM_32PIN},
    {"ds1249y", ds1249y, &HOST_DS1249Y, 0x40000, PROTO_SRAM_32PIN},
    {"ds1250ab", ds1250ab, &HOST_DS1250AB, 0x80000, PROTO_SRAM_32PIN},
    {"ds1250y", ds1250y, &HOST_DS1250Y, 0x80000, PROTO_SRAM_32PIN},
    {"bq4015y", bq4015y, &HOST_BQ4015Y, 0x80000, PROTO_SRAM_32PIN},
    {"m48z512y", m48z512y, &HOST_M48Z512Y, 0x80000, PROTO_SRAM_32PIN},
};

/* The operations. A non-volatile part: write_read and read. A volatile part
 * keeps its data only while VCC is on, and a write and a read are two
 * commands, so it gets a write and a read. */
enum SramOp { OP_WRITE_READ, OP_WRITE, OP_READ, OP_COUNT };
static const char* const kSramOpName[] = {"write_read", "write", "read"};

/* The part table gives the part the operation. A non-volatile part: write_read
 * and read. A volatile part: write and read. */
static bool has_op(const SramFwPart& p, int op) {
    const bool volatile_part = p.spec().retention;
    return !((op == OP_WRITE_READ && volatile_part) || (op == OP_WRITE && !volatile_part));
}

/* The command of the part's row, with the model wired as its DIP pinout
 * shows. */
static Target row_of(const SramFwPart& p) {
    return row_target(p.proto, *p.row, DB_FLAGS_NONE).size(p.size).wired(wiring(p.spec(), *p.row));
}

/* The CMD_WRITE of the row from 0, with address_pattern(): the bytes that the
 * host sent. */
static uint8_t write_row(Sram& chip, const Target& t, uint32_t size, std::vector<uint8_t>* sent) {
    sent->resize(size);
    for (uint32_t i = 0; i < size; i++) {
        (*sent)[i] = address_pattern(i);
    }
    firestarter_handle_t w = command(chip, t, CMD_WRITE);
    return run(&w, 0, sent->data(), size);
}

/* The datasheet result: no error, no firmware violation, and the data. A
 * write: the part held each byte that the host sent, at its address, while
 * VCC was on. A read: the host got each byte that the part holds. */
static void part_test(const SramFwPart& p, int op) {
    const SramSpec spec = socket_lines(p.spec());
    Sram chip(spec);
    const Target t = row_of(p);
    const Expect e;
    const char* cite = spec.truth.cite ? spec.truth.cite : spec.cite_write;
    if (op == OP_READ) {
        /* The datasheet gives no data after power-up: any content is valid. */
        base_read(chip, t, cite, e);
        return;
    }
    std::vector<uint8_t> sent;
    const uint8_t rc = write_row(chip, t, p.size, &sent);
    if (op == OP_WRITE) {
        check(chip, rc, e);
        if (check_data(e, rc)) {
            const std::vector<uint8_t>& held = chip.held();
            for (uint32_t i = 0; i < p.size; i++) {
                const uint8_t got = held[i % held.size()];
                if (got != sent[i]) {
                    static char msg[200];
                    snprintf(msg, sizeof(msg), "%s: the part holds %02Xh at %05Xh, the host wrote %02Xh [%s]", p.name,
                             got, (unsigned)i, sent[i], cite);
                    TEST_FAIL_MESSAGE(msg);
                }
            }
        }
        return;
    }
    ReadResult r;
    r.rc = rc;
    if (rc != RESPONSE_CODE_ERROR) {
        firestarter_handle_t rd = next_command(chip, t, CMD_READ);
        captured_frames.clear();
        r.rc = run(&rd, 0, nullptr, 0);
        r.held = sent;
        r.got = read_back();
    }
    check(chip, r.rc, e);
    if (check_data(e, r.rc)) {
        assert_read_matches(r, p.size, cite);
    }
}

/* M48Z129Y.pdf p.1, p.4 Table 1: BL is an open-drain output that warns of
 * the battery end-of-life. A read of the row with a low battery: BL pulls
 * pin 30 low, and the row must not drive pin 30 high. */
void test_m48z129y_read_with_a_low_battery(void) {
    const SramSpec spec = socket_lines(m48z129y());
    Sram chip(spec);
    chip.battery_low = true;
    const Target t = row_target(PROTO_SRAM_32PIN, HOST_M48Z129Y, DB_FLAGS_NONE)
                         .size(0x20000)
                         .wired(wiring(spec, HOST_M48Z129Y));
    base_read(chip, t, spec.truth.cite, Expect());
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv, ds::FIRMWARE_SUITE)) return r;
    UNITY_BEGIN();
    RUN_GROUP_TEST(test_fm16w08_write_then_read, HOST_FM16W08, "write_read");
    RUN_GROUP_TEST(test_m48z129y_read_with_a_low_battery, HOST_M48Z129Y, "read");
    run_part_table(kSramParts, kSramOpName, OP_COUNT, has_op, part_test, __LINE__);
    report_untested_groups();
    return ds::end_tests();
}
