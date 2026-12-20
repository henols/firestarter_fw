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

#include "../_shared/ds_harness.h"
#include "../_shared/ds_models/sram_parts.h"

using namespace ds;

/* DIP28_6264 as the host sends it: A0-A12 on bus lines 0-12, /WE (pin 27) on
 * line 14, line 13 held high. HM6264A.pdf p. 2: pin 26 is CS2, which must be
 * high to select the part (p. 3 Truth Table). */
static const bus_config_t BUS_6264 = pin_map({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, 14, 0xFF, (uint32_t)1 << 13);

/* The HM6264A spec (sram_parts.h) with CS2 (pin 26) on bus line 13 of
 * BUS_6264. */
static const SramSpec HM6264A = [] {
    SramSpec e = hm6264a();
    e.cs2_line = 13;
    return e;
}();

/* FM16W08.pdf p.3: pin 26 is NC, the other pins are the 6264 pins. */
static const SramSpec& FM16W08 = fm16w08();

/* The bytes of every MSG_DATA_CHUNK frame of a CMD_READ, in order. */
static std::vector<uint8_t> read_back() {
    std::vector<uint8_t> ids = sent_ids();
    std::vector<std::vector<uint8_t>> params;
    captured_frame_params(&params);
    std::vector<uint8_t> out;
    for (size_t i = 0; i < ids.size() && i < params.size(); i++) {
        if (ids[i] == MSG_DATA_CHUNK) {
            out.insert(out.end(), params[i].begin(), params[i].end());
        }
    }
    return out;
}

/* A CMD_READ of len bytes from start returns pattern(). */
static void assert_reads_back(Sram& chip, uint32_t start, uint32_t len, const char* message) {
    captured_frames.clear();
    firestarter_handle_t r = make_handle(PROTO_SRAM_28PIN, CMD_READ, 28, (uint32_t)chip.cells.size(), BUS_6264,
                                         DB_FLAGS_NONE);
    uint8_t rc = run(&r, start, nullptr, 0);
    DS_ASSERT_OK(rc);
    const std::vector<uint8_t> data = read_back();
    TEST_ASSERT_TRUE_MESSAGE(data.size() >= len, ids_text().c_str());
    for (uint32_t i = 0; i < len; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), data[i], message);
    }
}

void setUp(void) {
    install_fakes();
}

void tearDown(void) {}

/* Attaches the part and gives the command as the host sends it. */
static firestarter_handle_t command(Sram& chip, uint8_t cmd) {
    attach(&chip, BUS_6264, NO_VPP);
    return make_handle(PROTO_SRAM_28PIN, cmd, 28, (uint32_t)chip.cells.size(), BUS_6264, DB_FLAGS_NONE);
}

/* HM6264A.pdf p. 3 Truth Table: WE L, CS1 L, CS2 H writes; WE H, CS1 L,
 * CS2 H, OE L reads. The data written must read back. */
void test_hm6264a_write_then_read(void) {
    Sram chip(HM6264A);
    firestarter_handle_t w = command(chip, CMD_WRITE);
    uint8_t rc = write_pattern(&w, 0, 0x2000);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    for (uint32_t i = 0; i < 0x2000; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), chip.at(i), "HM6264A.pdf p.3: the write must store the byte");
    }
    uint32_t writes = chip.writes;
    assert_reads_back(chip, 0, 0x2000, "HM6264A.pdf p.3: the read must return the written byte");
    DS_ASSERT_NO_VIOLATIONS(chip);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(writes, chip.writes, "HM6264A.pdf p.3: a read must keep WE high");
}

/* March C- on a good HM6264A: every element passes. */
void test_hm6264a_ram_test_passes_on_a_good_part(void) {
    Sram chip(HM6264A);
    firestarter_handle_t h = command(chip, CMD_RAM_TEST);
    uint8_t rc = run_until_done(&h);
    DS_ASSERT_OK(rc);
    TEST_ASSERT_FALSE_MESSAGE(sent(MSG_ERR_RAM_TEST), ids_text().c_str());
}

/* A bit stuck at 0 in one byte: March C- must report that address. */
void test_hm6264a_ram_test_finds_a_stuck_bit(void) {
    Sram chip(HM6264A);
    chip.stuck_address = 0x1234;
    chip.stuck_mask = 0x08;
    chip.stuck_value = 0x00;
    firestarter_handle_t h = command(chip, CMD_RAM_TEST);
    uint8_t rc = run_until_done(&h);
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
    Sram chip(HM6264A);
    chip.open_address_bit = 0x20;
    firestarter_handle_t h = command(chip, CMD_RAM_TEST);
    uint8_t rc = run_until_done(&h);
    TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, "an open address line must fail the RAM test");
    TEST_ASSERT_TRUE_MESSAGE(sent(MSG_ERR_RAM_TEST), ids_text().c_str());
}

/* FM16W08.pdf p. 4 "Memory Operation" and p. 13 Functional Truth Table: the
 * address is latched on the falling edge of CE, and each access needs its
 * own CE cycle. The data written must read back. Same pinout as the 6264. */
void test_fm16w08_write_then_read(void) {
    Sram chip(FM16W08);
    firestarter_handle_t w = command(chip, CMD_WRITE);
    uint8_t rc = write_pattern(&w, 0x1E00, 512);
    DS_ASSERT_OK(rc);
    DS_ASSERT_NO_VIOLATIONS(chip);
    for (uint32_t i = 0; i < 512; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), chip.at(0x1E00 + i), "FM16W08.pdf p.4: the write must store the byte");
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(512, chip.writes, "FM16W08.pdf p.13: one CE cycle per write");
    assert_reads_back(chip, 0x1E00, 512, "FM16W08.pdf p.4: the read must return the written byte");
    DS_ASSERT_NO_VIOLATIONS(chip);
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
