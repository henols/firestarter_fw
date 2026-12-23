/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Protocol 0x10 (configure_flash_intel) against datasheet models of the
 * Intel 28F001BX-T (status-register algorithm) and the Intel 28F010
 * (Quick Pulse Programming and Quick Erase). _shared/ds_models/intel28f.h
 * names every source page.
 *
 * The chip database gives protocol 0x10 to 39 rows. P28F001BX-T and -B are
 * 28F001BX parts. Most of the others (AM28F010, P28F010, CAT28F010,
 * TMS28F010 and more) are 28F010-class parts with no write state machine:
 * they need the 28F010 algorithm.
 *
 * The parts of Memory_Datasheets/ folders 35 and 37 that have a row also
 * have tests here: fourteen 28F010-kind parts (intel28f_parts.h) and the
 * CAT28F001P-T and -B (28F001BX kind).
 *
 * Each test runs the real handler through the virtual socket and asserts what
 * the datasheet requires. Every voltage is correct: a pin is at LOGIC_LOW,
 * LOGIC_HIGH, VPP or VPE, and the latch bits select the level of the rail
 * (_shared/ds_socket.h). The clock checks only minimum times. A HARDWARE
 * rule is a warning: the test prints it and passes.
 */

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/intel28f_parts.h"
#include "../_shared/host_pin_maps.h"

using namespace ds;

/* The firmware gets the pin map of the row of the host database
 * (_shared/host_pin_maps.h). The model is wired to the socket as the DIP
 * drawing of its datasheet shows (the pinout of the spec, ds::wiring()): a
 * row with a wrong pin map gives wrong bytes. A spec with no DIP drawing is
 * wired with the row. The DIP32_28F001BX rows hold pin 30 (RP#, bus line
 * 20) high: 28F001BX.pdf p. 7. */

static const Wsm28FSpec& P28F001BX_T = p28f001bx_t();

static const QuickPulse28FSpec& P28F010 = p28f010();

/* Known failures (DATASHEET_TESTS.md). A guard runs the same command and
 * allows only the rules that the issue names. */
#define I_BLOCK_ERASE "#261"
#define K_BLOCK_ERASE "" /* the defect is the blocks that stay programmed */
#define I_ERASE_TIMEOUT "#262"
#define K_ERASE_TIMEOUT "command_while_busy" /* FFH after the timeout, while the WSM erases */
#define I_BOOT_BLOCK "#263" /* HARDWARE: VPP and VHH (VPE) at the same time */
#define I_28F010 "#264"
#define K_28F010_WRITE "erase_setup reserved_command"
#define K_28F010_ERASE "erase_setup"
#define K_28F010_ID ""
#define I_HN_VPP "#273" /* HN28F101: VPP switches with /WE low */
/* Protocol 0x10 writes and erases with the rail at VPE (the regulator on, no
 * drop bit). A write cycle of each 28F part needs VPPH (VPP). */
#define I_VPE "#311"
#define K_VPE "vpp_level"

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

/* Attaches the part as its datasheet shows and gives the command as the
 * host sends it for the database row `row`, with the database VPP of 12 V. */
template <class Part, class Spec>
static firestarter_handle_t command(Part& chip, const Spec& spec, const HostRow& row, uint8_t cmd) {
    attach(&chip, wiring(spec, row), row.pins);
    firestarter_handle_t h =
        make_handle(PROTO_FLASH_INTEL, cmd, row.pins, (uint32_t)chip.mem.size(), row.bus, DB_FLAGS_ERASABLE);
    h.vpp_mv = 12000;
    return h;
}

/* 28F001BX.pdf p. 14 Table 3 (40H + PD), p. 19 Figure 8: program, poll SR.7,
 * check SR.3 and SR.4, and return to read array (FFH) with VPP off. */
void test_28f001bx_write_programs_each_byte(void) {
    DS_KNOWN_FAILURE(I_VPE, "the write runs with the rail at VPE");
    Wsm28F chip(P28F001BX_T);
    firestarter_handle_t h = command(chip, P28F001BX_T, HOST_P28F001BX_T, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0x100, 256);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    assert_holds(chip.mem, 0x100, 256);
    TEST_ASSERT_TRUE_MESSAGE(chip.in_read_array_mode(), "28F001BX.pdf p.19 Figure 8: end in read array mode");
}

void test_28f001bx_write_breaks_only_tracked_rules(void) {
    Wsm28F chip(P28F001BX_T);
    firestarter_handle_t h = command(chip, P28F001BX_T, HOST_P28F001BX_T, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0x100, 256);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_VPE, K_VPE);
    TEST_ASSERT_TRUE_MESSAGE(chip.programs >= 1, "non-vacuity: a program reached the part");
    DS_ASSERT_OK(rc);
}

/* 28F001BX.pdf p. 14 "Intelligent Identifier Command": 90H, then 89H at
 * 00000H and 94H at 00001H; it works with VPP low. */
void test_28f001bx_check_chip_id(void) {
    Wsm28F chip(P28F001BX_T);
    firestarter_handle_t h = command(chip, P28F001BX_T, HOST_P28F001BX_T, CMD_CHECK_CHIP_ID);
    h.chip_id = 0x8994;
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
}

/* 28F001BX.pdf p. 15 4.5: "Erase is executed one block at a time", with an
 * address in the block (BA). p. 11 Figure 6: the -T part has four blocks;
 * p. 12 note 8: the boot block needs RP# or /OE at VHH. An erase of the
 * part must leave every block blank, or fail. */
void test_28f001bx_erase_leaves_the_part_blank(void) {
    DS_KNOWN_FAILURE(I_BLOCK_ERASE " " I_VPE, "only the block at address 0 is erased, with the rail at VPE");
    Wsm28F chip(P28F001BX_T);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, P28F001BX_T, HOST_P28F001BX_T, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_NO_VIOLATIONS(chip);
    if (rc == RESPONSE_CODE_ERROR) {
        return;
    }
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0x00000], "main block (28F001BX.pdf p.11 Figure 6)");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0x1C000], "28F001BX.pdf p.15: one block per erase; parameter block 1C000 is not erased");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0x1D000], "28F001BX.pdf p.15: one block per erase; parameter block 1D000 is not erased");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0x1E000], "28F001BX.pdf p.15: one block per erase; boot block 1E000 is not erased");
}

void test_28f001bx_erase_breaks_only_tracked_rules(void) {
    Wsm28F chip(P28F001BX_T);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, P28F001BX_T, HOST_P28F001BX_T, CMD_ERASE);
    run(&h, 0, nullptr, 0);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_BLOCK_ERASE " " I_VPE, K_BLOCK_ERASE " " K_VPE);
    TEST_ASSERT_TRUE_MESSAGE(chip.erases >= 1, "non-vacuity: an Erase Confirm reached the part");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0], "the main block is erased");
}

/* 28F001BX.pdf p. 32 10.7 "Erase and Programming Performance": main block
 * erase 20.9 s max. A part that erases within the maximum is a good part. */
void test_28f001bx_main_block_erase_that_takes_the_datasheet_maximum_succeeds(void) {
    DS_KNOWN_FAILURE(I_ERASE_TIMEOUT " " I_VPE, "erase timeout 15 s, max 20.9 s, with the rail at VPE");
    Wsm28FSpec slow = P28F001BX_T;
    slow.main_erase_us = 20900000ULL;
    Wsm28F chip(slow);
    memset(chip.mem.data(), 0x00, 0x100);
    firestarter_handle_t h = command(chip, slow, HOST_P28F001BX_T, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_NO_VIOLATIONS(chip);
    std::string msg = "28F001BX.pdf p.32: main block erase max 20.9 s; the firmware gave up first. " + ids_text();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, msg.c_str());
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
}

void test_28f001bx_slow_erase_breaks_only_tracked_rules(void) {
    static Wsm28FSpec slow = P28F001BX_T;
    slow.main_erase_us = 20900000ULL;
    Wsm28F chip(slow);
    firestarter_handle_t h = command(chip, slow, HOST_P28F001BX_T, CMD_ERASE);
    run(&h, 0, nullptr, 0);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_ERASE_TIMEOUT " " I_VPE, K_ERASE_TIMEOUT " " K_VPE);
    TEST_ASSERT_TRUE_MESSAGE(chip.erases >= 1, "non-vacuity: an Erase Confirm reached the part");
}

/* 28F001BX.pdf p. 12 Table 2 note 8: "Program or erase the boot block by
 * holding RP# at VHH or toggling OE# to VHH". p. 4 (revision -006): with RP#
 * at VIH a boot block program sets the program status bit. The program needs
 * VPP on the VPP pin and VHH (VPE) on /OE at the same time. The shield has
 * one rail and no route to RP#, so this is a HARDWARE warning. The firmware
 * must report the failed program (SR.4). */
void test_28f001bx_write_in_the_boot_block(void) {
    DS_KNOWN_FAILURE(I_VPE, "the write runs with the rail at VPE");
    Wsm28F chip(P28F001BX_T);
    firestarter_handle_t h = command(chip, P28F001BX_T, HOST_P28F001BX_T, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0x1E000, 16);
    DS_WARN_HARDWARE_LIMITS(chip, I_BOOT_BLOCK);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_TRUE_MESSAGE(chip.programs >= 1, "non-vacuity: a program in the boot block");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "28F001BX.pdf p.18: SR.4 must fail the write");
}

void test_28f001bx_boot_block_write_breaks_only_tracked_rules(void) {
    Wsm28F chip(P28F001BX_T);
    firestarter_handle_t h = command(chip, P28F001BX_T, HOST_P28F001BX_T, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0x1E000, 16);
    DS_WARN_HARDWARE_LIMITS(chip, I_BOOT_BLOCK);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_VPE, K_VPE);
    TEST_ASSERT_TRUE_MESSAGE(chip.programs >= 1, "non-vacuity: a program in the boot block");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "28F001BX.pdf p.18: SR.4 must fail the write");
}

/* 28F001BX.pdf p. 16 Table 4: SR.3 = 1, "VPP Low Detect; Operation Abort".
 * The write must fail. */
void test_28f001bx_vpp_low_status_fails_the_write(void) {
    Wsm28F chip(P28F001BX_T);
    chip.vpp_pin_open = true;
    firestarter_handle_t h = command(chip, P28F001BX_T, HOST_P28F001BX_T, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0, 4);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "28F001BX.pdf p.16 Table 4: SR.3 = VPP low");
}

/* 28F001BX.pdf p. 19 Figure 8: SR.4 = 1 is "Byte Program Error". */
void test_28f001bx_program_error_fails_the_write(void) {
    Wsm28F chip(P28F001BX_T);
    chip.failing_addresses.insert(2);
    firestarter_handle_t h = command(chip, P28F001BX_T, HOST_P28F001BX_T, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0, 8);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "28F001BX.pdf p.19 Figure 8: SR.4 = byte program error");
}

/* 28F010.pdf p. 11 Figure 5 "Quick Pulse Programming Algorithm": 40H, PA/PD,
 * wait tWHWH1 (10 us), C0H (Program Verify), wait tWHGL, read and compare,
 * up to 25 pulses; then 00H (read). The part has no status register. */
void test_28f010_write_with_quick_pulse_programming(void) {
    DS_KNOWN_FAILURE(I_28F010 " " I_VPE, "28F001BX algorithm used on a 28F010, with the rail at VPE");
    QuickPulse28F chip(P28F010);
    firestarter_handle_t h = command(chip, P28F010, HOST_P28F010, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0x100, 16);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, 0x100, 16, "28F010.pdf p.11 Figure 5: the byte must program");
}

void test_28f010_write_breaks_only_tracked_rules(void) {
    QuickPulse28F chip(P28F010);
    firestarter_handle_t h = command(chip, P28F010, HOST_P28F010, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0x100, 16);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_28F010 " " I_VPE, K_28F010_WRITE " " K_VPE);
    /* With the rail at VPE (I_VPE) the part ignores each command write
     * (vpp_level). At VPPH, the 28F001BX erase reaches the part (erase_setup). */
    TEST_ASSERT_TRUE_MESSAGE(chip.has("vpp_level") || chip.has("erase_setup"),
                             "non-vacuity: the 28F001BX erase reached the part");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
}

/* 28F010.pdf p. 12 Figure 6 "Quick Erase Algorithm": program every byte to
 * 00H, then 20H 20H, wait tWHWH2 (9.5 ms), A0H at the address to verify,
 * wait tWHGL, read FFH, up to 1000 pulses. p. 8 Table 3: the erase command is
 * 20H then 20H. */
void test_28f010_erase_with_quick_erase(void) {
    DS_KNOWN_FAILURE(I_28F010 " " I_VPE, "20H D0H sent with the rail at VPE, 28F010 needs 20H 20H at VPPH");
    QuickPulse28F chip(P28F010);
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    firestarter_handle_t h = command(chip, P28F010, HOST_P28F010, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0], "28F010.pdf p.12 Figure 6: the part must be erased");
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0x1FFFF]);
}

void test_28f010_erase_breaks_only_tracked_rules(void) {
    QuickPulse28F chip(P28F010);
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    firestarter_handle_t h = command(chip, P28F010, HOST_P28F010, CMD_ERASE);
    run(&h, 0, nullptr, 0);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_28F010 " " I_VPE, K_28F010_ERASE " " K_VPE);
    /* With the rail at VPE (I_VPE) the part ignores each command write
     * (vpp_level). At VPPH, 20H D0H reaches the part (erase_setup). */
    TEST_ASSERT_TRUE_MESSAGE(chip.has("vpp_level") || chip.has("erase_setup"),
                             "non-vacuity: 20H D0H reached the part");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x5A, chip.mem[0], "the part is not erased");
}

/* 28F010.pdf p. 8: "When low voltage is applied to the VPP pin, the contents
 * of the command register default to 00H, enabling read-only operations."
 * The 90H identifier command needs VPP high (or A9 at VID, p. 7 Table 2).
 * The ID must read 89H/B4H. */
void test_28f010_check_chip_id(void) {
    DS_KNOWN_FAILURE(I_28F010, "90H sent with VPP low");
    QuickPulse28F chip(P28F010);
    memset(chip.mem.data(), 0x00, 2);
    firestarter_handle_t h = command(chip, P28F010, HOST_P28F010, CMD_CHECK_CHIP_ID);
    h.chip_id = 0x89B4;
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_NO_VIOLATIONS(chip);
    std::string msg = "28F010.pdf p.8: with VPP low the 90H command is not decoded. " + ids_text();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, msg.c_str());
}

void test_28f010_check_chip_id_breaks_only_tracked_rules(void) {
    QuickPulse28F chip(P28F010);
    memset(chip.mem.data(), 0x00, 2);
    firestarter_handle_t h = command(chip, P28F010, HOST_P28F010, CMD_CHECK_CHIP_ID);
    h.chip_id = 0x89B4;
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_28F010, K_28F010_ID);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "non-vacuity: the array bytes do not match the ID");
}

/* ------------------------------------------------- 28F010-kind parts */

/* The tests of test_28f010_* for another 28F010-kind part: its own spec,
 * its own row (pin map), and its own rules (intel28f_parts.h). */
static void qp_write(const QuickPulse28FSpec& spec, const HostRow& row) {
    QuickPulse28F chip(spec);
    firestarter_handle_t h = command(chip, spec, row, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0x100, 16);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, 0x100, 16, spec.cite_program);
}

static void qp_write_guard(const QuickPulse28FSpec& spec, const HostRow& row, const char* issues, const char* keys) {
    QuickPulse28F chip(spec);
    firestarter_handle_t h = command(chip, spec, row, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0x100, 16);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, keys);
    /* With the rail at VPE (I_VPE) the part ignores each command write
     * (vpp_level). At VPPH, the 28F001BX erase reaches the part (erase_setup). */
    TEST_ASSERT_TRUE_MESSAGE(chip.has("vpp_level") || chip.has("erase_setup"),
                             "non-vacuity: the 28F001BX erase reached the part");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
}

static void qp_erase(const QuickPulse28FSpec& spec, const HostRow& row) {
    QuickPulse28F chip(spec);
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    firestarter_handle_t h = command(chip, spec, row, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0], spec.cite_erase);
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[spec.size - 1]);
}

static void qp_erase_guard(const QuickPulse28FSpec& spec, const HostRow& row, const char* issues, const char* keys) {
    QuickPulse28F chip(spec);
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    firestarter_handle_t h = command(chip, spec, row, CMD_ERASE);
    run(&h, 0, nullptr, 0);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, keys);
    /* With the rail at VPE (I_VPE) the part ignores each command write
     * (vpp_level). At VPPH, 20H D0H reaches the part (erase_setup). */
    TEST_ASSERT_TRUE_MESSAGE(chip.has("vpp_level") || chip.has("erase_setup"),
                             "non-vacuity: 20H D0H reached the part");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x5A, chip.mem[0], "the part is not erased");
}

static uint8_t qp_check_chip_id(QuickPulse28F& chip, const QuickPulse28FSpec& spec, const HostRow& row) {
    memset(chip.mem.data(), 0x00, 2);
    firestarter_handle_t h = command(chip, spec, row, CMD_CHECK_CHIP_ID);
    h.chip_id = (uint32_t)spec.manufacturer_id << 8 | spec.device_id;
    return run(&h, 0, nullptr, 0);
}

static void qp_id(const QuickPulse28FSpec& spec, const HostRow& row) {
    QuickPulse28F chip(spec);
    uint8_t rc = qp_check_chip_id(chip, spec, row);
    DS_ASSERT_NO_VIOLATIONS(chip);
    std::string msg = std::string(spec.cite_id) + ": with VPP low the 90H command is not decoded. " + ids_text();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, msg.c_str());
}

static void qp_id_guard(const QuickPulse28FSpec& spec, const HostRow& row, const char* issues) {
    QuickPulse28F chip(spec);
    uint8_t rc = qp_check_chip_id(chip, spec, row);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, K_28F010_ID);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "non-vacuity: the array bytes do not match the ID");
}

/* The six tests of one part: write, erase and chip ID against the
 * datasheet, each a known failure, and the guard of each. */
#define QP_PART_TESTS(name, spec, row, issues, k_write, k_erase)                                     \
    void test_##name##_write(void) {                                                              \
        DS_KNOWN_FAILURE(issues " " I_VPE, "28F001BX algorithm with the rail at VPE on a 28F010-kind part"); \
        qp_write(spec, row);                                                                           \
    }                                                                                             \
    void test_##name##_write_breaks_only_tracked_rules(void) {                                    \
        qp_write_guard(spec, row, issues " " I_VPE, k_write " " K_VPE);                           \
    }                                                                                             \
    void test_##name##_erase(void) {                                                              \
        DS_KNOWN_FAILURE(issues " " I_VPE, "20H D0H sent with the rail at VPE, the part needs 20H 20H"); \
        qp_erase(spec, row);                                                                           \
    }                                                                                             \
    void test_##name##_erase_breaks_only_tracked_rules(void) {                                    \
        qp_erase_guard(spec, row, issues " " I_VPE, k_erase " " K_VPE);                           \
    }                                                                                             \
    void test_##name##_check_chip_id(void) {                                                      \
        DS_KNOWN_FAILURE(I_28F010, "90H sent with VPP low");                                      \
        qp_id(spec, row);                                                                              \
    }                                                                                             \
    void test_##name##_check_chip_id_breaks_only_tracked_rules(void) { qp_id_guard(spec, row, I_28F010); }

/* Memory_Datasheets/37/M5M28F101AFP.pdf p.3: 50H is Auto Program on this part, not a reserved
 * code. Memory_Datasheets/37/HN28F101.pdf p.12 note 1: VPP switches with /WE low (I_HN_VPP). */
#define K_QP_ERASE K_28F010_ERASE
#define K_HN_WRITE "vpp_switch " K_28F010_WRITE
#define K_HN_ERASE "vpp_switch " K_28F010_ERASE

QP_PART_TESTS(p28f020, p28f020(), HOST_P28F020, I_28F010, K_28F010_WRITE, K_QP_ERASE)
QP_PART_TESTS(p28f256a, p28f256a(), HOST_P28F256A, I_28F010, K_28F010_WRITE, K_QP_ERASE)
QP_PART_TESTS(p28f512, p28f512(), HOST_P28F512, I_28F010, K_28F010_WRITE, K_QP_ERASE)
QP_PART_TESTS(am28f010, am28f010(), HOST_AM28F010, I_28F010, K_28F010_WRITE, K_QP_ERASE)
QP_PART_TESTS(am28f020, am28f020(), HOST_AM28F020, I_28F010, K_28F010_WRITE, K_QP_ERASE)
QP_PART_TESTS(am28f256, am28f256(), HOST_AM28F256, I_28F010, K_28F010_WRITE, K_QP_ERASE)
QP_PART_TESTS(am28f512, am28f512(), HOST_AM28F512, I_28F010, K_28F010_WRITE, K_QP_ERASE)
QP_PART_TESTS(is28f010, is28f010(), HOST_IS28F010, I_28F010, K_28F010_WRITE, K_QP_ERASE)
QP_PART_TESTS(tms28f010a, tms28f010a(), HOST_TMS28F010A, I_28F010, K_28F010_WRITE, K_QP_ERASE)
QP_PART_TESTS(mbm28f010, mbm28f010(), HOST_MBM28F010, I_28F010, K_28F010_WRITE, K_QP_ERASE)
QP_PART_TESTS(m28f101, m28f101(), HOST_M28F101, I_28F010, K_28F010_WRITE, K_QP_ERASE)
QP_PART_TESTS(m28f201, m28f201(), HOST_M28F201, I_28F010, K_28F010_WRITE, K_QP_ERASE)
QP_PART_TESTS(hn28f101, hn28f101(), HOST_HN28F101, I_28F010 " " I_HN_VPP, K_HN_WRITE, K_HN_ERASE)
QP_PART_TESTS(m5m28f101a, m5m28f101a(), HOST_M5M28F101A, I_28F010, "erase_setup", K_QP_ERASE)

/* ------------------------------------------------------- CAT28F001P */

/* Memory_Datasheets/37/CAT28F001P.pdf p.1: an Intel 28F001BX second source; p.2: pin 30 is RP# as
 * on the 28F001BX, on bus line 20. */
static const Wsm28FSpec& CAT_T = cat28f001p_t();
static const Wsm28FSpec& CAT_B = cat28f001p_b();

/* Memory_Datasheets/37/CAT28F001P.pdf p.7, p.11 Figure 4: 40H, PA/PD, poll SR.7. */
void test_cat28f001p_t_write_programs_each_byte(void) {
    DS_KNOWN_FAILURE(I_VPE, "the write runs with the rail at VPE");
    Wsm28F chip(CAT_T);
    firestarter_handle_t h = command(chip, CAT_T, HOST_CAT28F001P_T, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0x100, 256);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    assert_holds(chip.mem, 0x100, 256);
    TEST_ASSERT_TRUE_MESSAGE(chip.in_read_array_mode(), "Memory_Datasheets/37/CAT28F001P.pdf p.11: FFH at the end");
}

void test_cat28f001p_t_write_breaks_only_tracked_rules(void) {
    Wsm28F chip(CAT_T);
    firestarter_handle_t h = command(chip, CAT_T, HOST_CAT28F001P_T, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0x100, 256);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_VPE, K_VPE);
    TEST_ASSERT_TRUE_MESSAGE(chip.programs >= 1, "non-vacuity: a program reached the part");
    DS_ASSERT_OK(rc);
}

/* Memory_Datasheets/37/CAT28F001P.pdf p.7, p.8: 90H, then 31H at 0000H and 94H at 0001H. */
void test_cat28f001p_t_check_chip_id(void) {
    Wsm28F chip(CAT_T);
    firestarter_handle_t h = command(chip, CAT_T, HOST_CAT28F001P_T, CMD_CHECK_CHIP_ID);
    h.chip_id = 0x3194;
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
}

/* Memory_Datasheets/37/CAT28F001P.pdf p.9, p.12 Figure 5: an erase is one block at a time, with
 * an address in the block. The block map is the 28F001BX map
 * (intel28f_parts.h). An erase of the part must leave every block blank, or
 * fail. */
void test_cat28f001p_t_erase_leaves_the_part_blank(void) {
    DS_KNOWN_FAILURE(I_BLOCK_ERASE " " I_VPE, "only the block at address 0 is erased, with the rail at VPE");
    Wsm28F chip(CAT_T);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, CAT_T, HOST_CAT28F001P_T, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_NO_VIOLATIONS(chip);
    if (rc == RESPONSE_CODE_ERROR) {
        return;
    }
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0x00000], "main block");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0x1C000], "one block per erase; parameter block 1C000 is not erased");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0x1D000], "one block per erase; parameter block 1D000 is not erased");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0x1E000], "one block per erase; boot block 1E000 is not erased");
}

void test_cat28f001p_t_erase_breaks_only_tracked_rules(void) {
    Wsm28F chip(CAT_T);
    memset(chip.mem.data(), 0x00, chip.mem.size());
    firestarter_handle_t h = command(chip, CAT_T, HOST_CAT28F001P_T, CMD_ERASE);
    run(&h, 0, nullptr, 0);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_BLOCK_ERASE " " I_VPE, K_BLOCK_ERASE " " K_VPE);
    TEST_ASSERT_TRUE_MESSAGE(chip.erases >= 1, "non-vacuity: an Erase Confirm reached the part");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0], "the main block is erased");
}

/* CAT28F001P-B: the boot block is at the bottom (p.1), so 0x100 is in it.
 * p.10: a boot block write needs RP# or OE# at VHH. As the 28F001BX: a
 * HARDWARE warning, and the firmware must report the failed program. */
void test_cat28f001p_b_write_in_the_boot_block(void) {
    DS_KNOWN_FAILURE(I_VPE, "the write runs with the rail at VPE");
    Wsm28F chip(CAT_B);
    firestarter_handle_t h = command(chip, CAT_B, HOST_CAT28F001P_B, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0x100, 16);
    DS_WARN_HARDWARE_LIMITS(chip, I_BOOT_BLOCK);
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "SR.4 must fail the write");
}

void test_cat28f001p_b_boot_block_write_breaks_only_tracked_rules(void) {
    Wsm28F chip(CAT_B);
    firestarter_handle_t h = command(chip, CAT_B, HOST_CAT28F001P_B, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0x100, 16);
    DS_WARN_HARDWARE_LIMITS(chip, I_BOOT_BLOCK);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_VPE, K_VPE);
    /* The write starts with the erase of block 0, the boot block of the -B part. */
    TEST_ASSERT_TRUE_MESSAGE(chip.programs + chip.erases >= 1, "non-vacuity: an operation in the boot block");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "the write must fail");
}

/* -------------------------- protocol 0x10 parts with another algorithm */

/* The rows of these parts give protocol 0x10, but each part has its own
 * algorithm (auto28f.h, sst28sf.h). The tests run the algorithm of the
 * datasheet against the firmware, with the pin map of the row. */
#define I_AMD_EMBEDDED "#274"
#define I_MX_AUTO "#275"
#define K_MX_POLL "t_bal" /* the poll right after D0H */
#define I_SST28SF "#276"

static void auto_write(const Auto28FSpec& spec, const HostRow& row) {
    Auto28F chip(spec);
    firestarter_handle_t h = command(chip, spec, row, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0x100, 16);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, 0x100, 16, spec.cite_program);
}

static void auto_write_guard(const Auto28FSpec& spec, const HostRow& row, const char* issues, const char* keys) {
    Auto28F chip(spec);
    firestarter_handle_t h = command(chip, spec, row, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0x100, 16);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, keys);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
}

static void auto_erase(const Auto28FSpec& spec, const HostRow& row) {
    Auto28F chip(spec);
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    firestarter_handle_t h = command(chip, spec, row, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0], spec.cite_erase);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[spec.size - 1], spec.cite_erase);
}

static void auto_erase_guard(const Auto28FSpec& spec, const HostRow& row, const char* issues, const char* keys) {
    Auto28F chip(spec);
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    firestarter_handle_t h = command(chip, spec, row, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, keys);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
}

static uint8_t auto_check_chip_id(Auto28F& chip, const Auto28FSpec& spec, const HostRow& row) {
    memset(chip.mem.data(), 0x00, 2);
    firestarter_handle_t h = command(chip, spec, row, CMD_CHECK_CHIP_ID);
    h.chip_id = (uint32_t)spec.manufacturer_id << 8 | spec.device_id;
    return run(&h, 0, nullptr, 0);
}

static void auto_id(const Auto28FSpec& spec, const HostRow& row) {
    Auto28F chip(spec);
    uint8_t rc = auto_check_chip_id(chip, spec, row);
    DS_ASSERT_NO_VIOLATIONS(chip);
    std::string msg = std::string(spec.cite_cmd) + ": with VPP low the command register does not decode 90H. " + ids_text();
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, msg.c_str());
}

static void auto_id_guard(const Auto28FSpec& spec, const HostRow& row, const char* issues, const char* keys) {
    Auto28F chip(spec);
    uint8_t rc = auto_check_chip_id(chip, spec, row);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, keys);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "non-vacuity: the array bytes do not match the ID");
}

#define AUTO_PART_TESTS(name, spec, row, issues, k_write, k_erase, k_id)                                     \
    void test_##name##_write(void) {                                                                  \
        DS_KNOWN_FAILURE(issues " " I_VPE, "the 28F001BX algorithm with the rail at VPE on a part with its own algorithm"); \
        auto_write(spec, row);                                                                             \
    }                                                                                                 \
    void test_##name##_write_breaks_only_tracked_rules(void) {                                        \
        auto_write_guard(spec, row, issues " " I_VPE, k_write " " K_VPE);                             \
    }                                                                                                 \
    void test_##name##_erase(void) {                                                                  \
        DS_KNOWN_FAILURE(issues " " I_VPE, "20H D0H and a status register poll, with the rail at VPE"); \
        auto_erase(spec, row);                                                                             \
    }                                                                                                 \
    void test_##name##_erase_breaks_only_tracked_rules(void) {                                        \
        auto_erase_guard(spec, row, issues " " I_VPE, k_erase " " K_VPE);                             \
    }                                                                                                 \
    void test_##name##_check_chip_id(void) {                                                          \
        DS_KNOWN_FAILURE(issues, "90H sent with VPP low");                                            \
        auto_id(spec, row);                                                                                \
    }                                                                                                 \
    void test_##name##_check_chip_id_breaks_only_tracked_rules(void) { auto_id_guard(spec, row, issues, k_id); }

AUTO_PART_TESTS(am28f010a, am28f010a(), HOST_AM28F010A, I_AMD_EMBEDDED, "", "", "")
AUTO_PART_TESTS(am28f020a, am28f020a(), HOST_AM28F020A, I_AMD_EMBEDDED, "", "", "")
AUTO_PART_TESTS(mx28f1000p, mx28f1000p(), HOST_MX28F1000P, I_MX_AUTO, K_MX_POLL, K_MX_POLL, "")
AUTO_PART_TESTS(mx28f2000p, mx28f2000p(), HOST_MX28F2000P, I_MX_AUTO, K_MX_POLL, K_MX_POLL, "")
AUTO_PART_TESTS(mx28f2000t, mx28f2000t(), HOST_MX28F2000T, I_MX_AUTO, K_MX_POLL, K_MX_POLL, "")

/* The SST28SF040A row: DIP32_SST39SF040, no VPP. */
static firestarter_handle_t sst_command(Sst28SF& chip, uint8_t cmd) {
    attach(&chip, wiring(sst28sf040a(), HOST_SST28SF040A), HOST_SST28SF040A.pins);
    firestarter_handle_t h = make_handle(PROTO_FLASH_INTEL, cmd, HOST_SST28SF040A.pins, (uint32_t)chip.mem.size(),
                                         HOST_SST28SF040A.bus, DB_FLAGS_ERASABLE);
    h.vpp_mv = 0;
    return h;
}

void test_sst28sf040a_write(void) {
    DS_KNOWN_FAILURE(I_SST28SF, "no SDP unprotect, 40H instead of 10H, and the write is refused without VPP");
    Sst28SF chip(sst28sf040a());
    firestarter_handle_t h = sst_command(chip, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0x100, 16);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    assert_holds(chip.mem, 0x100, 16, "Memory_Datasheets/36/SST28SF040A.pdf p.2, p.3");
}

void test_sst28sf040a_write_breaks_only_tracked_rules(void) {
    Sst28SF chip(sst28sf040a());
    firestarter_handle_t h = sst_command(chip, CMD_WRITE);
    uint8_t rc = write_pattern(&h, 0x100, 16);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_SST28SF, "");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
}

void test_sst28sf040a_erase(void) {
    DS_KNOWN_FAILURE(I_SST28SF, "no SDP unprotect, and the erase is refused without VPP");
    Sst28SF chip(sst28sf040a());
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    firestarter_handle_t h = sst_command(chip, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_NO_VIOLATIONS(chip);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0], "Memory_Datasheets/36/SST28SF040A.pdf p.2");
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[chip.mem.size() - 1]);
}

void test_sst28sf040a_erase_breaks_only_tracked_rules(void) {
    Sst28SF chip(sst28sf040a());
    memset(chip.mem.data(), 0x5A, chip.mem.size());
    firestarter_handle_t h = sst_command(chip, CMD_ERASE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, I_SST28SF, "");
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
}

/* Memory_Datasheets/36/SST28SF040A.pdf p.3, p.6 Table 4: 90H works while
 * the part is protected; BFH at 0000H, 04H at 0001H. */
void test_sst28sf040a_check_chip_id(void) {
    Sst28SF chip(sst28sf040a());
    firestarter_handle_t h = sst_command(chip, CMD_CHECK_CHIP_ID);
    h.chip_id = 0xBF04;
    uint8_t rc = run(&h, 0, nullptr, 0);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
}

/* ------------------------------------------------------------------------
 * The read of each row, as the host sends it. The part holds address_pattern(), the host reads the whole
 * row, and each byte must be the byte at its address (the Read row of the
 * bus operations: /CE and /OE low, /WE high, VPP at VPPL).
 * ---------------------------------------------------------------------- */

template <class Part, class Spec>
static ReadResult read_row(Part& chip, const Spec& spec, const HostRow& row) {
    attach(&chip, wiring(spec, row), row.pins);
    firestarter_handle_t h = make_handle(PROTO_FLASH_INTEL, CMD_READ, row.pins, row.size, row.bus, DB_FLAGS_ERASABLE);
    h.vpp_mv = 12000;
    return read_seeded(chip.mem, &h);
}

template <class Part, class Spec>
static void strict_read(const Spec& spec, const HostRow& row) {
    Part chip(spec);
    const ReadResult r = read_row(chip, spec, row);
    DS_ASSERT_NO_VIOLATIONS(chip);
    assert_read_matches(r, row.size, read_cite(spec));
}

void test_28f010_read(void) {
    strict_read<QuickPulse28F>(p28f010(), HOST_P28F010);
}
/* 28F010.pdf p.3 Figure 2 (32-lead PDIP). */
void test_28f010_pin_map_matches_the_datasheet(void) {
    assert_pin_map(p28f010(), HOST_P28F010);
}
void test_28f020_read(void) {
    strict_read<QuickPulse28F>(p28f020(), HOST_P28F020);
}
/* Memory_Datasheets/35/28F020.pdf p.3 Figure 2 (32-pin PDIP). */
void test_28f020_pin_map_matches_the_datasheet(void) {
    assert_pin_map(p28f020(), HOST_P28F020);
}
void test_28f256a_read(void) {
    strict_read<QuickPulse28F>(p28f256a(), HOST_P28F256A);
}
/* Memory_Datasheets/35/28F256A.pdf p.2 Figure 2 (32-pin PDIP). */
void test_28f256a_pin_map_matches_the_datasheet(void) {
    assert_pin_map(p28f256a(), HOST_P28F256A);
}
void test_28f512_read(void) {
    strict_read<QuickPulse28F>(p28f512(), HOST_P28F512);
}
/* Memory_Datasheets/35/28F512.pdf p.3 Figure 2 (32-pin PDIP). */
void test_28f512_pin_map_matches_the_datasheet(void) {
    assert_pin_map(p28f512(), HOST_P28F512);
}
void test_am28f010_read(void) {
    strict_read<QuickPulse28F>(am28f010(), HOST_AM28F010);
}
/* Memory_Datasheets/35/AM28F010.pdf p.3 Connection Diagrams (PDIP). */
void test_am28f010_pin_map_matches_the_datasheet(void) {
    assert_pin_map(am28f010(), HOST_AM28F010);
}
void test_am28f020_read(void) {
    strict_read<QuickPulse28F>(am28f020(), HOST_AM28F020);
}
/* Memory_Datasheets/35/AM28F020.pdf p.3 Connection Diagrams (PDIP). */
void test_am28f020_pin_map_matches_the_datasheet(void) {
    assert_pin_map(am28f020(), HOST_AM28F020);
}
void test_am28f256_read(void) {
    strict_read<QuickPulse28F>(am28f256(), HOST_AM28F256);
}
/* Memory_Datasheets/35/AM28F256.pdf p.3 Connection Diagrams (PDIP). */
void test_am28f256_pin_map_matches_the_datasheet(void) {
    assert_pin_map(am28f256(), HOST_AM28F256);
}
void test_am28f512_read(void) {
    strict_read<QuickPulse28F>(am28f512(), HOST_AM28F512);
}
/* Memory_Datasheets/35/AM28F512.pdf p.3 Connection Diagrams (PDIP). */
void test_am28f512_pin_map_matches_the_datasheet(void) {
    assert_pin_map(am28f512(), HOST_AM28F512);
}
void test_is28f010_read(void) {
    strict_read<QuickPulse28F>(is28f010(), HOST_IS28F010);
}
/* Memory_Datasheets/37/IS28F010.pdf p.2 Pin Configurations (32-Pin DIP). */
void test_is28f010_pin_map_matches_the_datasheet(void) {
    assert_pin_map(is28f010(), HOST_IS28F010);
}
void test_tms28f010a_read(void) {
    strict_read<QuickPulse28F>(tms28f010a(), HOST_TMS28F010A);
}
/* Memory_Datasheets/37/TMS28F010A.pdf p.1 N Package. */
void test_tms28f010a_pin_map_matches_the_datasheet(void) {
    assert_pin_map(tms28f010a(), HOST_TMS28F010A);
}
void test_mbm28f010_read(void) {
    strict_read<QuickPulse28F>(mbm28f010(), HOST_MBM28F010);
}
/* Memory_Datasheets/37/MBM28F010.pdf p.3 Pin Assignment (32-pin DIP/SOP). */
void test_mbm28f010_pin_map_matches_the_datasheet(void) {
    assert_pin_map(mbm28f010(), HOST_MBM28F010);
}
void test_m28f101_read(void) {
    strict_read<QuickPulse28F>(m28f101(), HOST_M28F101);
}
/* Memory_Datasheets/37/M28F101.pdf p.2 Figure 2A DIP Pin Connections. */
void test_m28f101_pin_map_matches_the_datasheet(void) {
    assert_pin_map(m28f101(), HOST_M28F101);
}
void test_m28f201_read(void) {
    strict_read<QuickPulse28F>(m28f201(), HOST_M28F201);
}
void test_hn28f101_read(void) {
    strict_read<QuickPulse28F>(hn28f101(), HOST_HN28F101);
}
/* Memory_Datasheets/37/HN28F101.pdf p.2 Pin Arrangement (HN28F101P/FP). */
void test_hn28f101_pin_map_matches_the_datasheet(void) {
    assert_pin_map(hn28f101(), HOST_HN28F101);
}
void test_m5m28f101a_read(void) {
    strict_read<QuickPulse28F>(m5m28f101a(), HOST_M5M28F101A);
}
void test_am28f010a_read(void) {
    strict_read<Auto28F>(am28f010a(), HOST_AM28F010A);
}
/* Memory_Datasheets/34/AM28F010A.pdf p.4 Connection Diagrams (PDIP). */
void test_am28f010a_pin_map_matches_the_datasheet(void) {
    assert_pin_map(am28f010a(), HOST_AM28F010A);
}
void test_am28f020a_read(void) {
    strict_read<Auto28F>(am28f020a(), HOST_AM28F020A);
}
/* Memory_Datasheets/34/AM28F020A.pdf p.4 Connection Diagrams (PDIP). */
void test_am28f020a_pin_map_matches_the_datasheet(void) {
    assert_pin_map(am28f020a(), HOST_AM28F020A);
}
void test_mx28f1000p_read(void) {
    strict_read<Auto28F>(mx28f1000p(), HOST_MX28F1000P);
}
/* Memory_Datasheets/37/MX28F1000P.pdf p.3 Pin Configurations (32 PDIP). */
void test_mx28f1000p_pin_map_matches_the_datasheet(void) {
    assert_pin_map(mx28f1000p(), HOST_MX28F1000P);
}
void test_mx28f2000p_read(void) {
    strict_read<Auto28F>(mx28f2000p(), HOST_MX28F2000P);
}
/* Memory_Datasheets/37/MX28F2000P.pdf p.3 Pin Configurations (32 PDIP). */
void test_mx28f2000p_pin_map_matches_the_datasheet(void) {
    assert_pin_map(mx28f2000p(), HOST_MX28F2000P);
}
void test_mx28f2000t_read(void) {
    strict_read<Auto28F>(mx28f2000t(), HOST_MX28F2000T);
}
/* Memory_Datasheets/37/MX28F2000T.pdf p.3 Pin Configurations (32 PDIP). */
void test_mx28f2000t_pin_map_matches_the_datasheet(void) {
    assert_pin_map(mx28f2000t(), HOST_MX28F2000T);
}
void test_28f001bx_t_read(void) {
    strict_read<Wsm28F>(P28F001BX_T, HOST_P28F001BX_T);
}
/* 28F001BX.pdf p.8 Figure 2 DIP Pin Configuration. */
void test_28f001bx_t_pin_map_matches_the_datasheet(void) {
    assert_pin_map(P28F001BX_T, HOST_P28F001BX_T);
}
void test_cat28f001p_t_read(void) {
    strict_read<Wsm28F>(CAT_T, HOST_CAT28F001P_T);
}
/* Memory_Datasheets/37/CAT28F001P.pdf p.2 Pin Configuration (DIP Package). */
void test_cat28f001p_t_pin_map_matches_the_datasheet(void) {
    assert_pin_map(CAT_T, HOST_CAT28F001P_T);
}
void test_cat28f001p_b_read(void) {
    strict_read<Wsm28F>(CAT_B, HOST_CAT28F001P_B);
}
/* Memory_Datasheets/37/CAT28F001P.pdf p.2 Pin Configuration (DIP Package). */
void test_cat28f001p_b_pin_map_matches_the_datasheet(void) {
    assert_pin_map(CAT_B, HOST_CAT28F001P_B);
}
void test_sst28sf040a_read(void) {
    strict_read<Sst28SF>(sst28sf040a(), HOST_SST28SF040A);
}
/* Memory_Datasheets/36/SST28SF040A.pdf p.5 Figure 3 (32-pin PDIP). */
void test_sst28sf040a_pin_map_matches_the_datasheet(void) {
    assert_pin_map(sst28sf040a(), HOST_SST28SF040A);
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv)) return r;
    UNITY_BEGIN();
    RUN_TEST(test_28f001bx_write_programs_each_byte);
    RUN_TEST(test_28f001bx_write_breaks_only_tracked_rules);
    RUN_TEST(test_28f001bx_check_chip_id);
    RUN_TEST(test_28f001bx_erase_leaves_the_part_blank);
    RUN_TEST(test_28f001bx_erase_breaks_only_tracked_rules);
    RUN_TEST(test_28f001bx_main_block_erase_that_takes_the_datasheet_maximum_succeeds);
    RUN_TEST(test_28f001bx_slow_erase_breaks_only_tracked_rules);
    RUN_TEST(test_28f001bx_write_in_the_boot_block);
    RUN_TEST(test_28f001bx_boot_block_write_breaks_only_tracked_rules);
    RUN_TEST(test_28f001bx_vpp_low_status_fails_the_write);
    RUN_TEST(test_28f001bx_program_error_fails_the_write);
    RUN_TEST(test_28f010_write_with_quick_pulse_programming);
    RUN_TEST(test_28f010_write_breaks_only_tracked_rules);
    RUN_TEST(test_28f010_erase_with_quick_erase);
    RUN_TEST(test_28f010_erase_breaks_only_tracked_rules);
    RUN_TEST(test_28f010_check_chip_id);
    RUN_TEST(test_28f010_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_p28f020_write);
    RUN_TEST(test_p28f020_write_breaks_only_tracked_rules);
    RUN_TEST(test_p28f020_erase);
    RUN_TEST(test_p28f020_erase_breaks_only_tracked_rules);
    RUN_TEST(test_p28f020_check_chip_id);
    RUN_TEST(test_p28f020_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_p28f256a_write);
    RUN_TEST(test_p28f256a_write_breaks_only_tracked_rules);
    RUN_TEST(test_p28f256a_erase);
    RUN_TEST(test_p28f256a_erase_breaks_only_tracked_rules);
    RUN_TEST(test_p28f256a_check_chip_id);
    RUN_TEST(test_p28f256a_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_p28f512_write);
    RUN_TEST(test_p28f512_write_breaks_only_tracked_rules);
    RUN_TEST(test_p28f512_erase);
    RUN_TEST(test_p28f512_erase_breaks_only_tracked_rules);
    RUN_TEST(test_p28f512_check_chip_id);
    RUN_TEST(test_p28f512_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_am28f010_write);
    RUN_TEST(test_am28f010_write_breaks_only_tracked_rules);
    RUN_TEST(test_am28f010_erase);
    RUN_TEST(test_am28f010_erase_breaks_only_tracked_rules);
    RUN_TEST(test_am28f010_check_chip_id);
    RUN_TEST(test_am28f010_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_am28f020_write);
    RUN_TEST(test_am28f020_write_breaks_only_tracked_rules);
    RUN_TEST(test_am28f020_erase);
    RUN_TEST(test_am28f020_erase_breaks_only_tracked_rules);
    RUN_TEST(test_am28f020_check_chip_id);
    RUN_TEST(test_am28f020_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_am28f256_write);
    RUN_TEST(test_am28f256_write_breaks_only_tracked_rules);
    RUN_TEST(test_am28f256_erase);
    RUN_TEST(test_am28f256_erase_breaks_only_tracked_rules);
    RUN_TEST(test_am28f256_check_chip_id);
    RUN_TEST(test_am28f256_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_am28f512_write);
    RUN_TEST(test_am28f512_write_breaks_only_tracked_rules);
    RUN_TEST(test_am28f512_erase);
    RUN_TEST(test_am28f512_erase_breaks_only_tracked_rules);
    RUN_TEST(test_am28f512_check_chip_id);
    RUN_TEST(test_am28f512_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_is28f010_write);
    RUN_TEST(test_is28f010_write_breaks_only_tracked_rules);
    RUN_TEST(test_is28f010_erase);
    RUN_TEST(test_is28f010_erase_breaks_only_tracked_rules);
    RUN_TEST(test_is28f010_check_chip_id);
    RUN_TEST(test_is28f010_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_tms28f010a_write);
    RUN_TEST(test_tms28f010a_write_breaks_only_tracked_rules);
    RUN_TEST(test_tms28f010a_erase);
    RUN_TEST(test_tms28f010a_erase_breaks_only_tracked_rules);
    RUN_TEST(test_tms28f010a_check_chip_id);
    RUN_TEST(test_tms28f010a_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_mbm28f010_write);
    RUN_TEST(test_mbm28f010_write_breaks_only_tracked_rules);
    RUN_TEST(test_mbm28f010_erase);
    RUN_TEST(test_mbm28f010_erase_breaks_only_tracked_rules);
    RUN_TEST(test_mbm28f010_check_chip_id);
    RUN_TEST(test_mbm28f010_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_m28f101_write);
    RUN_TEST(test_m28f101_write_breaks_only_tracked_rules);
    RUN_TEST(test_m28f101_erase);
    RUN_TEST(test_m28f101_erase_breaks_only_tracked_rules);
    RUN_TEST(test_m28f101_check_chip_id);
    RUN_TEST(test_m28f101_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_m28f201_write);
    RUN_TEST(test_m28f201_write_breaks_only_tracked_rules);
    RUN_TEST(test_m28f201_erase);
    RUN_TEST(test_m28f201_erase_breaks_only_tracked_rules);
    RUN_TEST(test_m28f201_check_chip_id);
    RUN_TEST(test_m28f201_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_hn28f101_write);
    RUN_TEST(test_hn28f101_write_breaks_only_tracked_rules);
    RUN_TEST(test_hn28f101_erase);
    RUN_TEST(test_hn28f101_erase_breaks_only_tracked_rules);
    RUN_TEST(test_hn28f101_check_chip_id);
    RUN_TEST(test_hn28f101_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_m5m28f101a_write);
    RUN_TEST(test_m5m28f101a_write_breaks_only_tracked_rules);
    RUN_TEST(test_m5m28f101a_erase);
    RUN_TEST(test_m5m28f101a_erase_breaks_only_tracked_rules);
    RUN_TEST(test_m5m28f101a_check_chip_id);
    RUN_TEST(test_m5m28f101a_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_cat28f001p_t_write_programs_each_byte);
    RUN_TEST(test_cat28f001p_t_write_breaks_only_tracked_rules);
    RUN_TEST(test_cat28f001p_t_check_chip_id);
    RUN_TEST(test_cat28f001p_t_erase_leaves_the_part_blank);
    RUN_TEST(test_cat28f001p_t_erase_breaks_only_tracked_rules);
    RUN_TEST(test_cat28f001p_b_write_in_the_boot_block);
    RUN_TEST(test_cat28f001p_b_boot_block_write_breaks_only_tracked_rules);
    RUN_TEST(test_am28f010a_write);
    RUN_TEST(test_am28f010a_write_breaks_only_tracked_rules);
    RUN_TEST(test_am28f010a_erase);
    RUN_TEST(test_am28f010a_erase_breaks_only_tracked_rules);
    RUN_TEST(test_am28f010a_check_chip_id);
    RUN_TEST(test_am28f010a_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_am28f020a_write);
    RUN_TEST(test_am28f020a_write_breaks_only_tracked_rules);
    RUN_TEST(test_am28f020a_erase);
    RUN_TEST(test_am28f020a_erase_breaks_only_tracked_rules);
    RUN_TEST(test_am28f020a_check_chip_id);
    RUN_TEST(test_am28f020a_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_mx28f1000p_write);
    RUN_TEST(test_mx28f1000p_write_breaks_only_tracked_rules);
    RUN_TEST(test_mx28f1000p_erase);
    RUN_TEST(test_mx28f1000p_erase_breaks_only_tracked_rules);
    RUN_TEST(test_mx28f1000p_check_chip_id);
    RUN_TEST(test_mx28f1000p_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_mx28f2000p_write);
    RUN_TEST(test_mx28f2000p_write_breaks_only_tracked_rules);
    RUN_TEST(test_mx28f2000p_erase);
    RUN_TEST(test_mx28f2000p_erase_breaks_only_tracked_rules);
    RUN_TEST(test_mx28f2000p_check_chip_id);
    RUN_TEST(test_mx28f2000p_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_mx28f2000t_write);
    RUN_TEST(test_mx28f2000t_write_breaks_only_tracked_rules);
    RUN_TEST(test_mx28f2000t_erase);
    RUN_TEST(test_mx28f2000t_erase_breaks_only_tracked_rules);
    RUN_TEST(test_mx28f2000t_check_chip_id);
    RUN_TEST(test_mx28f2000t_check_chip_id_breaks_only_tracked_rules);
    RUN_TEST(test_sst28sf040a_write);
    RUN_TEST(test_sst28sf040a_write_breaks_only_tracked_rules);
    RUN_TEST(test_sst28sf040a_erase);
    RUN_TEST(test_sst28sf040a_erase_breaks_only_tracked_rules);
    RUN_TEST(test_sst28sf040a_check_chip_id);
    RUN_TEST(test_28f010_read);
    RUN_TEST(test_28f010_pin_map_matches_the_datasheet);
    RUN_TEST(test_28f020_read);
    RUN_TEST(test_28f020_pin_map_matches_the_datasheet);
    RUN_TEST(test_28f256a_read);
    RUN_TEST(test_28f256a_pin_map_matches_the_datasheet);
    RUN_TEST(test_28f512_read);
    RUN_TEST(test_28f512_pin_map_matches_the_datasheet);
    RUN_TEST(test_am28f010_read);
    RUN_TEST(test_am28f010_pin_map_matches_the_datasheet);
    RUN_TEST(test_am28f020_read);
    RUN_TEST(test_am28f020_pin_map_matches_the_datasheet);
    RUN_TEST(test_am28f256_read);
    RUN_TEST(test_am28f256_pin_map_matches_the_datasheet);
    RUN_TEST(test_am28f512_read);
    RUN_TEST(test_am28f512_pin_map_matches_the_datasheet);
    RUN_TEST(test_is28f010_read);
    RUN_TEST(test_is28f010_pin_map_matches_the_datasheet);
    RUN_TEST(test_tms28f010a_read);
    RUN_TEST(test_tms28f010a_pin_map_matches_the_datasheet);
    RUN_TEST(test_mbm28f010_read);
    RUN_TEST(test_mbm28f010_pin_map_matches_the_datasheet);
    RUN_TEST(test_m28f101_read);
    RUN_TEST(test_m28f101_pin_map_matches_the_datasheet);
    RUN_TEST(test_m28f201_read);
    RUN_TEST(test_hn28f101_read);
    RUN_TEST(test_hn28f101_pin_map_matches_the_datasheet);
    RUN_TEST(test_m5m28f101a_read);
    RUN_TEST(test_am28f010a_read);
    RUN_TEST(test_am28f010a_pin_map_matches_the_datasheet);
    RUN_TEST(test_am28f020a_read);
    RUN_TEST(test_am28f020a_pin_map_matches_the_datasheet);
    RUN_TEST(test_mx28f1000p_read);
    RUN_TEST(test_mx28f1000p_pin_map_matches_the_datasheet);
    RUN_TEST(test_mx28f2000p_read);
    RUN_TEST(test_mx28f2000p_pin_map_matches_the_datasheet);
    RUN_TEST(test_mx28f2000t_read);
    RUN_TEST(test_mx28f2000t_pin_map_matches_the_datasheet);
    RUN_TEST(test_28f001bx_t_read);
    RUN_TEST(test_28f001bx_t_pin_map_matches_the_datasheet);
    RUN_TEST(test_cat28f001p_t_read);
    RUN_TEST(test_cat28f001p_t_pin_map_matches_the_datasheet);
    RUN_TEST(test_cat28f001p_b_read);
    RUN_TEST(test_cat28f001p_b_pin_map_matches_the_datasheet);
    RUN_TEST(test_sst28sf040a_read);
    RUN_TEST(test_sst28sf040a_pin_map_matches_the_datasheet);
    return UNITY_END();
}
