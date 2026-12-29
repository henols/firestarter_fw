/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * A UV (or electrically erasable) EPROM programmed with pulses (protocols
 * 0x07, 0x08 and 0x0B). The model works on pin levels: the socket (or the
 * self-test driver _shared/ds_pins.h) gives it every change of the address,
 * the data, /CE, /OE, /PGM and the levels on VCC, VPP and A9
 * (Chip::pins), and every read (Chip::read). The levels are the four of
 * the socket (ds_socket.h, Level): the program and the program verify need
 * VPP on the VPP pin, the identifier needs VPE on A9, and the erase needs VPE
 * on the VPP pin and A9. A step of a flowchart that differs from another
 * step only in its VCC value (CHECK ALL BYTES at 6 V and at 4.2 V) is one
 * step here: VCC is LOGIC_HIGH, at the datasheet value, in each mode. One EpromSpec per part gives
 * the values and the pages (eprom27_parts.h).
 *
 * A datasheet rule is a hard rule. Each rule is checked every time it
 * applies, and a test cannot switch it off. The model records a broken rule
 * once per key, with its page. The keys:
 *
 *   Electrical (each pin change)
 *  *     vpp_switch       (AM2716, MBM2716) VPP switched between +5 V and the
 *                      program level with /OE and CE/PGM high; (MBM2732)
 *                      with /CE low
 *     vcc_seq          VPP or VPE on the VPP pin while VCC is off ("VCC must
 *                      be applied simultaneously with or before VPP")
 *     vpp_standby      (2716) VPP at the VPP level in a mode where it
 *                      must be +5 V (standby or output disable)
 *     mode             /CE low with a high voltage on the pins that selects
 *                      no mode of the mode table; or the pins of the program
 *                      pulse with the VPP pin at VPE (not the VPP level)
 *   Program pulse (the pulse kind of the part: /CE low with VPP on G, /PGM
 *   low with /CE low, /CE high with /OE high, or PD/PGM low with VPP at the
 *   program level)
 *     tPW              width outside tPW min..max; the pulse programs nothing
 *     tVPS             VPP on the VPP pin less than tVPS before the pulse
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
 *     tVCS             VCC on less than tVCS before the pulse
 *     tVS              (W27C512) VPP rose with /CE low or less than TVS
 *                      after /CE rose
 *   Algorithm
 *     verify_between   a second pulse on a byte with no verify read between
 *     max_pulses       a pulse past the initial pulses the algorithm allows
 *     after_verify     a pulse on a byte that verified (no overprogram)
 *     overprogram      a verified byte without its X-times pulse (2764A)
 *     tOPW             an overprogram pulse outside X * 3 * tPW (2764A) or
 *                      outside the fixed tOPW range (Am2716B, Am2732B); the
 *                      overprogram pulse after the pulse limit (2764)
 *     margin           (M27C512) a program pulse with MARGIN MODE not set
 *                      (HARDWARE on the shield: MARGIN MODE needs VPP on G
 *                      and VPE on A9 at the same time, and the shield has
 *                      one rail, Chip::one_rail)
 *     margin_reset     (M27C512) margin mode still set at the end
 *     tA9HVPH, tVPHEL, tA10HEH, tA10LEH, tEXA10X, tEXVPX, tVPXA9X
 *                      (M27C512 Table 12) margin set/reset timing
 *     final_check      a programmed byte with no read at the final check
 *                      conditions (the VPP pin at its read level) after the
 *                      last program pulse of the operation ("compare all
 *                      bytes" comes after the last address: a later pulse
 *                      can disturb a byte)
 *   Read and verify
 *     verify_vpp       (TMS2532) a read with PD/PGM low and the VPP pin at
 *                      VPP: that is a program pulse, and the outputs are
 *                      inputs. The verify is a read at VPP +5 V
 *     tACC             data sampled less than the access time after /CE,
 *                      G or the address changed
 *     verify_g         (G/VPP parts) a read with G not at VIL: outputs Hi-Z
 *     verify_mode      a verify after a pulse without the verify conditions
 *                      (the VPP pin at VPP, /PGM high)
 *     tVR              (G/VPP parts) /CE low less than tVR after VPP left G
 *     tQXGL            (M27C256B) /G fell less than tQXGL after the data
 *                      inputs changed
 *     verify_ce        (M27C256B) a read with /E low and the VPP pin at VPP:
 *                      no mode (the verify is /E high, /G low)
 *     vpp_level        a read with the VPP pin neither at its read level
 *                      (LOGIC_HIGH, or LOGIC_LOW where VSS is allowed) nor at
 *                      VPP (27011: LOGIC_LOW is the Page-Reset row; W27C020:
 *                      VPE is the Erase Verify row)
 *     read_pgm         (2764A) a read with /PGM low (27011: not in the
 *                      Page-Reset row, PGM/WE X)
 *   Identifier (A9 at VID: VPE)
 *     a9_level         A9 at VPP: it must be a logic level or VID (VPE)
 *                      (MX26C1000A: the Erase row has A9 at VPP)
 *     no_id            A9 at a high voltage on a part with no identifier
 *     id_lines         an address line other than A0 high in identifier mode
 *     id_vpp           the VPP pin not at VCC (LOGIC_HIGH) in identifier
 *                      mode (HARDWARE when the shield cannot give the VPP pin
 *                      LOGIC_HIGH while A9 is at VPE)
 *   Erase (W27C512, SST27SF, MX26C1000A, MX26C4000B)
 *     tPWE             erase pulse width outside TPWE
 *     erase_pins       (W27C512) address pins not low or data pins not
 *                      driven high
 *     tAHC             address changed less than TAHC after the erase pulse
 *     tA9S             A9 at the erase level less than tA9S before the pulse
 *     tA9H, tVPH       A9 or VPP left the erase level less than the hold
 *                      time after the pulse
 *     max_erase        more erase pulses than the algorithm allows
 *     preprogram       (MX26C1000A) the first erase pulse with a byte that is
 *                      not 00h ("PROGRAM ALL 0" comes first)
 *     erase_verify_between
 *                      an erase pulse with no failed erase verify read since
 *                      the previous erase pulse
 *     erase_final      (MX26C1000A) the erase verify passed and the one more
 *                      erase pulse of the flowchart did not follow
 *     erase_verify     a byte not read (erase verify) after the last erase
 *     erase_verify_mode
 *                      (MX26C) an erase verify read with the VPP pin not at
 *                      VPP (W27C020: not at VPE)
 *     tEVS             (MX26C1000A) an erase verify read less than tEVS after
 *                      the erase pulse
 *   Page register (Intel 27011, AT27C011: 8 pages of 16 KB, pin 1 VPP/RST)
 *     page_data        a page-select write with D0-D2 not driven
 *     mode             a page-select write that /OE low or pin 1 ends
 *   One pulse per byte (SST27SF) and two algorithms (MX26C1000A)
 *     no_verify        (SST27SF256) a read with VPP at VPPH: the mode table
 *                      has no verify row
 *     tCEH             (SST27SF010/020) /CE rose less than TCEH after /PGM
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
#include "pinout.h"
#include "truth_table.h"

namespace ds {

/* CE_LOW: /CE low with VPP on G. PGM_LOW: /PGM low with /CE low. CE_HIGH:
 * /CE high with /OE high (2716). PD_LOW: PD/PGM (the /OE line, pin 20) low
 * with VPP at the program level (TMS2532: no chip select pin). */
enum PulseKind { CE_LOW, PGM_LOW, CE_HIGH, PD_LOW };

/* EpromSpec::vpp_switch */
enum { VPP_SWITCH_FREE = 0, VPP_SWITCH_OE_CE_HIGH = 1, VPP_SWITCH_CE_LOW = 2 };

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
    const char* cite_read;    /* the read AC table */
    const char* cite_vcc_seq; /* "VCC must be applied with or before VPP" */
    /* The power-up times: no read before t_pur_us, and no program or erase
     * pulse before t_puw_us after VCC rises (0: none). */
    uint64_t t_pur_us;
    uint64_t t_puw_us;
    const char* cite_pu;
    const char* cite_id;      /* the identifier */
    const char* cite_verify;  /* the program verify */

    /* Levels. A separate VPP pin is at VCC (LOGIC_HIGH) to read. */
    bool vpp_read_vss_ok;  /* the read row also allows VSS (M27C1001: "VPP = VCC or VSS") */
    bool vpp_read_any;     /* the read row has "VPP X": any level (AMD Flashrite) */
    bool has_vid;          /* the identifier (A9 at VID) */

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
    bool final_check;            /* the flowchart compares all bytes after the last pulse */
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
     * std_tpw per byte, no verify loop. 0: none. */
    uint64_t std_tpw_min_us, std_tpw_max_us;
    /* 2764, 27128, uPD2764: after max_pulses initial pulses with no good
     * verify, one overprogram pulse, then a verify (FAIL if it fails). */
    bool overprogram_at_limit;

    /* Erase (W27C512): VPE on the VPP pin and A9. false: UV erase only. */
    bool erase_vpe;
    uint64_t tpwe_min_us, tpwe_max_us;
    uint8_t max_erase_pulses;
    uint64_t t_ahc_us;
    const char* cite_erase;

    /* The parts of Memory_Datasheets/ folders 19, 22 and 25. */
    /* The page register (Intel 27011, AT27C011): page_size bytes per page,
     * the page number on D2..D0. A page-select write is the pulse pins with
     * pin 1 at VIH; pin 1 at VIL, or VCC off (below VCLR), resets the page to
     * 0. 0: no page register. */
    uint32_t page_size;
    const char* cite_page;       /* the page-select and page-reset rows */
    /* MX26C1000A: a second program algorithm (On-Board): at most
     * alt_max_pulses, then one overprogram pulse of alt_topw. The two
     * algorithms differ in VCC, which is always correct here, so the
     * overprogram pulse after the verify selects the On-Board algorithm.
     * 0: no second algorithm. */
    uint8_t alt_max_pulses;
    uint64_t alt_topw_min_us, alt_topw_max_us;
    const char* cite_alt_flow;
    /* SST27SF: one pulse per byte and no verify. The algorithm fails only at
     * the final compare. */
    bool no_byte_verify;
    /* SST27SF256: the mode table has no verify row, a read needs VPP at VDD
     * or VSS. */
    bool no_verify_row;
    bool id_vpp_vss_ok;          /* the identifier also with VPP at VSS */
    uint64_t t_ceh_us;           /* /CE low after /PGM rises (SST27SF010 TCEH) */
    /* The erase of the SST27SF and MX26C parts. */
    bool erase_pins_any;         /* address and data pins X (W27C512: low and FF) */
    uint64_t t_a9s_us;           /* A9 at the erase level before the pulse */
    uint64_t t_a9h_us;           /* A9 held at the erase level after the pulse */
    uint64_t t_vph_erase_us;     /* VPP held at the erase level after the pulse */
    uint64_t t_evs_us;           /* the erase pulse to the erase verify read */
    bool erase_verify_with_vpp;  /* the erase verify needs VPP at the program level */
    bool erase_verify_vpe;       /* W27C020: the erase verify needs VPP at VPE; a read at VPE is that row */
    bool erase_preprogram;       /* every byte 00h before the first erase pulse */
    bool erase_final_pulse;      /* one more erase pulse after the verify passes */
    /* MX26C4000B p.3: the erase verify after a pulse may start at the byte
     * that failed; the bytes before it read FFh after an earlier pulse. */
    bool erase_verify_resume;
    const char* cite_erase_ac;   /* the erase times; nullptr: cite_ac */
    /* The erase row gives the program voltage on the VPP pin (SST27SF
     * Chip-Erase: VPPH; MX26C1000A Erase: VPP). The model also takes VPE
     * there. */
    bool erase_vpp_at_vpp;
    /* The erase row gives A9 at the program voltage (MX26C1000A Erase: A9 =
     * VPP). A9 at VPP is then not an a9_level break. */
    bool erase_a9_at_vpp;
    /* 27011 Table 1 Page-Reset, note 7: with VPP/RST at VIL the outputs
     * follow /CE and /OE as in Read, with PGM/WE X. */
    bool page_reset_reads;
    /* AT27C011 p.2 Page Reset: with RST/VPP at VIL the outputs are High Z. */
    bool page_reset_hi_z;
    /* The lowest program voltage (VPP) of the datasheet on the VPP pin (or
     * G/VPP), in mV. 0: not set. Set it from the datasheet only. Above
     * kDropDividerMaxVppMv the socket reports the rail at VPE on the VPP pin
     * as VPP. */
    uint16_t vpp_min_mv;

    /* The truth table of the datasheet (truth_table.h). */
    TruthTable truth;
    /* The DIP pinout of the datasheet (pinout.h). */
    Pinout pinout;
};

class Eprom27 : public Chip {
public:
    explicit Eprom27(const EpromSpec& spec) : s(spec), mem(spec.size, 0xFF) {}

    std::vector<uint8_t> mem;
    const std::vector<uint8_t>* memory() const override { return &mem; }
    std::map<uint32_t, uint32_t> pulses_needed; /* fault: valid pulses this byte needs (default 1) */
    std::map<uint32_t, uint32_t> pulses;        /* initial program pulses per byte */
    uint64_t pulse_min_us = UINT64_MAX;         /* the narrowest initial program pulse */
    uint64_t pulse_max_us = 0;                  /* the widest initial program pulse */
    uint32_t erase_pulses_needed = 1;           /* fault: valid erase pulses the part needs */
    uint32_t erases = 0;                        /* valid erase pulses */
    uint32_t erase_pulses = 0;                  /* every erase pulse */
    uint32_t margin_sets = 0;
    uint32_t margin_resets = 0;
    bool margin = false; /* M27C512: MARGIN MODE is set */

    /* UV erase: every bit to 1. */
    void uv_erase() { memset(mem.data(), 0xFF, mem.size()); }

    /* The state after an erase pulse: the next reads are the erase verify.
     * A truth-table row of the erase verify starts in this state. */
    void after_erase_pulse() { erases_pending_verify = true; }

    void pins(const Pins& in, uint64_t t) override {
        const Pins p = adapt(in);
        if (!have) {
            cur = p;
            have = true;
            t_addr = t_data = t_ce = t_g = t_pgm = t_a10 = t_vcc = t;
            vpp_up = vpp_at_level(p);
            t_vpp_up = t_vpp_down = t;
            a9_hv = is_hv(p.a9);
            t_a9_up = t;
            page = 0; /* the page latch is cleared at power-up */
            check_levels(p, t);
            return;
        }
        const Pins old = cur;
        cur = p;
        /* Pin 1 at VIL (page reset) or VCC off (below VCLR) clears the page
         * latch. */
        if (s.page_size && (p.vpp == LOGIC_LOW || p.vcc == LOGIC_LOW)) {
            page = 0;
        }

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
                if (s.t_ceh_us && (after_pulse || after_erase) && t < last_end + s.t_ceh_us) {
                    rule(t, FIRMWARE, "tCEH", "%s: /CE rose %llu us after /PGM; TCEH is %llu us [%s]", s.part,
                         ull(t - last_end), ull(s.t_ceh_us), after_erase ? erase_ac() : s.cite_ac);
                }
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
        if (p.vcc != old.vcc) {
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
                rule(t, FIRMWARE, "vpp_switch", "%s: VPP switched to %s with %s; VPP must not switch between its "
                     "read level and the program level then [%s]", s.part, level_name(p.vpp),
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
                /* The VPP hold after the pulse: G/VPP parts, and the parts
                 * with a separate VPP pin that give a hold time (SST27SF). */
                const uint64_t hold = after_margin ? s.t_exvpx_us : (after_erase ? s.t_vph_erase_us : s.t_vph_us);
                if ((s.vpp_on_oe || hold) && t < last_end + hold && (after_pulse || after_margin || after_erase)) {
                    rule(t, FIRMWARE, after_margin ? "tEXVPX" : "tVPH",
                         "%s: VPP left the %s level %llu us after the pulse; it must stay %llu us [%s]", s.part,
                         after_erase ? "erase" : "program", ull(t - last_end), ull(hold),
                         after_margin ? s.cite_margin : (after_erase ? erase_ac() : s.cite_ac));
                }
            }
        }
        const bool a9_hv_now = is_hv(p.a9);
        if (a9_hv_now != a9_hv) {
            a9_hv = a9_hv_now;
            if (a9_hv_now) {
                t_a9_up = t;
            } else {
                t_a9_down = t;
                if (after_erase && s.t_a9h_us && t < last_end + s.t_a9h_us) {
                    rule(t, FIRMWARE, "tA9H", "%s: A9 left the erase level %llu us after the erase pulse; it must "
                         "stay %llu us [%s]", s.part, ull(t - last_end), ull(s.t_a9h_us), erase_ac());
                }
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
        const uint32_t raw = adapt_address(address, cur.ce_low) % s.size; /* the address pins */
        address = in_page(raw);
        const Pins& p = cur;
        if (!have) {
            return 0xFF;
        }
        before_power_up(t, s.t_pur_us, "tPUR", "a read", s.part, s.cite_pu);

        /* 27011 Table 1: the Page-Reset row has PGM/WE X. */
        const bool page_reset_read = s.page_reset_reads && p.vpp == LOGIC_LOW;
        if (s.kind == PGM_LOW && p.we_low && !page_reset_read && (s.read_needs_pgm_high || pending_verify(address))) {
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

        /* Identifier mode: A9 at VID. The address pins, not the page. */
        if (is_hv(p.a9)) {
            if (!s.has_vid) {
                rule(t, FIRMWARE, "no_id", "%s: A9 at %s; the part has no identifier and its inputs are TTL [%s]",
                     s.part, level_name(p.a9), s.cite_modes);
                return mem[address];
            }
            if (s.id_other_lines_low && (raw & ~((uint32_t)0x201 | s.id_any_mask)) != 0) {
                rule(t, FIRMWARE, "id_lines", "%s: identifier read at address 0x%05X; all address lines other than A0 "
                     "must be at VIL [%s]", s.part, (unsigned)raw, s.cite_id);
            }
            if (!s.vpp_on_oe && s.id_vpp_at_vcc && p.vpp != LOGIC_HIGH &&
                !(s.id_vpp_vss_ok && p.vpp == LOGIC_LOW)) {
                /* HARDWARE when the shield cannot give the VPP pin
                 * LOGIC_HIGH while A9 is at VPE (Chip::vpp_high_needs_rail_off). */
                rule(t, vpp_high_needs_rail_off ? HARDWARE : FIRMWARE, "id_vpp",
                     "%s: identifier read with VPP at %s; it needs VPP at VCC (LOGIC_HIGH)%s [%s]", s.part,
                     level_name(p.vpp), s.id_vpp_vss_ok ? " or VSS" : "", s.cite_id);
            }
            return (raw & 1) ? s.device_id : s.manufacturer_id;
        }

        /* The VPP pin of a part with a separate VPP pin: the read level
         * (VCC), or VPP (program verify). */
        const bool vpp_prog = p.vpp == VPP;
        /* W27C020 p.3: VPP at VPE is the Erase Verify row, which follows an
         * erase pulse. A read at VPE with no erase before it is in no row. */
        const bool vpp_erase_verify = s.erase_verify_vpe && p.vpp == VPE && erases_pending_verify;
        if (!s.vpp_on_oe && !s.vpp_read_any && !vpp_prog && !vpp_erase_verify && p.vpp != LOGIC_HIGH &&
            !(s.vpp_read_vss_ok && p.vpp == LOGIC_LOW) && !page_reset_read) {
            rule(t, FIRMWARE, "vpp_level", "%s: read with VPP at %s; VPP must be at VCC (LOGIC_HIGH)%s, or at VPP "
                 "for a verify [%s]", s.part, level_name(p.vpp), s.vpp_read_vss_ok ? " or VSS" : "", s.cite_modes);
        }

        /* M27C256B: the read row needs VPP = VCC and the verify row /E at VIH,
         * so /E low with VPP at the program level is no mode. */
        if (s.verify_needs_ce_high && p.ce_low && vpp_prog) {
            rule(t, FIRMWARE, "verify_ce", "%s: read with /E low and VPP at VPP; that is no mode. The verify is /E "
                 "at VIH, /G at VIL [%s]", s.part, s.cite_modes);
        }
        /* SST27SF256: no verify row; a read needs VPP at VDD or VSS. */
        if (s.no_verify_row && !s.vpp_on_oe && vpp_prog) {
            rule(t, FIRMWARE, "no_verify", "%s: read with VPP at VPP; the mode table has no verify row, and the read "
                 "needs VPP at VDD or VSS [%s]", s.part, s.cite_modes);
        }

        /* The verify after a pulse. */
        if (pending_verify(address)) {
            if (s.verify_with_vpp && !vpp_prog) {
                rule(t, FIRMWARE, "verify_mode", "%s: verify of 0x%05X with VPP at %s; the verify needs VPP at VPP "
                     "[%s]", s.part, (unsigned)address, level_name(p.vpp), s.cite_verify);
            }
            read_since_pulse.insert(address);
            if (mem[address] == target[address] && verified_after.count(address) == 0) {
                verified_after[address] = pulses[address];
            }
        }
        /* A read at the final check conditions: VPP at its read level (or G
         * at VIL), margin mode reset. */
        if ((s.vpp_on_oe || (!vpp_prog && !vpp_erase_verify)) && !margin) {
            final_read.insert(address);
        }
        if (erases_pending_verify) {
            /* MX26C: the erase verify row has VPP at the program level, and
             * the MX26C1000A reads tEVS after the erase pulse. */
            if (s.erase_verify_with_vpp && !vpp_prog) {
                rule(t, FIRMWARE, "erase_verify_mode", "%s: erase verify read with VPP at %s; the erase verify "
                     "needs VPP at VPP [%s]", s.part, level_name(p.vpp), s.cite_erase);
            }
            if (s.erase_verify_vpe && !vpp_erase_verify) {
                rule(t, FIRMWARE, "erase_verify_mode", "%s: erase verify read with VPP at %s; the erase verify "
                     "needs VPP at VPE [%s]", s.part, level_name(p.vpp), s.cite_erase);
            }
            if (s.t_evs_us && t < erase_end + s.t_evs_us) {
                rule(t, FIRMWARE, "tEVS", "%s: erase verify read %llu us after the erase pulse; tEVS is %llu us [%s]",
                     s.part, ull(t - erase_end), ull(s.t_evs_us), erase_ac());
            }
            erase_read.insert(address);
            if (mem[address] != 0xFF && !erase_verify_failed) {
                erase_verify_failed = true;
                erase_first_fail = address;
            }
        }
        return mem[address];
    }

    /* G/VPP parts: a read with /CE and the /OE signal low but G/VPP not at
     * VIL. The outputs are off, so the verify reads a floating bus. */
    void floating_read(const Pins& p, uint64_t t) override {
        if (s.kind == PD_LOW && p.oe_low && p.vpp == VPP) {
            rule(t, FIRMWARE, "verify_vpp", "%s: read with PD/PGM low and VPP at VPP; that is a program pulse and "
                 "the outputs are inputs. The verify is the read at VPP +5 V [%s]", s.part, s.cite_verify);
        }
        if (s.vpp_on_oe && p.ce_low && p.oe_low && !g_low(p)) {
            rule(t, FIRMWARE, "verify_g", "%s: read with G/VPP at %s; the outputs are off. The verify needs G at VIL "
                 "[%s]", s.part, level_name(p.vpp), s.cite_verify);
        }
    }

    /* The read and verify rows of the mode table: /CE low and G at VIL (the
     * OE/VPP pin of a G/VPP part). /PGM is not in this test on purpose: a read
     * with /PGM low must reach read(), which records "read_pgm" (2764A.pdf
     * Table 1: Read and Verify need /PGM at VIH). */
    bool outputs_enabled(const Pins& p) const override {
        if (s.kind == PD_LOW) {
            /* TMS2532 p.2: PD/PGM low reads; with VPP at VPP it programs. */
            return p.oe_low && p.vpp != VPP;
        }
        if (s.verify_ce_high && !p.ce_low && p.oe_low && p.vpp == VPP) {
            return true; /* the program verify row */
        }
        if (s.verify_ce_high && s.erase_verify_vpe && !p.ce_low && p.oe_low && p.vpp == VPE) {
            return true; /* W27E040 p.3: the Erase Verify row, /CE at VIH */
        }
        if (s.page_reset_hi_z && p.vpp == LOGIC_LOW) {
            return false; /* AT27C011 p.2: Page Reset, outputs High Z */
        }
        /* AM27C64, AM27C128 p.6: the Program row has OE# X and the outputs
         * are DIN. CE# and PGM# at VIL with VPP on is a program pulse, also
         * with OE# low. */
        if (s.kind == PGM_LOW && s.pgm_oe_any && p.ce_low && p.we_low && p.vpp == VPP) {
            return false;
        }
        return p.ce_low && g_low(p);
    }

    /* The datasheet allows VID on A9 for the identifier and MARGIN MODE, and
     * VPE on A9 for the erase. */
    uint8_t high_voltage_pins() const override { return (s.has_vid || s.erase_vpe) ? HV_A9 : 0; }

    /* The pin diagrams of the family: VPP is pin 21 of a 24-pin part and
     * pin 1 of a 28-pin or 32-pin part. G/VPP is the /OE pin: 20, 22 or 24. */
    uint8_t vpp_pin(uint8_t pins) const override {
        if (s.vpp_on_oe) {
            return (uint8_t)(24 - (32 - pins) / 2);
        }
        return pins == 24 ? 21 : 1;
    }

    uint16_t vpp_min_mv() const override { return s.vpp_min_mv; }

    /* The rules that can be judged only at the end of the operation. */
    void finish(uint64_t t) override {
        /* The FAIL exit of the flowchart comes before RESET MARGIN MODE, so
         * only a flow that did not fail must reset the margin mode. */
        if (s.margin_mode && margin && !algorithm_failed()) {
            rule(t, FIRMWARE, "margin_reset", "%s: MARGIN MODE still set at the end; RESET MARGIN MODE comes before "
                 "CHECK ALL BYTES [%s]", s.part, s.cite_flow);
        }
        for (const auto& kv : verified_after) {
            if (has_overprogram(kv.first) && overprogrammed.count(kv.first) == 0 && std_bytes.count(kv.first) == 0) {
                rule(t, FIRMWARE, "overprogram", "%s: byte 0x%05X verified after %u pulses and got no "
                     "overprogram pulse [%s]", s.part, (unsigned)kv.first, (unsigned)kv.second, flow_cite(kv.first));
                break;
            }
        }
        /* A byte that got the last pulse of the algorithm with no good verify
         * ends the flow at FAIL: no final check follows. */
        if (s.final_check && !algorithm_failed()) {
            for (const auto& kv : pulses) {
                if (kv.second == 0 || std_bytes.count(kv.first)) {
                    continue;
                }
                if (final_read.count(kv.first) == 0) {
                    rule(t, FIRMWARE, "final_check", "%s: byte 0x%05X was not read at the final check after the last "
                         "program pulse [%s]", s.part, (unsigned)kv.first, flow_cite(kv.first));
                }
            }
        }
        /* MX26C1000A p.6: after the erase verify passes, one more erase
         * pulse, then DEVICE PASSED. */
        if (s.erase_final_pulse && erase_pulses > 0 && !final_erase_given && erase_read.size() == s.size &&
            !erase_verify_failed) {
            rule(t, FIRMWARE, "erase_final", "%s: the erase verify passed and the one more erase pulse did not "
                 "follow [%s]", s.part, s.cite_erase);
        }
        /* After the final erase pulse no verify follows. */
        if (erase_pulses > 0 && !last_erase_final) {
            if (erase_read.size() < s.size) {
                rule(t, FIRMWARE, "erase_verify", "%s: %u of %u bytes read after the last erase pulse; the erase "
                     "verify reads every byte [%s]", s.part, (unsigned)erase_read.size(), (unsigned)s.size,
                     s.cite_erase);
            }
        }
    }

    uint32_t page = 0; /* the page register (page_size parts) */

private:
    enum PulseType { NONE, PROGRAM, MARGIN, ERASE, PAGE };

    const EpromSpec& s;
    Pins cur;
    bool have = false;
    std::set<uint32_t> alt_bytes;   /* bytes programmed with the second algorithm (On-Board) */
    uint64_t t_a9_down = 0;
    uint64_t erase_end = 0;
    bool erase_started = false;     /* an erase pulse since the last program pulse */
    bool final_erase_given = false; /* MX26C1000A: the pulse after the passed verify */
    bool last_erase_final = false;

    uint64_t t_addr = 0, t_data = 0, t_ce = 0, t_ce_rise = 0, t_g = 0, t_pgm = 0, t_a10 = 0, t_vcc = 0;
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
    bool erases_pending_verify = false;
    std::set<uint32_t> erase_read;
    bool erase_verify_failed = false; /* a read after the last erase pulse was not FF */
    uint32_t erase_first_fail = 0;    /* the first address that failed it */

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
    /* The memory address of the address pins: the page register selects
     * the page (Intel 27011, AT27C011). */
    uint32_t in_page(uint32_t a) const { return s.page_size ? (page * s.page_size + a % s.page_size) % s.size : a; }

    const char* erase_ac() const { return s.cite_erase_ac ? s.cite_erase_ac : s.cite_ac; }

    /* MX26C1000A: the byte follows the On-Board algorithm. */
    bool alt(uint32_t a) const { return alt_bytes.count(a) != 0; }
    uint8_t limit_of(uint32_t a) const { return alt(a) ? s.alt_max_pulses : s.max_pulses; }
    const char* flow_cite(uint32_t a) const { return alt(a) ? s.cite_alt_flow : s.cite_flow; }

    /* A byte reached its pulse limit and never verified: the flow chart ends
     * at FAIL. One pulse with no verify (SST27SF): FAIL only at the final
     * compare. */
    bool algorithm_failed() const {
        if (s.no_byte_verify) {
            return false;
        }
        for (const auto& kv : pulses) {
            uint8_t limit = limit_of(kv.first);
            /* MX26C1000A: a byte that never verified can follow either
             * algorithm, so the On-Board limit also ends the flow at FAIL. */
            if (s.alt_max_pulses != 0 && limit != 0 && (limit == kNoPulseLimit || limit > s.alt_max_pulses)) {
                limit = s.alt_max_pulses;
            }
            if (limit == 0 || limit == kNoPulseLimit) {
                continue;
            }
            if (kv.second >= limit && verified_after.count(kv.first) == 0) {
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

    bool has_overprogram(uint32_t a) const {
        return alt(a) ? s.alt_topw_max_us != 0 : (s.overprogram_factor != 0 || s.topw_max_us != 0);
    }

    bool pending_verify(uint32_t address) const {
        auto it = pulses.find(address);
        return it != pulses.end() && it->second > 0 && read_since_pulse.count(address) == 0;
    }

    /* The VPP pin and A9 at the levels of the erase row: VPE, or the program
     * voltage where the erase row gives it (erase_vpp_at_vpp,
     * erase_a9_at_vpp). */
    bool erase_levels(const Pins& p) const {
        const bool vpp_ok = p.vpp == VPE || (s.erase_vpp_at_vpp && p.vpp == VPP);
        const bool a9_ok = p.a9 == VPE || (s.erase_a9_at_vpp && p.a9 == VPP);
        return s.erase_vpe && vpp_ok && a9_ok;
    }

    /* The VPP pin at the program level (VPP) or the erase level (VPE). */
    bool vpp_at_level(const Pins& p) const { return p.vpp == VPP || (s.erase_vpe && p.vpp == VPE); }

    /* G at VIL: for a G/VPP part the OE/VPP pin level, else /OE. */
    bool g_low(const Pins& p) const { return s.vpp_on_oe ? p.vpp == LOGIC_LOW : p.oe_low; }
    /* G at VIH (a logic high, not a high voltage). */
    bool g_high(const Pins& p) const { return s.vpp_on_oe ? p.vpp == LOGIC_HIGH : !p.oe_low; }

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
        /* SST27SF, MX26C: the address pins are X in the erase row. */
        if (type == PROGRAM || (type == ERASE && !s.erase_pins_any)) {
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
        if (s.cite_vcc_seq && is_hv(p.vpp) && p.vcc == LOGIC_LOW) {
            rule(t, FIRMWARE, "vcc_seq", "%s: VPP pin at %s with VCC off; VCC must be applied simultaneously with "
                 "or before VPP [%s]", s.part, level_name(p.vpp), s.cite_vcc_seq);
        }
        if (s.has_vid && p.a9 == VPP && !s.erase_a9_at_vpp) {
            rule(t, FIRMWARE, "a9_level", "%s: A9 at VPP; it must be a logic level or VID (VPE) [%s]", s.part,
                 s.cite_id);
        }
        if (s.vpp_5v_outside_program && p.vpp == VPP && !p.ce_low && p.oe_low) {
            rule(t, FIRMWARE, "vpp_standby", "%s: VPP at VPP with CE high and OE low (standby); VPP must be +5 V "
                 "except to program, verify and inhibit [%s]", s.part, s.cite_modes);
        }
    }

    /* Which pulse the pins select now. */
    PulseType selected(const Pins& p, uint64_t t) {
        const bool a9_logic = !is_hv(p.a9);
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
            /* SST27SF010/020, MX26C1000A: the erase row is the program row
             * with A9 at the erase level. With A9 at another high voltage the
             * pins select no mode (the program row has A9 at AIN or X). */
            if (s.kind == PGM_LOW && s.erase_vpe && pulse_pins && vpp_at_level(p) && !a9_logic) {
                if (erase_levels(p)) {
                    return ERASE;
                }
                report_mode(t, "%s: the pulse pins with VPP at %s and A9 at %s select no mode; erase needs VPP and A9 "
                            "at the erase level, program A9 at a logic level [%s]", s.part, level_name(p.vpp),
                            level_name(p.a9), s.cite_modes);
                return NONE;
            }
            if (pulse_pins && p.vpp == VPP) {
                return PROGRAM;
            }
            /* The page-select write: pin 1 (VPP/RST) at VIH. At VIL the page
             * resets (pins()). */
            if (s.page_size && pulse_pins && p.vpp == LOGIC_HIGH) {
                return PAGE;
            }
            if (!pulse_pins || !is_hv(p.vpp)) {
                mode_reported_for_ce = false;
            } else {
                report_mode(t, "%s: the program pulse pins with VPP at %s select no mode; program needs VPP at VPP "
                            "[%s]", s.part, level_name(p.vpp), s.cite_modes);
            }
            return NONE;
        }
        /* CE_LOW with VPP on G, or (27256 kind) on a separate VPP pin with /OE
         * at VIH. With /OE low that is a read or a verify, not a pulse. */
        if (!p.ce_low || !is_hv(p.vpp) || (!s.vpp_on_oe && p.oe_low)) {
            mode_reported_for_ce = false;
            return NONE;
        }
        if (p.vpp == VPP && a9_logic) {
            return PROGRAM;
        }
        /* MARGIN MODE: VPP on G and VID (VPE) on A9 at the same time. */
        const bool a8_high = (p.address >> s.margin_select_bit) & 1;
        if (s.margin_mode && p.vpp == VPP && p.a9 == VPE && a8_high) {
            return MARGIN;
        }
        if (erase_levels(p)) {
            return ERASE;
        }
        if (!mode_reported_for_ce) {
            mode_reported_for_ce = true;
            const char* pin = s.vpp_on_oe ? "G/VPP" : "VPP";
            rule(t, FIRMWARE, "mode", "%s: /CE low with %s at %s, A9 at %s and A8 %s selects no mode; program needs "
                 "%s at VPP and A9 at a logic level [%s]", s.part, pin, level_name(p.vpp), level_name(p.a9),
                 a8_high ? "high" : "low", pin, s.cite_modes);
        }
        return NONE;
    }

    /* The "mode" rule, once while the pins stay in the same state. */
    void report_mode(uint64_t t, const char* fmt, ...) {
        if (mode_reported_for_ce) {
            return;
        }
        mode_reported_for_ce = true;
        char text[320];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(text, sizeof text, fmt, ap);
        va_end(ap);
        rule(t, FIRMWARE, "mode", "%s", text);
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
        pulse_address = in_page(p.address % s.size);
        valid = true;
        if (ty == PAGE) {
            /* The page-select times are in ns (eprom27_parts.h). */
            return;
        }
        after_pulse = after_margin = after_erase = false;
        const char* cite = ty == ERASE ? s.cite_erase : (ty == MARGIN ? s.cite_margin : s.cite_ac);
        before_power_up(t, s.t_puw_us, "tPUW", ty == ERASE ? "an erase pulse" : "a program pulse", s.part, s.cite_pu);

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
            rule(t, FIRMWARE, "tVPS", "%s: %s pulse %llu us after VPP rose to %s; tVPS is %llu us [%s]", s.part,
                 ty == ERASE ? "erase" : "program", ull(t - t_vpp_up), level_name(p.vpp), ull(s.t_vps_us), cite);
        }
        /* SST27SF, MX26C: the address and data pins are X in the erase row. */
        const bool pins_any = ty == ERASE && s.erase_pins_any;
        if (!pins_any && t < t_addr + s.t_as_us) {
            rule(t, FIRMWARE, "tAS", "%s: the address changed %llu us before the pulse; tAS is %llu us [%s]", s.part,
                 ull(t - t_addr), ull(s.t_as_us), cite);
        }
        if (!pins_any && (!p.data_driven || t < t_data + s.t_ds_us)) {
            rule(t, FIRMWARE, "tDS", "%s: the data %s before the pulse; tDS is %llu us [%s]", s.part,
                 p.data_driven ? "changed too short a time" : "was not driven", ull(s.t_ds_us), cite);
        }
        if (ty == ERASE && s.t_a9s_us && t < t_a9_up + s.t_a9s_us) {
            rule(t, FIRMWARE, "tA9S", "%s: erase pulse %llu us after A9 reached the erase level; tA9S is %llu us [%s]",
                 s.part, ull(t - t_a9_up), ull(s.t_a9s_us), erase_ac());
        }
        if ((s.kind != CE_LOW || !s.vpp_on_oe) && s.t_oes_us && t < t_g + s.t_oes_us) {
            rule(t, FIRMWARE, "tOES", "%s: /OE went high %llu us before the pulse; tOES is %llu us [%s]", s.part,
                 ull(t - t_g), ull(s.t_oes_us), cite);
        }
        if (s.t_vcs_us && t < t_vcc + s.t_vcs_us) {
            rule(t, FIRMWARE, "tVCS", "%s: %s pulse %llu us after VCC switched on; tVCS is %llu us [%s]", s.part,
                 ty == ERASE ? "erase" : "program", ull(t - t_vcc), ull(s.t_vcs_us), cite);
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
                rule(t, FIRMWARE, "tCES", "%s: the %s pulse did not begin on /PGM %llu us or more after /CE fell "
                     "(%s). The pulse %s nothing [%s]", s.part, ty == ERASE ? "erase" : "program", ull(s.t_ces_us),
                     t_pgm != t ? "/PGM was already low" : "/CE fell too late", ty == ERASE ? "erases" : "programs",
                     cite);
                valid = false;
            }
        }
        if (ty == ERASE) {
            last_erase_final = false;
            if (s.erase_preprogram && !erase_started) {
                for (uint32_t i = 0; i < s.size; i++) {
                    if (mem[i] != 0x00) {
                        rule(t, FIRMWARE, "preprogram", "%s: erase pulse with 0x%05X = %02Xh; PROGRAM ALL 0 comes "
                             "before the erase [%s]", s.part, (unsigned)i, mem[i], s.cite_erase);
                        break;
                    }
                }
            }
            erase_started = true;
            if (erase_pulses > 0 && !erase_verify_failed) {
                /* MX26C1000A p.6: after a passed erase verify, one more
                 * pulse. */
                if (s.erase_final_pulse && !final_erase_given && erase_read.size() == s.size) {
                    final_erase_given = true;
                    last_erase_final = true;
                } else {
                    rule(t, FIRMWARE, "erase_verify_between", "%s: erase pulse %u with no failed erase verify since "
                         "pulse %u; the next erase pulse comes only when a byte fails the verify [%s]", s.part,
                         (unsigned)(erase_pulses + 1), (unsigned)erase_pulses, s.cite_erase);
                }
            }
            if (!s.erase_pins_any && (pulse_address != 0 || !p.data_driven || p.data != 0xFF)) {
                rule(t, FIRMWARE, "erase_pins", "%s: erase pulse with the address 0x%05X and the data %02Xh%s; the "
                     "address pins must be low and the data pins high [%s]", s.part, (unsigned)pulse_address, p.data,
                     p.data_driven ? "" : " (not driven)", s.cite_erase);
                valid = false;
            }
            return;
        }
    }

    void end_pulse(const Pins& p, uint64_t t) {
        const PulseType ty = type;
        type = NONE;
        if (ty == PAGE) {
            /* The data is latched at the end of the write: /PGM or /CE
             * rising. /OE low or pin 1 leaving VIH ends it in no mode ("OE
             * must be high during write cycle"). */
            if (p.we_low && p.ce_low) {
                report_mode(t, "%s: the page-select write ended with /OE low or pin 1 at %s; it ends on /PGM or "
                            "/CE [%s]", s.part, level_name(p.vpp), s.cite_page);
                return;
            }
            if (!p.data_driven) {
                rule(t, FIRMWARE, "page_data", "%s: page-select write with D0-D2 not driven; the page number is "
                     "Page DIN [%s]", s.part, s.cite_page);
                return;
            }
            page = p.data % (s.size / s.page_size);
            return;
        }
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
            erase_end = t;
            /* The final pulse (MX26C1000A) is not one of the counted loops. */
            const uint32_t counted = erase_pulses - (final_erase_given ? 1u : 0u);
            if (s.max_erase_pulses && counted > s.max_erase_pulses) {
                rule(t, FIRMWARE, "max_erase", "%s: erase pulse %u; the algorithm allows %u [%s]", s.part,
                     (unsigned)counted, (unsigned)s.max_erase_pulses, s.cite_erase);
            }
            if (width < s.tpwe_min_us || width > s.tpwe_max_us) {
                rule(t, FIRMWARE, "tPWE", "%s: erase pulse of %llu us; TPWE is %llu-%llu us [%s]", s.part, ull(width),
                     ull(s.tpwe_min_us), ull(s.tpwe_max_us), erase_ac());
                valid = false;
            }
            /* How did it end? On the pulse pin (/CE; /PGM or /CE for a /PGM
             * erase), or on /OE low (a read): else VPP or A9 left VPE. */
            bool by_control = !p.ce_low || (!s.vpp_on_oe && p.oe_low);
            if (s.kind == PGM_LOW) {
                by_control = !p.we_low || !p.ce_low || p.oe_low;
            }
            if (!by_control) {
                rule(t, FIRMWARE, "tVPH", "%s: VPP or A9 left the erase level before the pulse ended [%s]", s.part,
                     erase_ac());
                valid = false;
            }
            if (s.kind == PGM_LOW && !s.pgm_overlap && !p.ce_low && p.we_low) {
                rule(t, FIRMWARE, s.t_ceh_us ? "tCEH" : "tCES", "%s: /CE rose before /PGM [%s]", s.part, erase_ac());
            }
            erases_pending_verify = true;
            if (s.erase_verify_resume && erase_verify_failed) {
                /* MX26C4000B p.3: the bytes before the stored (first failed)
                 * address passed; the verify continues from it. */
                erase_read.erase(erase_read.lower_bound(erase_first_fail), erase_read.end());
            } else {
                erase_read.clear();
            }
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
            rule(t, FIRMWARE, s.t_ceh_us ? "tCEH" : "tCES", "%s: /CE rose before /PGM [%s]", s.part, cite);
        }

        const uint32_t a = pulse_address;
        const uint8_t data = p.data;
        erase_started = false; /* the next erase starts a new erase algorithm */
        /* The standard method (2764 kind): one pulse per byte, no algorithm. */
        if (std_width(width)) {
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
            const uint32_t need = pulses_needed.count(a) ? pulses_needed[a] : 1;
            if (valid && ++valid_pulses[a] >= need) {
                mem[a] &= data;
            }
            return;
        }

        /* The overprogram pulse of a byte that verified (2764A; the
         * MX26C1000A On-Board algorithm: one fixed pulse). MX26C1000A: the
         * fast algorithm has no overprogram pulse, so a pulse on a byte that
         * verified within the On-Board pulse limit selects the On-Board
         * algorithm. */
        auto v = verified_after.find(a);
        if (s.alt_topw_max_us != 0 && v != verified_after.end() && !alt(a) && overprogrammed.count(a) == 0 &&
            v->second <= s.alt_max_pulses) {
            alt_bytes.insert(a);
        }
        if (has_overprogram(a) && v != verified_after.end() && overprogrammed.count(a) == 0) {
            const bool on_board = alt(a);
            const bool fixed = on_board || s.topw_max_us != 0;
            uint64_t lo = (uint64_t)s.overprogram_factor * v->second * s.tpw_min_us;
            uint64_t hi = (uint64_t)s.overprogram_factor * v->second * s.tpw_max_us;
            if (on_board) {
                lo = s.alt_topw_min_us;
                hi = s.alt_topw_max_us;
            } else if (fixed) {
                lo = s.topw_min_us;
                hi = s.topw_max_us;
            }
            if (width < lo || width > hi) {
                rule(t, FIRMWARE, "tOPW", "%s: overprogram pulse of %llu us at 0x%05X after %u pulses; tOPW is "
                     "%llu-%llu us [%s]", s.part, ull(width), (unsigned)a, (unsigned)v->second, ull(lo), ull(hi),
                     on_board ? s.cite_alt_flow : (fixed ? s.cite_ac : s.cite_flow));
            }
            overprogrammed.insert(a);
            return;
        }
        const uint8_t limit = limit_of(a);
        if (limit > 0) {
            if (verified_after.count(a) && (!has_overprogram(a) || overprogrammed.count(a))) {
                rule(t, FIRMWARE, "after_verify", "%s: a pulse on 0x%05X after it verified; the algorithm gives %s "
                     "[%s]", s.part, (unsigned)a, has_overprogram(a) ? "one overprogram pulse only"
                                                                           : "no more pulses (no overprogram pulse)",
                     flow_cite(a));
            }
            /* SST27SF: one pulse and no verify; max_pulses is the rule. */
            if (!s.no_byte_verify && pulses[a] > 0 && read_since_pulse.count(a) == 0) {
                rule(t, FIRMWARE, "verify_between", "%s: two pulses on 0x%05X with no verify between them [%s]",
                     s.part, (unsigned)a, flow_cite(a));
            }
            if (limit != kNoPulseLimit && pulses[a] + 1 > limit) {
                rule(t, FIRMWARE, "max_pulses", "%s: pulse %u on 0x%05X; the algorithm allows %u [%s]", s.part,
                     (unsigned)(pulses[a] + 1), (unsigned)a, (unsigned)limit, flow_cite(a));
            }
            if (s.margin_mode && !margin) {
                /* SET MARGIN MODE needs VPP on G and VID (VPE) on A9 at the
                 * same time: HARDWARE on a shield with one rail. */
                rule(t, one_rail ? HARDWARE : FIRMWARE, "margin", "%s: program pulse with MARGIN MODE not set; PRESTO IIB sets it before "
                     "the first pulse [%s]", s.part, s.cite_flow);
            }
        }
        read_since_pulse.erase(a);
        /* The final check comes after the last pulse of the operation. */
        final_read.clear();
        pulses[a]++;
        pulse_min_us = width < pulse_min_us ? width : pulse_min_us;
        pulse_max_us = width > pulse_max_us ? width : pulse_max_us;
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
