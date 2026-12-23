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

#include <deque>

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/eeprom28c_parts.h"
#include "../_shared/host_pin_maps.h"

using namespace ds;

/* Each test gives the firmware the pin map of its row from the host database
 * (_shared/host_pin_maps.h) and wires the part to the socket as the DIP
 * drawing of its datasheet shows (ds::wiring(), the pinout of the spec). A
 * row with a wrong pin map then gives wrong data. Each
 * <part>_pin_map_matches_the_datasheet test compares the row with the
 * drawing pin by pin. */

static const Eeprom28Spec& AT28C256 = at28c256();
static const Eeprom28Spec& AT28C64B = at28c64b();
static const Eeprom28Spec& CAT28C64B = cat28c64b();
static const Eeprom28Spec& X2864A = x2864a();

/* Known failures (DATASHEET_TESTS.md). */
#define I_X2864A_ERASE "#258"
#define K_X2864A_ERASE "page_leave" /* the code bytes are data in two pages */
/* Rev 2.x only: the latch switches the VCC pin of a 24-pin and a 28-pin part
 * (DATASHEET_TESTS.md "Shield revisions"). */
#define I_PWR "#303"
#define R_PWR "VCC rises with the first address of the command, and the first write comes before tPUW"

/* The part without its power-up times (I_PWR): the spec of a guard. On a
 * Rev 0/1 shield VCC is on from the start, so the times have no effect. */
static Eeprom28Spec no_power_up(const Eeprom28Spec& spec) {
    Eeprom28Spec s = spec;
    s.t_pur_us = 0;
    s.t_puw_us = 0;
    return s;
}

/* The AT28C256 with no power-up time: only the scenario of a test can fail
 * it, not the VCC of a Rev 2.x shield (I_PWR). */
static const Eeprom28Spec AT28C256_NPU = no_power_up(AT28C256);

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

/* Attaches the part (no VPP pin) as its datasheet pinout shows and gives the
 * command as the host sends it for the row. */
static firestarter_handle_t command(Eeprom28& chip, const Eeprom28Spec& spec, const HostRow& row, uint8_t cmd) {
    attach(&chip, wiring(spec, row), row.pins);
    firestarter_handle_t h = make_handle(PROTO_EEPROM_PARALLEL, cmd, row.pins, spec.size, row.bus, DB_FLAGS_ERASABLE);
    h.page_size = (uint16_t)spec.page_size;
    return h;
}

/* The part ends its own write cycle: t_BLC with no byte load starts it, and
 * it lasts t_WC (AT28C256.pdf p.10). A state that the datasheet gives "at
 * the end of the write cycle" (SDP on or off) is checked after this, not when
 * the command ends. */
static void after_the_write_cycle(Eeprom28& chip, const Eeprom28Spec& spec) {
    elapse_us(spec.t_blc_us + spec.t_wc_us);
    chip.idle(now_us());
}

/* Writes `len` bytes of pattern() at `start` and asserts that the part holds
 * them and that no datasheet rule was broken. */
static void assert_write(const Eeprom28Spec& spec, const HostRow& row, uint32_t start, uint32_t len, uint16_t flags,
                         Eeprom28& chip) {
    firestarter_handle_t h = command(chip, spec, row, CMD_WRITE);
    h.ctrl_flags |= flags;
    uint8_t rc = write_pattern(&h, start, len);

    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    assert_holds(chip.mem, start, len);
}

/* AT28C256.pdf p. 10 "Software Data Protection" and p. 17 6.12: with SDP
 * enabled, the part stores nothing until the six-byte disable sequence runs.
 * Note 4: the data after the code in the same load is written. */
static void write_with_sdp_on_writes_two_pages(const Eeprom28Spec& spec, const HostRow& row) {
    Eeprom28 chip(spec);
    chip.sdp_enabled = true;
    assert_write(spec, row, 0, 128, 0, chip);
}

/* AT28C256.pdf p. 10 "Page Write": all bytes of one load must have the same
 * A14-A6. A write that starts in the middle of a page must end each load at
 * the page boundary. */
static void unaligned_write_keeps_each_load_in_one_page(const Eeprom28Spec& spec, const HostRow& row) {
    Eeprom28 chip(spec);
    assert_write(spec, row, 0x30, 100, 0, chip);
}

/* AT28C256.pdf p. 4: pin 1 is A14 (bus line 15 in DIP28_28C256). A write of
 * two host blocks at the top of the part checks the A14 line and the page
 * loads that cross a host block. */
static void write_of_two_host_blocks_at_the_top_of_the_part(const Eeprom28Spec& spec, const HostRow& row) {
    Eeprom28 chip(spec);
    memset(chip.mem.data(), 0x00, 0x4000);  /* old data in the lower half */
    assert_write(spec, row, 0x8000 - 1024, 1024, 0, chip);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, chip.mem[0x3C00], "A14 must select the upper half, not the lower");
}

/* AT28C64B.pdf p. 10 "Software Data Protection Algorithm": 1555H/0AAAH on
 * A12-A0. The part decodes only A12-A0 of a command address. With SDP on,
 * the part stores the data only after a sequence that it decodes. */
static void write_with_sdp_on_and_13_address_bits(const Eeprom28Spec& spec, const HostRow& row) {
    Eeprom28 chip(spec);
    chip.sdp_enabled = true;
    assert_write(spec, row, 0x100, 256, 0, chip);
}

/* CAT28C64B.pdf p. 8: "from 1 to 32 bytes" per page write, A5-A12 select the
 * page. p. 6: t_WC 5 ms, t_BLC 100 us. p. 11 Figure 10: SDP disable. */
static void write_with_32_byte_pages(const Eeprom28Spec& spec, const HostRow& row) {
    Eeprom28 chip(spec);
    chip.sdp_enabled = true;
    assert_write(spec, row, 0x1F00, 256, 0, chip);
}

/* X2864A.pdf p. 7: no SDP; "two to sixteen bytes" per page, A4-A12 must not
 * change. p. 6: t_BLC min 3 us. The host sends FLAG_SKIP_SDP_UNLOCK for a part
 * without SDP. */
void test_x2864a_write_with_16_byte_pages(void) {
    Eeprom28 chip(X2864A);
    assert_write(X2864A, HOST_X2864A, 0x0000, 96, FLAG_SKIP_SDP_UNLOCK, chip);
}

/* AT28C_Software_Chip_Erase.pdf p. 1: the six-byte code AA/55/80/AA/55/10 at
 * 5555/2AAA erases every byte to FFH in t_EC (20 ms max), and note 2: no byte
 * load is allowed until the erase cycle ends. AT28C256.pdf p. 11 "Optional
 * Chip Erase Mode" refers to this note. */
static void software_chip_erase(const Eeprom28Spec& spec, const HostRow& row) {
    Eeprom28 chip(spec);
    chip.sdp_enabled = true;
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, spec, row, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    for (uint32_t a = 0; a < chip.mem.size(); a++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[a], "AT28C_Software_Chip_Erase.pdf p.1: every byte FFH");
    }
}

/* AT28C256.pdf p. 16 6.11 note 2: AA/55/A0 at 5555/2AAA/5555 turns SDP on
 * at the end of the write cycle, even with no data loaded. The lock must not
 * write data. */
static void sdp_lock_enables_protection(const Eeprom28Spec& spec, const HostRow& row) {
    Eeprom28 chip(spec);
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    firestarter_handle_t h = command(chip, spec, row, CMD_SDP_LOCK);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    after_the_write_cycle(chip, spec);
    TEST_ASSERT_TRUE_MESSAGE(chip.sdp_enabled, "AT28C256.pdf p.16 6.11 note 2: SDP must be on");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x5A, chip.mem[0x5555], "AT28C256.pdf p.10: command data is not written");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x5A, chip.mem[0x2AAA], "AT28C256.pdf p.10: command data is not written");
}

/* AT28C256.pdf p. 17 6.12 note 2: the six-byte sequence turns SDP off at the
 * end of the write period, even with no data loaded. */
static void sdp_unlock_disables_protection(const Eeprom28Spec& spec, const HostRow& row) {
    Eeprom28 chip(spec);
    chip.sdp_enabled = true;
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    firestarter_handle_t h = command(chip, spec, row, CMD_SDP_UNLOCK);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    after_the_write_cycle(chip, spec);
    TEST_ASSERT_FALSE_MESSAGE(chip.sdp_enabled, "AT28C256.pdf p.17 6.12 note 2: SDP must be off");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x5A, chip.mem[0x5555], "AT28C256.pdf p.10: command data is not written");
}

/* Each scenario above on its part. On Rev 2.x the scenario is a known failure
 * of I_PWR (a write before tPUW). Its guard runs the same scenario on the part
 * with no power-up time, with every assertion. So the guard shows that the
 * firmware does everything else correctly. */
#define PWR_TESTS(id, scenario, SPEC, ROW)                                \
    void test_##id(void) {                                                \
        DS_KNOWN_FAILURE_ON(DS_REV2, I_PWR, R_PWR);                       \
        scenario(SPEC, ROW);                                              \
    }                                                                     \
    void test_##id##_breaks_only_tracked_rules(void) {                    \
        const Eeprom28Spec spec = no_power_up(SPEC);                      \
        scenario(spec, ROW);                                              \
    }
PWR_TESTS(at28c256_write_with_sdp_on_writes_two_pages, write_with_sdp_on_writes_two_pages, AT28C256,
          HOST_AT28C256)
PWR_TESTS(at28c256_unaligned_write_keeps_each_load_in_one_page, unaligned_write_keeps_each_load_in_one_page, AT28C256,
          HOST_AT28C256)
PWR_TESTS(at28c256_write_of_two_host_blocks_at_the_top_of_the_part, write_of_two_host_blocks_at_the_top_of_the_part,
          AT28C256, HOST_AT28C256)
PWR_TESTS(at28c64b_write_with_sdp_on_and_13_address_bits, write_with_sdp_on_and_13_address_bits, AT28C64B,
          HOST_AT28C64B)
PWR_TESTS(cat28c64b_write_with_32_byte_pages, write_with_32_byte_pages, CAT28C64B, HOST_CAT28C64B)
PWR_TESTS(at28c256_software_chip_erase, software_chip_erase, AT28C256, HOST_AT28C256)
PWR_TESTS(at28c256_sdp_unlock_disables_protection, sdp_unlock_disables_protection, AT28C256, HOST_AT28C256)
PWR_TESTS(at28c256_sdp_lock_enables_protection, sdp_lock_enables_protection, AT28C256, HOST_AT28C256)

/* AT28C256.pdf p. 10 "DATA Polling": when the write cycle ends, true data is
 * on all outputs. A byte that did not store reads back its old value, and the
 * write must fail. */
void test_at28c256_byte_that_does_not_store_fails_the_write(void) {
    const Eeprom28Spec& spec = AT28C256_NPU;
    Eeprom28 chip(spec);
    chip.stuck_addresses.insert(0x05);
    firestarter_handle_t h = command(chip, spec, HOST_AT28C256, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0, 64);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "a byte that did not store must fail the write");
}

/* AT28C256.pdf p. 10 "DATA Polling" and p. 14 Table 6-4 (t_WC 10 ms max): a
 * part whose write cycle does not end shows the complement of DQ7 for ever.
 * The write must fail; it must not wait for ever or report success. */
void test_at28c256_write_cycle_that_never_ends_fails_the_write(void) {
    const Eeprom28Spec& spec = AT28C256_NPU;
    Eeprom28 chip(spec);
    chip.cycle_never_ends = true;
    uint8_t data[4] = {0x01, 0x02, 0x03, 0x04};
    firestarter_handle_t h = command(chip, spec, HOST_AT28C256, CMD_WRITE);
    h.ctrl_flags |= FLAG_SKIP_SDP_UNLOCK;
    uint8_t rc = run(&h, 0, data, sizeof(data));
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "a write cycle that never ends must fail the write");
}

/* ------------------------------------------------------------------------
 * The parts of Memory_Datasheets/ folders 05, 06 and 31-33. Each fixture is
 * the row as the host sends it (firestarter_app EpromDatabase bus config,
 * page size, and FLAG_SKIP_SDP_UNLOCK for a row with no SDP:
 * sdp_capability()).
 * ---------------------------------------------------------------------- */

struct Fx28 {
    const char* name;
    const Eeprom28Spec& spec;
    const HostRow& row;
    uint16_t page;   /* the row page size */
    uint16_t flags;  /* FLAG_SKIP_SDP_UNLOCK for a row with no SDP */
    const char* blank_or_fails; /* not null: erase_blank_or_fails() with this cite */
};

/* The fixture of a guard: the part has no power-up time (I_PWR). On a Rev 0/1
 * shield VCC is on from the start, so the change has no effect. */
struct Repaired {
    Eeprom28Spec spec;
    Fx28 fx;
    explicit Repaired(const Fx28& f)
        : spec(no_power_up(f.spec)), fx{f.name, spec, f.row, f.page, f.flags, f.blank_or_fails} {}
};

static firestarter_handle_t command(Eeprom28& chip, const Fx28& fx, uint8_t cmd) {
    attach(&chip, wiring(fx.spec, fx.row), fx.row.pins);
    firestarter_handle_t h =
        make_handle(PROTO_EEPROM_PARALLEL, cmd, fx.row.pins, fx.spec.size, fx.row.bus, DB_FLAGS_ERASABLE);
    h.page_size = fx.page;
    h.ctrl_flags |= fx.flags;
    return h;
}

/* A write of 256 bytes at the top of the part. An SDP part starts with SDP on
 * (the datasheets: shipped with SDP on, or the state after a lock). */
static uint8_t write_top(Eeprom28& chip, const Fx28& fx, uint32_t* start) {
    chip.sdp_enabled = fx.spec.has_sdp;
    *start = fx.spec.size - 256;
    firestarter_handle_t h = command(chip, fx, CMD_WRITE);
    return write_pattern(&h, *start, 256);
}

static void strict_write(const Fx28& fx) {
    Eeprom28 chip(fx.spec);
    uint32_t start;
    uint8_t rc = write_top(chip, fx, &start);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    assert_holds(chip.mem, start, 256);
}

static void guard_write(const Fx28& given, const char* issues, const char* keys) {
    const Repaired r(given);
    const Fx28& fx = r.fx;
    Eeprom28 chip(fx.spec);
    uint32_t start;
    uint8_t rc = write_top(chip, fx, &start);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, keys);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, start, 256);
}

/* Guard of I_NO_POLL: no rule breaks. A write that passes must hold the data. */
static void guard_write_may_fail(const Fx28& given, const char* issues, const char* keys) {
    const Repaired r(given);
    Eeprom28 chip(r.fx.spec);
    uint32_t start;
    uint8_t rc = write_top(chip, r.fx, &start);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, keys);
    if (rc != RESPONSE_CODE_ERROR) {
        assert_holds(chip.mem, start, 256);
    }
}

/* The erase of a part: every byte FFh and no rule broken. */
static uint8_t erase_part(Eeprom28& chip, const Fx28& fx) {
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, fx, CMD_ERASE);
    return run(&h, 0, nullptr, 0);
}

/* A part with no software command decoder and no software chip erase: an
 * erase command must either leave the part blank or fail. It must not report
 * success and leave the old data, or write the command bytes into the array.
 * The test checks the socket rule stray_hv. The other rules are for the
 * guard (I_X2864A_ERASE). */
static void erase_blank_or_fails(const Fx28& fx) {
    Eeprom28 chip(fx.spec);
    uint8_t rc = erase_part(chip, fx);
    TEST_ASSERT_FALSE_MESSAGE(chip.has("stray_hv"), chip.text_of("stray_hv").c_str());
    if (rc == RESPONSE_CODE_ERROR) {
        return;
    }
    char msg[200];
    snprintf(msg, sizeof(msg), "%s. The firmware reported success; 0x0000=0x%02X 0x1555=0x%02X 0x0AAA=0x%02X",
             fx.blank_or_fails, chip.mem[0], chip.mem[0x1555], chip.mem[0x0AAA]);
    for (uint32_t a = 0; a < chip.mem.size(); a++) {
        if (chip.mem[a] != 0xFF) {
            TEST_FAIL_MESSAGE(msg);
        }
    }
}

/* A part with no software erase (I_X2864A_ERASE) can answer with a reported failure.
 * A part with the software erase must succeed. A row with a blank_or_fails
 * cite gets erase_blank_or_fails(). */
static void strict_erase(const Fx28& fx) {
    if (fx.blank_or_fails) {
        erase_blank_or_fails(fx);
        return;
    }
    Eeprom28 chip(fx.spec);
    uint8_t rc = erase_part(chip, fx);
    DS_ASSERT_NO_VIOLATIONS(chip);
    if (!fx.spec.has_software_erase && rc == RESPONSE_CODE_ERROR) {
        return;
    }
    DS_ASSERT_OK(rc);
    for (uint32_t a = 0; a < chip.mem.size(); a++) {
        if (chip.mem[a] != 0xFF) {
            char msg[160];
            snprintf(msg, sizeof(msg), "%s: the erase reported success; byte 0x%05X is 0x%02X", fx.name, (unsigned)a,
                     chip.mem[a]);
            TEST_FAIL_MESSAGE(msg);
        }
    }
}

static void guard_erase(const Fx28& given, const char* issues, const char* keys) {
    const Repaired r(given);
    const Fx28& fx = r.fx;
    Eeprom28 chip(fx.spec);
    erase_part(chip, fx);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, keys);
}

/* SDP lock: SDP on at the end and no command byte written. */
static void strict_lock(const Fx28& fx) {
    Eeprom28 chip(fx.spec);
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    firestarter_handle_t h = command(chip, fx, CMD_SDP_LOCK);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    after_the_write_cycle(chip, fx.spec);
    TEST_ASSERT_TRUE_MESSAGE(chip.sdp_enabled, "SDP must be on");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x5A, chip.mem[0x5555 % fx.spec.size], "command data is not written");
}

static void strict_unlock(const Fx28& fx) {
    Eeprom28 chip(fx.spec);
    chip.sdp_enabled = true;
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    firestarter_handle_t h = command(chip, fx, CMD_SDP_UNLOCK);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    after_the_write_cycle(chip, fx.spec);
    TEST_ASSERT_FALSE_MESSAGE(chip.sdp_enabled, "SDP must be off");
}

#define I_TDW "#298"        /* X28C256: the next page 5 us after the poll, tDW is 10 us */
#define K_TDW "t_dw"
#define I_NO_POLL "#299"    /* X2816A: no DATA polling, the poll reads the floating bus */
#define I_SWERASE I_X2864A_ERASE /* the 6-byte software erase on a part that has none */
#define R_SWERASE "the part has no AA/55/80/AA/55/10 software erase; the code bytes are data"

/* ------------------------------------------------------------------------
 * The read of each row. The part holds address_pattern(), the host reads
 * the whole row, and each byte must be the byte at its address (the Read
 * row of the truth table: /CE and /OE low, /WE high).
 * ---------------------------------------------------------------------- */

static ReadResult read_row(Eeprom28& chip, const Eeprom28Spec& spec, const HostRow& row) {
    attach(&chip, wiring(spec, row), row.pins);
    firestarter_handle_t h = make_handle(PROTO_EEPROM_PARALLEL, CMD_READ, row.pins, row.size, row.bus, DB_FLAGS_ERASABLE);
    return read_seeded(chip.mem, &h);
}

static void strict_read(const Eeprom28Spec& spec, const HostRow& row) {
    Eeprom28 chip(spec);
    const ReadResult r = read_row(chip, spec, row);
    DS_ASSERT_NO_VIOLATIONS(chip);
    assert_read_matches(r, row.size, read_cite(spec));
}

/* Guard: the read breaks only the tracked rules. The strict test checks the
 * data. */
static void guard_read(const Eeprom28Spec& spec, const HostRow& row, const char* issues, const char* tracked) {
    Eeprom28 chip(spec);
    read_row(chip, spec, row);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, tracked);
}

#define R_PUR "VCC rises with the first address of the command, and the first read comes before tPUR"

/* ------------------------------------------------------------------------
 * The part table. Each part gets one test of each operation that it has,
 * test_<part>_<operation>:
 *
 *   write          strict_write: 256 bytes at the top of the part
 *   erase          strict_erase: the 6-byte software chip erase
 *   sdp_lock       strict_lock: SDP on, no command byte written
 *   sdp_unlock     strict_unlock: SDP off
 *   read           strict_read: the whole row, each byte at its address
 *   pin_map_matches_the_datasheet
 *                  the row puts each pin where the DIP drawing of the
 *                  datasheet (Eeprom28Spec::pinout) has it
 *
 * Only a part with a fixture (page size and flags of its row) has the write
 * and erase operations. A part with an erase fixture has only the erase.
 * Only a fixture part with SDP has sdp_lock and sdp_unlock.
 *
 * A part operation that the firmware does not do as the datasheet shows is
 * in kEe28Known. That operation is a known failure, and it gets a guard
 * (_breaks_only_tracked_rules) that runs in every CI.
 * ---------------------------------------------------------------------- */

enum Ee28Op { OP_WRITE, OP_ERASE, OP_SDP_LOCK, OP_SDP_UNLOCK, OP_READ, OP_PIN_MAP, OP_COUNT };
static const char* const kEe28OpName[OP_COUNT] = {"write", "erase", "sdp_lock", "sdp_unlock", "read",
                                                  "pin_map_matches_the_datasheet"};

struct Ee28FwPart {
    const char* name; /* the part in the test name */
    const Eeprom28Spec& (*spec)();
    const HostRow* row; /* the part's database row (_shared/host_pin_maps.h) */
    uint16_t page;      /* the row page size (0: no fixture, only read and pin map) */
    uint16_t flags;     /* FLAG_SKIP_SDP_UNLOCK for a row with no SDP */
    bool erase_only;    /* the fixture gives the part only the erase */
    /* Not null: the part has no software command decoder, and its erase must
     * leave the part blank or fail (erase_blank_or_fails). The datasheet cite
     * of the failure message. */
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
    {"x2864a", x2864a, &HOST_X2864A, ERASE_BLANK_OR_FAILS(16, 0, "X2864A.pdf p.7: no software chip erase")},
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

/* The guard of a known failure. */
enum Ee28Guard {
    GUARD_NO_POWER_UP,    /* the strict test on the part with no power-up time (Repaired) */
    GUARD_WRITE,          /* guard_write */
    GUARD_WRITE_MAY_FAIL, /* guard_write_may_fail */
    GUARD_ERASE,          /* guard_erase */
    GUARD_READ,           /* guard_read */
};

#define ALL_SHIELDS (DS_REV01 | DS_REV2)

struct Ee28Known {
    const char* name;
    Ee28Op op;
    unsigned shields;         /* the shields on which the test is a known failure */
    const char* issues;       /* the issues of the known failure */
    const char* reason;
    Ee28Guard guard;
    const char* guard_issues; /* the issues that the guard tracks */
    const char* keys;         /* the rule keys the guard issues track ("": the defect is not a rule of the model) */
};

/* On Rev 2.x a scenario with I_PWR is a known failure (a write before tPUW).
 * Its guard runs the same scenario on the part with no power-up time, with
 * every assertion. So the guard shows that the firmware does everything else
 * correctly. */
static const Ee28Known kEe28Known[] = {
    {"cat28c256", OP_WRITE, DS_REV2, I_PWR, R_PWR, GUARD_NO_POWER_UP, "", ""},
    {"x28c256", OP_WRITE, ALL_SHIELDS, I_TDW DS_ON_REV2(I_PWR),
     "the next page load starts 5 us after the poll that found the end of the cycle", GUARD_WRITE, I_TDW, K_TDW},
    {"at28c16", OP_WRITE, DS_REV2, I_PWR, R_PWR, GUARD_NO_POWER_UP, "", ""},
    {"x2816a", OP_WRITE, ALL_SHIELDS, I_NO_POLL, "the DQ7 poll reads the floating bus (FFh) during the cycle",
     GUARD_WRITE_MAY_FAIL, I_NO_POLL, ""},
    {"at28c17", OP_WRITE, DS_REV2, I_PWR, R_PWR, GUARD_NO_POWER_UP, "", ""},
    {"at28c64", OP_WRITE, DS_REV2, I_PWR, R_PWR, GUARD_NO_POWER_UP, "", ""},
    /* The erase: AT28C_Software_Chip_Erase.pdf p.1 on the AT28C010 and AT28C040.
     * The other parts have no software erase (I_X2864A_ERASE). */
    {"x2864a", OP_ERASE, ALL_SHIELDS, I_X2864A_ERASE, "X2864A has no software erase", GUARD_ERASE, I_X2864A_ERASE,
     K_X2864A_ERASE},
    {"cat28c256", OP_ERASE, ALL_SHIELDS, I_SWERASE DS_ON_REV2(I_PWR), R_SWERASE, GUARD_ERASE, I_SWERASE, ""},
    {"x28c256", OP_ERASE, ALL_SHIELDS, I_SWERASE DS_ON_REV2(I_PWR), R_SWERASE, GUARD_ERASE, I_SWERASE, "page_leave"},
    {"28c16a", OP_ERASE, ALL_SHIELDS, I_SWERASE, R_SWERASE, GUARD_ERASE, I_SWERASE, "t_wc_write"},
    {"at28c16", OP_ERASE, ALL_SHIELDS, I_SWERASE DS_ON_REV2(I_PWR), R_SWERASE, GUARD_ERASE, I_SWERASE, "t_wc_write"},
    {"x2816a", OP_ERASE, ALL_SHIELDS, I_SWERASE, R_SWERASE, GUARD_ERASE, I_SWERASE, "t_wc_write"},
    {"at28c17", OP_ERASE, ALL_SHIELDS, I_SWERASE DS_ON_REV2(I_PWR), R_SWERASE, GUARD_ERASE, I_SWERASE, "t_wc_write"},
    {"at28c64", OP_ERASE, ALL_SHIELDS, I_SWERASE DS_ON_REV2(I_PWR), R_SWERASE, GUARD_ERASE, I_SWERASE, "t_wc_write"},
    {"cat28c256", OP_SDP_LOCK, DS_REV2, I_PWR, R_PWR, GUARD_NO_POWER_UP, "", ""},
    {"x28c256", OP_SDP_LOCK, DS_REV2, I_PWR, R_PWR, GUARD_NO_POWER_UP, "", ""},
    {"cat28c256", OP_SDP_UNLOCK, DS_REV2, I_PWR, R_PWR, GUARD_NO_POWER_UP, "", ""},
    {"x28c256", OP_SDP_UNLOCK, DS_REV2, I_PWR, R_PWR, GUARD_NO_POWER_UP, "", ""},
    {"x28c256", OP_READ, DS_REV2, I_PWR, R_PUR, GUARD_READ, I_PWR, "tPUR"},
};

#undef ALL_SHIELDS

static const Ee28FwPart* g_part;
static Ee28Op g_op;
static const Ee28Known* g_known;

static const Ee28Known* known_failure(const char* name, Ee28Op op) {
    for (const Ee28Known& k : kEe28Known) {
        if (strcmp(k.name, name) == 0 && k.op == op) {
            return &k;
        }
    }
    return nullptr;
}

/* The shared operation tests (_shared/ds_shared.h): the groups that
 * scripts/ds_shared_groups.py found in the trace run. */
static const std::vector<ds::SharedGroup> kShared = {
    {"read", "at28c256", {"cat28c256"}},
    {"read", "at28c64b", {"cat28c64b", "x2864a", "at28c64"}},
    {"read", "28c16a", {"at28c16", "x2816a"}},
    {"erase", "28c16a", {"x2816a"}},
    {"sdp_lock", "cat28c256", {"x28c256"}},
    {"sdp_unlock", "cat28c256", {"x28c256"}},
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

/* The fixture of a part of the table. */
static Fx28 fx_of(const Ee28FwPart& p) {
    return Fx28{p.spec().part, p.spec(), *p.row, p.page, p.flags, p.blank_or_fails};
}

/* All that the operation test sends to the firmware or attaches, and the
 * known failure entry. */
static std::string share_key(const Ee28FwPart& p, Ee28Op op) {
    const Eeprom28Spec& s = p.spec();
    const Ee28Known* k = known_failure(p.name, op);
    ds::ShareKey key;
    key.row(*p.row).add(ds::wiring(s, *p.row)).add((uint64_t)op);
    if (op == OP_WRITE || op == OP_ERASE || op == OP_SDP_LOCK || op == OP_SDP_UNLOCK) {
        key.add((uint64_t)s.size).add((uint64_t)p.page).add((uint64_t)p.flags);
    }
    if (op == OP_WRITE) key.add((uint64_t)s.has_sdp); /* the SDP state at the start of the write */
    if (op == OP_ERASE) key.add(p.blank_or_fails);    /* the erase rule of the part */
    key.add(k ? k->issues : "").add(k ? k->guard_issues : "").add(k ? k->keys : "");
    key.add((uint64_t)(k ? k->guard : 0)).add((uint64_t)(k ? k->shields : 0));
    return key.bytes();
}

/* Each part of the groups has the operation in the part table. */
static void test_shared_groups_name_part_operations(void) {
    ds::assert_groups_name_parts(kShared, [](const char* name, const char* op) {
        const Ee28FwPart* p = find_part(name);
        return p && op_of(op) >= 0 && has_op(*p, op_of(op));
    });
}

/* The strict test of a fixture operation. */
static void strict_fx(const Fx28& fx, Ee28Op op) {
    switch (op) {
        case OP_WRITE: strict_write(fx); break;
        case OP_ERASE: strict_erase(fx); break;
        case OP_SDP_LOCK: strict_lock(fx); break;
        case OP_SDP_UNLOCK: strict_unlock(fx); break;
        default: TEST_FAIL_MESSAGE("not a fixture operation"); break;
    }
}

/* The test of one part operation: the datasheet result. */
static void test_part_op(void) {
    if (g_known && ((g_known->shields >> ds::kBuildShield) & 1u) && !(DS_KNOWN_FAILURES)) {
        static char msg[320];
        snprintf(msg, sizeof(msg), "known datasheet divergence (henols/firestarter %s): %s (run " DS_STRICT_RUN ")",
                 g_known->issues, g_known->reason);
        TEST_IGNORE_MESSAGE(msg);
    }
    if (const ds::SharedGroup* g = ds::shared_lead(kShared, g_part->name, kEe28OpName[g_op])) {
        ds::assert_shared(*g, [](const char* name) { return share_key(*find_part(name), g_op); });
    }
    switch (g_op) {
        case OP_READ: strict_read(g_part->spec(), *g_part->row); break;
        case OP_PIN_MAP: assert_pin_map(g_part->spec(), *g_part->row); break;
        default: strict_fx(fx_of(*g_part), g_op); break;
    }
}

/* The guard of a known failure: every firmware violation is one that the
 * issues track, or the strict test on the part with no power-up time. */
static void test_part_op_guard(void) {
    const Fx28 fx = fx_of(*g_part);
    switch (g_known->guard) {
        case GUARD_NO_POWER_UP: {
            const Repaired r(fx);
            strict_fx(r.fx, g_op);
            break;
        }
        case GUARD_WRITE: guard_write(fx, g_known->guard_issues, g_known->keys); break;
        case GUARD_WRITE_MAY_FAIL: guard_write_may_fail(fx, g_known->guard_issues, g_known->keys); break;
        case GUARD_ERASE: guard_erase(fx, g_known->guard_issues, g_known->keys); break;
        case GUARD_READ: guard_read(g_part->spec(), *g_part->row, g_known->guard_issues, g_known->keys); break;
    }
}

static void run_part_tests(void) {
    static std::deque<std::string> names; /* Unity keeps the name pointers: a deque does not move them */
    RUN_TEST(test_shared_groups_name_part_operations);
    for (const Ee28FwPart& p : kEe28Parts) {
        for (int op = 0; op < OP_COUNT; op++) {
            if (!has_op(p, op)) {
                continue;
            }
            /* A member of a shared group has no test of its own. The trace
             * run (DS_TRACE) runs every part, to find the groups. */
            if (!DS_TRACE && ds::shared_member(kShared, p.name, kEe28OpName[op])) {
                continue;
            }
            g_part = &p;
            g_op = (Ee28Op)op;
            g_known = known_failure(p.name, g_op);
            names.push_back(std::string("test_") + p.name + "_" + kEe28OpName[op]);
            if (DS_TRACE) ds::trace_part_op(p.name, kEe28OpName[op], share_key(p, g_op));
            ds::run_test(test_part_op, names.back().c_str(), __LINE__);
            if (g_known) {
                names.push_back(std::string("test_") + p.name + "_" + kEe28OpName[op] + "_breaks_only_tracked_rules");
                ds::run_test(test_part_op_guard, names.back().c_str(), __LINE__);
            }
        }
    }
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv)) return r;
    UNITY_BEGIN();
    RUN_TEST(test_at28c256_write_with_sdp_on_writes_two_pages);
    RUN_TEST(test_at28c256_write_with_sdp_on_writes_two_pages_breaks_only_tracked_rules);
    RUN_TEST(test_at28c256_unaligned_write_keeps_each_load_in_one_page);
    RUN_TEST(test_at28c256_unaligned_write_keeps_each_load_in_one_page_breaks_only_tracked_rules);
    RUN_TEST(test_at28c256_write_of_two_host_blocks_at_the_top_of_the_part);
    RUN_TEST(test_at28c256_write_of_two_host_blocks_at_the_top_of_the_part_breaks_only_tracked_rules);
    RUN_TEST(test_at28c64b_write_with_sdp_on_and_13_address_bits);
    RUN_TEST(test_at28c64b_write_with_sdp_on_and_13_address_bits_breaks_only_tracked_rules);
    RUN_TEST(test_cat28c64b_write_with_32_byte_pages);
    RUN_TEST(test_cat28c64b_write_with_32_byte_pages_breaks_only_tracked_rules);
    RUN_TEST(test_x2864a_write_with_16_byte_pages);
    RUN_TEST(test_at28c256_software_chip_erase);
    RUN_TEST(test_at28c256_software_chip_erase_breaks_only_tracked_rules);
    RUN_TEST(test_at28c256_sdp_lock_enables_protection);
    RUN_TEST(test_at28c256_sdp_lock_enables_protection_breaks_only_tracked_rules);
    RUN_TEST(test_at28c256_sdp_unlock_disables_protection);
    RUN_TEST(test_at28c256_sdp_unlock_disables_protection_breaks_only_tracked_rules);
    RUN_TEST(test_at28c256_byte_that_does_not_store_fails_the_write);
    RUN_TEST(test_at28c256_write_cycle_that_never_ends_fails_the_write);
    run_part_tests();
    return UNITY_END();
}
