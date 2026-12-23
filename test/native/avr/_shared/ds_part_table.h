/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The part tables of the firmware suites (test_ds_*). A suite gives each part
 * that has a database row the same operations: test_<part>_<op>. A part
 * operation that the system fails is an entry of the suite's Known list,
 * with its issues, the rule keys that they track and the reason. Then:
 *
 *   - test_<part>_<op> is a known failure (DS_KNOWN_FAILURE): IGNORED in
 *     native_ds, run in native_ds_strict.
 *   - test_<part>_<op>_breaks_only_tracked_rules is its guard. It runs the
 *     same operation in every run, and checks it as Known::guard says.
 *
 * An entry can apply to some shields only (Known::shields). When more than
 * one entry matches the part, the operation and the shield, the test has the
 * issues, the rule keys and the reasons of each of them. So an entry for some
 * shields gives only what those shields add.
 *
 * A table can have shared operation groups (ds_shared.h, Sharing): the lead
 * of a group runs the test of the operation for each member of the group.
 *
 * A named scenario test with a known failure uses run_known() with its own
 * names.
 */

#pragma once

#include <string.h>

#include <deque>
#include <functional>
#include <string>
#include <vector>

#include "ds_base.h"
#include "ds_shared.h"

namespace ds {

/* How the guard of a known failure checks the run. */
enum Guard {
    GUARD_TRACKED_ONLY, /* the rule keys only: the strict test checks the result */
    GUARD_PASSES,       /* the flow passes: the result and the data */
    GUARD_FAILS,        /* the flow ends at FAIL */
    GUARD_DATA_IF_PASS, /* either; after a pass, the data */
};

/* Known::op for an entry that applies to each operation of the part. */
static const int ANY_OP = -1;

struct Known {
    const char* part;
    int op;
    const char* issues;
    const char* keys; /* the rule keys that the issues track ("": the defect is not a rule of the model) */
    const char* reason;
    unsigned shields; /* DS_REV2, DS_REV01 (0: every shield) */
    Guard guard;
    bool repaired;    /* the guard runs on the part without its power-up times (no_power_up) */
};

/* The known failure of the part and the operation on the shield of the test,
 * or nullptr. The first entry that matches gives the guard. Each other entry
 * that matches adds its issues, rule keys and reason, and sets `repaired`
 * when it has it. The result stays valid: each merge has its own storage. */
inline const Known* find_known(const Known* list, size_t count, const char* part, int op) {
    struct Merged {
        const Known* list;
        std::string part;
        int op;
        Shield shield;
        Known known;
        std::string issues, keys, reason;
    };
    static std::deque<Merged> cache; /* a deque does not move its elements */
    for (const Merged& m : cache) {
        if (m.list == list && m.op == op && m.shield == current_shield() && m.part == part) {
            return &m.known;
        }
    }
    const Known* first = nullptr;
    Merged m{list, part, op, current_shield(), Known(), "", "", ""};
    for (size_t i = 0; i < count; i++) {
        const Known& k = list[i];
        if (strcmp(k.part, part) != 0 || (k.op != ANY_OP && k.op != op) || !on_shields(k.shields)) {
            continue;
        }
        const std::string issues = k.issues ? k.issues : "";
        const std::string keys = k.keys ? k.keys : "";
        const std::string reason = k.reason ? k.reason : "";
        if (!first) {
            first = &k;
            m.known = k;
            m.issues = issues;
            m.keys = keys;
            m.reason = reason;
            continue;
        }
        m.issues += " " + issues;
        if (!keys.empty()) {
            m.keys += (m.keys.empty() ? "" : " ") + keys;
        }
        if (!reason.empty()) {
            m.reason += (m.reason.empty() ? "" : "; ") + reason;
        }
        m.known.repaired = m.known.repaired || k.repaired;
    }
    if (!first) {
        return nullptr;
    }
    cache.push_back(std::move(m));
    Merged& c = cache.back();
    c.known.issues = c.issues.c_str();
    c.known.keys = c.keys.c_str();
    c.known.reason = c.reason.c_str();
    return &c.known;
}

/* What a test of the table must show: the strict test (guard false), or the
 * guard of the known failure `k`. */
inline Expect expect_for(const Known* k, bool guard) {
    if (!guard) {
        return Expect();
    }
    Expect e = Expect::guard(k->issues, k->keys);
    switch (k->guard) {
        case GUARD_TRACKED_ONLY: e.tracked_only(); break;
        case GUARD_PASSES: break;
        case GUARD_FAILS: e.fails(); break;
        case GUARD_DATA_IF_PASS: e.any(); break;
    }
    return e;
}

/* True when the test runs on the part without its power-up times. */
inline bool repaired(const Known* k, bool guard) {
    return guard && k && k->repaired;
}

/* One test of a table: known is the entry (nullptr: none), guard is true for
 * the guard. */
using PartTest = std::function<void(const Known* known, bool guard)>;

/* The shared operation groups of a part table (ds_shared.h). key(part, op)
 * gives the share key of the part operation on the shield of the test. */
struct Sharing {
    const std::vector<SharedGroup>* groups = nullptr;
    std::function<std::string(const char* part, int op)> key;
};

/* The generated test that runs now. */
struct TableTest {
    const Known* known;
    bool guard;
    const PartTest* test;
    const SharedGroup* lead; /* the group that the part leads for the operation (nullptr: none) */
    const Sharing* sharing;
    int op;
};

inline TableTest& table_test() {
    static TableTest t;
    return t;
}

inline void table_trampoline(void) {
    const TableTest t = table_test();
    if (t.known && !t.guard) {
        skip_known_failure(t.known->issues, t.known->reason);
    }
    if (t.lead && !t.guard) {
        assert_shared(*t.lead, [&t](const char* member) { return t.sharing->key(member, t.op); });
    }
    (*t.test)(t.known, t.guard);
}

static const char* const kGuardSuffix = "_breaks_only_tracked_rules";

/* The part operation of a table test: its operation name and the groups of
 * the table. A test with no PartOp (a scenario test) is not in a group and
 * has no part in the trace. */
struct PartOp {
    const char* op_name = nullptr;
    const Sharing* sharing = nullptr;
};

/* Registers the test `name` on each shield. On each shield where an entry of
 * the list applies to the part and the operation, the test is a known
 * failure, and `guard_name` is its guard. The strict test of the lead of a
 * shared group first checks that each member still shares the operation
 * (assert_shared). */
inline void run_known(const std::string& name, const std::string& guard_name, const Known* list, size_t count,
                      const char* part, int op, const PartTest& test, int line, const PartOp& part_op = PartOp(),
                      const char* file = __builtin_FILE()) {
    for (const Shield shield : kShields) {
        current_shield() = shield;
        const Known* k = find_known(list, count, part, op);
        const SharedGroup* lead = nullptr;
        if (part_op.sharing && part_op.sharing->groups) {
            lead = shared_lead(*part_op.sharing->groups, part, part_op.op_name);
        }
        if (part_op.op_name) {
            trace_part_op(part, part_op.op_name, part_op.sharing ? part_op.sharing->key(part, op) : std::string());
        }
        table_test() = {k, false, &test, lead, part_op.sharing, op};
        run_on_current_shield(table_trampoline, name, line, file);
#if DS_TRACE
        trace_part() = TracePart();
#endif
        if (k) {
            table_test() = {k, true, &test, nullptr, nullptr, op};
            run_on_current_shield(table_trampoline, guard_name, line, file);
        }
    }
    current_shield() = SHIELD_REV_2_2;
}

/* Registers test_<part>_<op> (`name`) and its guard. */
inline void run_part_op(const std::string& name, const Known* list, size_t count, const char* part, int op,
                        const PartTest& test, int line, const PartOp& part_op = PartOp(),
                        const char* file = __builtin_FILE()) {
    run_known(name, name + kGuardSuffix, list, count, part, op, test, line, part_op, file);
}

/* Registers test_<part>_<op> for each part of the table and each of its
 * operations (has_op), with the op names `op_name`. test(part, op, known,
 * guard) runs one test. With `sharing`, a member of a shared group has no
 * test for the operation (the lead's test stands for it), except in the
 * trace run (DS_TRACE), which runs every part operation to find the groups. */
template <class Part, size_t N, class HasOp, class Test>
void run_part_table(const Part (&parts)[N], const char* const* op_name, int op_count, const Known* list,
                    size_t count, HasOp has_op, Test test, int line, const Sharing* sharing = nullptr,
                    const char* file = __builtin_FILE()) {
    for (const Part& p : parts) {
        for (int op = 0; op < op_count; op++) {
            if (!has_op(p, op)) {
                continue;
            }
            if (!DS_TRACE && sharing && sharing->groups && shared_member(*sharing->groups, p.name, op_name[op])) {
                continue;
            }
            PartOp part_op;
            part_op.op_name = op_name[op];
            part_op.sharing = sharing;
            run_part_op(std::string("test_") + p.name + "_" + op_name[op], list, count, p.name, op,
                        [&p, op, &test](const Known* k, bool guard) { test(p, op, k, guard); }, line, part_op, file);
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

/* The Known list of a suite, for run_known() and run_part_op(). */
#define DS_KNOWN_LIST(list) (list), sizeof(list) / sizeof((list)[0])

}  // namespace ds
