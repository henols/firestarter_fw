/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The part tables of the firmware suites (test_ds_*). A suite gives each part
 * that has a database row the same operations: test_<part>_<op>.
 *
 * Each operation runs once for each chip group (ds_groups.h): the first part
 * of the table whose host row is in the group of the operation runs the test,
 * and its name names the test. The other parts of the group run nothing for
 * the operation. A part operation that is in no group (the pin map test, or a
 * row that is in no group) runs for the part only.
 *
 * A failed test names its group. -W makes the failure a warning
 * (ds_filter.h). report_untested_groups() lists the groups of the suite's
 * protocols that no part of the suite tests: they have no datasheet model.
 *
 * A named scenario test with generated arguments uses run_named().
 */

#pragma once

#include <string.h>

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "ds_base.h"
#include "ds_groups.h"

namespace ds {

/* One generated test. */
using PartTest = std::function<void()>;

inline PartTest& current_part_test() {
    static PartTest t;
    return t;
}

inline void table_trampoline(void) {
    const PartTest t = current_part_test();
    t();
}

/* The groups that a part of a suite tests, and the protocols of them. */
struct TestedGroups {
    std::set<const ChipGroup*> groups;
    std::set<int> protocols;
};

inline TestedGroups& tested_groups() {
    static TestedGroups t;
    return t;
}

/* The id of the HOST_<id> row (host_pin_maps.h), or "". */
inline std::string host_id(const HostRow* row) {
    for (const HostRowId& h : kHostRows) {
        if (h.row == row) return h.id;
    }
    return std::string();
}

/* The pin map tests compare the host pin map with the datasheet pinout. The
 * shield does not change them, so they run on Rev 2.2 only. */
inline bool shield_free_op(const char* op_name) {
    return strncmp(op_name, "pin_map", 7) == 0;
}

/* Registers the scenario test `name`, which runs `test`. -c does not select
 * it. */
inline void run_named(const std::string& name, const PartTest& test, int line) {
    test_chips() = TestChips();
    current_part_test() = test;
    run_on_shields(table_trampoline, name, line);
    current_part_test() = PartTest();
}

/* Registers test_<part>_<op> for each part of the table and each of its
 * operations (has_op), with the op names `op_name`, once for each chip group.
 * test(part, op) runs one test. */
template <class Part, size_t N, class HasOp, class Test>
void run_part_table(const Part (&parts)[N], const char* const* op_name, int op_count, HasOp has_op, Test test,
                    int line) {
    TestedGroups& tested = tested_groups();
    for (const Part& p : parts) {
        const std::string host = host_id(p.row);
        for (int op = 0; op < op_count; op++) {
            if (!has_op(p, op)) {
                continue;
            }
            const ChipGroup* group = host.empty() ? nullptr : group_of(host, op_name[op]);
            if (group) {
                if (tested.groups.count(group)) {
                    continue; /* the lead of the group tests it */
                }
                tested.groups.insert(group);
                tested.protocols.insert(group->protocol);
            }
            TestChips chips;
            chips.set = true;
            chips.group = group;
            chips.part = p.name;
            chips.host = host;
            chips.row_chip = p.row ? p.row->chip : "";
            test_chips() = chips;
            current_part_test() = [&p, op, &test]() { test(p, op); };
            run_on_shields(table_trampoline, std::string("test_") + p.name + "_" + op_name[op], line,
                           shield_free_op(op_name[op]));
            current_part_test() = PartTest();
            test_chips() = TestChips();
        }
    }
}

/* Call before UNITY_END(). Prints the groups of the suite's protocols that no
 * part of the suite tests: without -c the count for each protocol, with -c
 * each group of the chip. */
inline void report_untested_groups() {
    const TestFilter& f = test_filter();
    if (f.list_only) return;
    const TestedGroups& tested = tested_groups();
    std::map<int, std::vector<const ChipGroup*>> untested;
    for (const ChipGroup& g : chip_groups()) {
        if (tested.protocols.count(g.protocol) && !tested.groups.count(&g)) {
            untested[g.protocol].push_back(&g);
        }
    }
    char line[160];
    for (const auto& u : untested) {
        if (f.chip.empty()) {
            snprintf(line, sizeof(line), "WARNING: %u chip groups of protocol 0x%02X have no datasheet model",
                     (unsigned)u.second.size(), (unsigned)u.first);
            UnityPrint(line);
            UNITY_PRINT_EOL();
            continue;
        }
        for (const ChipGroup* g : u.second) {
            if (!group_has_chip(*g, f.chip)) continue;
            UnityPrint(("WARNING: " + g->id + " " + g->operation + ": no datasheet model").c_str());
            UNITY_PRINT_EOL();
        }
    }
}

/* The has_op of a table with an `ops` bit mask in each part. */
struct ByOpsMask {
    template <class Part>
    bool operator()(const Part& p, int op) const {
        return (p.ops >> op) & 1u;
    }
};

}  // namespace ds
