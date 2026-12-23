/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The base tests of the firmware suites (test_ds_*). Each type of operation
 * (write, read, erase, chip ID, lock status, and the commands with no data)
 * has one base test here. A suite gives:
 *
 *   - the model of the part, with any state that the test needs before the
 *     command (for example SDP on, a byte that needs three pulses),
 *   - the bus configuration (Target): the protocol, the pin map that the host
 *     sends for the row, the wiring of the part and the row fields,
 *   - what the run must show (Expect): strict, or the guard of a known
 *     failure.
 *
 * The base test runs the command through the virtual socket and makes the
 * checks that every test of that operation makes, in one order (check()).
 * A test then adds only the checks that are its own.
 *
 * The shield layer (ds_shields.h) runs each test on each shield.
 */

#pragma once

#include <string.h>

#include <string>
#include <vector>

#include "ds_harness.h"
#include "ds_shields.h"
#include "host_pin_maps.h"

namespace ds {

/* ---- The bus configuration of a command --------------------------------- */

/* A command as the host sends it for a database row: every field of the
 * memory payload, for each command of the row. */
struct Target {
    uint8_t protocol;
    uint8_t pins;          /* the package: 24, 28 or 32 */
    bus_config_t bus;      /* the pin map that the host sends */
    bus_config_t part_bus; /* the bus lines of the pins of the part (default: bus) */
    uint32_t mem_size;     /* the size of a write, erase or chip ID command (0: the size of the part) */
    uint32_t row_size;     /* the size of the row: the bytes of a read */
    uint16_t db_flags;     /* the flags of the row (ds_harness.h) */
    uint16_t erase_flags;  /* the flags of an erase command */
    uint16_t ctrl_flags;   /* the flags of an option, for example FLAG_SKIP_SDP_UNLOCK */
    uint16_t vpp_mv;       /* the database VPP (0: none) */
    uint32_t pulse_us;     /* the database pulse (0: the handler default) */
    uint16_t page_size;    /* the database page size (0: none) */
    bool read_after;       /* one read of the part after the command, as the next command makes it */

    Target& vpp(uint16_t mv) {
        vpp_mv = mv;
        return *this;
    }
    Target& pulse(uint32_t us) {
        pulse_us = us;
        return *this;
    }
    Target& page(uint16_t size) {
        page_size = size;
        return *this;
    }
    Target& flags(uint16_t f) {
        ctrl_flags = (uint16_t)(ctrl_flags | f);
        return *this;
    }
    Target& erase_with(uint16_t f) {
        erase_flags = f;
        return *this;
    }
    Target& wired(const bus_config_t& part) {
        part_bus = part;
        return *this;
    }
    Target& size(uint32_t bytes) {
        mem_size = bytes;
        row_size = bytes;
        return *this;
    }
    Target& then_read() {
        read_after = true;
        return *this;
    }
};

/* The command of a database row, with the part wired as the host map says. */
inline Target row_target(uint8_t protocol, const HostRow& row, uint16_t db_flags) {
    Target t;
    memset(&t, 0, sizeof(t));
    t.protocol = protocol;
    t.pins = row.pins;
    t.bus = row.bus;
    t.part_bus = row.bus;
    t.row_size = row.size;
    t.db_flags = db_flags;
    t.erase_flags = db_flags;
    return t;
}

/* The command as the host sends it for the part that is attached. A read
 * reads the row. */
inline firestarter_handle_t next_command(const Chip& chip, const Target& t, uint8_t cmd) {
    const std::vector<uint8_t>* mem = chip.memory();
    uint32_t size = t.row_size;
    if (cmd != CMD_READ) {
        size = t.mem_size ? t.mem_size : (mem ? (uint32_t)mem->size() : t.row_size);
    }
    firestarter_handle_t h =
        make_handle(t.protocol, cmd, t.pins, size, t.bus, cmd == CMD_ERASE ? t.erase_flags : t.db_flags);
    h.ctrl_flags = (uint16_t)(h.ctrl_flags | t.ctrl_flags);
    h.vpp_mv = t.vpp_mv;
    h.pulse_delay = t.pulse_us;
    h.page_size = t.page_size;
    return h;
}

/* Attaches the part to the socket and gives the first command. */
inline firestarter_handle_t command(Chip& chip, const Target& t, uint8_t cmd) {
    attach(&chip, t.part_bus, t.pins);
    return next_command(chip, t, cmd);
}

/* The read of the next command, when the target asks for it. The model
 * checks some times (for example the pause after a product ID exit) only at
 * the next access. */
inline void next_access(Chip& chip, const Target& t) {
    if (t.read_after) {
        elapse_us(1);
        chip.read(0, now_us());
    }
}

/* Runs a command with no data from `start`, then next_access(). */
inline uint8_t run_command(Chip& chip, const Target& t, firestarter_handle_t* h, uint32_t start = 0) {
    const uint8_t rc = run(h, start, nullptr, 0);
    next_access(chip, t);
    return rc;
}

/* ---- What a run must show ----------------------------------------------- */

enum Result {
    RESULT_OK,    /* the firmware reports no error */
    RESULT_FAILS, /* the firmware reports an error: the datasheet flow ends at FAIL */
    RESULT_ANY,   /* either: the test checks the data only after a pass */
};

/* A strict test (the default) asserts that the model saw no FIRMWARE rule
 * break. The guard of a known failure (guard()) asserts that each FIRMWARE
 * rule break has a key that the issues track. */
struct Expect {
    const char* issues = nullptr;   /* the guard: the issues of the known failure */
    const char* tracked = nullptr;  /* the guard: the rule keys that the issues track (nullptr: strict) */
    const char* hardware = nullptr; /* the issue of the HARDWARE rules that the test prints as a warning */
    Result result = RESULT_OK;
    bool data = true;               /* check the data after a pass */
    const char* cite = nullptr;     /* the source of the result and data checks */

    static Expect guard(const char* issues, const char* tracked) {
        Expect e;
        e.issues = issues;
        e.tracked = tracked;
        return e;
    }
    Expect& warn(const char* issue) {
        hardware = issue;
        return *this;
    }
    Expect& fails() {
        result = RESULT_FAILS;
        return *this;
    }
    Expect& any() {
        result = RESULT_ANY;
        return *this;
    }
    Expect& no_data() {
        data = false;
        return *this;
    }
    Expect& source(const char* c) {
        cite = c;
        return *this;
    }
    /* A guard that checks only the rule keys: the strict test checks the
     * result. */
    Expect& tracked_only() {
        result = RESULT_ANY;
        data = false;
        return *this;
    }
};

/* The checks of every run, in this order: the HARDWARE warning, the rule
 * breaks, the result. */
inline void check(Chip& chip, uint8_t rc, const Expect& e) {
    if (e.hardware) {
        DS_WARN_HARDWARE_LIMITS(chip, e.hardware);
    }
    if (e.tracked) {
        DS_ASSERT_ONLY_TRACKED_VIOLATIONS(chip, e.issues, e.tracked);
    } else {
        DS_ASSERT_NO_VIOLATIONS(chip);
    }
    const bool failed = rc == RESPONSE_CODE_ERROR;
    if ((e.result == RESULT_OK && failed) || (e.result == RESULT_FAILS && !failed)) {
        /* The message lists each frame that the firmware sent: build it only
         * for a failure. */
        const std::string msg = e.cite ? std::string(e.cite) + ". " + ids_text() : ids_text();
        if (e.result == RESULT_OK) {
            TEST_ASSERT_NOT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, msg.c_str());
        } else {
            TEST_ASSERT_EQUAL_MESSAGE(RESPONSE_CODE_ERROR, rc, msg.c_str());
        }
    }
}

/* The data is checked when the expectation asks for it and the firmware
 * reported a pass. */
inline bool check_data(const Expect& e, uint8_t rc) {
    return e.data && rc != RESPONSE_CODE_ERROR;
}

/* ---- The base tests ------------------------------------------------------ */

/* Write: `len` bytes of pattern() at `start`. After a pass the part holds
 * each byte, and no byte outside the range changed (assert_holds). */
inline uint8_t base_write(Chip& chip, const Target& t, uint32_t start, uint32_t len, const Expect& e = Expect()) {
    firestarter_handle_t h = command(chip, t, CMD_WRITE);
    h.address = start; /* the command frame carries the start address (command_decoder.c) */
    const uint8_t rc = write_pattern(&h, start, len);
    next_access(chip, t);
    check(chip, rc, e);
    if (check_data(e, rc)) {
        assert_holds(*chip.memory(), start, len, e.cite ? e.cite : "the part must hold the written byte");
    }
    return rc;
}

/* Read: the part holds address_pattern(), and the host reads the row. After
 * a pass the host got each byte that the part holds at its address
 * (assert_read_matches). `cite`: the read row of the mode table. */
inline ReadResult base_read(Chip& chip, const Target& t, const char* cite, const Expect& e = Expect()) {
    firestarter_handle_t h = command(chip, t, CMD_READ);
    const ReadResult r = read_seeded(*chip.mutable_memory(), &h);
    next_access(chip, t);
    check(chip, r.rc, e);
    if (check_data(e, r.rc)) {
        assert_read_matches(r, t.row_size, cite);
    }
    return r;
}

/* The bytes of the part that are not FFh fail the test. */
inline void assert_blank(const std::vector<uint8_t>& mem, const char* cite) {
    for (uint32_t a = 0; a < mem.size(); a++) {
        if (mem[a] != 0xFF) {
            char msg[200];
            snprintf(msg, sizeof(msg), "%s: after the erase the byte at %05lXh is %02Xh, not FFh",
                     cite ? cite : "the erase", (unsigned long)a, mem[a]);
            TEST_FAIL_MESSAGE(msg);
        }
    }
}

/* Erase: the part holds `fill` in every byte, and the erase command starts
 * at `start`. After a pass every byte is FFh. A test that erases a part of
 * the array (a sector) gives no_data() and checks the bytes itself. */
inline uint8_t base_erase(Chip& chip, const Target& t, uint8_t fill, const Expect& e = Expect(), uint32_t start = 0) {
    std::vector<uint8_t>& mem = *chip.mutable_memory();
    memset(mem.data(), fill, mem.size());
    firestarter_handle_t h = command(chip, t, CMD_ERASE);
    const uint8_t rc = run_command(chip, t, &h, start);
    check(chip, rc, e);
    if (check_data(e, rc)) {
        assert_blank(*chip.memory(), e.cite);
    }
    return rc;
}

/* A command with no data and no result data (SDP lock and unlock). `id`:
 * the chip ID that the command frame carries. */
inline uint8_t base_command(Chip& chip, const Target& t, uint8_t cmd, const Expect& e = Expect(), uint32_t id = 0) {
    firestarter_handle_t h = command(chip, t, cmd);
    h.chip_id = id;
    const uint8_t rc = run_command(chip, t, &h);
    check(chip, rc, e);
    return rc;
}

/* Chip ID: the check of the row's ID `id`. A pass means that the part gave
 * the codes of the row. */
inline uint8_t base_chip_id(Chip& chip, const Target& t, uint32_t id, const Expect& e = Expect()) {
    return base_command(chip, t, CMD_CHECK_CHIP_ID, e, id);
}

/* Lock status: the parameters of the MSG_DATA_PROTECTION_STATUS frame, the
 * raw byte of the part and the decode. When the expectation checks the data,
 * the frame must be there, so the test can read both bytes. */
inline std::vector<uint8_t> base_lock_status(Chip& chip, const Target& t, const Expect& e = Expect()) {
    firestarter_handle_t h = command(chip, t, CMD_LOCK_STATUS);
    const uint8_t rc = run_command(chip, t, &h);
    std::vector<uint8_t> status;
    const bool sent_status = sent_params(MSG_DATA_PROTECTION_STATUS, &status) && status.size() >= 2;
    check(chip, rc, e);
    if (e.data) {
        TEST_ASSERT_TRUE_MESSAGE(sent_status, ids_text().c_str());
    }
    return status;
}

/* ---- The power-up times of a part ---------------------------------------- */

/* The spec without its power-up times (tPUR, tPUW). A guard of a known
 * failure of the power-up time runs on it: then the guard makes the
 * assertions of the strict test for each other step. The spec must have
 * t_pur_us and t_puw_us. */
template <class Spec>
Spec no_power_up(const Spec& spec) {
    Spec s = spec;
    s.t_pur_us = 0;
    s.t_puw_us = 0;
    return s;
}

}  // namespace ds
