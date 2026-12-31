/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Suite-specific extensions:
 *   - HOST_STUBS_RECORD_BUS: activate the recording buffer so the test can
 *     observe all rurp_write_to_register calls and assert VPP-enable CTL bits.
 *   - HOST_STUBS_CUSTOM_HW_REVISION: override hardware revision to return 1
 *     (non-REV0) so eprom_check_vpp does NOT take the REVISION_0 early-return
 *     path — the VPP write that the positive test asserts WILL fire.
 */

#include <stdint.h>
#include <stddef.h>
#include <string.h>

extern "C" {
#include "rurp_shield.h"
#include "rurp_types.h"
}

/* Activate recording bus stub (opt-IN). */
#define HOST_STUBS_RECORD_BUS

/* Opt out of default hw-revision stub so we can return non-REVISION_0.
 * Without this, rurp_get_hardware_revision() returns 0 = REVISION_0 and
 * eprom_check_vpp takes the early-return path, never writing VPP bits. */
#define HOST_STUBS_CUSTOM_HW_REVISION

/* The rail measures 12000 mV, the VPP of most handles in the suite, so
 * eprom_check_vpp sees an in-window rail. A test can set another reading. */
#define HOST_STUBS_CUSTOM_VOLTAGE_MV
static uint16_t s_val_voltage_mv = 12000;
extern "C" void val_set_voltage_mv(uint16_t mv) { s_val_voltage_mv = mv; }
extern "C" uint16_t rurp_read_voltage_mv() {
    return s_val_voltage_mv;
}

/* Opt OUT of the shared .inc's default
 * rurp_read_data_buffer (always 0) so this file can supply the stateful
 * read-back model at the bottom, which is what lets the write-cadence cases
 * drive the real eprom_write_execute loop to convergence. MUST precede the
 * include -- this guard, like the two above, is read at include time. */
#define HOST_STUBS_CUSTOM_READ_DATA_BUFFER

/* This file records the /CE and /OE pins (see val_pin_event_*). */
#define HOST_STUBS_CUSTOM_CONTROL_PIN

/* This file records the data-bus writes in the same event log as the pins. */
#define HOST_STUBS_CUSTOM_DATA_BUFFER

#include "../_shared/host_stubs_common.inc"

/* /CE and /OE pin events, data-bus writes (pin VAL_DATA_BUS_EVENT, state the
 * byte) and microsecond delays (pin VAL_DELAY_EVENT, us the delay). Each
 * event holds the number of register writes recorded before it and the
 * address and control register latched at that time, so a test can put the
 * pin edges, the data-bus writes, the delays and the register writes in
 * order. */
#define VAL_EPROM_MAX_PIN_EVENTS 1024
#define VAL_DATA_BUS_EVENT 0xFE
#define VAL_DELAY_EVENT 0xFD
struct val_pin_event_t {
    uint8_t pin;
    uint8_t state;
    int reg_index;
    uint8_t lsb;
    uint8_t msb;
    rurp_register_t control;
    unsigned int us;
};
static val_pin_event_t s_val_pin_events[VAL_EPROM_MAX_PIN_EVENTS];
static int s_val_pin_event_count = 0;

extern "C" void rurp_set_control_pin(uint8_t pin, uint8_t state) {
    if (s_val_pin_event_count < VAL_EPROM_MAX_PIN_EVENTS) {
        val_pin_event_t* e = &s_val_pin_events[s_val_pin_event_count];
        e->pin = pin;
        e->state = state;
        e->reg_index = s_bus_recording_count;
        e->lsb = s_latched_lsb;
        e->msb = s_latched_msb;
        e->control = s_latched_control;
        e->us = 0;
    }
    s_val_pin_event_count++;
}

extern "C" void rurp_write_data_buffer(uint8_t data) {
    bus_cycle_push(BUS_CYCLE_WRITE, data);
    rurp_set_control_pin(VAL_DATA_BUS_EVENT, data);
}

/* The test's delayMicroseconds mock calls this. */
extern "C" void val_pin_event_record_delay(unsigned int us) {
    const int i = s_val_pin_event_count;
    rurp_set_control_pin(VAL_DELAY_EVENT, 0);
    if (i < VAL_EPROM_MAX_PIN_EVENTS) {
        s_val_pin_events[i].us = us;
    }
}

extern "C" void val_pin_events_clear() { s_val_pin_event_count = 0; }
extern "C" int val_pin_event_count() { return s_val_pin_event_count; }
extern "C" int val_pin_events_saturated() { return s_val_pin_event_count > VAL_EPROM_MAX_PIN_EVENTS; }
extern "C" uint8_t val_pin_event_pin(int i) { return s_val_pin_events[i].pin; }
extern "C" uint8_t val_pin_event_state(int i) { return s_val_pin_events[i].state; }
extern "C" int val_pin_event_reg_index(int i) { return s_val_pin_events[i].reg_index; }
extern "C" uint8_t val_pin_event_lsb(int i) { return s_val_pin_events[i].lsb; }
extern "C" uint8_t val_pin_event_msb(int i) { return s_val_pin_events[i].msb; }
extern "C" rurp_register_t val_pin_event_control(int i) { return s_val_pin_events[i].control; }
extern "C" unsigned int val_pin_event_us(int i) { return s_val_pin_events[i].us; }

/* Suite-local hw-revision mock: always return 1 (non-REV0) so the VPP write
 * path is reachable in eprom_check_vpp. */
#ifdef HARDWARE_REVISION
static uint8_t s_mock_hw_rev = 1;
extern "C" void set_mock_hw_rev_eprom(uint8_t r) { s_mock_hw_rev = r; }
extern "C" uint8_t rurp_get_hardware_revision() { return s_mock_hw_rev; }
#endif

/* ─────────────────────────────────────────────────────────────────────────
 * Stateful read-back model, so this suite can drive the REAL
 * eprom_write_execute loop (not just its init) and count program-route
 * asserts. test_val_eprom is in the test_filter of both CI envs (native and
 * native_nodevtools), so CI enforces the cadence invariant.
 *
 * HOST_STUBS_CUSTOM_READ_DATA_BUFFER opt-out (declared above the shared
 * include, as that guard is read at include time): the shared default
 * returns 0 for every read, so any non-zero target byte never verifies and
 * the loop burns max_pulses on every byte -- which both saturates the
 * 256-entry recorder and destroys the pass-count arithmetic the cases below
 * assert on.
 *
 * BYTE-INDEX DERIVATION. This suite does not define
 * HOST_STUBS_REAL_REGISTER_UTILS (it needs the plain recording
 * rurp_write_to_register, which records EVERY call with no cache-compare
 * elision -- exactly what makes a route-assert count trustworthy here), and
 * the shared stub's rurp_read_from_register always returns 0. So the index
 * is recovered by scanning the recording backwards for the most recent
 * LEAST_SIGNIFICANT_BYTE write. That is valid for a block based at address 0
 * because LOOP_BUS_CONFIG_0x07 leaves address bits 0-7 identity-mapped:
 * mem_util_remap_address_bus's per-line remap loop starts at
 * config.matching_lines (16), and that config's static_high_mask and
 * vpp_line are 0 and 0xFF, so nothing can perturb a bit below bit 8.
 *
 * The statics below are visible because host_stubs_common.inc is TEXTUALLY
 * included into this TU, so its file-static recorder is in scope here.
 * ───────────────────────────────────────────────────────────────────────── */
#define VAL_EPROM_READBACK_SLOTS 16

struct val_eprom_readback_t {
    uint8_t target;
    uint8_t converge_after;
    uint8_t read_count;
};
static val_eprom_readback_t s_val_readback[VAL_EPROM_READBACK_SLOTS];

extern "C" void val_readback_reset() {
    for (int i = 0; i < VAL_EPROM_READBACK_SLOTS; i++) {
        s_val_readback[i].target = 0xFF;
        s_val_readback[i].converge_after = 0;
        s_val_readback[i].read_count = 0;
    }
}

extern "C" void val_readback_seed(uint8_t idx, uint8_t target, uint8_t converge_after) {
    s_val_readback[idx].target = target;
    s_val_readback[idx].converge_after = converge_after;
    s_val_readback[idx].read_count = 0;
}

extern "C" uint8_t val_readback_read_count(uint8_t idx) {
    return s_val_readback[idx].read_count;
}

/* Saturation reporter. The shared recorder drops silently past
 * HOST_STUBS_MAX_RECORDING with no overflow flag of its own, and a
 * dropped tail would both corrupt the backward index scan below and make an
 * assert-count assertion quietly wrong. Every case that counts must check
 * this. */
extern "C" int val_recording_saturated() {
    return s_bus_recording_count >= HOST_STUBS_MAX_RECORDING;
}

/* ─────────────────────────────────────────────────────────────────────────
 * Address-keyed read-back model: address-scoped, not a 16-slot alias.
 *
 * The 16-slot model above recovers the byte index as `address & 15`, so it
 * aliases modulo 16 across the whole address space -- seeding "non-blank at
 * address A" also seeds A+-16, A+-32, ... This model recovers the FULL
 * absolute address, so a test can say "non-blank at this one absolute
 * address and nowhere else". It is opt-in per test via val_shadow_enable() /
 * val_shadow_seed(), and val_shadow_reset() in setUp turns it off by
 * default, so the cases that use the 16-slot model are unaffected.
 *
 * 16384 BYTES: the mem_size of the write-init cases in test_val_eprom.cpp.
 *
 * REGISTER NAMES: no firmware symbol named TOP_ADDRESS exists.
 * Production writes the top address bits (address bits 16-18) to
 * CONTROL_REGISTER (mem_util_calculate_top_address_register, called from
 * mem_util_set_address, both in memory.cpp) -- there is no third, dedicated
 * top-address register. CONTROL_REGISTER is therefore scanned here in that
 * role. For every address this suite drives through the shadow (all
 * < VAL_EPROM_SHADOW_SIZE == 65536), production's own top_address expression
 * -- `(address >> 16) & mask` -- is structurally 0, so masking the recovered
 * CONTROL_REGISTER byte with `0x07` and shifting into bits 16-18 recovers
 * exactly that same zero contribution; the composition is written in full
 * (not simplified to just lsb | (msb << 8)) so the model does not silently
 * assume that ceiling.
 *
 * INDEPENDENT PER-REGISTER RECOVERY: `mem_util_set_address` writes all three
 * registers on every call in this firmware, but the scan below still looks
 * up each of the three independently (rather than stopping at the first
 * match of any one of them) and treats a register never seen in the current
 * recording as 0, so the model does not depend on that always being true.
 *
 * SATURATION: HOST_STUBS_MAX_RECORDING (host_stubs_common.inc) is 4096 for
 * this suite (its default) and the shared recorder drops silently past it
 * (val_recording_saturated() exists for exactly this reason). A backward
 * scan over a saturated recording would return a stale address rather than
 * fail loudly, so this model keeps its own last-recovered address
 * (s_val_last_address) and falls back to it whenever val_recording_saturated()
 * is true, instead of trusting a truncated recording.
 * ───────────────────────────────────────────────────────────────────────── */
#define VAL_EPROM_SHADOW_SIZE 16384
static uint8_t s_val_shadow[VAL_EPROM_SHADOW_SIZE];
static bool s_val_shadow_active = false;
static uint32_t s_val_last_address = 0;

extern "C" void val_shadow_reset() {
    memset(s_val_shadow, 0xFF, sizeof(s_val_shadow));
    s_val_shadow_active = false;
    s_val_last_address = 0;
}

extern "C" void val_shadow_enable() {
    s_val_shadow_active = true;
}

extern "C" void val_shadow_seed(uint32_t address, uint8_t value) {
    s_val_shadow_active = true;
    if (address < VAL_EPROM_SHADOW_SIZE) {
        s_val_shadow[address] = value;
    }
}

extern "C" uint8_t rurp_read_data_buffer() {
    if (s_val_shadow_active) {
        uint32_t recovered_address = s_val_last_address;
        if (!val_recording_saturated()) {
            bool have_lsb = false, have_msb = false, have_top = false;
            uint32_t lsb = 0, msb = 0, top = 0;
            for (int i = s_bus_recording_count - 1;
                 i >= 0 && !(have_lsb && have_msb && have_top); i--) {
                if (!have_lsb && s_bus_recording[i].reg == LEAST_SIGNIFICANT_BYTE) {
                    lsb = s_bus_recording[i].data;
                    have_lsb = true;
                } else if (!have_msb && s_bus_recording[i].reg == MOST_SIGNIFICANT_BYTE) {
                    msb = s_bus_recording[i].data;
                    have_msb = true;
                } else if (!have_top && s_bus_recording[i].reg == CONTROL_REGISTER) {
                    top = s_bus_recording[i].data;
                    have_top = true;
                }
            }
            recovered_address = lsb | (msb << 8) | ((top & 0x07) << 16);
            s_val_last_address = recovered_address;
        }
        return (recovered_address < VAL_EPROM_SHADOW_SIZE)
                   ? s_val_shadow[recovered_address]
                   : 0xFF;
    }

    uint8_t idx = 0;
    for (int i = s_bus_recording_count - 1; i >= 0; i--) {
        if (s_bus_recording[i].reg == LEAST_SIGNIFICANT_BYTE) {
            idx = (uint8_t)(s_bus_recording[i].data & (VAL_EPROM_READBACK_SLOTS - 1));
            break;
        }
    }
    val_eprom_readback_t* st = &s_val_readback[idx];
    uint8_t result = (st->read_count < st->converge_after) ? 0xFF : st->target;
    st->read_count++;
    return result;
}
