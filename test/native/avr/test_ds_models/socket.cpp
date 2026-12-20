/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Self-tests of the virtual socket (_shared/ds_socket.inc) under the
 * firmware's real register code. The expected values come from PINOUTS.md
 * ("Control register", the Rev 2.0 to Rev 2.3 column) and from
 * include/rurp_pinout.h (RURP_VPE_DISCHARGE_MS).
 */

#include <unity.h>

#include <vector>

#include "../_shared/ds_harness.h"

using namespace ds;

namespace {

/* Records every pin set and counts the hook calls. */
struct Spy : public Chip {
    std::vector<Pins> seen;
    int reads = 0;
    int strobes = 0;
    int ce_edges = 0;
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
    void strobe(uint32_t, uint8_t, bool, uint64_t, uint64_t) override { strobes++; }
    void ce_edge(bool, uint32_t, uint8_t, bool, uint64_t) override { ce_edges++; }
};

/* A0..A18 on the bus lines that DIP32 uses: 0..15, 16, 20, 21. /WE on line
 * 22 (the read/write bit). VPP on pin 1 (line 21). */
const bus_config_t BUS32 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 21}, 22, 21);
/* A0..A15, VPP on /OE. */
const bus_config_t BUS28 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15});
/* A0..A12, /PGM on line 14, VPP (pin 1) on latch line 15. */
const bus_config_t BUS2764 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, 14, 15);

const Wiring ON_OE = {CTRL_VPE_ENABLE, false};
const Wiring ON_P1 = {CTRL_VPP_P1_ENABLE, true};

}  // namespace

/* PINOUTS.md: Rev 2.x physical bit 5 is A16, bit 4 A17, bit 3 A18 and the
 * pin-1 VPP switch, bit 6 read/write. The firmware writes LOGICAL bits. */
void test_socket_address_lines_from_the_rev_2_2_control_byte(void) {
    Spy chip;
    attach(&chip, BUS32, ON_P1);
    rurp_write_to_register(LEAST_SIGNIFICANT_BYTE, 0x34);
    rurp_write_to_register(MOST_SIGNIFICANT_BYTE, 0x12);
    rurp_write_to_register(CONTROL_REGISTER, CTRL_ADDRESS_LINE_16 | CTRL_ADDRESS_LINE_17);
    TEST_ASSERT_EQUAL_HEX8(0x30, physical_control());
    TEST_ASSERT_EQUAL_HEX32(0x31234, pins_now().address);
    rurp_write_to_register(CONTROL_REGISTER, CTRL_ADDRESS_LINE_18);
    TEST_ASSERT_EQUAL_HEX8(0x08, physical_control());
    TEST_ASSERT_EQUAL_HEX32(0x41234, pins_now().address);
}

void test_socket_a18_closes_the_pin_1_vpp_switch(void) {
    Spy chip;
    attach(&chip, BUS32, ON_P1);
    set_rail_mv(12750);
    rurp_write_to_register(CONTROL_REGISTER, CTRL_ADDRESS_LINE_18);
    TEST_ASSERT_EQUAL_UINT16(kVpeIdleMv, pins_now().vpp_mv);
    rurp_write_to_register(CONTROL_REGISTER, CTRL_ADDRESS_LINE_18 | CTRL_VPP_REGULATOR_ENABLE);
    TEST_ASSERT_EQUAL_UINT16(12750, pins_now().vpp_mv);
    TEST_ASSERT_TRUE(vpp_on());
}

void test_socket_vpe_on_the_oe_pin(void) {
    Spy chip;
    attach(&chip, BUS28, ON_OE);
    set_rail_mv(13000);
    TEST_ASSERT_EQUAL_UINT16(kLogicHighMv, pins_now().vpp_mv);
    rurp_set_control_pin(OUTPUT_ENABLE, 0);
    TEST_ASSERT_EQUAL_UINT16(0, pins_now().vpp_mv);
    rurp_write_to_register(CONTROL_REGISTER, CTRL_VPE_ENABLE | CTRL_VPP_REGULATOR_ENABLE);
    TEST_ASSERT_EQUAL_UINT16(13000, pins_now().vpp_mv);
    TEST_ASSERT_TRUE(oe_high_voltage_on());
    TEST_ASSERT_FALSE(stray_high_voltage(nullptr));
}

/* rurp_pinout.h: from 14.0 V, 6.1 V at 50 ms after the regulator switched
 * off (tau about 27 ms), and the idle level of 4.8 V. */
void test_socket_vpe_discharge(void) {
    Spy chip;
    attach(&chip, BUS28, ON_OE);
    set_rail_mv(14000);
    rurp_write_to_register(CONTROL_REGISTER, CTRL_VPE_ENABLE | CTRL_VPP_REGULATOR_ENABLE);
    rurp_write_to_register(CONTROL_REGISTER, CTRL_VPE_ENABLE);
    elapse_us(50000);
    TEST_ASSERT_UINT16_WITHIN(200, 6100, vpe_mv());
    elapse_us(500000);
    TEST_ASSERT_UINT16_WITHIN(20, kVpeIdleMv, vpe_mv());
}

void test_socket_pin_1_follows_the_vpp_latch_line_when_the_switch_is_open(void) {
    Spy chip;
    attach(&chip, BUS2764, ON_P1);
    rurp_write_to_register(MOST_SIGNIFICANT_BYTE, 0x80); /* line 15 high */
    TEST_ASSERT_EQUAL_UINT16(kLogicHighMv, pins_now().vpp_mv);
    rurp_write_to_register(MOST_SIGNIFICANT_BYTE, 0x00);
    TEST_ASSERT_EQUAL_UINT16(0, pins_now().vpp_mv);
}

void test_socket_a9_route(void) {
    Spy chip;
    attach(&chip, BUS28, Wiring{CTRL_VPE_ENABLE, true});
    set_rail_mv(12000);
    rurp_write_to_register(MOST_SIGNIFICANT_BYTE, 0x02); /* A9 logic high */
    TEST_ASSERT_EQUAL_UINT16(kLogicHighMv, pins_now().a9_mv);
    rurp_write_to_register(CONTROL_REGISTER, CTRL_VPP_A9_ENABLE | CTRL_VPP_REGULATOR_ENABLE);
    TEST_ASSERT_EQUAL_UINT16(12000, pins_now().a9_mv);
    TEST_ASSERT_FALSE(stray_high_voltage(nullptr));
}

void test_socket_stray_high_voltage(void) {
    Spy chip;
    attach(&chip, BUS28, ON_OE);
    set_rail_mv(12750);
    rurp_write_to_register(CONTROL_REGISTER, CTRL_VPP_P1_ENABLE | CTRL_VPP_REGULATOR_ENABLE);
    TEST_ASSERT_TRUE(stray_high_voltage(nullptr));
}

void test_socket_a9_not_allowed_is_stray(void) {
    Spy chip;
    attach(&chip, BUS28, ON_OE);
    rurp_write_to_register(CONTROL_REGISTER, CTRL_VPP_A9_ENABLE | CTRL_VPP_REGULATOR_ENABLE);
    TEST_ASSERT_TRUE(stray_high_voltage(nullptr));
}

/* Output disable and standby: no read reaches the part unless /CE and /OE
 * are both low. */
void test_socket_read_gating(void) {
    Spy chip;
    attach(&chip, BUS28, ON_OE);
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
    attach(&chip, BUS28, ON_OE);
    rurp_write_to_register(CONTROL_REGISTER, CTRL_VPP_A9_ENABLE | CTRL_VPE_ENABLE | CTRL_VPP_REGULATOR_ENABLE);
    TEST_ASSERT_EQUAL_HEX8(0x86, pins_now().data);
    TEST_ASSERT_TRUE(pins_now().data_driven);
    rurp_write_data_buffer(0xFF);
    TEST_ASSERT_EQUAL_HEX8(0xFF, pins_now().data);
    rurp_set_data_input();
    TEST_ASSERT_FALSE(pins_now().data_driven);
}

/* The real register cache writes a latch only when its value changes. */
void test_socket_register_cache_elides_a_repeated_write(void) {
    Spy chip;
    attach(&chip, BUS28, ON_OE);
    rurp_write_to_register(LEAST_SIGNIFICANT_BYTE, 0x12);
    const size_t n = chip.seen.size();
    rurp_write_to_register(LEAST_SIGNIFICANT_BYTE, 0x12);
    TEST_ASSERT_EQUAL(n, chip.seen.size());
}

void test_socket_we_low_from_the_rw_line(void) {
    Spy chip;
    attach(&chip, BUS2764, ON_P1);
    TEST_ASSERT_TRUE(pins_now().we_low);
    rurp_write_to_register(MOST_SIGNIFICANT_BYTE, 0x40); /* line 14 */
    TEST_ASSERT_FALSE(pins_now().we_low);
}

void test_socket_strobe_and_ce_edges(void) {
    Spy chip;
    attach(&chip, BUS28, ON_OE);
    rurp_set_control_pin(CHIP_ENABLE, 0);
    rurp_set_control_pin(CHIP_ENABLE, 1);
    TEST_ASSERT_EQUAL(2, chip.ce_edges);
    TEST_ASSERT_EQUAL(1, chip.strobes);
    rurp_set_control_pin(OUTPUT_ENABLE, 0);
    rurp_set_control_pin(CHIP_ENABLE, 0);
    rurp_set_control_pin(CHIP_ENABLE, 1);
    TEST_ASSERT_EQUAL(1, chip.strobes);
}

void test_socket_vcc_is_5v(void) {
    Spy chip;
    attach(&chip, BUS28, ON_OE);
    TEST_ASSERT_EQUAL_UINT16(5000, pins_now().vcc_mv);
}

void test_socket_hv_at_end(void) {
    Spy chip;
    attach(&chip, BUS28, ON_OE);
    rurp_write_to_register(CONTROL_REGISTER, CTRL_VPP_REGULATOR_ENABLE);
    record_end_state();
    TEST_ASSERT_TRUE(hv_on_at_end());
    rurp_write_to_register(CONTROL_REGISTER, 0);
    elapse_us(500000);
    record_end_state();
    TEST_ASSERT_FALSE(hv_on_at_end());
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

void run_socket_tests(void) {
    RUN_TEST(test_socket_address_lines_from_the_rev_2_2_control_byte);
    RUN_TEST(test_socket_a18_closes_the_pin_1_vpp_switch);
    RUN_TEST(test_socket_vpe_on_the_oe_pin);
    RUN_TEST(test_socket_vpe_discharge);
    RUN_TEST(test_socket_pin_1_follows_the_vpp_latch_line_when_the_switch_is_open);
    RUN_TEST(test_socket_a9_route);
    RUN_TEST(test_socket_stray_high_voltage);
    RUN_TEST(test_socket_a9_not_allowed_is_stray);
    RUN_TEST(test_socket_read_gating);
    RUN_TEST(test_socket_data_bus_holds_the_latch_byte);
    RUN_TEST(test_socket_register_cache_elides_a_repeated_write);
    RUN_TEST(test_socket_we_low_from_the_rw_line);
    RUN_TEST(test_socket_strobe_and_ce_edges);
    RUN_TEST(test_socket_vcc_is_5v);
    RUN_TEST(test_socket_hv_at_end);
    RUN_TEST(test_socket_violation_categories);
}
