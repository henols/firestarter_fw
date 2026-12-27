/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Protocol 0x0D (configure_eeprom28c) against datasheet models of the Atmel
 * AT28C256 and AT28C64B, the Catalyst CAT28C64B and the Xicor X2864A
 * (_shared/ds_models/eeprom28c.h names every source page). The parts of
 * Memory_Datasheets folders 05, 06, 31-33, 44 and 48 (CAT28C256, X28C256, AT28C010,
 * AT28C040, 28C16A, 28C16AF, AT28C16, AT28C16E, X2816A, AT28C17, AT28C17E,
 * AT28C64, AT28C64E, AT28C256F, 28C04A, 28C04AF, AT28C04, AT28C04F, XL2804A,
 * UPD28C04, X2804A, CAT28C512, WE128K8, WE256K8, WE512K8, 28C64A, 28C64AF,
 * AT28HC64B, AT28HC64BF, X28HC64, X2816B, X2816C)
 * run the write, erase and SDP operations through one part table. The X2864A
 * runs its erase through it. All parts run the read and the pin map test
 * through it.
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
 * row with a wrong pin map then gives wrong data. */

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
 * Chip Erase Mode" refers to this note. A part with no software erase can
 * answer with a reported failure; a reported success must leave every byte
 * FFh. A part with the software erase must succeed.
 * `cite`: the source of the data check (nullptr: the application note). */
static void op_erase(Eeprom28& chip, const Eeprom28Spec& spec, const Target& t, Expect e, const char* cite = nullptr) {
    if (!spec.has_software_erase) {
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
        const std::string on = spec.sdp_block_size ? std::string(spec.cite_sdp_blocks) + ": SDP must be on in every block"
                                                  : "AT28C256.pdf p.16 6.11 note 2: SDP must be on";
        TEST_ASSERT_TRUE_MESSAGE(chip.sdp_enabled.all(), on.c_str());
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
        const std::string off = spec.sdp_block_size ? std::string(spec.cite_sdp_blocks) + ": SDP must be off in every block"
                                                   : "AT28C256.pdf p.17 6.12 note 2: SDP must be off";
        TEST_ASSERT_FALSE_MESSAGE(chip.sdp_enabled.any(), off.c_str());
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
 * the test, not the switched VCC of a Rev 2.x shield. */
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
 * has no power-up time, for the same reason. */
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
 *
 * Only a part with a fixture (page size and flags of its row) has the write
 * and erase operations. A part with an erase fixture has only the erase.
 * Only a fixture part with SDP has sdp_lock and sdp_unlock.
 *
 * Each operation runs once for each chip group (_shared/ds_groups.json).
 * ---------------------------------------------------------------------- */

enum Ee28Op { OP_WRITE, OP_ERASE, OP_SDP_LOCK, OP_SDP_UNLOCK, OP_READ, OP_COUNT };
static const char* const kEe28OpName[OP_COUNT] = {"write", "erase", "sdp_lock", "sdp_unlock", "read"};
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
    /* X2816B.pdf p.1 Pin Configuration, the 16-byte page (p.7). p.2 Mode
     * Selection: no SDP, no software command decoder and no chip erase. */
    {"x2816b", x2816b, &HOST_X2816B, 16, FLAG_SKIP_SDP_UNLOCK, false,
     "X2816B.pdf p.2 Mode Selection: no chip erase. The firmware reported success"},
    /* X2816C.pdf p.1 Pin Configuration. p.3 Mode Selection: no chip erase. */
    {"x2816c", x2816c, &HOST_X2816C, 16, FLAG_SKIP_SDP_UNLOCK, false,
     "X2816C.pdf p.3 Mode Selection: no chip erase. The firmware reported success"},
    /* AT28C17.pdf p.1 Pin Configurations, PDIP: RDY/BUSY on pin 1. */
    {"at28c17", at28c17, &HOST_AT28C17, FIXTURE(1, FLAG_SKIP_SDP_UNLOCK)},
    /* AT28C64.pdf p.1 Pin Configurations, PDIP: RDY/BUSY on pin 1. */
    {"at28c64", at28c64, &HOST_AT28C64, FIXTURE(1, FLAG_SKIP_SDP_UNLOCK)},
    /* 28C04A.pdf p.1 Pin Configurations, DIP. p.6 2.6: no software chip erase;
     * the chip clear is OE at VH only, so the erase check takes this cite. */
    {"28c04a", mc28c04a, &HOST_28C04A, 1, FLAG_SKIP_SDP_UNLOCK, false, "28C04A.pdf p.6 2.6: no software chip erase"},
    {"28c04af", mc28c04af, &HOST_28C04AF, 1, FLAG_SKIP_SDP_UNLOCK, false, "28C04A.pdf p.6 2.6: no software chip erase"},
    /* AT28C04.pdf p.1 Pin Configurations, DIP. p.2: no software chip erase;
     * the chip clear is OE at 12 V only. The AT28C04E runs as the AT28C04F
     * (same tWC, p.5). */
    {"at28c04", at28c04, &HOST_AT28C04, 1, FLAG_SKIP_SDP_UNLOCK, false,
     "AT28C04.pdf p.2 Operating Modes: no software chip erase"},
    {"at28c04f", at28c04f, &HOST_AT28C04F, 1, FLAG_SKIP_SDP_UNLOCK, false,
     "AT28C04.pdf p.2 Operating Modes: no software chip erase"},
    /* XL2804A.pdf p.1 Pin Configuration, 24-pin PDIP. p.3 (3-7): no software
     * chip erase and no DATA polling. */
    {"xl2804a", xl2804a, &HOST_XL2804A, 1, FLAG_SKIP_SDP_UNLOCK, false,
     "XL2804A.pdf p.3 (3-7) Mode Selection: no software chip erase"},
    /* UPD28C04.pdf p.1 Pin Configurations, DIP. p.9: no software chip erase. */
    {"upd28c04", upd28c04, &HOST_UPD28C04, 1, FLAG_SKIP_SDP_UNLOCK, false, "UPD28C04.pdf p.9: no software chip erase"},
    /* X2804A.pdf p.1 Pin Configurations, DIP. p.2: no chip erase row. */
    {"x2804a", x2804a, &HOST_X2804A, 1, FLAG_SKIP_SDP_UNLOCK, false, "X2804A.pdf p.2: no chip erase row"},
    /* CAT28C512.pdf p.2 Pin Configuration, DIP: pin 2 is NC (the row's pin 2 is A16, not used on a 64 K part). */
    {"cat28c512", cat28c512, &HOST_CAT28C512, FIXTURE(128, 0)},
    /* 28C16A.pdf p.1 Package Types, DIP: the F option has the same package. */
    {"28c16af", mc28c16af, &HOST_28C16AF, FIXTURE(1, FLAG_SKIP_SDP_UNLOCK)},
    {"28c17a", mc28c17a, &HOST_28C17A, FIXTURE(1, FLAG_SKIP_SDP_UNLOCK)},
    {"28c17af", mc28c17af, &HOST_28C17AF, FIXTURE(1, FLAG_SKIP_SDP_UNLOCK)},
    /* AT28C16.pdf p.1 Pin Configurations, PDIP: the E option has the same package. */
    {"at28c16e", at28c16e, &HOST_AT28C16E, FIXTURE(1, FLAG_SKIP_SDP_UNLOCK)},
    /* AT28C17.pdf p.1 Pin Configurations, PDIP: the E option has the same package. */
    {"at28c17e", at28c17e, &HOST_AT28C17E, FIXTURE(1, FLAG_SKIP_SDP_UNLOCK)},
    /* AT28C64.pdf p.1 Pin Configurations, PDIP: the E option has the same package. */
    {"at28c64e", at28c64e, &HOST_AT28C64E, FIXTURE(1, FLAG_SKIP_SDP_UNLOCK)},
    /* AT28C256.pdf p.4 Package Types, 28-Lead PDIP: the F option has the same package. */
    {"at28c256f", at28c256f, &HOST_AT28C256F, FIXTURE(64, 0)},
    /* WE256K8.pdf p.1-3 Pin Configurations, 32 pin DIP. p.10-11: SDP for each block. */
    {"we128k8", we128k8, &HOST_WE128K8, FIXTURE(64, 0)},
    {"we256k8", we256k8, &HOST_WE256K8, FIXTURE(64, 0)},
    {"we512k8", we512k8, &HOST_WE512K8, FIXTURE(128, 0)},
    /* 28C64A.pdf p.1 Package Types, DIP: RDY/BUSY on pin 1. The F option has
     * the same package. */
    {"28c64a", mc28c64a, &HOST_28C64A, FIXTURE(1, FLAG_SKIP_SDP_UNLOCK)},
    {"28c64af", mc28c64af, &HOST_28C64AF, FIXTURE(1, FLAG_SKIP_SDP_UNLOCK)},
    /* AT28HC64B.pdf p.4 Package Types, 28-lead SOIC (the datasheet has no
     * PDIP). The BF option has the same package. */
    {"at28hc64b", at28hc64b, &HOST_AT28HC64B, FIXTURE(64, 0)},
    {"at28hc64bf", at28hc64bf, &HOST_AT28HC64BF, FIXTURE(64, 0)},
    /* X28HC64.pdf p.1 Pin Configuration, 28 Ld PDIP. */
    {"x28hc64", x28hc64, &HOST_X28HC64, FIXTURE(64, 0)},
    /* AT28C64B.pdf p.2 2.1 28-lead PDIP. The database row of this name has
     * one-byte pages and no SDP option. */
    {"at28c64b_ns", at28c64b, &HOST_AT28C64B_NS, FIXTURE(1, FLAG_SKIP_SDP_UNLOCK)},
    /* X28C64.pdf p.1 Pin Configurations, Plastic DIP. */
    {"x28c64", x28c64, &HOST_X28C64, FIXTURE(64, 0)},
    /* X28256.pdf p.1 Pin Configurations, DIP. */
    {"x28256", x28256, &HOST_X28256, FIXTURE(64, 0)},
    /* X28C010.pdf p.1 Pinouts, CERDIP. The page: the row 128, the part 256. */
    {"x28c010", x28c010, &HOST_X28C010, FIXTURE(128, 0)},
    /* AT28HC16.pdf p.1 Pin Configurations, DIP. */
    {"at28hc16", at28hc16, &HOST_AT28HC16, FIXTURE(1, FLAG_SKIP_SDP_UNLOCK)},
    /* AT28HC64.pdf p.1 Pin Configurations, DIP. The page: the row 1, the part 32. */
    {"at28hc64", at28hc64, &HOST_AT28HC64, FIXTURE(1, FLAG_SKIP_SDP_UNLOCK)},
    /* AT28PC64.pdf p.1 Pin Configurations, DIP. */
    {"at28pc64", at28pc64, &HOST_AT28PC64, FIXTURE(32, FLAG_SKIP_SDP_UNLOCK)},
    /* AT28HC256L.pdf p.1 Pin Configurations, DIP. */
    {"at28hc256l", at28hc256l, &HOST_AT28HC256L, FIXTURE(64, 0)},
    /* AT28MC010.pdf p.1 Pin Configurations, 32-lead ceramic DIP module. */
    {"at28mc010", at28mc010, &HOST_AT28MC010, FIXTURE(64, 0)},
    /* CAT28C16A.pdf p.2 Pin Configuration, DIP. p.2 Mode Selection: no chip
     * erase, no SDP. */
    {"cat28c16a", cat28c16a, &HOST_CAT28C16A, 1, FLAG_SKIP_SDP_UNLOCK, false, "CAT28C16A.pdf p.2: no chip erase"},
    /* CAT28C17A.pdf p.2 Pin Configuration, DIP: RDY/BUSY on pin 1. */
    {"cat28c17a", cat28c17a, &HOST_CAT28C17A, 1, FLAG_SKIP_SDP_UNLOCK, false, "CAT28C17A.pdf p.2: no chip erase"},
    /* CAT28C64A.pdf p.2 Pin Configuration, DIP. */
    {"cat28c64a", cat28c64a, &HOST_CAT28C64A, 32, FLAG_SKIP_SDP_UNLOCK, false, "CAT28C64A.pdf p.2: no chip erase"},
    /* CAT28C65A.pdf p.2 Pin Configuration, DIP: RDY/BUSY on pin 1. */
    {"cat28c65", cat28c65, &HOST_CAT28C65, 32, FLAG_SKIP_SDP_UNLOCK, false, "CAT28C65A.pdf p.2: no chip erase"},
    /* CAT28C257.pdf p.2 Pin Configuration, DIP. The page: the row 64, the part
     * 128. p.4 Mode Selection: no chip erase. */
    {"cat28c257", cat28c257, &HOST_CAT28C257, 64, 0, false, "CAT28C257.pdf p.4: no chip erase"},
    /* CAT28C010.pdf p.2 Pin Configuration, DIP. p.4 Mode Selection: no chip
     * erase. */
    {"cat28c010", cat28c010, &HOST_CAT28C010, 128, 0, false, "CAT28C010.pdf p.4: no chip erase"},
    /* M28C64.pdf p.2 Figure 2A, DIP: RB on pin 1. p.6: the chip erase needs
     * G at VCC + 7 V. The part has no six-byte erase sequence. */
    {"m28c64", m28c64, &HOST_M28C64, 64, 0, false, "M28C64.pdf p.6: chip erase needs G at VCC + 7 V"},
    /* p.6: no chip erase on the M28C64-A. */
    {"m28c64a", m28c64a, &HOST_M28C64A, 64, 0, false, "M28C64.pdf p.6: no chip erase on the M28C64-A"},
    /* M28256.pdf p.2 Figure 2A, DIP. p.4 Table 3: no chip erase. */
    {"m28256", m28256, &HOST_M28256, 64, 0, false, "M28256.pdf p.4 Table 3: no chip erase"},
    /* M28010.pdf p.2 Figure 2A, DIP: pins 1 and 30 are DU. */
    {"m28010", m28010, &HOST_M28010, FIXTURE(128, 0)},
    /* KM28C64.pdf p.1 Pin Configuration, DIP (N.C. on pin 1). p.3 Mode
     * Selection: no chip erase, no SDP. */
    {"km28c64", km28c64, &HOST_KM28C64, 32, 0, false, "KM28C64.pdf p.3: no chip erase"},
    /* KM28C64A.pdf p.1 Pin Configuration, DIP: RDY/BUSY on pin 1 of the
     * KM28C65A. p.3 Mode Selection: no chip erase. */
    {"km28c64a", km28c64a, &HOST_KM28C64A, 64, 0, false, "KM28C64A.pdf p.3: no chip erase"},
    {"km28c65a", km28c65a, &HOST_KM28C65A, 64, 0, false, "KM28C64A.pdf p.3: no chip erase"},
    /* UPD28C64.pdf p.1 Pin Configuration, DIP (NC on pins 1 and 26). p.2,
     * p.5: the chip erase needs /OE at VIHH. No SDP. */
    {"upd28c64", upd28c64, &HOST_UPD28C64, 32, FLAG_SKIP_SDP_UNLOCK, false,
     "UPD28C64.pdf p.5: chip erase needs /OE at VIHH"},
    /* UPD28C256.pdf p.1 Pin Configuration, DIP. */
    {"upd28c256", upd28c256, &HOST_UPD28C256, FIXTURE(64, 0)},
    /* HN58C256A.pdf p.3 Pin Arrangement, HN58C256AP. p.4 Mode Selection: no
     * chip erase. */
    {"hn58c256ap", hn58c256a, &HOST_HN58C256AP, 64, 0, false, "HN58C256A.pdf p.4: no chip erase"},
    {"wme128k8", wme128k8, &HOST_WME128K8, 128, 0, false, "WME128K8.pdf p.2: no chip erase"},
};

#undef FIXTURE
#undef NO_FIXTURE
#undef ERASE_BLANK_OR_FAILS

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

/* The test of one part operation. */
static void part_test(const Ee28FwPart& p, int op) {
    const Eeprom28Spec& spec = p.spec();
    Eeprom28 chip(spec);
    const Target t = row(spec, *p.row, p.page, p.flags);
    const Expect e;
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
    run_part_table(kEe28Parts, kEe28OpName, OP_COUNT, has_op, part_test, __LINE__);
}

/* A scenario on its part, in the group of the host row `row` and the
 * operation `op`. */
static void run_scenario(const char* name, void (*scenario)(const Eeprom28Spec& spec), const Eeprom28Spec& (*spec)(),
                         const HostRow& row, const char* op, int line) {
    run_named(std::string("test_") + name, row, op, [scenario, spec]() { scenario(spec()); }, line);
}

static void run_scenarios(void) {
    run_scenario("at28c256_write_with_sdp_on_writes_two_pages", write_with_sdp_on_writes_two_pages,
                 at28c256, HOST_AT28C256, "write", __LINE__);
    run_scenario("at28c256_unaligned_write_keeps_each_load_in_one_page", unaligned_write_keeps_each_load_in_one_page, at28c256, HOST_AT28C256, "write", __LINE__);
    run_scenario("at28c256_write_of_two_host_blocks_at_the_top_of_the_part", write_of_two_host_blocks_at_the_top_of_the_part, at28c256, HOST_AT28C256, "write", __LINE__);
    run_scenario("at28c64b_write_with_sdp_on_and_13_address_bits", write_with_sdp_on_and_13_address_bits,
                 at28c64b, HOST_AT28C64B, "write", __LINE__);
    run_scenario("cat28c64b_write_with_32_byte_pages", write_with_32_byte_pages, cat28c64b, HOST_CAT28C64B, "write", __LINE__);
    RUN_GROUP_TEST(test_x2864a_write_with_16_byte_pages, HOST_X2864A, "write");
    run_scenario("at28c256_software_chip_erase", software_chip_erase, at28c256, HOST_AT28C256, "erase", __LINE__);
    run_scenario("at28c256_sdp_lock_enables_protection", sdp_lock_enables_protection, at28c256, HOST_AT28C256, "sdp_lock", __LINE__);
    run_scenario("at28c256_sdp_unlock_disables_protection", sdp_unlock_disables_protection, at28c256, HOST_AT28C256, "sdp_unlock",
                 __LINE__);
    RUN_GROUP_TEST(test_at28c256_byte_that_does_not_store_fails_the_write, HOST_AT28C256, "write");
    RUN_GROUP_TEST(test_at28c256_write_cycle_that_never_ends_fails_the_write, HOST_AT28C256, "write");
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv, ds::FIRMWARE_SUITE)) return r;
    UNITY_BEGIN();
    run_scenarios();
    run_part_tests();
    report_untested_groups();
    return ds::end_tests();
}
