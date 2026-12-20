/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The bench of the self-tests of the 12 V flash models (intel28f.cpp,
 * auto28f.cpp): a part and a pin driver (_shared/ds_pins.h).
 */

#pragma once

#include <string.h>

#include "../_shared/ds_pins.h"

namespace ds {

template <class Part, class Spec>
struct IntelBench {
    explicit IntelBench(const Spec& spec) : s(spec), c(spec), d(c, false) {}
    const Spec& s;
    Part c;
    PinDriver d;

    /* One /CE-controlled write cycle, then 1 us. */
    void w(uint32_t a, uint8_t v) {
        d.write(a, v);
        d.wait(1);
    }
    /* A read cycle: /CE low, then /OE low (the later fall), then both high. */
    uint8_t read(uint32_t a) {
        d.release();
        d.address(a);
        d.ce(true);
        d.oe(true);
        const uint8_t v = d.read();
        d.oe(false);
        d.ce(false);
        return v;
    }
    void wait(uint64_t us) { d.wait(us); }
    void fill(uint32_t from, uint32_t len, uint8_t v) { memset(c.mem.data() + from, v, len); }
};

}  // namespace ds
