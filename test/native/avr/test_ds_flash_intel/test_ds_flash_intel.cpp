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

#include <string>

#include "../_shared/ds_part_table.h"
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

/* The command of the database row `row` as the host sends it, with the
 * database VPP of 12 V, and the part wired as its datasheet shows. */
template <class Spec>
static Target row_of(const Spec& spec, const HostRow& row) {
    return row_target(PROTO_FLASH_INTEL, row, DB_FLAGS_ERASABLE).vpp(12000).wired(wiring(spec, row));
}

/* ------------------------------------------------------------------------
 * The part table: the write, erase, boot block write, chip ID, read and pin
 * map tests of each part, with its own spec, its own row (pin map) and its
 * own rules (intel28f_parts.h). Each test calls the base test of its
 * operation (_shared/ds_base.h):
 *   write          base_write at 0x100: 16 bytes, or 256 bytes on a
 *                  28F001BX-kind part
 *   erase          base_erase: the part holds 5AH in every byte (00H on a
 *                  28F001BX-kind part)
 *   check_chip_id  base_chip_id with the ID of the part table
 *   read           base_read: the part holds address_pattern(), the host
 *                  reads the whole row, and each byte must be the byte at
 *                  its address (the Read row of the bus operations: /CE and
 *                  /OE low, /WE high, VPP at VPPL)
 *   pin_map_matches_the_datasheet
 *                  the row puts each pin where the DIP drawing of the
 *                  datasheet (the pinout of the spec) has it
 *   boot_block_write
 *                  base_write of 16 bytes in the boot block
 *
 * The 28F001BX-kind parts (Wsm28F) have the status register algorithm:
 * 28F001BX.pdf p. 19 Figure 8 for the write, p. 15 4.5 for the erase.
 *
 * Fourteen 28F010-kind parts (QuickPulse28F) have the tests of the 28F010:
 * Quick Pulse Programming, Quick Erase, and the 90H identifier command,
 * which needs VPP high.
 *
 * The rows of the auto28f.h and sst28sf.h parts give protocol 0x10, but each
 * part has its own algorithm. The tests run the algorithm of the datasheet
 * against the firmware, with the pin map of the row.
 *
 * A part operation that the firmware does not do as the datasheet shows is
 * in kKnown. That operation is a known failure, and it gets a guard
 * (_breaks_only_tracked_rules) that runs in every run of the suites.
 * ---------------------------------------------------------------------- */

/* Memory_Datasheets/37/M5M28F101A.pdf p.3: 50H is Auto Program on this part, not a reserved
 * code. Memory_Datasheets/37/HN28F101.pdf p.12 note 1: VPP switches with /WE low (I_HN_VPP). */
#define K_QP_ERASE K_28F010_ERASE
#define K_HN_WRITE "vpp_switch " K_28F010_WRITE
#define K_HN_ERASE "vpp_switch " K_28F010_ERASE

#define I_AMD_EMBEDDED "#274"
#define I_MX_AUTO "#275"
#define K_MX_POLL "t_bal" /* the poll right after D0H */
#define I_SST28SF "#276"

enum IntelOp { OP_WRITE, OP_ERASE, OP_CHECK_CHIP_ID, OP_READ, OP_PIN_MAP, OP_BOOT_BLOCK_WRITE, OP_COUNT };
static const char* const kIntelOpName[OP_COUNT] = {"write", "erase", "check_chip_id", "read",
                                                   "pin_map_matches_the_datasheet", "boot_block_write"};

/* The Known::op of the scenario tests of the 28F001BX. */
enum ScenarioOp {
    SC_SLOW_ERASE = OP_COUNT, /* test_28f001bx_main_block_erase_that_takes_the_datasheet_maximum_succeeds */
    SC_PROGRAM_ERROR,         /* test_28f001bx_program_error_fails_the_write */
};

/* The model class of a part. */
enum IntelModel {
    MODEL_QP,   /* QuickPulse28F (intel28f.h) */
    MODEL_AUTO, /* Auto28F (auto28f.h) */
    MODEL_WSM,  /* Wsm28F (intel28f.h) */
    MODEL_SST,  /* Sst28SF (sst28sf.h) */
};

#define OPS_PROGRAM ((1u << OP_WRITE) | (1u << OP_ERASE) | (1u << OP_CHECK_CHIP_ID))
#define OPS_ID (1u << OP_CHECK_CHIP_ID)
#define OPS_READ ((1u << OP_READ) | (1u << OP_PIN_MAP))
#define OPS_WSM_PROGRAM ((1u << OP_WRITE) | (1u << OP_ERASE))
#define OPS_BOOT_BLOCK (1u << OP_BOOT_BLOCK_WRITE)

/* The checks of a 28F001BX-kind part (Wsm28F) that use the cite strings of
 * its datasheet. */
struct WsmChecks {
    /* The write: the part is in read array mode at the end. */
    const char* write_end;
    /* The erase: the source of the check that every block is blank. */
    const char* erase_cite;
    /* The boot block write: the first of the 16 bytes, the source of the
     * failed write, and the check that the write reached the part (guard:
     * true for the guard of the known failure). */
    uint32_t boot_addr;
    const char* boot_cite;
    void (*boot_reached)(const Wsm28F& chip, bool guard);
};

/* 28F001BX.pdf p. 12 Table 2 note 8: "Program or erase the boot block by
 * holding RP# at VHH or toggling OE# to VHH". p. 4 (revision -006): with RP#
 * at VIH a boot block program sets the program status bit. The program needs
 * VPP on the VPP pin and VHH (VPE) on /OE at the same time. The shield has
 * one rail and no route to RP#, so this is a HARDWARE warning. The firmware
 * must report the failed program (SR.4). */
static void p28f001bx_boot_reached(const Wsm28F& chip, bool guard) {
    (void)guard;
    TEST_ASSERT_TRUE_MESSAGE(chip.programs >= 1, "non-vacuity: a program in the boot block");
}

static const WsmChecks kWsm28F001BX = {
    /* 28F001BX.pdf p. 14 Table 3 (40H + PD), p. 19 Figure 8: program, poll
     * SR.7, check SR.3 and SR.4, and return to read array (FFH) with VPP off. */
    "28F001BX.pdf p.19 Figure 8: end in read array mode",
    /* 28F001BX.pdf p. 15 4.5: "Erase is executed one block at a time", with
     * an address in the block (BA). p. 11 Figure 6: the -T part has four
     * blocks (main 00000H, parameter 1C000H and 1D000H, boot 1E000H); p. 12
     * note 8: the boot block needs RP# or /OE at VHH. An erase of the part
     * must leave every block blank, or fail. */
    "28F001BX.pdf p.15: one block per erase",
    /* p. 11 Figure 6: the boot block of the -T part is at 1E000H. */
    0x1E000,
    "28F001BX.pdf p.18: SR.4 must fail the write",
    p28f001bx_boot_reached,
};

/* Memory_Datasheets/37/CAT28F001P.pdf p.1: an Intel 28F001BX second source;
 * p.2: pin 30 is RP# as on the 28F001BX, on bus line 20. */
static const WsmChecks kWsmCat28F001PT = {
    /* Memory_Datasheets/37/CAT28F001P.pdf p.7, p.11 Figure 4: 40H, PA/PD,
     * poll SR.7. */
    "Memory_Datasheets/37/CAT28F001P.pdf p.11: FFH at the end",
    /* Memory_Datasheets/37/CAT28F001P.pdf p.9, p.12 Figure 5: an erase is one
     * block at a time, with an address in the block. The block map is the
     * 28F001BX map (intel28f_parts.h). An erase of the part must leave every
     * block blank, or fail. */
    "Memory_Datasheets/37/CAT28F001P.pdf p.9: one block per erase",
    0,
    nullptr,
    nullptr,
};

/* CAT28F001P-B: p.10: a boot block write needs RP# or OE# at VHH. As the
 * 28F001BX: a HARDWARE warning, and the firmware must report the failed
 * program. */
static void cat28f001p_b_boot_reached(const Wsm28F& chip, bool guard) {
    if (guard) {
        /* The write starts with the erase of block 0, the boot block of the -B part. */
        TEST_ASSERT_TRUE_MESSAGE(chip.programs + chip.erases >= 1, "non-vacuity: an operation in the boot block");
    }
}

static const WsmChecks kWsmCat28F001PB = {
    nullptr,
    nullptr,
    /* CAT28F001P-B: the boot block is at the bottom (p.1), so 0x100 is in it. */
    0x100,
    "SR.4 must fail the write",
    cat28f001p_b_boot_reached,
};

struct IntelPart {
    const char* name; /* the part in the test names */
    IntelModel model;
    const QuickPulse28FSpec& (*qp)();
    const Auto28FSpec& (*au)();
    const Wsm28FSpec& (*wsm)();
    const Sst28SFSpec& (*sst)();
    const HostRow* row; /* the part's database row */
    unsigned ops;       /* the operations of the name; a pin map test also needs a DIP drawing */
    uint32_t vpp_mv;    /* the VPP of the write, erase and chip ID commands (0: the row has no VPP) */
    uint32_t chip_id;   /* the ID of the chip ID command (0: the IDs of the spec) */
    /* The write, erase and boot block write checks of a 28F001BX-kind part
     * (nullptr: the part has none of these operations). */
    const WsmChecks* wsm_checks = nullptr;
};

#define QP_SPEC(f) MODEL_QP, f, nullptr, nullptr, nullptr
#define AUTO_SPEC(f) MODEL_AUTO, nullptr, f, nullptr, nullptr
#define WSM_SPEC(f) MODEL_WSM, nullptr, nullptr, f, nullptr
#define SST_SPEC(f) MODEL_SST, nullptr, nullptr, nullptr, f

static const IntelPart kIntelParts[] = {
    /* 28F010.pdf p. 8: "When low voltage is applied to the VPP pin, the
     * contents of the command register default to 00H, enabling read-only
     * operations." The 90H identifier command needs VPP high (or A9 at VID,
     * p. 7 Table 2). The ID must read 89H/B4H.
     * 28F010.pdf p.3 Figure 2 (32-lead PDIP). */
    {"28f010", QP_SPEC(p28f010), &HOST_P28F010, OPS_ID | OPS_READ, 12000, 0x89B4},
    {"p28f020", QP_SPEC(p28f020), &HOST_P28F020, OPS_PROGRAM, 12000, 0},
    /* Memory_Datasheets/35/28F020.pdf p.3 Figure 2 (32-pin PDIP). */
    {"28f020", QP_SPEC(p28f020), &HOST_P28F020, OPS_READ, 12000, 0},
    {"p28f256a", QP_SPEC(p28f256a), &HOST_P28F256A, OPS_PROGRAM, 12000, 0},
    /* Memory_Datasheets/35/28F256A.pdf p.2 Figure 2 (32-pin PDIP). */
    {"28f256a", QP_SPEC(p28f256a), &HOST_P28F256A, OPS_READ, 12000, 0},
    {"p28f512", QP_SPEC(p28f512), &HOST_P28F512, OPS_PROGRAM, 12000, 0},
    /* Memory_Datasheets/35/28F512.pdf p.3 Figure 2 (32-pin PDIP). */
    {"28f512", QP_SPEC(p28f512), &HOST_P28F512, OPS_READ, 12000, 0},
    /* Memory_Datasheets/35/AM28F010.pdf p.3 Connection Diagrams (PDIP). */
    {"am28f010", QP_SPEC(am28f010), &HOST_AM28F010, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/35/AM28F020.pdf p.3 Connection Diagrams (PDIP). */
    {"am28f020", QP_SPEC(am28f020), &HOST_AM28F020, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/35/AM28F256.pdf p.3 Connection Diagrams (PDIP). */
    {"am28f256", QP_SPEC(am28f256), &HOST_AM28F256, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/35/AM28F512.pdf p.3 Connection Diagrams (PDIP). */
    {"am28f512", QP_SPEC(am28f512), &HOST_AM28F512, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/37/IS28F010.pdf p.2 Pin Configurations (32-Pin DIP). */
    {"is28f010", QP_SPEC(is28f010), &HOST_IS28F010, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/37/TMS28F010A.pdf p.1 N Package. */
    {"tms28f010a", QP_SPEC(tms28f010a), &HOST_TMS28F010A, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/37/MBM28F010.pdf p.3 Pin Assignment (32-pin DIP/SOP). */
    {"mbm28f010", QP_SPEC(mbm28f010), &HOST_MBM28F010, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/37/M28F101.pdf p.2 Figure 2A DIP Pin Connections. */
    {"m28f101", QP_SPEC(m28f101), &HOST_M28F101, OPS_PROGRAM | OPS_READ, 12000, 0},
    {"m28f201", QP_SPEC(m28f201), &HOST_M28F201, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/37/HN28F101.pdf p.2 Pin Arrangement (HN28F101P/FP). */
    {"hn28f101", QP_SPEC(hn28f101), &HOST_HN28F101, OPS_PROGRAM | OPS_READ, 12000, 0},
    {"m5m28f101a", QP_SPEC(m5m28f101a), &HOST_M5M28F101A, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/34/AM28F010A.pdf p.4 Connection Diagrams (PDIP). */
    {"am28f010a", AUTO_SPEC(am28f010a), &HOST_AM28F010A, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/34/AM28F020A.pdf p.4 Connection Diagrams (PDIP). */
    {"am28f020a", AUTO_SPEC(am28f020a), &HOST_AM28F020A, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/37/MX28F1000P.pdf p.3 Pin Configurations (32 PDIP). */
    {"mx28f1000p", AUTO_SPEC(mx28f1000p), &HOST_MX28F1000P, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/37/MX28F2000P.pdf p.3 Pin Configurations (32 PDIP). */
    {"mx28f2000p", AUTO_SPEC(mx28f2000p), &HOST_MX28F2000P, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/37/MX28F2000T.pdf p.3 Pin Configurations (32 PDIP). */
    {"mx28f2000t", AUTO_SPEC(mx28f2000t), &HOST_MX28F2000T, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* 28F001BX.pdf p. 14 "Intelligent Identifier Command": 90H, then 89H at
     * 00000H and 94H at 00001H; it works with VPP low. */
    {"28f001bx", WSM_SPEC(p28f001bx_t), &HOST_P28F001BX_T, OPS_WSM_PROGRAM | OPS_ID | OPS_BOOT_BLOCK, 12000, 0x8994,
     &kWsm28F001BX},
    /* 28F001BX.pdf p.8 Figure 2 DIP Pin Configuration. */
    {"28f001bx_t", WSM_SPEC(p28f001bx_t), &HOST_P28F001BX_T, OPS_READ, 12000, 0},
    /* Memory_Datasheets/37/CAT28F001P.pdf p.7, p.8: 90H, then 31H at 0000H and 94H at 0001H.
     * Memory_Datasheets/37/CAT28F001P.pdf p.2 Pin Configuration (DIP Package). */
    {"cat28f001p_t", WSM_SPEC(cat28f001p_t), &HOST_CAT28F001P_T, OPS_WSM_PROGRAM | OPS_ID | OPS_READ, 12000, 0x3194,
     &kWsmCat28F001PT},
    /* Memory_Datasheets/37/CAT28F001P.pdf p.2 Pin Configuration (DIP Package). */
    {"cat28f001p_b", WSM_SPEC(cat28f001p_b), &HOST_CAT28F001P_B, OPS_BOOT_BLOCK | OPS_READ, 12000, 0,
     &kWsmCat28F001PB},
    /* The SST28SF040A row: DIP32_SST39SF040, no VPP.
     * Memory_Datasheets/36/SST28SF040A.pdf p.3, p.6 Table 4: 90H works while
     * the part is protected; BFH at 0000H, 04H at 0001H.
     * Memory_Datasheets/36/SST28SF040A.pdf p.5 Figure 3 (32-pin PDIP). */
    {"sst28sf040a", SST_SPEC(sst28sf040a), &HOST_SST28SF040A, OPS_PROGRAM | OPS_READ, 0, 0xBF04},
};

#undef QP_SPEC
#undef AUTO_SPEC
#undef WSM_SPEC
#undef SST_SPEC

/* The known failures of a 28F010-kind part: the write, the erase and the
 * chip ID. The write and the chip ID must fail. The erase guard checks that
 * the part is not erased. */
#define QP_KNOWN(name, issues, k_write, k_erase)                                                       \
    {name, OP_WRITE, issues " " I_VPE, k_write " " K_VPE,                                              \
     "28F001BX algorithm with the rail at VPE on a 28F010-kind part", 0, GUARD_FAILS},                 \
    {name, OP_ERASE, issues " " I_VPE, k_erase " " K_VPE,                                              \
     "20H D0H sent with the rail at VPE, the part needs 20H 20H", 0, GUARD_TRACKED_ONLY},              \
    {name, OP_CHECK_CHIP_ID, I_28F010, K_28F010_ID, "90H sent with VPP low", 0, GUARD_FAILS}

/* The known failures of a part with its own algorithm (auto28f.h). Each
 * must fail. */
#define AUTO_KNOWN(name, issues, k_write, k_erase, k_id)                                               \
    {name, OP_WRITE, issues " " I_VPE, k_write " " K_VPE,                                              \
     "the 28F001BX algorithm with the rail at VPE on a part with its own algorithm", 0, GUARD_FAILS},  \
    {name, OP_ERASE, issues " " I_VPE, k_erase " " K_VPE,                                              \
     "20H D0H and a status register poll, with the rail at VPE", 0, GUARD_FAILS},                      \
    {name, OP_CHECK_CHIP_ID, issues, k_id, "90H sent with VPP low", 0, GUARD_FAILS}

/* The known failures of a 28F001BX-kind part: the write (it passes), the
 * erase (the guard checks the main block) and the boot block write (it must
 * fail). */
#define WSM_WRITE_KNOWN(name) {name, OP_WRITE, I_VPE, K_VPE, "the write runs with the rail at VPE", 0, GUARD_PASSES}
#define WSM_ERASE_KNOWN(name)                                                                          \
    {name, OP_ERASE, I_BLOCK_ERASE " " I_VPE, K_BLOCK_ERASE " " K_VPE,                                 \
     "only the block at address 0 is erased, with the rail at VPE", 0, GUARD_TRACKED_ONLY}
#define WSM_BOOT_BLOCK_KNOWN(name)                                                                     \
    {name, OP_BOOT_BLOCK_WRITE, I_VPE, K_VPE, "the write runs with the rail at VPE", 0, GUARD_FAILS}

static const Known kKnown[] = {
    WSM_WRITE_KNOWN("28f001bx"),
    WSM_ERASE_KNOWN("28f001bx"),
    WSM_BOOT_BLOCK_KNOWN("28f001bx"),
    {"28f001bx", SC_SLOW_ERASE, I_ERASE_TIMEOUT " " I_VPE, K_ERASE_TIMEOUT " " K_VPE,
     "erase timeout 15 s, max 20.9 s, with the rail at VPE", 0, GUARD_TRACKED_ONLY},
    {"28f001bx", SC_PROGRAM_ERROR, I_VPE, K_VPE, "the write runs with the rail at VPE", 0, GUARD_FAILS},
    WSM_WRITE_KNOWN("cat28f001p_t"),
    WSM_ERASE_KNOWN("cat28f001p_t"),
    WSM_BOOT_BLOCK_KNOWN("cat28f001p_b"),
    {"28f010", OP_WRITE, I_28F010 " " I_VPE, K_28F010_WRITE " " K_VPE,
     "28F001BX algorithm used on a 28F010, with the rail at VPE", 0, GUARD_FAILS},
    {"28f010", OP_ERASE, I_28F010 " " I_VPE, K_28F010_ERASE " " K_VPE,
     "20H D0H sent with the rail at VPE, 28F010 needs 20H 20H at VPPH", 0, GUARD_TRACKED_ONLY},
    {"28f010", OP_CHECK_CHIP_ID, I_28F010, K_28F010_ID, "90H sent with VPP low", 0, GUARD_FAILS},
    QP_KNOWN("p28f020", I_28F010, K_28F010_WRITE, K_QP_ERASE),
    QP_KNOWN("p28f256a", I_28F010, K_28F010_WRITE, K_QP_ERASE),
    QP_KNOWN("p28f512", I_28F010, K_28F010_WRITE, K_QP_ERASE),
    QP_KNOWN("am28f010", I_28F010, K_28F010_WRITE, K_QP_ERASE),
    QP_KNOWN("am28f020", I_28F010, K_28F010_WRITE, K_QP_ERASE),
    QP_KNOWN("am28f256", I_28F010, K_28F010_WRITE, K_QP_ERASE),
    QP_KNOWN("am28f512", I_28F010, K_28F010_WRITE, K_QP_ERASE),
    QP_KNOWN("is28f010", I_28F010, K_28F010_WRITE, K_QP_ERASE),
    QP_KNOWN("tms28f010a", I_28F010, K_28F010_WRITE, K_QP_ERASE),
    QP_KNOWN("mbm28f010", I_28F010, K_28F010_WRITE, K_QP_ERASE),
    QP_KNOWN("m28f101", I_28F010, K_28F010_WRITE, K_QP_ERASE),
    QP_KNOWN("m28f201", I_28F010, K_28F010_WRITE, K_QP_ERASE),
    QP_KNOWN("hn28f101", I_28F010 " " I_HN_VPP, K_HN_WRITE, K_HN_ERASE),
    QP_KNOWN("m5m28f101a", I_28F010, "erase_setup", K_QP_ERASE),
    AUTO_KNOWN("am28f010a", I_AMD_EMBEDDED, "", "", ""),
    AUTO_KNOWN("am28f020a", I_AMD_EMBEDDED, "", "", ""),
    AUTO_KNOWN("mx28f1000p", I_MX_AUTO, K_MX_POLL, K_MX_POLL, ""),
    AUTO_KNOWN("mx28f2000p", I_MX_AUTO, K_MX_POLL, K_MX_POLL, ""),
    AUTO_KNOWN("mx28f2000t", I_MX_AUTO, K_MX_POLL, K_MX_POLL, ""),
    {"sst28sf040a", OP_WRITE, I_SST28SF, "", "no SDP unprotect, 40H instead of 10H, and the write is refused without VPP",
     0, GUARD_FAILS},
    {"sst28sf040a", OP_ERASE, I_SST28SF, "", "no SDP unprotect, and the erase is refused without VPP", 0, GUARD_FAILS},
};

#undef WSM_WRITE_KNOWN
#undef WSM_ERASE_KNOWN
#undef WSM_BOOT_BLOCK_KNOWN
#undef QP_KNOWN
#undef AUTO_KNOWN

/* The model class of each spec. */
template <class Spec>
struct ChipOf;
template <>
struct ChipOf<QuickPulse28FSpec> {
    using type = QuickPulse28F;
};
template <>
struct ChipOf<Auto28FSpec> {
    using type = Auto28F;
};
template <>
struct ChipOf<Wsm28FSpec> {
    using type = Wsm28F;
};
template <>
struct ChipOf<Sst28SFSpec> {
    using type = Sst28SF;
};

/* Calls f with the spec of the part. */
template <class F>
static auto with_spec(const IntelPart& p, F f) -> decltype(f(p.qp())) {
    switch (p.model) {
        case MODEL_QP: return f(p.qp());
        case MODEL_AUTO: return f(p.au());
        case MODEL_WSM: return f(p.wsm());
        case MODEL_SST: break;
    }
    return f(p.sst());
}

/* The shared operation tests (_shared/ds_shared.h): the groups that
 * scripts/ds_shared_groups.py found in the trace run. */
static const std::vector<ds::SharedGroup> kShared = {
    {"read", "28f010", {"am28f010", "is28f010", "tms28f010a", "mbm28f010", "m28f101", "hn28f101", "m5m28f101a"}},
    {"read", "28f020", {"am28f020", "m28f201"}},
    {"read", "28f256a", {"am28f256"}},
    {"read", "28f512", {"am28f512"}},
    {"read", "am28f010a", {"mx28f1000p"}},
    {"read", "am28f020a", {"mx28f2000p", "mx28f2000t"}},
    {"read", "28f001bx_t", {"cat28f001p_t", "cat28f001p_b"}},
    {"write", "p28f020", {"am28f020", "m28f201"}},
    {"write", "p28f256a", {"am28f256"}},
    {"write", "p28f512", {"am28f512"}},
    {"write", "am28f010", {"is28f010", "tms28f010a", "mbm28f010", "m28f101"}},
    {"write", "mx28f2000p", {"mx28f2000t"}},
    {"write", "28f001bx", {"cat28f001p_t"}},
    {"erase", "p28f020", {"am28f020", "m28f201"}},
    {"erase", "p28f256a", {"am28f256"}},
    {"erase", "p28f512", {"am28f512"}},
    {"erase", "am28f010", {"is28f010", "tms28f010a", "mbm28f010", "m28f101", "m5m28f101a"}},
    {"erase", "mx28f2000p", {"mx28f2000t"}},
    {"erase", "28f001bx", {"cat28f001p_t"}},
};

static const IntelPart* find_part(const char* name) {
    for (const IntelPart& p : kIntelParts) {
        if (strcmp(p.name, name) == 0) return &p;
    }
    return nullptr;
}

/* The part table gives the part the operation. */
static bool has_op(const IntelPart& p, int op) {
    if (!(p.ops & (1u << op))) return false;
    if (op == OP_PIN_MAP) {
        /* The datasheet has no DIP package. */
        return with_spec(p, [](const auto& s) { return s.pinout.cite != nullptr; });
    }
    return true;
}

static int op_of(const char* name) {
    for (int op = 0; op < OP_COUNT; op++) {
        if (strcmp(kIntelOpName[op], name) == 0) return op;
    }
    return -1;
}

template <class Spec>
static uint32_t chip_id_of(const IntelPart& p, const Spec& spec) {
    return p.chip_id ? p.chip_id : (uint32_t)spec.manufacturer_id << 8 | spec.device_id;
}


/* All that the operation test sends to the firmware or attaches, and the
 * known failure entry on the shield of the test. */
static std::string share_key(const char* name, int op) {
    const IntelPart& p = *find_part(name);
    const Known* k = find_known(DS_KNOWN_LIST(kKnown), p.name, op);
    ds::ShareKey key;
    with_spec(p, [&](const auto& s) {
        key.row(*p.row).add(ds::wiring(s, *p.row)).add((uint64_t)op).add((uint64_t)p.model).add((uint64_t)s.size);
        if (op == OP_WRITE || op == OP_ERASE || op == OP_BOOT_BLOCK_WRITE || op == OP_CHECK_CHIP_ID) {
            key.add((uint64_t)p.vpp_mv);
        }
        if (op == OP_CHECK_CHIP_ID) key.add((uint64_t)chip_id_of(p, s));
        if (op == OP_BOOT_BLOCK_WRITE && p.wsm_checks) key.add((uint64_t)p.wsm_checks->boot_addr);
    });
    key.add(k ? k->issues : "").add(k ? k->keys : "").add((uint64_t)(k ? k->guard : 0));
    return key.bytes();
}

/* Each part of the groups has the operation in the part table. */
static void test_shared_groups_name_part_operations(void) {
    ds::assert_groups_name_parts(kShared, [](const char* name, const char* op) {
        const IntelPart* p = find_part(name);
        return p && op_of(op) >= 0 && has_op(*p, op_of(op));
    });
}

/* The command of the part's row, with the VPP of the part table. */
template <class Spec>
static Target part_target(const Spec& spec, const IntelPart& p) {
    return row_of(spec, *p.row).vpp((uint16_t)p.vpp_mv);
}

/* The datasheet pages of the write and the erase. */
static const char* write_cite(const QuickPulse28FSpec& s) {
    return s.cite_program;
}
static const char* write_cite(const Auto28FSpec& s) {
    return s.cite_program;
}
static const char* write_cite(const Sst28SFSpec& s) {
    return s.cite_sdp;
}
static const char* erase_cite(const QuickPulse28FSpec& s) {
    return s.cite_erase;
}
static const char* erase_cite(const Auto28FSpec& s) {
    return s.cite_erase;
}
static const char* erase_cite(const Sst28SFSpec& s) {
    return s.cite_sdp;
}

static const WsmChecks& wsm_checks(const IntelPart& p) {
    if (!p.wsm_checks) TEST_FAIL_MESSAGE("the part table gives this 28F001BX-kind part no checks");
    return *p.wsm_checks;
}

/* The guard check that a command reached a 28F010-kind part: with the rail
 * at VPE (I_VPE) the part ignores each command write (vpp_level). At VPPH,
 * the 28F001BX command (40H, or 20H D0H) reaches the part (erase_setup). A
 * part with an algorithm of its own has no such check. */
static void command_reached(const QuickPulse28F& chip) {
    TEST_ASSERT_TRUE_MESSAGE(chip.has("vpp_level") || chip.has("erase_setup"),
                             "non-vacuity: the 28F001BX command reached the part");
}
template <class Model>
static void command_reached(const Model&) {}

/* The guard check of the erase of a 28F010-kind part. */
static void not_erased(const QuickPulse28F& chip) {
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x5A, chip.mem[0], "the part is not erased");
}
template <class Model>
static void not_erased(const Model&) {}

/* The write of 256 bytes at 0x100 with the status register algorithm: each
 * byte programs, and the part is in read array mode at the end. The guard
 * checks that a program reached the part. */
static void part_write(const Wsm28FSpec& spec, const IntelPart& p, const Expect& e) {
    Wsm28F chip(spec);
    base_write(chip, part_target(spec, p), 0x100, 256, e);
    if (e.tracked) {
        TEST_ASSERT_TRUE_MESSAGE(chip.programs >= 1, "non-vacuity: a program reached the part");
    } else {
        TEST_ASSERT_TRUE_MESSAGE(chip.in_read_array_mode(), wsm_checks(p).write_end);
    }
}

/* The write of 16 bytes at 0x100 with the algorithm of the datasheet. */
template <class Spec>
static void part_write(const Spec& spec, const IntelPart& p, const Expect& e) {
    typename ChipOf<Spec>::type chip(spec);
    base_write(chip, part_target(spec, p), 0x100, 16, Expect(e).source(write_cite(spec)));
    if (e.tracked) {
        command_reached(chip);
    }
}

/* The erase of a part that holds 00H: the firmware reports an error, or each
 * block of the part is blank. The guard checks that an Erase Confirm reached
 * the part and that the main block is erased. */
static void part_erase(const Wsm28FSpec& spec, const IntelPart& p, const Expect& e) {
    Wsm28F chip(spec);
    Expect x = e;
    if (!e.tracked) {
        x.any();
    }
    base_erase(chip, part_target(spec, p), 0x00, x.source(wsm_checks(p).erase_cite));
    if (e.tracked) {
        TEST_ASSERT_TRUE_MESSAGE(chip.erases >= 1, "non-vacuity: an Erase Confirm reached the part");
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, chip.mem[0], "the main block is erased");
    }
}

/* The erase of a part that holds 5AH: each byte must read FFH. */
template <class Spec>
static void part_erase(const Spec& spec, const IntelPart& p, const Expect& e) {
    typename ChipOf<Spec>::type chip(spec);
    base_erase(chip, part_target(spec, p), 0x5A, Expect(e).source(erase_cite(spec)));
    if (e.tracked) {
        command_reached(chip);
        not_erased(chip);
    }
}

/* The write of 16 bytes in the boot block. It needs VPP and VHH at the same
 * time: a HARDWARE warning (I_BOOT_BLOCK). The write must fail. */
static void part_boot_block_write(const Wsm28FSpec& spec, const IntelPart& p, const Expect& e) {
    Wsm28F chip(spec);
    const WsmChecks& c = wsm_checks(p);
    base_write(chip, part_target(spec, p), c.boot_addr, 16, Expect(e).warn(I_BOOT_BLOCK).fails().source(c.boot_cite));
    c.boot_reached(chip, e.tracked != nullptr);
}

/* Only a 28F001BX-kind part has a boot block write. */
template <class Spec>
static void part_boot_block_write(const Spec&, const IntelPart&, const Expect&) {
    TEST_FAIL_MESSAGE("the part table gives a boot block write only to a 28F001BX-kind part");
}

/* The chip ID of a part that decodes 90H with VPP low. */
template <class Spec>
static void part_check_chip_id(const Spec& spec, const IntelPart& p, const Expect& e) {
    typename ChipOf<Spec>::type chip(spec);
    base_chip_id(chip, part_target(spec, p), chip_id_of(p, spec), e);
}

/* The chip ID of a part whose identifier command needs VPP high. The first
 * two array bytes are 00H, so they do not match the ID. */
template <class Spec>
static void vpp_id_check_chip_id(const Spec& spec, const IntelPart& p, const Expect& e, const std::string& cite) {
    typename ChipOf<Spec>::type chip(spec);
    memset(chip.mem.data(), 0x00, 2);
    base_chip_id(chip, part_target(spec, p), chip_id_of(p, spec), Expect(e).source(cite.c_str()));
}

static void part_check_chip_id(const QuickPulse28FSpec& spec, const IntelPart& p, const Expect& e) {
    vpp_id_check_chip_id(spec, p, e, std::string(spec.cite_id) + ": with VPP low the 90H command is not decoded");
}

static void part_check_chip_id(const Auto28FSpec& spec, const IntelPart& p, const Expect& e) {
    vpp_id_check_chip_id(spec, p, e,
                         std::string(spec.cite_cmd) + ": with VPP low the command register does not decode 90H");
}

/* The read of the row, as the host sends it. */
template <class Spec>
static void part_read(const Spec& spec, const IntelPart& p, const Expect& e) {
    typename ChipOf<Spec>::type chip(spec);
    base_read(chip, row_of(spec, *p.row), read_cite(spec), e);
}

/* The test of one part operation. */
static void part_test(const IntelPart& p, int op, const Known* k, bool guard) {
    const Expect e = expect_for(k, guard);
    with_spec(p, [&](const auto& spec) {
        switch (op) {
            case OP_WRITE: part_write(spec, p, e); break;
            case OP_ERASE: part_erase(spec, p, e); break;
            case OP_CHECK_CHIP_ID: part_check_chip_id(spec, p, e); break;
            case OP_READ: part_read(spec, p, e); break;
            /* The pinout cite: the Pinout of the spec (intel28f_parts.h). */
            case OP_PIN_MAP: assert_pin_map(spec, *p.row); break;
            case OP_BOOT_BLOCK_WRITE: part_boot_block_write(spec, p, e); break;
            default: break;
        }
    });
}

/* ---- The scenario tests ------------------------------------------------- */

/* 28F001BX.pdf p. 32 10.7 "Erase and Programming Performance": main block
 * erase 20.9 s max. A part that erases within the maximum is a good part.
 * The guard checks that an Erase Confirm reached the part. */
static void slow_erase(const Known* k, bool guard) {
    Wsm28FSpec slow = P28F001BX_T;
    slow.main_erase_us = 20900000ULL;
    Wsm28F chip(slow);
    base_erase(chip, row_of(slow, HOST_P28F001BX_T), 0x00,
               expect_for(k, guard).no_data().source(
                   "28F001BX.pdf p.32: main block erase max 20.9 s; the firmware gave up first"));
    if (guard) {
        TEST_ASSERT_TRUE_MESSAGE(chip.erases >= 1, "non-vacuity: an Erase Confirm reached the part");
    } else {
        TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
    }
}

/* 28F001BX.pdf p. 16 Table 4: SR.3 = 1, "VPP Low Detect; Operation Abort".
 * The write must fail. */
static void test_28f001bx_vpp_low_status_fails_the_write(void) {
    Wsm28F chip(P28F001BX_T);
    chip.vpp_pin_open = true;
    base_write(chip, row_of(P28F001BX_T, HOST_P28F001BX_T), 0, 4,
               Expect().fails().source("28F001BX.pdf p.16 Table 4: SR.3 = VPP low"));
}

/* 28F001BX.pdf p. 19 Figure 8: SR.4 = 1 is "Byte Program Error". The write
 * must fail. The guard checks that a program reached the part. */
static void program_error(const Known* k, bool guard) {
    Wsm28F chip(P28F001BX_T);
    chip.failing_addresses.insert(2);
    base_write(chip, row_of(P28F001BX_T, HOST_P28F001BX_T), 0, 8,
               expect_for(k, guard).fails().source("28F001BX.pdf p.19 Figure 8: SR.4 = byte program error"));
    if (guard) {
        TEST_ASSERT_TRUE_MESSAGE(chip.programs >= 1, "non-vacuity: a program reached the part");
    }
}

/* 28F010.pdf p. 11 Figure 5 "Quick Pulse Programming Algorithm": 40H, PA/PD,
 * wait tWHWH1 (10 us), C0H (Program Verify), wait tWHGL, read and compare,
 * up to 25 pulses; then 00H (read). The part has no status register.
 * 28F010.pdf p. 12 Figure 6 "Quick Erase Algorithm": program every byte to
 * 00H, then 20H 20H, wait tWHWH2 (9.5 ms), A0H at the address to verify,
 * wait tWHGL, read FFH, up to 1000 pulses. p. 8 Table 3: the erase command is
 * 20H then 20H. The part table gives the 28F010 no write and no erase: these
 * scenarios are its write and erase tests. */
static void p28f010_test(int op, const Known* k, bool guard) {
    part_test(*find_part("28f010"), op, k, guard);
}

static void run_scenarios(void) {
    run_known("test_28f001bx_main_block_erase_that_takes_the_datasheet_maximum_succeeds",
              "test_28f001bx_slow_erase_breaks_only_tracked_rules", DS_KNOWN_LIST(kKnown), "28f001bx", SC_SLOW_ERASE,
              slow_erase, __LINE__);
    RUN_TEST(test_28f001bx_vpp_low_status_fails_the_write);
    run_known("test_28f001bx_program_error_fails_the_write", "test_28f001bx_program_error_breaks_only_tracked_rules",
              DS_KNOWN_LIST(kKnown), "28f001bx", SC_PROGRAM_ERROR, program_error, __LINE__);
    run_known("test_28f010_write_with_quick_pulse_programming", "test_28f010_write_breaks_only_tracked_rules",
              DS_KNOWN_LIST(kKnown), "28f010", OP_WRITE,
              [](const Known* k, bool guard) { p28f010_test(OP_WRITE, k, guard); }, __LINE__);
    run_known("test_28f010_erase_with_quick_erase", "test_28f010_erase_breaks_only_tracked_rules",
              DS_KNOWN_LIST(kKnown), "28f010", OP_ERASE,
              [](const Known* k, bool guard) { p28f010_test(OP_ERASE, k, guard); }, __LINE__);
}

static void run_part_tests(void) {
    static const Sharing sharing{&kShared, share_key};
    RUN_TEST(test_shared_groups_name_part_operations);
    run_part_table(kIntelParts, kIntelOpName, OP_COUNT, DS_KNOWN_LIST(kKnown), has_op, part_test, __LINE__,
                   &sharing);
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv)) return r;
    UNITY_BEGIN();
    run_scenarios();
    run_part_tests();
    return UNITY_END();
}
