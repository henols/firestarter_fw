/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The shield layer of the firmware suites (test_ds_*). Each test runs on
 * Rev 2.2. When that run used a route that is not the same on Rev 0/1
 * (ds_socket.h, shield_route_used()), the test also runs on Rev 0/1, in the
 * same build:
 *
 *   - the VCC pin of a 24-pin or 28-pin part: switched by a bus line on
 *     Rev 2.x, the +5 V rail through a jumper on Rev 0/1;
 *   - a bus line of the pin map on another latch bit (line 16: A16 on Rev
 *     2.x, A16 and the drop divider on Rev 0/1; line 21: the P1 switch on Rev
 *     2.x, A18 on Rev 0/1);
 *   - the route of the VPP pin (socket pin 25 has no route on Rev 0/1);
 *   - the drop divider (Q0), which is also A16 on Rev 0/1.
 *
 * The name of each run ends in the shield (_rev22, _rev01), and
 * current_shield() gives the shield to attach(). A test does not set the
 * shield itself.
 *
 * When the filter selects the Rev 0/1 run but not the Rev 2.2 run, or with
 * -l, the test first runs on Rev 2.2 with its output and its result
 * discarded, to find the routes.
 *
 * test_ds_models does not include this file: its self-tests give the shield
 * to attach() themselves, and each runs once.
 */

#pragma once

#include <deque>
#include <string>

#include "ds_filter.h"
#include "ds_harness.h"
#include "ds_socket.h"

namespace ds {

static_assert(SHIELD_REV_2_2 == 0 && SHIELD_REV_1 == 1, "kShieldSuffixes (ds_filter.h) is indexed by Shield");

/* Runs `func` on Rev 2.2 with no output and no result. True when it used a
 * route that differs on Rev 0/1. */
inline bool probe_routes(UnityTestFunction func, const char* name) {
    const struct UNITY_STORAGE_T saved = Unity;
    print_test_start(name);
    OutputCapture capture;
    current_shield() = SHIELD_REV_2_2;
    shield_route_used() = false;
    if (TEST_PROTECT()) {
        setUp();
        func();
    }
    if (TEST_PROTECT()) {
        tearDown();
    }
    capture.release();
    Unity = saved;
    return shield_route_used();
}

/* Runs `func` on Rev 2.2, and on Rev 0/1 when the routes of the test differ
 * between the two. With `rev22_only`, on Rev 2.2 only. */
inline void run_on_shields(UnityTestFunction func, const std::string& name, int line, bool rev22_only = false) {
    static std::deque<std::string> names; /* Unity keeps the name pointers: a deque does not move them */
    names.push_back(name + kShieldSuffixes[SHIELD_REV_2_2]);
    const char* rev22 = names.back().c_str();
    names.push_back(name + kShieldSuffixes[SHIELD_REV_1]);
    const char* rev01 = names.back().c_str();
    const bool run22 = selected(rev22);
    const bool run01 = !rev22_only && selected(rev01);
    bool differs = false;
    if (run22) {
        current_shield() = SHIELD_REV_2_2;
        shield_route_used() = false;
        run_test(func, rev22, line);
        differs = shield_route_used();
    }
    if (run01 && (test_filter().list_only || !run22)) {
        differs = probe_routes(func, rev22);
    }
    if (run01 && differs) {
        current_shield() = SHIELD_REV_1;
        run_test(func, rev01, line);
    }
    current_shield() = SHIELD_REV_2_2;
}

}  // namespace ds

#undef RUN_TEST
#define RUN_TEST(func) ds::run_on_shields(func, #func, __LINE__)
