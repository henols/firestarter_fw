/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Protocol 0x0D (configure_eeprom28c) against datasheet models of the Atmel
 * AT28C256 and AT28C64B, the Catalyst CAT28C64B and the Xicor X2864A
 * (_shared/ds_models/eeprom28c.h names every source page). The parts of
 * Memory_Datasheets folders 05, 06 and 31-33 (CAT28C256, X28C256, AT28C010,
 * AT28C040, 28C16A, AT28C16, X2816A, AT28C17, AT28C64) run the write, erase
 * and SDP operations through one part table. The X2864A runs its erase
 * through it. All parts run the read and the pin map test through it.
 *
 * Each test runs the real handler through the virtual socket and asserts what
 * the datasheet requires: the part holds the data, the part saw no break of a
 * datasheet rule, and the firmware reports the outcome. The model clock is
 * never later than the real time (_shared/ds_socket.h). So a minimum time is
 * always checked, and a maximum time (t_WP max, t_DV) only fires when the
 * model clock alone is longer than it. The maximum t_BLC (150 us on the
 * AT28C256, 20 us on the X2864A) depends on the speed of the AVR and is not
 * checked here.
 *
 * No chip-ID test: AT28C256.pdf p. 11 "Device Identification" describes 64
 * user bytes at 7FC0H-7FFFH with A9 at VH (VPE), not a manufacturer code, and no
 * 0x0D row in the chip database enables chip_id_check.
 *
 * The specs and the feature matrix are in _shared/ds_models/eeprom28c_parts.h.
 */

#include <string>

#include "../_shared/ds_part_table.h"
#include "../_shared/ds_models/eeprom28c_parts.h"
#include "../_shared/host_pin_maps.h"

using namespace ds;

/* Each test gives the firmware the pin map of its row from the host database
 * (_shared/host_pin_maps.h) and wires the part to the socket as the DIP
 * drawing of its datasheet shows (ds::wiring(), the pinout of the spec). A
 * row with a wrong pin map then gives wrong data. Each
 * <part>_pin_map_matches_the_datasheet test compares the row with the
 * drawing pin by pin. */

/* Known failures (DATASHEET_TESTS.md). */
#define I_X2864A_ERASE "#258"
#define K_X2864A_ERASE "page_leave" /* the code bytes are data in two pages */
/* Rev 2.x only: the latch switches the VCC pin of a 24-pin and a 28-pin part
 * (DATASHEET_TESTS.md "Shield revisions"). The guard of such a failure runs
 * on the part without its power-up times (no_power_up): then it makes every
 * assertion of the strict test. On a Rev 0/1 shield VCC is on from the
 * start, so the strict test runs and must pass. */
#define I_PWR "#303"
#define R_PWR "VCC rises with the first address of the command, and the first write comes before tPUW"
#define R_PUR "VCC rises with the first address of the command, and the first read comes before tPUR"
#define I_TDW "#298"        /* X28C256: the next page 5 us after the poll, tDW is 10 us */
#define K_TDW "t_dw"
#define I_NO_POLL "#299"    /* X2816A: no DATA polling, the poll reads the floating bus */
#define I_SWERASE I_X2864A_ERASE /* the 6-byte software erase on a part that has none */
#define R_SWERASE "the part has no AA/55/80/AA/55/10 software erase; the code bytes are data"

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

/* The command of a row as the host sends it: the pin map, the page size, and
 * FLAG_SKIP_SDP_UNLOCK for a row with no SDP (firestarter_app
 * sdp_capability()). The part has no VPP pin. The model is wired as the
 * pinout of its datasheet shows. */
static Target row(const Eeprom28Spec& spec, const HostRow& r, uint16_t page, uint16_t flags = 0) {
    return row_target(PROTO_EEPROM_PARALLEL, r, DB_FLAGS_ERASABLE).page(page).flags(flags).wired(wiring(spec, r));
}

/* The part ends its own write cycle: t_BLC with no byte load starts it, and
 * it lasts t_WC (AT28C256.pdf p.10). A state that the datasheet gives "at
 * the end of the write cycle" (SDP on or off) is checked after this, not when
 * the command ends. */
static void after_the_write_cycle(Eeprom28& chip, const Eeprom28Spec& spec) {
    elapse_us(spec.t_blc_us + spec.t_wc_us);
    chip.idle(now_us());
}

/* ---- The operations of the parts ---------------------------------------- */

/* AT28C_Software_Chip_Erase.pdf p. 1: the six-byte code AA/55/80/AA/55/10 at
 * 5555/2AAA erases every byte to FFH in t_EC (20 ms max), and note 2: no byte
 * load is allowed until the erase cycle ends. AT28C256.pdf p. 11 "Optional
 * Chip Erase Mode" refers to this note. A part with no software erase
 * (I_X2864A_ERASE) can answer with a reported failure; a reported success
 * must leave every byte FFh. A part with the software erase must succeed.
 * `cite`: the source of the data check (nullptr: the application note). */
static void op_erase(Eeprom28& chip, const Eeprom28Spec& spec, const Target& t, Expect e, const char* cite = nullptr) {
    if (!spec.has_software_erase && !e.tracked) {
        e.any();
    }
    if (!e.cite) {
        e.source(cite ? cite : "AT28C_Software_Chip_Erase.pdf p.1: every byte FFH");
    }
    base_erase(chip, t, 0x00, e);
}

/* AT28C256.pdf p. 16 6.11 note 2: AA/55/A0 at 5555/2AAA/5555 turns SDP on
 * at the end of the write cycle, even with no data loaded. The lock must not
 * write data (p.10). */
static void op_sdp_lock(Eeprom28& chip, const Eeprom28Spec& spec, const Target& t, const Expect& e) {
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    const uint8_t rc = base_command(chip, t, CMD_SDP_LOCK, e);
    if (check_data(e, rc)) {
        after_the_write_cycle(chip, spec);
        TEST_ASSERT_TRUE_MESSAGE(chip.sdp_enabled, "AT28C256.pdf p.16 6.11 note 2: SDP must be on");
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x5A, chip.mem[0x5555 % spec.size],
                                       "AT28C256.pdf p.10: command data is not written");
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x5A, chip.mem[0x2AAA % spec.size],
                                       "AT28C256.pdf p.10: command data is not written");
    }
}

/* AT28C256.pdf p. 17 6.12 note 2: the six-byte sequence turns SDP off at the
 * end of the write period, even with no data loaded. */
static void op_sdp_unlock(Eeprom28& chip, const Eeprom28Spec& spec, const Target& t, const Expect& e) {
    chip.sdp_enabled = true;
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    const uint8_t rc = base_command(chip, t, CMD_SDP_UNLOCK, e);
    if (check_data(e, rc)) {
        after_the_write_cycle(chip, spec);
        TEST_ASSERT_FALSE_MESSAGE(chip.sdp_enabled, "AT28C256.pdf p.17 6.12 note 2: SDP must be off");
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x5A, chip.mem[0x5555 % spec.size],
                                       "AT28C256.pdf p.10: command data is not written");
    }
}

/* ---- Scenarios of the AT28C256, AT28C64B, CAT28C64B and X2864A ----------- */

/* AT28C256.pdf p. 10 "Software Data Protection" and p. 17 6.12: with SDP
 * enabled, the part stores nothing until the six-byte disable sequence runs.
 * Note 4: the data after the code in the same load is written. */
static void write_with_sdp_on_writes_two_pages(const Eeprom28Spec& spec) {
    Eeprom28 chip(spec);
    chip.sdp_enabled = true;
    base_write(chip, row(spec, HOST_AT28C256, spec.page_size), 0, 128);
}

/* AT28C256.pdf p. 10 "Page Write": all bytes of one load must have the same
 * A14-A6. A write that starts in the middle of a page must end each load at
 * the page boundary. */
static void unaligned_write_keeps_each_load_in_one_page(const Eeprom28Spec& spec) {
    Eeprom28 chip(spec);
    base_write(chip, row(spec, HOST_AT28C256, spec.page_size), 0x30, 100);
}

/* AT28C256.pdf p. 4: pin 1 is A14 (bus line 15 in DIP28_28C256). A write of
 * two host blocks at the top of the part checks the A14 line and the page
 * loads that cross a host block. */
static void write_of_two_host_blocks_at_the_top_of_the_part(const Eeprom28Spec& spec) {
    Eeprom28 chip(spec);
    memset(chip.mem.data(), 0x00, 0x4000); /* old data in the lower half */
    base_write(chip, row(spec, HOST_AT28C256, spec.page_size), 0x8000 - 1024, 1024);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, chip.mem[0x3C00], "A14 must select the upper half, not the lower");
}

/* AT28C64B.pdf p. 10 "Software Data Protection Algorithm": 1555H/0AAAH on
 * A12-A0. The part decodes only A12-A0 of a command address. With SDP on,
 * the part stores the data only after a sequence that it decodes. */
static void write_with_sdp_on_and_13_address_bits(const Eeprom28Spec& spec) {
    Eeprom28 chip(spec);
    chip.sdp_enabled = true;
    base_write(chip, row(spec, HOST_AT28C64B, spec.page_size), 0x100, 256);
}

/* CAT28C64B.pdf p. 8: "from 1 to 32 bytes" per page write, A5-A12 select the
 * page. p. 6: t_WC 5 ms, t_BLC 100 us. p. 11 Figure 10: SDP disable. */
static void write_with_32_byte_pages(const Eeprom28Spec& spec) {
    Eeprom28 chip(spec);
    chip.sdp_enabled = true;
    base_write(chip, row(spec, HOST_CAT28C64B, spec.page_size), 0x1F00, 256);
}

/* The software chip erase of the AT28C256 (op_erase), with SDP on. */
static void software_chip_erase(const Eeprom28Spec& spec) {
    Eeprom28 chip(spec);
    chip.sdp_enabled = true;
    op_erase(chip, spec, row(spec, HOST_AT28C256, spec.page_size), Expect());
}

static void sdp_lock_enables_protection(const Eeprom28Spec& spec) {
    Eeprom28 chip(spec);
    op_sdp_lock(chip, spec, row(spec, HOST_AT28C256, spec.page_size), Expect());
}

static void sdp_unlock_disables_protection(const Eeprom28Spec& spec) {
    Eeprom28 chip(spec);
    op_sdp_unlock(chip, spec, row(spec, HOST_AT28C256, spec.page_size), Expect());
}

/* X2864A.pdf p. 7: no SDP; "two to sixteen bytes" per page, A4-A12 must not
 * change. p. 6: t_BLC min 3 us. The host sends FLAG_SKIP_SDP_UNLOCK for a part
 * without SDP. */
void test_x2864a_write_with_16_byte_pages(void) {
    const Eeprom28Spec& spec = x2864a();
    Eeprom28 chip(spec);
    base_write(chip, row(spec, HOST_X2864A, spec.page_size, FLAG_SKIP_SDP_UNLOCK), 0x0000, 96);
}

/* AT28C256.pdf p. 10 "DATA Polling": when the write cycle ends, true data is
 * on all outputs. A byte that did not store reads back its old value, and the
 * write must fail. The part has no power-up time: only the scenario can fail
 * the test, not the VCC of a Rev 2.x shield (I_PWR). */
void test_at28c256_byte_that_does_not_store_fails_the_write(void) {
    const Eeprom28Spec spec = no_power_up(at28c256());
    Eeprom28 chip(spec);
    chip.stuck_addresses.insert(0x05);
    base_write(chip, row(spec, HOST_AT28C256, spec.page_size), 0, 64,
               Expect().fails().source("a byte that did not store must fail the write"));
}

/* AT28C256.pdf p. 10 "DATA Polling" and p. 14 Table 6-4 (t_WC 10 ms max): a
 * part whose write cycle does not end shows the complement of DQ7 for ever.
 * The write must fail; it must not wait for ever or report success. The part
 * has no power-up time (I_PWR). */
void test_at28c256_write_cycle_that_never_ends_fails_the_write(void) {
    const Eeprom28Spec spec = no_power_up(at28c256());
    Eeprom28 chip(spec);
    chip.cycle_never_ends = true;
    base_write(chip, row(spec, HOST_AT28C256, spec.page_size, FLAG_SKIP_SDP_UNLOCK), 0, 4,
               Expect().fails().source("a write cycle that never ends must fail the write"));
}

/* ------------------------------------------------------------------------
 * The part table. Each part gets one test of each operation that it has,
 * test_<part>_<operation>:
 *
 *   write          256 bytes at the top of the part (base_write). An SDP
 *                  part starts with SDP on (the datasheets: shipped with SDP
 *                  on, or the state after a lock).
 *   erase          op_erase: the 6-byte software chip erase
 *   sdp_lock       op_sdp_lock: SDP on, no command byte written
 *   sdp_unlock     op_sdp_unlock: SDP off
 *   read           the Read row of the truth table (/CE and /OE low, /WE
 *                  high): the part holds address_pattern(), the host reads
 *                  the whole row, and each byte must be the byte at its
 *                  address (base_read)
 *   pin_map_matches_the_datasheet
 *                  the row puts each pin where the DIP drawing of the
 *                  datasheet (Eeprom28Spec::pinout) has it
 *
 * Only a part with a fixture (page size and flags of its row) has the write
 * and erase operations. A part with an erase fixture has only the erase.
 * Only a fixture part with SDP has sdp_lock and sdp_unlock.
 *
 * A part operation that the firmware does not do as the datasheet shows is
 * in kKnown. That operation is a known failure, and it gets a guard
 * (_breaks_only_tracked_rules) that runs in every run of the suites.
 * ---------------------------------------------------------------------- */

enum Ee28Op { OP_WRITE, OP_ERASE, OP_SDP_LOCK, OP_SDP_UNLOCK, OP_READ, OP_PIN_MAP, OP_COUNT };
static const char* const kEe28OpName[OP_COUNT] = {"write", "erase", "sdp_lock", "sdp_unlock", "read",
                                                  "pin_map_matches_the_datasheet"};
/* The Known op of the scenario tests of a part (not an operation of the
 * table). */
static const int OP_SCENARIO = OP_COUNT;

struct Ee28FwPart {
    const char* name; /* the part in the test name */
    const Eeprom28Spec& (*spec)();
    const HostRow* row; /* the part's database row (_shared/host_pin_maps.h) */
    uint16_t page;      /* the row page size (0: no fixture, only read and pin map) */
    uint16_t flags;     /* FLAG_SKIP_SDP_UNLOCK for a row with no SDP */
    bool erase_only;    /* the fixture gives the part only the erase */
    /* Not null: the part has no software command decoder, and its erase must
     * leave the part blank or fail. The datasheet cite of the failure
     * message. */
    const char* blank_or_fails;
};

#define FIXTURE(page, flags) page, flags, false, nullptr
#define NO_FIXTURE 0, 0, false, nullptr
/* The erase command of a part with no software command decoder. */
#define ERASE_BLANK_OR_FAILS(page, flags, cite) page, flags, true, cite

static const Ee28FwPart kEe28Parts[] = {
    /* AT28C256.pdf p.4 Package Types, 28-Lead PDIP. */
    {"at28c256", at28c256, &HOST_AT28C256, NO_FIXTURE},
    /* AT28C64B.pdf p.2 2.1, 28-lead PDIP. */
    {"at28c64b", at28c64b, &HOST_AT28C64B, NO_FIXTURE},
    /* CAT28C64B.pdf p.2 Pin Configuration, DIP Package. */
    {"cat28c64b", cat28c64b, &HOST_CAT28C64B, NO_FIXTURE},
    /* X2864A.pdf p.1 Pin Configurations, DIP. p.7: no SDP, no software
     * command decoder and no software chip erase ("Mass chip program and
     * erase modes ... Additional information is available from Xicor"). The
     * erase command: the 16-byte page (p.7) and no flags. */
    {"x2864a", x2864a, &HOST_X2864A,
     ERASE_BLANK_OR_FAILS(16, 0, "X2864A.pdf p.7: no software chip erase. The firmware reported success")},
    /* CAT28C256.pdf p.2 Pin Configuration, DIP Package. */
    {"cat28c256", cat28c256, &HOST_CAT28C256, FIXTURE(64, 0)},
    /* X28C256.pdf p.1 Pin Configuration, Plastic DIP. */
    {"x28c256", x28c256, &HOST_X28C256, FIXTURE(64, 0)},
    /* AT28C010.pdf p.1 Pin Configurations, PDIP. */
    {"at28c010", at28c010, &HOST_AT28C010, FIXTURE(128, 0)},
    /* AT28C040.pdf p.1 Pin Configurations, Side Braze (the datasheet
     * has no PDIP). AT28C040 page: the row 128, the part 256. */
    {"at28c040", at28c040, &HOST_AT28C040, FIXTURE(128, 0)},
    /* 28C16A.pdf p.1 Package Types, DIP. */
    {"28c16a", mc28c16a, &HOST_28C16A, FIXTURE(1, FLAG_SKIP_SDP_UNLOCK)},
    /* AT28C16.pdf p.1 Pin Configurations, PDIP. */
    {"at28c16", at28c16, &HOST_AT28C16, FIXTURE(1, FLAG_SKIP_SDP_UNLOCK)},
    /* X2816A.pdf p.1 Pin Configurations, DIP. */
    {"x2816a", x2816a, &HOST_X2816A, FIXTURE(1, FLAG_SKIP_SDP_UNLOCK)},
    /* AT28C17.pdf p.1 Pin Configurations, PDIP: RDY/BUSY on pin 1. */
    {"at28c17", at28c17, &HOST_AT28C17, FIXTURE(1, FLAG_SKIP_SDP_UNLOCK)},
    /* AT28C64.pdf p.1 Pin Configurations, PDIP: RDY/BUSY on pin 1. */
    {"at28c64", at28c64, &HOST_AT28C64, FIXTURE(1, FLAG_SKIP_SDP_UNLOCK)},
};

#undef FIXTURE
#undef NO_FIXTURE
#undef ERASE_BLANK_OR_FAILS

/* On Rev 2.x a test with I_PWR is a known failure (a write before tPUW). Its
 * guard runs the same test on the part with no power-up time, with every
 * assertion. So the guard shows that the firmware does everything else
 * correctly. */
#define PWR_KNOWN(part, op) {part, op, I_PWR, "", R_PWR, DS_REV2, GUARD_PASSES, true}
/* The erase of a part with no software erase: the guard checks the rule keys
 * on the part with no power-up time. The entry on every shield comes before
 * the I_PWR entry of the same operation: the first entry gives the guard
 * (find_known). */
#define SWERASE_KNOWN(part, keys) {part, OP_ERASE, I_SWERASE, keys, R_SWERASE, 0, GUARD_TRACKED_ONLY, true}

static const Known kKnown[] = {
    PWR_KNOWN("at28c256", OP_SCENARIO),
    PWR_KNOWN("at28c64b", OP_SCENARIO),
    PWR_KNOWN("cat28c64b", OP_SCENARIO),
    PWR_KNOWN("cat28c256", OP_WRITE),
    {"x28c256", OP_WRITE, I_TDW, K_TDW,
     "the next page load starts 5 us after the poll that found the end of the cycle", 0, GUARD_PASSES, true},
    PWR_KNOWN("x28c256", OP_WRITE),
    PWR_KNOWN("at28c16", OP_WRITE),
    /* Guard of I_NO_POLL: no rule breaks. A write that passes must hold the
     * data. */
    {"x2816a", OP_WRITE, I_NO_POLL, "", "the DQ7 poll reads the floating bus (FFh) during the cycle", 0,
     GUARD_DATA_IF_PASS, true},
    PWR_KNOWN("at28c17", OP_WRITE),
    PWR_KNOWN("at28c64", OP_WRITE),
    /* The erase: AT28C_Software_Chip_Erase.pdf p.1 on the AT28C010 and AT28C040.
     * The other parts have no software erase (I_X2864A_ERASE). */
    {"x2864a", OP_ERASE, I_X2864A_ERASE, K_X2864A_ERASE, "X2864A has no software erase", 0, GUARD_TRACKED_ONLY,
     true},
    SWERASE_KNOWN("cat28c256", ""),
    PWR_KNOWN("cat28c256", OP_ERASE),
    SWERASE_KNOWN("x28c256", "page_leave"),
    PWR_KNOWN("x28c256", OP_ERASE),
    SWERASE_KNOWN("28c16a", "t_wc_write"),
    SWERASE_KNOWN("at28c16", "t_wc_write"),
    PWR_KNOWN("at28c16", OP_ERASE),
    SWERASE_KNOWN("x2816a", "t_wc_write"),
    SWERASE_KNOWN("at28c17", "t_wc_write"),
    PWR_KNOWN("at28c17", OP_ERASE),
    SWERASE_KNOWN("at28c64", "t_wc_write"),
    PWR_KNOWN("at28c64", OP_ERASE),
    PWR_KNOWN("cat28c256", OP_SDP_LOCK),
    PWR_KNOWN("x28c256", OP_SDP_LOCK),
    PWR_KNOWN("cat28c256", OP_SDP_UNLOCK),
    PWR_KNOWN("x28c256", OP_SDP_UNLOCK),
    /* Guard of the read: the read breaks only the tracked rules. The strict
     * test checks the data. */
    {"x28c256", OP_READ, I_PWR, "tPUR", R_PUR, DS_REV2, GUARD_TRACKED_ONLY, false},
};

#undef PWR_KNOWN
#undef SWERASE_KNOWN

/* The shared operation tests (_shared/ds_shared.h): the groups that
 * scripts/ds_shared_groups.py found in the trace run. */
static const std::vector<ds::SharedGroup> kShared = {
    {"read", "at28c256", {"cat28c256"}},
    {"read", "at28c64b", {"cat28c64b", "x2864a", "at28c64"}},
    {"read", "28c16a", {"at28c16", "x2816a"}},
    {"erase", "28c16a", {"x2816a"}},
    {"sdp_lock", "cat28c256", {"x28c256"}},
};

static const Ee28FwPart* find_part(const char* name) {
    for (const Ee28FwPart& p : kEe28Parts) {
        if (strcmp(p.name, name) == 0) return &p;
    }
    return nullptr;
}

/* The part table gives the part the operation. */
static bool has_op(const Ee28FwPart& p, int op) {
    switch (op) {
        case OP_WRITE: return p.page != 0 && !p.erase_only;
        case OP_ERASE: return p.page != 0;
        case OP_SDP_LOCK:
        case OP_SDP_UNLOCK:
            return p.page != 0 && !p.erase_only && p.spec().has_sdp; /* SDP lock and unlock of the SDP parts */
        default: return true;
    }
}

static int op_of(const char* name) {
    for (int op = 0; op < OP_COUNT; op++) {
        if (strcmp(kEe28OpName[op], name) == 0) return op;
    }
    return -1;
}

/* All that the operation test sends to the firmware or attaches, and the
 * known failure entry on the shield of the test. */
static std::string share_key(const char* name, int op) {
    const Ee28FwPart& p = *find_part(name);
    const Eeprom28Spec& s = p.spec();
    const Known* k = find_known(DS_KNOWN_LIST(kKnown), p.name, op);
    ds::ShareKey key;
    key.row(*p.row).add(ds::wiring(s, *p.row)).add((uint64_t)op);
    if (op == OP_WRITE || op == OP_ERASE || op == OP_SDP_LOCK || op == OP_SDP_UNLOCK) {
        key.add((uint64_t)s.size).add((uint64_t)p.page).add((uint64_t)p.flags);
    }
    if (op == OP_WRITE) key.add((uint64_t)s.has_sdp); /* the SDP state at the start of the write */
    if (op == OP_ERASE) key.add(p.blank_or_fails);    /* the erase rule of the part */
    key.add(k ? k->issues : "").add(k ? k->keys : "");
    key.add((uint64_t)(k ? k->guard : 0)).add((uint64_t)(k ? k->repaired : 0));
    return key.bytes();
}

/* Each part of the groups has the operation in the part table. */
static void test_shared_groups_name_part_operations(void) {
    ds::assert_groups_name_parts(kShared, [](const char* name, const char* op) {
        const Ee28FwPart* p = find_part(name);
        return p && op_of(op) >= 0 && has_op(*p, op_of(op));
    });
}

/* The test of one part operation. The guard of a known failure with
 * `repaired` runs on the part without its power-up times. */
static void part_test(const Ee28FwPart& p, int op, const Known* k, bool guard) {
    if (op == OP_PIN_MAP) {
        assert_pin_map(p.spec(), *p.row);
        return;
    }
    const Eeprom28Spec spec = repaired(k, guard) ? no_power_up(p.spec()) : p.spec();
    Eeprom28 chip(spec);
    const Target t = row(spec, *p.row, p.page, p.flags);
    const Expect e = expect_for(k, guard);
    switch (op) {
        case OP_WRITE:
            chip.sdp_enabled = spec.has_sdp;
            base_write(chip, t, spec.size - 256, 256, e);
            break;
        case OP_ERASE: op_erase(chip, spec, t, e, p.blank_or_fails); break;
        case OP_SDP_LOCK: op_sdp_lock(chip, spec, t, e); break;
        case OP_SDP_UNLOCK: op_sdp_unlock(chip, spec, t, e); break;
        case OP_READ: base_read(chip, t, read_cite(spec), e); break;
        default: break;
    }
}

static void run_part_tests(void) {
    static const Sharing sharing{&kShared, share_key};
    RUN_TEST(test_shared_groups_name_part_operations);
    run_part_table(kEe28Parts, kEe28OpName, OP_COUNT, DS_KNOWN_LIST(kKnown), has_op, part_test, __LINE__,
                   &sharing);
}

/* A scenario on its part. On Rev 2.x a scenario of a part with I_PWR is a
 * known failure, and its guard runs the scenario on the part with no
 * power-up time (OP_SCENARIO entries of kKnown). */
static void run_scenario(const char* name, const char* part, void (*scenario)(const Eeprom28Spec& spec),
                         const Eeprom28Spec& (*spec)(), int line) {
    const std::string test = std::string("test_") + name;
    run_known(test, test + kGuardSuffix, DS_KNOWN_LIST(kKnown), part, OP_SCENARIO,
              [scenario, spec](const Known* k, bool guard) {
                  scenario(repaired(k, guard) ? no_power_up(spec()) : spec());
              },
              line);
}

static void run_scenarios(void) {
    run_scenario("at28c256_write_with_sdp_on_writes_two_pages", "at28c256", write_with_sdp_on_writes_two_pages,
                 at28c256, __LINE__);
    run_scenario("at28c256_unaligned_write_keeps_each_load_in_one_page", "at28c256",
                 unaligned_write_keeps_each_load_in_one_page, at28c256, __LINE__);
    run_scenario("at28c256_write_of_two_host_blocks_at_the_top_of_the_part", "at28c256",
                 write_of_two_host_blocks_at_the_top_of_the_part, at28c256, __LINE__);
    run_scenario("at28c64b_write_with_sdp_on_and_13_address_bits", "at28c64b", write_with_sdp_on_and_13_address_bits,
                 at28c64b, __LINE__);
    run_scenario("cat28c64b_write_with_32_byte_pages", "cat28c64b", write_with_32_byte_pages, cat28c64b, __LINE__);
    RUN_TEST(test_x2864a_write_with_16_byte_pages);
    run_scenario("at28c256_software_chip_erase", "at28c256", software_chip_erase, at28c256, __LINE__);
    run_scenario("at28c256_sdp_lock_enables_protection", "at28c256", sdp_lock_enables_protection, at28c256, __LINE__);
    run_scenario("at28c256_sdp_unlock_disables_protection", "at28c256", sdp_unlock_disables_protection, at28c256,
                 __LINE__);
    RUN_TEST(test_at28c256_byte_that_does_not_store_fails_the_write);
    RUN_TEST(test_at28c256_write_cycle_that_never_ends_fails_the_write);
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv)) return r;
    UNITY_BEGIN();
    run_scenarios();
    run_part_tests();
    return UNITY_END();
}
