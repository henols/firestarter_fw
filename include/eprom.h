/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 */

#ifndef __EPROM_H__
#define __EPROM_H__

#include "firestarter.h"
#ifdef __cplusplus
extern "C" {
#endif

    void configure_eprom(firestarter_handle_t* handle);

    /*
     * Which high-voltage route to assert (direct-VPE vs drop-resistor),
     * from the eprom_params vpp_path column, though not from that column
     * alone: a required voltage above RURP_VPP_DROP_PATH_MAX_DELIVERABLE_MV
     * (proto_constants.h) also selects the direct-VPE path. FLAG_VPE_AS_VPP
     * forces the direct-VPE path regardless of what the table says. Returns
     * a fail-closed mask when the protocol has no row.
     */
    rurp_register_t eprom_hv_route_mask(firestarter_handle_t* handle);

    /* Widest pulse configure_eprom accepts, in microseconds. A wider pulse is
     * refused, never clamped. */
    #define EPROM_PULSE_MAX_US 65535UL

    /* Intra-block progress cadence. The emission it paces is compiled out
     * entirely on uno/uno328pb — see eprom.cpp for why. */
    #define EPROM_PROGRESS_EMIT_INTERVAL_MS 1000

    /* Bytes per program group. The write loop keeps one pending bit per byte
     * of a group on the stack, so its stack cost is EPROM_PROGRAM_GROUP / 8
     * bytes whatever DATA_BUFFER_SIZE is. A larger block is programmed one
     * group after the other, and each extra group costs one more route settle
     * per pass. At 512 a 512-byte block is one group, so it runs exactly as a
     * single-group loop. The native test envs set 8, so a short test block can
     * span several groups. Must be a multiple of 8. */
    #ifndef EPROM_PROGRAM_GROUP
    #define EPROM_PROGRAM_GROUP 512
    #endif

    /*
     * Settle either side of the program-voltage route assert wrapping every
     * pulse pass.
     *
     * The route must come down for every verify read. On this family OE/VPP
     * and the program voltage share one pin: the W27C512 operating-mode table
     * enters Program with CE=VIL and OE/VPP at 12 V, but Program Verify
     * requires OE/VPP LOW. So the route comes down for each scan pass and goes
     * back up for the next pulse pass. Asserting once per block leaves the part
     * in Output Disable for every verify and the loop never converges.
     *
     * Datasheet floors (W27C512 AC programming characteristics): TOES
     * ("OE/VPP setup") 2.0 us min, TVS ("OE/VPP valid after CE high") 2.0 us
     * min. These values are far above them because the RURP shield's own VPE
     * switch rise time is uncharacterised.
     *
     * Upper bound: the setup is paid once per pulse pass, and a large value
     * lengthens every block of a write until the host transport times out.
     * Also stay under the AVR delayMicroseconds() ceiling of 16383 us.
     *
     * Diagnosing a bad value: too small and every pulse is ineffective,
     * surfacing as MSG_ERR_MAX_PULSES. MARGINAL is nastier — it passes the
     * per-pulse verify on a weakly programmed cell and only fails later, as
     * MSG_ERR_VERIFY from the full-array pass. Raise these before concluding
     * a part is worn.
     */
    #define EPROM_VPP_SETUP_US 1000
    #define EPROM_VPP_HOLD_US  100

    /*
     * CE pulse width for eprom_internal_erase, spent with OE/VPP and A9 both
     * at VPE.
     *
     * This is the ERASE pulse, not the program pulse. Do not substitute
     * handle->pulse_delay here: that is the per-byte program width (100 us
     * for W27C512) and using it emits an erase pulse far below the
     * datasheet minimum, which partially erases the part.
     *
     * W27C512 T_PWE is 95 ms min / 100 ms typ / 105 ms max. The MAXIMUM is
     * real: over-erasing a flotox cell drives it toward depletion mode, so
     * do not raise this "for margin". 100 ms is the centred typical.
     *
     * In microseconds deliberately, so it routes through mem_util_delay_us —
     * 100000 us is far above the AVR delayMicroseconds() 16383 us ceiling.
     */
    #define EPROM_ERASE_PULSE_US 100000UL

    /*
     * Data and address hold after /CE rises at the end of a program pulse,
     * before the next latch write changes the data bus. tDH 2 us: 2764A p.8,
     * M27C512 p.16 Table 13 (tEHQX), W27C512 p.7 (TDH), M27C1001 p.17
     * Table 11, W27C020 p.7 (TDH), M27C801 p.8 Table 11 (tEHQX).
     */
    #define EPROM_DATA_HOLD_US 3

    /*
     * The end of a program pulse to the next /OE fall (a verify read). tOES
     * 20 us: M5L2764K p.5 and p.6 (/PGM high to /OE low). TPHDZ + TDZGL
     * >= 50 us: MBM27128 p.4-21. One wait after each pulse pass.
     */
    #define EPROM_PULSE_TO_VERIFY_US 50

    /*
     * VPP recovery: the route goes off, then this wait before the next /CE
     * fall of a read. tVR 2 us: M27C512 p.16 Table 13 (tVPLEL), W27C512 p.7
     * (TVR), M27C801 p.8 Table 11 (tVPLEL), 2732A p.6 (tVR).
     */
    #define EPROM_VPP_RECOVERY_US 3

    /*
     * /CE high before VPP rises. tVS 2 us: W27C512 p.7 (TVS).
     */
    #define EPROM_VPP_CE_SETUP_US 3

    /*
     * Data setup before the erase pulse. The Erase Mode row puts the data pins
     * high, and the data must be stable tDS (2 us) before the pulse starts
     * (W27C512 p.2 and p.7, W27C020 p.2 and p.7).
     */
    #define EPROM_ERASE_DATA_SETUP_US 3

    /*
     * Erase pulses before the erase fails with MSG_ERR_MAX_PULSES. Smart Erase
     * gives at most 20 pulses of 100 ms, each followed by an erase verify of
     * every byte (W27C512 p.12, W27C020 p.11).
     */
    #define EPROM_MAX_ERASE_PULSES 20

    /*
     * Wait between the steps of the SET and RESET MARGIN MODE sequence: A9 at
     * VID before VPP rises (tA9HVPH 2 us), VPP and A9 held after /CE rises
     * (tEXVPX 2 us), A9 held after VPP falls (tVPXA9X 2 us), A10 held after
     * /CE rises (tEXA10X 1 us). M27C512 p.14 Table 12, M27C801 p.7 Table 10.
     * VPP high to /CE low (tVPHEL 2 us) uses EPROM_VPP_SETUP_US.
     */
    #define EPROM_MARGIN_STEP_US 3

    /*
     * Rail of a write with FLAG_MARGIN_MODE. A9 and the VPP pin share the
     * rail. The VID maximum (12.5 V) and the VPP minimum (12.50 V) are both
     * 12.50 V (M27C512 p.14 Table 11, M27C801 p.7 Table 9). Above this value
     * the pre-flight check refuses the write before A9 gets high voltage;
     * FLAG_FORCE makes it a warning. Below it the check warns.
     */
    #define EPROM_MARGIN_RAIL_MV 12500

    /*
     * Interval of the "DEBUG:" keep-alive line during an erase. The host stops
     * an operation after 10 s without a line, and an erase verify of a 512 KiB
     * part takes about 15 s on an Uno.
     */
    #define EPROM_ERASE_KEEP_ALIVE_MS 1000

#ifdef __cplusplus
}
#endif
#endif // __EPROM_H__
