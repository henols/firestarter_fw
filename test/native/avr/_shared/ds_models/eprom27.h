/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * A UV (or electrically erasable) EPROM programmed with pulses (protocols
 * 0x07, 0x08 and 0x0B). The model takes its rules from one spec per part;
 * each spec in a suite names its datasheet pages. The rules:
 *
 *   - The program pulse is one of three kinds:
 *       CE_LOW   /CE low with /OE high and VPP on (M27C512, W27C512, 2732A)
 *       PGM_LOW  /CE low and /PGM low with VPP on (2764A, M27C1001)
 *       CE_HIGH  /CE high with /OE high and VPP on (2716: "a 50 msec,
 *                active-high, TTL program pulse is applied to the CE input")
 *   - A pulse shorter than tPW min or longer than tPW max is recorded and
 *     programs nothing. A valid pulse ANDs the data into the byte. A byte
 *     can need more than one valid pulse (the `pulses_needed` fault).
 *   - The first pulse after VPP comes on must start tVPS or more later.
 *   - A part that needs the pulse on /PGM with /CE already low
 *     (`pgm_after_ce`, M27C1001 tELPL) records a /PGM that was low before /CE.
 *   - An algorithm with a verify after each pulse (`max_pulses` > 1)
 *     records two pulses on one byte with no read of that byte in between,
 *     and a pulse past max_pulses.
 *   - With `overprogram_factor` X, a byte that verified after n initial pulses
 *     must then get one pulse of X * n * tPW; finish() records a byte that did
 *     not (2764A: 3X ms).
 *   - With VPP on the /OE pin (`vpp_on_oe`), a read while VPP is on is
 *     recorded: the verify needs /OE at VIL.
 *   - With A9 at high voltage a read returns the identifier: A0 = 0
 *     manufacturer, A0 = 1 device.
 *   - `erase_pulse_min_us` > 0: with A9 and /OE at high voltage, a /CE pulse
 *     of tPWE erases every byte; the address pins must be 0 and the data
 *     pins high (W27C512).
 */

#pragma once

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <map>
#include <set>
#include <string>
#include <vector>

#include "../ds_socket.h"

namespace ds {

enum PulseKind { CE_LOW, PGM_LOW, CE_HIGH };

struct EpromSpec {
    const char* part;
    const char* cite_flow;  /* the programming algorithm */
    const char* cite_ac;    /* the programming AC table */
    uint32_t size;
    PulseKind kind;
    bool vpp_on_oe;
    bool pgm_after_ce;
    uint64_t tpw_min_us;
    uint64_t tpw_max_us;
    uint8_t max_pulses;           /* initial pulses per byte; 1 = a single-pulse algorithm */
    uint8_t overprogram_factor;   /* 0: none */
    uint64_t tvps_us;
    uint8_t manufacturer_id;
    uint8_t device_id;
    uint64_t erase_pulse_min_us;  /* 0: UV erase only */
    uint64_t erase_pulse_max_us;
};

class Eprom27 : public Chip {
public:
    explicit Eprom27(const EpromSpec& spec) : s(spec), mem(spec.size, 0xFF) {}

    std::vector<uint8_t> mem;
    std::map<uint32_t, uint32_t> pulses_needed;  /* fault: valid pulses this byte needs (default 1) */
    std::map<uint32_t, uint32_t> pulses;         /* initial pulses per byte */
    uint32_t erases = 0;

    void vpp(bool on, uint64_t t_us) override {
        if (s.kind == CE_HIGH && !on && high_start != 0) {
            end_high_pulse(last_address, last_data, t_us);
        }
        vpp_high = on;
        if (on) {
            vpp_on_at = t_us;
            if (s.kind == CE_HIGH && !ce_low && !oe_low) {
                high_start = t_us;
            }
        }
    }

    void a9_high_voltage(bool on, uint64_t t_us) override {
        (void)t_us;
        a9_high = on;
    }

    void ce_edge(bool low, uint32_t address, uint8_t data, bool oe, uint64_t t_us) override {
        ce_low = low;
        oe_low = oe;
        last_address = address % s.size;
        last_data = data;
        if (s.kind != CE_HIGH) {
            return;
        }
        if (low && high_start != 0) {
            end_high_pulse(last_address, data, t_us);
        } else if (!low && vpp_high && !oe) {
            high_start = t_us;
        }
    }

    void strobe(uint32_t address, uint8_t data, bool we_low, uint64_t start_us, uint64_t end_us) override {
        address %= s.size;
        if (s.erase_pulse_min_us > 0 && a9_high && vpp_high) {
            erase_pulse(address, data, start_us, end_us);
            return;
        }
        if (s.kind == CE_HIGH || !vpp_high) {
            return;
        }
        if (s.kind == PGM_LOW && !we_low) {
            return; /* /PGM high: program inhibit */
        }
        if (s.pgm_after_ce && we_low) {
            once(start_us, "tELPL", "%s: /PGM was low before /CE went low; the program pulse must be on /PGM with /CE "
                 "already low for tELPL [%s]", s.part, s.cite_ac);
        }
        program_pulse(address, data, start_us, end_us);
    }

    uint8_t read(uint32_t address, uint64_t t_us) override {
        address %= s.size;
        if (a9_high) {
            return (address & 1) ? s.device_id : s.manufacturer_id;
        }
        if (s.vpp_on_oe && vpp_high) {
            once(t_us, "verify_vpp", "%s: read with VPP on /OE; the verify needs /OE at VIL [%s]", s.part, s.cite_flow);
        }
        read_since_pulse.insert(address);
        if (s.overprogram_factor && verified_after.count(address) == 0 && pulses[address] > 0 &&
            mem[address] == target[address]) {
            verified_after[address] = pulses[address];
        }
        return mem[address];
    }

    /* Rules that can be judged only at the end of the command. */
    void finish(uint64_t t_us) {
        for (const auto& kv : verified_after) {
            if (overprogrammed.count(kv.first) == 0) {
                once(t_us, "overprogram", "%s: byte 0x%05X verified after %u pulses and got no %u x %u = %u ms "
                     "overprogram pulse [%s]", s.part, (unsigned)kv.first, (unsigned)kv.second,
                     (unsigned)s.overprogram_factor, (unsigned)kv.second,
                     (unsigned)(s.overprogram_factor * kv.second * nominal_tpw() / 1000), s.cite_flow);
                break;
            }
        }
    }

private:
    const EpromSpec& s;
    bool vpp_high = false;
    bool a9_high = false;
    bool ce_low = false;
    bool oe_low = false;
    uint64_t vpp_on_at = 0;
    uint64_t high_start = 0;
    uint32_t last_address = 0;
    uint8_t last_data = 0xFF;
    bool first_pulse_checked = false;
    std::map<uint32_t, uint32_t> valid_pulses;
    std::map<uint32_t, uint8_t> target;
    std::map<uint32_t, uint32_t> verified_after;
    std::set<uint32_t> overprogrammed;
    std::set<uint32_t> read_since_pulse;
    std::set<std::string> reported;

    uint64_t nominal_tpw() const { return (s.tpw_min_us + s.tpw_max_us) / 2; }

    void once(uint64_t t, const char* key, const char* fmt, ...) {
        if (!reported.insert(key).second) {
            return;
        }
        char buf[320];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        violate(t, "%s", buf);
    }

    void end_high_pulse(uint32_t address, uint8_t data, uint64_t t) {
        uint64_t start = high_start;
        high_start = 0;
        program_pulse(address, data, start, t);
    }

    void program_pulse(uint32_t address, uint8_t data, uint64_t start, uint64_t end) {
        const uint64_t width = end - start;
        if (!first_pulse_checked) {
            first_pulse_checked = true;
            if (start < vpp_on_at + s.tvps_us) {
                once(start, "tVPS", "%s: program pulse %llu us after VPP on; tVPS is %llu us [%s]", s.part,
                     (unsigned long long)(start - vpp_on_at), (unsigned long long)s.tvps_us, s.cite_ac);
            }
        }
        /* The overprogram pulse of a byte that verified. */
        auto v = verified_after.find(address);
        if (s.overprogram_factor && v != verified_after.end()) {
            const uint64_t want = (uint64_t)s.overprogram_factor * v->second * nominal_tpw();
            if (width * 100 < want * 95 || width * 100 > want * 105) {
                once(start, "topw", "%s: overprogram pulse of %llu us at 0x%05X; it must be %u x %u ms [%s]", s.part,
                     (unsigned long long)width, (unsigned)address, (unsigned)s.overprogram_factor, (unsigned)v->second,
                     s.cite_ac);
            }
            overprogrammed.insert(address);
            return;
        }
        if (s.max_pulses > 1 && pulses[address] > 0 && read_since_pulse.count(address) == 0) {
            once(start, "verify", "%s: two pulses on 0x%05X with no verify between them [%s]", s.part,
                 (unsigned)address, s.cite_flow);
        }
        read_since_pulse.erase(address);
        pulses[address]++;
        target[address] = data;
        if (pulses[address] > s.max_pulses) {
            once(start, "max_pulses", "%s: pulse %u on 0x%05X; the algorithm allows %u [%s]", s.part,
                 (unsigned)pulses[address], (unsigned)address, (unsigned)s.max_pulses, s.cite_flow);
        }
        if (width < s.tpw_min_us || width > s.tpw_max_us) {
            once(start, "tPW", "%s: program pulse of %llu us; tPW is %llu-%llu us [%s]", s.part,
                 (unsigned long long)width, (unsigned long long)s.tpw_min_us, (unsigned long long)s.tpw_max_us,
                 s.cite_ac);
            return;
        }
        uint32_t need = pulses_needed.count(address) ? pulses_needed[address] : 1;
        if (++valid_pulses[address] >= need) {
            mem[address] &= data;
        }
    }

    void erase_pulse(uint32_t address, uint8_t data, uint64_t start, uint64_t end) {
        const uint64_t width = end - start;
        if (address != 0 || data != 0xFF) {
            once(start, "erase_pins", "%s: erase pulse with address 0x%05X and data %02Xh; the address pins must be "
                 "low and the data pins high [%s]", s.part, (unsigned)address, data, s.cite_flow);
        }
        if (width < s.erase_pulse_min_us || width > s.erase_pulse_max_us) {
            once(start, "tPWE", "%s: erase pulse of %llu us; tPWE is %llu-%llu us [%s]", s.part,
                 (unsigned long long)width, (unsigned long long)s.erase_pulse_min_us,
                 (unsigned long long)s.erase_pulse_max_us, s.cite_ac);
            return;
        }
        erases++;
        memset(mem.data(), 0xFF, mem.size());
    }
};

}  // namespace ds
