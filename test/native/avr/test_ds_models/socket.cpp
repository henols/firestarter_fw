/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Self-tests of the virtual socket (_shared/ds_socket.inc). The tests drive
 * the three latches with physical bytes (latch() below), not through the
 * firmware. The expected values come from the shield schematics
 * (document/rurp_ctrl_reg_rev2.png, document/rurp_schematics_rev1.pdf), the
 * host pin-map contract (pin_conversions in firestarter_app
 * firestarter/database.py) and the host jumper rules
 * (firestarter_app firestarter/jumper_table.py), as ds_socket.h lists them.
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
};

/* A0..A18 on the bus lines that DIP32 uses: 0..15, 16, 20, 21. /WE on line
 * 22 (the read/write bit). VPP on pin 1 (line 21).
 * not a host map: a socket self-test map. */
const bus_config_t BUS32 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 21}, 22, 21);
/* A0..A15, VPP on /OE. not a host map: a socket self-test map. */
const bus_config_t BUS28 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15});
/* A0..A12, /PGM on line 14, VPP (pin 1) on latch line 15.
 * not a host map: a socket self-test map. */
const bus_config_t BUS2764 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, 14, 15);

/* A0..A18 of a 32-pin part with no VPP pin: A18 on socket pin 1 (line 21).
 * JP5 stays bridged (A18 is below A19). not a host map: a socket self-test map. */
const bus_config_t BUS32_A18 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 21}, 22);
/* A0..A10 of a 24-pin part (DIP24_2716 lines). not a host map: a socket self-test map. */
const bus_config_t BUS_24PIN = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10});
/* A0..A19 with A19 on socket pin 1 (line 21) and VPP on /OE: "Cut JP5.".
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
    Spy chip;
    attach(&chip, BUS32, VPP_ON_PIN_1, 32);
    latch(LEAST_SIGNIFICANT_BYTE, 0x34);
    latch(MOST_SIGNIFICANT_BYTE, 0x12);
    latch(CONTROL_REGISTER, kQ5A16 | kQ4A17);
    TEST_ASSERT_EQUAL_HEX8(0x30, physical_control());
    TEST_ASSERT_EQUAL_HEX32(0x31234, pins_now().address);
    latch(CONTROL_REGISTER, kQ3P1Vpp);
    TEST_ASSERT_EQUAL_HEX32(0x41234, pins_now().address);
}

void test_socket_a18_closes_the_pin_1_vpp_switch(void) {
    Spy chip;
    attach(&chip, BUS32, VPP_ON_PIN_1, 32);
    set_rail_mv(12750);
    latch(CONTROL_REGISTER, kQ3P1Vpp);
    TEST_ASSERT_EQUAL_UINT16(kVpeIdleMv, pins_now().vpp_mv);
    latch(CONTROL_REGISTER, kQ3P1Vpp | kQ7RegOn);
    TEST_ASSERT_EQUAL_UINT16(12750, pins_now().vpp_mv);
    TEST_ASSERT_TRUE(vpp_on());
}

void test_socket_vpe_on_the_oe_pin(void) {
    Spy chip;
    attach(&chip, BUS28, VPP_ON_OE, 28);
    set_rail_mv(13000);
    TEST_ASSERT_EQUAL_UINT16(kLogicHighMv, pins_now().vpp_mv);
    rurp_set_control_pin(OUTPUT_ENABLE, 0);
    TEST_ASSERT_EQUAL_UINT16(0, pins_now().vpp_mv);
    latch(CONTROL_REGISTER, kQ2VpeOe | kQ7RegOn);
    TEST_ASSERT_EQUAL_UINT16(13000, pins_now().vpp_mv);
    TEST_ASSERT_TRUE(oe_high_voltage_on());
    TEST_ASSERT_FALSE(chip.has("stray_hv"));
}

/* rurp_schematics_rev1.pdf: Q7 (~REG_DISABLE) is the MIC2288 ~SHDN input.
 * With the regulator off, +5 V feeds VPE through L1 and D1. No value gives
 * the fall time, so VPE is 5 V at once. */
void test_socket_vpe_follows_the_regulator(void) {
    Spy chip;
    attach(&chip, BUS28, VPP_ON_OE, 28);
    set_rail_mv(14000);
    TEST_ASSERT_EQUAL_UINT16(5000, vpe_mv());
    latch(CONTROL_REGISTER, kQ2VpeOe | kQ7RegOn);
    TEST_ASSERT_EQUAL_UINT16(14000, vpe_mv());
    TEST_ASSERT_EQUAL_UINT16(14000, pins_now().oe_mv);
    latch(CONTROL_REGISTER, kQ2VpeOe);
    TEST_ASSERT_EQUAL_UINT16(5000, vpe_mv());
    TEST_ASSERT_EQUAL_UINT16(5000, pins_now().oe_mv);
}

void test_socket_pin_1_follows_the_vpp_latch_line_when_the_switch_is_open(void) {
    Spy chip;
    attach(&chip, BUS2764, VPP_ON_PIN_1, 28);
    latch(MOST_SIGNIFICANT_BYTE, 0x80); /* line 15 high */
    TEST_ASSERT_EQUAL_UINT16(kLogicHighMv, pins_now().vpp_mv);
    latch(MOST_SIGNIFICANT_BYTE, 0x00);
    TEST_ASSERT_EQUAL_UINT16(0, pins_now().vpp_mv);
}

/* A part that allows VID on A9 (Chip::high_voltage_pins). */
void test_socket_a9_route(void) {
    Spy chip;
    chip.hv_pins = HV_A9;
    attach(&chip, BUS28, VPP_ON_OE, 28);
    set_rail_mv(12000);
    latch(MOST_SIGNIFICANT_BYTE, 0x02); /* A9 logic high */
    TEST_ASSERT_EQUAL_UINT16(kLogicHighMv, pins_now().a9_mv);
    latch(CONTROL_REGISTER, kQ1A9Vpp | kQ7RegOn);
    TEST_ASSERT_EQUAL_UINT16(12000, pins_now().a9_mv);
    TEST_ASSERT_FALSE(chip.has("stray_hv"));
}

/* VPE on the pin-1 node while A18 of a 32-pin part is on socket pin 1
 * (JP5 bridged): a FIRMWARE violation. */
void test_socket_stray_high_voltage(void) {
    Spy chip;
    attach(&chip, BUS32_A18, NO_VPP, 32);
    set_rail_mv(12750);
    latch(CONTROL_REGISTER, kQ3P1Vpp | kQ7RegOn);
    TEST_ASSERT_TRUE(chip.has("stray_hv"));
    TEST_ASSERT_EQUAL(1, (int)chip.count(FIRMWARE));
}

/* A 28-pin part sits at the bottom of the socket, so socket pin 1 is empty.
 * JP4 has no jumper for a part with VPP on /OE. The pin-1 node reaches no pin
 * of the part. */
void test_socket_pin_1_node_on_an_empty_socket_pin_is_not_stray(void) {
    Spy chip;
    attach(&chip, BUS28, VPP_ON_OE, 28);
    set_rail_mv(12750);
    latch(CONTROL_REGISTER, kQ3P1Vpp | kQ7RegOn);
    TEST_ASSERT_FALSE(chip.has("stray_hv"));
}

/* jumper_table.py "Cut JP5.": A19 on chip pin 1 cuts JP5, so the pin-1 node
 * reaches no pin. Q3 is then only the A19 logic level. */
void test_socket_jp5_cut_when_pin_1_carries_a19(void) {
    Spy chip;
    attach(&chip, BUS32_A19, VPP_ON_OE, 32);
    set_rail_mv(13000);
    latch(CONTROL_REGISTER, kQ3P1Vpp | kQ7RegOn);
    TEST_ASSERT_FALSE(chip.has("stray_hv"));
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << 19, pins_now().address);
}

void test_socket_a9_not_allowed_is_stray(void) {
    Spy chip;
    attach(&chip, BUS28, VPP_ON_OE, 28);
    set_rail_mv(12000);
    latch(CONTROL_REGISTER, kQ1A9Vpp | kQ7RegOn);
    TEST_ASSERT_TRUE(chip.has("stray_hv"));
}

/* A route bit with the rail at its idle level puts no high voltage on a pin. */
void test_socket_route_at_the_idle_rail_is_not_stray(void) {
    Spy chip;
    attach(&chip, BUS28, VPP_ON_OE, 28);
    latch(CONTROL_REGISTER, kQ1A9Vpp | kQ7RegOn);
    TEST_ASSERT_FALSE(chip.has("stray_hv"));
}

/* /OE at VHH for a part with VPP on pin 1 (28F001BX.pdf p.12 note 8). */
void test_socket_oe_route_allowed_by_the_part(void) {
    Spy chip;
    chip.hv_pins = HV_OE;
    attach(&chip, BUS32, VPP_ON_PIN_1, 32);
    set_rail_mv(12000);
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

/* attach() sets the rail to the idle level: a rail of an earlier test does
 * not leak. */
void test_socket_attach_resets_the_rail(void) {
    Spy chip;
    attach(&chip, BUS28, VPP_ON_OE, 28);
    set_rail_mv(14000);
    attach(&chip, BUS28, VPP_ON_OE, 28);
    latch(CONTROL_REGISTER, kQ7RegOn);
    TEST_ASSERT_EQUAL_UINT16(kVpeIdleMv, vpe_mv());
}

/* Output disable and standby: no read reaches the part unless /CE and /OE
 * are both low. */
void test_socket_read_gating(void) {
    Spy chip;
    attach(&chip, BUS28, VPP_ON_OE, 28);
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
    attach(&chip, BUS28, VPP_ON_OE, 28);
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
    attach(&chip, BUS2764, VPP_ON_PIN_1, 28);
    TEST_ASSERT_TRUE(pins_now().we_low);
    latch(MOST_SIGNIFICANT_BYTE, 0x40); /* line 14 */
    TEST_ASSERT_FALSE(pins_now().we_low);
}

/* A /CE pulse with /OE high and /WE high is a strobe with we_low false; one
 * with /OE low is a read cycle. */
void test_socket_strobe(void) {
    Spy chip;
    attach(&chip, BUS28, VPP_ON_OE, 28);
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
    attach(&chip, BUS2764, VPP_ON_PIN_1, 28); /* /PGM (line 14) is low */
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
    attach(&chip, BUS2764, VPP_ON_PIN_1, 28);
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
    attach(&chip, BUS2764, VPP_ON_PIN_1, 28);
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
    attach(&chip, BUS2764, VPP_ON_PIN_1, 28);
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
    attach(&chip, BUS28, VPP_ON_OE, 28);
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
    p.vpp_mv = 0;
    TEST_ASSERT_TRUE(chip.outputs_enabled(p));
    p.vpp_mv = 12750;
    TEST_ASSERT_FALSE(chip.outputs_enabled(p));
    p.vpp_mv = 0;
    p.ce_low = false;
    TEST_ASSERT_FALSE(chip.outputs_enabled(p));
}

/* M27C512.pdf p.8 2.8: the verify needs G at VIL. A read with the /OE signal
 * low while VPE is on G/VPP gets a floating bus, and the model records
 * verify_g through Chip::floating_read. */
void test_socket_floating_read_reaches_the_model(void) {
    Eprom27 chip(m27c512());
    attach(&chip, BUS28, VPP_ON_OE, 28);
    set_rail_mv(12750);
    latch(CONTROL_REGISTER, kQ2VpeOe | kQ7RegOn);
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
    attach(&chip, BUS2764, VPP_ON_PIN_1, 28); /* line 13 is no pin of the 2764 */
    const uint32_t address = pins_now().address;
    rurp_write_data_buffer(0x20);
    const size_t n = chip.seen.size();
    latch(MOST_SIGNIFICANT_BYTE, 0x20); /* the bus holds 20h: only the latch changes */
    TEST_ASSERT_EQUAL(n + 1, chip.seen.size());
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << 13, chip.seen.back().lines & ((uint32_t)1 << 13));
    TEST_ASSERT_EQUAL_HEX32(address, chip.seen.back().address);
    TEST_ASSERT_EQUAL_HEX32(pins_now().lines, chip.seen.back().lines);
}

/* src/eprom_operations.cpp eprom_erase(): no FLAG_CAN_ERASE, no erase. */
void test_run_erase_without_the_flag_is_refused(void) {
    Spy chip;
    attach(&chip, BUS28, VPP_ON_OE, 28);
    firestarter_handle_t h = make_handle(PROTO_EPROM_28PIN, CMD_ERASE, 28, 0x10000, BUS28, DB_FLAGS_NONE);
    uint8_t rc = run(&h, 0, nullptr, 0);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_ERROR, rc);
    TEST_ASSERT_TRUE(sent(MSG_ERR_NOT_SUPPORTED));
    TEST_ASSERT_EQUAL(0, chip.strobes);
}

/* With FLAG_CAN_ERASE the erase passes the gate. */
void test_run_erase_with_the_flag_passes_the_gate(void) {
    Spy chip;
    attach(&chip, BUS28, VPP_ON_OE, 28);
    firestarter_handle_t h = make_handle(PROTO_EPROM_28PIN, CMD_ERASE, 28, 0x10000, BUS28, DB_FLAGS_ERASABLE);
    run(&h, 0, nullptr, 0);
    TEST_ASSERT_FALSE(sent(MSG_ERR_NOT_SUPPORTED));
}

/* src/eprom_operations.cpp eprom_check_chip_id(): chip_id 0 is refused. */
void test_run_check_chip_id_without_an_id_is_refused(void) {
    Spy chip;
    attach(&chip, BUS28, VPP_ON_OE, 28);
    firestarter_handle_t h = make_handle(PROTO_EPROM_28PIN, CMD_CHECK_CHIP_ID, 28, 0x10000, BUS28, DB_FLAGS_NONE);
    h.chip_id = 0;
    run(&h, 0, nullptr, 0);
    TEST_ASSERT_TRUE(sent(MSG_ERR_NO_CHIP_ID));
    TEST_ASSERT_EQUAL(0, chip.reads);
}

/* Rev 2.x (KiCad rev2, rev21, rev23): P30 (socket pin 30, VCC of a 28-pin
 * part) is +5 V while A17 (line 20) is high, P28 (socket pin 28, VCC of a
 * 24-pin part) while A13 (line 13) is high. Else a 4k7 pulls each to 0 V. A
 * 32-pin part has VCC on socket pin 32, the +5 V rail. */
void test_socket_vcc_switched_on_rev2(void) {
    Spy chip;
    attach(&chip, BUS28, VPP_ON_OE, 28, SHIELD_REV_2_2);
    TEST_ASSERT_EQUAL_UINT16(0, pins_now().vcc_mv);
    TEST_ASSERT_FALSE(chip.vcc_on);
    elapse_us(100);
    latch(CONTROL_REGISTER, kQ4A17);
    TEST_ASSERT_EQUAL_UINT16(5000, pins_now().vcc_mv);
    /* The socket tells the model when VCC rises: Chip::powered_for() counts
     * from that time (the power-up times of a model). */
    TEST_ASSERT_TRUE(chip.vcc_on);
    TEST_ASSERT_TRUE(chip.powered_for(now_us()) < 100);
    latch(MOST_SIGNIFICANT_BYTE, 0x20); /* line 13: P28, not a VCC pin of a 28-pin part */
    latch(CONTROL_REGISTER, 0);
    TEST_ASSERT_EQUAL_UINT16(0, pins_now().vcc_mv);
    TEST_ASSERT_FALSE(chip.vcc_on);

    attach(&chip, BUS_24PIN, VPP_ON_OE, 24, SHIELD_REV_2_2);
    latch(CONTROL_REGISTER, kQ4A17);
    TEST_ASSERT_EQUAL_UINT16(0, pins_now().vcc_mv);
    latch(MOST_SIGNIFICANT_BYTE, 0x20); /* line 13 */
    TEST_ASSERT_EQUAL_UINT16(5000, pins_now().vcc_mv);

    attach(&chip, BUS32, VPP_ON_PIN_1, 32, SHIELD_REV_2_2);
    TEST_ASSERT_EQUAL_UINT16(5000, pins_now().vcc_mv);
}

/* Rev 0/1: JP1 (24-pin) and JP2 (28-pin) at "VCC" give the +5 V rail
 * (jumper rules, "0 & 1"). No latch bit switches VCC. */
void test_socket_vcc_fixed_on_rev1(void) {
    Spy chip;
    attach(&chip, BUS28, VPP_ON_OE, 28, SHIELD_REV_1);
    TEST_ASSERT_EQUAL_UINT16(5000, pins_now().vcc_mv);
    attach(&chip, BUS_24PIN, VPP_ON_OE, 24, SHIELD_REV_1);
    TEST_ASSERT_EQUAL_UINT16(5000, pins_now().vcc_mv);
}

/* A part with VCC at 0 V does not drive D0..D7 and takes no write. /CE low
 * then breaks the rule "vcc_off" (FIRMWARE): the firmware switches the VCC of
 * a 28-pin part with A17. */
void test_socket_vcc_off_access(void) {
    Spy chip;
    attach(&chip, BUS28, VPP_ON_OE, 28, SHIELD_REV_2_2);
    rurp_set_control_pin(OUTPUT_ENABLE, 0);
    TEST_ASSERT_FALSE(chip.has("vcc_off"));
    rurp_set_control_pin(CHIP_ENABLE, 0);
    TEST_ASSERT_TRUE(chip.has("vcc_off"));
    TEST_ASSERT_EQUAL_HEX8(0xFF, rurp_read_data_buffer());
    TEST_ASSERT_EQUAL(0, chip.reads);

    Spy powered;
    attach(&powered, BUS28, VPP_ON_OE, 28, SHIELD_REV_2_2);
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
    attach(&chip, BUS28, VPP_ON_OE, 28, SHIELD_REV_2_2);
    set_rail_mv(12000);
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
    attach(&chip, BUS32, VPP_ON_PIN_1, 32, SHIELD_REV_1);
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

/* Rev 0/1, JP3 at "32pin": Q8 puts VPE on socket pin 1. With P1 off, pin 1
 * follows A18 (Q5) through D33. */
void test_socket_rev1_jp3_32pin(void) {
    Spy chip;
    attach(&chip, BUS32, VPP_ON_PIN_1, 32, SHIELD_REV_1);
    set_rail_mv(12750);
    latch(CONTROL_REGISTER, 0x20);
    TEST_ASSERT_EQUAL_UINT16(kLogicHighMv, pins_now().vpp_mv);
    latch(CONTROL_REGISTER, 0);
    TEST_ASSERT_EQUAL_UINT16(0, pins_now().vpp_mv);
    latch(CONTROL_REGISTER, kQ3P1Vpp | kQ7RegOn);
    TEST_ASSERT_EQUAL_UINT16(12750, pins_now().vpp_mv);
    TEST_ASSERT_TRUE(vpp_on());
    TEST_ASSERT_FALSE(chip.has("stray_hv"));
}

/* Rev 0/1, JP3 at "28pin": Q8 puts VPE on socket pin 3 (chip pin 1). With P1
 * off, pin 1 follows A15 (line 15) through D11. */
void test_socket_rev1_jp3_28pin(void) {
    Spy chip;
    attach(&chip, BUS2764, VPP_ON_PIN_1, 28, SHIELD_REV_1);
    set_rail_mv(12500);
    latch(MOST_SIGNIFICANT_BYTE, 0x80);
    TEST_ASSERT_EQUAL_UINT16(kLogicHighMv, pins_now().vpp_mv);
    latch(CONTROL_REGISTER, kQ3P1Vpp | kQ7RegOn);
    TEST_ASSERT_EQUAL_UINT16(12500, pins_now().vpp_mv);
    TEST_ASSERT_FALSE(chip.has("stray_hv"));
}

/* Rev 0/1, JP3 with no jumper: Q8 reaches no pin, and D33 is on A18, not on
 * P1. So P1 on with A18 on socket pin 1 is no high voltage on a pin of the
 * part (on Rev 2.x it is: test_socket_stray_high_voltage). */
void test_socket_rev1_no_jp3_is_not_stray(void) {
    Spy chip;
    attach(&chip, BUS32_A18, NO_VPP, 32, SHIELD_REV_1);
    set_rail_mv(12750);
    latch(CONTROL_REGISTER, kQ3P1Vpp | kQ7RegOn);
    TEST_ASSERT_FALSE(chip.has("stray_hv"));
    TEST_ASSERT_EQUAL_HEX32(0, pins_now().address);
}

/* Rev 0/1 has no JP5: A19 on socket pin 1 is Q5 through D33, with no cut. */
void test_socket_rev1_a19_on_pin_1(void) {
    Spy chip;
    attach(&chip, BUS32_A19, VPP_ON_OE, 32, SHIELD_REV_1);
    latch(CONTROL_REGISTER, 0x20);
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << 19, pins_now().address);
}

/* The Rev 2.x pin-1 node of a 32-pin part: bus line 21 is the P1 switch bit,
 * so the VPP pin is VPE or 0 V and never a logic high. On Rev 0/1 line 21 is
 * A18 (Q5, through D33), and a 28-pin part with VPP on pin 1 (socket pin 3,
 * line 15) has a logic high on both revisions. */
void test_socket_vpp_pin_without_logic_high(void) {
    Spy chip;
    attach(&chip, BUS32, VPP_ON_PIN_1, 32, SHIELD_REV_2_2);
    TEST_ASSERT_TRUE(chip.vpp_pin_has_no_logic_high);
    latch(CONTROL_REGISTER, kQ3P1Vpp | kQ7RegOn);
    set_rail_mv(12000);
    TEST_ASSERT_EQUAL_UINT16(12000, pins_now().vpp_mv);
    latch(CONTROL_REGISTER, 0);
    TEST_ASSERT_EQUAL_UINT16(0, pins_now().vpp_mv);
    attach(&chip, BUS32, VPP_ON_PIN_1, 32, SHIELD_REV_1);
    TEST_ASSERT_FALSE(chip.vpp_pin_has_no_logic_high);
    latch(CONTROL_REGISTER, 0x20); /* Q5: A18 high */
    TEST_ASSERT_EQUAL_UINT16(5000, pins_now().vpp_mv);
    attach(&chip, BUS2764, VPP_ON_PIN_1, 28, SHIELD_REV_2_2);
    TEST_ASSERT_FALSE(chip.vpp_pin_has_no_logic_high);
    attach(&chip, BUS32, VPP_ON_OE, 32, SHIELD_REV_2_2);
    TEST_ASSERT_FALSE(chip.vpp_pin_has_no_logic_high);
}

void test_socket_hv_at_end(void) {
    Spy chip;
    attach(&chip, BUS28, VPP_ON_OE, 28);
    latch(CONTROL_REGISTER, kQ7RegOn);
    record_end_state();
    TEST_ASSERT_TRUE(hv_on_at_end());
    latch(CONTROL_REGISTER, 0);
    record_end_state();
    TEST_ASSERT_FALSE(hv_on_at_end());
}

/* ds::run() sets the rail from the handle and calls Chip::finish() once. */
void test_run_sets_the_rail_and_calls_finish(void) {
    Spy chip;
    attach(&chip, BUS28, VPP_ON_OE, 28);
    firestarter_handle_t h = make_handle(PROTO_EPROM_28PIN, CMD_READ, 28, 0x10000, BUS28, DB_FLAGS_NONE);
    h.vpp_mv = 13000;
    run(&h, 0, nullptr, 0);
    TEST_ASSERT_EQUAL(1, chip.finishes);
    latch(CONTROL_REGISTER, kQ7RegOn);
    TEST_ASSERT_EQUAL_UINT16(13000, vpe_mv());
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

void run_socket_tests(void) {
    RUN_TEST(test_socket_address_lines_from_the_control_latch);
    RUN_TEST(test_socket_a18_closes_the_pin_1_vpp_switch);
    RUN_TEST(test_socket_vpe_on_the_oe_pin);
    RUN_TEST(test_socket_vpe_follows_the_regulator);
    RUN_TEST(test_socket_pin_1_follows_the_vpp_latch_line_when_the_switch_is_open);
    RUN_TEST(test_socket_a9_route);
    RUN_TEST(test_socket_stray_high_voltage);
    RUN_TEST(test_socket_pin_1_node_on_an_empty_socket_pin_is_not_stray);
    RUN_TEST(test_socket_jp5_cut_when_pin_1_carries_a19);
    RUN_TEST(test_socket_a9_not_allowed_is_stray);
    RUN_TEST(test_socket_route_at_the_idle_rail_is_not_stray);
    RUN_TEST(test_socket_oe_route_allowed_by_the_part);
    RUN_TEST(test_socket_eprom_parts_allow_a9_from_the_datasheet);
    RUN_TEST(test_socket_attach_resets_the_rail);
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
    RUN_TEST(test_run_erase_without_the_flag_is_refused);
    RUN_TEST(test_run_erase_with_the_flag_passes_the_gate);
    RUN_TEST(test_run_check_chip_id_without_an_id_is_refused);
    RUN_TEST(test_socket_vcc_switched_on_rev2);
    RUN_TEST(test_socket_vcc_fixed_on_rev1);
    RUN_TEST(test_socket_vcc_off_access);
    RUN_TEST(test_socket_vcc_off_high_voltage);
    RUN_TEST(test_socket_rev1_address_lines);
    RUN_TEST(test_socket_rev1_jp3_32pin);
    RUN_TEST(test_socket_rev1_jp3_28pin);
    RUN_TEST(test_socket_rev1_no_jp3_is_not_stray);
    RUN_TEST(test_socket_rev1_a19_on_pin_1);
    RUN_TEST(test_socket_vpp_pin_without_logic_high);
    RUN_TEST(test_socket_hv_at_end);
    RUN_TEST(test_run_sets_the_rail_and_calls_finish);
    RUN_TEST(test_socket_rule_records_a_key_once);
    RUN_TEST(test_socket_violation_categories);
}
