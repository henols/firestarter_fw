/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The bus trace of a datasheet test (build flag DS_TRACE=1). Each test gets
 * one hash of:
 *   - each change of the socket pins (ds::Pins) and its time;
 *   - each byte that the shield reads from the data bus;
 *   - the frames that the firmware sends to the host.
 * Two tests with the same hash made the same bus cycles. ds::run_test()
 * appends "suite|test|part|op|key|hash|failed|ignored" to the file that the
 * environment variable DS_TRACE_OUT names. part, op and key (the hash of the
 * share key, ds_shared.h) are empty for a test that is not a part
 * operation. scripts/ds_shared_groups.py reads that file
 * and prints the groups of the shared operation tests (DATASHEET_TESTS.md
 * "Shared operation tests").
 *
 * Without DS_TRACE, DS_TRACE_MIX() does nothing.
 */
#pragma once

#include <stdint.h>

#include <string>

#ifndef DS_TRACE
#define DS_TRACE 0
#endif

#if DS_TRACE

namespace ds {

inline uint64_t& trace_hash() {
    static uint64_t h = 0;
    return h;
}

/* FNV-1a over the 8 bytes of v. */
inline void trace_mix(uint64_t v) {
    uint64_t& h = trace_hash();
    for (int i = 0; i < 8; i++) {
        h ^= (v >> (8 * i)) & 0xFFu;
        h *= 0x100000001B3ULL;
    }
}

/* The part, the operation and the share key hash of the running part
 * operation test (ds::trace_part_op() in ds_shared.h). Empty for the other
 * tests. */
struct TracePart {
    std::string part, op;
    uint64_t key = 0;
};
inline TracePart& trace_part() {
    static TracePart t;
    return t;
}

}  // namespace ds

#define DS_TRACE_MIX(v) ds::trace_mix((uint64_t)(v))

#else

#define DS_TRACE_MIX(v) ((void)0)

#endif
