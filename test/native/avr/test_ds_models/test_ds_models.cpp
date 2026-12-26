/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Self-tests of the datasheet test bench: the virtual socket
 * (_shared/ds_socket.inc, socket.cpp), the datasheet models
 * (_shared/ds_models/, one file per model) and the suite runner
 * (harness.cpp). A firmware suite (test_ds_*) can only be as correct as its
 * socket and its model, so each model rule has a reference test that a
 * correct waveform passes and a negative test that makes the rule fire.
 * DATASHEET_TESTS.md describes the method.
 */

#include <unity.h>

#include "../_shared/ds_harness.h"

void run_socket_tests(void);
void run_eprom27_tests(void);
void run_eprom27c_tests(void);
void run_eprom27e_tests(void);
void run_eprom24_tests(void);
void run_eeprom28c_tests(void);
void run_page_flash_tests(void);
void run_nor_flash_tests(void);
void run_intel28f_tests(void);
void run_auto28f_tests(void);
void run_sram_tests(void);
void run_pinout_tests(void);
void run_harness_tests(void);

void setUp(void) {
    ds::install_fakes();
}

void tearDown(void) {}

int main(int argc, char** argv) {
    if (const int r = ds::select_tests(argc, argv, ds::SELF_TEST_SUITE)) return r;
    UNITY_BEGIN();
    run_socket_tests();
    run_eprom27_tests();
    run_eprom27c_tests();
    run_eprom27e_tests();
    run_eprom24_tests();
    run_eeprom28c_tests();
    run_page_flash_tests();
    run_nor_flash_tests();
    run_intel28f_tests();
    run_auto28f_tests();
    run_sram_tests();
    run_pinout_tests();
    run_harness_tests();
    return ds::end_tests();
}
