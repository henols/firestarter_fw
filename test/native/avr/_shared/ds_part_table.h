/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The part tables of the firmware suites (test_ds_*). A suite gives each part
 * that has a database row the same operations: test_<part>_<op>.
 *
 * Each test of a suite runs in one chip group (ds_groups.h), the group of the
 * host row of its part and its operation. All members of a group have the
 * same specs for the test, and a group has one datasheet model: the part of
 * the suite with that host row runs the tests, against its own model. The
 * result applies to each member of the group. A group can have more than one
 * test of its operation (a part table test and scenario tests), all against
 * its one model. A test of another host row in a group that already has a
 * test fails: one model cannot stand for another.
 *
 * A model that the group lists in same_spec has the datasheet rules of the
 * group model for the operation. Its tests run in the group against its own
 * model, as well as the tests of the group model.
 *
 * A test that has no group runs no checks and fails with the cause: the
 * operation name is not an operation of the protocol of the host row
 * (tools/dsgroups/ds_ops.toml), or no chip name of the database has the model
 * of the host row. -W makes it a warning. report_untested_groups() lists the
 * groups of the suite's protocols that no test of the suite has.
 *
 * A failed test names its group. -W makes the failure a warning
 * (ds_filter.h).
 *
 * A scenario test uses RUN_GROUP_TEST(func, row, op), or run_named() when it
 * has generated arguments.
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

/* The groups that the tests of a suite have (with the host row of their
 * part), and the protocols of them. */
struct TestedGroups {
    std::map<const ChipGroup*, std::string> groups;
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

/* Why the host row `host` has no group of the operation `op_name`. */
inline std::string no_group_cause(const std::string& host, const char* op_name) {
    if (host.empty()) return "the part has no host row (host_pin_maps.h)";
    std::set<int> protocols;
    for (const ChipGroup& g : chip_groups()) {
        for (const GroupMember& m : g.members) {
            for (const std::string& h : m.hosts) {
                if (h == host) protocols.insert(g.protocol);
            }
        }
    }
    if (protocols.empty()) {
        return "no chip group: no chip name of the database has the model of HOST_" + host + " (ds_groups.json)";
    }
    for (const ChipGroup& g : chip_groups()) {
        if (protocols.count(g.protocol) && g.operation == op_name) {
            return std::string("no chip group: no ") + op_name + " group has HOST_" + host + " (ds_groups.json)";
        }
    }
    char text[32];
    snprintf(text, sizeof(text), "0x%02X", (unsigned)*protocols.begin());
    return std::string("no chip group: ") + op_name + " is not an operation of protocol " + text +
           " (tools/dsgroups/ds_ops.toml)";
}

/* Registers the test `name`, which runs `test`, in the group of the host row
 * `row` and the operation `op_name`. With no group, the test runs no checks
 * and fails with the cause. When the group already has a test of another host
 * row, the test fails: a group has one model. A host row in the same_spec of
 * the group runs its test in the group. `part` is the part of the suite. */
inline void run_in_group(const std::string& name, const char* part, const HostRow* row, const char* op_name,
                         const PartTest& test, int line) {
    TestedGroups& tested = tested_groups();
    const std::string host = host_id(row);
    const ChipGroup* group = host.empty() ? nullptr : group_of(host, op_name);
    TestChips chips;
    chips.set = true;
    chips.group = group;
    chips.part = part;
    chips.host = host;
    chips.row_chip = row ? row->chip : "";
    test_chips() = chips;
    if (!group) {
        const std::string message = no_group_cause(host, op_name);
        current_part_test() = [message]() { TEST_FAIL_MESSAGE(message.c_str()); };
        run_on_shields(table_trampoline, name, line, true);
        current_part_test() = PartTest();
        test_chips() = TestChips();
        return;
    }
    const bool same_spec = same_spec_of(*group, host) != nullptr;
    const auto first = tested.groups.find(group);
    if (!same_spec && first != tested.groups.end() && first->second != host) {
        const std::string message = group->id + ": the group has a test of HOST_" + first->second +
                                    " and the model of HOST_" + host + "; a group has one model (ds_groups.json)";
        current_part_test() = [message]() { TEST_FAIL_MESSAGE(message.c_str()); };
        run_on_shields(table_trampoline, name, line, true);
    } else {
        tested.groups.emplace(group, same_spec ? group->model : host);
        tested.protocols.insert(group->protocol);
        current_part_test() = test;
        run_on_shields(table_trampoline, name, line, shield_free_op(op_name));
    }
    current_part_test() = PartTest();
    test_chips() = TestChips();
}

/* Registers the scenario test `name`, which runs `test`, in the group of the
 * host row `row` and the operation `op_name`. */
inline void run_named(const std::string& name, const HostRow& row, const char* op_name, const PartTest& test,
                      int line) {
    run_in_group(name, "", &row, op_name, test, line);
}

/* RUN_GROUP_TEST of a scenario test function. */
inline void run_group_test(UnityTestFunction func, const char* name, const HostRow& row, const char* op_name,
                           int line) {
    run_in_group(name, "", &row, op_name, [func]() { func(); }, line);
}

/* Registers test_<part>_<op> for each part of the table and each of its
 * operations (has_op), with the op names `op_name`, once for each chip group.
 * test(part, op) runs one test. */
template <class Part, size_t N, class HasOp, class Test>
void run_part_table(const Part (&parts)[N], const char* const* op_name, int op_count, HasOp has_op, Test test,
                    int line) {
    for (const Part& p : parts) {
        for (int op = 0; op < op_count; op++) {
            if (!has_op(p, op)) {
                continue;
            }
            run_in_group(std::string("test_") + p.name + "_" + op_name[op], p.name, p.row, op_name[op],
                         [&p, op, &test]() { test(p, op); }, line);
        }
    }
}

/* Call before UNITY_END(). Prints the groups of the suite's protocols that no
 * test of the suite has: without -c the count for each protocol, with -c each
 * group of the chip. */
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

/* A scenario test in the group of the host row `row` and the operation `op`. */
#define RUN_GROUP_TEST(func, row, op) ds::run_group_test(func, #func, row, op, __LINE__)
