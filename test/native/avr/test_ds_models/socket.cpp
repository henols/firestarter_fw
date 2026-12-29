/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Self-tests of the virtual socket (_shared/ds_socket.inc). The tests drive
 * the three latches with physical bytes (latch() below), not through the
 * firmware. The expected values come from the shield schematics
 * (document/rurp_ctrl_reg_rev2.png, document/rurp_schematics_rev1.pdf, the
 * KiCad files of each revision) and the host pin-map contract
 * (pin_conversions in firestarter_app firestarter/database.py), as
 * ds_socket.h lists them. The jumpers are taken as set for the part: a
 * jumper route connects only to the VPP pin of the part.
 */

#include <unity.h>

#include <vector>

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/eprom27_parts.h"

using namespace ds;

namespace {

/* Records every pin set and counts the hook calls. */
struct Spy : public Chip {
    std::vector<Pins> seen;
    int reads = 0;
    int strobes = 0;
    int finishes = 0;
    /* The arguments of the last strobe(). */
    uint32_t s_address = 0;
    uint8_t s_data = 0;
    bool s_we_low = false;
    uint64_t s_start = 0, s_end = 0;
    uint8_t hv_pins = 0;
    uint8_t vpp_at = 0; /* the chip pin of the VPP pin; 0: none */
    uint16_t vpp_min = 0; /* the datasheet VPP in mV; 0: not given */
    explicit Spy(uint8_t vpp_chip_pin = 0) : vpp_at(vpp_chip_pin) {}
    uint8_t read(uint32_t address, uint64_t t_us) override {
        (void)address;
        (void)t_us;
        reads++;
        return 0x5A;
    }
    void pins(const Pins& p, uint64_t t_us) override {
        (void)t_us;
        seen.push_back(p);
    }
    void strobe(uint32_t address, uint8_t data, bool we_low, uint64_t start_us, uint64_t end_us) override {
        strobes++;
        s_address = address;
        s_data = data;
        s_we_low = we_low;
        s_start = start_us;
        s_end = end_us;
    }
    void finish(uint64_t) override { finishes++; }
    uint8_t high_voltage_pins() const override { return hv_pins; }
    uint8_t vpp_pin(uint8_t pins) const override {
        (void)pins;
        return vpp_at;
    }
    uint16_t vpp_min_mv() const override { return vpp_min; }
};

/* VPP on chip pin 1 of a 28-pin or 32-pin part. */
const uint8_t kVppPin1 = 1;

/* The chip pin of /OE (socket pin 24): a part with VPP on /OE (G/VPP). */
uint8_t oe_pin(uint8_t pins) {
    return (uint8_t)(24 - (32 - pins) / 2);
}

/* A0..A18 on the bus lines that DIP32 uses: 0..15, 16, 20, 21. /WE on line
 * 22 (the read/write bit). Line 21 is also the logic level of pin 1.
 * not a host map: a socket self-test map. */
const bus_config_t BUS32 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 21}, 22, 21);
/* A0..A15, VPP on /OE. not a host map: a socket self-test map. */
const bus_config_t BUS28 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15});
/* A0..A12, /PGM on line 14. Chip pin 1 (socket pin 3) has line 15.
 * not a host map: a socket self-test map. */
const bus_config_t BUS2764 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, 14, 15);

/* A0..A18 of a 32-pin part with no VPP pin: A18 on socket pin 1 (line 21).
 * not a host map: a socket self-test map. */
const bus_config_t BUS32_A18 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 21}, 22);
/* A0..A10 of a 24-pin part (DIP24_2716 lines). not a host map: a socket self-test map. */
const bus_config_t BUS_24PIN = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10});
/* A0..A19 with A19 on socket pin 1 (line 21) and VPP on /OE.
 * not a host map: a socket self-test map. */
const bus_config_t BUS32_A19 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 22, 21});

/* A latch copies D0..D7 while its latch-enable pin is high (74HC573). */
void latch(uint8_t latch_enable, unsigned byte) {
    rurp_write_data_buffer((uint8_t)byte);
    rurp_set_control_pin(latch_enable, 1);
    rurp_set_control_pin(latch_enable, 0);
}

/* Rev 2.x: A17 high switches P30 (socket pin 30) to +5 V, the VCC pin of a
 * 28-pin part. */
void power_28_pin_part() {
    latch(CONTROL_REGISTER, kQ4A17);
    rurp_set_data_input();
}

}  // namespace

/* document/rurp_ctrl_reg_rev2.png: Q5 is A16 (socket pin 2, line 16), Q4 A17
 * (socket pin 30, line 20), Q3 the A18 net (socket pin 1, line 21). */
void test_socket_address_lines_from_the_control_latch(void) {
    Spy chip(kVppPin1);
    attach(&chip, BUS32, 32, SHIELD_REV_2_2);
    latch(LEAST_SIGNIFICANT_BYTE, 0x34);
    latch(MOST_SIGNIFICANT_BYTE, 0x12);
    latch(CONTROL_REGISTER, kQ5A16 | kQ4A17);
    TEST_ASSERT_EQUAL_HEX8(0x30, physical_control());
    TEST_ASSERT_EQUAL_HEX32(0x31234, pins_now().address);
    latch(CONTROL_REGISTER, kQ3P1Vpp);
    TEST_ASSERT_EQUAL_HEX32(0x41234, pins_now().address);
}

/* The rail (KiCad rev0 to rev23): with Q7 low the regulator is off, and +5 V
 * feeds the rail through L1 and D1 (LOGIC_HIGH). With Q7 high the rail is
 * VPP while Q0 (VPE_TO_VPP, the drop divider) is high, else VPE. */
void test_socket_rail_levels(void) {
    Spy chip;
    attach(&chip, BUS28, 28, SHIELD_REV_2_2);
    TEST_ASSERT_EQUAL(LOGIC_HIGH, rail());
    latch(CONTROL_REGISTER, kQ7RegOn);
    TEST_ASSERT_EQUAL(VPE, rail());
    latch(CONTROL_REGISTER, kQ7RegOn | kQ0VpeToVpp);
    TEST_ASSERT_EQUAL(VPP, rail());
    latch(CONTROL_REGISTER, kQ0VpeToVpp);
    TEST_ASSERT_EQUAL(LOGIC_HIGH, rail());
}

/* Rev 0/1: Q0 is A16 (socket pin 2, line 16) and VPE_TO_VPP. The rail is VPP
 * only while A16 is high. On Rev 2.x Q0 drives no bus line. */
void test_socket_q0_is_a16_and_the_rail_level_on_rev1(void) {
    Spy chip(kVppPin1);
    attach(&chip, BUS32, 32, SHIELD_REV_1);
    latch(CONTROL_REGISTER, kQ3P1Vpp | kQ7RegOn);
    TEST_ASSERT_EQUAL(VPE, pins_now().vpp);
    TEST_ASSERT_EQUAL_HEX32(0, pins_now().address & ((uint32_t)1 << 16));
    latch(CONTROL_REGISTER, kQ3P1Vpp | kQ7RegOn | kQ0VpeToVpp);
    TEST_ASSERT_EQUAL(VPP, pins_now().vpp);
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << 16, pins_now().address & ((uint32_t)1 << 16));

    attach(&chip, BUS32, 32, SHIELD_REV_2_2);
    latch(CONTROL_REGISTER, kQ0VpeToVpp);
    TEST_ASSERT_EQUAL_HEX32(0, bus_lines_now());
}

/* Rev 2.x, the P1 route to socket pin 1 (JP5): Q3 puts the rail on the pin
 * through Q5 and Q8, and pulls the pin high through D33. With Q3 off the
 * pull-down (R12, R33) holds the pin low. */
void test_socket_p1_route_to_socket_pin_1(void) {
    Spy chip(kVppPin1);
    attach(&chip, BUS32, 32, SHIELD_REV_2_2);
    TEST_ASSERT_EQUAL(LOGIC_LOW, pins_now().vpp);
    latch(CONTROL_REGISTER, kQ3P1Vpp);
    TEST_ASSERT_EQUAL(LOGIC_HIGH, pins_now().vpp);
    TEST_ASSERT_FALSE(vpp_on());
    latch(CONTROL_REGISTER, kQ3P1Vpp | kQ7RegOn);
    TEST_ASSERT_EQUAL(VPE, pins_now().vpp);
    TEST_ASSERT_TRUE(vpp_on());
    latch(CONTROL_REGISTER, kQ3P1Vpp | kQ7RegOn | kQ0VpeToVpp);
    TEST_ASSERT_EQUAL(VPP, pins_now().vpp);
    TEST_ASSERT_FALSE(chip.has("stray_hv"));
}

/* Rev 0/1, the P1 route to socket pin 1 (JP3): Q3 puts the rail on the pin
 * through Q8. With Q3 off the pin follows A18 (Q5, line 21) through D33. */
void test_socket_rev1_p1_route_to_socket_pin_1(void) {
    Spy chip(kVppPin1);
    attach(&chip, BUS32, 32, SHIELD_REV_1);
    latch(CONTROL_REGISTER, 0x20); /* Q5: A18 high */
    TEST_ASSERT_EQUAL(LOGIC_HIGH, pins_now().vpp);
    latch(CONTROL_REGISTER, 0);
    TEST_ASSERT_EQUAL(LOGIC_LOW, pins_now().vpp);
    latch(CONTROL_REGISTER, kQ3P1Vpp | kQ7RegOn | kQ0VpeToVpp);
    TEST_ASSERT_EQUAL(VPP, pins_now().vpp);
    TEST_ASSERT_TRUE(vpp_on());
    TEST_ASSERT_FALSE(chip.has("stray_hv"));
}

/* The P1 route to socket pin 3, chip pin 1 of a 28-pin part (Rev 2.x JP4,
 * Rev 0/1 JP3). With Q3 off the pin follows line 15 through D11. */
void test_socket_p1_route_to_socket_pin_3(void) {
    const Shield boards[2] = {SHIELD_REV_2_2, SHIELD_REV_1};
    for (Shield board : boards) {
        Spy chip(kVppPin1);
        attach(&chip, BUS2764, 28, board);
        TEST_ASSERT_EQUAL(LOGIC_LOW, pins_now().vpp);
        latch(MOST_SIGNIFICANT_BYTE, 0x80); /* line 15 */
        TEST_ASSERT_EQUAL(LOGIC_HIGH, pins_now().vpp);
        latch(CONTROL_REGISTER, kQ4A17 | kQ3P1Vpp | kQ7RegOn | kQ0VpeToVpp);
        TEST_ASSERT_EQUAL(VPP, pins_now().vpp);
        TEST_ASSERT_TRUE(vpp_on());
        TEST_ASSERT_FALSE(chip.has("stray_hv"));
    }
}

/* Rev 2.2: the P1 route to socket pin 25 (JP4), chip pin 21 of a 24-pin
 * part. With Q3 off the pin follows line 11 through D34. */
void test_socket_p1_route_to_socket_pin_25(void) {
    Spy chip(21);
    attach(&chip, BUS_24PIN, 24, SHIELD_REV_2_2);
    latch(MOST_SIGNIFICANT_BYTE, 0x08); /* line 11 */
    TEST_ASSERT_EQUAL(LOGIC_HIGH, pins_now().vpp);
    latch(CONTROL_REGISTER, kQ3P1Vpp | kQ7RegOn | kQ0VpeToVpp);
    TEST_ASSERT_EQUAL(VPP, pins_now().vpp);
    TEST_ASSERT_TRUE(vpp_on());
    TEST_ASSERT_FALSE(chip.has("stray_hv"));
}

/* The socket pins that the P1 node (Q8) reaches, from the schematics: Rev 2.2
 * JP5 to socket pin 1 and JP4 to socket pin 3 or 25 (KiCad rev23 c2bd1116),
 * Rev 0/1 JP3 to socket pin 1 or 3 (KiCad rev0 486f3d12, rev1 b84e9e0e).
 * attach() ends a test as passed (a HARDWARE warning) when no route reaches
 * the VPP pin, so the route tests above cannot see a missing route. */
void test_socket_p1_routes_of_each_revision(void) {
    TEST_ASSERT_EQUAL_HEX32(socket_pins(1, 3, 25), kShieldRev22.p1_route);
    TEST_ASSERT_EQUAL_HEX32(socket_pins(1, 3), kShieldRev1.p1_route);
}

/* Rev 0/1: no route reaches socket pin 25 (the host jumper rules say
 * "Not supported on this revision."). attach() reports a HARDWARE warning and ends the
 * test as passed. */
void test_socket_rev1_no_route_to_socket_pin_25(void) {
    Spy chip(21);
    attach(&chip, BUS_24PIN, 24, SHIELD_REV_1);
    TEST_FAIL_MESSAGE("attach() must end the test: no route reaches socket pin 25");
}

/* The route of each socket pin on each shield (the schematic): socket pin 24
 * is /OE (Q2) on both. The P1 node (Q3) reaches socket pins 1, 3 and 25 on
 * Rev 2.2, and socket pins 1 and 3 on Rev 0/1. No other pin has a route.
 * attach() ends a test with no route as passed, so this test checks the
 * table directly. */
void test_socket_vpp_route_of_each_socket_pin(void) {
    for (uint8_t socket = 0; socket <= 32; socket++) {
        const uint8_t rev22 = socket == 24 ? kQ2VpeOe : (socket == 1 || socket == 3 || socket == 25) ? kQ3P1Vpp : 0;
        const uint8_t rev1 = socket == 24 ? kQ2VpeOe : (socket == 1 || socket == 3) ? kQ3P1Vpp : 0;
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(rev22, vpp_route(kShieldRev22, socket), "Rev 2.2");
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(rev1, vpp_route(kShieldRev1, socket), "Rev 0/1");
    }
}

/* The /OE route (socket pin 24): Q2 puts the rail on /OE through Q6. With Q2
 * off the pin has the /OE logic level. */
void test_socket_oe_route(void) {
    Spy chip(oe_pin(28));
    attach(&chip, BUS28, 28, SHIELD_REV_2_2);
    power_28_pin_part();
    TEST_ASSERT_EQUAL(LOGIC_HIGH, pins_now().vpp);
    rurp_set_control_pin(OUTPUT_ENABLE, 0);
    TEST_ASSERT_EQUAL(LOGIC_LOW, pins_now().vpp);
    latch(CONTROL_REGISTER, kQ4A17 | kQ2VpeOe);
    TEST_ASSERT_EQUAL(LOGIC_HIGH, pins_now().vpp); /* the regulator is off: +5 V */
    latch(CONTROL_REGISTER, kQ4A17 | kQ2VpeOe | kQ7RegOn);
    TEST_ASSERT_EQUAL(VPE, pins_now().vpp);
    TEST_ASSERT_EQUAL(VPE, pins_now().oe);
    TEST_ASSERT_TRUE(oe_high_voltage_on());
    TEST_ASSERT_TRUE(vpp_on());
    latch(CONTROL_REGISTER, kQ4A17 | kQ2VpeOe | kQ7RegOn | kQ0VpeToVpp);
    TEST_ASSERT_EQUAL(VPP, pins_now().vpp);
    TEST_ASSERT_FALSE(chip.has("stray_hv"));
}

/* The drop divider (Q0) gives at most kDropDividerMaxVppMv. A part whose
 * datasheet VPP is higher gets the rail at VPE on its VPP pin, and that is
 * its VPP: on the P1 route and on the /OE route, on both shields. */
void test_socket_vpe_is_vpp_above_the_drop_divider_limit(void) {
    const Shield boards[2] = {SHIELD_REV_2_2, SHIELD_REV_1};
    for (Shield board : boards) {
        Spy p1(kVppPin1);
        p1.vpp_min = 21000;
        attach(&p1, BUS2764, 28, board);
        latch(CONTROL_REGISTER, kQ4A17 | kQ3P1Vpp | kQ7RegOn);
        TEST_ASSERT_EQUAL(VPE, rail());
        TEST_ASSERT_EQUAL(VPP, pins_now().vpp);
        TEST_ASSERT_TRUE(vpp_on());
        latch(CONTROL_REGISTER, kQ4A17 | kQ3P1Vpp);
        TEST_ASSERT_EQUAL(LOGIC_HIGH, pins_now().vpp);
        TEST_ASSERT_FALSE(p1.has("stray_hv"));

        Spy oe(oe_pin(28));
        oe.vpp_min = kDropDividerMaxVppMv + 1;
        attach(&oe, BUS28, 28, board);
        power_28_pin_part();
        latch(CONTROL_REGISTER, kQ4A17 | kQ2VpeOe | kQ7RegOn);
        TEST_ASSERT_EQUAL(VPP, pins_now().vpp);
        TEST_ASSERT_EQUAL(VPP, pins_now().oe);
        TEST_ASSERT_FALSE(oe.has("stray_hv"));

        /* 17.4 V is above the 17.38 V that the drop path delivers. */
        Spy p17(kVppPin1);
        p17.vpp_min = 17400;
        attach(&p17, BUS2764, 28, board);
        latch(CONTROL_REGISTER, kQ4A17 | kQ3P1Vpp | kQ7RegOn);
        TEST_ASSERT_EQUAL(VPP, pins_now().vpp);
    }
}

/* A part whose datasheet VPP is at or below the limit, or not given, keeps
 * the rail at VPE on its VPP pin as VPE. */
void test_socket_vpe_stays_vpe_at_or_below_the_limit(void) {
    const uint16_t limits[3] = {0, 12500, kDropDividerMaxVppMv};
    for (uint16_t vpp_min : limits) {
        Spy p1(kVppPin1);
        p1.vpp_min = vpp_min;
        attach(&p1, BUS2764, 28, SHIELD_REV_2_2);
        latch(CONTROL_REGISTER, kQ4A17 | kQ3P1Vpp | kQ7RegOn);
        TEST_ASSERT_EQUAL(VPE, pins_now().vpp);

        Spy oe(oe_pin(28));
        oe.vpp_min = vpp_min;
        attach(&oe, BUS28, 28, SHIELD_REV_2_2);
        power_28_pin_part();
        latch(CONTROL_REGISTER, kQ4A17 | kQ2VpeOe | kQ7RegOn);
        TEST_ASSERT_EQUAL(VPE, pins_now().vpp);
        TEST_ASSERT_EQUAL(VPE, pins_now().oe);
    }
}

/* Above the limit, only the VPP pin changes: the rail with the drop divider
 * is VPP, and A9 at the rail stays VPE (VID). */
void test_socket_above_the_limit_only_the_vpp_pin_changes(void) {
    Spy chip(kVppPin1);
    chip.vpp_min = 25000;
    chip.hv_pins = HV_A9;
    attach(&chip, BUS2764, 28, SHIELD_REV_2_2);
    latch(CONTROL_REGISTER, kQ4A17 | kQ3P1Vpp | kQ7RegOn | kQ0VpeToVpp);
    TEST_ASSERT_EQUAL(VPP, pins_now().vpp);
    latch(CONTROL_REGISTER, kQ4A17 | kQ1A9Vpp | kQ7RegOn);
    TEST_ASSERT_EQUAL(VPE, rail());
    TEST_ASSERT_EQUAL(VPE, pins_now().a9);
    TEST_ASSERT_EQUAL(LOGIC_LOW, pins_now().vpp);
    TEST_ASSERT_FALSE(chip.has("stray_hv"));
}

/* A part that allows VID on A9 (Chip::high_voltage_pins): Q1 puts the rail
 * on A9 (socket pin 26) through Q7. */
void test_socket_a9_route(void) {
    Spy chip;
    chip.hv_pins = HV_A9;
    attach(&chip, BUS28, 28, SHIELD_REV_2_2);
    latch(MOST_SIGNIFICANT_BYTE, 0x02); /* A9 logic high */
    TEST_ASSERT_EQUAL(LOGIC_HIGH, pins_now().a9);
    latch(CONTROL_REGISTER, kQ4A17 | kQ1A9Vpp | kQ7RegOn);
    TEST_ASSERT_EQUAL(VPE, pins_now().a9);
    TEST_ASSERT_FALSE(chip.has("stray_hv"));
}

/* The jumpers are set for the part: a jumper route connects only to its VPP
 * pin. A part with A18 on socket pin 1, or with VPP on /OE, gets no rail
 * from Q3. */
void test_socket_p1_node_reaches_only_the_vpp_pin(void) {
    const Shield boards[2] = {SHIELD_REV_2_2, SHIELD_REV_1};
    for (Shield board : boards) {
        Spy a18;
        attach(&a18, BUS32_A18, 32, board);
        latch(CONTROL_REGISTER, kQ3P1Vpp | kQ7RegOn);
        TEST_ASSERT_FALSE(a18.has("stray_hv"));
        TEST_ASSERT_FALSE(vpp_on());
        Spy g_vpp(oe_pin(28));
        attach(&g_vpp, BUS28, 28, board);
        latch(CONTROL_REGISTER, kQ4A17 | kQ3P1Vpp | kQ7RegOn);
        TEST_ASSERT_FALSE(g_vpp.has("stray_hv"));
        TEST_ASSERT_FALSE(vpp_on());
    }
}

/* A19 on socket pin 1 of a part with VPP on /OE: on Rev 2.x Q3 (line 21) is
 * A19, on Rev 0/1 Q5 through D33. */
void test_socket_a19_on_pin_1(void) {
    Spy chip(oe_pin(32));
    attach(&chip, BUS32_A19, 32, SHIELD_REV_2_2);
    latch(CONTROL_REGISTER, kQ3P1Vpp);
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << 19, pins_now().address);
    attach(&chip, BUS32_A19, 32, SHIELD_REV_1);
    latch(CONTROL_REGISTER, 0x20);
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << 19, pins_now().address);
}

void test_socket_a9_not_allowed_is_stray(void) {
    Spy chip(oe_pin(28));
    attach(&chip, BUS28, 28, SHIELD_REV_2_2);
    latch(CONTROL_REGISTER, kQ4A17 | kQ1A9Vpp | kQ7RegOn);
    TEST_ASSERT_TRUE(chip.has("stray_hv"));
    TEST_ASSERT_EQUAL(1, (int)chip.count(FIRMWARE));
}

/* A route bit with the regulator off puts +5 V (LOGIC_HIGH) on the pin: no
 * high voltage. */
void test_socket_route_with_the_regulator_off_is_not_stray(void) {
    Spy chip(oe_pin(28));
    attach(&chip, BUS28, 28, SHIELD_REV_2_2);
    latch(CONTROL_REGISTER, kQ4A17 | kQ1A9Vpp);
    TEST_ASSERT_EQUAL(LOGIC_HIGH, pins_now().a9);
    TEST_ASSERT_FALSE(chip.has("stray_hv"));
}

/* /OE at VHH for a part with VPP on pin 1 (28F001BX.pdf p.12 note 8). */
void test_socket_oe_route_allowed_by_the_part(void) {
    Spy chip(kVppPin1);
    chip.hv_pins = HV_OE;
    attach(&chip, BUS32, 32, SHIELD_REV_2_2);
    latch(CONTROL_REGISTER, kQ2VpeOe | kQ7RegOn);
    TEST_ASSERT_FALSE(chip.has("stray_hv"));
    latch(CONTROL_REGISTER, kQ1A9Vpp | kQ7RegOn);
    TEST_ASSERT_TRUE(chip.has("stray_hv"));
}

/* The M27C512 model allows VID on A9: its MARGIN MODE needs it (M27C512.pdf
 * p.15 Figure 8). The 2716 has no identifier, so it does not. */
void test_socket_eprom_parts_allow_a9_from_the_datasheet(void) {
    Eprom27 m512(m27c512());
    TEST_ASSERT_EQUAL_HEX8(HV_A9, m512.high_voltage_pins());
    Eprom27 w512(w27c512());
    TEST_ASSERT_EQUAL_HEX8(HV_A9, w512.high_voltage_pins());
    Eprom27 p2716(i2716());
    TEST_ASSERT_EQUAL_HEX8(0, p2716.high_voltage_pins());
}

/* The VPP pin of an EPROM model from its datasheet: pin 1 of a 28-pin or
 * 32-pin part, pin 21 of a 24-pin part, or /OE (G/VPP). */
void test_socket_eprom_vpp_pin_from_the_datasheet(void) {
    Eprom27 m1001(m27c1001());
    TEST_ASSERT_EQUAL_UINT8(1, m1001.vpp_pin(32));
    TEST_ASSERT_EQUAL_UINT8(1, socket_pin(m1001.vpp_pin(32), 32));
    Eprom27 m512(m27c512());
    TEST_ASSERT_EQUAL_UINT8(22, m512.vpp_pin(28));
    TEST_ASSERT_EQUAL_UINT8(24, socket_pin(m512.vpp_pin(28), 28));
    Eprom27 p2716(i2716());
    TEST_ASSERT_EQUAL_UINT8(21, p2716.vpp_pin(24));
    TEST_ASSERT_EQUAL_UINT8(25, socket_pin(p2716.vpp_pin(24), 24));
}

/* attach() sets the rail reading back to +5 V: the reading of an earlier
 * test does not leak. attach() also marks the one rail of the shield. */
void test_socket_attach_resets_the_rail_reading(void) {
    Spy chip;
    attach(&chip, BUS28, 28);
    set_rail_reading_mv(14000);
    attach(&chip, BUS28, 28);
    latch(CONTROL_REGISTER, kQ7RegOn);
    TEST_ASSERT_EQUAL_UINT16(5000, rurp_read_voltage_mv());
    TEST_ASSERT_TRUE(chip.one_rail);
}

/* Output disable and standby: no read reaches the part unless /CE and /OE
 * are both low. */
void test_socket_read_gating(void) {
    Spy chip;
    attach(&chip, BUS28, 28);
    power_28_pin_part();
    TEST_ASSERT_EQUAL_HEX8(0xFF, rurp_read_data_buffer());
    rurp_set_control_pin(CHIP_ENABLE, 0);
    TEST_ASSERT_EQUAL_HEX8(0xFF, rurp_read_data_buffer());
    rurp_set_control_pin(CHIP_ENABLE, 1);
    rurp_set_control_pin(OUTPUT_ENABLE, 0);
    TEST_ASSERT_EQUAL_HEX8(0xFF, rurp_read_data_buffer());
    rurp_set_control_pin(CHIP_ENABLE, 0);
    TEST_ASSERT_EQUAL_HEX8(0x5A, rurp_read_data_buffer());
    TEST_ASSERT_EQUAL(1, chip.reads);
}

/* The data bus holds the last byte the shield drove: a latch byte too. */
void test_socket_data_bus_holds_the_latch_byte(void) {
    Spy chip;
    attach(&chip, BUS28, 28);
    latch(CONTROL_REGISTER, kQ1A9Vpp | kQ2VpeOe | kQ7RegOn);
    TEST_ASSERT_EQUAL_HEX8(0x86, pins_now().data);
    TEST_ASSERT_TRUE(pins_now().data_driven);
    rurp_write_data_buffer(0xFF);
    TEST_ASSERT_EQUAL_HEX8(0xFF, pins_now().data);
    rurp_set_data_input();
    TEST_ASSERT_FALSE(pins_now().data_driven);
}

void test_socket_we_low_from_the_rw_line(void) {
    Spy chip;
    attach(&chip, BUS2764, 28);
    TEST_ASSERT_TRUE(pins_now().we_low);
    latch(MOST_SIGNIFICANT_BYTE, 0x40); /* line 14 */
    TEST_ASSERT_FALSE(pins_now().we_low);
}

/* A /CE pulse with /OE high and /WE high is a strobe with we_low false; one
 * with /OE low is a read cycle. */
void test_socket_strobe(void) {
    Spy chip;
    attach(&chip, BUS28, 28);
    power_28_pin_part();
    rurp_set_control_pin(CHIP_ENABLE, 0);
    rurp_set_control_pin(CHIP_ENABLE, 1);
    TEST_ASSERT_EQUAL(1, chip.strobes);
    TEST_ASSERT_FALSE(chip.s_we_low);
    rurp_set_control_pin(OUTPUT_ENABLE, 0);
    rurp_set_control_pin(CHIP_ENABLE, 0);
    rurp_set_control_pin(CHIP_ENABLE, 1);
    TEST_ASSERT_EQUAL(1, chip.strobes);
}

/* A /CE-controlled write: /WE low first. The fall of /CE latches the
 * address, the rise of /CE the data. */
void test_socket_ce_controlled_write(void) {
    Spy chip;
    attach(&chip, BUS2764, 28); /* /PGM (line 14) is low */
    power_28_pin_part();
    latch(LEAST_SIGNIFICANT_BYTE, 0x12);
    rurp_write_data_buffer(0xA5);
    elapse_us(5);
    const uint64_t fall = now_us();
    rurp_set_control_pin(CHIP_ENABLE, 0);
    latch(LEAST_SIGNIFICANT_BYTE, 0x13); /* after the address latch: no effect */
    rurp_write_data_buffer(0x3C);
    elapse_us(7);
    const uint64_t rise = now_us();
    rurp_set_control_pin(CHIP_ENABLE, 1);
    TEST_ASSERT_EQUAL(1, chip.strobes);
    TEST_ASSERT_TRUE(chip.s_we_low);
    TEST_ASSERT_EQUAL_HEX32(0x12, chip.s_address);
    TEST_ASSERT_EQUAL_HEX8(0x3C, chip.s_data);
    TEST_ASSERT_EQUAL_UINT64(fall, chip.s_start);
    TEST_ASSERT_EQUAL_UINT64(rise, chip.s_end);
}

/* A /WE-controlled write with /CE held low: the fall of /WE latches the
 * address, the rise of /WE the data. The firmware raises /WE with a latch
 * write, so the byte on D0..D7 at that edge is the latch byte. */
void test_socket_we_controlled_write(void) {
    Spy chip;
    attach(&chip, BUS2764, 28);
    power_28_pin_part();
    latch(MOST_SIGNIFICANT_BYTE, 0x40); /* /PGM high */
    latch(LEAST_SIGNIFICANT_BYTE, 0x34);
    rurp_set_control_pin(CHIP_ENABLE, 0);
    TEST_ASSERT_EQUAL(0, chip.strobes);
    elapse_us(3);
    const uint64_t fall = now_us();
    latch(MOST_SIGNIFICANT_BYTE, 0x00); /* /PGM falls */
    latch(LEAST_SIGNIFICANT_BYTE, 0x35); /* after the address latch: no effect */
    rurp_write_data_buffer(0x77);
    elapse_us(4);
    const uint64_t rise = now_us();
    latch(MOST_SIGNIFICANT_BYTE, 0x40); /* /PGM rises */
    TEST_ASSERT_EQUAL(1, chip.strobes);
    TEST_ASSERT_TRUE(chip.s_we_low);
    TEST_ASSERT_EQUAL_HEX32(0x34, chip.s_address);
    TEST_ASSERT_EQUAL_HEX8(0x40, chip.s_data);
        TEST_ASSERT_TRUE(chip.s_start >= fall && chip.s_start < rise);
    TEST_ASSERT_TRUE(chip.s_end >= rise && chip.s_end > chip.s_start);
    rurp_set_control_pin(CHIP_ENABLE, 1);
    TEST_ASSERT_EQUAL_MESSAGE(1, chip.strobes, "the /CE rise after a write cycle is no second strobe");
}

/* /OE low during /CE and /WE low stops the cycle with no write. */
void test_socket_oe_low_stops_the_write_cycle(void) {
    Spy chip;
    attach(&chip, BUS2764, 28);
    rurp_set_control_pin(CHIP_ENABLE, 0);
    rurp_set_control_pin(OUTPUT_ENABLE, 0);
    rurp_set_control_pin(CHIP_ENABLE, 1);
    TEST_ASSERT_EQUAL(0, chip.strobes);
}

/* A read with /WE low: the part does not drive D0..D7 (the default
 * outputs_enabled()), so read() is not called and the bus reads FFh. The part
 * sees the levels through pins(). */
void test_socket_read_with_we_low(void) {
    Spy chip;
    attach(&chip, BUS2764, 28);
    rurp_set_control_pin(OUTPUT_ENABLE, 0);
    rurp_set_control_pin(CHIP_ENABLE, 0);
    TEST_ASSERT_EQUAL_HEX8(0xFF, rurp_read_data_buffer());
    TEST_ASSERT_EQUAL(0, chip.reads);
    const Pins& p = chip.seen.back();
    TEST_ASSERT_TRUE(p.ce_low && p.oe_low && p.we_low);
}

/* A read while the shield drives D0..D7: PIND gives the shield's own byte
 * (uno_rurp_shield.cpp), and the socket records "bus_contention". */
void test_socket_read_with_the_bus_driven(void) {
    Spy chip;
    attach(&chip, BUS28, 28);
    power_28_pin_part();
    rurp_write_data_buffer(0x33);
    TEST_ASSERT_FALSE(chip.has("bus_contention"));
    rurp_set_control_pin(OUTPUT_ENABLE, 0);
    TEST_ASSERT_FALSE(chip.has("bus_contention"));
    rurp_set_control_pin(CHIP_ENABLE, 0);
    TEST_ASSERT_TRUE(chip.has("bus_contention"));
    TEST_ASSERT_EQUAL_HEX8(0x33, rurp_read_data_buffer());
    TEST_ASSERT_EQUAL(0, chip.reads);
    rurp_set_data_input();
    TEST_ASSERT_EQUAL_HEX8(0x5A, rurp_read_data_buffer());
}

/* M27C512.pdf p.6 Table 3: Read is E and G/VPP at VIL. With G/VPP at VPP
 * (Program, Program Inhibit) the outputs are Hi-Z. */
void test_socket_eprom_outputs_follow_the_mode_table(void) {
    Eprom27 chip(m27c512());
    Pins p = {};
    p.ce_low = true;
    p.vpp = LOGIC_LOW;
    TEST_ASSERT_TRUE(chip.outputs_enabled(p));
    p.vpp = VPP;
    TEST_ASSERT_FALSE(chip.outputs_enabled(p));
    p.vpp = LOGIC_LOW;
    p.ce_low = false;
    TEST_ASSERT_FALSE(chip.outputs_enabled(p));
}

/* M27C512.pdf p.8 2.8: the verify needs G at VIL. A read with the /OE signal
 * low while VPE is on G/VPP gets a floating bus, and the model records
 * verify_g through Chip::floating_read. */
void test_socket_floating_read_reaches_the_model(void) {
    Eprom27 chip(m27c512());
    attach(&chip, BUS28, 28, SHIELD_REV_2_2);
    latch(CONTROL_REGISTER, kQ4A17 | kQ2VpeOe | kQ7RegOn);
    rurp_set_data_input();
    rurp_set_control_pin(OUTPUT_ENABLE, 0);
    rurp_set_control_pin(CHIP_ENABLE, 0);
    TEST_ASSERT_FALSE(chip.has("verify_g"));
    TEST_ASSERT_EQUAL_HEX8(0xFF, rurp_read_data_buffer());
    TEST_ASSERT_TRUE(chip.has("verify_g"));
}

/* Pins::lines holds every bus line, also one that is no address pin of the
 * part. A change of such a line alone is a new set of pin levels. */
void test_socket_lines_in_the_pins(void) {
    Spy chip;
    attach(&chip, BUS2764, 28); /* line 13 is no pin of the 2764 */
    const uint32_t address = pins_now().address;
    rurp_write_data_buffer(0x20);
    const size_t n = chip.seen.size();
    latch(MOST_SIGNIFICANT_BYTE, 0x20); /* the bus holds 20h: only the latch changes */
    TEST_ASSERT_EQUAL(n + 1, chip.seen.size());
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << 13, chip.seen.back().lines & ((uint32_t)1 << 13));
    TEST_ASSERT_EQUAL_HEX32(address, chip.seen.back().address);
    TEST_ASSERT_EQUAL_HEX32(pins_now().lines, chip.seen.back().lines);
}

/* Rev 2.x (KiCad rev2, rev21, rev23): P30 (socket pin 30, VCC of a 28-pin
 * part) is +5 V while A17 (line 20) is high, P28 (socket pin 28, VCC of a
 * 24-pin part) while A13 (line 13) is high. Else a 4k7 pulls each to 0 V. A
 * 32-pin part has VCC on socket pin 32, the +5 V rail. */
void test_socket_vcc_switched_on_rev2(void) {
    Spy chip;
    attach(&chip, BUS28, 28, SHIELD_REV_2_2);
    TEST_ASSERT_EQUAL(LOGIC_LOW, pins_now().vcc);
    TEST_ASSERT_FALSE(chip.vcc_on);
    elapse_us(100);
    latch(CONTROL_REGISTER, kQ4A17);
    TEST_ASSERT_EQUAL(LOGIC_HIGH, pins_now().vcc);
    /* The socket tells the model when VCC rises: Chip::powered_for() counts
     * from that time (the power-up times of a model). */
    TEST_ASSERT_TRUE(chip.vcc_on);
    TEST_ASSERT_TRUE(chip.powered_for(now_us()) < 100);
    latch(MOST_SIGNIFICANT_BYTE, 0x20); /* line 13: P28, not a VCC pin of a 28-pin part */
    latch(CONTROL_REGISTER, 0);
    TEST_ASSERT_EQUAL(LOGIC_LOW, pins_now().vcc);
    TEST_ASSERT_FALSE(chip.vcc_on);

    attach(&chip, BUS_24PIN, 24, SHIELD_REV_2_2);
    latch(CONTROL_REGISTER, kQ4A17);
    TEST_ASSERT_EQUAL(LOGIC_LOW, pins_now().vcc);
    latch(MOST_SIGNIFICANT_BYTE, 0x20); /* line 13 */
    TEST_ASSERT_EQUAL(LOGIC_HIGH, pins_now().vcc);

    attach(&chip, BUS32, 32, SHIELD_REV_2_2);
    TEST_ASSERT_EQUAL(LOGIC_HIGH, pins_now().vcc);
}

/* Rev 0/1: JP1 (24-pin) and JP2 (28-pin) at "VCC" give the +5 V rail
 * (jumper rules, "0 & 1"). No latch bit switches VCC. */
void test_socket_vcc_fixed_on_rev1(void) {
    Spy chip;
    attach(&chip, BUS28, 28, SHIELD_REV_1);
    TEST_ASSERT_EQUAL(LOGIC_HIGH, pins_now().vcc);
    attach(&chip, BUS_24PIN, 24, SHIELD_REV_1);
    TEST_ASSERT_EQUAL(LOGIC_HIGH, pins_now().vcc);
}

/* A part with VCC at 0 V does not drive D0..D7 and takes no write. /CE low
 * then breaks the rule "vcc_off" (FIRMWARE): the firmware switches the VCC of
 * a 28-pin part with A17. */
void test_socket_vcc_off_access(void) {
    Spy chip;
    attach(&chip, BUS28, 28, SHIELD_REV_2_2);
    rurp_set_control_pin(OUTPUT_ENABLE, 0);
    TEST_ASSERT_FALSE(chip.has("vcc_off"));
    rurp_set_control_pin(CHIP_ENABLE, 0);
    TEST_ASSERT_TRUE(chip.has("vcc_off"));
    TEST_ASSERT_EQUAL_HEX8(0xFF, rurp_read_data_buffer());
    TEST_ASSERT_EQUAL(0, chip.reads);

    Spy powered;
    attach(&powered, BUS28, 28, SHIELD_REV_2_2);
    power_28_pin_part();
    rurp_set_control_pin(OUTPUT_ENABLE, 0);
    rurp_set_control_pin(CHIP_ENABLE, 0);
    TEST_ASSERT_FALSE(powered.has("vcc_off"));
    TEST_ASSERT_EQUAL_HEX8(0x5A, rurp_read_data_buffer());
}

/* VPE on a pin of the part with its VCC at 0 V: "vcc_off". */
void test_socket_vcc_off_high_voltage(void) {
    Spy chip;
    chip.hv_pins = HV_A9;
    attach(&chip, BUS28, 28, SHIELD_REV_2_2);
    latch(CONTROL_REGISTER, kQ1A9Vpp);
    TEST_ASSERT_FALSE(chip.has("vcc_off"));
    latch(CONTROL_REGISTER, kQ1A9Vpp | kQ7RegOn);
    TEST_ASSERT_TRUE(chip.has("vcc_off"));
}

/* Rev 0/1 latch U4 (KiCad rev0 486f3d12, rev1 b84e9e0e): Q0 is A16 (socket
 * pin 2, line 16), Q4 A17 (line 20), Q5 A18 (D33 to socket pin 1, line 21),
 * Q6 /RW (line 22). Q3 drives no bus line. */
void test_socket_rev1_address_lines(void) {
    Spy chip;
    attach(&chip, BUS32, 32, SHIELD_REV_1);
    TEST_ASSERT_EQUAL(SHIELD_REV_1, shield());
    TEST_ASSERT_EQUAL(REVISION_1, rurp_get_config()->hardware_revision);
    latch(CONTROL_REGISTER, kQ0VpeToVpp);
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << 16, bus_lines_now());
    latch(CONTROL_REGISTER, kQ4A17);
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << 20, bus_lines_now());
    latch(CONTROL_REGISTER, 0x20);
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << 21, bus_lines_now());
    latch(CONTROL_REGISTER, kQ6Rw);
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << 22, bus_lines_now());
    latch(CONTROL_REGISTER, kQ3P1Vpp);
    TEST_ASSERT_EQUAL_HEX32(0, bus_lines_now());
}

/* Rev 2.x (document/rurp_ctrl_reg_rev2.png, KiCad rev23 c2bd1116): Q5 is
 * A16 (line 16), Q4 is A17 (line 20), Q3 is P1_VPP_ENABLE (line 21, D33) and
 * Q6 is RW (line 22). Q0 drives no bus line. */
void test_socket_rev22_control_lines(void) {
    Spy chip;
    attach(&chip, BUS32, 32, SHIELD_REV_2_2);
    latch(CONTROL_REGISTER, kQ5A16);
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << 16, bus_lines_now());
    latch(CONTROL_REGISTER, kQ4A17);
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << 20, bus_lines_now());
    latch(CONTROL_REGISTER, kQ3P1Vpp);
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << 21, bus_lines_now());
    latch(CONTROL_REGISTER, kQ6Rw);
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << 22, bus_lines_now());
    latch(CONTROL_REGISTER, kQ0VpeToVpp);
    TEST_ASSERT_EQUAL_HEX32(0, bus_lines_now());
}

/* Rev 2.x socket pin 1: its only logic source is Q3 itself (line 21, D33),
 * so the pin is LOGIC_HIGH only with Q3 on and the regulator off. A mode
 * that needs VPP at LOGIC_HIGH and a high voltage on another pin cannot be
 * met (Chip::vpp_high_needs_rail_off). On Rev 0/1 line 21 is A18 (Q5), and
 * socket pin 3 has line 15 on both revisions. */
void test_socket_vpp_high_needs_rail_off(void) {
    Spy chip(kVppPin1);
    attach(&chip, BUS32, 32, SHIELD_REV_2_2);
    TEST_ASSERT_TRUE(chip.vpp_high_needs_rail_off);
    latch(CONTROL_REGISTER, kQ3P1Vpp);
    TEST_ASSERT_EQUAL(LOGIC_HIGH, pins_now().vpp);
    latch(CONTROL_REGISTER, kQ3P1Vpp | kQ1A9Vpp | kQ7RegOn);
    TEST_ASSERT_EQUAL(VPE, pins_now().vpp);
    latch(CONTROL_REGISTER, 0);
    TEST_ASSERT_EQUAL(LOGIC_LOW, pins_now().vpp);
    attach(&chip, BUS32, 32, SHIELD_REV_1);
    TEST_ASSERT_FALSE(chip.vpp_high_needs_rail_off);
    attach(&chip, BUS2764, 28, SHIELD_REV_2_2);
    TEST_ASSERT_FALSE(chip.vpp_high_needs_rail_off);
    Spy g_vpp(oe_pin(32));
    attach(&g_vpp, BUS32, 32, SHIELD_REV_2_2);
    TEST_ASSERT_FALSE(g_vpp.vpp_high_needs_rail_off);
}

/* ds::run() gives the firmware the handle's VPP as the rail reading while
 * the regulator is on (all voltages are correct, so the firmware check of
 * the rail passes), and calls Chip::finish() once. */
void test_run_sets_the_rail_reading_and_calls_finish(void) {
    Spy chip;
    attach(&chip, BUS28, 28);
    firestarter_handle_t h = make_handle(PROTO_EPROM_28PIN, CMD_READ, 28, 0x10000, BUS28, DB_FLAGS_NONE);
    h.vpp_mv = 13000;
    run(&h, 0, nullptr, 0);
    TEST_ASSERT_EQUAL(1, chip.finishes);
    latch(CONTROL_REGISTER, kQ7RegOn);
    TEST_ASSERT_EQUAL_UINT16(13000, rurp_read_voltage_mv());
    latch(CONTROL_REGISTER, 0);
    TEST_ASSERT_EQUAL_UINT16(5000, rurp_read_voltage_mv());
}

/* Chip::rule() records each key once. */
void test_socket_rule_records_a_key_once(void) {
    Spy chip;
    chip.rule(1, FIRMWARE, "k", "rule k at %d [x.pdf p.%d]", 1, 3);
    chip.rule(2, FIRMWARE, "k", "rule k at %d [x.pdf p.%d]", 2, 3);
    TEST_ASSERT_EQUAL(1, (int)chip.violations.size());
    TEST_ASSERT_EQUAL_STRING("rule k at 1 [x.pdf p.3]", chip.text_of("k").c_str());
}

void test_socket_violation_categories(void) {
    Spy chip;
    chip.record(1, FIRMWARE, "a", "rule a [x.pdf p.1]");
    chip.record(2, HARDWARE, "b", "rule b [x.pdf p.2]");
    TEST_ASSERT_EQUAL(1, (int)chip.count(FIRMWARE));
    TEST_ASSERT_EQUAL(1, (int)chip.count(HARDWARE));
    TEST_ASSERT_TRUE(chip.has("b"));
    TEST_ASSERT_FALSE(chip.has("c"));
    TEST_ASSERT_TRUE(chip.violations_text(HARDWARE).find("x.pdf p.2") != std::string::npos);
    TEST_ASSERT_TRUE(chip.violations_text(FIRMWARE).find("p.2") == std::string::npos);
}

/* An assertion message names the rule key of each violation, also of the
 * violations after the sixth. */
void test_socket_violations_text_names_each_key(void) {
    Spy chip;
    const char* keys[] = {"k1", "k2", "k3", "k4", "k5", "k6", "k7", "k8"};
    for (int i = 0; i < 8; i++) {
        chip.record(i, FIRMWARE, keys[i], "rule [x.pdf p.1]");
    }
    chip.record(9, HARDWARE, "h", "rule h [x.pdf p.2]");
    const std::string text = chip.violations_text(FIRMWARE);
    TEST_ASSERT_TRUE(text.find("[t=0 us] {k1} rule [x.pdf p.1]; ") == 0);
    TEST_ASSERT_TRUE(text.find("[t=5 us] {k6} rule") != std::string::npos);
    TEST_ASSERT_TRUE(text.find("[t=6 us]") == std::string::npos);
    TEST_ASSERT_TRUE(text.find("... more: {k7} {k8}") != std::string::npos);
    TEST_ASSERT_TRUE(text.find("{h}") == std::string::npos);
    TEST_ASSERT_EQUAL_STRING("[t=9 us] {h} rule h [x.pdf p.2]; ", chip.violations_text(HARDWARE).c_str());
}

void run_socket_tests(void) {
    RUN_TEST(test_socket_address_lines_from_the_control_latch);
    RUN_TEST(test_socket_rail_levels);
    RUN_TEST(test_socket_q0_is_a16_and_the_rail_level_on_rev1);
    RUN_TEST(test_socket_p1_route_to_socket_pin_1);
    RUN_TEST(test_socket_rev1_p1_route_to_socket_pin_1);
    RUN_TEST(test_socket_p1_route_to_socket_pin_3);
    RUN_TEST(test_socket_p1_route_to_socket_pin_25);
    RUN_TEST(test_socket_p1_routes_of_each_revision);
    RUN_TEST(test_socket_rev1_no_route_to_socket_pin_25);
    RUN_TEST(test_socket_vpp_route_of_each_socket_pin);
    RUN_TEST(test_socket_oe_route);
    RUN_TEST(test_socket_vpe_is_vpp_above_the_drop_divider_limit);
    RUN_TEST(test_socket_vpe_stays_vpe_at_or_below_the_limit);
    RUN_TEST(test_socket_above_the_limit_only_the_vpp_pin_changes);
    RUN_TEST(test_socket_a9_route);
    RUN_TEST(test_socket_p1_node_reaches_only_the_vpp_pin);
    RUN_TEST(test_socket_a19_on_pin_1);
    RUN_TEST(test_socket_a9_not_allowed_is_stray);
    RUN_TEST(test_socket_route_with_the_regulator_off_is_not_stray);
    RUN_TEST(test_socket_oe_route_allowed_by_the_part);
    RUN_TEST(test_socket_eprom_parts_allow_a9_from_the_datasheet);
    RUN_TEST(test_socket_eprom_vpp_pin_from_the_datasheet);
    RUN_TEST(test_socket_attach_resets_the_rail_reading);
    RUN_TEST(test_socket_read_gating);
    RUN_TEST(test_socket_data_bus_holds_the_latch_byte);
    RUN_TEST(test_socket_we_low_from_the_rw_line);
    RUN_TEST(test_socket_strobe);
    RUN_TEST(test_socket_ce_controlled_write);
    RUN_TEST(test_socket_we_controlled_write);
    RUN_TEST(test_socket_oe_low_stops_the_write_cycle);
    RUN_TEST(test_socket_read_with_we_low);
    RUN_TEST(test_socket_read_with_the_bus_driven);
    RUN_TEST(test_socket_eprom_outputs_follow_the_mode_table);
    RUN_TEST(test_socket_lines_in_the_pins);
    RUN_TEST(test_socket_floating_read_reaches_the_model);
    RUN_TEST(test_socket_vcc_switched_on_rev2);
    RUN_TEST(test_socket_vcc_fixed_on_rev1);
    RUN_TEST(test_socket_vcc_off_access);
    RUN_TEST(test_socket_vcc_off_high_voltage);
    RUN_TEST(test_socket_rev1_address_lines);
    RUN_TEST(test_socket_rev22_control_lines);
    RUN_TEST(test_socket_vpp_high_needs_rail_off);
    RUN_TEST(test_run_sets_the_rail_reading_and_calls_finish);
    RUN_TEST(test_socket_rule_records_a_key_once);
    RUN_TEST(test_socket_violation_categories);
    RUN_TEST(test_socket_violations_text_names_each_key);
}
