/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The level of a VPP-on-P1 bus line while the chip is read.
 *
 * A 2764/27128 (28-pin, VPP on pin 1 = bus line 15) and a 2716 (24-pin, VPP
 * on pin 21 = bus line 11) need VPP at VCC in read mode. Both lines are
 * shift-register logic outputs, so mem_util_remap_address_bus() can drive
 * them high for a read.
 *
 * A 32-pin VPP-on-P1 part uses bus line 21, which lands in the control
 * register as CTRL_ADDRESS_LINE_18. On Rev 0/1 that is the A18 latch bit, a
 * logic level, so a read drives it high. On Rev 2.x
 * rurp_map_ctrl_reg_for_hardware_revision() maps it onto the pin-1 VPP
 * switch, so driving it high switches VPE onto pin 1. With the
 * regulator off VPE idles at about 4.8 V, so a plain read turns the switch
 * on, after VPE has had RURP_VPE_DISCHARGE_MS to discharge. A read with the
 * regulator on (the chip-ID read, the write path) does not drive line 21 high.
 * In the write path only the program route switches VPP onto pin 1, so every
 * read of a write runs with the route up.
 *
 * test_val_eprom checks the remap output. This suite checks the PHYSICAL
 * control byte that the board latches while the chip is read.
 */

#include <Arduino.h>
#include <ArduinoFake.h>
#include <unity.h>

extern "C" {
#include "memory.h"
#include "eprom.h"
#include "memory_utils.h"
}
#include "firestarter.h"
#include "rurp_pinout.h"
#include "rurp_shield.h"

using namespace fakeit;

extern "C" void reset_register_cache(uint8_t lsb, uint8_t msb, rurp_register_t ctrl);
extern "C" void clear_read_snapshots();
extern "C" int read_snapshot_count();
extern "C" uint8_t read_snapshot_msb(int i);
extern "C" rurp_register_t read_snapshot_ctrl_logical(int i);
extern "C" uint8_t read_snapshot_ctrl_physical(int i);
extern "C" rurp_configuration_t* rurp_get_config();
extern "C" void set_regulator_off_ms(uint32_t ms);
extern "C" void set_read_data(int blank_reads, uint8_t value);

void setUp(void) {
    ArduinoFakeReset();
    When(OverloadedMethod(ArduinoFake(Serial), write, size_t(uint8_t))).AlwaysReturn(1);
    When(OverloadedMethod(ArduinoFake(Serial), write, size_t(const uint8_t*, size_t))).AlwaysReturn(1);
    When(Method(ArduinoFake(Serial), flush)).AlwaysReturn();
    When(Method(ArduinoFake(), delay)).AlwaysReturn();
    When(Method(ArduinoFake(), delayMicroseconds)).AlwaysReturn();
    When(Method(ArduinoFake(), millis)).AlwaysReturn(0);
    rurp_get_config()->hardware_revision = REVISION_2_0;
    reset_register_cache(0, 0, 0);
    set_regulator_off_ms(0);
    clear_read_snapshots();
}

void tearDown(void) {
    rurp_get_config()->hardware_revision = 0;
}

/* A bus config with no per-line remap: address_lines[0] == 0xFF keeps the
 * address bits where they are, so only the VPP line moves. */
static firestarter_handle_t make_handle(uint32_t protocol, uint8_t pins, uint8_t vpp_line,
                                        uint32_t mem_size, uint8_t cmd) {
    firestarter_handle_t h = {};
    h.protocol = protocol;
    h.pins = pins;
    h.mem_size = mem_size;
    h.cmd = cmd;
    h.response_code = RESPONSE_CODE_OK;
    h.ctrl_flags = FLAG_SKIP_ERASE;
    memset(h.bus_config.address_lines, 0xFF, sizeof(h.bus_config.address_lines));
    h.bus_config.address_mask = mem_size - 1;
    h.bus_config.matching_lines = 0;
    h.bus_config.rw_line = 0xFF;
    h.bus_config.vpp_line = vpp_line;
    h.bus_config.static_high_mask = 0;
    configure_memory(&h);
    reset_register_cache(0, 0, 0);
    clear_read_snapshots();
    return h;
}

/* ─── Rev 2 board: the physical bus while the chip is read ───────────────── */

static void assert_p1_switch_off_on_every_read(const char* msg) {
    TEST_ASSERT_TRUE_MESSAGE(read_snapshot_count() > 0, "no data read was observed");
    for (int i = 0; i < read_snapshot_count(); i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(0, read_snapshot_ctrl_physical(i) & CTRL_VPP_P1_ENABLE_REV2, msg);
    }
}

/* eprom_get_chip_id() turns the regulator on (without the drop resistor) and
 * then reads. The pin-1 VPP switch must stay off for those reads. */
void test_rev2_32pin_chip_id_read_keeps_p1_vpp_switch_off(void) {
    firestarter_handle_t h = make_handle(0x08, 32, VPP_P1_32_DIP, 0x20000, CMD_CHECK_CHIP_ID);
    h.firestarter_operation_main(&h);
    for (int i = 0; i < read_snapshot_count(); i++) {
        TEST_ASSERT_TRUE_MESSAGE(read_snapshot_ctrl_logical(i) & CTRL_VPP_REGULATOR_ENABLE,
                                 "precondition: the regulator is on during the chip-ID read");
    }
    assert_p1_switch_off_on_every_read("the regulated rail is switched onto pin 1 during the chip-ID read");
}

/* A plain read switches the idle VPE rail onto pin 1, so the pin is at VCC
 * level, and the regulator stays off for every read. */
void test_rev2_32pin_plain_read_holds_pin1_at_idle_vpe(void) {
    firestarter_handle_t h = make_handle(0x08, 32, VPP_P1_32_DIP, 0x20000, CMD_READ);
    h.address = 0;
    h.data_size = 16;
    h.mem_size = 16;
    h.firestarter_operation_main(&h);
    TEST_ASSERT_TRUE_MESSAGE(read_snapshot_count() > 0, "no data read was observed");
    for (int i = 0; i < read_snapshot_count(); i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(CTRL_VPP_P1_ENABLE_REV2, read_snapshot_ctrl_physical(i) & CTRL_VPP_P1_ENABLE_REV2,
                                       "pin 1 is low during a plain read");
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(0, read_snapshot_ctrl_physical(i) & CTRL_VPP_REGULATOR_ENABLE_REV2,
                                       "the regulator is on while VPE is switched onto pin 1");
    }
}

/* The scan and per-pulse verify reads of a write run with the regulator on.
 * The read-high level of line 21 never switches the regulated rail onto pin 1,
 * so only the program route can put pin 1 above 0 V. These reads therefore run
 * with the route up (Program Verify row): the scan before the first pulse and
 * each per-pulse verify read. */
static void assert_rev2_32pin_read_has_route_up(int i) {
    rurp_register_t logical = read_snapshot_ctrl_logical(i);
    TEST_ASSERT_TRUE_MESSAGE(logical & CTRL_VPP_REGULATOR_ENABLE,
                             "precondition: the regulator is on during the write-path read");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0, logical & CTRL_ADDRESS_LINE_18,
                                   "a write-path read drives line 21 high with the regulator on");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(CTRL_VPP_P1_ENABLE, logical & CTRL_VPP_P1_ENABLE,
                                   "a write-path read runs without the program route");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(CTRL_VPP_P1_ENABLE_REV2, read_snapshot_ctrl_physical(i) & CTRL_VPP_P1_ENABLE_REV2,
                                   "a write-path read has pin 1 at 0 V");
}

/* The final verify pass compares at VPP = VCC level. All high voltage is off
 * and the read-high level of line 21 puts the idle VPE rail on pin 1, as in a
 * plain read. */
static void assert_rev2_32pin_read_at_idle_vpe(int i) {
    rurp_register_t logical = read_snapshot_ctrl_logical(i);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0, logical & (EPROM_HV_ALL_OFF_MASK | CTRL_VPP_P1_ENABLE),
                                   "the final verify reads with high voltage on");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(CTRL_VPP_P1_ENABLE_REV2, read_snapshot_ctrl_physical(i) & CTRL_VPP_P1_ENABLE_REV2,
                                   "the final verify reads with pin 1 at 0 V");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0, read_snapshot_ctrl_physical(i) & CTRL_VPP_REGULATOR_ENABLE_REV2,
                                   "the regulator is on while VPE is switched onto pin 1");
}

/* Runs the write. The first `route_up_reads` reads need the route up, the
 * next `final_reads` reads are the final verify pass. The route is down when
 * the write returns. */
static void assert_rev2_32pin_write_reads(firestarter_handle_t* h, int route_up_reads, int final_reads) {
    h->firestarter_operation_main(h);
    TEST_ASSERT_EQUAL_INT_MESSAGE(route_up_reads + final_reads, read_snapshot_count(),
                                  "the write made an unexpected number of data reads");
    for (int i = 0; i < route_up_reads; i++) {
        assert_rev2_32pin_read_has_route_up(i);
    }
    for (int i = route_up_reads; i < route_up_reads + final_reads; i++) {
        assert_rev2_32pin_read_at_idle_vpe(i);
    }
    TEST_ASSERT_EQUAL_HEX32_MESSAGE(0, rurp_read_from_register(CONTROL_REGISTER) & CTRL_VPP_P1_ENABLE,
                                    "the program route is still on pin 1 after the write");
}

/* The stub data never matches, so the write ends on the pulse budget: a scan
 * of 4 reads, then one verify read per pulse of byte 0. No final verify. */
void test_rev2_32pin_write_reads_run_with_the_program_route_up(void) {
    firestarter_handle_t h = make_handle(0x08, 32, VPP_P1_32_DIP, 0x20000, CMD_WRITE);
    h.address = 0;
    h.data_size = 4;
    memset(h.data_buffer, 0x00, 4);
    h.firestarter_operation_main(&h);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, h.response_code, "precondition: the write ends on the budget");
    TEST_ASSERT_TRUE_MESSAGE(read_snapshot_count() >= 5, "fewer data reads than the write needs");
    for (int i = 0; i < read_snapshot_count(); i++) {
        assert_rev2_32pin_read_has_route_up(i);
    }
}

/* Scan (4 blank reads), one pulse, per-pulse verify (4 reads), then the final
 * verify pass (4 reads) after the VPE discharge time. */
void test_rev2_32pin_final_verify_reads_with_pin1_at_idle_vpe(void) {
    When(Method(ArduinoFake(), millis)).AlwaysReturn(1000);
    firestarter_handle_t h = make_handle(0x08, 32, VPP_P1_32_DIP, 0x20000, CMD_WRITE);
    h.address = 0;
    h.data_size = 4;
    memset(h.data_buffer, 0x00, 4);
    set_read_data(4, 0x00);
    assert_rev2_32pin_write_reads(&h, 8, 4);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    Verify(Method(ArduinoFake(), delay).Using(RURP_VPE_DISCHARGE_MS)).Once();
}

void test_rev2_32pin_skip_final_verify_drops_the_route_after_the_last_group(void) {
    firestarter_handle_t h = make_handle(0x08, 32, VPP_P1_32_DIP, 0x20000, CMD_WRITE);
    h.address = 0;
    h.data_size = 4;
    h.ctrl_flags |= FLAG_SKIP_FINAL_VERIFY;
    memset(h.data_buffer, 0x00, 4);
    set_read_data(4, 0x00);
    assert_rev2_32pin_write_reads(&h, 8, 0);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
}

/* A block that is already at target gets no pulse, but its scan still needs
 * pin 1 at a valid level. */
void test_rev2_32pin_programmed_block_reads_with_pin1_at_a_valid_level(void) {
    firestarter_handle_t h = make_handle(0x08, 32, VPP_P1_32_DIP, 0x20000, CMD_WRITE);
    h.address = 0;
    h.data_size = 4;
    memset(h.data_buffer, 0x00, 4);
    set_read_data(0, 0x00);
    assert_rev2_32pin_write_reads(&h, 4, 4);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
}

/* After a block with a final verify the regulator is off. The next block
 * asserts the route and settles again before its first read. */
void test_rev2_32pin_next_block_raises_the_route_again(void) {
    firestarter_handle_t h = make_handle(0x08, 32, VPP_P1_32_DIP, 0x20000, CMD_WRITE);
    h.address = 0;
    h.data_size = 4;
    memset(h.data_buffer, 0x00, 4);
    set_read_data(0, 0x00);
    h.firestarter_operation_main(&h);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    clear_read_snapshots();
    set_read_data(0, 0x00);
    h.address = 4;
    h.firestarter_operation_main(&h);
    TEST_ASSERT_EQUAL(RESPONSE_CODE_OK, h.response_code);
    TEST_ASSERT_EQUAL_INT(8, read_snapshot_count());
    for (int i = 0; i < 4; i++) {
        assert_rev2_32pin_read_has_route_up(i);
    }
    for (int i = 4; i < 8; i++) {
        assert_rev2_32pin_read_at_idle_vpe(i);
    }
    Verify(Method(ArduinoFake(), delay).Using(500)).Twice();
}

/* Where a read holds the VPP pin at VCC level by itself, the scan before the
 * first pulse reads with the route down. */
static void assert_write_scan_reads_with_route_down(uint32_t protocol, uint8_t pins, uint8_t vpp_line) {
    firestarter_handle_t h = make_handle(protocol, pins, vpp_line, 0x20000, CMD_WRITE);
    h.address = 0;
    h.data_size = 4;
    memset(h.data_buffer, 0x00, 4);
    h.firestarter_operation_main(&h);
    TEST_ASSERT_TRUE_MESSAGE(read_snapshot_count() > 4, "no per-pulse verify read was observed");
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(0, read_snapshot_ctrl_logical(i) & CTRL_VPP_P1_ENABLE,
                                       "the scan before the first pulse reads with the program route up");
    }
}

void test_rev2_28pin_write_scan_reads_with_the_route_down(void) {
    assert_write_scan_reads_with_route_down(0x07, 28, VPP_P1_28_DIP);
}

void test_rev1_32pin_write_scan_reads_with_the_route_down(void) {
    rurp_get_config()->hardware_revision = REVISION_1;
    assert_write_scan_reads_with_route_down(0x08, 32, VPP_P1_32_DIP);
}

/* ─── Rev 2 board: VPE discharges before a read switches it onto pin 1 ───── */

void test_regulator_switch_off_records_the_time(void) {
    When(Method(ArduinoFake(), millis)).AlwaysReturn(1234);
    rurp_write_to_register(CONTROL_REGISTER, CTRL_VPP_REGULATOR_ENABLE);
    rurp_write_to_register(CONTROL_REGISTER, 0);
    TEST_ASSERT_EQUAL_UINT32(1234, rurp_get_regulator_off_ms());
}

void test_rev2_32pin_read_soon_after_regulator_off_waits_for_discharge(void) {
    set_regulator_off_ms(1000);
    When(Method(ArduinoFake(), millis)).AlwaysReturn(1050);
    make_handle(0x08, 32, VPP_P1_32_DIP, 0x20000, CMD_READ);
    Verify(Method(ArduinoFake(), delay).Using(RURP_VPE_DISCHARGE_MS - 50)).Once();
}

void test_rev2_32pin_read_after_discharge_does_not_wait(void) {
    set_regulator_off_ms(1000);
    When(Method(ArduinoFake(), millis)).AlwaysReturn(1000 + RURP_VPE_DISCHARGE_MS);
    make_handle(0x08, 32, VPP_P1_32_DIP, 0x20000, CMD_READ);
    Verify(Method(ArduinoFake(), delay)).Never();
}

/* Only a read switches VPE onto pin 1, so only a read waits. */
void test_rev2_32pin_chip_id_does_not_wait_for_discharge(void) {
    set_regulator_off_ms(1000);
    When(Method(ArduinoFake(), millis)).AlwaysReturn(1000);
    make_handle(0x08, 32, VPP_P1_32_DIP, 0x20000, CMD_CHECK_CHIP_ID);
    Verify(Method(ArduinoFake(), delay)).Never();
}

/* Rev 1 holds pin 1 high through its own A18 bit, so a read never waits. */
void test_rev1_32pin_read_does_not_wait_for_discharge(void) {
    rurp_get_config()->hardware_revision = REVISION_1;
    set_regulator_off_ms(1000);
    When(Method(ArduinoFake(), millis)).AlwaysReturn(1000);
    make_handle(0x08, 32, VPP_P1_32_DIP, 0x20000, CMD_READ);
    Verify(Method(ArduinoFake(), delay)).Never();
}

/* 28-pin: pin 1 is at VCC (MSB bit 7 = bus line 15) for every read, and the
 * VPP switch stays off. */
void test_rev2_28pin_chip_id_read_holds_pin1_high_with_switch_off(void) {
    firestarter_handle_t h = make_handle(0x07, 28, VPP_P1_28_DIP, 0x2000, CMD_CHECK_CHIP_ID);
    h.firestarter_operation_main(&h);
    assert_p1_switch_off_on_every_read("the VPP switch is on during a 28-pin chip-ID read");
    for (int i = 0; i < read_snapshot_count(); i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x80, read_snapshot_msb(i) & 0x80, "pin 1 is low during the read");
    }
}

/* ─── Rev 1 board: A18 is its own latch bit ──────────────────────────────── */

/* On Rev 0/1, pin 1 gets the A18 latch bit through a diode, separate from the
 * VPP switch, so a read holds pin 1 high without switching VPP. */
void test_rev1_32pin_plain_read_holds_pin1_high_with_switch_off(void) {
    rurp_get_config()->hardware_revision = REVISION_1;
    firestarter_handle_t h = make_handle(0x08, 32, VPP_P1_32_DIP, 0x20000, CMD_READ);
    h.address = 0;
    h.data_size = 16;
    h.mem_size = 16;
    h.firestarter_operation_main(&h);
    TEST_ASSERT_TRUE_MESSAGE(read_snapshot_count() > 0, "no data read was observed");
    for (int i = 0; i < read_snapshot_count(); i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(CTRL_ADDRESS_LINE_18_REV1,
                                       read_snapshot_ctrl_physical(i) & CTRL_ADDRESS_LINE_18_REV1,
                                       "pin 1 (A18) is low during the read");
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(0, read_snapshot_ctrl_physical(i) & CTRL_VPP_P1_ENABLE_REV1,
                                       "the VPP switch is on during the read");
    }
}

/* ─── dev addr: the handle never went through configure_memory() ──────────── */

/* dt_set_address() remaps an address on a handle that the JSON parser filled
 * but configure_memory() never saw, so every handler pointer is NULL. */
static firestarter_handle_t make_unconfigured_handle(uint8_t pins, uint8_t vpp_line) {
    firestarter_handle_t h = {};
    h.pins = pins;
    memset(h.bus_config.address_lines, 0xFF, sizeof(h.bus_config.address_lines));
    h.bus_config.address_mask = 0x1FFF;
    h.bus_config.rw_line = 0xFF;
    h.bus_config.vpp_line = vpp_line;
    return h;
}

void test_unconfigured_read_remap_does_not_call_a_null_handler(void) {
    firestarter_handle_t h = make_unconfigured_handle(28, VPP_P1_28_DIP);
    TEST_ASSERT_NULL(h.firestarter_get_control_register);
    mem_util_remap_address_bus(&h, 0, READ_FLAG);
}

/* dt_set_address() sets the mask itself, so dev addr with OE holds pin 1 high
 * for the read until the P1 route is on. */
void test_unconfigured_read_holds_pin1_high_once_the_mask_is_set(void) {
    firestarter_handle_t h = make_unconfigured_handle(28, VPP_P1_28_DIP);
    mem_util_set_read_high_mask(&h);
    uint32_t pin1 = (uint32_t)1 << VPP_P1_28_DIP;
    TEST_ASSERT_EQUAL_HEX32(pin1, mem_util_remap_address_bus(&h, 0, READ_FLAG) & pin1);
    TEST_ASSERT_EQUAL_HEX32(0, mem_util_remap_address_bus(&h, 0, WRITE_FLAG) & pin1);
    reset_register_cache(0, 0, CTRL_VPP_P1_ENABLE);
    TEST_ASSERT_EQUAL_HEX32(0, mem_util_remap_address_bus(&h, 0, READ_FLAG) & pin1);
}

/* ─── The read-high mask, set once per command ───────────────────────────── */

static bus_config_t read_high_config_for(uint8_t pins, uint8_t vpp_line) {
    firestarter_handle_t h = make_unconfigured_handle(pins, vpp_line);
    mem_util_set_read_high_mask(&h);
    return h.bus_config;
}

void test_read_high_mask_holds_logic_level_p1_lines(void) {
    bus_config_t c = read_high_config_for(28, VPP_P1_28_DIP);
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << VPP_P1_28_DIP, c.read_high_mask);
    TEST_ASSERT_FALSE(c.read_high_needs_reg_off);
    c = read_high_config_for(24, VPP_P21_24_DIP);
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << VPP_P21_24_DIP, c.read_high_mask);
    TEST_ASSERT_FALSE(c.read_high_needs_reg_off);
    rurp_get_config()->hardware_revision = REVISION_1;
    c = read_high_config_for(32, VPP_P1_32_DIP);
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << VPP_P1_32_DIP, c.read_high_mask);
    TEST_ASSERT_FALSE(c.read_high_needs_reg_off);
}

void test_read_high_mask_on_the_rev2_p1_switch_needs_the_regulator_off(void) {
    bus_config_t c = read_high_config_for(32, VPP_P1_32_DIP);
    TEST_ASSERT_EQUAL_HEX32((uint32_t)1 << VPP_P1_32_DIP, c.read_high_mask);
    TEST_ASSERT_TRUE(c.read_high_needs_reg_off);
}

void test_read_high_mask_is_empty_where_the_line_is_not_p1(void) {
    TEST_ASSERT_EQUAL_HEX32(0, read_high_config_for(28, 0xFF).read_high_mask);
    TEST_ASSERT_EQUAL_HEX32(0, read_high_config_for(32, VPP_P1_28_DIP).read_high_mask);
}

/* dev addr: on Rev 2 the remap drives line 21 only while the regulator is off. */
void test_rev2_remap_holds_line21_low_while_the_regulator_is_on(void) {
    firestarter_handle_t h = make_unconfigured_handle(32, VPP_P1_32_DIP);
    mem_util_set_read_high_mask(&h);
    uint32_t line21 = (uint32_t)1 << VPP_P1_32_DIP;
    TEST_ASSERT_EQUAL_HEX32(line21, mem_util_remap_address_bus(&h, 0, READ_FLAG) & line21);
    reset_register_cache(0, 0, CTRL_VPP_REGULATOR_ENABLE);
    TEST_ASSERT_EQUAL_HEX32(0, mem_util_remap_address_bus(&h, 0, READ_FLAG) & line21);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();

    RUN_TEST(test_rev2_32pin_chip_id_read_keeps_p1_vpp_switch_off);
    RUN_TEST(test_rev2_32pin_plain_read_holds_pin1_at_idle_vpe);
    RUN_TEST(test_rev2_32pin_write_reads_run_with_the_program_route_up);
    RUN_TEST(test_rev2_32pin_final_verify_reads_with_pin1_at_idle_vpe);
    RUN_TEST(test_rev2_32pin_skip_final_verify_drops_the_route_after_the_last_group);
    RUN_TEST(test_rev2_32pin_programmed_block_reads_with_pin1_at_a_valid_level);
    RUN_TEST(test_rev2_32pin_next_block_raises_the_route_again);
    RUN_TEST(test_rev2_28pin_write_scan_reads_with_the_route_down);
    RUN_TEST(test_rev1_32pin_write_scan_reads_with_the_route_down);
    RUN_TEST(test_rev2_28pin_chip_id_read_holds_pin1_high_with_switch_off);
    RUN_TEST(test_rev1_32pin_plain_read_holds_pin1_high_with_switch_off);

    RUN_TEST(test_regulator_switch_off_records_the_time);
    RUN_TEST(test_rev2_32pin_read_soon_after_regulator_off_waits_for_discharge);
    RUN_TEST(test_rev2_32pin_read_after_discharge_does_not_wait);
    RUN_TEST(test_rev2_32pin_chip_id_does_not_wait_for_discharge);
    RUN_TEST(test_rev1_32pin_read_does_not_wait_for_discharge);

    RUN_TEST(test_unconfigured_read_remap_does_not_call_a_null_handler);
    RUN_TEST(test_unconfigured_read_holds_pin1_high_once_the_mask_is_set);
    RUN_TEST(test_read_high_mask_holds_logic_level_p1_lines);
    RUN_TEST(test_read_high_mask_on_the_rev2_p1_switch_needs_the_regulator_off);
    RUN_TEST(test_read_high_mask_is_empty_where_the_line_is_not_p1);
    RUN_TEST(test_rev2_remap_holds_line21_low_while_the_regulator_is_on);

    return UNITY_END();
}
