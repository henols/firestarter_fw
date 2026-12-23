/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Shared operation tests of the part tables (DATASHEET_TESTS.md "Shared
 * operation tests").
 *
 * The trace run (ds_trace.h) shows which parts make the same bus cycles for
 * one operation. Such parts form a group. Only the lead (the first part of
 * the group in the part table) runs the operation test, and its guard when
 * the operation is a known failure. The members get no test for that
 * operation, so their datasheet limits for it are not checked.
 *
 * The lead's test first calls assert_shared(). Each member must still give
 * the firmware the same command as the lead: the same share key. A suite
 * builds the key of a part operation with ShareKey from all that the test
 * sends or attaches: the row (package, size, bus), the datasheet wiring
 * (ds::wiring), the operation values of the part table, and the known
 * failure entry. A member with another key fails the lead's test. Then run
 * scripts/ds_shared_groups.py again.
 */
#pragma once

#include <unity.h>

#include <stdint.h>
#include <string.h>

#include <functional>
#include <string>
#include <vector>

#include "ds_trace.h"
#include "firestarter.h"

namespace ds {

/* One group: the operation name (as in the test name), the lead, and the
 * members that share the lead's test. */
struct SharedGroup {
    const char* op;
    const char* lead;
    std::vector<const char*> members;
};

/* The bytes of everything that a part operation sends to the firmware or
 * attaches to the socket. */
class ShareKey {
public:
    ShareKey& add(const void* p, size_t n) {
        bytes_.append(static_cast<const char*>(p), n);
        return *this;
    }
    ShareKey& add(uint64_t v) { return add(&v, sizeof v); }
    ShareKey& add(const char* s) {
        if (s) bytes_.append(s);
        bytes_.push_back('\0');
        return *this;
    }
    /* bus_config_t: pin_map() and part_bus() clear the padding (memset). */
    ShareKey& add(const bus_config_t& bus) { return add(&bus, sizeof bus); }
    /* A HostRow (host_pin_maps.h): the package, the size and the bus. The
     * name of the chip is not sent with an operation. */
    template <class Row>
    ShareKey& row(const Row& r) {
        add((uint64_t)r.pins);
        add((uint64_t)r.size);
        return add(r.bus);
    }
    const std::string& bytes() const { return bytes_; }

private:
    std::string bytes_;
};

/* The group that `part` leads for `op`, or nullptr. */
inline const SharedGroup* shared_lead(const std::vector<SharedGroup>& groups, const char* part, const char* op) {
    for (const SharedGroup& g : groups) {
        if (strcmp(g.op, op) == 0 && strcmp(g.lead, part) == 0) return &g;
    }
    return nullptr;
}

/* True when `part` is a member (not the lead) of a group for `op`. */
inline bool shared_member(const std::vector<SharedGroup>& groups, const char* part, const char* op) {
    for (const SharedGroup& g : groups) {
        if (strcmp(g.op, op) != 0) continue;
        for (const char* m : g.members) {
            if (strcmp(m, part) == 0) return true;
        }
    }
    return false;
}

/* Each member of the group has the lead's share key. key_of(part) builds the
 * key of the group's operation for a part of the table. */
inline void assert_shared(const SharedGroup& g, const std::function<std::string(const char*)>& key_of) {
    const std::string lead = key_of(g.lead);
    std::string names;
    for (const char* m : g.members) {
        if (key_of(m) != lead) {
            TEST_FAIL_MESSAGE((std::string(m) + " no longer shares " + g.op + " with " + g.lead +
                               ": run scripts/ds_shared_groups.py (DATASHEET_TESTS.md \"Shared operation tests\")")
                                  .c_str());
        }
        names += (names.empty() ? "" : ", ") + std::string(m);
    }
    TEST_MESSAGE((std::string(g.lead) + " " + g.op + " also stands for: " + names).c_str());
}

/* Each lead and member of the groups is a part operation of the table.
 * has(part, op): the table has the part and gives it the operation. */
inline void assert_groups_name_parts(const std::vector<SharedGroup>& groups,
                                     const std::function<bool(const char*, const char*)>& has) {
    for (const SharedGroup& g : groups) {
        TEST_ASSERT_TRUE_MESSAGE(has(g.lead, g.op), (std::string("no part operation ") + g.lead + " " + g.op).c_str());
        for (const char* m : g.members) {
            TEST_ASSERT_TRUE_MESSAGE(has(m, g.op), (std::string("no part operation ") + m + " " + g.op).c_str());
        }
    }
}

/* Call before ds::run_test() of a part operation test: the trace line then
 * names the part, the operation and the hash of its share key. */
inline void trace_part_op(const char* part, const char* op, const std::string& key) {
#if DS_TRACE
    uint64_t h = 0xCBF29CE484222325ULL;
    for (unsigned char c : key) {
        h ^= c;
        h *= 0x100000001B3ULL;
    }
    trace_part() = {part, op, h};
#else
    (void)part;
    (void)op;
    (void)key;
#endif
}

}  // namespace ds
