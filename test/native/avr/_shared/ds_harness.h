/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Test-side helpers of the test_ds_* suites: the clock and Serial fakes, a
 * runner that drives one command the way firestarter.cpp does, and the
 * message ids that the firmware sent.
 */

#pragma once

#include <Arduino.h>
#include <ArduinoFake.h>
#include <string.h>
#include <unity.h>

#include <initializer_list>
#include <string>
#include <vector>

#include "ds_socket.h"
#include "firestarter.h"
#include "frame_capture.h"
#include "memory.h"
#include "messages.h"

namespace ds {

/* Call from setUp(): resets ArduinoFake, captures Serial, and puts delay(),
 * delayMicroseconds(), millis() and micros() on the socket clock. */
inline void install_fakes() {
    using namespace fakeit;
    ArduinoFakeReset();
    captured_frames.clear();
    capture_serial_writes();
    When(Method(ArduinoFake(Serial), flush)).AlwaysReturn();
    When(Method(ArduinoFake(), delayMicroseconds)).AlwaysDo([](unsigned int us) { elapse_us(us); });
    When(Method(ArduinoFake(), delay)).AlwaysDo([](unsigned long ms) { elapse_us((uint64_t)ms * 1000ULL); });
    When(Method(ArduinoFake(), millis)).AlwaysDo([]() -> unsigned long { return (unsigned long)(now_us() / 1000ULL); });
    When(Method(ArduinoFake(), micros)).AlwaysDo([]() -> unsigned long { return (unsigned long)now_us(); });
}

/* A pin map as the host sends it (firestarter_app database.get_bus_config),
 * with address_mask and matching_lines derived as command_decoder.c derives
 * them. `lines` lists the bus line of A0, A1, ... */
inline bus_config_t pin_map(std::initializer_list<uint8_t> lines, uint8_t rw_line = 0xFF, uint8_t vpp_line = 0xFF,
                            uint32_t static_high_mask = 0) {
    bus_config_t bus;
    memset(&bus, 0, sizeof(bus));
    memset(bus.address_lines, 0xFF, sizeof(bus.address_lines));
    uint8_t count = 0;
    for (uint8_t line : lines) {
        bus.address_lines[count] = line;
        bus.address_mask |= (uint32_t)1 << line;
        if (bus.matching_lines == count && line == count) {
            bus.matching_lines = count + 1;
        }
        count++;
    }
    bus.rw_line = rw_line;
    bus.vpp_line = vpp_line;
    bus.static_high_mask = static_high_mask;
    return bus;
}

/* A handle as the host sends it. */
inline firestarter_handle_t make_handle(uint8_t protocol, uint8_t cmd, uint8_t pins, uint32_t mem_size,
                                        const bus_config_t& bus) {
    firestarter_handle_t h;
    memset(&h, 0, sizeof(h));
    h.protocol = protocol;
    h.cmd = cmd;
    h.pins = pins;
    h.mem_size = mem_size;
    h.bus_config = bus;
    h.response_code = RESPONSE_CODE_OK;
    return h;
}

/* What command_done() in firestarter.cpp does to the shield. */
inline void command_done(firestarter_handle_t* h) {
    rurp_set_control_pin(CHIP_ENABLE, 1);
    rurp_write_to_register(CONTROL_REGISTER, 0x00);
    rurp_write_to_register(LEAST_SIGNIFICANT_BYTE, 0x00);
    rurp_write_to_register(MOST_SIGNIFICANT_BYTE, 0x00);
    h->cmd = CMD_IDLE;
}

/* Runs one command like firestarter.cpp: configure, the INIT step once, the
 * MAIN step once for each block of `data` (or once when there is no data),
 * the END step, and command_done(). An ERROR stops it; END then does not run.
 * Returns the last response code. */
inline uint8_t run(firestarter_handle_t* h, uint32_t start, const uint8_t* data, uint32_t len,
                   uint32_t block = DATA_BUFFER_SIZE) {
    configure_memory(h);
    bool failed = h->response_code == RESPONSE_CODE_ERROR;
    if (!failed && h->firestarter_operation_init) {
        h->firestarter_operation_init(h);
        failed = h->response_code == RESPONSE_CODE_ERROR;
    }
    if (!failed && h->firestarter_operation_main) {
        if (data == nullptr || len == 0) {
            h->address = start;
            h->firestarter_operation_main(h);
            failed = h->response_code == RESPONSE_CODE_ERROR;
        }
        for (uint32_t off = 0; data != nullptr && off < len && !failed; off += block) {
            uint32_t n = len - off < block ? len - off : block;
            h->address = start + off;
            h->data_size = n;
            memcpy(h->data_buffer, data + off, n);
            h->firestarter_operation_main(h);
            failed = h->response_code == RESPONSE_CODE_ERROR;
        }
    }
    if (!failed && h->firestarter_operation_end) {
        h->firestarter_operation_end(h);
    }
    uint8_t rc = h->response_code;
    record_end_state();
    command_done(h);
    return rc;
}

inline std::vector<uint8_t> sent_ids() {
    std::vector<uint8_t> ids;
    captured_frame_ids(&ids);
    return ids;
}

inline bool sent(uint8_t id) {
    return ids_contains(sent_ids(), id);
}

/* The params of the first frame with `id`. False when no such frame was sent. */
inline bool sent_params(uint8_t id, std::vector<uint8_t>* out) {
    std::vector<uint8_t> ids = sent_ids();
    std::vector<std::vector<uint8_t>> params;
    captured_frame_params(&params);
    for (size_t i = 0; i < ids.size() && i < params.size(); i++) {
        if (ids[i] == id) {
            *out = params[i];
            return true;
        }
    }
    return false;
}

/* The FIRMWARE violations of chip whose key is not in tracked (keys separated
 * by spaces). An empty string when there is none. */
inline std::string untracked_violations(const Chip& chip, const char* tracked) {
    const std::string list = std::string(" ") + tracked + " ";
    std::string out;
    for (const Violation& v : chip.violations) {
        if (v.category == FIRMWARE && list.find(" " + v.key + " ") == std::string::npos) {
            out += "[" + v.key + "] " + v.rule + "; ";
        }
    }
    return out;
}

inline std::string ids_text() {
    std::string out = "messages sent:";
    for (uint8_t id : sent_ids()) {
        char b[8];
        snprintf(b, sizeof(b), " 0x%02X", id);
        out += b;
    }
    return out;
}

}  // namespace ds

/*
 * Known failures: a test that the current system fails because it does not do
 * what the datasheet requires. A datasheet rule is a hard rule: the test keeps
 * its strict assertion until the firmware (or the shield) is fixed. Each known
 * failure has a GitHub issue in henols/firestarter, and DATASHEET_TESTS.md
 * lists them.
 *
 * DS_KNOWN_FAILURES=0 (the default, used by [env:native] and by the release
 * CI): the test is reported as IGNORED with its issue and reason, so a
 * release is possible.
 * DS_KNOWN_FAILURES=1 ([env:native_ds_strict]): the test runs and fails until
 * the fix.
 *
 * Put DS_KNOWN_FAILURE("#NNN", "reason") on the first line of the test body.
 * Name every issue whose rule the test breaks: "#NNN #MMM".
 * When a fix makes the test pass in native_ds_strict, remove the line and
 * close the issue.
 */
#ifndef DS_KNOWN_FAILURES
#define DS_KNOWN_FAILURES 0
#endif

#define DS_KNOWN_FAILURE(issues, reason)                                                           \
    do {                                                                                           \
        if (!(DS_KNOWN_FAILURES)) {                                                                \
            TEST_IGNORE_MESSAGE("known datasheet divergence (henols/firestarter " issues "): " reason \
                                " (run pio test -e native_ds_strict)");                            \
        }                                                                                          \
    } while (0)

/* A guard test for a known failure. It runs in every CI. It asserts the
 * parts of the scenario that the firmware does correctly, and that each
 * FIRMWARE violation is one that the issue tracks. A new violation fails the
 * guard, so a known failure cannot hide a regression. The guard does not
 * replace the strict test: that test keeps DS_ASSERT_NO_VIOLATIONS.
 * issues: "#NNN #MMM". tracked: the rule keys of those issues, separated by
 * spaces. */
#define DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, tracked)                                      \
    do {                                                                                          \
        const std::string _u = ds::untracked_violations((chip), (tracked));                       \
        TEST_ASSERT_TRUE_MESSAGE(_u.empty(), (std::string("violations that ") + issues +           \
                                              " do not track: " + _u).c_str());                   \
    } while (0)

/* The model saw no break of a datasheet rule that software can correct. */
#define DS_ASSERT_NO_VIOLATIONS(chip) \
    TEST_ASSERT_TRUE_MESSAGE((chip).count(ds::FIRMWARE) == 0, (chip).violations_text(ds::FIRMWARE).c_str())

/* The model saw no datasheet rule that the shield cannot meet. A test that
 * asserts this is a known failure with its own issue: only a new shield can
 * make it pass. */
#define DS_ASSERT_NO_HARDWARE_LIMITS(chip) \
    TEST_ASSERT_TRUE_MESSAGE((chip).count(ds::HARDWARE) == 0, (chip).violations_text(ds::HARDWARE).c_str())

/* No high voltage reached a pin that the fixture does not route it to. */
#define DS_ASSERT_NO_STRAY_HIGH_VOLTAGE()                                     \
    do {                                                                      \
        std::string _t;                                                       \
        TEST_ASSERT_FALSE_MESSAGE(ds::stray_high_voltage(&_t), _t.c_str());   \
    } while (0)
