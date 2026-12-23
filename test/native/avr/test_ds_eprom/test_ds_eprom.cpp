/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Protocols 0x07 (28-pin EPROM) and 0x08 (32-pin EPROM), configure_eprom,
 * against the datasheet models (_shared/ds_models/eprom27.h, specs and
 * feature matrix in eprom27_parts.h) of the ST M27C512 and M27C1001, the
 * Intel 2764A and the Winbond W27C512, and of the parts of
 * Memory_Datasheets/ folders 18, 20, 21, 23, 24 and 26 (AMD AM27C64,
 * AM27C128, AM27C256, AM27C020, AM27C080; ST M27C256B, M27C801; Macronix
 * MX27C1000A, MX27C4000A; Intel 2764, 27128; NEC uPD2764), and folders 19,
 * 22 and 25 (Intel 27011, Atmel AT27C011; SST27SF256/512/010/020; Macronix
 * MX26C1000A, MX26C4000B, and the MX26C2000B on the command-register model
 * of intel28f.h).
 *
 * Each test runs the real handler through the virtual socket and asserts what
 * the datasheet requires. Every voltage is correct: a pin is at LOGIC_LOW,
 * LOGIC_HIGH, VPP or VPE, and the latch bits select the level of the rail
 * (_shared/ds_socket.h). The clock checks only minimum times.
 *
 * A datasheet rule is a hard rule: a test that the firmware fails is a known
 * failure with its GitHub issue, and its assertions stay strict. A HARDWARE
 * rule (a level that the shield cannot make or cannot route to the pin) is a
 * warning: the test prints it and passes.
 */

#include <initializer_list>
#include <string>
#include <vector>

#include "../_shared/ds_part_table.h"
#include "../_shared/host_pin_maps.h"
#include "../_shared/ds_models/eprom27_parts.h"
#include "../_shared/ds_models/intel28f_parts.h"

using namespace ds;

/* The issues of the known failures, the rule keys that each tracks, and the
 * reasons that more than one test gives. */
/* HARDWARE: PRESTO IIB MARGIN MODE needs A9 at VPE and VPP on G at the same
 * time, and the shield has one rail (M27C512, M27C801). A warning. */
#define I_MARGIN "#250"
#define I_HOLD "#251" /* data hold and VPP recovery after the pulse */
#define K_HOLD "tDH tVR"
#define I_PGM "#252" /* pulse on /CE with /PGM low (tCES); verify with VPP off (verify_mode) */
#define K_PGM "tCES verify_mode"
#define I_IDVPP "#254" /* identifier with VPP not at VCC: the Rev 2.x pin-1 node (HARDWARE) */
#define I_ERASE "#255" /* W27C512 erase pins and erase verify */
#define K_ERASE "erase_pins erase_verify"
#define K_VERIFY "verify_mode"
#define I_DB27 "#290" /* 2764 and M27C256B(2) rows: chip IDs that are not in the datasheet */
#define I_CONT "#291" /* 27256 kind: data driven with /OE low and VPP on */
#define K_CONT "bus_contention"
#define I_P1READ "#293" /* 32-pin VPP-on-pin-1 parts: reads in the write with pin 1 at 0 V */
#define K_P1READ "vpp_level"
#define I_INTEL "#289" /* 0x07: 25 pulses and no overprogram pulse; 2764 kind: 15, then 4X ms */
#define K_INTEL "max_pulses tOPW overprogram"
#define I_PAGE "#294" /* 27011, AT27C011: the page register is never written */
#define I_SSTDB "#295" /* SST27SF rows: pulse 50 us, TPW is 20-30 us */
#define K_SSTDB "tPW max_pulses"
#define I_MXDB "#296" /* the MX26C2000 row on a 27C protocol */
#define K_MX2000 "vpp_level reserved_command"
#define R_MX2000 "the row uses 27C pulses (0x08); the part needs the 28F010 commands at VPPH"
#define I_ERASE2 "#297" /* SST27SF, MX26C erase: HV off with the pulse, /CE pulse, 100 ms, no PROGRAM ALL 0 */
#define K_ERASE2 "tVPH tA9H tCEH tPWE preprogram"
#define K_ERASE_V "erase_verify erase_verify_mode"
#define K_HOLD_A "tAH"
#define I_PWR "#303" /* Rev 2.x: VCC of a 28-pin part rises with the first address of a command */
#define R_PUR "Rev 2.x: VCC rises with the first address, and the read comes before tPUR"
#define I_NEW_VPE "#310" /* 2764, 27128, uPD2764: the program pulse on the rail without the drop bit (VPE) */
#define R_M27C512 "tDH and tVR not guaranteed"
#define R_PGM "pulse on /CE with /PGM low; verify with VPP off; tDH not guaranteed"

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

/* ---- The write tests ------------------------------------------------------ */

/* The write of a write test: len bytes of pattern() at the start. The byte at
 * start + slow needs `pulses` pulses (0: each byte needs one pulse). */
struct WriteRun {
    uint32_t len;
    uint32_t slow;
    uint32_t pulses;
};

/* The write tests of a part. */
struct WriteForm {
    WriteRun strict;         /* the write of the strict test */
    WriteRun guard;          /* the write of the guard */
    bool margin;             /* the tests print the HARDWARE warning of MARGIN MODE (I_MARGIN) */
    const char* pulses_cite; /* the guard of a write that programs asserts that the slow byte gets exactly
                                `pulses` pulses, with this cite (nullptr: no such check) */
};

/* M27C512.pdf p.7 Figure 4 (PRESTO IIB): SET MARGIN MODE, then 100 us pulses
 * on E with a verify after each, at most 25, then RESET MARGIN MODE and the
 * final check. p.16 Table 13: the AC programming times. The strict test
 * writes 64 bytes. The guard writes 16 bytes: only the tracked rules break,
 * every byte programs, and the slow byte gets exactly three pulses. */
static const WriteForm kPrestoIIB = {{64, 0, 0}, {16, 3, 3}, true,
                                     "M27C512.pdf p.7 Figure 4: a verify after each pulse"};

/* M27C1001.pdf p.9 2.5: program is "E at VIL and P pulsed to VIL". p.17
 * Table 11: tELPL (E low to P low) 2 us min. p.10 2.8: verify with P at VIH
 * and VPP at 12.75 V. The strict test writes 32 bytes. The guard writes 4
 * bytes: only the tracked rules break, the pulses program nothing, so the
 * flow ends at FAIL. */
static const WriteForm kPrestoII = {{32, 0, 0}, {4, 0, 0}, false, nullptr};

/* 2764A.pdf p.5 and p.9: the pulse is on PGM with CE low; the verify is with
 * PGM high and Vpp at 12.5 V; after a byte verifies at X initial 1 ms pulses,
 * one overprogram pulse of 3X ms (p.8: tOPW 2.85-78.75 ms). The third byte
 * needs two pulses. The strict test writes 8 bytes. The guard writes 4
 * bytes: only the tracked rules break, the pulses program nothing, so the
 * flow ends at FAIL. */
static const WriteForm kInteligent = {{8, 2, 2}, {4, 2, 2}, false, nullptr};

/* ---- The part table -------------------------------------------------------
 *
 * Each part of kEpromParts gets one test for each operation in its ops,
 * test_<part>_<operation>:
 *
 *   write                          base_write() of the part's WriteForm
 *                                  (write_form(): by default 16 bytes at the
 *                                  start; the fourth byte needs three pulses)
 *   write_in_page_7                the same write at page7_start
 *   write_at_25us                  only the guard: the write with
 *                                  guard_pulse_us pulses
 *   check_chip_id                  base_chip_id() with chip_id
 *   erase                          base_erase() of a part that holds 00h in
 *                                  every byte
 *   read                           base_read() of the whole row: the read
 *                                  row of the mode table (spec.cite_modes)
 *   pin_map_matches_the_datasheet  the row puts each pin where the DIP
 *                                  drawing of the datasheet has it
 *
 * Each command is the command of the part's database row (row_of()): the
 * protocol, the pin map of the row (HOST_<part>, _shared/host_pin_maps.h),
 * the database VPP (chip_database.json "vpp_mv": the firmware selects the
 * rail level from it, eprom.cpp eprom_hv_route_mask; the host has no chip-ID
 * voltage for these rows, so the chip-ID command also gets it), the pulse
 * time and the flags of the row. The model is wired from the datasheet
 * pinout of the spec (ds::wiring).
 *
 * A part of the command-register model (MODEL_QP28F) gets the same base
 * tests on QuickPulse28F.
 *
 * A part operation that the firmware does not do as the datasheet shows is
 * in kKnown. That operation is a known failure, and it gets a guard
 * (_breaks_only_tracked_rules) that runs in every run of the suites.
 * ---------------------------------------------------------------------- */

enum EpromOp {
    OP_WRITE,
    OP_WRITE_IN_PAGE_7,
    OP_WRITE_AT_25US,
    OP_CHECK_CHIP_ID,
    OP_ERASE,
    OP_READ,
    OP_PIN_MAP,
    OP_COUNT
};
static const char* const kEpromOpName[OP_COUNT] = {"write", "write_in_page_7", "write_at_25us", "check_chip_id",
                                                   "erase", "read",            "pin_map_matches_the_datasheet"};
#define OPS(...) ops_mask({__VA_ARGS__})
static constexpr unsigned ops_mask(std::initializer_list<EpromOp> ops) {
    unsigned m = 0;
    for (EpromOp op : ops) m |= 1u << op;
    return m;
}

/* An operation that has only its guard: the write test of the part is its
 * strict test. */
static bool guard_only(int op) {
    return op == OP_WRITE_AT_25US;
}

/* The model class of a part. */
enum EpromModel {
    MODEL_EPROM27, /* Eprom27 (eprom27.h) */
    MODEL_QP28F,   /* QuickPulse28F (intel28f.h) */
};

#define E27(spec) MODEL_EPROM27, spec, nullptr
#define QP28F(spec) MODEL_QP28F, nullptr, spec
/* The database row: the protocol, the pin map, VPP, the pulse, where the
 * test writes start, and the flags of the row (ds_harness.h). */
#define ROW(protocol, row, vpp_mv, pulse_us, start, db_flags) protocol, row, vpp_mv, pulse_us, start, db_flags

struct EpromPart {
    const char* name;
    EpromModel model;
    const EpromSpec& (*spec)();       /* MODEL_EPROM27 */
    const QuickPulse28FSpec& (*qp)(); /* MODEL_QP28F */
    uint8_t protocol;
    const HostRow* row;      /* the part's database row */
    uint16_t vpp_mv;         /* the database VPP of the row */
    uint32_t pulse_us;       /* the database pulse of the row */
    uint32_t start;          /* the first address of the write */
    uint16_t db_flags;       /* the flags of the database row */
    unsigned ops;            /* the operations of the part (OPS) */
    uint16_t chip_id;        /* check_chip_id: the chip ID of the row */
    uint32_t page7_start;    /* write_in_page_7: the first address of the write */
    uint32_t guard_pulse_us; /* write_at_25us: the pulse time */
    const WriteForm* write;  /* MODEL_EPROM27 write: the write tests (nullptr: write_form() gives the generic
                                write) */
    const char* one_erase;   /* MODEL_EPROM27 erase: the cite of an erase of exactly one pulse (nullptr: no check
                                of the count) */
    const char* read_cite;   /* read: the cite of the read check (nullptr: read_cite() of the spec) */
};

#define READS OP_READ, OP_PIN_MAP

static const EpromPart kEpromParts[] = {
    /* Write: M27C512.pdf p.7 Figure 4 (PRESTO IIB, kPrestoIIB), p.16 Table
     * 13. M27C512.pdf p.8 2.9 "Electronic Signature": A9 at VID 11.5-12.5 V
     * (p.14 Table 11), A0 selects the manufacturer (20h) or the device (3Dh)
     * code, all other address lines at VIL. Pin map: M27C512.pdf p.4 Figure
     * 2 DIP connections. */
    {"m27c512", E27(m27c512), ROW(PROTO_EPROM_28PIN, &HOST_M27C512, 13000, 100, 0x1000, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x203D, 0, 0, &kPrestoIIB},
    /* Write: M27C1001.pdf p.9 2.5, p.10 2.8, p.17 Table 11 (PRESTO II,
     * kPrestoII). M27C1001.pdf p.10 2.9: A9 at VID 11.5-12.5 V with VPP =
     * VCC. Pin map: M27C1001.pdf p.6 Figure 2 DIP Connections. */
    {"m27c1001", E27(m27c1001), ROW(PROTO_EPROM_32PIN, &HOST_M27C1001, 13000, 100, 0x1FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x2005, 0, 0, &kPrestoII},
    /* Write: 2764A.pdf p.5, p.8 and p.9 (inteligent Programming,
     * kInteligent). Pin map: 2764A.pdf p.1 Figure 2 Pin Configurations. */
    {"2764a", E27(i2764a), ROW(PROTO_EPROM_28PIN, &HOST_I2764A, 12000, 1000, 0x0100, DB_FLAGS_NONE),
     OPS(OP_WRITE, READS), 0, 0, 0, &kInteligent},
    /* Erase: W27C512.pdf p.2 "Erase Mode", p.7 TPWE 95-105 ms and p.12 Smart
     * Erase: OE/VPP and A9 at 14 V, address pins low, data pins high, one CE
     * low pulse, then the erase verify of every byte. The row has no erase
     * voltage (firestarter_app database.py operation-voltages): the erase
     * command also gets the database VPP. Pin map: W27C512.pdf p.1 PIN
     * CONFIGURATIONS (28-pin DIP). */
    {"w27c512", E27(w27c512), ROW(PROTO_EPROM_28PIN, &HOST_W27C512, 12000, 100, 0, DB_FLAGS_ERASABLE),
     OPS(OP_ERASE, READS), 0, 0, 0, nullptr, "W27C512.pdf p.2: one erase pulse"},
    /* The parts of Memory_Datasheets/ folders 18, 20, 21, 23, 24 and 26 with
     * their database rows (chip_database.json). The writes start near the top
     * of the part, so the highest address lines change. */
    /* Memory_Datasheets/18/AM27C256.pdf p.5 (Flashrite: 100 us /CE pulses with /OE at VIH, a verify
     * after each with /CE at VIH, /OE at VIL and VPP 12.75 V) and p.6 (the mode
     * table). Chip ID: Memory_Datasheets/18/AM27C256.pdf p.5, p.6: A9 at VH 11.5-12.5 V, codes 01h 10h.
     * Pin map: Memory_Datasheets/18/AM27C256.pdf p.2 CONNECTION DIAGRAMS (DIP). */
    {"am27c256", E27(am27c256), ROW(PROTO_EPROM_28PIN, &HOST_AM27C256, 13000, 100, 0x7F00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x0110},
    /* Memory_Datasheets/18/M27C256B.pdf p.10 Figure 4 (PRESTO II: 100 us /E pulses with /G at VIH, at
     * most 25, a verify after each with /E at VIH; CHECK ALL BYTES at 6 V and
     * 4.2 V), p.11 Table 2, p.18 Table 11. Chip ID: Memory_Datasheets/18/M27C256B.pdf p.10, p.11
     * Table 3: A9 at VID, VCC = VPP = 5 V, codes 20h 8Dh. Pin map: Memory_Datasheets/18/M27C256B.pdf
     * p.6 Figure 2 DIP connections. */
    {"m27c256b", E27(m27c256b), ROW(PROTO_EPROM_28PIN, &HOST_M27C256B, 13000, 100, 0x7F00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x208D},
    /* The ST M27C256B(2) row: chip ID 158Ch. Memory_Datasheets/18/M27C256B.pdf p.11 Table 3 gives
     * 20h 8Dh only. */
    {"m27c256b_2", E27(m27c256b), ROW(PROTO_EPROM_28PIN, &HOST_M27C256B, 13000, 100, 0x7F00, DB_FLAGS_NONE),
     OPS(OP_CHECK_CHIP_ID), 0x158C},
    /* Memory_Datasheets/20/AM27C128.pdf p.5, p.6: 100 us pulses (the overlap of CE# and PGM# at VIL),
     * the verify with VPP 12.75 V. Pin map: Memory_Datasheets/20/AM27C128.pdf p.2 CONNECTION
     * DIAGRAMS (DIP). */
    {"am27c128", E27(am27c128), ROW(PROTO_EPROM_28PIN, &HOST_AM27C128, 13000, 100, 0x3F00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x0116},
    /* Memory_Datasheets/20/AM27C64.pdf p.5, p.6: as the AM27C128. Pin map:
     * Memory_Datasheets/20/AM27C64.pdf p.2 CONNECTION DIAGRAMS (DIP). */
    {"am27c64", E27(am27c64), ROW(PROTO_EPROM_28PIN, &HOST_AM27C64, 13000, 100, 0x1F00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x0115},
    /* Memory_Datasheets/21/2764.pdf p.7 Figure 3, p.8 (inteligent Programming: VPP 21 V, VCC 6 V,
     * 1 ms /PGM pulses with /CE low, at most 15, a 4X ms overprogram pulse).
     * Chip ID: Memory_Datasheets/21/2764.pdf p.10: A9 at VID 11.5-12.5 V, codes 89h 02h. Pin map:
     * Memory_Datasheets/21/2764.pdf p.1 Figure 2 Pin Configurations. */
    {"2764", E27(i2764), ROW(PROTO_EPROM_28PIN, &HOST_I2764, 18000, 1000, 0x1F00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x8908},
    /* Memory_Datasheets/21/27128.pdf p.7 Figure 3, p.8: as the 2764. The extract has no identifier
     * codes: no chip ID test. Pin map: Memory_Datasheets/21/27128.pdf p.1 Figure 2 Pin
     * Configurations. */
    {"27128", E27(i27128), ROW(PROTO_EPROM_28PIN, &HOST_I27128, 18000, 1000, 0x3F00, DB_FLAGS_NONE),
     OPS(OP_WRITE, READS)},
    /* Memory_Datasheets/21/UPD2764.pdf p.1, p.3: VPP 21 V, high-speed mode at VCC 6 V. No identifier:
     * no chip ID test. Pin map: Memory_Datasheets/21/UPD2764.pdf p.1 Pin Configuration. */
    {"upd2764", E27(upd2764), ROW(PROTO_EPROM_28PIN, &HOST_UPD2764, 18000, 1000, 0x1F00, DB_FLAGS_NONE),
     OPS(OP_WRITE, READS)},
    /* Memory_Datasheets/23/AM27C080.pdf p.6, p.7: 100 us /CE pulses with OE/VPP at 12.75 V, the verify
     * with OE/VPP at VIL. The write is at the top of the part (A19 = 1). A19 is on chip pin 1 and VPP
     * is on /OE, so no rail route connects to pin 1 (_shared/ds_socket.h). Pin map:
     * Memory_Datasheets/23/AM27C080.pdf p.2 CONNECTION DIAGRAMS (DIP). */
    {"am27c080", E27(am27c080), ROW(PROTO_EPROM_32PIN, &HOST_AM27C080, 13000, 100, 0xFFF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x011C},
    /* Memory_Datasheets/23/M27C801.pdf p.9 Figure 8 (PRESTO IIB: MARGIN MODE, 50 us /E pulses, at
     * most 25, CHECK ALL BYTES at 6 V and 4.2 V), p.8 Table 11. Pin map:
     * Memory_Datasheets/23/M27C801.pdf p.2 Figure 2A DIP Connections. */
    {"m27c801", E27(m27c801), ROW(PROTO_EPROM_32PIN, &HOST_M27C801, 13000, 50, 0xFFF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x2042},
    /* Memory_Datasheets/24/AM27C020.pdf p.5, p.6: as the AM27C128, PGM# on pin 31. Pin map:
     * Memory_Datasheets/24/AM27C020.pdf p.2 CONNECTION DIAGRAMS (DIP). */
    {"am27c020", E27(am27c020), ROW(PROTO_EPROM_32PIN, &HOST_AM27C020, 13000, 100, 0x3FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0x0197},
    /* Memory_Datasheets/26/MX27C1000A.pdf p.4 Figure 1 (fast programming: 10-50 us pulses, at most
     * 25, VERIFY ALL BYTES at 5.25 V), p.3 (the read row: VPP = VCC), p.7.
     * Chip ID: Memory_Datasheets/26/MX27C1000A.pdf p.2, p.3: A9 at VH, VPP = VCC, codes C2h CAh. Pin
     * map: Memory_Datasheets/26/MX27C1000A.pdf p.1 PIN CONFIGURATIONS (32 PDIP/SOP). */
    {"mx27c1000a", E27(mx27c1000a), ROW(PROTO_EPROM_32PIN, &HOST_MX27C1000A, 13000, 10, 0x1FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0xC2CA},
    /* Memory_Datasheets/26/MX27C4000A.pdf p.4 Figure 1, p.3 (the 27256 kind on 32 pins), p.7. Pin
     * map: Memory_Datasheets/26/MX27C4000A.pdf p.1 PIN CONFIGURATIONS (32 PDIP/SOP). */
    {"mx27c4000a", E27(mx27c4000a), ROW(PROTO_EPROM_32PIN, &HOST_MX27C4000A, 13000, 10, 0x7FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, READS), 0xC2C0},
    /* Memory_Datasheets/ folders 19, 22 and 25. */
    /* Memory_Datasheets/19/27011.pdf p.10 Figure 4 (Quick-Pulse: 100 us /PGM pulses with /CE low,
     * at most 25, VCC 6.25 V, VPP 12.75 V; then all bytes at VCC = VPP = 5 V),
     * p.11. The write is in page 0. p.8 Table 2: a write in page 7 needs the
     * page-select write of 7. The DIP28_27011 map has no line for the page.
     * Chip ID: Memory_Datasheets/19/27011.pdf p.7, p.9: A9 at VID
     * 11.5-12.5 V, codes 89h 85h. Read: 27011.pdf p.8 Table 2: each page needs
     * its page-select write. Pin map: Memory_Datasheets/19/27011.pdf p.2 Figure 2 Pin
     * Configuration. */
    {"27011", E27(i27011), ROW(PROTO_EPROM_28PIN, &HOST_I27011, 13000, 100, 0x3F00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_WRITE_IN_PAGE_7, OP_CHECK_CHIP_ID, READS), 0x8985, 0x1FF00},
    /* Memory_Datasheets/19/AT27C011.pdf p.7 (Rapid Programming: one 100 us PGM/WE pulse per
     * address, then a verify and up to 10 more pulses, VCC 6.5 V, VPP 13 V), p.6.
     * Chip ID: Memory_Datasheets/19/AT27C011.pdf p.2, p.7: codes 1Eh 85h. Pin map:
     * Memory_Datasheets/19/AT27C011.pdf p.1 Pin Configurations (DIP). */
    {"at27c011", E27(at27c011), ROW(PROTO_EPROM_28PIN, &HOST_AT27C011, 13000, 100, 0x3F00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_WRITE_IN_PAGE_7, OP_CHECK_CHIP_ID, READS), 0x1E85, 0x1FF00},
    /* Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.20-22 (one 20-30 us pulse per byte at VPP
     * 12 V, no verify between pulses, then the compare of all bytes), p.11. The
     * row is erasable, so the write erases first: p.17-19, one 100-500 ms pulse
     * with VPP and A9 at 12 V, then every byte FFh. write_at_25us: the write
     * with 25 us pulses, the pulse that the database issue asks for, so that
     * the waveform stays covered. Chip ID: p.2, p.7: A9 at VH 11.4-12.6 V, VPP
     * at VDD or VSS, codes BFh A3h. Read: SST27SF256-512-010-020.pdf p.10: a
     * read needs tPUR after VCC rises. Pin map:
     * Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.5 Figure 3 (28-pin PDIP). */
    {"sst27sf256", E27(sst27sf256), ROW(PROTO_EPROM_28PIN, &HOST_SST27SF256, 12000, 50, 0x7F00, DB_FLAGS_ERASABLE),
     OPS(OP_WRITE, OP_WRITE_AT_25US, OP_CHECK_CHIP_ID, OP_ERASE, READS), 0xBFA3, 0, 25},
    /* Pin map: Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.5 Figure 3 (28-pin PDIP). */
    {"sst27sf512", E27(sst27sf512), ROW(PROTO_EPROM_28PIN, &HOST_SST27SF512, 12000, 50, 0xFF00, DB_FLAGS_ERASABLE),
     OPS(OP_WRITE, OP_WRITE_AT_25US, OP_CHECK_CHIP_ID, OP_ERASE, READS), 0xBFA4, 0, 25},
    /* p.22: the pulse is on PGM# with CE# low TCES before and TCEH after. The
     * erase (p.19) is a PGM# pulse too. Pin map:
     * Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.5 Figure 3 (32-pin PDIP). */
    {"sst27sf010", E27(sst27sf010), ROW(PROTO_EPROM_32PIN, &HOST_SST27SF010, 12000, 50, 0x1FF00, DB_FLAGS_ERASABLE),
     OPS(OP_WRITE, OP_WRITE_AT_25US, OP_CHECK_CHIP_ID, OP_ERASE, READS), 0xBFA5, 0, 25},
    /* Pin map: Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.5 Figure 3 (32-pin PDIP). */
    {"sst27sf020", E27(sst27sf020), ROW(PROTO_EPROM_32PIN, &HOST_SST27SF020, 12000, 50, 0x3FF00, DB_FLAGS_ERASABLE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_ERASE, READS), 0xBFA6},
    /* Memory_Datasheets/25/MX26C1000A.pdf p.4-6: VPP 12.5-13.0 V (p.9). The firmware programs at
     * VCC 5 V: that is the On-Board algorithm (p.4 Figure 1: 25 us pulses, at
     * most 20, one 25 us overprogram pulse, then all bytes at VCC = VPP = 5 V).
     * The erase (p.6): PROGRAM ALL 0, 0.5 s pulses with A9 = VPP = 12.75 V, an
     * erase verify at VPP 12.75 V after each, and one more pulse at the end.
     * Chip ID: p.2, p.4: A9 at VH, VPP = VCC, codes C2h D2h. Rev 2.x: pin 1 is
     * VPE or 0 V, a HARDWARE warning (I_IDVPP). On Rev 0/1 the read-high of A18
     * puts pin 1 at VCC through D33. Pin map: Memory_Datasheets/25/MX26C1000A.pdf p.1 PIN
     * CONFIGURATIONS (PDIP/SOP). */
    {"mx26c1000", E27(mx26c1000a), ROW(PROTO_EPROM_32PIN, &HOST_MX26C1000, 12000, 100, 0x1FF00, DB_FLAGS_ERASABLE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_ERASE, READS), 0xC2D2},
    /* Memory_Datasheets/25/MX26C4000B.pdf p.6 (100 us /CE pulses with /OE at VIH, VCC 6.25 V, at most
     * 25; then all bytes at 6 V and 4.2 V), p.13. The erase (p.7, p.12): A9 =
     * VPP = 12.5 V, VCC 5 V, 500 ms /CE pulses, an erase verify at VPP 12.5 V
     * after each, at most 10. Chip ID: p.3, p.5: A9 at VID, VPP = VPPL, codes
     * C2h C0h. Rev 2.x: pin 1 is VPE or 0 V, a HARDWARE warning (I_IDVPP). On
     * Rev 0/1 the read-high of A18 puts pin 1 at VCC through D33. Pin map:
     * Memory_Datasheets/25/MX26C4000B.pdf p.1 PIN CONFIGURATIONS (32 PDIP/SOP). */
    {"mx26c4000", E27(mx26c4000b), ROW(PROTO_EPROM_32PIN, &HOST_MX26C4000, 12000, 100, 0x7FF00, DB_FLAGS_ERASABLE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_ERASE, READS), 0xC2C0},
    /* Memory_Datasheets/25/MX26C2000B.pdf p.3-8, p.13: write and erase with the 28F010 command set
     * at VPPH (QuickPulse28F); the row uses protocol 0x08 (27C pulses) with the database VPP
     * (I_MXDB). Chip ID: p.4, p.5: A9 at VID 12.0 V +- 0.5 V with VPP = VPPL, codes C2h C3h. Read:
     * p.5 Table 1 BUS OPERATIONS: Read is VPP at VPPL, /CE and /OE at VIL, /WE at VIH. Pin map:
     * Memory_Datasheets/25/MX26C2000B.pdf p.1 Pin Configurations (32 PDIP/SOP). */
    {"mx26c2000", QP28F(mx26c2000b), ROW(PROTO_EPROM_32PIN, &HOST_MX26C2000, 12000, 100, 0x3FF00, DB_FLAGS_ERASABLE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_ERASE, READS), 0xC2C3, 0, 0, nullptr, nullptr,
     "Memory_Datasheets/25/MX26C2000B.pdf p.5 Table 1"},
};

#undef READS
#undef ROW
#undef E27
#undef QP28F

/* ---- The known failures of the table -------------------------------------- */

/* The rows have VPP 18 V, above the drop path (eprom.cpp
 * eprom_hv_route_mask), so the firmware programs on the rail without the
 * drop bit: VPE. */
#define R_INTEL "program pulses with VPP at VPE; " R_PGM "; 25 pulses and no 4X ms overprogram pulse"
#define I_W27 I_NEW_VPE " " I_PGM " " I_HOLD " " I_INTEL
#define K_W27 "mode " K_PGM " " K_HOLD " " K_INTEL

#define R_PAGED "/PGM already low when /CE falls; verify with VPP off; tDH 2 us"
#define R_PAGE_READ "no page-select write: each page reads as page 0"

#define R_SST "database pulse 50 us; VPP and A9 fall with the erase pulse; no erase verify; tAH and tDH 1 us"
#define I_SST I_SSTDB " " I_ERASE2 " " I_ERASE " " I_HOLD
#define K_SST K_SSTDB " " K_ERASE2 " " K_ERASE_V " " K_HOLD " " K_HOLD_A
#define I_SST_PGM I_SST " " I_PGM
#define K_SST_PGM K_SST " " K_PGM
#define I_SST_25 I_ERASE2 " " I_ERASE " " I_HOLD
#define K_SST_25 K_ERASE2 " " K_ERASE_V " " K_HOLD " " K_HOLD_A
#define R_SST_25 "VPP and A9 fall with the erase pulse; no erase verify; tAH and tDH 1 us"
#define R_SST_ERASE "VPP and A9 fall with the erase pulse; no erase verify"
#define R_SST_ERASE_PGM "a /CE pulse with /PGM low; VPP and A9 fall with it; no erase verify"

#define R_MX_WRITE "erase pulse 100 ms, no PROGRAM ALL 0, no erase verify; verify with VPP off; reads with pin 1 at 0 V; no overprogram pulse; tDH 2 us"
#define I_MX1_WRITE I_ERASE2 " " I_ERASE " " I_P1READ " " I_PGM " " I_HOLD " " I_INTEL
#define K_MX1_WRITE K_ERASE2 " " K_ERASE_V " " K_P1READ " " K_VERIFY " " K_HOLD " " K_INTEL

#define I_MX4_WRITE I_ERASE2 " " I_ERASE " " I_P1READ " " I_CONT " " I_PGM " " I_HOLD
#define K_MX4_WRITE K_ERASE2 " " K_ERASE_V " " K_P1READ " " K_CONT " " K_VERIFY " " K_HOLD
#define R_MX4_WRITE "erase pulse 100 ms, A9 falls with the pulse, no erase verify; reads with pin 1 at 0 V; data " \
                    "driven with /OE low and VPP on; verify with VPP off; tDH 2 us"

/* The guard of a write that fails (GUARD_FAILS): the pulses program nothing,
 * so the flow ends at FAIL. The W27C512 erase pulse breaks erase_pins, so
 * the model erases nothing (eprom27.h). The guard of an erase that does not
 * erase, and of a read, checks the rule keys only (GUARD_TRACKED_ONLY): the
 * strict test checks the result. The write_at_25us entries give the issues
 * and the rule keys of the guard of an operation with only its guard. */
static const Known kKnown[] = {
    {"m27c512", OP_WRITE, I_HOLD, K_HOLD, R_M27C512, 0, GUARD_PASSES},
    {"m27c1001", OP_WRITE, I_PGM " " I_HOLD, K_PGM " " K_HOLD, R_PGM, 0, GUARD_FAILS},
    {"2764a", OP_WRITE, I_PGM " " I_HOLD, K_PGM " " K_HOLD, R_PGM, 0, GUARD_FAILS},
    {"w27c512", OP_ERASE, I_ERASE, K_ERASE, "data pins not high during the erase pulse; no erase verify", 0,
     GUARD_TRACKED_ONLY},
    {"am27c256", OP_WRITE, I_CONT " " I_PGM, K_CONT " " K_VERIFY,
     "data driven with /OE low and VPP on; verify with VPP off", 0, GUARD_PASSES},
    {"m27c256b", OP_WRITE, I_CONT " " I_PGM " " I_HOLD, K_CONT " " K_VERIFY " " K_HOLD,
     "data driven with /G low and VPP on; verify with VPP off; tDH 2 us", 0, GUARD_PASSES},
    {"m27c256b_2", OP_CHECK_CHIP_ID, I_DB27, "", "the row's chip ID 158Ch is not in the datasheet", 0, GUARD_FAILS},
    {"am27c128", OP_WRITE, I_PGM, K_VERIFY, "verify with VPP off", 0, GUARD_PASSES},
    {"am27c64", OP_WRITE, I_PGM, K_VERIFY, "verify with VPP off", 0, GUARD_PASSES},
    {"2764", OP_WRITE, I_W27, K_W27, R_INTEL, 0, GUARD_FAILS},
    {"2764", OP_CHECK_CHIP_ID, I_DB27, "", "the row's chip ID 8908h is not in the datasheet", 0, GUARD_FAILS},
    {"27128", OP_WRITE, I_W27, K_W27, R_INTEL, 0, GUARD_FAILS},
    {"upd2764", OP_WRITE, I_W27, K_W27, R_INTEL, 0, GUARD_FAILS},
    {"m27c801", OP_WRITE, I_HOLD, K_HOLD, R_M27C512, 0, GUARD_PASSES},
    {"am27c020", OP_WRITE, I_PGM, K_VERIFY, "verify with VPP off", 0, GUARD_PASSES},
    {"mx27c1000a", OP_WRITE, I_P1READ " " I_PGM " " I_HOLD, K_P1READ " " K_VERIFY " " K_HOLD,
     "reads with pin 1 at 0 V; verify with VPP off; tDH 2 us", 0, GUARD_PASSES},
    {"mx27c4000a", OP_WRITE, I_P1READ " " I_CONT " " I_PGM " " I_HOLD, K_P1READ " " K_CONT " " K_VERIFY " " K_HOLD,
     "reads with pin 1 at 0 V; data driven with /OE low and VPP on; verify with VPP off; tDH 2 us", 0, GUARD_PASSES},
    {"27011", OP_WRITE, I_PGM " " I_HOLD, K_PGM " " K_HOLD, R_PAGED, 0, GUARD_FAILS},
    {"27011", OP_WRITE_IN_PAGE_7, I_PAGE " " I_PGM " " I_HOLD, K_PGM " " K_HOLD, "no page-select write; " R_PAGED, 0,
     GUARD_FAILS},
    {"27011", OP_READ, I_PAGE, "", R_PAGE_READ, 0, GUARD_TRACKED_ONLY},
    {"at27c011", OP_WRITE, I_PGM " " I_HOLD " " I_INTEL, K_PGM " " K_HOLD " " K_INTEL,
     R_PAGED "; 25 pulses, the algorithm allows 11", 0, GUARD_FAILS},
    {"at27c011", OP_WRITE_IN_PAGE_7, I_PAGE " " I_PGM " " I_HOLD " " I_INTEL, K_PGM " " K_HOLD " " K_INTEL,
     "no page-select write; " R_PAGED, 0, GUARD_FAILS},
    {"at27c011", OP_READ, I_PAGE, "", R_PAGE_READ, 0, GUARD_TRACKED_ONLY},
    {"sst27sf256", OP_WRITE, I_SST, K_SST, R_SST, 0, GUARD_FAILS},
    {"sst27sf256", OP_WRITE_AT_25US, I_SST_25, K_SST_25, R_SST_25, 0, GUARD_PASSES},
    {"sst27sf256", OP_ERASE, I_ERASE2 " " I_ERASE, K_ERASE2 " " K_ERASE_V, R_SST_ERASE, 0, GUARD_PASSES},
    {"sst27sf256", OP_READ, I_PWR, "tPUR", R_PUR, DS_REV2, GUARD_TRACKED_ONLY},
    {"sst27sf512", OP_WRITE, I_SST, K_SST, R_SST, 0, GUARD_FAILS},
    {"sst27sf512", OP_WRITE_AT_25US, I_SST_25, K_SST_25, R_SST_25, 0, GUARD_PASSES},
    {"sst27sf512", OP_ERASE, I_ERASE2 " " I_ERASE, K_ERASE2 " " K_ERASE_V, R_SST_ERASE, 0, GUARD_PASSES},
    {"sst27sf512", OP_READ, I_PWR, "tPUR", R_PUR, DS_REV2, GUARD_TRACKED_ONLY},
    {"sst27sf010", OP_WRITE, I_SST_PGM, K_SST_PGM, R_SST "; /PGM already low when /CE falls", 0, GUARD_FAILS},
    {"sst27sf010", OP_WRITE_AT_25US, I_SST_PGM, K_SST_PGM, R_SST "; /PGM already low when /CE falls", 0, GUARD_FAILS},
    {"sst27sf010", OP_ERASE, I_ERASE2 " " I_PGM " " I_ERASE, K_ERASE2 " " K_PGM " " K_ERASE_V, R_SST_ERASE_PGM, 0,
     GUARD_TRACKED_ONLY},
    {"sst27sf020", OP_WRITE, I_SST_PGM, K_SST_PGM, R_SST "; /PGM already low when /CE falls", 0, GUARD_FAILS},
    {"sst27sf020", OP_ERASE, I_ERASE2 " " I_PGM " " I_ERASE, K_ERASE2 " " K_PGM " " K_ERASE_V, R_SST_ERASE_PGM, 0,
     GUARD_TRACKED_ONLY},
    {"mx26c1000", OP_WRITE, I_MX1_WRITE, K_MX1_WRITE, R_MX_WRITE, 0, GUARD_PASSES},
    {"mx26c1000", OP_ERASE, I_ERASE2 " " I_ERASE, K_ERASE2 " " K_ERASE_V,
     "erase pulse 100 ms; no PROGRAM ALL 0; no erase verify", 0, GUARD_TRACKED_ONLY},
    {"mx26c4000", OP_WRITE, I_MX4_WRITE, K_MX4_WRITE, R_MX4_WRITE, 0, GUARD_PASSES},
    {"mx26c4000", OP_ERASE, I_ERASE2 " " I_ERASE, K_ERASE2 " " K_ERASE_V,
     "erase pulse 100 ms; A9 falls with the pulse; no erase verify", 0, GUARD_TRACKED_ONLY},
    {"mx26c2000", OP_WRITE, I_MXDB, K_MX2000, R_MX2000, 0, GUARD_FAILS},
    {"mx26c2000", OP_ERASE, I_MXDB, K_MX2000, R_MX2000, 0, GUARD_TRACKED_ONLY},
};

/* The shared operation tests (_shared/ds_shared.h): the groups that
 * scripts/ds_shared_groups.py found in the trace run. */
static const std::vector<ds::SharedGroup> kShared = {
    {"write", "2764", {"upd2764"}},
    {"read", "am27c256", {"m27c256b"}},
    {"read", "2764", {"upd2764"}},
    {"read", "27011", {"at27c011"}},
};

static const EpromPart* find_part(const char* name) {
    for (const EpromPart& p : kEpromParts) {
        if (strcmp(p.name, name) == 0) return &p;
    }
    return nullptr;
}

/* The part table gives the part the operation. */
static bool has_op(const EpromPart& p, int op) {
    return ((p.ops >> op) & 1u) != 0;
}

/* The operations with a strict test (run_part_table). */
static bool has_strict_op(const EpromPart& p, int op) {
    return has_op(p, op) && !guard_only(op);
}

static int op_of(const char* name) {
    for (int op = 0; op < OP_COUNT; op++) {
        if (strcmp(kEpromOpName[op], name) == 0) return op;
    }
    return -1;
}

/* The write tests of a MODEL_EPROM27 part: the part's WriteForm, or the
 * write of 16 bytes at the start where the fourth byte needs three pulses
 * (not on a part with one pulse per byte: SST27SF). */
static WriteForm write_form(const EpromPart& p) {
    if (p.write) {
        return *p.write;
    }
    const WriteRun run = {16, 3, p.spec().max_pulses != 1 ? 3u : 0u};
    return {run, run, true, nullptr};
}

/* The bus that the model of the part is wired with (ds::wiring). */
static bus_config_t part_wiring(const EpromPart& p) {
    return p.model == MODEL_QP28F ? wiring(p.qp(), *p.row) : wiring(p.spec(), *p.row);
}

static uint32_t part_size(const EpromPart& p) {
    return p.model == MODEL_QP28F ? p.qp().size : p.spec().size;
}

/* The command of the row: the pin map, the database VPP and pulse, the flags
 * of the row, and the model wired as the datasheet pinout shows. */
static Target row_of(const EpromPart& p) {
    return row_target(p.protocol, *p.row, p.db_flags).vpp(p.vpp_mv).pulse(p.pulse_us).wired(part_wiring(p));
}

/* All that the test of the operation sends to the firmware or attaches (the
 * wiring, the protocol, the row, the size, VPP, the pulse, the start and the
 * flags; the values of the operation), the model, the part's checks of the
 * operation, and the known failure entry on the shield of the test. */
static std::string share_key(const char* name, int op) {
    const EpromPart& p = *find_part(name);
    const Known* k = find_known(DS_KNOWN_LIST(kKnown), p.name, op);
    ds::ShareKey key;
    key.add((uint64_t)p.model);
    key.row(*p.row).add(part_wiring(p)).add((uint64_t)op);
    key.add((uint64_t)p.protocol).add((uint64_t)part_size(p));
    key.add((uint64_t)p.vpp_mv).add((uint64_t)p.pulse_us).add((uint64_t)p.start).add((uint64_t)p.db_flags);
    if (op == OP_CHECK_CHIP_ID) key.add((uint64_t)p.chip_id);
    if (op == OP_WRITE_IN_PAGE_7) key.add((uint64_t)p.page7_start);
    if (op == OP_WRITE_AT_25US) key.add((uint64_t)p.guard_pulse_us);
    if (p.model == MODEL_EPROM27 && (op == OP_WRITE || op == OP_WRITE_IN_PAGE_7 || op == OP_WRITE_AT_25US)) {
        const WriteForm f = write_form(p);
        for (const WriteRun& r : {f.strict, f.guard}) {
            key.add((uint64_t)r.len).add((uint64_t)r.slow).add((uint64_t)r.pulses);
        }
        key.add((uint64_t)f.margin).add(f.pulses_cite);
    }
    if (op == OP_ERASE) key.add(p.one_erase);
    if (op == OP_READ) key.add(p.read_cite);
    key.add(k ? k->issues : "").add(k ? k->keys : "").add((uint64_t)(k ? k->guard : 0));
    return key.bytes();
}

/* Each part of the groups has the operation in the part table. */
static void test_shared_groups_name_part_operations(void) {
    ds::assert_groups_name_parts(kShared, [](const char* name, const char* op) {
        const EpromPart* p = find_part(name);
        return p && op_of(op) >= 0 && has_op(*p, op_of(op));
    });
}

/* ---- The operation tests --------------------------------------------------- */

/* The write of the part's WriteForm at `start` (base_write). The guard of a
 * write that programs also asserts the pulse count of the slow byte when the
 * form gives a cite for it. */
static void part_write(Eprom27& chip, const EpromPart& p, const Target& t, uint32_t start, const Known* k,
                       bool guard) {
    const WriteForm form = write_form(p);
    const WriteRun& run = guard ? form.guard : form.strict;
    if (run.pulses != 0) {
        chip.pulses_needed[start + run.slow] = run.pulses;
    }
    Expect e = expect_for(k, guard);
    if (form.margin) {
        e.warn(I_MARGIN); /* the only HARDWARE rule of a write: margin */
    }
    base_write(chip, t, start, run.len, e);
    if (guard && k->guard == GUARD_PASSES && form.pulses_cite) {
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(run.pulses, chip.pulses[start + run.slow], form.pulses_cite);
    }
}

/* The erase of a part that holds 00h in every byte (base_erase). The guard
 * also checks that the erase reached the part. The strict test of a part
 * with one_erase checks that the part got exactly one erase pulse. */
static void part_erase(Eprom27& chip, const EpromPart& p, const Target& t, const Expect& e, bool guard) {
    base_erase(chip, t, 0x00, e);
    if (guard) {
        TEST_ASSERT_TRUE_MESSAGE(chip.erase_pulses >= 1, "test check: the erase reached the part");
    } else if (p.one_erase) {
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, chip.erases, p.one_erase);
    }
}

/* The command-register model (QuickPulse28F).
 *
 * Memory_Datasheets/25/MX26C2000B.pdf p.3-8, p.13: the 28F010 command set
 * with VPP at VPPH (12.5-13.0 V, p.10): 40H, the address and the data,
 * 10 us, C0H, 6 us, a read, at most 25 pulses; the erase 20H 20H, 100 ms,
 * A0H, 6 us, a read, at most 30.
 *
 * The guard of the write: the erase writes with VPP at VPE, which selects no
 * mode. Then, with VPP at VPPH, the part decodes the 27C data as commands.
 * Nothing programs, and the write fails. The guard of the erase: the erase
 * writes one byte with VPP at VPE. Only the tracked rules break. The strict
 * test checks the result. */
static void qp_part_test(const EpromPart& p, int op, const Known* k, bool guard) {
    QuickPulse28F chip(p.qp());
    const Target t = row_of(p);
    const Expect e = expect_for(k, guard);
    switch (op) {
        case OP_WRITE:
            base_write(chip, t, p.start, 16, e);
            if (guard && k->guard == GUARD_FAILS) {
                TEST_ASSERT_EQUAL_HEX8(0xFF, chip.mem[p.start]);
            }
            break;
        case OP_CHECK_CHIP_ID: base_chip_id(chip, t, p.chip_id, e); break;
        case OP_ERASE:
            base_erase(chip, t, 0x00, e);
            if (guard) {
                TEST_ASSERT_TRUE_MESSAGE(chip.has("vpp_level"), "test check: the erase reached the part");
            }
            break;
        case OP_READ: base_read(chip, t, p.read_cite ? p.read_cite : read_cite(p.qp()), e); break;
        /* The pinout cite: QuickPulse28FSpec::pinout of the part (intel28f_parts.h). */
        case OP_PIN_MAP: assert_pin_map(p.qp(), *p.row); break;
        default: TEST_FAIL_MESSAGE("the operation has no test"); break;
    }
}

/* The test of one part operation. known is the entry of kKnown (nullptr:
 * none), guard is true for the guard. */
static void part_test(const EpromPart& p, int op, const Known* k, bool guard) {
    if (p.model == MODEL_QP28F) {
        qp_part_test(p, op, k, guard);
        return;
    }
    Eprom27 chip(p.spec());
    const Target t = row_of(p);
    const Expect e = expect_for(k, guard);
    switch (op) {
        case OP_WRITE: part_write(chip, p, t, p.start, k, guard); break;
        case OP_WRITE_IN_PAGE_7: part_write(chip, p, t, p.page7_start, k, guard); break;
        case OP_WRITE_AT_25US: {
            Target slow = t;
            part_write(chip, p, slow.pulse(p.guard_pulse_us), p.start, k, guard);
            break;
        }
        /* The only HARDWARE rule of an identifier read: id_vpp. */
        case OP_CHECK_CHIP_ID: base_chip_id(chip, t, p.chip_id, Expect(e).warn(I_IDVPP)); break;
        case OP_ERASE: part_erase(chip, p, t, e, guard); break;
        case OP_READ: base_read(chip, t, p.read_cite ? p.read_cite : read_cite(p.spec()), e); break;
        /* The pinout cite: EpromSpec::pinout of the part (eprom27_parts.h). */
        case OP_PIN_MAP: assert_pin_map(p.spec(), *p.row); break;
        default: TEST_FAIL_MESSAGE("the operation has no test"); break;
    }
}

/* ---- The operations with only their guard ---------------------------------- */

static const EpromPart* g_guard_part;
static int g_guard_op;
static const Known* g_guard_known;

/* The guard of an operation with only its guard (guard_only()). The lead of
 * a shared group first checks that each member still shares the operation. */
static void test_guard_only_op(void) {
    TEST_ASSERT_NOT_NULL_MESSAGE(g_guard_known, "test check: the operation has only its guard, and kKnown has no "
                                                "entry for it on this shield");
    if (const ds::SharedGroup* g = ds::shared_lead(kShared, g_guard_part->name, kEpromOpName[g_guard_op])) {
        ds::assert_shared(*g, [](const char* name) { return share_key(name, g_guard_op); });
    }
    part_test(*g_guard_part, g_guard_op, g_guard_known, true);
}

/* Registers test_<part>_<op>_breaks_only_tracked_rules on each shield for
 * each operation of the table with only its guard. */
static void run_guard_only_ops(void) {
    for (const EpromPart& p : kEpromParts) {
        for (int op = 0; op < OP_COUNT; op++) {
            if (!has_op(p, op) || !guard_only(op)) {
                continue;
            }
            if (!DS_TRACE && ds::shared_member(kShared, p.name, kEpromOpName[op])) {
                continue;
            }
            for (const Shield shield : kShields) {
                current_shield() = shield;
                g_guard_part = &p;
                g_guard_op = op;
                g_guard_known = find_known(DS_KNOWN_LIST(kKnown), p.name, op);
                ds::trace_part_op(p.name, kEpromOpName[op], share_key(p.name, op));
                run_on_current_shield(test_guard_only_op,
                                      std::string("test_") + p.name + "_" + kEpromOpName[op] + kGuardSuffix, __LINE__);
#if DS_TRACE
                trace_part() = TracePart();
#endif
            }
            current_shield() = SHIELD_REV_2_2;
        }
    }
}

static void run_part_tests(void) {
    static const Sharing sharing{&kShared, share_key};
    RUN_TEST(test_shared_groups_name_part_operations);
    run_part_table(kEpromParts, kEpromOpName, OP_COUNT, DS_KNOWN_LIST(kKnown), has_strict_op, part_test, __LINE__,
                   &sharing);
    run_guard_only_ops();
}

/* ---- M27C512 (0x07, PRESTO IIB) ----------------------------------------- */

/* M27C512.pdf p.7 Figure 4: a byte that needs three pulses gets a verify
 * after each and programs. The guard of the same write is
 * test_m27c512_write_breaks_only_tracked_rules (kPrestoIIB). */
static void test_m27c512_byte_that_needs_three_pulses_programs(void) {
    if (const Known* k = find_known(DS_KNOWN_LIST(kKnown), "m27c512", OP_WRITE)) {
        skip_known_failure(k->issues, k->reason);
    }
    const EpromPart& p = *find_part("m27c512");
    Eprom27 chip(p.spec());
    chip.pulses_needed[p.start + 3] = 3;
    base_write(chip, row_of(p), p.start, 16, Expect().warn(I_MARGIN));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(3, chip.pulses[p.start + 3], "three pulses for the slow byte");
}

/* M27C512.pdf p.7 Figure 4: after 25 pulses with no good verify, FAIL. The
 * guard: only the tracked rules break, and the byte gets exactly 25 pulses
 * before the flow ends at FAIL. */
static void m27c512_byte_that_never_programs(const Known* k, bool guard) {
    const EpromPart& p = *find_part("m27c512");
    Eprom27 chip(p.spec());
    chip.pulses_needed[p.start + 5] = 1000;
    Expect e = expect_for(k, guard);
    base_write(chip, row_of(p), p.start, 8,
               e.warn(I_MARGIN).fails().source("M27C512.pdf p.7 Figure 4: FAIL after 25 pulses"));
    if (guard) {
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(25, chip.pulses[p.start + 5], "M27C512.pdf p.7 Figure 4: exactly 25 pulses");
    }
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv)) return r;
    UNITY_BEGIN();
    RUN_TEST(test_m27c512_byte_that_needs_three_pulses_programs);
    run_known("test_m27c512_byte_that_never_programs_fails_after_25_pulses",
              "test_m27c512_failure_after_25_pulses_breaks_only_tracked_rules", DS_KNOWN_LIST(kKnown), "m27c512",
              OP_WRITE, m27c512_byte_that_never_programs, __LINE__);
    run_part_tests();
    return UNITY_END();
}
