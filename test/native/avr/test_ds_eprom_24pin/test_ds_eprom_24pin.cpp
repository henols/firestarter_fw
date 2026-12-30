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
 * The TI 2532 row is not in the part table: its pin 18 is A11 and pin 20 is
 * PD/PGM, the shield drives them as /CE and /OE, and the host refuses the
 * row. test_tms2532_read reads the part through the shield with a HARDWARE
 * warning (I_TMS2532).
 *
 * A datasheet rule is a hard rule: a test that the firmware fails fails (a
 * warning with -W). A HARDWARE rule is a warning: the test prints it and
 * passes.
 */

#include <cstring>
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

/* The shield issue of the TMS2716: the shield has no -5 V (VBB) and no
 * +12 V (VDD). */
#define I_TMS2716 "#272"

/* The shield issue of the TI 2532: pin 18 is A11 and pin 20 is PD/PGM, and
 * the shield drives them as /CE and /OE. */
#define I_TMS2532 "#415"

/* ----------------------------------------------------------------------
 * The part table. Each part gets one test for each operation that the
 * table gives it, test_<part>_<operation>:
 *   write    a write of 4 bytes of pattern() at `start` with the pin map
 *            and the database pulse of the row, and the VPP of the table
 *            (base_write). The VPP of the table is the datasheet VPP: where
 *            the database VPP is different, the host sends the database
 *            VPP, and the test does not. The model sees no break of a rule,
 *            the firmware reports no error, and the part holds the bytes.
 *   read     the read row of the mode table (spec.cite_modes): the part holds
 *            address_pattern(), the host reads the whole row, and each byte
 *            must be the byte at its address (base_read). The TMS2716 has no
 *            read test: the shield cannot supply the part (I_TMS2716).
 *
 * Each operation runs once for each chip group (_shared/ds_groups.json).
 * ---------------------------------------------------------------------- */

enum Eprom24Op { OP_WRITE, OP_READ, OP_COUNT };
static const char* const kEprom24OpName[OP_COUNT] = {"write", "read"};

struct Eprom24Part {
    const char* name;
    const EpromSpec& (*spec)(); /* nullptr: the TMS2716 (tms2716.h), which has no EpromSpec */
    const HostRow* row;         /* the part's database row */
    uint32_t start;             /* the first address of the write */
    uint16_t vpp_mv;            /* the VPP of the command */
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
    {"2732a", i2732a, &HOST_2732A, WRITE(0x200, DB_VPP, 500), nullptr},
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
    /* ST M2716 row (25 V, 1000 us). Memory_Datasheets/47/M2716.pdf p.3, p.6: one
     * 45-55 ms high pulse on EP with G high and VPP at 25 V.
     * Memory_Datasheets/47/M2716.pdf p.2 Figure 2 DIP Pin Connections. */
    {"m2716", m2716, &HOST_M2716_ST, WRITE(0x100, 25000, 1000), nullptr},
    /* TI TMS2716 row (18 V, 1000 us). Memory_Datasheets/28/TMS2716.pdf p.1-3: a
     * three-supply part (VBB -5 V on pin 21, VDD +12 V on pin 19). The shield
     * cannot supply the part, so every rule of the model is HARDWARE and the test
     * prints them as a warning (I_TMS2716). The shield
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
    /* SGS-THOMSON and ST ETC2732 rows (18 V, 50000 us).
     * Memory_Datasheets/30/ETC2732.pdf p.2, p.8: tPW 45-55 ms, 50 ms typical.
     * p.5: one 50 ms /CE low pulse per address.
     * Memory_Datasheets/30/ETC2732.pdf p.1 PIN CONNECTIONS. */
    {"etc2732", etc2732, &HOST_ETC2732, WRITE(0x200, 18000, 50000), nullptr},
    /* SGS-THOMSON and ST M2732A rows (21 V, 500 us).
     * Memory_Datasheets/30/M2732A.pdf p.6: tPW 45-55 ms, tDH 2 us.
     * Memory_Datasheets/30/M2732A.pdf p.2 Figure 2 DIP Pin Connections. */
    {"m2732a", m2732a, &HOST_M2732A, WRITE(0x200, 21000, 500), nullptr},
    /* FUJITSU MBM2732 row (18 V, 200 us). Memory_Datasheets/30/MBM2732.pdf p.3,
     * p.6: tPW 45-55 ms.
     * Memory_Datasheets/30/MBM2732.pdf p.1 PIN ASSIGNMENT. */
    {"mbm2732", mbm2732, &HOST_MBM2732, WRITE(0x200, 18000, 200), nullptr},
    /* INTEL M2732A row (500 us). Memory_Datasheets/47/M2732A_INTEL.pdf p.4,
     * p.6: one 45-55 ms /CE low pulse with OE/VPP at 21 V. The command sends
     * the datasheet VPP, 21 V (p.4).
     * Memory_Datasheets/47/M2732A_INTEL.pdf p.1 Figure 2 Configuration. */
    {"m2732a_intel", m2732a_intel, &HOST_M2732A_INTEL, WRITE(0x200, 21000, 500), nullptr},
    /* FUJITSU MBM2732A row (200 us). Memory_Datasheets/47/MBM2732A.pdf p.4,
     * p.5: one 45-55 ms /CE low pulse with OE/VPP at 21 V. The command sends
     * the datasheet VPP, 21 V (p.4-5; 25 V is for the -35 and -35X only).
     * Memory_Datasheets/47/MBM2732A.pdf p.1 PIN ASSIGNMENT. */
    {"mbm2732a", mbm2732a, &HOST_MBM2732A, WRITE(0x200, 21000, 200), nullptr},
    /* FAIRCHILD NMC2732 row (500 us). Memory_Datasheets/ has no Fairchild
     * NMC2732 sheet: the values are from the National sheet of the same part.
     * Memory_Datasheets/47/NMC2732.pdf (National) p.4, p.5: one 45-55 ms /CE
     * low pulse with OE/VPP at 25 V. The command sends that VPP, 25 V (p.4-5).
     * Memory_Datasheets/47/NMC2732.pdf p.1 Dual-In-Line Package. */
    {"nmc2732", nmc2732, &HOST_NMC2732_FAIRCHILD, WRITE(0x200, 25000, 500), nullptr},
    /* NSC NMC2732 row (500 us). Memory_Datasheets/47/NMC2732.pdf p.4, p.5:
     * one 45-55 ms /CE low pulse with OE/VPP at 25 V. The command sends the
     * datasheet VPP, 25 V (p.4-5).
     * Memory_Datasheets/47/NMC2732.pdf p.1 Dual-In-Line Package. */
    {"nmc2732_nsc", nmc2732, &HOST_NMC2732_NSC, WRITE(0x200, 25000, 500), nullptr},
    /* TI TMS2732A row (21 V, 10000 us). Memory_Datasheets/30/TMS2732A.pdf p.2,
     * p.5: tw(E) 9-11 ms, 10 ms nominal. p.4 note 2: Vpp 21 V +-0.5 V during
     * programming. The command sends the datasheet VPP, 21 V.
     * Memory_Datasheets/30/TMS2732A.pdf p.1 J package (top view). */
    {"tms2732a", tms2732a, &HOST_TMS2732A, WRITE(0x200, 21000, 10000), nullptr},
    /* NSC NMC27C32B row (12 V, 200 us). Memory_Datasheets/30/NMC27C32B.pdf
     * p.5-7: 100 us pulses, up to 25, then a verify of all bytes at VCC 5 V.
     * Memory_Datasheets/30/NMC27C32B.pdf p.2 Connection Diagram. */
    {"nmc27c32b_nsc", nmc27c32b, &HOST_NMC27C32B_NSC, WRITE(0x200, 12000, 200), nullptr},
    /* FAIRCHILD NMC27C32B row (13 V, 200 us). Memory_Datasheets/30/NMC27C32B.pdf
     * p.5-7: 100 us pulses, up to 25, then a verify of all bytes at VCC 5 V.
     * Memory_Datasheets/30/NMC27C32B.pdf p.2 Connection Diagram. */
    {"nmc27c32b", nmc27c32b, &HOST_NMC27C32B, WRITE(0x200, 13000, 200), nullptr},
    /* NMC27C32 row (200 us). Memory_Datasheets/47/NMC27C32.pdf p.5, p.7: one
     * 45-55 ms /CE low pulse with OE/VPP at 25 V. The command sends the
     * datasheet VPP, 25 V (p.5).
     * Memory_Datasheets/47/NMC27C32.pdf p.2 Connection Diagram. */
    {"nmc27c32", nmc27c32, &HOST_NMC27C32, WRITE(0x200, 25000, 200), nullptr},
    /* NMC27C32H row (200 us). Memory_Datasheets/47/NMC27C32.pdf p.5, p.7: one
     * 9-11 ms /CE low pulse with OE/VPP at 25 V. The command sends the
     * datasheet VPP, 25 V (p.5).
     * Memory_Datasheets/47/NMC27C32.pdf p.2 Connection Diagram. */
    {"nmc27c32h", nmc27c32h, &HOST_NMC27C32H, WRITE(0x200, 25000, 200), nullptr},
    /* AMD AM2732B row (13 V, 500 us). Memory_Datasheets/29/AM2716B-AM2732B.pdf
     * p.5, p.11-12: 1 ms /CE low pulses with OE/VPP at VPP, up to 15, one
     * overprogram pulse per byte (tOPW 1.9-55 ms), a verify of all bytes at 5 V.
     * Memory_Datasheets/29/AM2716B-AM2732B.pdf p.2 CONNECTION DIAGRAMS (DIP, notes 1 and 2). */
    {"am2732b", am2732b, &HOST_AM2732B, WRITE(0x200, 13000, 500), nullptr},
};

#undef WRITE

/* The part table gives the part the operation. */
static bool has_op(const Eprom24Part& p, int op) {
    if (op == OP_WRITE) return p.pulse_us != 0;
    return p.spec != nullptr; /* the shield cannot supply the TMS2716 */
}

/* The bus that the model of the part is wired with (ds::wiring). */
static bus_config_t part_wiring(const Eprom24Part& p) {
    return p.spec ? wiring(p.spec(), *p.row) : wiring(tms2716_spec(), *p.row);
}

/* The command of the row: the pin map, the VPP, the database pulse, and the
 * model wired as the datasheet pinout shows. */
static Target row_of(const Eprom24Part& p) {
    return row_target(PROTO_EPROM_24PIN, *p.row, DB_FLAGS_NONE).vpp(p.vpp_mv).pulse(p.pulse_us).wired(part_wiring(p));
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

/* The test of one part operation. */
static void part_test(const Eprom24Part& p, int op) {
    const Expect e;
    switch (op) {
        case OP_WRITE: {
            if (!p.spec) {
                tms2716_write(p);
                return;
            }
            Eprom27 chip(p.spec());
            base_write(chip, row_of(p), p.start, 4, e);
            break;
        }
        case OP_READ: {
            Eprom27 chip(p.spec());
            base_read(chip, row_of(p), read_cite(p.spec()), e);
            break;
        }
        default: break;
    }
}

/* The TI 2532 in the socket. Memory_Datasheets/27/TMS2532.pdf p.1: pin 18 is
 * A11 and pin 20 is PD/PGM. The shield drives socket pin 18 as /CE and socket
 * pin 20 as /OE, not as bus lines. p.6 (read cycle note): the part has no
 * chip select. p.2: PD/PGM low is the read mode. The shield loads its address
 * latches on D0-D7 with /CE high, which deselects a part with a chip select on
 * pin 18. This part drives D0-D7 then. Both are HARDWARE rules. */
class Tms2532OnShield : public Eprom27 {
public:
    Tms2532OnShield() : Eprom27(tms2532()) {}

    /* The socket records no FIRMWARE "bus_contention" for D0-D7 driven with
     * /CE high: pins() records it as the HARDWARE rule "no_chip_select". */
    bool outputs_enabled(const Pins& p) const override {
        return Eprom27::outputs_enabled(p) && !(p.data_driven && !p.ce_low);
    }

    void pins(const Pins& p, uint64_t t) override {
        rule(t, HARDWARE, "control_pins",
             "pin 18 is A11 and pin 20 is PD/PGM; the shield drives socket pin 18 as /CE and socket pin 20 as "
             "/OE, so A11 is not on the address bus and PD/PGM is not a bus line "
             "[Memory_Datasheets/27/TMS2532.pdf p.1]");
        if (p.data_driven && !p.ce_low && Eprom27::outputs_enabled(p)) {
            rule(t, HARDWARE, "no_chip_select",
                 "the shield drives D0-D7 (%02Xh) with /CE high and PD/PGM low; the part has no chip select, so "
                 "it drives D0-D7 too [Memory_Datasheets/27/TMS2532.pdf p.6]",
                 (unsigned)p.data);
        }
        Eprom27::pins(p, t);
    }
};

/* The 2532 row of the database without A11 (pin 18): the lines of the row
 * that the shield can drive. The host refuses the row, so it sends no map. */
static const HostRow kTms2532Row = {"2532", "DIP24_2532", 24, 0x1000,
    pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10}, 0xFF, 0x0B, 0x2000u)}; /* not a host map: the host refuses the row */

/* A read of the TI 2532 through the shield. The /CE line holds pin 18 (A11)
 * low during the read, so the host gets the half at A11 = 0 two times. The
 * test prints the HARDWARE rule as a warning (I_TMS2532). */
static void test_tms2532_read(void) {
    Tms2532OnShield chip;
    const Target t =
        row_target(PROTO_EPROM_24PIN, kTms2532Row, DB_FLAGS_NONE).wired(wiring(tms2532(), kTms2532Row));
    const ReadResult r = base_read(chip, t, read_cite(tms2532()), Expect().warn(I_TMS2532).no_data());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0x1000, (uint32_t)r.got.size(), "the host reads the whole row");
    for (uint32_t a = 0; a < 0x1000; a++) {
        char msg[120];
        snprintf(msg, sizeof(msg), "the byte at %03lXh is the byte of the part at %03lXh (A11 = 0)", (unsigned long)a,
                 (unsigned long)(a & 0x7FFu));
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(r.held[a & 0x7FFu], r.got[a], msg);
    }
}

static const Eprom24Part* find_part(const char* name) {
    for (const Eprom24Part& p : kEprom24Parts) {
        if (strcmp(p.name, name) == 0) return &p;
    }
    return nullptr;
}

/* The write command of a row sends the program pulse and the VPP that the
 * datasheet names. A row check (RUN_ROW_CHECK) holds these values; the write
 * tests check the rules. The pulse must also be in the tPW window of the
 * model. vpp_mv 0: the check does not look at the VPP. */
static void assert_row_program_values(const char* name, uint16_t vpp_mv, uint32_t pulse_us, const char* cite) {
    const Eprom24Part* p = find_part(name);
    TEST_ASSERT_NOT_NULL_MESSAGE(p, "the part table has the row");
    Eprom27 chip(p->spec());
    const firestarter_handle_t h = next_command(chip, row_of(*p), CMD_WRITE);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(pulse_us, (uint32_t)h.pulse_delay, cite);
    TEST_ASSERT_TRUE_MESSAGE(h.pulse_delay >= p->spec().tpw_min_us && h.pulse_delay <= p->spec().tpw_max_us,
                             "the pulse of the command is in the tPW window of the model");
    if (vpp_mv != 0) TEST_ASSERT_EQUAL_UINT16_MESSAGE(vpp_mv, h.vpp_mv, cite);
}

static void test_tms2732a_row_programs_at_21v_with_10ms_pulses(void) {
    assert_row_program_values("tms2732a", 21000, 10000,
                              "TMS2732A.pdf p.5: tw(E) 9-11 ms, 10 ms nominal; p.4 note 2: Vpp 21 V +-0.5 V");
}

static void test_etc2732_row_programs_with_50ms_pulses(void) {
    assert_row_program_values("etc2732", 0, 50000, "ETC2732.pdf p.8: tPW 45-55 ms, 50 ms typical; p.5: a 50 ms CE pulse");
}

static void run_part_tests(void) {
    run_part_table(kEprom24Parts, kEprom24OpName, OP_COUNT, has_op, part_test, __LINE__);
    report_untested_groups();
}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv, ds::FIRMWARE_SUITE)) return r;
    UNITY_BEGIN();
    RUN_ROW_CHECK(test_tms2732a_row_programs_at_21v_with_10ms_pulses);
    RUN_ROW_CHECK(test_etc2732_row_programs_with_50ms_pulses);
    run_part_tests();
    RUN_TEST(test_tms2532_read);
    return ds::end_tests();
}
