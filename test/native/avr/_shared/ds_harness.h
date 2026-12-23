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

#include <string>
#include <vector>

#include "ds_filter.h"
#include "ds_models/pinout.h"
#include "ds_shared.h"
#include "ds_socket.h"
#include "firestarter.h"
#include "frame_capture.h"
#include "memory.h"
#include "pin_map.h"
#include "messages.h"
#include "operation_utils.h"
#include "eprom_operations.h"
#include "proto_constants.h"

namespace ds {

/* The Arduino functions of the suites. delay(), delayMicroseconds(), millis()
 * and micros() use the socket clock directly. A fakeit stub would record each
 * call, and the polling loops of an erase make millions of calls. The other
 * functions go to the ArduinoFake mock as before. */
struct DsClock : FunctionFake {
    static FunctionFake& m() { return getArduinoFakeContext()->Mocks->Function.get(); }

    unsigned long millis(void) override { return (unsigned long)(now_us() / 1000ULL); }
    unsigned long micros(void) override { return (unsigned long)now_us(); }
    void delay(unsigned long ms) override { elapse_us((uint64_t)ms * 1000ULL); }
    void delayMicroseconds(unsigned int us) override { elapse_us(us); }

    void init(void) override { m().init(); }
    void loop(void) override { m().loop(); }
    void setup(void) override { m().setup(); }
    void pinMode(uint8_t p, uint8_t v) override { m().pinMode(p, v); }
    void digitalWrite(uint8_t p, uint8_t v) override { m().digitalWrite(p, v); }
    int digitalRead(uint8_t p) override { return m().digitalRead(p); }
    int analogRead(uint8_t p) override { return m().analogRead(p); }
    void analogReference(uint8_t v) override { m().analogReference(v); }
    void analogWrite(uint8_t p, int v) override { m().analogWrite(p, v); }
    unsigned long pulseIn(uint8_t p, uint8_t s, unsigned long t) override { return m().pulseIn(p, s, t); }
    unsigned long pulseInLong(uint8_t p, uint8_t s, unsigned long t) override { return m().pulseInLong(p, s, t); }
    void shiftOut(uint8_t d, uint8_t c, uint8_t o, uint8_t v) override { m().shiftOut(d, c, o, v); }
    uint8_t shiftIn(uint8_t d, uint8_t c, uint8_t o) override { return m().shiftIn(d, c, o); }
    void detachInterrupt(uint8_t i) override { m().detachInterrupt(i); }
    void attachInterrupt(uint8_t i, void (*f)(void), int mode) override { m().attachInterrupt(i, f, mode); }
    void cli() override { m().cli(); }
    void sei() override { m().sei(); }
    void tone(uint8_t p, unsigned int f, unsigned long d) override { m().tone(p, f, d); }
    void noTone(uint8_t p) override { m().noTone(p); }
    long random(long a) override { return m().random(a); }
    long random(long a, long b) override { return m().random(a, b); }
    void randomSeed(unsigned long s) override { m().randomSeed(s); }
    long map(long x, long a, long b, long c, long d) override { return m().map(x, a, b, c, d); }
    void yield() override { m().yield(); }
};

/* The host side of the serial line: an "OK" (the ACK of the host) each time
 * that the firmware waits for one (operation_utils.cpp op_wait_for_ack and
 * op_get_message). */
inline size_t& host_ack_pos() {
    static size_t pos = 0;
    return pos;
}

/* Call from setUp(): resets ArduinoFake, captures Serial, puts delay(),
 * delayMicroseconds(), millis() and micros() on the socket clock, and lets
 * the host answer "OK". */
inline void install_fakes() {
    using namespace fakeit;
    static DsClock clock;
    ArduinoFakeReset();
    /* After the reset: ArduinoFakeReset() makes a new Instances table. */
    getArduinoFakeContext()->Instances->Function = &clock;
    captured_frames.clear();
    capture_serial_writes();
    When(Method(ArduinoFake(Serial), flush)).AlwaysReturn();
    host_ack_pos() = 0;
    When(Method(ArduinoFake(Serial), available)).AlwaysReturn(2);
    When(Method(ArduinoFake(Serial), peek)).AlwaysDo([]() { return (int)"OK"[host_ack_pos() % 2]; });
    When(Method(ArduinoFake(Serial), read)).AlwaysDo([]() { return (int)"OK"[host_ack_pos()++ % 2]; });
}

/* The flags that the host database sends for a part (firestarter_app
 * database.py convert_to_programmer and erase_support.py erase_accepted):
 * FLAG_CAN_ERASE for an EEPROM or Flash/EEPROM row, except algorithm 5
 * (page flash) and the DIP24_2816 pin map. */
static const uint16_t DB_FLAGS_NONE = 0;              /* UV EPROM, SRAM, algorithm 5 */
static const uint16_t DB_FLAGS_ERASABLE = FLAG_CAN_ERASE; /* EEPROM, Flash/EEPROM */

/* A handle as the host sends it. db_flags: the flags of the part's database
 * row (DB_FLAGS_NONE or DB_FLAGS_ERASABLE). A test adds the flags of an
 * option (for example FLAG_SKIP_SDP_UNLOCK) to ctrl_flags. */
inline firestarter_handle_t make_handle(uint8_t protocol, uint8_t cmd, uint8_t pins, uint32_t mem_size,
                                        const bus_config_t& bus, uint16_t db_flags) {
    firestarter_handle_t h;
    memset(&h, 0, sizeof(h));
    h.protocol = protocol;
    h.cmd = cmd;
    h.pins = pins;
    h.mem_size = mem_size;
    h.bus_config = bus;
    h.ctrl_flags = db_flags;
    h.response_code = RESPONSE_CODE_OK;
    return h;
}

/* What command_done() in firestarter.cpp does to the shield. */
inline void command_done(firestarter_handle_t* h) {
    rurp_chip_disable();
    rurp_write_to_register(CONTROL_REGISTER, 0x00);
    rurp_write_to_register(LEAST_SIGNIFICANT_BYTE, 0x00);
    rurp_write_to_register(MOST_SIGNIFICANT_BYTE, 0x00);
    h->cmd = CMD_IDLE;
}

/* One pass of the command switch of firestarter.cpp loop() for a command
 * without data frames. Returns true when the command is finished. */
inline bool dispatch(firestarter_handle_t* h) {
    h->response_code = RESPONSE_CODE_OK;
    switch (h->cmd) {
        case CMD_READ:
            return eprom_read(h);
        case CMD_ERASE:
            return eprom_erase(h);
        case CMD_CHECK_CHIP_ID:
            return eprom_check_chip_id(h);
        default: /* CMD_SDP_UNLOCK, CMD_SDP_LOCK, CMD_LOCK_STATUS, CMD_RAM_TEST */
            return op_execute_simple_operation(h);
    }
}

/* Runs one command like firestarter.cpp, then command_done().
 *   A command without data (no `data`): the real entry point with its gates
 *   (eprom_erase, eprom_check_chip_id, eprom_read, or
 *   op_execute_simple_operation), called again until it is finished, as
 *   loop() does. The host answers "OK" to each ACK wait.
 *   CMD_WRITE: configure, the INIT step, the MAIN step for each block of
 *   `data`, the END step. An ERROR stops it; END then does not run. The data
 *   frames of the host are not simulated, so the write steps are called
 *   directly; eprom_write() has no gate of its own.
 * The VPP measurement reads the handle's vpp_mv (when not 0): the voltages
 * are always correct. After the handler, the
 * attached model checks the end of the algorithm (Chip::finish).
 * Returns the last response code. */
/* The memory of the attached part at the start of the last write (see
 * assert_holds). Empty when the part has no memory() array. */
inline std::vector<uint8_t>& memory_before_write() {
    static std::vector<uint8_t> before;
    return before;
}

inline uint8_t run(firestarter_handle_t* h, uint32_t start, const uint8_t* data, uint32_t len,
                   uint32_t block = DATA_BUFFER_SIZE) {
    if (data != nullptr && len != 0) {
        const std::vector<uint8_t>* mem = attached() ? attached()->memory() : nullptr;
        memory_before_write() = mem ? *mem : std::vector<uint8_t>();
    }
    if (h->vpp_mv != 0) {
        set_rail_reading_mv(h->vpp_mv);
    }
    configure_memory(h);
    bool failed = h->response_code == RESPONSE_CODE_ERROR;
    if (!failed && (data == nullptr || len == 0)) {
        h->address = start;
        bool finished = false;
        for (uint32_t calls = 0; !finished && calls < 1000000; calls++) {
            finished = dispatch(h);
        }
        /* A liveness guard of the harness, not a datasheet rule. */
        TEST_ASSERT_TRUE_MESSAGE(finished, "the command did not finish in 1000000 loop() passes");
        uint8_t rc = h->response_code;
        if (attached()) {
            attached()->finish(now_us());
        }
        command_done(h);
        return rc;
    }
    if (!failed && h->firestarter_operation_init) {
        h->firestarter_operation_init(h);
        failed = h->response_code == RESPONSE_CODE_ERROR;
    }
    if (!failed && h->firestarter_operation_main) {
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
    if (attached()) {
        attached()->finish(now_us());
    }
    command_done(h);
    return rc;
}

/* The test data: the byte at offset i of a write. */
inline uint8_t pattern(uint32_t i) {
    return (uint8_t)(i * 97u + 1u);
}

inline std::vector<uint8_t> pattern_bytes(uint32_t len) {
    std::vector<uint8_t> data(len);
    for (uint32_t i = 0; i < len; i++) {
        data[i] = pattern(i);
    }
    return data;
}

/* Runs the command with len bytes of pattern() from start. */
inline uint8_t write_pattern(firestarter_handle_t* h, uint32_t start, uint32_t len) {
    const std::vector<uint8_t> data = pattern_bytes(len);
    return run(h, start, data.data(), len);
}

/* The part holds len bytes of pattern() from start, and the last write
 * changed no byte outside that range: a write cycle stores only at its own
 * address. */
inline void assert_holds(const std::vector<uint8_t>& mem, uint32_t start, uint32_t len,
                         const char* message = "the part must hold the written byte") {
    for (uint32_t i = 0; i < len; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(pattern(i), mem[start + i], message);
    }
    const std::vector<uint8_t>& before = memory_before_write();
    if (before.size() != mem.size()) {
        return;
    }
    for (uint32_t a = 0; a < mem.size(); a++) {
        if ((a < start || a >= start + len) && mem[a] != before[a]) {
            char b[160];
            snprintf(b, sizeof(b), "the write changed %05lXh (outside %05lXh-%05lXh) from %02Xh to %02Xh",
                     (unsigned long)a, (unsigned long)start, (unsigned long)(start + len - 1), before[a], mem[a]);
            TEST_FAIL_MESSAGE(b);
        }
    }
}

/* A byte for each address: the low, middle and high address bytes, each
 * turned by a different count, XOR 5Ah. A change of any one address bit
 * changes one bit of the byte. So a stuck, open or swapped address line
 * gives wrong data in a read test. */
inline uint8_t address_pattern(uint32_t a) {
    const uint8_t b0 = (uint8_t)a;
    const uint8_t b1 = (uint8_t)(a >> 8);
    const uint8_t b2 = (uint8_t)(a >> 16);
    return (uint8_t)(b0 ^ (uint8_t)((b1 << 1) | (b1 >> 7)) ^ (uint8_t)((b2 << 2) | (b2 >> 6)) ^ 0x5A);
}

/* The bytes of every MSG_DATA_CHUNK frame of a CMD_READ, in order. The
 * frames only carry the data: no check uses a message id. */
inline std::vector<uint8_t> read_back() {
    std::vector<uint8_t> ids;
    captured_frame_ids(&ids);
    std::vector<std::vector<uint8_t>> params;
    captured_frame_params(&params);
    std::vector<uint8_t> out;
    for (size_t i = 0; i < ids.size() && i < params.size(); i++) {
        if (ids[i] == MSG_DATA_CHUNK) {
            out.insert(out.end(), params[i].begin(), params[i].end());
        }
    }
    return out;
}

/* A read test: the response code, the bytes that the part held, and the
 * bytes that the host got. */
struct ReadResult {
    uint8_t rc;
    std::vector<uint8_t> held;
    std::vector<uint8_t> got;
};

/* Fills the part with address_pattern() and runs the CMD_READ of h from
 * address 0 to the end of the row. */
inline ReadResult read_seeded(std::vector<uint8_t>& mem, firestarter_handle_t* h) {
    for (uint32_t a = 0; a < mem.size(); a++) {
        mem[a] = address_pattern(a);
    }
    ReadResult r;
    r.held = mem;
    captured_frames.clear();
    r.rc = run(h, 0, nullptr, 0);
    r.got = read_back();
    return r;
}

/* The bus that connects the part to the socket: the datasheet pinout of the
 * spec (part_bus), or the row's bus for a part whose datasheet has no DIP
 * drawing. A suite attaches the model with it and gives the firmware the
 * row: a row that differs from the datasheet gives wrong data. */
template <class Spec, class Row>
inline bus_config_t wiring(const Spec& spec, const Row& row) {
    return spec.pinout.cite ? part_bus(spec.pinout) : row.bus;
}

/* The row puts each address line, /WE, VPP and each line that it holds high
 * on the pin that the DIP drawing of the datasheet gives (check_pinout). A
 * difference at a pin that no row can serve (shield_cannot_serve) is a
 * HARDWARE warning with the shield issue `hardware_issues` ("#NNN"), as
 * DS_WARN_HARDWARE_LIMITS prints it. With no shield issue it fails. */
template <class Spec, class Row>
inline void assert_pin_map(const Spec& spec, const Row& row, const char* hardware_issues = nullptr) {
    TEST_ASSERT_NOT_NULL_MESSAGE(spec.pinout.cite, "the spec has no DIP pinout");
    std::vector<std::string> hw;
    const std::vector<std::string> v = check_row_pinout(spec.pinout, row, &hw);
    const std::string cite(spec.pinout.cite);
    if (!v.empty()) {
        TEST_FAIL_MESSAGE((cite + ": " + joined(v) + (hw.empty() ? "" : "; HARDWARE: " + joined(hw))).c_str());
    }
    if (!hw.empty()) {
        TEST_ASSERT_NOT_NULL_MESSAGE(hardware_issues,
                                     (cite + ": no row can serve these pins, and no shield issue is given: " +
                                      joined(hw)).c_str());
        TEST_MESSAGE((std::string("WARNING (henols/firestarter ") + hardware_issues + ", HARDWARE): " + cite + ": " +
                      joined(hw)).c_str());
    }
}

/* The citation of a read test: the truth table of the spec, else the part. */
template <class Spec>
inline const char* read_cite(const Spec& spec) {
    return spec.truth.cite ? spec.truth.cite : spec.part;
}

/* The host got the len bytes of the row, and each byte is the byte that the
 * part holds at its address. An address past the end of the part wraps, as
 * the address pins of the part do. */
inline void assert_read_matches(const ReadResult& r, uint32_t len, const char* cite) {
    TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, r.rc, "the read must end without an error");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(len, (uint32_t)r.got.size(), "the host must get each byte of the row");
    for (uint32_t i = 0; i < len; i++) {
        const uint8_t want = r.held[i % r.held.size()];
        if (r.got[i] != want) {
            char b[200];
            snprintf(b, sizeof(b), "%s: the host got %02Xh at %05lXh, the part holds %02Xh", cite, r.got[i],
                     (unsigned long)i, want);
            TEST_FAIL_MESSAGE(b);
        }
    }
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
 * the fix. [env:native_ds_rev01] runs the suites on a Rev 0/1 shield. Its
 * strict run adds the flag with PLATFORMIO_BUILD_FLAGS (DS_STRICT_RUN).
 *
 * Put DS_KNOWN_FAILURE("#NNN", "reason") on the first line of the test body.
 * Name every issue whose rule the test breaks: "#NNN #MMM".
 * When a fix makes the test pass in native_ds_strict, remove the line and
 * close the issue.
 */
#ifndef DS_KNOWN_FAILURES
#define DS_KNOWN_FAILURES 0
#endif

/* The strict run of this build. */
#ifdef DS_SHIELD_REV01
#define DS_STRICT_RUN "PLATFORMIO_BUILD_FLAGS=-DDS_KNOWN_FAILURES=1 pio test -e native_ds_rev01"
#else
#define DS_STRICT_RUN "pio test -e native_ds_strict"
#endif

#define DS_KNOWN_FAILURE(issues, reason)                                                           \
    do {                                                                                           \
        if (!(DS_KNOWN_FAILURES)) {                                                                \
            TEST_IGNORE_MESSAGE("known datasheet divergence (henols/firestarter " issues "): " reason \
                                " (run " DS_STRICT_RUN ")");                                       \
        }                                                                                          \
    } while (0)

/* The shields of a known failure that only some revisions have (for example
 * a host pin map that gives a 24-pin part no VCC on Rev 2.x). A limit
 * that only a shield change can remove is a warning, not a known failure. */
#define DS_REV2 (1u << ds::SHIELD_REV_2_2)
#define DS_REV01 (1u << ds::SHIELD_REV_1)

/* A known failure on the shields in the mask `shields` only. On another
 * shield the test runs as a normal test. */
#define DS_KNOWN_FAILURE_ON(shields, issues, reason)                                               \
    do {                                                                                           \
        if (((shields) >> ds::kBuildShield) & 1u) {                                                \
            DS_KNOWN_FAILURE(issues, reason);                                                      \
        }                                                                                          \
    } while (0)

/* The issue text `s` on a Rev 2.x build, and nothing on a Rev 0/1 build. Use
 * it in the issue list of a known failure (all revisions) that breaks one
 * more rule on Rev 2.x only: DS_KNOWN_FAILURE("#NNN" DS_ON_REV2("#MMM"), ...). */
#ifdef DS_SHIELD_REV01
#define DS_ON_REV2(s) ""
#else
#define DS_ON_REV2(s) " " s
#endif

/* A guard test for a known failure. It runs in every CI. It asserts the
 * parts of the scenario that the firmware does correctly, and that each
 * FIRMWARE violation is one that the issue tracks. A new violation fails the
 * guard, so a known failure cannot hide a regression. The guard does not
 * replace the strict test: that test keeps DS_ASSERT_NO_VIOLATIONS.
 * issues: "#NNN #MMM". tracked: the rule keys of those issues, separated by
 * spaces. */
#define DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, issues, tracked)                                      \
    do {                                                                                          \
        DS_ASSERT_HARDWARE_WARNED(chip);                                                          \
        const std::string _u = ds::untracked_violations((chip), (tracked));                       \
        TEST_ASSERT_TRUE_MESSAGE(_u.empty(), (std::string("violations that ") + issues +           \
                                              " do not track: " + _u).c_str());                   \
    } while (0)

/* The firmware did not report an error. The message lists the messages sent. */
#define DS_ASSERT_OK(rc) TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, (rc), ds::ids_text().c_str())

/* The model saw no break of a datasheet rule that software can correct. */
#define DS_ASSERT_NO_VIOLATIONS(chip)                                                                         \
    do {                                                                                                      \
        DS_ASSERT_HARDWARE_WARNED(chip);                                                                      \
        TEST_ASSERT_TRUE_MESSAGE((chip).count(ds::FIRMWARE) == 0, (chip).violations_text(ds::FIRMWARE).c_str()); \
    } while (0)

/* A HARDWARE rule is a warning, and a warning must be printed: a test with a
 * HARDWARE rule calls DS_WARN_HARDWARE_LIMITS before it checks the
 * violations. */
#define DS_ASSERT_HARDWARE_WARNED(chip)                                                                       \
    TEST_ASSERT_TRUE_MESSAGE((chip).count(ds::HARDWARE) == 0 || (chip).hardware_warned,                       \
                             (std::string("HARDWARE rules with no warning (DS_WARN_HARDWARE_LIMITS): ") +     \
                              (chip).violations_text(ds::HARDWARE)).c_str())

/* HARDWARE rules: datasheet rules that only a shield change can meet (for
 * example a VCC other than 5 V). The models keep them, and the tests run
 * them, but a HARDWARE rule is a WARNING, not a failure: the test prints each
 * one with its shield issue and passes. A limit of the hardware is not a
 * defect of the protocol, so it is never a DS_KNOWN_FAILURE. issues: "#NNN". */
#define DS_WARN_HARDWARE_LIMITS(chip, issues)                                                      \
    do {                                                                                           \
        (chip).hardware_warned = true;                                                             \
        if ((chip).count(ds::HARDWARE) != 0) {                                                     \
            TEST_MESSAGE((std::string("WARNING (henols/firestarter ") + issues +                   \
                          ", HARDWARE): " + (chip).violations_text(ds::HARDWARE)).c_str());        \
        }                                                                                          \
    } while (0)
