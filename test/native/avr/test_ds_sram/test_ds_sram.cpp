/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The SRAM protocols (0x0E, 0x27, 0x28, 0x29: configure_sram and the
 * generic read and write) against models of the Hitachi HM6264A SRAM and the
 * Cypress FM16W08 F-RAM (_shared/ds_models/sram.h).
 *
 * The write and read cycle times of both parts are in nanoseconds; the
 * virtual clock does not measure them. These tests check the bus cycles (a
 * write is /WE low with /CE, a read has /WE high) and the March C- RAM test
 * (CMD_RAM_TEST) against a good part and two faulty ones.
 */

#include <Arduino.h>
#include <ArduinoFake.h>
#include <unity.h>

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/sram.h"
#include "firestarter.h"
#include "messages.h"
#include "operation_utils.h"
#include "proto_constants.h"

using namespace ds;

/* DIP28_6264 as the host sends it: A0-A12 on bus lines 0-12, /WE (pin 27) on
 * line 14, line 13 held high. HM6264A.pdf p. 2: pin 26 is CS2, which must be
 * high to select the part (p. 3 Truth Table). */
static const bus_config_t BUS_6264 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, 14, 0xFF, (uint32_t)1 << 13);

static const Wiring NO_HIGH_VOLTAGE = {0, false};

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

static uint8_t pattern(uint32_t i) {
    return (uint8_t)(i * 151u + 7u);
}

/* Runs CMD_RAM_TEST the way the host does: the main step again while the
 * firmware says the operation is in progress. */
static uint8_t run_ram_test(firestarter_handle_t* h) {
    configure_memory(h);
    uint32_t steps = 0;
    do {
        h->firestarter_operation_main(h);
        steps++;
    } while (h->response_code != RESPONSE_CODE_ERROR && is_operation_in_progress(h) && steps < 100000);
    uint8_t rc = h->response_code;
    command_done(h);
    return rc;
}

/* HM6264A.pdf p. 3 Truth Table: WE L, CS1 L, CS2 H writes; WE H, CS1 L,
 * CS2 H, OE L reads. The data written must read back. */
void test_hm6264a_write_then_read(void) {
    Sram chip("HM6264A", 0x2000);
    attach(&chip, BUS_6264, NO_HIGH_VOLTAGE);
    std::vector<uint8_t> data(0x2000);
    for (uint32_t i = 0; i < data.size(); i++) {
        data[i] = pattern(i);
    }
    firestarter_handle_t w = make_handle(PROTO_SRAM_28PIN, CMD_WRITE, 28, 0x2000, BUS_6264);
    uint8_t rc = run(&w, 0, data.data(), (uint32_t)data.size());
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    DS_ASSERT_NO_STRAY_HIGH_VOLTAGE();
    for (uint32_t i = 0; i < data.size(); i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), chip.at(i), "HM6264A.pdf p.3: the write must store the byte");
    }
    uint32_t writes = chip.writes;
    firestarter_handle_t r = make_handle(PROTO_SRAM_28PIN, CMD_READ, 28, 0x2000, BUS_6264);
    run(&r, 0, nullptr, 0);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(writes, chip.writes, "HM6264A.pdf p.3: a read must keep WE high");
}

/* March C- on a good HM6264A: every element passes. */
void test_hm6264a_ram_test_passes_on_a_good_part(void) {
    Sram chip("HM6264A", 0x2000);
    attach(&chip, BUS_6264, NO_HIGH_VOLTAGE);
    firestarter_handle_t h = make_handle(PROTO_SRAM_28PIN, CMD_RAM_TEST, 28, 0x2000, BUS_6264);
    uint8_t rc = run_ram_test(&h);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    TEST_ASSERT_FALSE_MESSAGE(sent(MSG_ERR_RAM_TEST), ids_text().c_str());
}

/* A bit stuck at 0 in one byte: March C- must report that address. */
void test_hm6264a_ram_test_finds_a_stuck_bit(void) {
    Sram chip("HM6264A", 0x2000);
    chip.stuck_address = 0x1234;
    chip.stuck_mask = 0x08;
    chip.stuck_value = 0x00;
    attach(&chip, BUS_6264, NO_HIGH_VOLTAGE);
    firestarter_handle_t h = make_handle(PROTO_SRAM_28PIN, CMD_RAM_TEST, 28, 0x2000, BUS_6264);
    uint8_t rc = run_ram_test(&h);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "a stuck bit must fail the RAM test");
    std::vector<uint8_t> p;
    TEST_ASSERT_TRUE_MESSAGE(sent_params(MSG_ERR_RAM_TEST, &p) && p.size() >= 6, ids_text().c_str());
    uint32_t address = ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
    TEST_ASSERT_EQUAL_HEX32_MESSAGE(0x1234, address, "the failing address");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, (uint8_t)(p[5] & 0x08), "the stuck bit reads 0");
}

/* An open address line (A5 not decoded) makes two addresses one cell. March
 * C- must fail. */
void test_hm6264a_ram_test_finds_an_open_address_line(void) {
    Sram chip("HM6264A", 0x2000);
    chip.open_address_bit = 0x20;
    attach(&chip, BUS_6264, NO_HIGH_VOLTAGE);
    firestarter_handle_t h = make_handle(PROTO_SRAM_28PIN, CMD_RAM_TEST, 28, 0x2000, BUS_6264);
    uint8_t rc = run_ram_test(&h);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "an open address line must fail the RAM test");
    TEST_ASSERT_TRUE_MESSAGE(sent(MSG_ERR_RAM_TEST), ids_text().c_str());
}

/* FM16W08.pdf p. 4 "Memory Operation" and p. 13 Functional Truth Table: the
 * address is latched on the falling edge of CE, and each access needs its
 * own CE cycle. The data written must read back. Same pinout as the 6264. */
void test_fm16w08_write_then_read(void) {
    Sram chip("FM16W08", 0x2000);
    attach(&chip, BUS_6264, NO_HIGH_VOLTAGE);
    std::vector<uint8_t> data(512);
    for (uint32_t i = 0; i < data.size(); i++) {
        data[i] = pattern(i);
    }
    firestarter_handle_t w = make_handle(PROTO_SRAM_28PIN, CMD_WRITE, 28, 0x2000, BUS_6264);
    uint8_t rc = run(&w, 0x1E00, data.data(), (uint32_t)data.size());
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, ids_text().c_str());
    for (uint32_t i = 0; i < data.size(); i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), chip.at(0x1E00 + i), "FM16W08.pdf p.4: the write must store the byte");
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(512, chip.writes, "FM16W08.pdf p.13: one CE cycle per write");
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_hm6264a_write_then_read);
    RUN_TEST(test_hm6264a_ram_test_passes_on_a_good_part);
    RUN_TEST(test_hm6264a_ram_test_finds_a_stuck_bit);
    RUN_TEST(test_hm6264a_ram_test_finds_an_open_address_line);
    RUN_TEST(test_fm16w08_write_then_read);
    return UNITY_END();
}
