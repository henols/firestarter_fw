/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * A UV (or electrically erasable) EPROM programmed with pulses (protocols
 * 0x07, 0x08 and 0x0B). The model works on pin levels: the socket (or the
 * self-test driver _shared/ds_pins.h) gives it every change of the address,
 * the data, /CE, /OE, /PGM and the voltages on VCC, VPP and A9
 * (Chip::pins), and every read (Chip::read). One EpromSpec per part gives
 * the values and the pages (eprom27_parts.h).
 *
 * A datasheet rule is a hard rule. Each rule is checked every time it
 * applies, and a test cannot switch it off. The model records a broken rule
 * once per key, with its page. The keys:
 *
 *   Electrical (each pin change)
 *     vpp_abs, a9_abs  a pin above its absolute maximum rating
 *     vpp_switch       (AM2716, MBM2716) VPP switched between +5 V and the
 *                      program level with /OE and CE/PGM high; (MBM2732)
 *                      with /CE low
 *     vcc_seq          VPP above VIH max while VCC is below the read range
 *                      ("VCC must be applied simultaneously with or before
 *                      VPP")
 *     vpp_standby      (2716) VPP at the program level in a mode where it
 *                      must be +5 V (standby or output disable)
 *     mode             /CE low with a high voltage on the pins that selects
 *                      no mode of the mode table; or the pins of the program
 *                      pulse with VPP high but not at the program level
 *   Program pulse (the pulse kind of the part: /CE low with VPP on G, /PGM
 *   low with /CE low, /CE high with /OE high, or PD/PGM low with VPP at the
 *   program level)
 *     tPW              width outside tPW min..max; the pulse programs nothing
 *     tVPS             VPP in its program range less than tVPS before the
 *                      pulse
 *     tAS, tDS         address or data not stable tAS / tDS before the pulse;
 *                      data not driven
 *     tAH, tDH         address or data changed during the pulse or less than
 *                      tAH / tDH after it
 *     tOES, tOEH       (/OE logic parts) /OE not high tOES before or tOEH
 *                      after the pulse
 *     tVPH             (G/VPP parts) VPP left G during the pulse or less than
 *                      tVPH after it
 *     vpp_drop         (separate VPP pin) VPP left the program level during
 *                      the pulse
 *     tCES             (/PGM parts) /CE not low tCES before /PGM fell; a
 *                      pulse that /CE starts programs nothing (AMD overlap
 *                      parts: a pulse can begin on /CE)
 *     tVCS             VCC at the program level less than tVCS before the
 *                      pulse
 *     tVS              (W27C512) VPP rose with /CE low or less than TVS
 *                      after /CE rose
 *     vcc_prog         VCC outside the program range (HARDWARE)
 *   Algorithm
 *     verify_between   a second pulse on a byte with no verify read between
 *     max_pulses       a pulse past the initial pulses the algorithm allows
 *     after_verify     a pulse on a byte that verified (no overprogram)
 *     overprogram      a verified byte without its X-times pulse (2764A)
 *     tOPW             an overprogram pulse outside X * 3 * tPW (2764A) or
 *                      outside the fixed tOPW range (Am2716B, Am2732B); the
 *                      overprogram pulse after the pulse limit (2764)
 *     margin           (M27C512) a program pulse with MARGIN MODE not set
 *     margin_reset     (M27C512) margin mode still set at the end
 *     tA9HVPH, tVPHEL, tA10HEH, tA10LEH, tEXA10X, tEXVPX, tVPXA9X
 *                      (M27C512 Table 12) margin set/reset timing
 *     final_check      a programmed byte with no read at the final check
 *                      conditions after the last program pulse of the
 *                      operation ("compare all bytes" comes after the last
 *                      address: a later pulse can disturb a byte)
 *     final_vcc        the final check needs VCC levels the shield cannot
 *                      give (HARDWARE)
 *   Read and verify
 *     verify_vpp       (TMS2532) a read with PD/PGM low and VPP at the program
 *                      level: that is a program pulse, and the outputs are
 *                      inputs. The verify is a read at VPP +5 V
 *     tACC             data sampled less than the access time after /CE,
 *                      G or the address changed
 *     verify_g         (G/VPP parts) a read with G not at VIL: outputs Hi-Z
 *     verify_mode      a verify after a pulse without the verify conditions
 *                      (VPP at the program level, /PGM high)
 *     tVR              (G/VPP parts) /CE low less than tVR after VPP left G
 *     tQXGL            (M27C256B) /G fell less than tQXGL after the data
 *                      inputs changed
 *     verify_ce        (M27C256B) a read with /E low and VPP at the program
 *                      level: no mode (the verify is /E high, /G low)
 *     vpp_level        a read with VPP neither at its read level nor at the
 *                      program level
 *     read_pgm         (2764A) a read with /PGM low
 *     vcc_verify       a verify at a VCC the shield cannot give (HARDWARE)
 *   Identifier (A9 at VID)
 *     a9_level         A9 above VIH max and outside VID
 *     no_id            A9 at a high voltage on a part with no identifier
 *     id_lines         an address line other than A0 high in identifier mode
 *     id_vpp           VPP not at VCC in identifier mode
 *   Erase (W27C512)
 *     tPWE             erase pulse width outside TPWE
 *     erase_pins       address pins not low or data pins not driven high
 *     tAHC             address changed less than TAHC after the erase pulse
 *     max_erase        more erase pulses than the algorithm allows
 *     erase_verify_between
 *                      an erase pulse with no failed erase verify read since
 *                      the previous erase pulse
 *     erase_verify     a byte not read (erase verify) after the last erase
 *     erase_compare    after a whole erase verify pass, a byte not compared
 *                      to FF at VCC 5 V
 *     erase_vcc        the erase verify needs VCC 3.75 V (HARDWARE)
 *
 * What a part does with a pulse that breaks tPW, tCES or the pulse
 * conditions is not in its datasheet. The model then programs nothing, so
 * the result of such a pulse is never "correct".
 *
 * Functions of the parts that the model does not have, with the reason, are
 * in the feature matrix in eprom27_parts.h.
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

/* CE_LOW: /CE low with VPP on G. PGM_LOW: /PGM low with /CE low. CE_HIGH:
 * /CE high with /OE high (2716). PD_LOW: PD/PGM (the /OE line, pin 20) low
 * with VPP at the program level (TMS2532: no chip select pin). */
enum PulseKind { CE_LOW, PGM_LOW, CE_HIGH, PD_LOW };

/* EpromSpec::vpp_switch */
enum { VPP_SWITCH_FREE = 0, VPP_SWITCH_OE_CE_HIGH = 1, VPP_SWITCH_CE_LOW = 2 };

/* TTL input levels (every datasheet of the family): VIL max 0.8 V, VIH min
 * 2.0 V. */
static const uint16_t kVilMaxMv = 800;
static const uint16_t kVihMinMv = 2000;

/* EpromSpec::max_pulses: the datasheet says "verify after each pulse" but
 * gives no pulse limit (AMD Flashrite: "the maximum pulses allowed"). */
static const uint8_t kNoPulseLimit = 0xFF;
/* A maximum time that the datasheet does not give. */
static const uint64_t kNoMaxUs = ~(uint64_t)0;

struct EpromSpec {
    const char* part;
    uint32_t size;
    PulseKind kind;
    bool vpp_on_oe; /* the VPP pin is G (OE/VPP) */
    /* TMS2532: pin 18 is A11, and the shield drives pin 18 as /CE. The
     * model takes A11 from that line (low: A11 = 0). */
    bool a11_on_ce_line;

    /* Pages. */
    const char* cite_modes;   /* the operating-mode table */
    const char* cite_flow;    /* the programming algorithm */
    const char* cite_dc;      /* the programming DC table */
    const char* cite_ac;      /* the programming AC table */
    const char* cite_abs;     /* the absolute maximum ratings */
    const char* cite_read;    /* the read AC table */
    const char* cite_vcc_seq; /* "VCC must be applied with or before VPP" */
    const char* cite_id;      /* the identifier */
    const char* cite_verify;  /* the program verify */

    /* Voltages. */
    Band vpp;              /* VPP while programming */
    Band vpp_read;         /* the VPP pin outside programming (separate VPP pin) */
    bool vpp_read_vss_ok;  /* M27C1001: "VPP = VCC or VSS" */
    /* M27C256B Table 2: the read row is VPP = VCC, also at a VCC outside
     * vcc_read (CHECK ALL BYTES at 6 V). */
    bool vpp_read_at_vcc;
    uint16_t vpp_abs_max_mv;
    Band vcc_read;         /* VCC in read mode */
    Band vcc_prog;         /* VCC while programming and verifying */
    Band vid;              /* A9 in identifier mode; none: no identifier */
    uint16_t a9_abs_max_mv;
    uint16_t vih_max_mv;   /* the highest TTL high level */

    /* Times in us. */
    uint64_t tpw_min_us, tpw_max_us;
    uint64_t t_as_us, t_ds_us, t_ah_us, t_dh_us;
    uint64_t t_vps_us;  /* VPP setup before the pulse */
    uint64_t t_vph_us;  /* G/VPP parts: VPP hold after the pulse */
    uint64_t t_oes_us;  /* /OE logic parts: /OE high before the pulse */
    uint64_t t_oeh_us;  /* /OE logic parts: /OE high after the pulse */
    uint64_t t_ces_us;  /* /PGM parts: /CE low before /PGM falls */
    uint64_t t_vr_us;   /* G/VPP parts: VPP low before /CE low for a read */
    uint64_t t_vs_us;   /* /CE high before VPP rises (W27C512 TVS) */
    uint64_t t_acc_us;  /* read access time, rounded up to 1 us */
    /* MBM2732 p.7: tAH when VPP stays at the program level from one pulse to
     * the next (programming waveforms No. 2). 0: t_ah_us only. */
    uint64_t t_ah_vpp_held_us;

    /* The programming algorithm. */
    uint8_t max_pulses;          /* initial pulses per byte; 0: no algorithm (one pulse per location) */
    bool verify_with_vpp;        /* the verify needs VPP at the program level */
    bool read_needs_pgm_high;    /* 2764A Table 1: Read with PGM at VIH */
    uint8_t overprogram_factor;  /* 0: none */
    /* A fixed overprogram pulse per byte (Am2716B: tOPW 1.9-55 ms). 0: the
     * overprogram pulse is overprogram_factor * pulses * tPW, or none. */
    uint64_t topw_min_us, topw_max_us;
    /* VPP must not switch between +5 V (or VIL) and the program level:
     * VPP_SWITCH_OE_CE_HIGH with /OE and CE/PGM high (AM2716 p.4 note 2),
     * VPP_SWITCH_CE_LOW with /CE low (MBM2732 p.6 note 2). */
    uint8_t vpp_switch;
    const char* cite_vpp_switch;
    bool margin_mode;            /* M27C512 PRESTO IIB */
    const char* cite_margin;     /* M27C512 Table 12 / Figure 8 */
    /* MARGIN MODE (margin_mode): the address bits and the times in us. */
    uint8_t margin_select_bit;   /* this address bit high selects MARGIN MODE */
    uint8_t margin_set_bit;      /* high: SET, low: RESET */
    uint64_t t_a9h_vph_us;       /* tA9HVPH: A9 at VID before VPP rises */
    uint64_t t_vph_el_us;        /* tVPHEL: VPP high before E falls */
    uint64_t t_a10_eh_us;        /* tA10HEH, tA10LEH: the set bit before E rises */
    uint64_t t_exa10x_us;        /* tEXA10X: the set bit held after E rises */
    uint64_t t_exvpx_us;         /* tEXVPX: VPP held after E rises */
    uint64_t t_vpxa9x_us;        /* tVPXA9X: VPP low before A9 leaves VID */
    uint16_t final_vcc1_mv;      /* the final check; 0: no final check */
    uint16_t final_vcc2_mv;      /* the second final check; 0: none */
    bool vpp_5v_outside_program; /* 2716: VPP at +5 V in read, output disable, standby */
    bool id_other_lines_low;
    bool id_vpp_at_vcc;
    uint8_t manufacturer_id;
    uint8_t device_id;

    /* The parts of Memory_Datasheets/ folders 18-26. */
    /* PGM_LOW: the program row is /CE and /PGM at VIL (AMD), so the pulse is
     * the overlap and can begin on either pin. tCES applies only to a pulse
     * that begins on /PGM. */
    bool pgm_overlap;
    bool pgm_oe_any;             /* PGM_LOW: /OE is X in the program row */
    /* The program verify row: /CE at VIH, /OE at VIL, VPP at the program
     * level (AM27C256, M27C256B, MX27C4000A). */
    bool verify_ce_high;
    /* M27C256B: the read row needs VPP = VCC, so /E and /G low with VPP at
     * the program level selects no mode (the verify is /E high). */
    bool verify_needs_ce_high;
    uint64_t t_qxgl_us;          /* M27C256B tQXGL: data released before /G falls */
    uint64_t t_vcs_us;           /* tVCS: VCC at the program level before the pulse */
    /* A9 in identifier mode: address lines that the mode table gives as X
     * (AM27C128 A13). */
    uint32_t id_any_mask;
    /* The NMOS standard method (2764, 27128, uPD2764): one pulse of
     * std_tpw per byte at VCC std_vcc, no verify loop. 0: none. */
    uint64_t std_tpw_min_us, std_tpw_max_us;
    Band std_vcc;
    /* 2764, 27128, uPD2764: after max_pulses initial pulses with no good
     * verify, one overprogram pulse, then a verify (FAIL if it fails). */
    bool overprogram_at_limit;

    /* Erase (W27C512). vpe.has() == false: UV erase only. */
    Band vpe;
    Band vce;                    /* VCC while erasing */
    uint64_t tpwe_min_us, tpwe_max_us;
    uint8_t max_erase_pulses;
    uint64_t t_ahc_us;
    uint16_t erase_verify_vcc_mv;
    uint16_t erase_compare_vcc_mv; /* the compare to FF after the erase verify; 0: none */
    const char* cite_erase;
    const char* cite_erase_dc; /* the DC erase table (VPE, VCE) */
};

class Eprom27 : public Chip {
public:
    explicit Eprom27(const EpromSpec& spec) : s(spec), mem(spec.size, 0xFF) {}

    std::vector<uint8_t> mem;
    std::map<uint32_t, uint32_t> pulses_needed; /* fault: valid pulses this byte needs (default 1) */
    std::map<uint32_t, uint32_t> pulses;        /* initial program pulses per byte */
    uint32_t erase_pulses_needed = 1;           /* fault: valid erase pulses the part needs */
    uint32_t erases = 0;                        /* valid erase pulses */
    uint32_t erase_pulses = 0;                  /* every erase pulse */
    uint32_t margin_sets = 0;
    uint32_t margin_resets = 0;
    bool margin = false; /* M27C512: MARGIN MODE is set */

    /* UV erase: every bit to 1. */
    void uv_erase() { memset(mem.data(), 0xFF, mem.size()); }

    void pins(const Pins& in, uint64_t t) override {
        const Pins p = adapt(in);
        if (!have) {
            cur = p;
            have = true;
            t_addr = t_data = t_ce = t_g = t_pgm = t_a10 = t_vcc = t;
            vpp_up = vpp_at_level(p);
            t_vpp_up = t_vpp_down = t;
            a9_hv = p.a9_mv > s.vih_max_mv;
            t_a9_up = t;
            check_levels(p, t);
            return;
        }
        const Pins old = cur;
        cur = p;

        /* The time of each change. */
        if (p.address != old.address) {
            on_address_change(old.address, p.address, t);
        }
        if (p.data != old.data || p.data_driven != old.data_driven) {
            on_data_change(t);
        }
        if (p.ce_low != old.ce_low) {
            t_ce = t;
            if (!p.ce_low) {
                t_ce_rise = t;
            }
        }
        const bool g_low_now = g_low(p), g_low_old = g_low(old);
        if (g_low_now != g_low_old) {
            t_g = t;
            if (g_low_now && after_pulse && s.t_oeh_us && !s.vpp_on_oe && t < last_end + s.t_oeh_us) {
                rule(t, FIRMWARE, "tOEH", "%s: /OE went low %llu us after the program pulse; tOEH is %llu us [%s]",
                     s.part, ull(t - last_end), ull(s.t_oeh_us), s.cite_ac);
            }
            if (g_low_now && after_pulse && s.t_qxgl_us && t < t_data + s.t_qxgl_us) {
                rule(t, FIRMWARE, "tQXGL", "%s: /G went low %llu us after the data inputs changed; tQXGL is %llu us "
                     "[%s]", s.part, ull(t - t_data), ull(s.t_qxgl_us), s.cite_ac);
            }
        }
        if (p.vcc_mv != old.vcc_mv) {
            t_vcc = t;
        }
        if (p.we_low != old.we_low) {
            t_pgm = t;
        }
        const bool vpp_up_now = vpp_at_level(p);
        if (vpp_up_now != vpp_up) {
            vpp_up = vpp_up_now;
            const bool both_high = !p.ce_low && !p.oe_low;
            if ((s.vpp_switch == VPP_SWITCH_OE_CE_HIGH && both_high) || (s.vpp_switch == VPP_SWITCH_CE_LOW && p.ce_low)) {
                rule(t, FIRMWARE, "vpp_switch", "%s: VPP switched to %u mV with %s; VPP must not switch between its "
                     "read level and the program level then [%s]", s.part, p.vpp_mv,
                     both_high ? "/OE and CE/PGM high" : "/CE low", s.cite_vpp_switch);
            }
            if (vpp_up_now) {
                t_vpp_up = t;
                if (s.t_vs_us && (p.ce_low || t < t_ce_rise + s.t_vs_us)) {
                    rule(t, FIRMWARE, "tVS", "%s: VPP rose %s; it must rise TVS = %llu us after /CE high [%s]", s.part,
                         p.ce_low ? "with /CE low" : "too soon after /CE high", ull(s.t_vs_us), s.cite_ac);
                }
            } else {
                t_vpp_down = t;
                const uint64_t hold = after_margin ? s.t_exvpx_us : s.t_vph_us;
                if (s.vpp_on_oe && t < last_end + hold && (after_pulse || after_margin)) {
                    rule(t, FIRMWARE, after_margin ? "tEXVPX" : "tVPH",
                         "%s: VPP left G/VPP %llu us after /CE high; it must stay %llu us [%s]", s.part,
                         ull(t - last_end), ull(hold), after_margin ? s.cite_margin : s.cite_ac);
                }
            }
        }
        const bool a9_hv_now = p.a9_mv > s.vih_max_mv;
        if (a9_hv_now != a9_hv) {
            a9_hv = a9_hv_now;
            if (a9_hv_now) {
                t_a9_up = t;
            } else {
                if (margin_pending_a9 && (vpp_up || t < t_vpp_down + s.t_vpxa9x_us)) {
                    rule(t, FIRMWARE, "tVPXA9X", "%s: A9 left VID %s VPP fell; tVPXA9X is %llu us [%s]", s.part,
                         vpp_up ? "before" : "too soon after", ull(s.t_vpxa9x_us), s.cite_margin);
                }
                margin_pending_a9 = false;
            }
        }

        check_levels(p, t);
        update_pulse(p, t);
    }

    uint8_t read(uint32_t address, uint64_t t) override {
        address = adapt_address(address, cur.ce_low) % s.size;
        const Pins& p = cur;
        if (!have) {
            return 0xFF;
        }

        if (s.kind == PGM_LOW && p.we_low && (s.read_needs_pgm_high || pending_verify(address))) {
            rule(t, FIRMWARE, "read_pgm", "%s: read with /PGM low; %s needs /PGM at VIH [%s]", s.part,
                 pending_verify(address) ? "the verify" : "the read", s.cite_modes);
        }

        /* The access time. */
        uint64_t since = t_ce;
        since = t_g > since ? t_g : since;
        since = t_addr > since ? t_addr : since;
        if (t < since + s.t_acc_us) {
            rule(t, FIRMWARE, "tACC", "%s: data sampled %llu us after /CE, G or the address changed; the access time is "
                 "up to %llu us [%s]", s.part, ull(t - since), ull(s.t_acc_us), s.cite_read);
        }
        /* VPP recovery before a read (G/VPP parts). */
        if (s.vpp_on_oe && s.t_vr_us && t_vpp_down > 0 && t_ce >= t_vpp_down && t_ce < t_vpp_down + s.t_vr_us) {
            rule(t, FIRMWARE, "tVR", "%s: /CE low %llu us after VPP left G; the VPP recovery time is %llu us [%s]",
                 s.part, ull(t_ce - t_vpp_down), ull(s.t_vr_us), s.cite_ac);
        }

        /* Identifier mode: A9 at VID. */
        if (p.a9_mv > s.vih_max_mv) {
            if (!s.vid.has()) {
                rule(t, FIRMWARE, "no_id", "%s: A9 at %u mV; the part has no identifier and its inputs are TTL [%s]",
                     s.part, p.a9_mv, s.cite_modes);
                return mem[address];
            }
            if (s.id_other_lines_low && (address & ~((uint32_t)0x201 | s.id_any_mask)) != 0) {
                rule(t, FIRMWARE, "id_lines", "%s: identifier read at address 0x%05X; all address lines other than A0 "
                     "must be at VIL [%s]", s.part, (unsigned)address, s.cite_id);
            }
            if (!s.vpp_on_oe && s.id_vpp_at_vcc && !s.vpp_read.contains(p.vpp_mv)) {
                rule(t, FIRMWARE, "id_vpp", "%s: identifier read with VPP at %u mV; it needs VPP = VCC [%s]", s.part,
                     p.vpp_mv, s.cite_id);
            }
            return (address & 1) ? s.device_id : s.manufacturer_id;
        }

        /* The VPP pin of a part with a separate VPP pin: the read level, or
         * the program level (program verify). */
        const bool vpp_prog = s.vpp.contains(p.vpp_mv);
        const bool vpp_eq_vcc = s.vpp_read_at_vcc && p.vpp_mv + 250 >= p.vcc_mv && p.vpp_mv <= p.vcc_mv + 250;
        if (!s.vpp_on_oe && !vpp_prog && !s.vpp_read.contains(p.vpp_mv) && !vpp_eq_vcc &&
            !(s.vpp_read_vss_ok && p.vpp_mv <= kVilMaxMv)) {
            rule(t, FIRMWARE, "vpp_level", "%s: read with VPP at %u mV; VPP must be %u-%u mV%s, or at the program "
                 "level for a verify [%s]", s.part, p.vpp_mv, s.vpp_read.min_mv, s.vpp_read.max_mv,
                 s.vpp_read_vss_ok ? " or VSS" : "", s.cite_modes);
        }

        /* M27C256B: the read row needs VPP = VCC and the verify row /E at VIH,
         * so /E low with VPP at the program level is no mode. */
        if (s.verify_needs_ce_high && p.ce_low && vpp_prog) {
            rule(t, FIRMWARE, "verify_ce", "%s: read with /E low and VPP at %u mV; that is no mode. The verify is /E "
                 "at VIH, /G at VIL [%s]", s.part, p.vpp_mv, s.cite_modes);
        }

        /* The verify after a pulse. */
        if (pending_verify(address)) {
            if (s.verify_with_vpp && !vpp_prog) {
                rule(t, FIRMWARE, "verify_mode", "%s: verify of 0x%05X with VPP at %u mV; the verify needs VPP at "
                     "%u-%u mV [%s]", s.part, (unsigned)address, p.vpp_mv, s.vpp.min_mv, s.vpp.max_mv,
                     s.cite_verify);
            }
            /* 2764 p.4: the standard method verifies at its own VCC. */
            const Band vb = std_bytes.count(address) ? s.std_vcc : s.vcc_prog;
            if (!vb.contains(p.vcc_mv)) {
                rule(t, HARDWARE, "vcc_verify", "%s: verify at VCC %u mV; the verify needs VCC %u-%u mV [%s]", s.part,
                     p.vcc_mv, vb.min_mv, vb.max_mv, std_bytes.count(address) ? s.cite_dc : s.cite_verify);
            }
            read_since_pulse.insert(address);
            if (mem[address] == target[address] && verified_after.count(address) == 0) {
                verified_after[address] = pulses[address];
            }
        }
        /* A read at the final check conditions: VPP at its read level (or G
         * at VIL), margin mode reset. */
        if ((s.vpp_on_oe || !vpp_prog) && !margin) {
            final_read.insert(address);
            if (near(p.vcc_mv, s.final_vcc1_mv)) {
                final_v1.insert(address);
            }
            if (near(p.vcc_mv, s.final_vcc2_mv)) {
                final_v2.insert(address);
            }
        }
        if (erases_pending_verify) {
            /* p.12 Smart Erase: the compare to FF comes after a verify pass
             * that read every byte. */
            if (erase_read.size() == s.size && near(p.vcc_mv, s.erase_compare_vcc_mv)) {
                erase_compared.insert(address);
            }
            erase_read.insert(address);
            if (near(p.vcc_mv, s.erase_verify_vcc_mv)) {
                erase_verified.insert(address);
            }
            if (mem[address] != 0xFF) {
                erase_verify_failed = true;
            }
        }
        return mem[address];
    }

    /* G/VPP parts: a read with /CE and the /OE signal low but G/VPP not at
     * VIL. The outputs are off, so the verify reads a floating bus. */
    void floating_read(const Pins& p, uint64_t t) override {
        if (s.kind == PD_LOW && p.oe_low && s.vpp.contains(p.vpp_mv)) {
            rule(t, FIRMWARE, "verify_vpp", "%s: read with PD/PGM low and VPP at %u mV; that is a program pulse and "
                 "the outputs are inputs. The verify is the read at VPP +5 V [%s]", s.part, p.vpp_mv, s.cite_verify);
        }
        if (s.vpp_on_oe && p.ce_low && p.oe_low && !g_low(p)) {
            rule(t, FIRMWARE, "verify_g", "%s: read with G/VPP at %u mV; the outputs are off. The verify needs G at VIL "
                 "[%s]", s.part, p.vpp_mv, s.cite_verify);
        }
    }

    /* The read and verify rows of the mode table: /CE low and G at VIL (the
     * OE/VPP pin of a G/VPP part). /PGM is not in this test on purpose: a read
     * with /PGM low must reach read(), which records "read_pgm" (2764A.pdf
     * Table 1: Read and Verify need /PGM at VIH). */
    bool outputs_enabled(const Pins& p) const override {
        if (s.kind == PD_LOW) {
            /* TMS2532 p.2: PD/PGM low reads; with VPP at 25 V it programs. */
            return p.oe_low && !s.vpp.contains(p.vpp_mv);
        }
        if (s.verify_ce_high && !p.ce_low && p.oe_low && s.vpp.contains(p.vpp_mv)) {
            return true; /* the program verify row */
        }
        return p.ce_low && g_low(p);
    }

    /* The datasheet allows VID on A9 for the identifier and MARGIN MODE, and
     * VPE on A9 for the erase. */
    uint8_t high_voltage_pins() const override { return (s.vid.has() || s.vpe.has()) ? HV_A9 : 0; }

    /* The rules that can be judged only at the end of the operation. */
    void finish(uint64_t t) override {
        if (s.margin_mode && margin) {
            rule(t, FIRMWARE, "margin_reset", "%s: MARGIN MODE still set at the end; RESET MARGIN MODE comes before "
                 "CHECK ALL BYTES [%s]", s.part, s.cite_flow);
        }
        if (has_overprogram()) {
            for (const auto& kv : verified_after) {
                if (overprogrammed.count(kv.first) == 0 && std_bytes.count(kv.first) == 0) {
                    rule(t, FIRMWARE, "overprogram", "%s: byte 0x%05X verified after %u pulses and got no "
                         "overprogram pulse [%s]", s.part, (unsigned)kv.first, (unsigned)kv.second, s.cite_flow);
                    break;
                }
            }
        }
        /* A byte that got the last pulse of the algorithm with no good verify
         * ends the flow at FAIL: no final check follows. */
        if (s.final_vcc1_mv && !algorithm_failed()) {
            for (const auto& kv : pulses) {
                if (kv.second == 0 || std_bytes.count(kv.first)) {
                    continue;
                }
                if (final_read.count(kv.first) == 0) {
                    rule(t, FIRMWARE, "final_check", "%s: byte 0x%05X was not read at the final check after the last "
                         "program pulse [%s]", s.part, (unsigned)kv.first, s.cite_flow);
                }
                /* The HARDWARE rule stands alone: a missing final check must
                 * not hide it. It applies only to a level outside the read
                 * VCC (W27C512: the compare at 5 V is a normal read). */
                if (final_levels_outside_read() &&
                    (final_v1.count(kv.first) == 0 || (s.final_vcc2_mv && final_v2.count(kv.first) == 0))) {
                    rule(t, HARDWARE, "final_vcc", "%s: byte 0x%05X was not read at VCC %u mV%s after its last pulse; "
                         "the final check needs these levels [%s]", s.part, (unsigned)kv.first, s.final_vcc1_mv,
                         s.final_vcc2_mv ? " and at the second VCC level" : "", s.cite_flow);
                }
            }
        }
        if (erase_pulses > 0) {
            if (erase_read.size() < s.size) {
                rule(t, FIRMWARE, "erase_verify", "%s: %u of %u bytes read after the last erase pulse; the erase "
                     "verify reads every byte [%s]", s.part, (unsigned)erase_read.size(), (unsigned)s.size,
                     s.cite_erase);
            } else if (s.erase_compare_vcc_mv && erase_compared.size() < s.size) {
                /* Only after a whole verify pass: a missing verify is not
                 * also a missing compare. */
                rule(t, FIRMWARE, "erase_compare", "%s: %u of %u bytes compared to FF at VCC %u mV after the erase "
                     "verify; Smart Erase compares all bytes [%s]", s.part, (unsigned)erase_compared.size(),
                     (unsigned)s.size, s.erase_compare_vcc_mv, s.cite_erase);
            }
            /* The HARDWARE rule stands alone: a missing erase verify must not
             * hide it. */
            if (erase_verified.size() < s.size) {
                rule(t, HARDWARE, "erase_vcc", "%s: the erase verify read %u of %u bytes at VCC %u mV; it needs "
                     "every byte at that level [%s]", s.part, (unsigned)erase_verified.size(), (unsigned)s.size,
                     s.erase_verify_vcc_mv, s.cite_erase);
            }
        }
    }

private:
    enum PulseType { NONE, PROGRAM, MARGIN, ERASE };

    const EpromSpec& s;
    Pins cur;
    bool have = false;

    uint64_t t_addr = 0, t_data = 0, t_ce = 0, t_ce_rise = 0, t_g = 0, t_pgm = 0, t_a10 = 0, t_vcc = 0;
    uint16_t start_vcc = 0;         /* VCC at the start of the pulse in progress */
    std::set<uint32_t> std_bytes;   /* bytes programmed with the standard method */
    bool vpp_up = false;
    uint64_t t_vpp_up = 0, t_vpp_down = 0;
    bool a9_hv = false;
    uint64_t t_a9_up = 0;

    /* The pulse in progress. */
    PulseType type = NONE;
    bool valid = false;
    uint64_t start = 0;
    uint32_t pulse_address = 0;
    bool mode_reported_for_ce = false;

    /* After the last pulse. */
    bool after_pulse = false;
    bool after_margin = false;
    bool after_erase = false;
    bool margin_pending_a9 = false;
    uint64_t last_end = 0;

    std::map<uint32_t, uint32_t> valid_pulses;
    std::map<uint32_t, uint8_t> target;
    std::map<uint32_t, uint32_t> verified_after;
    std::set<uint32_t> overprogrammed;
    std::set<uint32_t> read_since_pulse;
    std::set<uint32_t> final_read;
    std::set<uint32_t> final_v1;
    std::set<uint32_t> final_v2;
    bool erases_pending_verify = false;
    std::set<uint32_t> erase_read;
    std::set<uint32_t> erase_verified;
    std::set<uint32_t> erase_compared;
    bool erase_verify_failed = false; /* a read after the last erase pulse was not FF */

    static unsigned long long ull(uint64_t v) { return (unsigned long long)v; }

    /* TMS2532: A11 is the level of pin 18, the /CE line of the shield. */
    uint32_t adapt_address(uint32_t address, bool ce_low) const {
        if (!s.a11_on_ce_line) {
            return address;
        }
        return (address & 0x7FFu) | (ce_low ? 0u : 0x800u);
    }
    Pins adapt(const Pins& in) const {
        Pins p = in;
        p.address = adapt_address(in.address, in.ce_low);
        return p;
    }
    /* A VCC level of a flowchart, read with the programming VCC tolerance of
     * the same datasheets (+- 0.25 V). */
    static bool near(uint16_t mv, uint16_t want) { return want != 0 && mv + 250 >= want && mv <= want + 250; }

    /* A byte reached max_pulses and never verified: the flow chart ends at
     * FAIL. */
    bool algorithm_failed() const {
        if (s.max_pulses == 0 || s.max_pulses == kNoPulseLimit) {
            return false;
        }
        for (const auto& kv : pulses) {
            if (kv.second >= s.max_pulses && verified_after.count(kv.first) == 0) {
                /* 2764: after the limit, the overprogram pulse and its
                 * failed verify end the flow at DEVICE FAILED. */
                if (!s.overprogram_at_limit ||
                    (overprogrammed.count(kv.first) && read_since_pulse.count(kv.first))) {
                    return true;
                }
            }
        }
        return false;
    }

    /* A pulse width of the standard method (2764 kind). */
    bool std_width(uint64_t width) const {
        return s.std_tpw_max_us != 0 && width >= s.std_tpw_min_us && width <= s.std_tpw_max_us;
    }

    /* The final check needs a VCC level that is not a read VCC. */
    bool final_levels_outside_read() const {
        return !s.vcc_read.contains(s.final_vcc1_mv) || (s.final_vcc2_mv && !s.vcc_read.contains(s.final_vcc2_mv));
    }

    bool has_overprogram() const { return s.overprogram_factor != 0 || s.topw_max_us != 0; }

    bool pending_verify(uint32_t address) const {
        auto it = pulses.find(address);
        return it != pulses.end() && it->second > 0 && read_since_pulse.count(address) == 0;
    }

    /* VPP at the program or the erase level. */
    bool vpp_at_level(const Pins& p) const { return s.vpp.contains(p.vpp_mv) || s.vpe.contains(p.vpp_mv); }

    /* G at VIL: for a G/VPP part the OE/VPP pin voltage, else /OE. */
    bool g_low(const Pins& p) const { return s.vpp_on_oe ? p.vpp_mv <= kVilMaxMv : p.oe_low; }
    /* G at VIH (a TTL high, not a high voltage). */
    bool g_high(const Pins& p) const {
        return s.vpp_on_oe ? (p.vpp_mv >= kVihMinMv && p.vpp_mv <= s.vih_max_mv) : !p.oe_low;
    }

    void on_address_change(uint32_t from, uint32_t to, uint64_t t) {
        t_addr = t;
        if (s.margin_mode && ((from ^ to) >> s.margin_set_bit) & 1) {
            t_a10 = t;
            if (after_margin && t < last_end + s.t_exa10x_us) {
                rule(t, FIRMWARE, "tEXA10X", "%s: A10 changed %llu us after /CE high; tEXA10X is %llu us [%s]", s.part,
                     ull(t - last_end), ull(s.t_exa10x_us), s.cite_margin);
            }
        }
        /* MARGIN MODE decodes only A8, A9 and A10. A10 changes while E is low,
         * tA10HEH / tA10LEH before E rises (M27C512.pdf p.15 Figure 8), so no
         * address hold applies to it. */
        if (type == PROGRAM || type == ERASE) {
            rule(t, FIRMWARE, type == ERASE ? "tAHC" : "tAH", "%s: the address changed during the %s pulse [%s]",
                 s.part, type == ERASE ? "erase" : "program", type == ERASE ? s.cite_erase : s.cite_ac);
        } else if (after_erase && t < last_end + s.t_ahc_us) {
            rule(t, FIRMWARE, "tAHC", "%s: the address changed %llu us after the erase pulse; TAHC is %llu us [%s]",
                 s.part, ull(t - last_end), ull(s.t_ahc_us), s.cite_ac);
        } else if (after_pulse && t < last_end + s.t_ah_us) {
            rule(t, FIRMWARE, "tAH", "%s: the address changed %llu us after the program pulse; tAH is %llu us [%s]",
                 s.part, ull(t - last_end), ull(s.t_ah_us), s.cite_ac);
        } else if (after_pulse && vpp_up && s.t_ah_vpp_held_us && t <= last_end + s.t_ah_vpp_held_us) {
            rule(t, FIRMWARE, "tAH", "%s: the address changed %llu us after the program pulse with VPP held; tAH is "
                 "more than %llu us then [%s]", s.part, ull(t - last_end), ull(s.t_ah_vpp_held_us), s.cite_ac);
        }
    }

    void on_data_change(uint64_t t) {
        t_data = t;
        if (type == PROGRAM) {
            rule(t, FIRMWARE, "tDH", "%s: the data changed during the program pulse [%s]", s.part, s.cite_ac);
        } else if (after_pulse && t < last_end + s.t_dh_us) {
            rule(t, FIRMWARE, "tDH", "%s: the data changed %llu us after the program pulse; tDH is %llu us [%s]",
                 s.part, ull(t - last_end), ull(s.t_dh_us), s.cite_ac);
        }
    }

    void check_levels(const Pins& p, uint64_t t) {
        if (p.vpp_mv > s.vpp_abs_max_mv) {
            rule(t, FIRMWARE, "vpp_abs", "%s: %u mV on the VPP pin; the absolute maximum is %u mV [%s]", s.part,
                 p.vpp_mv, s.vpp_abs_max_mv, s.cite_abs);
        }
        if (p.a9_mv > s.a9_abs_max_mv) {
            rule(t, FIRMWARE, "a9_abs", "%s: %u mV on A9; the absolute maximum is %u mV [%s]", s.part, p.a9_mv,
                 s.a9_abs_max_mv, s.cite_abs);
        }
        if (s.cite_vcc_seq && p.vpp_mv > s.vih_max_mv && p.vcc_mv < s.vcc_read.min_mv) {
            rule(t, FIRMWARE, "vcc_seq", "%s: VPP at %u mV with VCC at %u mV; VCC must be applied simultaneously with "
                 "or before VPP [%s]", s.part, p.vpp_mv, p.vcc_mv, s.cite_vcc_seq);
        }
        if (p.a9_mv > s.vih_max_mv && !s.vid.contains(p.a9_mv) && !s.vpe.contains(p.a9_mv) &&
            s.vid.has()) {
            rule(t, FIRMWARE, "a9_level", "%s: A9 at %u mV; it must be a TTL level or VID %u-%u mV [%s]", s.part,
                 p.a9_mv, s.vid.min_mv, s.vid.max_mv, s.cite_id);
        }
        if (s.vpp_5v_outside_program && s.vpp.contains(p.vpp_mv) && !p.ce_low && p.oe_low) {
            rule(t, FIRMWARE, "vpp_standby", "%s: VPP at %u mV with CE high and OE low (standby); VPP must be +5 V "
                 "except to program, verify and inhibit [%s]", s.part, p.vpp_mv, s.cite_modes);
        }
    }

    /* Which pulse the pins select now. */
    PulseType selected(const Pins& p, uint64_t t) {
        const bool a9_logic = p.a9_mv <= s.vih_max_mv;
        if (s.kind != CE_LOW) {
            /* The control pins of the program pulse. The mode table gives
             * the pulse only with VPP at the program level: with VPP at
             * another high level the pins select no mode. */
            bool pulse_pins = p.ce_low && p.we_low && (s.pgm_oe_any || g_high(p)); /* PGM_LOW */
            if (s.kind == CE_HIGH) {
                pulse_pins = !p.ce_low && !p.oe_low;
            } else if (s.kind == PD_LOW) {
                pulse_pins = p.oe_low;
            }
            if (pulse_pins && s.vpp.contains(p.vpp_mv)) {
                return PROGRAM;
            }
            if (!pulse_pins || p.vpp_mv <= s.vih_max_mv) {
                mode_reported_for_ce = false;
            } else if (!mode_reported_for_ce) {
                mode_reported_for_ce = true;
                rule(t, FIRMWARE, "mode", "%s: the program pulse pins with VPP at %u mV select no mode; program needs "
                     "VPP at %u-%u mV [%s]", s.part, p.vpp_mv, s.vpp.min_mv, s.vpp.max_mv, s.cite_modes);
            }
            return NONE;
        }
        /* CE_LOW with VPP on G, or (27256 kind) on a separate VPP pin with /OE
         * at VIH. With /OE low that is a read or a verify, not a pulse. */
        if (!p.ce_low || p.vpp_mv <= s.vih_max_mv || (!s.vpp_on_oe && p.oe_low)) {
            mode_reported_for_ce = false;
            return NONE;
        }
        if (s.vpp.contains(p.vpp_mv) && a9_logic) {
            return PROGRAM;
        }
        const bool a8_high = (p.address >> s.margin_select_bit) & 1;
        if (s.margin_mode && s.vpp.contains(p.vpp_mv) && s.vid.contains(p.a9_mv) && a8_high) {
            return MARGIN;
        }
        if (s.vpe.contains(p.vpp_mv) && s.vpe.contains(p.a9_mv)) {
            return ERASE;
        }
        if (!mode_reported_for_ce) {
            mode_reported_for_ce = true;
            rule(t, FIRMWARE, "mode", "%s: /CE low with G/VPP at %u mV, A9 at %u mV and A8 %s selects no mode; "
                 "program needs G/VPP at %u-%u mV and A9 at a TTL level [%s]", s.part, p.vpp_mv, p.a9_mv,
                 a8_high ? "high" : "low", s.vpp.min_mv, s.vpp.max_mv, s.cite_modes);
        }
        return NONE;
    }

    void update_pulse(const Pins& p, uint64_t t) {
        const PulseType now = selected(p, t);
        if (now == type) {
            return;
        }
        if (type != NONE) {
            end_pulse(p, t);
        }
        if (now != NONE) {
            start_pulse(now, p, t);
        }
    }

    void start_pulse(PulseType ty, const Pins& p, uint64_t t) {
        type = ty;
        start = t;
        pulse_address = p.address % s.size;
        valid = true;
        after_pulse = after_margin = after_erase = false;
        const char* cite = ty == ERASE ? s.cite_erase : (ty == MARGIN ? s.cite_margin : s.cite_ac);

        if (ty == MARGIN) {
            if (t_vpp_up < t_a9_up + s.t_a9h_vph_us) {
                rule(t, FIRMWARE, "tA9HVPH", "%s: VPP rose %lld us after A9 reached VID; tA9HVPH is %llu us [%s]",
                     s.part, (long long)(t_vpp_up - t_a9_up), ull(s.t_a9h_vph_us), s.cite_margin);
            }
            if (t < t_vpp_up + s.t_vph_el_us) {
                rule(t, FIRMWARE, "tVPHEL", "%s: E fell %llu us after VPP rose; tVPHEL is %llu us [%s]", s.part,
                     ull(t - t_vpp_up), ull(s.t_vph_el_us), s.cite_margin);
            }
            return;
        }
        if (t < t_vpp_up + s.t_vps_us) {
            rule(t, FIRMWARE, "tVPS", "%s: %s pulse %llu us after VPP reached %u mV; tVPS is %llu us [%s]", s.part,
                 ty == ERASE ? "erase" : "program", ull(t - t_vpp_up), p.vpp_mv, ull(s.t_vps_us), cite);
        }
        if (t < t_addr + s.t_as_us) {
            rule(t, FIRMWARE, "tAS", "%s: the address changed %llu us before the pulse; tAS is %llu us [%s]", s.part,
                 ull(t - t_addr), ull(s.t_as_us), cite);
        }
        if (!p.data_driven || t < t_data + s.t_ds_us) {
            rule(t, FIRMWARE, "tDS", "%s: the data %s before the pulse; tDS is %llu us [%s]", s.part,
                 p.data_driven ? "changed too short a time" : "was not driven", ull(s.t_ds_us), cite);
        }
        if ((s.kind != CE_LOW || !s.vpp_on_oe) && s.t_oes_us && t < t_g + s.t_oes_us) {
            rule(t, FIRMWARE, "tOES", "%s: /OE went high %llu us before the pulse; tOES is %llu us [%s]", s.part,
                 ull(t - t_g), ull(s.t_oes_us), cite);
        }
        if (s.t_vcs_us && t < t_vcc + s.t_vcs_us) {
            rule(t, FIRMWARE, "tVCS", "%s: %s pulse %llu us after VCC changed to %u mV; tVCS is %llu us [%s]", s.part,
                 ty == ERASE ? "erase" : "program", ull(t - t_vcc), p.vcc_mv, ull(s.t_vcs_us), cite);
        }
        if (s.kind == PGM_LOW && s.pgm_overlap) {
            /* The overlap of /CE and /PGM low: a pulse that begins on /PGM
             * needs /CE low tCES before; one that begins on /CE is allowed. */
            if (t_pgm == t && t_ce != t && t < t_ce + s.t_ces_us) {
                rule(t, FIRMWARE, "tCES", "%s: /PGM fell %llu us after /CE; tCES is %llu us. The pulse programs "
                     "nothing [%s]", s.part, ull(t - t_ce), ull(s.t_ces_us), cite);
                valid = false;
            }
        } else if (s.kind == PGM_LOW) {
            /* The pulse must start on /PGM, with /CE already low tCES. */
            if (t_pgm != t || t < t_ce + s.t_ces_us) {
                rule(t, FIRMWARE, "tCES", "%s: the program pulse did not begin on /PGM %llu us or more after /CE fell "
                     "(%s). The pulse programs nothing [%s]", s.part, ull(s.t_ces_us),
                     t_pgm != t ? "/PGM was already low" : "/CE fell too late", cite);
                valid = false;
            }
        }
        if (ty == ERASE) {
            if (erase_pulses > 0 && !erase_verify_failed) {
                rule(t, FIRMWARE, "erase_verify_between", "%s: erase pulse %u with no failed erase verify since pulse "
                     "%u; Smart Erase gives the next pulse only when a byte fails the verify [%s]", s.part,
                     (unsigned)(erase_pulses + 1), (unsigned)erase_pulses, s.cite_erase);
            }
            if (pulse_address != 0 || !p.data_driven || p.data != 0xFF) {
                rule(t, FIRMWARE, "erase_pins", "%s: erase pulse with the address 0x%05X and the data %02Xh%s; the "
                     "address pins must be low and the data pins high [%s]", s.part, (unsigned)pulse_address, p.data,
                     p.data_driven ? "" : " (not driven)", s.cite_erase);
                valid = false;
            }
            if (!s.vce.contains(p.vcc_mv)) {
                rule(t, HARDWARE, "vcc_prog", "%s: erase at VCC %u mV; VCE is %u-%u mV [%s]", s.part, p.vcc_mv,
                     s.vce.min_mv, s.vce.max_mv, s.cite_erase_dc);
            }
            return;
        }
        start_vcc = p.vcc_mv;
        /* A part with a standard method: the width tells the method, so the
         * VCC check waits for the end of the pulse. */
        if (s.std_tpw_max_us == 0 && !s.vcc_prog.contains(p.vcc_mv)) {
            rule(t, HARDWARE, "vcc_prog", "%s: program pulse at VCC %u mV; VCC must be %u-%u mV [%s]", s.part,
                 p.vcc_mv, s.vcc_prog.min_mv, s.vcc_prog.max_mv, s.cite_dc);
        }
    }

    void end_pulse(const Pins& p, uint64_t t) {
        const PulseType ty = type;
        type = NONE;
        last_end = t;
        const uint64_t width = t - start;

        if (ty == MARGIN) {
            const bool set = (p.address >> s.margin_set_bit) & 1;
            if (t < t_a10 + s.t_a10_eh_us) {
                rule(t, FIRMWARE, set ? "tA10HEH" : "tA10LEH", "%s: A10 %s %llu us before E rose; it must be %llu us "
                     "[%s]", s.part, set ? "high" : "low", ull(t - t_a10), ull(s.t_a10_eh_us), s.cite_margin);
            }
            if (p.ce_low) {
                rule(t, FIRMWARE, "tEXVPX", "%s: VPP or A9 left the margin levels before E rose [%s]", s.part,
                     s.cite_margin);
                return;
            }
            margin = set;
            if (set) {
                margin_sets++;
            } else {
                margin_resets++;
            }
            after_margin = true;
            margin_pending_a9 = true;
            return;
        }

        if (ty == ERASE) {
            erase_pulses++;
            after_erase = true;
            if (s.max_erase_pulses && erase_pulses > s.max_erase_pulses) {
                rule(t, FIRMWARE, "max_erase", "%s: erase pulse %u; the algorithm allows %u [%s]", s.part,
                     (unsigned)erase_pulses, (unsigned)s.max_erase_pulses, s.cite_erase);
            }
            if (width < s.tpwe_min_us || width > s.tpwe_max_us) {
                rule(t, FIRMWARE, "tPWE", "%s: erase pulse of %llu us; TPWE is %llu-%llu us [%s]", s.part, ull(width),
                     ull(s.tpwe_min_us), ull(s.tpwe_max_us), s.cite_ac);
                valid = false;
            }
            if (p.ce_low) {
                /* The pulse ended on G/VPP or A9, not on /CE. */
                rule(t, FIRMWARE, "tVPH", "%s: G/VPP or A9 left VPE before /CE rose [%s]", s.part, s.cite_ac);
                valid = false;
            }
            erases_pending_verify = true;
            erase_read.clear();
            erase_verified.clear();
            erase_compared.clear();
            erase_verify_failed = false;
            if (valid && ++erases >= erase_pulses_needed) {
                uv_erase();
            }
            return;
        }

        /* A program pulse. How did it end? */
        after_pulse = true;
        const char* cite = s.cite_ac;
        /* CE_LOW. The 27256 kind: /OE low ends the program row too (it is a
         * read or a verify then). */
        bool by_control = !p.ce_low || (!s.vpp_on_oe && p.oe_low);
        if (s.kind == CE_HIGH) {
            by_control = p.ce_low || p.oe_low;
        } else if (s.kind == PGM_LOW) {
            by_control = !p.we_low || !p.ce_low;
        } else if (s.kind == PD_LOW) {
            by_control = !p.oe_low;
        }
        if (!by_control) {
            rule(t, FIRMWARE, s.vpp_on_oe ? "tVPH" : "vpp_drop", "%s: VPP left the program level during the pulse. "
                 "The pulse programs nothing [%s]", s.part, cite);
            valid = false;
        }
        if (s.kind == CE_HIGH && p.oe_low && !p.ce_low) {
            rule(t, FIRMWARE, "tOEH", "%s: OE went low during the program pulse [%s]", s.part, cite);
        }
        /* The overlap pulse (pgm_overlap) can end on either pin. */
        if (s.kind == PGM_LOW && !s.pgm_overlap && !p.ce_low && p.we_low) {
            rule(t, FIRMWARE, "tCES", "%s: /CE rose before /PGM [%s]", s.part, cite);
        }

        const uint32_t a = pulse_address;
        const uint8_t data = p.data;

        /* The standard method (2764 kind): one pulse per byte, no algorithm. */
        if (std_width(width)) {
            if (!s.std_vcc.contains(start_vcc)) {
                rule(t, HARDWARE, "vcc_prog", "%s: standard program pulse at VCC %u mV; VCC must be %u-%u mV [%s]",
                     s.part, start_vcc, s.std_vcc.min_mv, s.std_vcc.max_mv, s.cite_dc);
            }
            std_bytes.insert(a);
            read_since_pulse.erase(a);
            pulses[a]++;
            target[a] = data;
            const uint32_t need = pulses_needed.count(a) ? pulses_needed[a] : 1;
            if (valid && ++valid_pulses[a] >= need) {
                mem[a] &= data;
            }
            return;
        }
        if (s.std_tpw_max_us != 0 && !s.vcc_prog.contains(start_vcc)) {
            rule(t, HARDWARE, "vcc_prog", "%s: program pulse at VCC %u mV; VCC must be %u-%u mV [%s]", s.part,
                 start_vcc, s.vcc_prog.min_mv, s.vcc_prog.max_mv, s.cite_dc);
        }

        /* 2764 kind: after max_pulses initial pulses with no good verify, one
         * overprogram pulse (4 x 15 ms, or 60 ms), then a verify. */
        if (s.overprogram_at_limit && verified_after.count(a) == 0 && pulses[a] >= s.max_pulses &&
            overprogrammed.count(a) == 0) {
            const bool fixed = s.topw_max_us != 0;
            const uint64_t lo = fixed ? s.topw_min_us : (uint64_t)s.overprogram_factor * s.max_pulses * s.tpw_min_us;
            const uint64_t hi = fixed ? s.topw_max_us : (uint64_t)s.overprogram_factor * s.max_pulses * s.tpw_max_us;
            if (width < lo || width > hi) {
                rule(t, FIRMWARE, "tOPW", "%s: overprogram pulse of %llu us at 0x%05X after %u pulses with no good "
                     "verify; it must be %llu-%llu us [%s]", s.part, ull(width), (unsigned)a, (unsigned)s.max_pulses,
                     ull(lo), ull(hi), s.cite_flow);
                valid = false;
            }
            overprogrammed.insert(a);
            read_since_pulse.erase(a); /* the verify after it decides PASS or DEVICE FAILED */
            final_read.clear();
            final_v1.clear();
            final_v2.clear();
            const uint32_t need = pulses_needed.count(a) ? pulses_needed[a] : 1;
            if (valid && ++valid_pulses[a] >= need) {
                mem[a] &= data;
            }
            return;
        }

        /* The overprogram pulse of a byte that verified (2764A). */
        auto v = verified_after.find(a);
        if (has_overprogram() && v != verified_after.end() && overprogrammed.count(a) == 0) {
            const bool fixed = s.topw_max_us != 0;
            const uint64_t lo = fixed ? s.topw_min_us : (uint64_t)s.overprogram_factor * v->second * s.tpw_min_us;
            const uint64_t hi = fixed ? s.topw_max_us : (uint64_t)s.overprogram_factor * v->second * s.tpw_max_us;
            if (width < lo || width > hi) {
                rule(t, FIRMWARE, "tOPW", "%s: overprogram pulse of %llu us at 0x%05X after %u pulses; tOPW is "
                     "%llu-%llu us [%s]", s.part, ull(width), (unsigned)a, (unsigned)v->second, ull(lo), ull(hi),
                     fixed ? s.cite_ac : s.cite_flow);
            }
            overprogrammed.insert(a);
            return;
        }
        if (s.max_pulses > 0) {
            if (verified_after.count(a) && (!has_overprogram() || overprogrammed.count(a))) {
                rule(t, FIRMWARE, "after_verify", "%s: a pulse on 0x%05X after it verified; the algorithm gives %s "
                     "[%s]", s.part, (unsigned)a, has_overprogram() ? "one overprogram pulse only"
                                                                          : "no more pulses (no overprogram pulse)",
                     s.cite_flow);
            }
            if (pulses[a] > 0 && read_since_pulse.count(a) == 0) {
                rule(t, FIRMWARE, "verify_between", "%s: two pulses on 0x%05X with no verify between them [%s]",
                     s.part, (unsigned)a, s.cite_flow);
            }
            if (s.max_pulses != kNoPulseLimit && pulses[a] + 1 > s.max_pulses) {
                rule(t, FIRMWARE, "max_pulses", "%s: pulse %u on 0x%05X; the algorithm allows %u [%s]", s.part,
                     (unsigned)(pulses[a] + 1), (unsigned)a, (unsigned)s.max_pulses, s.cite_flow);
            }
            if (s.margin_mode && !margin) {
                rule(t, FIRMWARE, "margin", "%s: program pulse with MARGIN MODE not set; PRESTO IIB sets it before "
                     "the first pulse [%s]", s.part, s.cite_flow);
            }
        }
        read_since_pulse.erase(a);
        /* The final check comes after the last pulse of the operation. */
        final_read.clear();
        final_v1.clear();
        final_v2.clear();
        pulses[a]++;
        target[a] = data;
        if (width < s.tpw_min_us || width > s.tpw_max_us) {
            rule(t, FIRMWARE, "tPW", "%s: program pulse of %llu us; tPW is %llu-%llu us [%s]", s.part, ull(width),
                 ull(s.tpw_min_us), ull(s.tpw_max_us), cite);
            valid = false;
        }
        if (!valid) {
            return;
        }
        const uint32_t need = pulses_needed.count(a) ? pulses_needed[a] : 1;
        if (++valid_pulses[a] >= need) {
            mem[a] &= data;
        }
    }
};

}  // namespace ds
