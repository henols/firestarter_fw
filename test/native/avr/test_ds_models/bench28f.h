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

#include <memory>
#include <string>

#include "../_shared/ds_models/intel28f.h"
#include "../_shared/ds_models/pinout.h"
#include "../_shared/ds_models/truth_table.h"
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

/* The adapter of the truth-table tests (truth_table.h) of these models.
 *   - The address is 0: an identifier row needs the other address pins at
 *     VIL (for example 28F010.pdf p.7 Table 2 note 2).
 *   - A Write row writes the identifier command of the command table: 90H,
 *     or the id_command of a QuickPulse28FSpec. It is a command write and
 *     stores no byte: `did` is true when the command register took the
 *     write (Part::command_writes).
 *   - mfr and dev are the codes of the identifier rows of the table.
 *   - step_us 10 us is longer than each setup and hold time that these
 *     tables use: the longest is tVPEL, 1 us (MX26C2000B.pdf p.12); the
 *     others are in ns. pulse_us 1 us is longer than tWP (ns).
 * The spec must outlive the adapter. */
template <class Spec>
uint8_t truth_id_command(const Spec&) {
    return 0x90;
}

inline uint8_t truth_id_command(const QuickPulse28FSpec& s) { return s.id_command ? s.id_command : 0x90; }

template <class Part, class Spec>
TruthAdapter flash_truth(const Spec& spec, uint8_t mfr, uint8_t dev) {
    TruthAdapter a;
    const Spec* sp = &spec;
    a.make = [sp] { return std::unique_ptr<Chip>(new Part(*sp)); };
    a.step_us = 10;
    a.pulse_us = 1;
    a.address = 0;
    a.data = truth_id_command(spec);
    a.seed = [](Chip& c, uint32_t at, uint8_t v) { static_cast<Part&>(c).mem[at] = v; };
    a.cell = [](Chip& c, uint32_t at) { return static_cast<Part&>(c).mem[at]; };
    a.did = [](Chip& c) { return static_cast<Part&>(c).command_writes > 0; };
    a.id = [mfr, dev](uint32_t at) { return (at & 1) ? dev : mfr; };
    return a;
}

/* The DIP pinout of a spec (pinout.h) agrees with the fields of the spec
 * and the model: one name per pin, A0 up to the highest address bit of the
 * size and no other address pin, and the VPP pin of the model
 * (Chip::vpp_pin) on the VPP pin of the pinout. */
template <class Part, class Spec>
void assert_pinout_agrees(const Spec& spec) {
    const Pinout& p = spec.pinout;
    const std::string part = std::string(spec.part) + ": ";
    TEST_ASSERT_NOT_NULL_MESSAGE(p.cite, (part + "no DIP pinout").c_str());
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(p.pins, p.pin.size(), (part + "one name per pin").c_str());
    uint8_t bits = 0;
    while ((1ul << bits) < spec.size) bits++;
    for (uint8_t n = 1; n <= p.pins; n++) {
        const int a = address_bit(p.pin[n - 1]);
        TEST_ASSERT_TRUE_MESSAGE(a < (int)bits, (part + "pin " + std::to_string(n) + " " + p.pin[n - 1] +
                                                 " is past the size of the part").c_str());
    }
    for (uint8_t a = 0; a < bits; a++) {
        const std::string name = "A" + std::to_string(a);
        TEST_ASSERT_NOT_EQUAL_MESSAGE(0, pin_with(p, name.c_str()), (part + "no pin " + name).c_str());
    }
    const Part chip(spec);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(pin_with(p, "VPP"), chip.vpp_pin(p.pins),
                                    (part + "vpp_pin() is not the VPP pin of " + p.cite).c_str());
}

}  // namespace ds
