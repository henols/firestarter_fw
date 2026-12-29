/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Records each ArduinoFake delay() call with the number of data-bus cycles
 * that came before it, for suites that include bus_recording.h. A test can
 * then assert where in the bus sequence a millisecond pause occurs.
 */

#pragma once

#include <ArduinoFake.h>
#include <unity.h>

#include <stdio.h>
#include <vector>

struct recorded_delay_t {
    int after_cycles;
    unsigned long ms;
};

static std::vector<recorded_delay_t> s_recorded_delays;

/* Call in setUp(), after ArduinoFakeReset(). */
static inline void record_delays(void) {
    s_recorded_delays.clear();
    fakeit::When(Method(ArduinoFake(), delay)).AlwaysDo([](unsigned long ms) {
        s_recorded_delays.push_back({bus_cycle_count(), ms});
    });
}

/* The total of the delay() calls made after exactly `cycles` bus cycles. */
static inline unsigned long delay_ms_after_cycles(int cycles) {
    unsigned long total = 0;
    for (const recorded_delay_t& d : s_recorded_delays) {
        if (d.after_cycles == cycles) {
            total += d.ms;
        }
    }
    return total;
}

/* Asserts a pause of at least `min_ms` after exactly `cycles` bus cycles. */
static inline void assert_pause_after_cycles(int cycles, unsigned long min_ms, const char* ctx) {
    char msg[160];
    snprintf(msg, sizeof(msg), "%s: pause after bus cycle %d", ctx, cycles);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32_MESSAGE(min_ms, delay_ms_after_cycles(cycles), msg);
}
