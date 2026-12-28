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
 * of intel28f.h), and folder 47 (ST M27C2001, M27C4001; AMD AM27C010,
 * AM27H010, AM27C040; Macronix MX27C1000, MX27C2000, MX27C4000, MX27C2000A,
 * MX27C8000, MX27C8000A; Atmel AT27C010, AT27C020, AT27C040, AT27C080; TI
 * TMS27C010A, TMS27C020, TMS27C040; National NM27C010, NM27C040; Intel
 * 27C010; Winbond W27C010, W27C020, W27E040; Hitachi HN482764G).
 *
 * Each test runs the real handler through the virtual socket and asserts what
 * the datasheet requires. Every voltage is correct: a pin is at LOGIC_LOW,
 * LOGIC_HIGH, VPP or VPE, and the latch bits select the level of the rail
 * (_shared/ds_socket.h). The clock checks only minimum times.
 *
 * A datasheet rule is a hard rule: a test that the firmware fails fails (a
 * warning with -W), and its assertions stay strict. A HARDWARE
 * rule (a level that the shield cannot make or cannot route to the pin) is a
 * warning: the test prints it and passes.
 */

#include <initializer_list>
#include <vector>

#include "../_shared/ds_part_table.h"
#include "../_shared/host_pin_maps.h"
#include "../_shared/ds_models/eprom27_parts.h"
#include "../_shared/ds_models/intel28f_parts.h"

using namespace ds;

/* HARDWARE: PRESTO IIB MARGIN MODE needs A9 at VPE and VPP on G at the same
 * time, and the shield has one rail (M27C512, M27C801). A warning. */
#define I_MARGIN "#250"
#define I_IDVPP "#254" /* identifier with VPP not at VCC: the Rev 2.x pin-1 node (HARDWARE) */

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
    WriteRun run; /* the write */
    bool margin;  /* the tests print the HARDWARE warning of MARGIN MODE (I_MARGIN) */
};

/* M27C512.pdf p.7 Figure 4 (PRESTO IIB): SET MARGIN MODE, then 100 us pulses
 * on E with a verify after each, at most 25, then RESET MARGIN MODE and the
 * final check. p.16 Table 13: the AC programming times. The test writes 64
 * bytes. */
static const WriteForm kPrestoIIB = {{64, 0, 0}, true};

/* M27C1001.pdf p.9 2.5: program is "E at VIL and P pulsed to VIL". p.17
 * Table 11: tELPL (E low to P low) 2 us min. p.10 2.8: verify with P at VIH
 * and VPP at 12.75 V. The test writes 32 bytes. */
static const WriteForm kPrestoII = {{32, 0, 0}, false};

/* 2764A.pdf p.5 and p.9: the pulse is on PGM with CE low; the verify is with
 * PGM high and Vpp at 12.5 V; after a byte verifies at X initial 1 ms pulses,
 * one overprogram pulse of 3X ms (p.8: tOPW 2.85-78.75 ms). The test writes 8
 * bytes, and the third byte needs two pulses. */
static const WriteForm kInteligent = {{8, 2, 2}, false};

/* ---- The part table -------------------------------------------------------
 *
 * Each part of kEpromParts gets one test for each operation in its ops,
 * test_<part>_<operation>:
 *
 *   write                          base_write() of the part's WriteForm
 *                                  (write_form(): by default 16 bytes at the
 *                                  start; the fourth byte needs three pulses)
 *   write_in_page_7                the same write at page7_start
 *   write_at_25us                  the write with pulses of
 *                                  slow_pulse_us
 *   check_chip_id                  base_chip_id() with chip_id
 *   erase                          base_erase() of a part that holds 00h in
 *                                  every byte
 *   read                           base_read() of the whole row: the read
 *                                  row of the mode table (spec.cite_modes)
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
 * Each operation runs once for each chip group (_shared/ds_groups.json).
 * ---------------------------------------------------------------------- */

enum EpromOp {
    OP_WRITE,
    OP_WRITE_IN_PAGE_7,
    OP_WRITE_AT_25US,
    OP_CHECK_CHIP_ID,
    OP_ERASE,
    OP_READ,
    OP_COUNT
};
static const char* const kEpromOpName[OP_COUNT] = {"write", "write_in_page_7", "write_at_25us", "check_chip_id",
                                                   "erase", "read"};
#define OPS(...) ops_mask({__VA_ARGS__})
static constexpr unsigned ops_mask(std::initializer_list<EpromOp> ops) {
    unsigned m = 0;
    for (EpromOp op : ops) m |= 1u << op;
    return m;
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
    uint32_t slow_pulse_us;  /* write_at_25us: the pulse time */
    const WriteForm* write;  /* MODEL_EPROM27 write: the write tests (nullptr: write_form() gives the generic
                                write) */
    const char* one_erase;   /* MODEL_EPROM27 erase: the cite of an erase of exactly one pulse (nullptr: no check
                                of the count) */
    const char* read_cite;   /* read: the cite of the read check (nullptr: read_cite() of the spec) */
};

static const EpromPart kEpromParts[] = {
    /* Write: M27C512.pdf p.7 Figure 4 (PRESTO IIB, kPrestoIIB), p.16 Table
     * 13. M27C512.pdf p.8 2.9 "Electronic Signature": A9 at VID 11.5-12.5 V
     * (p.14 Table 11), A0 selects the manufacturer (20h) or the device (3Dh)
     * code, all other address lines at VIL. Pin map: M27C512.pdf p.4 Figure
     * 2 DIP connections. */
    {"m27c512", E27(m27c512), ROW(PROTO_EPROM_28PIN, &HOST_M27C512, 13000, 100, 0x1000, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x203D, 0, 0, &kPrestoIIB},
    /* Write: M27C1001.pdf p.9 2.5, p.10 2.8, p.17 Table 11 (PRESTO II,
     * kPrestoII). M27C1001.pdf p.10 2.9: A9 at VID 11.5-12.5 V with VPP =
     * VCC. Pin map: M27C1001.pdf p.6 Figure 2 DIP Connections. */
    {"m27c1001", E27(m27c1001), ROW(PROTO_EPROM_32PIN, &HOST_M27C1001, 13000, 100, 0x1FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x2005, 0, 0, &kPrestoII},
    /* Write: Memory_Datasheets/47/M27C2001.pdf p.9 2.5 and Figure 5, p.10
     * 2.8, p.17 Table 11 (PRESTO II, kPrestoII). Chip ID:
     * Memory_Datasheets/47/M27C2001.pdf p.10 2.9, p.11 Table 3: A9 at VID
     * with VPP = VCC, codes 20h 61h. Pin map:
     * Memory_Datasheets/47/M27C2001.pdf p.6 Figure 2 DIP Connections. */
    {"m27c2001", E27(m27c2001), ROW(PROTO_EPROM_32PIN, &HOST_M27C2001, 13000, 100, 0x3FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x2061, 0, 0, &kPrestoII},
    /* Write: Memory_Datasheets/47/M27C4001.pdf p.8 Figure 7 (PRESTO II: 100
     * us /E pulses with /G at VIH, at most 25, a verify after each with /E at
     * VIH; CHECK ALL BYTES at 6 V and 4.2 V), p.3 Table 3, p.6 Table 9. Chip
     * ID: Memory_Datasheets/47/M27C4001.pdf p.3 Table 4, p.8: A9 at VID, VCC
     * = VPP = 5 V, codes 20h 41h. Pin map: Memory_Datasheets/47/M27C4001.pdf
     * p.2 Figure 2A DIP Pin Connections. */
    {"m27c4001", E27(m27c4001), ROW(PROTO_EPROM_32PIN, &HOST_M27C4001, 13000, 100, 0x7FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x2041},
    /* Write: 2764A.pdf p.5, p.8 and p.9 (inteligent Programming,
     * kInteligent). Pin map: 2764A.pdf p.1 Figure 2 Pin Configurations. */
    {"2764a", E27(i2764a), ROW(PROTO_EPROM_28PIN, &HOST_I2764A, 12000, 1000, 0x0100, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_READ), 0, 0, 0, &kInteligent},
    /* Erase: W27C512.pdf p.2 "Erase Mode", p.7 TPWE 95-105 ms and p.12 Smart
     * Erase: OE/VPP and A9 at 14 V, address pins low, data pins high, one CE
     * low pulse, then the erase verify of every byte. The row has no erase
     * voltage (firestarter_app database.py operation-voltages): the erase
     * command also gets the database VPP. Pin map: W27C512.pdf p.1 PIN
     * CONFIGURATIONS (28-pin DIP). */
    {"w27c512", E27(w27c512), ROW(PROTO_EPROM_28PIN, &HOST_W27C512, 12000, 100, 0, DB_FLAGS_ERASABLE),
     OPS(OP_ERASE, OP_READ), 0, 0, 0, nullptr, "W27C512.pdf p.2: one erase pulse"},
    /* The parts of Memory_Datasheets/ folders 18, 20, 21, 23, 24 and 26 with
     * their database rows (chip_database.json). The writes start near the top
     * of the part, so the highest address lines change. */
    /* Memory_Datasheets/18/AM27C256.pdf p.5 (Flashrite: 100 us /CE pulses with /OE at VIH, a verify
     * after each with /CE at VIH, /OE at VIL and VPP 12.75 V) and p.6 (the mode
     * table). Chip ID: Memory_Datasheets/18/AM27C256.pdf p.5, p.6: A9 at VH 11.5-12.5 V, codes 01h 10h.
     * Pin map: Memory_Datasheets/18/AM27C256.pdf p.2 CONNECTION DIAGRAMS (DIP). */
    {"am27c256", E27(am27c256), ROW(PROTO_EPROM_28PIN, &HOST_AM27C256, 13000, 100, 0x7F00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x0110},
    /* Memory_Datasheets/18/M27C256B.pdf p.10 Figure 4 (PRESTO II: 100 us /E pulses with /G at VIH, at
     * most 25, a verify after each with /E at VIH; CHECK ALL BYTES at 6 V and
     * 4.2 V), p.11 Table 2, p.18 Table 11. Chip ID: Memory_Datasheets/18/M27C256B.pdf p.10, p.11
     * Table 3: A9 at VID, VCC = VPP = 5 V, codes 20h 8Dh. Pin map: Memory_Datasheets/18/M27C256B.pdf
     * p.6 Figure 2 DIP connections. */
    {"m27c256b", E27(m27c256b), ROW(PROTO_EPROM_28PIN, &HOST_M27C256B, 13000, 100, 0x7F00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x208D},
    /* The ST M27C256B(2) row: chip ID 158Ch. Memory_Datasheets/18/M27C256B.pdf p.11 Table 3 gives
     * 20h 8Dh only. */
    {"m27c256b_2", E27(m27c256b), ROW(PROTO_EPROM_28PIN, &HOST_M27C256B_2, 13000, 100, 0x7F00, DB_FLAGS_NONE),
     OPS(OP_CHECK_CHIP_ID), 0x158C},
    /* Memory_Datasheets/20/AM27C128.pdf p.5, p.6: 100 us pulses (the overlap of CE# and PGM# at VIL),
     * the verify with VPP 12.75 V. Pin map: Memory_Datasheets/20/AM27C128.pdf p.2 CONNECTION
     * DIAGRAMS (DIP). */
    {"am27c128", E27(am27c128), ROW(PROTO_EPROM_28PIN, &HOST_AM27C128, 13000, 100, 0x3F00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x0116},
    /* Memory_Datasheets/20/AM27C64.pdf p.5, p.6: as the AM27C128. Pin map:
     * Memory_Datasheets/20/AM27C64.pdf p.2 CONNECTION DIAGRAMS (DIP). */
    {"am27c64", E27(am27c64), ROW(PROTO_EPROM_28PIN, &HOST_AM27C64, 13000, 100, 0x1F00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x0115},
    /* Memory_Datasheets/21/2764.pdf p.7 Figure 3, p.8 (inteligent Programming: VPP 21 V, VCC 6 V,
     * 1 ms /PGM pulses with /CE low, at most 15, a 4X ms overprogram pulse).
     * Chip ID: Memory_Datasheets/21/2764.pdf p.10: A9 at VID 11.5-12.5 V, codes 89h 02h. Pin map:
     * Memory_Datasheets/21/2764.pdf p.1 Figure 2 Pin Configurations. */
    {"2764", E27(i2764), ROW(PROTO_EPROM_28PIN, &HOST_I2764, 18000, 1000, 0x1F00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x8908},
    /* Memory_Datasheets/21/27128.pdf p.7 Figure 3, p.8: as the 2764. The extract has no identifier
     * codes: no chip ID test. Pin map: Memory_Datasheets/21/27128.pdf p.1 Figure 2 Pin
     * Configurations. */
    {"27128", E27(i27128), ROW(PROTO_EPROM_28PIN, &HOST_I27128, 18000, 1000, 0x3F00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_READ)},
    /* Memory_Datasheets/21/UPD2764.pdf p.1, p.3: VPP 21 V, high-speed mode at VCC 6 V. No identifier:
     * no chip ID test. Pin map: Memory_Datasheets/21/UPD2764.pdf p.1 Pin Configuration. */
    {"upd2764", E27(upd2764), ROW(PROTO_EPROM_28PIN, &HOST_UPD2764, 18000, 1000, 0x1F00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_READ)},
    /* Memory_Datasheets/47/HN482764G.pdf p.1, p.4: VPP 21 V, high performance programming at
     * VCC 6 V. No identifier: no chip ID test. Pin map: Memory_Datasheets/47/HN482764G.pdf p.1 Pin
     * Arrangement. */
    {"hn482764g", E27(hn482764g), ROW(PROTO_EPROM_28PIN, &HOST_HN482764G, 21000, 1000, 0x1F00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_READ)},
    /* Memory_Datasheets/23/AM27C080.pdf p.6, p.7: 100 us /CE pulses with OE/VPP at 12.75 V, the verify
     * with OE/VPP at VIL. The write is at the top of the part (A19 = 1). A19 is on chip pin 1 and VPP
     * is on /OE, so no rail route connects to pin 1 (_shared/ds_socket.h). Pin map:
     * Memory_Datasheets/23/AM27C080.pdf p.2 CONNECTION DIAGRAMS (DIP). */
    {"am27c080", E27(am27c080), ROW(PROTO_EPROM_32PIN, &HOST_AM27C080, 13000, 100, 0xFFF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x011C},
    /* Memory_Datasheets/23/M27C801.pdf p.9 Figure 8 (PRESTO IIB: MARGIN MODE, 50 us /E pulses, at
     * most 25, CHECK ALL BYTES at 6 V and 4.2 V), p.8 Table 11. Pin map:
     * Memory_Datasheets/23/M27C801.pdf p.2 Figure 2A DIP Connections. */
    {"m27c801", E27(m27c801), ROW(PROTO_EPROM_32PIN, &HOST_M27C801, 13000, 50, 0xFFF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x2042},
    /* Memory_Datasheets/24/AM27C020.pdf p.5, p.6: as the AM27C128, PGM# on pin 31. Pin map:
     * Memory_Datasheets/24/AM27C020.pdf p.2 CONNECTION DIAGRAMS (DIP). */
    {"am27c020", E27(am27c020), ROW(PROTO_EPROM_32PIN, &HOST_AM27C020, 13000, 100, 0x3FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x0197},
    /* Memory_Datasheets/47/AM27C010.pdf p.5, p.6: as the AM27C020, PGM# on pin 31, codes 01h 0Eh.
     * Pin map: Memory_Datasheets/47/AM27C010.pdf p.2 CONNECTION DIAGRAMS (DIP). */
    {"am27c010", E27(am27c010), ROW(PROTO_EPROM_32PIN, &HOST_AM27C010, 13000, 100, 0x1FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x010E},
    /* Memory_Datasheets/47/AM27H010.pdf p.6, p.7: the AM27C010 Flashrite algorithm, the read row with
     * VPP at VIH, codes 01h 0Eh. Pin map: Memory_Datasheets/47/AM27H010.pdf p.2 CONNECTION DIAGRAMS
     * (DIP). */
    {"am27h010", E27(am27h010), ROW(PROTO_EPROM_32PIN, &HOST_AM27H010, 13000, 100, 0x1FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x010E},
    /* Memory_Datasheets/47/AM27C040.pdf p.5, p.6: as the AM27C256 (the 27256 kind), CE#/PGM# on pin 22,
     * codes 01h 9Bh. Pin map: Memory_Datasheets/47/AM27C040.pdf p.2 CONNECTION DIAGRAMS (DIP). */
    {"am27c040", E27(am27c040), ROW(PROTO_EPROM_32PIN, &HOST_AM27C040, 13000, 100, 0x7FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x019B},
    /* Memory_Datasheets/47/MX27C1000.pdf p.6 Figure 2 (fast programming, 25 pulses), p.4 Mode Select Table, p.10 tPW.
     * Chip ID: Memory_Datasheets/47/MX27C1000.pdf p.3, p.4: A9 at VH, VPP = VCC, codes C2h 0Eh. Pin map:
     * Memory_Datasheets/47/MX27C1000.pdf p.1 PIN CONFIGURATIONS. */
    {"mx27c1000", E27(mx27c1000), ROW(PROTO_EPROM_32PIN, &HOST_MX27C1000, 13000, 100, 0x1FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0xC20E},
    /* Memory_Datasheets/47/AT27C010.pdf p.7 Rapid Programming Algorithm (one pulse, then at most 10 with a verify), p.3 Operating Modes, p.7 tPW.
     * Chip ID: Memory_Datasheets/47/AT27C010.pdf p.3, p.7: A9 at VH, codes 1Eh 05h. Pin map:
     * Memory_Datasheets/47/AT27C010.pdf p.1 Pin Configurations (PDIP) */
    {"at27c010", E27(at27c010), ROW(PROTO_EPROM_32PIN, &HOST_AT27C010, 13000, 100, 0x1FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x1E05},
    /* Memory_Datasheets/47/AT27C020.pdf p.9 Rapid Programming Algorithm (one pulse, then at most 10 with a verify), p.4 Operating Modes, p.8 tPW.
     * Chip ID: Memory_Datasheets/47/AT27C020.pdf p.4, p.8: A9 at VH, codes 1Eh 86h. Pin map:
     * Memory_Datasheets/47/AT27C020.pdf p.2 2.2 32-lead PDIP Top View */
    {"at27c020", E27(at27c020), ROW(PROTO_EPROM_32PIN, &HOST_AT27C020, 13000, 100, 0x3FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x1E86},
    /* Memory_Datasheets/47/AT27C040.pdf p.8 Figure 7-1 Rapid Programming Algorithm (one /CE pulse, then at most 10 with a verify), p.3 Table 6-1, p.7 Table 6-4 tPW.
     * Chip ID: Memory_Datasheets/47/AT27C040.pdf p.3 note 4, p.7 Table 6-5: A9 at VH, codes 1Eh 0Bh. Pin map:
     * Memory_Datasheets/47/AT27C040.pdf p.2 32-lead PDIP */
    {"at27c040", E27(at27c040), ROW(PROTO_EPROM_32PIN, &HOST_AT27C040, 13000, 100, 0x7FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x1E0B},
    /* Memory_Datasheets/47/W27C020.pdf p.10 Smart Programming, p.11 Smart Erase, p.3 Table of Operating Modes, p.7 TPWP and TPWE.
     * Chip ID: Memory_Datasheets/47/W27C020.pdf p.3: A9 at VHH, codes DAh 85h. Pin map: Memory_Datasheets/47/W27C020.pdf p.1 Pin Configurations (32-pin DIP) */
    {"w27c020", E27(w27c020), ROW(PROTO_EPROM_32PIN, &HOST_W27C020, 12000, 100, 0x3FF00, DB_FLAGS_ERASABLE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_ERASE, OP_READ), 0xDA85},
    /* Memory_Datasheets/47/TMS27C010A.pdf p.4 Figure 1 SNAP! Pulse programming (one pulse, then at most 10 with a verify), p.2 Table 2, p.8 tw(PGM).
     * Chip ID: Memory_Datasheets/47/TMS27C010A.pdf p.5 Table 3: A9 at VH, codes 97h D6h. Pin map:
     * Memory_Datasheets/47/TMS27C010A.pdf p.1 J package top view */
    {"tms27c010a", E27(tms27c010a), ROW(PROTO_EPROM_32PIN, &HOST_TMS27C010A, 13000, 100, 0x1FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x97D6},
    /* Memory_Datasheets/47/TMS27C020.pdf p.5 Figure 1 SNAP! Pulse programming (one pulse, then at most 10 with a verify), p.2 Table 2, p.9 tw(PGM).
     * Chip ID: Memory_Datasheets/47/TMS27C020.pdf p.4 Table 3: A9 at VH, codes 97h 32h. Pin map:
     * Memory_Datasheets/47/TMS27C020.pdf p.1 J package top view */
    {"tms27c020", E27(tms27c020), ROW(PROTO_EPROM_32PIN, &HOST_TMS27C020, 13000, 100, 0x3FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x9732},
    /* Memory_Datasheets/47/TMS27C040.pdf p.4 Figure 1 SNAP! Pulse programming (one pulse, then at most 10 with a verify), p.2 Table 2, p.7 tw(PGM).
     * Chip ID: Memory_Datasheets/47/TMS27C040.pdf p.3 Table 3: A9 at VH, codes 97h 50h. Pin map:
     * Memory_Datasheets/47/TMS27C040.pdf p.1 J package top view */
    {"tms27c040", E27(tms27c040), ROW(PROTO_EPROM_32PIN, &HOST_TMS27C040, 13000, 100, 0x7FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x9750},
    /* Memory_Datasheets/47/NM27C010.pdf p.6 Figure 1 Turbo Programming Algorithm (at most 10 pulses), p.8 Table 1, p.4 tPW.
     * Chip ID: Memory_Datasheets/47/NM27C010.pdf p.7, p.8 Table 2: A9 at 12 V, codes 8Fh 86h. Pin map:
     * Memory_Datasheets/47/NM27C010.pdf p.2 DIP pin configurations */
    {"nm27c010", E27(nm27c010), ROW(PROTO_EPROM_32PIN, &HOST_NM27C010, 13000, 100, 0x1FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x8F86},
    /* Memory_Datasheets/47/NM27C040.pdf p.6 Figure 1 Turbo Programming Algorithm (at most 10 pulses), p.8 Table 1, p.5 tPW.
     * Chip ID: Memory_Datasheets/47/NM27C040.pdf p.7, p.8 Table 2: A9 at 12 V, codes 8Fh 08h. Pin map:
     * Memory_Datasheets/47/NM27C040.pdf p.2 DIP pin configurations */
    {"nm27c040", E27(nm27c040), ROW(PROTO_EPROM_32PIN, &HOST_NM27C040, 13000, 100, 0x7FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x8F08},
    /* Memory_Datasheets/47/AT27C080.pdf p.8 Rapid Programming Algorithm (one 50 us /CE pulse, then at most 10 with a verify), p.3 Operating Modes, p.7 tPW.
     * Chip ID: Memory_Datasheets/47/AT27C080.pdf p.3 note 4, p.7: A9 at VH, codes 1Eh 8Ah. Pin map:
     * Memory_Datasheets/47/AT27C080.pdf p.1 PDIP Top View */
    {"at27c080", E27(at27c080), ROW(PROTO_EPROM_32PIN, &HOST_AT27C080, 13000, 50, 0xFFF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x1E8A},
    /* Memory_Datasheets/47/W27C010.pdf p.10 Smart Programming, p.11 Smart Erase, p.3 Table of Operating Modes, p.7 TPWP and TPWE.
     * Chip ID: Memory_Datasheets/47/W27C010.pdf p.3: A9 at VHH, codes DAh 01h. Pin map: Memory_Datasheets/47/W27C010.pdf p.1 Pin Configurations (32-pin DIP) */
    {"w27c010", E27(w27c010), ROW(PROTO_EPROM_32PIN, &HOST_W27C010, 12000, 100, 0x1FF00, DB_FLAGS_ERASABLE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_ERASE, OP_READ), 0xDA01},
    /* Memory_Datasheets/47/W27E040.pdf p.10 Smart Programming, p.11 Smart Erase, p.3 Table of Operating Modes, p.7 TPWP and TPWE.
     * Chip ID: Memory_Datasheets/47/W27E040.pdf p.3: A9 at VHH, codes DAh 86h. Pin map: Memory_Datasheets/47/W27E040.pdf p.1 Pin Configurations (32-pin DIP) */
    {"w27e040", E27(w27e040), ROW(PROTO_EPROM_32PIN, &HOST_W27E040, 12000, 100, 0x7FF00, DB_FLAGS_ERASABLE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_ERASE, OP_READ), 0xDA86},
    /* Memory_Datasheets/47/MX27C8000.pdf p.4 Figure 1 (50 us /CE pulses with a verify, at most 25), p.3 Mode Select Table, p.7 tPW.
     * Chip ID: Memory_Datasheets/47/MX27C8000.pdf p.2, p.3: A9 at VH, codes C2h 80h. Pin map:
     * Memory_Datasheets/47/MX27C8000.pdf p.1 Pin Configurations (32 PDIP) */
    {"mx27c8000", E27(mx27c8000), ROW(PROTO_EPROM_32PIN, &HOST_MX27C8000, 13000, 50, 0xFFF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0xC280},
    /* Memory_Datasheets/47/I27C010.pdf p.9 Figure 4 Quick-Pulse Programming (100 us pulses with a verify, at most 25), p.7 Table 1, p.10 tPW.
     * Chip ID: Memory_Datasheets/47/I27C010.pdf p.8, p.7 Table 1: A9 at VID, codes 89h 35h. Pin map:
     * Memory_Datasheets/47/I27C010.pdf p.2 Figure 2 DIP Pin Configuration */
    {"i27c010", E27(i27c010), ROW(PROTO_EPROM_32PIN, &HOST_I27C010, 12000, 100, 0x1FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x8935},
    /* Memory_Datasheets/47/I27C020.pdf p.8 Figure 4 Quick-Pulse Programming (100 us pulses with a verify, at most 25), p.6 Table 1, p.9 tPW.
     * Chip ID: Memory_Datasheets/47/I27C020.pdf p.7, p.6 Table 1: A9 at VID, codes 89h 34h. Pin map:
     * Memory_Datasheets/47/I27C020.pdf p.2 Figure 2 DIP Pin Configuration */
    {"i27c020", E27(i27c020), ROW(PROTO_EPROM_32PIN, &HOST_I27C020, 12750, 100, 0x3FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x8934},
    /* Memory_Datasheets/47/I27C040.pdf p.8 Figure 3 Quick-Pulse Programming (100 us /CE pulses with a verify, at most 25), p.5 Table 1, p.9 tPW.
     * Chip ID: Memory_Datasheets/47/I27C040.pdf p.6, p.5 Table 1: A9 at VID, codes 89h 3Dh. Pin map:
     * Memory_Datasheets/47/I27C040.pdf p.2 Figure 2 DIP Pin Configuration */
    {"i27c040", E27(i27c040), ROW(PROTO_EPROM_32PIN, &HOST_I27C040, 12750, 100, 0x7FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x893D},
    /* Memory_Datasheets/47/IS27C010.pdf p.10 Programming Flow Chart (100 us pulses with a verify, at most 25), p.4 Truth Table, p.8 tPW.
     * The row VPP 12.75 V is the maximum of the p.8 range 12.25 V to 12.75 V. Chip ID: Memory_Datasheets/47/IS27C010.pdf p.4
     * Auto Select: A9 at VH, codes D5h 0Eh. Pin map: Memory_Datasheets/47/IS27C010.pdf p.2 */
    {"is27c010", E27(is27c010), ROW(PROTO_EPROM_32PIN, &HOST_IS27C010, 12750, 100, 0x1FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0xD50E},
    /* Memory_Datasheets/47/IS27HC010.pdf p.10 Programming Flow Chart (100 us pulses with a verify, at most 25), p.4 Function Table, p.8 tPW.
     * Chip ID: Memory_Datasheets/47/IS27HC010.pdf p.4 Auto Select: A9 at VH, codes D5h 0Eh. Pin map:
     * Memory_Datasheets/47/IS27HC010.pdf p.2 */
    {"is27hc010", E27(is27hc010), ROW(PROTO_EPROM_32PIN, &HOST_IS27HC010, 12750, 100, 0x1FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0xD50E},
    /* Memory_Datasheets/47/MSM27C2000.pdf p.7 Programming Flow Chart (100 us pulses with a verify, at most 25), p.2 Function Table, p.5 tPW.
     * Chip ID: Memory_Datasheets/47/MSM27C2000.pdf p.6: A9 at 12 V, codes AEh 89h. Pin map: Memory_Datasheets/47/MSM27C2000.pdf p.1 */
    {"msm27c2000", E27(msm27c2000), ROW(PROTO_EPROM_32PIN, &HOST_MSM27C2000, 12500, 100, 0x3FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0xAE89},
    /* Memory_Datasheets/47/NM27P040.pdf p.7 Figure 1 (100 us CE/PGM pulses with a verify, at most 25), p.9 Table I, p.6 tPW.
     * Chip ID: Memory_Datasheets/47/NM27P040.pdf p.8, p.9 Table II: A9 at 12 V, codes 8Fh 08h. Pin map:
     * Memory_Datasheets/47/NM27P040.pdf p.2. The row VPP 13.0 V is in the p.6 VPP range, 12.5 V to 13.0 V. */
    {"nm27p040", E27(nm27p040), ROW(PROTO_EPROM_32PIN, &HOST_NM27P040, 13000, 100, 0x7FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x8F08},
    /* Memory_Datasheets/47/TMS27C010.pdf p.5 Figure 2 8-bit programming (0.5 ms pulses with a verify, at most 15), p.2 mode table, p.9 tw(PGM).
     * Chip ID: Memory_Datasheets/47/TMS27C010.pdf p.6, p.2: A9 at VH, codes 97h 46h. Pin map: Memory_Datasheets/47/TMS27C010.pdf p.1 */
    {"tms27c010", E27(tms27c010), ROW(PROTO_EPROM_32PIN, &HOST_TMS27C010, 12500, 500, 0x1FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0x9746},
    /* Memory_Datasheets/47/MX27C2000A.pdf p.4 Figure 1 (one 10 us /PGM pulse with a verify, at most 25), p.3 Mode Select Table, p.7 tPW 10-50 us. Chip ID: Memory_Datasheets/47/MX27C2000A.pdf p.2, p.3: A9 at VH, codes C2h C3h. */
    {"mx27c2000a", E27(mx27c2000a), ROW(PROTO_EPROM_32PIN, &HOST_MX27C2000A, 13000, 10, 0x3FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0xC2C3},
    /* Memory_Datasheets/47/MX27C8000A.pdf p.4 Figure 1 (50 us /CE pulses with a verify, at most 25), p.3 Mode Select Table, p.7 tPW 10-50 us. Chip ID: Memory_Datasheets/47/MX27C8000A.pdf p.2, p.3: A9 at VH, codes C2h 02h. */
    {"mx27c8000a", E27(mx27c8000a), ROW(PROTO_EPROM_32PIN, &HOST_MX27C8000A, 13000, 50, 0xFFF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0xC202},
    /* Memory_Datasheets/47/MX27C2000.pdf p.5 Figure 2 (fast programming, 25 pulses), p.3 Mode Select Table, p.8 tPW.
     * Chip ID: Memory_Datasheets/47/MX27C2000.pdf p.2, p.3: A9 at VH, VPP = VCC, codes C2h 20h. Pin map:
     * Memory_Datasheets/47/MX27C2000.pdf p.1 PIN CONFIGURATIONS. */
    {"mx27c2000", E27(mx27c2000), ROW(PROTO_EPROM_32PIN, &HOST_MX27C2000, 13000, 100, 0x3FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0xC220},
    /* Memory_Datasheets/47/MX27C4000.pdf p.5 Figure 2 (fast programming, 25 pulses), p.3 Mode Select Table, p.8 tPW.
     * Chip ID: Memory_Datasheets/47/MX27C4000.pdf p.2, p.3: A9 at VH, VPP = VCC, codes C2h 40h. Pin map:
     * Memory_Datasheets/47/MX27C4000.pdf p.1 PIN CONFIGURATIONS. */
    {"mx27c4000", E27(mx27c4000), ROW(PROTO_EPROM_32PIN, &HOST_MX27C4000, 13000, 100, 0x7FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0xC240},
    /* Memory_Datasheets/26/MX27C1000A.pdf p.4 Figure 1 (fast programming: 10-50 us pulses, at most
     * 25, VERIFY ALL BYTES at 5.25 V), p.3 (the read row: VPP = VCC), p.7.
     * Chip ID: Memory_Datasheets/26/MX27C1000A.pdf p.2, p.3: A9 at VH, VPP = VCC, codes C2h CAh. Pin
     * map: Memory_Datasheets/26/MX27C1000A.pdf p.1 PIN CONFIGURATIONS (32 PDIP/SOP). */
    {"mx27c1000a", E27(mx27c1000a), ROW(PROTO_EPROM_32PIN, &HOST_MX27C1000A, 13000, 10, 0x1FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0xC2CA},
    /* Memory_Datasheets/26/MX27C4000A.pdf p.4 Figure 1, p.3 (the 27256 kind on 32 pins), p.7. Pin
     * map: Memory_Datasheets/26/MX27C4000A.pdf p.1 PIN CONFIGURATIONS (32 PDIP/SOP). */
    {"mx27c4000a", E27(mx27c4000a), ROW(PROTO_EPROM_32PIN, &HOST_MX27C4000A, 13000, 10, 0x7FF00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_READ), 0xC2C0},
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
     OPS(OP_WRITE, OP_WRITE_IN_PAGE_7, OP_CHECK_CHIP_ID, OP_READ), 0x8985, 0x1FF00},
    /* Memory_Datasheets/19/AT27C011.pdf p.7 (Rapid Programming: one 100 us PGM/WE pulse per
     * address, then a verify and up to 10 more pulses, VCC 6.5 V, VPP 13 V), p.6.
     * Chip ID: Memory_Datasheets/19/AT27C011.pdf p.2, p.7: codes 1Eh 85h. Pin map:
     * Memory_Datasheets/19/AT27C011.pdf p.1 Pin Configurations (DIP). */
    {"at27c011", E27(at27c011), ROW(PROTO_EPROM_28PIN, &HOST_AT27C011, 13000, 100, 0x3F00, DB_FLAGS_NONE),
     OPS(OP_WRITE, OP_WRITE_IN_PAGE_7, OP_CHECK_CHIP_ID, OP_READ), 0x1E85, 0x1FF00},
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
     OPS(OP_WRITE, OP_WRITE_AT_25US, OP_CHECK_CHIP_ID, OP_ERASE, OP_READ), 0xBFA3, 0, 25},
    /* Pin map: Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.5 Figure 3 (28-pin PDIP). */
    {"sst27sf512", E27(sst27sf512), ROW(PROTO_EPROM_28PIN, &HOST_SST27SF512, 12000, 50, 0xFF00, DB_FLAGS_ERASABLE),
     OPS(OP_WRITE, OP_WRITE_AT_25US, OP_CHECK_CHIP_ID, OP_ERASE, OP_READ), 0xBFA4, 0, 25},
    /* p.22: the pulse is on PGM# with CE# low TCES before and TCEH after. The
     * erase (p.19) is a PGM# pulse too. Pin map:
     * Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.5 Figure 3 (32-pin PDIP). */
    {"sst27sf010", E27(sst27sf010), ROW(PROTO_EPROM_32PIN, &HOST_SST27SF010, 12000, 50, 0x1FF00, DB_FLAGS_ERASABLE),
     OPS(OP_WRITE, OP_WRITE_AT_25US, OP_CHECK_CHIP_ID, OP_ERASE, OP_READ), 0xBFA5, 0, 25},
    /* Pin map: Memory_Datasheets/22/SST27SF256-512-010-020.pdf p.5 Figure 3 (32-pin PDIP). */
    {"sst27sf020", E27(sst27sf020), ROW(PROTO_EPROM_32PIN, &HOST_SST27SF020, 12000, 50, 0x3FF00, DB_FLAGS_ERASABLE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_ERASE, OP_READ), 0xBFA6},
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
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_ERASE, OP_READ), 0xC2D2},
    /* Memory_Datasheets/25/MX26C4000B.pdf p.6 (100 us /CE pulses with /OE at VIH, VCC 6.25 V, at most
     * 25; then all bytes at 6 V and 4.2 V), p.13. The erase (p.7, p.12): A9 =
     * VPP = 12.5 V, VCC 5 V, 500 ms /CE pulses, an erase verify at VPP 12.5 V
     * after each, at most 10. Chip ID: p.3, p.5: A9 at VID, VPP = VPPL, codes
     * C2h C0h. Rev 2.x: pin 1 is VPE or 0 V, a HARDWARE warning (I_IDVPP). On
     * Rev 0/1 the read-high of A18 puts pin 1 at VCC through D33. Pin map:
     * Memory_Datasheets/25/MX26C4000B.pdf p.1 PIN CONFIGURATIONS (32 PDIP/SOP). */
    {"mx26c4000", E27(mx26c4000b), ROW(PROTO_EPROM_32PIN, &HOST_MX26C4000, 12000, 100, 0x7FF00, DB_FLAGS_ERASABLE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_ERASE, OP_READ), 0xC2C0},
    /* Memory_Datasheets/25/MX26C2000B.pdf p.3-8, p.13: write and erase with the 28F010 command set
     * at VPPH (QuickPulse28F); the row uses protocol 0x08 (27C pulses) with the database VPP
     * (a 27C protocol for a part with a command set). Chip ID: p.4, p.5: A9 at VID 12.0 V +- 0.5 V with VPP = VPPL, codes C2h C3h. Read:
     * p.5 Table 1 BUS OPERATIONS: Read is VPP at VPPL, /CE and /OE at VIL, /WE at VIH. Pin map:
     * Memory_Datasheets/25/MX26C2000B.pdf p.1 Pin Configurations (32 PDIP/SOP). */
    {"mx26c2000", QP28F(mx26c2000b), ROW(PROTO_EPROM_32PIN, &HOST_MX26C2000, 12000, 100, 0x3FF00, DB_FLAGS_ERASABLE),
     OPS(OP_WRITE, OP_CHECK_CHIP_ID, OP_ERASE, OP_READ), 0xC2C3, 0, 0, nullptr, nullptr,
     "Memory_Datasheets/25/MX26C2000B.pdf p.5 Table 1"},
};

#undef ROW
#undef E27
#undef QP28F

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

/* The write tests of a MODEL_EPROM27 part: the part's WriteForm, or the
 * write of 16 bytes at the start where the fourth byte needs three pulses
 * (not on a part with one pulse per byte: SST27SF). */
static WriteForm write_form(const EpromPart& p) {
    if (p.write) {
        return *p.write;
    }
    const WriteRun run = {16, 3, p.spec().max_pulses != 1 ? 3u : 0u};
    return {run, true};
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

/* ---- The operation tests --------------------------------------------------- */

/* The write of the part's WriteForm at `start` (base_write). */
static void part_write(Eprom27& chip, const EpromPart& p, const Target& t, uint32_t start) {
    const WriteForm form = write_form(p);
    const WriteRun& run = form.run;
    if (run.pulses != 0) {
        chip.pulses_needed[start + run.slow] = run.pulses;
    }
    Expect e;
    if (form.margin) {
        e.warn(I_MARGIN); /* the only HARDWARE rule of a write: margin */
    }
    base_write(chip, t, start, run.len, e);
}

/* The erase of a part that holds 00h in every byte (base_erase). A part with
 * one_erase also gets exactly one erase pulse. */
static void part_erase(Eprom27& chip, const EpromPart& p, const Target& t) {
    base_erase(chip, t, 0x00, Expect());
    if (p.one_erase) {
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, chip.erases, p.one_erase);
    }
}

/* The command-register model (QuickPulse28F).
 *
 * Memory_Datasheets/25/MX26C2000B.pdf p.3-8, p.13: the 28F010 command set
 * with VPP at VPPH (12.5-13.0 V, p.10): 40H, the address and the data,
 * 10 us, C0H, 6 us, a read, at most 25 pulses; the erase 20H 20H, 100 ms,
 * A0H, 6 us, a read, at most 30.
 */
static void qp_part_test(const EpromPart& p, int op) {
    QuickPulse28F chip(p.qp());
    const Target t = row_of(p);
    const Expect e;
    switch (op) {
        case OP_WRITE: base_write(chip, t, p.start, 16, e); break;
        case OP_CHECK_CHIP_ID: base_chip_id(chip, t, p.chip_id, e); break;
        case OP_ERASE: base_erase(chip, t, 0x00, e); break;
        case OP_READ: base_read(chip, t, p.read_cite ? p.read_cite : read_cite(p.qp()), e); break;
        default: TEST_FAIL_MESSAGE("the operation has no test"); break;
    }
}

/* The test of one part operation. */
static void part_test(const EpromPart& p, int op) {
    if (p.model == MODEL_QP28F) {
        qp_part_test(p, op);
        return;
    }
    Eprom27 chip(p.spec());
    const Target t = row_of(p);
    switch (op) {
        case OP_WRITE: part_write(chip, p, t, p.start); break;
        case OP_WRITE_IN_PAGE_7: part_write(chip, p, t, p.page7_start); break;
        case OP_WRITE_AT_25US: {
            Target slow = t;
            part_write(chip, p, slow.pulse(p.slow_pulse_us), p.start);
            break;
        }
        /* The only HARDWARE rule of an identifier read: id_vpp. */
        case OP_CHECK_CHIP_ID: base_chip_id(chip, t, p.chip_id, Expect().warn(I_IDVPP)); break;
        case OP_ERASE: part_erase(chip, p, t); break;
        case OP_READ: base_read(chip, t, p.read_cite ? p.read_cite : read_cite(p.spec()), Expect()); break;
        default: TEST_FAIL_MESSAGE("the operation has no test"); break;
    }
}

/* ---- M27C512 (0x07, PRESTO IIB) ----------------------------------------- */

/* M27C512.pdf p.7 Figure 4: a byte that needs three pulses gets a verify
 * after each and programs. */
static void test_m27c512_byte_that_needs_three_pulses_programs(void) {
    const EpromPart& p = *find_part("m27c512");
    Eprom27 chip(p.spec());
    chip.pulses_needed[p.start + 3] = 3;
    base_write(chip, row_of(p), p.start, 16, Expect().warn(I_MARGIN));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(3, chip.pulses[p.start + 3], "three pulses for the slow byte");
}

/* M27C512.pdf p.7 Figure 4: after 25 pulses with no good verify, FAIL. The
 * byte gets exactly 25 pulses before the flow ends at FAIL. */
static void test_m27c512_byte_that_never_programs_fails_after_25_pulses(void) {
    const EpromPart& p = *find_part("m27c512");
    Eprom27 chip(p.spec());
    chip.pulses_needed[p.start + 5] = 1000;
    base_write(chip, row_of(p), p.start, 8,
               Expect().warn(I_MARGIN).fails().source("M27C512.pdf p.7 Figure 4: FAIL after 25 pulses"));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(25, chip.pulses[p.start + 5], "M27C512.pdf p.7 Figure 4: exactly 25 pulses");
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv, ds::FIRMWARE_SUITE)) return r;
    UNITY_BEGIN();
    RUN_GROUP_TEST(test_m27c512_byte_that_needs_three_pulses_programs, HOST_M27C512, "write");
    RUN_GROUP_TEST(test_m27c512_byte_that_never_programs_fails_after_25_pulses, HOST_M27C512, "write");
    run_part_table(kEpromParts, kEpromOpName, OP_COUNT, has_op, part_test, __LINE__);
    report_untested_groups();
    return ds::end_tests();
}
