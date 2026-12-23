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
 * and SDP operations through one table of fixtures (Fx28).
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

/* X2864A.pdf p. 7: the part has no software command decoder and no software
 * chip erase ("Mass chip program and erase modes ... Additional information
 * is available from Xicor"). An erase command must either leave the part
 * blank or fail. It must not report success and leave the old data, or write
 * the command bytes into the array. */
void test_x2864a_erase_leaves_the_part_blank_or_fails(void) {
    DS_KNOWN_FAILURE(I_X2864A_ERASE, "X2864A has no software erase");
    Eeprom28 chip(X2864A);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, X2864A, HOST_X2864A, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    TEST_ASSERT_FALSE_MESSAGE(chip.has("stray_hv"), chip.text_of("stray_hv").c_str());
    if (rc == RESPONSE_CODE_ERROR) {
        return;
    }
    char msg[200];
    snprintf(msg, sizeof(msg),
             "X2864A.pdf p.7: no software chip erase. The firmware reported success; 0x0000=0x%02X 0x1555=0x%02X "
             "0x0AAA=0x%02X",
             chip.mem[0], chip.mem[0x1555], chip.mem[0x0AAA]);
    for (uint32_t a = 0; a < chip.mem.size(); a++) {
        if (chip.mem[a] != 0xFF) {
            TEST_FAIL_MESSAGE(msg);
        }
    }
}

/* Guard of I_X2864A_ERASE: the erase of the X2864A breaks no datasheet rule other than
 * the result (the part has no command decoder, so the code bytes are data). */
void test_x2864a_erase_breaks_only_tracked_rules(void) {
    Eeprom28 chip(X2864A);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, X2864A, HOST_X2864A, CMD_ERASE);
    run(&h, 0, nullptr, 0);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_X2864A_ERASE, K_X2864A_ERASE);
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
};

/* The row of each fixture (_shared/host_pin_maps.h). */
static const Fx28 CAT28C256_FX = {"CAT28C256", cat28c256(), HOST_CAT28C256, 64, 0};
static const Fx28 X28C256_FX = {"X28C256", x28c256(), HOST_X28C256, 64, 0};
static const Fx28 AT28C010_FX = {"AT28C010", at28c010(), HOST_AT28C010, 128, 0};
/* AT28C040 page: the row 128, the part 256. */
static const Fx28 AT28C040_FX = {"AT28C040", at28c040(), HOST_AT28C040, 128, 0};
static const Fx28 MC28C16A_FX = {"28C16A", mc28c16a(), HOST_28C16A, 1, FLAG_SKIP_SDP_UNLOCK};
static const Fx28 AT28C16_FX = {"AT28C16", at28c16(), HOST_AT28C16, 1, FLAG_SKIP_SDP_UNLOCK};
static const Fx28 X2816A_FX = {"X2816A", x2816a(), HOST_X2816A, 1, FLAG_SKIP_SDP_UNLOCK};
static const Fx28 AT28C17_FX = {"AT28C17", at28c17(), HOST_AT28C17, 1, FLAG_SKIP_SDP_UNLOCK};
static const Fx28 AT28C64_FX = {"AT28C64", at28c64(), HOST_AT28C64, 1, FLAG_SKIP_SDP_UNLOCK};

/* The fixture of a guard: the part has no power-up time (I_PWR). On a Rev 0/1
 * shield VCC is on from the start, so the change has no effect. */
struct Repaired {
    Eeprom28Spec spec;
    Fx28 fx;
    explicit Repaired(const Fx28& f) : spec(no_power_up(f.spec)), fx{f.name, spec, f.row, f.page, f.flags} {}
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

/* The erase of a part: every byte FFh and no rule broken. */
static uint8_t erase_part(Eeprom28& chip, const Fx28& fx) {
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, fx, CMD_ERASE);
    return run(&h, 0, nullptr, 0);
}

/* A part with no software erase (I_X2864A_ERASE) can answer with a reported failure.
 * A part with the software erase must succeed. */
static void strict_erase(const Fx28& fx) {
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

/* A strict test that is a known failure on Rev 2.x only (I_PWR), and its
 * guard: the strict assertions on the repaired fixture. */
#define REV2_TESTS(id, strict, FX, issues, reason)                        \
    void test_##id(void) {                                                \
        DS_KNOWN_FAILURE_ON(DS_REV2, issues, reason);                     \
        strict(FX);                                                       \
    }                                                                     \
    void test_##id##_breaks_only_tracked_rules(void) {                    \
        const Repaired r(FX);                                             \
        strict(r.fx);                                                     \
    }

REV2_TESTS(cat28c256_write, strict_write, CAT28C256_FX, I_PWR, R_PWR)
void test_x28c256_write(void) {
    DS_KNOWN_FAILURE(I_TDW DS_ON_REV2(I_PWR), "the next page load starts 5 us after the poll that found the end of the cycle");
    strict_write(X28C256_FX);
}
void test_x28c256_write_breaks_only_tracked_rules(void) {
    guard_write(X28C256_FX, I_TDW, K_TDW);
}
void test_at28c010_write(void) {
    strict_write(AT28C010_FX);
}
void test_at28c040_write(void) {
    strict_write(AT28C040_FX);
}
void test_28c16a_write(void) {
    strict_write(MC28C16A_FX);
}
REV2_TESTS(at28c16_write, strict_write, AT28C16_FX, I_PWR, R_PWR)
void test_x2816a_write(void) {
    DS_KNOWN_FAILURE(I_NO_POLL, "the DQ7 poll reads the floating bus (FFh) during the cycle");
    strict_write(X2816A_FX);
}
/* Guard of I_NO_POLL: no rule breaks. A write that passes must hold the data. */
void test_x2816a_write_breaks_only_tracked_rules(void) {
    const Repaired r(X2816A_FX);
    Eeprom28 chip(r.fx.spec);
    uint32_t start;
    uint8_t rc = write_top(chip, r.fx, &start);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_NO_POLL, "");
    if (rc != RESPONSE_CODE_ERROR) {
        assert_holds(chip.mem, start, 256);
    }
}
REV2_TESTS(at28c17_write, strict_write, AT28C17_FX, I_PWR, R_PWR)
REV2_TESTS(at28c64_write, strict_write, AT28C64_FX, I_PWR, R_PWR)

/* The erase: AT28C_Software_Chip_Erase.pdf p.1 on the AT28C010 and AT28C040.
 * The other parts have no software erase (I_X2864A_ERASE). */
void test_at28c010_erase(void) {
    strict_erase(AT28C010_FX);
}
void test_at28c040_erase(void) {
    strict_erase(AT28C040_FX);
}
#define SWERASE_TESTS(id, FX, keys, issues)                        \
    void test_##id##_erase(void) {                                 \
        DS_KNOWN_FAILURE(issues, R_SWERASE);                       \
        strict_erase(FX);                                          \
    }                                                              \
    void test_##id##_erase_breaks_only_tracked_rules(void) {       \
        guard_erase(FX, I_SWERASE, keys);                          \
    }
SWERASE_TESTS(cat28c256, CAT28C256_FX, "", I_SWERASE DS_ON_REV2(I_PWR))
SWERASE_TESTS(x28c256, X28C256_FX, "page_leave", I_SWERASE DS_ON_REV2(I_PWR))
SWERASE_TESTS(28c16a, MC28C16A_FX, "t_wc_write", I_SWERASE)
SWERASE_TESTS(at28c16, AT28C16_FX, "t_wc_write", I_SWERASE DS_ON_REV2(I_PWR))
SWERASE_TESTS(x2816a, X2816A_FX, "t_wc_write", I_SWERASE)
SWERASE_TESTS(at28c17, AT28C17_FX, "t_wc_write", I_SWERASE DS_ON_REV2(I_PWR))
SWERASE_TESTS(at28c64, AT28C64_FX, "t_wc_write", I_SWERASE DS_ON_REV2(I_PWR))

/* SDP lock and unlock of the SDP parts. */
REV2_TESTS(cat28c256_sdp_lock, strict_lock, CAT28C256_FX, I_PWR, R_PWR)
REV2_TESTS(x28c256_sdp_lock, strict_lock, X28C256_FX, I_PWR, R_PWR)
void test_at28c010_sdp_lock(void) {
    strict_lock(AT28C010_FX);
}
void test_at28c040_sdp_lock(void) {
    strict_lock(AT28C040_FX);
}
REV2_TESTS(cat28c256_sdp_unlock, strict_unlock, CAT28C256_FX, I_PWR, R_PWR)
REV2_TESTS(x28c256_sdp_unlock, strict_unlock, X28C256_FX, I_PWR, R_PWR)
void test_at28c010_sdp_unlock(void) {
    strict_unlock(AT28C010_FX);
}
void test_at28c040_sdp_unlock(void) {
    strict_unlock(AT28C040_FX);
}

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

/* AT28C256.pdf p.4 Package Types, 28-Lead PDIP. */
void test_at28c256_pin_map_matches_the_datasheet(void) {
    assert_pin_map(at28c256(), HOST_AT28C256);
}
void test_at28c256_read(void) {
    strict_read(at28c256(), HOST_AT28C256);
}
/* AT28C64B.pdf p.2 2.1, 28-lead PDIP. */
void test_at28c64b_pin_map_matches_the_datasheet(void) {
    assert_pin_map(at28c64b(), HOST_AT28C64B);
}
void test_at28c64b_read(void) {
    strict_read(at28c64b(), HOST_AT28C64B);
}
/* CAT28C64B.pdf p.2 Pin Configuration, DIP Package. */
void test_cat28c64b_pin_map_matches_the_datasheet(void) {
    assert_pin_map(cat28c64b(), HOST_CAT28C64B);
}
void test_cat28c64b_read(void) {
    strict_read(cat28c64b(), HOST_CAT28C64B);
}
/* X2864A.pdf p.1 Pin Configurations, DIP. */
void test_x2864a_pin_map_matches_the_datasheet(void) {
    assert_pin_map(x2864a(), HOST_X2864A);
}
void test_x2864a_read(void) {
    strict_read(x2864a(), HOST_X2864A);
}
/* CAT28C256.pdf p.2 Pin Configuration, DIP Package. */
void test_cat28c256_pin_map_matches_the_datasheet(void) {
    assert_pin_map(cat28c256(), HOST_CAT28C256);
}
void test_cat28c256_read(void) {
    strict_read(cat28c256(), HOST_CAT28C256);
}
/* X28C256.pdf p.1 Pin Configuration, Plastic DIP. */
void test_x28c256_pin_map_matches_the_datasheet(void) {
    assert_pin_map(x28c256(), HOST_X28C256);
}
void test_x28c256_read(void) {
    DS_KNOWN_FAILURE_ON(DS_REV2, I_PWR, R_PUR);
    strict_read(x28c256(), HOST_X28C256);
}
void test_x28c256_read_breaks_only_tracked_rules(void) {
    guard_read(x28c256(), HOST_X28C256, I_PWR, "tPUR");
}
/* AT28C010.pdf p.1 Pin Configurations, PDIP. */
void test_at28c010_pin_map_matches_the_datasheet(void) {
    assert_pin_map(at28c010(), HOST_AT28C010);
}
void test_at28c010_read(void) {
    strict_read(at28c010(), HOST_AT28C010);
}
/* AT28C040.pdf p.1 Pin Configurations, Side Braze (the datasheet
 * has no PDIP). */
void test_at28c040_pin_map_matches_the_datasheet(void) {
    assert_pin_map(at28c040(), HOST_AT28C040);
}
void test_at28c040_read(void) {
    strict_read(at28c040(), HOST_AT28C040);
}
/* 28C16A.pdf p.1 Package Types, DIP. */
void test_28c16a_pin_map_matches_the_datasheet(void) {
    assert_pin_map(mc28c16a(), HOST_28C16A);
}
void test_28c16a_read(void) {
    strict_read(mc28c16a(), HOST_28C16A);
}
/* AT28C16.pdf p.1 Pin Configurations, PDIP. */
void test_at28c16_pin_map_matches_the_datasheet(void) {
    assert_pin_map(at28c16(), HOST_AT28C16);
}
void test_at28c16_read(void) {
    strict_read(at28c16(), HOST_AT28C16);
}
/* X2816A.pdf p.1 Pin Configurations, DIP. */
void test_x2816a_pin_map_matches_the_datasheet(void) {
    assert_pin_map(x2816a(), HOST_X2816A);
}
void test_x2816a_read(void) {
    strict_read(x2816a(), HOST_X2816A);
}
/* AT28C17.pdf p.1 Pin Configurations, PDIP: RDY/BUSY on pin 1. */
void test_at28c17_pin_map_matches_the_datasheet(void) {
    assert_pin_map(at28c17(), HOST_AT28C17);
}
void test_at28c17_read(void) {
    strict_read(at28c17(), HOST_AT28C17);
}
/* AT28C64.pdf p.1 Pin Configurations, PDIP: RDY/BUSY on pin 1. */
void test_at28c64_pin_map_matches_the_datasheet(void) {
    assert_pin_map(at28c64(), HOST_AT28C64);
}
void test_at28c64_read(void) {
    strict_read(at28c64(), HOST_AT28C64);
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
    RUN_TEST(test_x2864a_erase_leaves_the_part_blank_or_fails);
    RUN_TEST(test_x2864a_erase_breaks_only_tracked_rules);
    RUN_TEST(test_at28c256_software_chip_erase);
    RUN_TEST(test_at28c256_software_chip_erase_breaks_only_tracked_rules);
    RUN_TEST(test_at28c256_sdp_lock_enables_protection);
    RUN_TEST(test_at28c256_sdp_lock_enables_protection_breaks_only_tracked_rules);
    RUN_TEST(test_at28c256_sdp_unlock_disables_protection);
    RUN_TEST(test_at28c256_sdp_unlock_disables_protection_breaks_only_tracked_rules);
    RUN_TEST(test_at28c256_byte_that_does_not_store_fails_the_write);
    RUN_TEST(test_at28c256_write_cycle_that_never_ends_fails_the_write);
    RUN_TEST(test_cat28c256_write);
    RUN_TEST(test_cat28c256_write_breaks_only_tracked_rules);
    RUN_TEST(test_x28c256_write);
    RUN_TEST(test_x28c256_write_breaks_only_tracked_rules);
    RUN_TEST(test_at28c010_write);
    RUN_TEST(test_at28c040_write);
    RUN_TEST(test_28c16a_write);
    RUN_TEST(test_at28c16_write);
    RUN_TEST(test_at28c16_write_breaks_only_tracked_rules);
    RUN_TEST(test_x2816a_write);
    RUN_TEST(test_x2816a_write_breaks_only_tracked_rules);
    RUN_TEST(test_at28c17_write);
    RUN_TEST(test_at28c17_write_breaks_only_tracked_rules);
    RUN_TEST(test_at28c64_write);
    RUN_TEST(test_at28c64_write_breaks_only_tracked_rules);
    RUN_TEST(test_at28c010_erase);
    RUN_TEST(test_at28c040_erase);
    RUN_TEST(test_cat28c256_erase);
    RUN_TEST(test_cat28c256_erase_breaks_only_tracked_rules);
    RUN_TEST(test_x28c256_erase);
    RUN_TEST(test_x28c256_erase_breaks_only_tracked_rules);
    RUN_TEST(test_28c16a_erase);
    RUN_TEST(test_28c16a_erase_breaks_only_tracked_rules);
    RUN_TEST(test_at28c16_erase);
    RUN_TEST(test_at28c16_erase_breaks_only_tracked_rules);
    RUN_TEST(test_x2816a_erase);
    RUN_TEST(test_x2816a_erase_breaks_only_tracked_rules);
    RUN_TEST(test_at28c17_erase);
    RUN_TEST(test_at28c17_erase_breaks_only_tracked_rules);
    RUN_TEST(test_at28c64_erase);
    RUN_TEST(test_at28c64_erase_breaks_only_tracked_rules);
    RUN_TEST(test_cat28c256_sdp_lock);
    RUN_TEST(test_cat28c256_sdp_lock_breaks_only_tracked_rules);
    RUN_TEST(test_x28c256_sdp_lock);
    RUN_TEST(test_x28c256_sdp_lock_breaks_only_tracked_rules);
    RUN_TEST(test_at28c010_sdp_lock);
    RUN_TEST(test_at28c040_sdp_lock);
    RUN_TEST(test_cat28c256_sdp_unlock);
    RUN_TEST(test_cat28c256_sdp_unlock_breaks_only_tracked_rules);
    RUN_TEST(test_x28c256_sdp_unlock);
    RUN_TEST(test_x28c256_sdp_unlock_breaks_only_tracked_rules);
    RUN_TEST(test_at28c010_sdp_unlock);
    RUN_TEST(test_at28c040_sdp_unlock);
    RUN_TEST(test_at28c256_pin_map_matches_the_datasheet);
    RUN_TEST(test_at28c256_read);
    RUN_TEST(test_at28c64b_pin_map_matches_the_datasheet);
    RUN_TEST(test_at28c64b_read);
    RUN_TEST(test_cat28c64b_pin_map_matches_the_datasheet);
    RUN_TEST(test_cat28c64b_read);
    RUN_TEST(test_x2864a_pin_map_matches_the_datasheet);
    RUN_TEST(test_x2864a_read);
    RUN_TEST(test_cat28c256_pin_map_matches_the_datasheet);
    RUN_TEST(test_cat28c256_read);
    RUN_TEST(test_x28c256_pin_map_matches_the_datasheet);
    RUN_TEST(test_x28c256_read);
    RUN_TEST(test_x28c256_read_breaks_only_tracked_rules);
    RUN_TEST(test_at28c010_pin_map_matches_the_datasheet);
    RUN_TEST(test_at28c010_read);
    RUN_TEST(test_at28c040_pin_map_matches_the_datasheet);
    RUN_TEST(test_at28c040_read);
    RUN_TEST(test_28c16a_pin_map_matches_the_datasheet);
    RUN_TEST(test_28c16a_read);
    RUN_TEST(test_at28c16_pin_map_matches_the_datasheet);
    RUN_TEST(test_at28c16_read);
    RUN_TEST(test_x2816a_pin_map_matches_the_datasheet);
    RUN_TEST(test_x2816a_read);
    RUN_TEST(test_at28c17_pin_map_matches_the_datasheet);
    RUN_TEST(test_at28c17_read);
    RUN_TEST(test_at28c64_pin_map_matches_the_datasheet);
    RUN_TEST(test_at28c64_read);
    return UNITY_END();
}
