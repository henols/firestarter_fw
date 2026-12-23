/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Protocol 0x0B (24-pin EPROM, configure_eprom) against datasheet models
 * (_shared/ds_models/eprom27.h, specs and feature matrix in eprom27_parts.h;
 * the TMS2716 in tms2716.h) of the Intel 2716 and 2732A, and of each 24-pin
 * part of Memory_Datasheets/ folders 27-30 that has a database row. Most are
 * programmed with ONE pulse of about 50 ms per byte. The Am2716B, Am2732B,
 * NMC27C16B and NMC27C32B have a fast algorithm with a pulse limit.
 *
 * Each test runs the real handler through the virtual socket and asserts what
 * the datasheet requires. Every voltage is correct: a pin is at LOGIC_LOW,
 * LOGIC_HIGH, VPP or VPE, and the latch bits select the level of the rail
 * (_shared/ds_socket.h). The firmware selects the rail from the database VPP
 * of the row (eprom.cpp eprom_hv_route_mask). The pulse is the database pulse
 * of the row. The clock checks only minimum times.
 *
 * The TI 2532 row is not here: its pin 18 is A11 and pin 20 is PD/PGM, the
 * shield drives them as /CE and /OE, and the host refuses the row. The model
 * of the part (tms2532()) has self-tests only.
 *
 * A datasheet rule is a hard rule: a test that the firmware fails is a known
 * failure with its GitHub issue, and its assertions stay strict. A HARDWARE
 * rule is a warning: the test prints it and passes.
 */

#include <string>

#include "../_shared/ds_part_table.h"
#include "../_shared/ds_models/eprom27_parts.h"
#include "../_shared/ds_models/tms2716.h"
#include "../_shared/host_pin_maps.h"

using namespace ds;

/* Each test gives the firmware the pin map of its row from the host database
 * (_shared/host_pin_maps.h) and wires the model as the DIP pinout of its
 * datasheet shows (EpromSpec::pinout). 2716.pdf p. 2 Table 1: CE/PGM is pin
 * 18, OE pin 20, VPP pin 21. 2732A.pdf p. 4: OE/VPP is pin 20. */

/* The database VPP of both parts (chip_database.json "vpp_mv"). */
static const uint16_t DB_VPP = 25000;

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

/* The issues of the known failures, and the rule keys that each tracks. */
/* The 0x0B row selects the rail without the drop bit (eprom_rows.toml
 * vpp_path), so every program pulse has VPP at VPE. */
#define I_VPE "#310" /* the program pulse on the rail without the drop bit (VPE) */
#define K_VPE "mode"
#define R_VPE "program pulses with VPP at VPE; "
/* The 2716-type parts have VPP on pin 21 (socket pin 25). On a Rev 0/1 shield
 * no route reaches that pin, and the socket prints a HARDWARE warning and does
 * not run the test. So their known failures are on Rev 2.x only (DS_REV2). */
#define I_2716 "#256"   /* 2716: 500 us /CE-low pulses, not one 50 ms CE high pulse */
#define K_2716 "vpp_standby tOES tDH tAH tPW vpp_drop"
#define I_2732A "#257" /* 2732A row: 500 us pulses */
#define K_2732A "tPW"
#define I_DB24 "#270"   /* the row pulse is not the datasheet value */
#define I_FAST24 "#271" /* 0x0B: no datasheet pulse limit, overprogram or final check */
#define I_TMS2716 "#272" /* HARDWARE: the shield has no -5 V (VBB) and no +12 V (VDD) */
#define I_TDH "#251"    /* tDH: the next latch write 1 us after the pulse */
#define K_FAST_2716 "vpp_standby tOES tDH tAH tPW vpp_drop verify_between max_pulses"
#define K_FAST_2732 "tPW tDH max_pulses"

/* ----------------------------------------------------------------------
 * The part table. Each part gets one test for each operation that the
 * table gives it, test_<part>_<operation>:
 *   write    a write of 4 bytes of pattern() at `start`, as the host sends
 *            it for the row: the database VPP and pulse (base_write). The
 *            model sees no break of a rule, the firmware reports no error,
 *            and the part holds the bytes.
 *   read     the read row of the mode table (spec.cite_modes): the part holds
 *            address_pattern(), the host reads the whole row, and each byte
 *            must be the byte at its address (base_read). The TMS2716 has no
 *            read test: the shield cannot supply the part (I_TMS2716).
 *   pin_map_matches_the_datasheet
 *            the row puts each pin where the DIP drawing of the datasheet
 *            (spec.pinout) has it
 *
 * A part operation that the firmware does not do as the datasheet shows is
 * in kKnown. That operation is a known failure, and it gets a guard
 * (_breaks_only_tracked_rules) that runs in every run of the suites.
 * ---------------------------------------------------------------------- */

enum Eprom24Op { OP_WRITE, OP_READ, OP_PIN_MAP, OP_COUNT };
static const char* const kEprom24OpName[OP_COUNT] = {"write", "read", "pin_map_matches_the_datasheet"};

struct Eprom24Part {
    const char* name;
    const EpromSpec& (*spec)(); /* nullptr: the TMS2716 (tms2716.h), which has no EpromSpec */
    const HostRow* row;         /* the part's database row */
    uint32_t start;             /* the first address of the write */
    uint16_t vpp_mv;            /* the database VPP of the row */
    uint32_t pulse_us;          /* the database pulse of the row (0: the table gives no write) */
    const char* hw;             /* the shield issue of the HARDWARE rules of the part (nullptr: none) */
};

#define WRITE(start, vpp_mv, pulse_us) start, vpp_mv, pulse_us

static const Eprom24Part kEprom24Parts[] = {
    /* INTEL M2716 row (25 V, 500 us). 2716.pdf p.2: one 45-55 ms active-high
     * pulse on CE/PGM per byte. CE/PGM low with VPP on is Program Inhibit.
     * 2716.pdf p.1 Figure 1 Pin Configuration. */
    {"2716", i2716, &HOST_2716, WRITE(0x100, DB_VPP, 500), nullptr},
    /* INTEL 2732A row (25 V, 500 us). 2732A.pdf p.4 and p.6: one CE low pulse
     * of 20-55 ms (50 typical) per byte with OE/VPP at VPP.
     * 2732A.pdf p.1 Figure 2 Pin Configuration. */
    {"2732a", i2732a, &HOST_2732, WRITE(0x200, DB_VPP, 500), nullptr},
    /* TI 2516 row (25 V, 500 us). Memory_Datasheets/27/TMS2516.pdf p.2, p.5: one
     * 45-55 ms high pulse on PD/PGM with /CS high, the JEDEC 2716 pins.
     * Memory_Datasheets/27/TMS2516.pdf p.1 24-pin dual-in-line package. */
    {"tms2516", tms2516, &HOST_TMS2516, WRITE(0x100, 25000, 500), nullptr},
    /* AMD AM2716 row (18 V, 500 us). Memory_Datasheets/29/AM2716.pdf p.1, p.4:
     * one 45-55 ms CE/PGM high pulse.
     * Memory_Datasheets/29/AM2716.pdf p.1 CONNECTION DIAGRAM. */
    {"am2716", am2716, &HOST_AM2716, WRITE(0x100, 18000, 500), nullptr},
    /* FUJITSU MBM2716 row (12 V, 500 us). Memory_Datasheets/29/MBM2716.pdf p.2,
     * p.5: one 45-55 ms CE/PGM high pulse.
     * Memory_Datasheets/29/MBM2716.pdf p.1 PIN ASSIGNMENT. */
    {"mbm2716", mbm2716, &HOST_MBM2716, WRITE(0x100, 12000, 500), nullptr},
    /* FAIRCHILD and NSC NMC27C16 rows (18 V, 500 us).
     * Memory_Datasheets/29/NMC27C16.pdf p.5, p.7: one 45-55 ms CE/PGM high pulse.
     * Memory_Datasheets/29/NMC27C16.pdf p.2 Connection Diagram. */
    {"nmc27c16", nmc27c16, &HOST_NMC27C16, WRITE(0x100, 18000, 500), nullptr},
    /* FAIRCHILD and NSC NMC27C16B rows (13 V, 500 us).
     * Memory_Datasheets/29/NMC27C16B.pdf p.5-7: 100 us high pulses on CE/PGM,
     * up to 25, at VCC 6.25 V; then a verify of all bytes at 5 V.
     * Memory_Datasheets/29/NMC27C16B.pdf p.2 Connection Diagram. */
    {"nmc27c16b", nmc27c16b, &HOST_NMC27C16B, WRITE(0x100, 13000, 500), nullptr},
    /* AMD AM2716B row (13 V, 500 us). Memory_Datasheets/29/AM2716B-AM2732B.pdf
     * p.5, p.11-12: 1 ms high pulses on CE/PGM, up to 15, one overprogram pulse
     * per byte (tOPW 1.9-55 ms), a verify of all bytes at 5 V.
     * Memory_Datasheets/29/AM2716B-AM2732B.pdf p.2 CONNECTION DIAGRAMS (DIP, notes 1 and 2). */
    {"am2716b", am2716b, &HOST_AM2716B, WRITE(0x100, 13000, 500), nullptr},
    /* TI TMS2716 row (18 V, 1000 us). Memory_Datasheets/28/TMS2716.pdf p.1-3: a
     * three-supply part (VBB -5 V on pin 21, VDD +12 V on pin 19). The shield
     * cannot supply the part, so every rule of the model is HARDWARE and the test
     * prints them as a warning (I_TMS2716). It is not a known failure. The shield
     * cannot program the part, so the write must fail. The test checks that no
     * FIRMWARE rule breaks and that data reached the part.
     * Memory_Datasheets/28/TMS2716.pdf p.1 24-pin dual-in-line package. No row
     * can serve pins 19-21: pin 20 (A10) sits on socket pin 24, the /OE net, and
     * the shield has no VDD (pin 19) and no VBB (pin 21). The test prints them as
     * a HARDWARE warning (I_TMS2716). */
    {"tms2716", nullptr, &HOST_TMS2716, WRITE(0x100, 18000, 1000), I_TMS2716},
    /* INTEL 2732 row (shared with the 2732A: 25 V, 500 us).
     * Memory_Datasheets/30/2732.pdf p.6: OE/VPP to 25 V, a /CE low pulse of at
     * most 55 ms. The file gives no minimum pulse width.
     * Memory_Datasheets/30/2732.pdf p.3 2732 PIN CONFIGURATION. */
    {"2732", i2732, &HOST_2732, WRITE(0x200, 25000, 500), nullptr},
    /* SGS-THOMSON and ST ETC2732 rows (18 V, 1000 us).
     * Memory_Datasheets/30/ETC2732.pdf p.2, p.8: tPW 45-55 ms.
     * Memory_Datasheets/30/ETC2732.pdf p.1 PIN CONNECTIONS. */
    {"etc2732", etc2732, &HOST_ETC2732, WRITE(0x200, 18000, 1000), nullptr},
    /* SGS-THOMSON and ST M2732A rows (21 V, 500 us).
     * Memory_Datasheets/30/M2732A.pdf p.6: tPW 45-55 ms, tDH 2 us.
     * Memory_Datasheets/30/M2732A.pdf p.2 Figure 2 DIP Pin Connections. */
    {"m2732a", m2732a, &HOST_M2732A, WRITE(0x200, 21000, 500), nullptr},
    /* FUJITSU MBM2732 row (18 V, 200 us). Memory_Datasheets/30/MBM2732.pdf p.3,
     * p.6: tPW 45-55 ms.
     * Memory_Datasheets/30/MBM2732.pdf p.1 PIN ASSIGNMENT. */
    {"mbm2732", mbm2732, &HOST_MBM2732, WRITE(0x200, 18000, 200), nullptr},
    /* TI TMS2732A row (18 V, 1000 us). Memory_Datasheets/30/TMS2732A.pdf p.2,
     * p.5: tPW 9-11 ms.
     * Memory_Datasheets/30/TMS2732A.pdf p.1 J package (top view). */
    {"tms2732a", tms2732a, &HOST_TMS2732A, WRITE(0x200, 18000, 1000), nullptr},
    /* NSC NMC27C32B row (12 V, 200 us). Memory_Datasheets/30/NMC27C32B.pdf
     * p.5-7: 100 us pulses, up to 25, then a verify of all bytes at VCC 5 V.
     * Memory_Datasheets/30/NMC27C32B.pdf p.2 Connection Diagram. */
    {"nmc27c32b_nsc", nmc27c32b, &HOST_NMC27C32B_NSC, WRITE(0x200, 12000, 200), nullptr},
    /* FAIRCHILD NMC27C32B row (13 V, 200 us). Memory_Datasheets/30/NMC27C32B.pdf
     * p.5-7: 100 us pulses, up to 25, then a verify of all bytes at VCC 5 V.
     * Memory_Datasheets/30/NMC27C32B.pdf p.2 Connection Diagram. */
    {"nmc27c32b", nmc27c32b, &HOST_NMC27C32B, WRITE(0x200, 13000, 200), nullptr},
    /* AMD AM2732B row (13 V, 500 us). Memory_Datasheets/29/AM2716B-AM2732B.pdf
     * p.5, p.11-12: 1 ms /CE low pulses with OE/VPP at VPP, up to 15, one
     * overprogram pulse per byte (tOPW 1.9-55 ms), a verify of all bytes at 5 V.
     * Memory_Datasheets/29/AM2716B-AM2732B.pdf p.2 CONNECTION DIAGRAMS (DIP, notes 1 and 2). */
    {"am2732b", am2732b, &HOST_AM2732B, WRITE(0x200, 13000, 500), nullptr},
};

#undef WRITE

#define R_2716_KIND(part) R_VPE "500 us CE-low pulses, the " part " needs one 50 ms CE-high pulse"
#define R_FAST_32 "200 us pulses and no pulse limit, the NMC27C32B needs 100 us pulses, at most 25, and a final check"

/* The pulses do not program these parts, so each guard checks that the write
 * fails (GUARD_FAILS). The 2716-type parts have VPP on pin 21 (socket pin
 * 25): their known failures are on Rev 2.x only (DS_REV2). */
static const Known kKnown[] = {
    {"2716", OP_WRITE, I_VPE " " I_2716, K_VPE " " K_2716,
     R_VPE "500 us CE-low pulses, 2716 needs one 50 ms CE-high pulse", DS_REV2, GUARD_FAILS},
    {"2732a", OP_WRITE, I_VPE " " I_2732A, K_VPE " " K_2732A, R_VPE "500 us pulses, 2732A needs one 50 ms pulse", 0,
     GUARD_FAILS},
    {"tms2516", OP_WRITE, I_VPE " " I_2716, K_VPE " " K_2716,
     R_VPE "500 us CE-low pulses, the TMS2516 needs one 50 ms PD/PGM-high pulse", DS_REV2, GUARD_FAILS},
    {"am2716", OP_WRITE, I_VPE " " I_2716, K_VPE " " K_2716, R_2716_KIND("AM2716"), DS_REV2, GUARD_FAILS},
    {"mbm2716", OP_WRITE, I_VPE " " I_2716, K_VPE " " K_2716, R_2716_KIND("MBM2716"), DS_REV2, GUARD_FAILS},
    {"nmc27c16", OP_WRITE, I_VPE " " I_2716, K_VPE " " K_2716, R_2716_KIND("NMC27C16"), DS_REV2, GUARD_FAILS},
    {"nmc27c16b", OP_WRITE, I_VPE " " I_2716 " " I_FAST24 " " I_DB24, K_VPE " " K_FAST_2716,
     R_VPE "CE-low pulses of 500 us and no pulse limit, the NMC27C16B needs 100 us high pulses, at most 25, "
           "and a final check",
     DS_REV2, GUARD_FAILS},
    {"am2716b", OP_WRITE, I_VPE " " I_2716 " " I_FAST24 " " I_DB24, K_VPE " " K_FAST_2716,
     R_VPE "CE-low pulses of 500 us and no pulse limit, the AM2716B needs 1 ms high pulses, at most 15, an "
           "overprogram pulse and a final check",
     DS_REV2, GUARD_FAILS},
    {"2732", OP_WRITE, I_VPE, K_VPE, "program pulses with VPP at VPE", 0, GUARD_FAILS},
    {"etc2732", OP_WRITE, I_VPE " " I_DB24, K_VPE " tPW", R_VPE "1 ms pulses, the ETC2732 needs a 50 ms pulse", 0,
     GUARD_FAILS},
    {"m2732a", OP_WRITE, I_VPE " " I_2732A " " I_TDH, K_VPE " tPW tDH",
     R_VPE "500 us pulses, the M2732A needs 45-55 ms; tDH 2 us", 0, GUARD_FAILS},
    {"mbm2732", OP_WRITE, I_VPE " " I_DB24, K_VPE " tPW", R_VPE "200 us pulses, the MBM2732 needs a 50 ms pulse", 0,
     GUARD_FAILS},
    {"tms2732a", OP_WRITE, I_VPE " " I_DB24, K_VPE " tPW", R_VPE "1 ms pulses, the TMS2732A needs a 10 ms pulse", 0,
     GUARD_FAILS},
    {"nmc27c32b_nsc", OP_WRITE, I_VPE " " I_DB24 " " I_FAST24 " " I_TDH, K_VPE " " K_FAST_2732, R_VPE R_FAST_32, 0,
     GUARD_FAILS},
    {"nmc27c32b", OP_WRITE, I_VPE " " I_DB24 " " I_FAST24 " " I_TDH, K_VPE " " K_FAST_2732, R_VPE R_FAST_32, 0,
     GUARD_FAILS},
    {"am2732b", OP_WRITE, I_VPE " " I_DB24 " " I_FAST24 " " I_TDH, K_VPE " " K_FAST_2732,
     R_VPE "500 us pulses and no pulse limit, the AM2732B needs 1 ms pulses, at most 15, an overprogram pulse "
           "and a final check",
     0, GUARD_FAILS},
};

/* The shared operation tests (_shared/ds_shared.h): the groups that
 * scripts/ds_shared_groups.py found in the trace run. */
static const std::vector<ds::SharedGroup> kShared = {
    {"write", "2716", {"tms2516"}},
    {"write", "am2716", {"nmc27c16"}},
    {"write", "nmc27c16b", {"am2716b"}},
    {"write", "etc2732", {"tms2732a"}},
    {"read", "2716", {"tms2516", "am2716", "mbm2716", "nmc27c16", "nmc27c16b", "am2716b"}},
    {"read", "2732a", {"2732", "etc2732", "m2732a", "mbm2732", "tms2732a", "nmc27c32b_nsc", "nmc27c32b", "am2732b"}},
};

static const Eprom24Part* find_part(const char* name) {
    for (const Eprom24Part& p : kEprom24Parts) {
        if (strcmp(p.name, name) == 0) return &p;
    }
    return nullptr;
}

/* The part table gives the part the operation. */
static bool has_op(const Eprom24Part& p, int op) {
    if (op == OP_WRITE) return p.pulse_us != 0;
    if (op == OP_READ) return p.spec != nullptr; /* the shield cannot supply the TMS2716 */
    return true;
}

static int op_of(const char* name) {
    for (int op = 0; op < OP_COUNT; op++) {
        if (strcmp(kEprom24OpName[op], name) == 0) return op;
    }
    return -1;
}

/* The bus that the model of the part is wired with (ds::wiring). */
static bus_config_t part_wiring(const Eprom24Part& p) {
    return p.spec ? wiring(p.spec(), *p.row) : wiring(tms2716_spec(), *p.row);
}

/* The command of the row: the pin map, the database VPP and pulse, and the
 * model wired as the datasheet pinout shows. */
static Target row_of(const Eprom24Part& p) {
    return row_target(PROTO_EPROM_24PIN, *p.row, DB_FLAGS_NONE).vpp(p.vpp_mv).pulse(p.pulse_us).wired(part_wiring(p));
}

/* All that the operation test sends to the firmware or attaches, and the
 * known failure entry on the shield of the test. */
static std::string share_key(const char* name, int op) {
    const Eprom24Part& p = *find_part(name);
    const Known* k = find_known(DS_KNOWN_LIST(kKnown), p.name, op);
    ds::ShareKey key;
    key.row(*p.row).add(part_wiring(p)).add((uint64_t)op).add((uint64_t)(p.spec == nullptr)).add(p.hw);
    if (op == OP_WRITE) key.add((uint64_t)p.start).add((uint64_t)p.vpp_mv).add((uint64_t)p.pulse_us);
    key.add(k ? k->issues : "").add(k ? k->keys : "").add((uint64_t)(k ? k->guard : 0));
    return key.bytes();
}

/* Each part of the groups has the operation in the part table. */
static void test_shared_groups_name_part_operations(void) {
    ds::assert_groups_name_parts(kShared, [](const char* name, const char* op) {
        const Eprom24Part* p = find_part(name);
        return p && op_of(op) >= 0 && has_op(*p, op_of(op));
    });
}

/* The write of the TMS2716: the shield cannot supply the part, so every
 * rule of the model is HARDWARE and the test prints them as a warning. The
 * write must fail. No FIRMWARE rule breaks, and data reached the part. */
static void tms2716_write(const Eprom24Part& p) {
    Tms2716 chip;
    base_write(chip, row_of(p), p.start, 4,
               Expect().warn(p.hw).fails().source("the part is not programmed, so the write must fail"));
    TEST_ASSERT_TRUE_MESSAGE(chip.driven.test(p.start), "non-vacuity: the firmware drove the first byte into the part");
}

/* The test of one part operation. The guard of a write also needs a program
 * pulse with VPP on (non-vacuity). With VPP at VPE (I_VPE) the pins select no
 * mode: the model records "mode" for the pulse and counts no program pulse. */
static void part_test(const Eprom24Part& p, int op, const Known* k, bool guard) {
    const Expect e = expect_for(k, guard);
    switch (op) {
        case OP_WRITE: {
            if (!p.spec) {
                tms2716_write(p);
                return;
            }
            Eprom27 chip(p.spec());
            base_write(chip, row_of(p), p.start, 4, e);
            if (e.tracked) {
                TEST_ASSERT_TRUE_MESSAGE(chip.pulses[p.start] >= 1 || chip.has("mode"),
                                         "non-vacuity: the firmware gave a program pulse with VPP on");
            }
            break;
        }
        case OP_READ: {
            Eprom27 chip(p.spec());
            base_read(chip, row_of(p), read_cite(p.spec()), e);
            break;
        }
        case OP_PIN_MAP:
            if (p.spec) {
                assert_pin_map(p.spec(), *p.row, p.hw);
            } else {
                assert_pin_map(tms2716_spec(), *p.row, p.hw);
            }
            break;
        default: break;
    }
}

static void run_part_tests(void) {
    static const Sharing sharing{&kShared, share_key};
    RUN_TEST(test_shared_groups_name_part_operations);
    run_part_table(kEprom24Parts, kEprom24OpName, OP_COUNT, DS_KNOWN_LIST(kKnown), has_op, part_test, __LINE__,
                   &sharing);
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv)) return r;
    UNITY_BEGIN();
    run_part_tests();
    return UNITY_END();
}
