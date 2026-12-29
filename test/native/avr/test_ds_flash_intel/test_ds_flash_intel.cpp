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
 * The parts of Memory_Datasheets/ folders 35, 37 and 48 that have a row
 * also have tests here: twenty-one 28F010-kind parts (intel28f_parts.h),
 * the P28F001BX-B, and the CAT28F001P-T and -B (28F001BX kind).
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

/* 28F001BX.pdf p. 12 note 8: a boot block write needs VPP and VHH at the
 * same time. The shield has one rail. */
#define I_BOOT_BLOCK "#263"

/* An identifier that needs VPP = VCC on pin 1 while A9 is at VID. On Rev 2.x
 * pin 1 of a 32-pin part is the P1 switch output: the rail or 0 V. */
#define I_IDVPP "#254"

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
 *   boot_block_write
 *                  base_write of 16 bytes in the boot block
 *
 * The 28F001BX-kind parts (Wsm28F) have the status register algorithm:
 * 28F001BX.pdf p. 19 Figure 8 for the write, p. 15 4.5 for the erase.
 *
 * Twenty-one 28F010-kind parts (QuickPulse28F) have the tests of the 28F010:
 * Quick Pulse Programming, Quick Erase, and the identifier command (90H; 80H
 * on the Intel M28F256), which needs VPP high.
 *
 * The rows of the auto28f.h and sst28sf.h parts give protocol 0x10, but each
 * part has its own algorithm. The tests run the algorithm of the datasheet
 * against the firmware, with the pin map of the row.
 *
 * Each operation runs once for each chip group (_shared/ds_groups.json).
 * ---------------------------------------------------------------------- */

enum IntelOp { OP_WRITE, OP_ERASE, OP_CHECK_CHIP_ID, OP_READ, OP_BOOT_BLOCK_WRITE, OP_COUNT };
static const char* const kIntelOpName[OP_COUNT] = {"write", "erase", "check_chip_id", "read", "boot_block_write"};

/* The model class of a part. */
enum IntelModel {
    MODEL_QP,   /* QuickPulse28F (intel28f.h) */
    MODEL_AUTO, /* Auto28F (auto28f.h) */
    MODEL_WSM,  /* Wsm28F (intel28f.h) */
    MODEL_SST,  /* Sst28SF (sst28sf.h) */
};

#define OPS_PROGRAM ((1u << OP_WRITE) | (1u << OP_ERASE) | (1u << OP_CHECK_CHIP_ID))
#define OPS_ID (1u << OP_CHECK_CHIP_ID)
#define OPS_READ (1u << OP_READ)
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
     * failed write, and the check that the write reached the part (nullptr:
     * no check). */
    uint32_t boot_addr;
    const char* boot_cite;
    void (*boot_reached)(const Wsm28F& chip);
};

/* 28F001BX.pdf p. 12 Table 2 note 8: "Program or erase the boot block by
 * holding RP# at VHH or toggling OE# to VHH". p. 4 (revision -006): with RP#
 * at VIH a boot block program sets the program status bit. The program needs
 * VPP on the VPP pin and VHH (VPE) on /OE at the same time. The shield has
 * one rail and no route to RP#, so this is a HARDWARE warning. The firmware
 * must report the failed program (SR.4). */
static void p28f001bx_boot_reached(const Wsm28F& chip) {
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

/* The 28F001BX-B: the same algorithm and commands as the -T part. p. 11
 * Figure 7: the boot block of the -B part is at 00000H-01FFFH, so 0x100 is
 * in it; p. 12 note 8 as for the -T part. */
static const WsmChecks kWsm28F001BXB = {
    "28F001BX.pdf p.19 Figure 8: end in read array mode",
    "28F001BX.pdf p.15: one block per erase",
    0x100,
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
static const WsmChecks kWsmCat28F001PB = {
    nullptr,
    nullptr,
    /* CAT28F001P-B: the boot block is at the bottom (p.1), so 0x100 is in it. */
    0x100,
    "SR.4 must fail the write",
    nullptr,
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
    /* Memory_Datasheets/48/CAT28F010.pdf p.2 Pin Configuration (DIP Package). */
    {"cat28f010", QP_SPEC(cat28f010), &HOST_CAT28F010, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/48/CAT28F020.pdf p.2 Pin Configuration (DIP Package). */
    {"cat28f020", QP_SPEC(cat28f020), &HOST_CAT28F020, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/48/CAT28F512.pdf p.2 Pin Configuration (DIP Package). */
    {"cat28f512", QP_SPEC(cat28f512), &HOST_CAT28F512, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/48/IS28F020.pdf p.2 Pin Configurations (32-Pin DIP). */
    {"is28f020", QP_SPEC(is28f020), &HOST_IS28F020, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/48/M28F256.pdf p.2 Figure 2A DIP Pin Connections. */
    {"m28f256", QP_SPEC(m28f256), &HOST_M28F256, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/48/M28F512.pdf p.2 Figure 2A DIP Pin Connections. */
    {"m28f512", QP_SPEC(m28f512), &HOST_M28F512, OPS_PROGRAM | OPS_READ, 12000, 0},
    /* Memory_Datasheets/48/M28F256-INTEL.pdf p.2 Figure 2 (MD28F256);
     * p.1 12.75V VPP, p.13 VPPH 12.50-13.00 V. */
    {"m28f256_intel", QP_SPEC(m28f256_intel), &HOST_M28F256_INTEL, OPS_PROGRAM | OPS_READ, 12750, 0},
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
    /* 28F001BX.pdf p. 12: 89H at 00000H and 95H at 00001H on the -B part.
     * 28F001BX.pdf p.8 Figure 2 DIP Pin Configuration. */
    {"28f001bx_b", WSM_SPEC(p28f001bx_b), &HOST_P28F001BX_B,
     OPS_WSM_PROGRAM | OPS_ID | OPS_BOOT_BLOCK | OPS_READ, 12000, 0x8995, &kWsm28F001BXB},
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

static const IntelPart* find_part(const char* name) {
    for (const IntelPart& p : kIntelParts) {
        if (strcmp(p.name, name) == 0) return &p;
    }
    return nullptr;
}

/* The part table gives the part the operation. */
static bool has_op(const IntelPart& p, int op) {
    return (p.ops & (1u << op)) != 0;
}

template <class Spec>
static uint32_t chip_id_of(const IntelPart& p, const Spec& spec) {
    return p.chip_id ? p.chip_id : (uint32_t)spec.manufacturer_id << 8 | spec.device_id;
}


/* The VPP of a part table row is in the VPPH limits of the datasheet, when
 * the spec gives them. */
static void check_vpph(const QuickPulse28FSpec& spec, const IntelPart& p) {
    if (!spec.vpph_min_mv) return;
    char msg[192];
    snprintf(msg, sizeof msg, "%s: the part table gives VPP %lu mV; %s", spec.part, (unsigned long)p.vpp_mv,
             spec.cite_vpph);
    TEST_ASSERT_TRUE_MESSAGE(p.vpp_mv >= spec.vpph_min_mv && p.vpp_mv <= spec.vpph_max_mv, msg);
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

/* The write of 256 bytes at 0x100 with the status register algorithm: each
 * byte programs, and the part is in read array mode at the end. On a part
 * with the boot block at the bottom (28F001BX.pdf p.11 Figure 7), 0x100 is in
 * the boot block: the write needs VHH (I_BOOT_BLOCK) and must fail. */
static void part_write(const Wsm28FSpec& spec, const IntelPart& p, const Expect& e) {
    Wsm28F chip(spec);
    const Expect boot = Expect(e).warn(I_BOOT_BLOCK).fails().source(wsm_checks(p).boot_cite);
    base_write(chip, part_target(spec, p), 0x100, 256, spec.top_boot ? e : boot);
    if (spec.top_boot) TEST_ASSERT_TRUE_MESSAGE(chip.in_read_array_mode(), wsm_checks(p).write_end);
}

/* The write of 16 bytes at 0x100 with the algorithm of the datasheet. */
template <class Spec>
static void part_write(const Spec& spec, const IntelPart& p, const Expect& e) {
    typename ChipOf<Spec>::type chip(spec);
    base_write(chip, part_target(spec, p), 0x100, 16, Expect(e).source(write_cite(spec)));
}

/* The erase of a part that holds 00H: the firmware reports an error, or each
 * block of the part is blank. On a part with the boot block at the bottom
 * (28F001BX.pdf p.11 Figure 7), the erase at address 0 is a boot block erase:
 * it needs VHH (I_BOOT_BLOCK). */
static void part_erase(const Wsm28FSpec& spec, const IntelPart& p, const Expect& e) {
    Wsm28F chip(spec);
    Expect x = Expect(e).any().source(wsm_checks(p).erase_cite);
    if (!spec.top_boot) x.warn(I_BOOT_BLOCK);
    base_erase(chip, part_target(spec, p), 0x00, x);
}

/* The erase of a part that holds 5AH: each byte must read FFH. */
template <class Spec>
static void part_erase(const Spec& spec, const IntelPart& p, const Expect& e) {
    typename ChipOf<Spec>::type chip(spec);
    base_erase(chip, part_target(spec, p), 0x5A, Expect(e).source(erase_cite(spec)));
}

/* The write of 16 bytes in the boot block. It needs VPP and VHH at the same
 * time: a HARDWARE warning (I_BOOT_BLOCK). The write must fail. */
static void part_boot_block_write(const Wsm28FSpec& spec, const IntelPart& p, const Expect& e) {
    Wsm28F chip(spec);
    const WsmChecks& c = wsm_checks(p);
    base_write(chip, part_target(spec, p), c.boot_addr, 16, Expect(e).warn(I_BOOT_BLOCK).fails().source(c.boot_cite));
    if (c.boot_reached) c.boot_reached(chip);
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
    Expect expect(e);
    if (spec.id_vpp == ID_VPP_HIGH) {
        expect.warn(I_IDVPP);
    }
    base_chip_id(chip, part_target(spec, p), chip_id_of(p, spec), expect.source(cite.c_str()));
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
static void part_test(const IntelPart& p, int op) {
    const Expect e;
    with_spec(p, [&](const auto& spec) {
        switch (op) {
            case OP_WRITE: part_write(spec, p, e); break;
            case OP_ERASE: part_erase(spec, p, e); break;
            case OP_CHECK_CHIP_ID: part_check_chip_id(spec, p, e); break;
            case OP_READ: part_read(spec, p, e); break;
            case OP_BOOT_BLOCK_WRITE: part_boot_block_write(spec, p, e); break;
            default: break;
        }
    });
}

/* ---- The scenario tests ------------------------------------------------- */

/* 28F001BX.pdf p. 32 10.7 "Erase and Programming Performance": main block
 * erase 20.9 s max. A part that erases within the maximum is a good part.
 */
static void test_28f001bx_main_block_erase_that_takes_the_datasheet_maximum_succeeds(void) {
    Wsm28FSpec slow = P28F001BX_T;
    slow.main_erase_us = 20900000ULL;
    Wsm28F chip(slow);
    base_erase(chip, row_of(slow, HOST_P28F001BX_T), 0x00,
               Expect().no_data().source(
                   "28F001BX.pdf p.32: main block erase max 20.9 s; the firmware gave up first"));
    TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[0]);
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
 * must fail. */
static void test_28f001bx_program_error_fails_the_write(void) {
    Wsm28F chip(P28F001BX_T);
    chip.failing_addresses.insert(2);
    base_write(chip, row_of(P28F001BX_T, HOST_P28F001BX_T), 0, 8,
               Expect().fails().source("28F001BX.pdf p.19 Figure 8: SR.4 = byte program error"));
    TEST_ASSERT_TRUE_MESSAGE(chip.programs >= 1, "non-vacuity: a program reached the part");
}

/* 28F010.pdf p. 11 Figure 5 "Quick Pulse Programming Algorithm": 40H, PA/PD,
 * wait tWHWH1 (10 us), C0H (Program Verify), wait tWHGL, read and compare,
 * up to 25 pulses; then 00H (read). The part has no status register.
 * 28F010.pdf p. 12 Figure 6 "Quick Erase Algorithm": program every byte to
 * 00H, then 20H 20H, wait tWHWH2 (9.5 ms), A0H at the address to verify,
 * wait tWHGL, read FFH, up to 1000 pulses. p. 8 Table 3: the erase command is
 * 20H then 20H. The part table gives the 28F010 no write and no erase: these
 * scenarios are its write and erase tests. */
static void test_28f010_write_with_quick_pulse_programming(void) {
    part_test(*find_part("28f010"), OP_WRITE);
}

static void test_28f010_erase_with_quick_erase(void) {
    part_test(*find_part("28f010"), OP_ERASE);
}

/* M28F256-INTEL.pdf p.13, p.14: VPPH 12.50 V to 13.00 V. The socket gives
 * the VPP level and not a voltage, so the write, erase and chip ID tests of
 * the part table do not see the VPP value that they send: this test checks it. */
static void test_m28f256_intel_vpp_is_in_vpph(void) {
    const IntelPart& p = *find_part("m28f256_intel");
    check_vpph(p.qp(), p);
}

static void run_scenarios(void) {
    RUN_GROUP_TEST(test_28f001bx_main_block_erase_that_takes_the_datasheet_maximum_succeeds, HOST_P28F001BX_T, "erase");
    RUN_GROUP_TEST(test_28f001bx_vpp_low_status_fails_the_write, HOST_P28F001BX_T, "write");
    RUN_GROUP_TEST(test_28f001bx_program_error_fails_the_write, HOST_P28F001BX_T, "write");
    RUN_GROUP_TEST(test_28f010_write_with_quick_pulse_programming, HOST_P28F010, "write");
    RUN_GROUP_TEST(test_28f010_erase_with_quick_erase, HOST_P28F010, "erase");
    RUN_GROUP_TEST(test_m28f256_intel_vpp_is_in_vpph, HOST_M28F256_INTEL, "write");
}

static void run_part_tests(void) {
    run_part_table(kIntelParts, kIntelOpName, OP_COUNT, has_op, part_test, __LINE__);
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv, ds::FIRMWARE_SUITE)) return r;
    UNITY_BEGIN();
    run_scenarios();
    run_part_tests();
    report_untested_groups();
    return ds::end_tests();
}
