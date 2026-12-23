/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The shield layer of the firmware suites (test_ds_*): each test runs once
 * on each shield revision that the socket models (_shared/ds_socket.h), in
 * one build. The name of each run ends in the shield (_rev22, _rev01), and
 * current_shield() gives the shield to attach().
 *
 * A test does not set the shield itself. A known failure on some shields only
 * is a ds::Known entry with its shields (ds_part_table.h): its strict test is
 * skipped, and its guard runs, on those shields only.
 * test_ds_models does not include this file: its self-tests give the shield
 * to attach() themselves, and each runs once.
 */

#pragma once

#include <deque>
#include <string>
#include <utility>

#include "ds_filter.h"
#include "ds_harness.h"
#include "ds_socket.h"

namespace ds {

/* The shields of a run. */
static const Shield kShields[] = {SHIELD_REV_2_2, SHIELD_REV_1};
static_assert(SHIELD_REV_2_2 == 0 && SHIELD_REV_1 == 1, "kShieldSuffixes (ds_filter.h) is indexed by Shield");

/* Runs `func` on current_shield(), with the shield suffix on its name.
 * `file`: the suite source, for the trace line (ds_filter.h). */
inline void run_on_current_shield(UnityTestFunction func, const std::string& name, int line,
                                  const char* file = __builtin_FILE()) {
    static std::deque<std::string> names; /* Unity keeps the name pointers: a deque does not move them */
    std::string full = name + kShieldSuffixes[current_shield()];
    if (!selected(full.c_str())) {
        return;
    }
    names.push_back(std::move(full));
    run_test(func, names.back().c_str(), line, file);
}

/* Runs `func` once on each shield, with the shield suffix on its name. */
inline void run_on_shields(UnityTestFunction func, const std::string& name, int line,
                           const char* file = __builtin_FILE()) {
    for (const Shield shield : kShields) {
        current_shield() = shield;
        run_on_current_shield(func, name, line, file);
    }
    current_shield() = SHIELD_REV_2_2;
}

}  // namespace ds

#undef RUN_TEST
#define RUN_TEST(func) ds::run_on_shields(func, #func, __LINE__)
