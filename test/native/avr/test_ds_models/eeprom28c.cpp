/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Self-tests of the 28C EEPROM model (_shared/ds_models/eeprom28c.h) with the
 * specs of eeprom28c_parts.h. A pin driver (_shared/ds_pins.h) plays each
 * waveform as the datasheet draws it.
 *
 * For each row of the feature matrix, a reference test does the function as
 * the datasheet shows: the model records no violation and gives the
 * documented result. For each rule(...) call of the model, a negative test
 * breaks that one rule: it fires, with its page.
 */

#include <unity.h>

#include <string.h>

#include "../_shared/ds_models/eeprom28c_parts.h"
#include "../_shared/ds_pins.h"
#include "selftest.h"

using namespace ds;

namespace {

struct Bench {
    explicit Bench(const Eeprom28Spec& spec) : s(spec), c(spec), d(c, false) {}
    const Eeprom28Spec& s;
    Eeprom28 c;
    PinDriver d;

    /* A /CE-controlled byte (/WE low first, a 1 us /CE pulse), then 1 us. */
    void byte(uint32_t a, uint8_t v) {
        d.write(a, v);
        d.wait(1);
    }
    /* A /WE-controlled byte: /CE low, a /WE pulse of `pulse` us, /CE high,
     * then 1 us. */
    void we_byte(uint32_t a, uint8_t v, uint64_t pulse = 1) {
        d.address(a);
        d.data(v);
        d.ce(true);
        d.we(true);
        d.wait(pulse);
        d.we(false);
        d.ce(false);
        d.wait(1);
    }
    /* The load ends after t_BLC, then the cycle runs for t_WC. The model
     * moves to that time (idle()). */
    void wait_cycle() {
        d.wait(s.t_blc_us + s.t_wc_us);
        c.idle(d.t);
    }
    /* A read: /CE and /OE low, then high. */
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
    void sdp_enable_code() {
        byte(0x5555, 0xAA);
        byte(0x2AAA, 0x55);
        byte(0x5555, 0xA0);
    }
    void sdp_disable_code() {
        byte(0x5555, 0xAA);
        byte(0x2AAA, 0x55);
        byte(0x5555, 0x80);
        byte(0x5555, 0xAA);
        byte(0x2AAA, 0x55);
        byte(0x5555, 0x20);
    }
    void erase_code() {
        byte(0x5555, 0xAA);
        byte(0x2AAA, 0x55);
        byte(0x5555, 0x80);
        byte(0x5555, 0xAA);
        byte(0x2AAA, 0x55);
        byte(0x5555, 0x10);
    }
    /* The chip erase with /OE at VH: /CE low, /OE to `vh`, tS, /WE low for
     * tW, /WE high, tH, /OE back. */
    void hv_erase(Level vh, uint64_t ts, uint64_t tw, uint64_t th) {
        d.ce(true);
        d.oe_hv(vh);
        d.wait(ts);
        d.we(true);
        d.wait(tw);
        d.we(false);
        d.wait(th);
        d.oe_hv(LOGIC_LOW);
        d.ce(false);
    }
};

}  // namespace

/* ------------------------------------------------------------- AT28C256 */

/* AT28C256.pdf p.10 READ and p.11 Table 6-1: data out with /CE and /OE low and
 * /WE high, high impedance otherwise. */
void test_at28c256_read(void) {
    Bench b(at28c256());
    b.c.mem[0x1234] = 0xA5;
    TEST_ASSERT_EQUAL_HEX8(0xA5, b.read(0x1234));
    b.d.ce(true);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.d.read(), "/OE high: outputs off");
    b.d.oe(true);
    b.d.we(true);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.d.read(), "/WE low: outputs off");
    ASSERT_CLEAN(b.c);
}

/* AT28C256.pdf p.10 BYTE WRITE and p.13 6.7.1: a /WE pulse with /CE low. The
 * write times itself to completion. */
void test_at28c256_byte_write_we_controlled(void) {
    Bench b(at28c256());
    b.we_byte(0x0100, 0x3C);
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x3C, b.c.mem[0x0100]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* AT28C256.pdf p.14 6.7.2: a /CE pulse with /WE low. */
void test_at28c256_byte_write_ce_controlled(void) {
    Bench b(at28c256());
    b.byte(0x0100, 0x3C);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x3C, b.c.mem[0x0100]);
    ASSERT_CLEAN(b.c);
}

/* AT28C256.pdf p.10 PAGE WRITE: 1 to 64 bytes with the same A6-A14, in any
 * order, and a byte "may be altered within the same load period". One
 * internal programming period. */
void test_at28c256_page_write(void) {
    Bench b(at28c256());
    for (int i = 63; i >= 0; i--) {
        b.byte(0x0040 + (uint32_t)i, (uint8_t)(0x80 + i));
    }
    b.byte(0x0045, 0x22);
    b.wait_cycle();
    for (int i = 0; i < 64; i++) {
        TEST_ASSERT_EQUAL_HEX8(i == 5 ? 0x22 : 0x80 + i, b.c.mem[0x0040 + (uint32_t)i]);
    }
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x003F]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0080]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* AT28C256.pdf p.10 HARDWARE PROTECTION: /OE low inhibits a write. */
void test_at28c256_write_inhibit_with_oe_low(void) {
    Bench b(at28c256());
    b.d.address(0x0100);
    b.d.data(0x3C);
    b.d.oe(true);
    b.d.ce(true);
    b.d.we(true);
    b.d.wait(1);
    b.d.we(false);
    b.d.ce(false);
    b.d.oe(false);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0100]);
    TEST_ASSERT_EQUAL_UINT32(0, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* AT28C256.pdf p.10 DATA POLLING: during the write a read of the last byte
 * gives the complement on I/O7; "DATA Polling may begin at any time". After
 * the cycle, true data. */
void test_at28c256_data_polling(void) {
    Bench b(at28c256());
    b.byte(0x0200, 0x80);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x0200) & 0x80);
    b.d.wait(b.s.t_blc_us + 10);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x0200) & 0x80);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x0200));
    ASSERT_CLEAN(b.c);
}

/* AT28C256.pdf p.10 TOGGLE BIT and p.20 note 1: each read that toggles /OE or
 * /CE toggles I/O6 during the write. A read that holds /OE and /CE low sees
 * no new value. After the write, valid data. */
void test_at28c256_toggle_bit(void) {
    Bench b(at28c256());
    b.byte(0x0300, 0x00);
    b.d.wait(b.s.t_blc_us + 10);
    const uint8_t r1 = b.read(0x5555) & 0x40;
    const uint8_t r2 = b.read(0x5555) & 0x40;
    TEST_ASSERT_NOT_EQUAL(r1, r2);
    b.d.ce(true);
    b.d.oe(true);
    const uint8_t h1 = b.d.read() & 0x40;
    const uint8_t h2 = b.d.read() & 0x40;
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(h1, h2, "no /OE or /CE edge: no toggle");
    b.d.oe(false);
    b.d.ce(false);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(b.read(0x5555), b.read(0x5555));
    ASSERT_CLEAN(b.c);
}

/* AT28C256.pdf p.16 6.11: AA/55/A0, then 1 to 64 data bytes (note 4). The data
 * is written. SDP is on at the end of the write. The command data is not
 * written (p.10). */
void test_at28c256_sdp_enable_with_data(void) {
    Bench b(at28c256());
    b.sdp_enable_code();
    b.byte(0x0100, 0x10);
    b.byte(0x0101, 0x11);
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    TEST_ASSERT_EQUAL_HEX8(0x10, b.c.mem[0x0100]);
    TEST_ASSERT_EQUAL_HEX8(0x11, b.c.mem[0x0101]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x5555]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x2AAA]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* AT28C256.pdf p.16 note 2: "activated at end of write even if no other data
 * is loaded". */
void test_at28c256_sdp_enable_without_data(void) {
    Bench b(at28c256());
    b.sdp_enable_code();
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x5555]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* AT28C256.pdf p.11: with SDP on, a write without the 3-byte code starts the
 * write timers and writes no data. For t_WC a read is a polling read. */
void test_at28c256_protected_write_stores_nothing(void) {
    Bench b(at28c256());
    b.c.sdp_enabled = true;
    b.byte(0x0100, 0x55);
    b.d.wait(b.s.t_blc_us + 10);
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x0100) & 0x80); /* ~55h on I/O7 */
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0100]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* AT28C256.pdf p.10 and p.18 6.13: with SDP on, the 3-byte code before the
 * data writes the data. SDP stays on. */
void test_at28c256_protected_write_with_the_prefix(void) {
    Bench b(at28c256());
    b.c.sdp_enabled = true;
    b.sdp_enable_code();
    for (uint32_t i = 0; i < 64; i++) {
        b.byte(0x7FC0 + i, (uint8_t)i);
    }
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x7FC0]);
    TEST_ASSERT_EQUAL_HEX8(0x3F, b.c.mem[0x7FFF]);
    ASSERT_CLEAN(b.c);
}

/* AT28C256.pdf p.17 6.12: the disable code, then 1 to 64 data bytes (note 4).
 * The data is written and SDP is off at the end of the write. */
void test_at28c256_sdp_disable_with_data(void) {
    Bench b(at28c256());
    b.c.sdp_enabled = true;
    b.sdp_disable_code();
    for (uint32_t i = 0; i < 64; i++) {
        b.byte(i, (uint8_t)(0x40 + i));
    }
    b.wait_cycle();
    TEST_ASSERT_FALSE(b.c.sdp_enabled);
    for (uint32_t i = 0; i < 64; i++) {
        TEST_ASSERT_EQUAL_HEX8((uint8_t)(0x40 + i), b.c.mem[i]);
    }
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x5555]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* AT28C256.pdf p.17 note 2: off "at end of write period even if no other data
 * is loaded". */
void test_at28c256_sdp_disable_without_data(void) {
    Bench b(at28c256());
    b.c.sdp_enabled = true;
    b.sdp_disable_code();
    b.wait_cycle();
    TEST_ASSERT_FALSE(b.c.sdp_enabled);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x5555]);
    ASSERT_CLEAN(b.c);
}

/* AT28C256.pdf p.10: "the memory addresses used in the sequence may be
 * written with data in either a byte or page write operation". With SDP off,
 * AA at 5555H alone is a byte write. With SDP on, it writes nothing (p.11). */
void test_at28c256_unfinished_prefix_is_a_write(void) {
    Bench b(at28c256());
    b.byte(0x5555, 0xAA);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0xAA, b.c.mem[0x5555]);
    ASSERT_CLEAN(b.c);
    Bench p(at28c256());
    p.c.sdp_enabled = true;
    p.byte(0x5555, 0xAA);
    p.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0xFF, p.c.mem[0x5555]);
    ASSERT_CLEAN(p.c);
}

/* AT28C_Software_Chip_Erase.pdf p.1: AA/55/80/AA/55/10 sets each byte to FFh
 * in t_EC (20 ms max). "The software data protection is still enabled even
 * after the software chip erase is performed." */
void test_at28c256_software_chip_erase(void) {
    Bench b(at28c256());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.c.sdp_enabled = true;
    b.erase_code();
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    b.d.wait(b.s.t_ec_us);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.chip_erases);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x7FFF]);
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    ASSERT_CLEAN(b.c);
}

/* AT28C256.pdf p.11 DEVICE IDENTIFICATION: with A9 at 12 V +- 0.5 V, the 64
 * bytes at 7FC0H-7FFFH are an extra array, written and read as the main
 * array. */
void test_at28c256_identification_bytes(void) {
    Bench b(at28c256());
    b.d.a9(VPE);
    b.byte(0x7FC0, 0x42);
    b.byte(0x7FFF, 0x43);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x42, b.read(0x7FC0));
    TEST_ASSERT_EQUAL_HEX8(0x43, b.read(0x7FFF));
    b.d.a9(LOGIC_LOW);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x7FC0));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x7FC0]);
    TEST_ASSERT_EQUAL_HEX8(0x42, b.c.id_mem[0]);
    ASSERT_CLEAN(b.c);
}

/* AT28C256.pdf p.11 Table 6-1 "Chip Erase" and p.15 6.10: /CE low, /OE at VH,
 * tS 5 us, /WE low for tW 10 ms, tH 5 us. */
void test_at28c256_chip_erase_with_oe_at_vh(void) {
    Bench b(at28c256());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.hv_erase(VPE, 5, 10000, 5);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.hv_erases);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x7FFF]);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, b.c.write_cycles, "the erase pulse is not a byte write");
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------------------------- AT28C64B */

/* AT28C64B.pdf p.3 4.1-4.2: read and byte write. */
void test_at28c64b_read_and_byte_write(void) {
    Bench b(at28c64b());
    b.we_byte(0x1FFF, 0x5A);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x1FFF));
    ASSERT_CLEAN(b.c);
}

/* AT28C64B.pdf p.3 4.3: 1 to 64 bytes with the same A6-A12, one cycle. p.4
 * 4.4: DATA polling. */
void test_at28c64b_page_write(void) {
    Bench b(at28c64b());
    for (uint32_t i = 0; i < 64; i++) {
        b.byte(0x1FC0 + i, (uint8_t)i);
    }
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x1FFF) & 0x80); /* ~3Fh on I/O7 */
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x3F, b.read(0x1FFF));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* AT28C64B.pdf p.10: the SDP codes at 1555H/0AAAH (A12-A0). The part decodes
 * only A12-A0, so 5555H/2AAAH are the same addresses. */
void test_at28c64b_sdp_on_13_address_bits(void) {
    Bench b(at28c64b());
    b.c.sdp_enabled = true;
    b.byte(0x1555, 0xAA);
    b.byte(0x0AAA, 0x55);
    b.byte(0x1555, 0x80);
    b.byte(0x1555, 0xAA);
    b.byte(0x0AAA, 0x55);
    b.byte(0x1555, 0x20);
    b.byte(0x0000, 0x77);
    b.wait_cycle();
    TEST_ASSERT_FALSE(b.c.sdp_enabled);
    TEST_ASSERT_EQUAL_HEX8(0x77, b.c.mem[0x0000]);
    b.sdp_enable_code();
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    ASSERT_CLEAN(b.c);
}

/* AT28C64B.pdf p.4 4.7: A9 at 12 V +- 0.5 V, 1FC0H-1FFFH. */
void test_at28c64b_identification_bytes(void) {
    Bench b(at28c64b());
    b.d.a9(VPE);
    b.byte(0x1FC5, 0x99);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x99, b.read(0x1FC5));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1FC5]);
    ASSERT_CLEAN(b.c);
}

/* AT28C64B.pdf p.5 6 "Chip Erase" and p.9 18: tS = tH = 1 us, tW 10 ms. */
void test_at28c64b_chip_erase_with_oe_at_vh(void) {
    Bench b(at28c64b());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.hv_erase(VPE, 1, 10000, 1);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.hv_erases);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1234]);
    ASSERT_CLEAN(b.c);
}

/* The AT28C64B datasheet gives no software chip erase: the 6-byte erase code
 * erases nothing. */
void test_at28c64b_has_no_software_chip_erase(void) {
    Bench b(at28c64b());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.erase_code();
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(0, b.c.chip_erases);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x0100]);
}

/* ------------------------------------------------------------ CAT28C64B */

/* CAT28C64B.pdf p.7 Byte Write: WE- or CE-controlled; p.9 DATA polling. */
void test_cat28c64b_byte_write(void) {
    Bench b(cat28c64b());
    b.we_byte(0x0123, 0x01);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x0123) & 0x80);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x0123));
    ASSERT_CLEAN(b.c);
}

/* CAT28C64B.pdf p.8: "The page address where data is to be written,
 * specified by bits A5 to A12, is latched on the last falling edge of WE."
 * A0-A4 of each byte select the byte. */
void test_cat28c64b_page_address_from_the_last_byte(void) {
    Bench b(cat28c64b());
    b.byte(0x0001, 0x11);
    b.byte(0x0042, 0x22);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x11, b.c.mem[0x0041]);
    TEST_ASSERT_EQUAL_HEX8(0x22, b.c.mem[0x0042]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0001]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* CAT28C64B.pdf p.6 note 3: the t_BLC timer "begins with every LOW to HIGH
 * transition of WE". A long /WE pulse does not end the load. */
void test_cat28c64b_t_blc_from_the_rise(void) {
    Bench b(cat28c64b());
    b.we_byte(0x0000, 0x01, 90);
    b.d.wait(60); /* 150 us after the fall, 61 us after the rise */
    b.we_byte(0x0001, 0x02);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    TEST_ASSERT_EQUAL_HEX8(0x02, b.c.mem[0x0001]);
    ASSERT_CLEAN(b.c);
}

/* CAT28C64B.pdf p.11: "After the sixth byte of this reset sequence has been
 * issued, standard byte or page writing can commence." */
void test_cat28c64b_sdp_disable_with_data(void) {
    Bench b(cat28c64b());
    b.c.sdp_enabled = true;
    b.sdp_disable_code();
    for (uint32_t i = 0; i < 32; i++) {
        b.byte(0x0100 + i, (uint8_t)i);
    }
    b.wait_cycle();
    TEST_ASSERT_FALSE(b.c.sdp_enabled);
    TEST_ASSERT_EQUAL_HEX8(0x1F, b.c.mem[0x011F]);
    ASSERT_CLEAN(b.c);
}

/* CAT28C64B.pdf p.3: any pin VCC + 2 V max. No identification bytes, no chip
 * erase. */
void test_cat28c64b_allows_no_high_voltage(void) {
    Eeprom28 c(cat28c64b());
    TEST_ASSERT_EQUAL_HEX8(0, c.high_voltage_pins());
}

/* --------------------------------------------------------------- X2864A */

/* X2864A.pdf p.7 WRITES: CE- or WE-controlled; DATA polling on I/O7. */
void test_x2864a_byte_write(void) {
    Bench b(x2864a());
    b.we_byte(0x1000, 0x7F);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x1000) & 0x80);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x7F, b.read(0x1000));
    ASSERT_CLEAN(b.c);
}

/* X2864A.pdf p.6-7: up to 16 bytes with the same A4-A12, each within 3-20 us
 * of the previous /WE fall, the load within tPLW 150 us. */
void test_x2864a_page_write(void) {
    Bench b(x2864a());
    for (uint32_t i = 0; i < 16; i++) {
        b.byte(0x0030 + i, (uint8_t)(0xA0 + i));
        b.d.wait(3); /* /CE falls 5 us apart */
    }
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    TEST_ASSERT_EQUAL_HEX8(0xAF, b.c.mem[0x003F]);
    ASSERT_CLEAN(b.c);
}

/* X2864A.pdf p.7: "Each successive byte write cycle must begin within 20 us of
 * the falling edge of WE of the preceding cycle." A byte 21 us after the
 * previous fall (6 us after its rise) comes after the load ended. */
void test_x2864a_t_blc_from_the_fall(void) {
    Bench b(x2864a());
    b.we_byte(0x0000, 0x01, 15);
    b.d.wait(5); /* 21 us after the fall */
    b.we_byte(0x0001, 0x02);
    ASSERT_ONLY_RULE(b.c, "t_wc_write", "X2864A.pdf p.6-7");
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x01, b.c.mem[0x0000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0001]);
}

/* X2864A.pdf p.7 DATA POLLING: I/O7 only. The part has no toggle bit, so the
 * model does not toggle I/O6. */
void test_x2864a_has_no_toggle_bit(void) {
    Bench b(x2864a());
    b.byte(0x0000, 0x00);
    TEST_ASSERT_EQUAL_HEX8(b.read(0x0000), b.read(0x0000));
    ASSERT_CLEAN(b.c);
}

/* X2864A.pdf p.7: write protection is noise protection, VCC sense and write
 * inhibit. The part has no command decoder: AA at 1555H is data. */
void test_x2864a_has_no_command_decoder(void) {
    Bench b(x2864a());
    b.byte(0x1555, 0xAA);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0xAA, b.c.mem[0x1555]);
    ASSERT_CLEAN(b.c);
}

/* X2864A.pdf p.2: any pin 7 V max. */
void test_x2864a_allows_no_high_voltage(void) {
    Eeprom28 c(x2864a());
    TEST_ASSERT_EQUAL_HEX8(0, c.high_voltage_pins());
}

/* ------------------------------------------------------- negative tests */

void test_at28c256_write_during_the_write_cycle(void) {
    Bench b(at28c256());
    b.byte(0x0000, 0x01);
    b.d.wait(b.s.t_blc_us + 100);
    b.byte(0x0001, 0x02);
    ASSERT_ONLY_RULE(b.c, "t_wc_write", "AT28C256.pdf p.10");
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.c.mem[0x0001], "the part does not take it");
}

/* AT28C_Software_Chip_Erase.pdf p.1 note 2: no byte load until the erase
 * cycle ends. */
void test_at28c256_write_during_the_erase_cycle(void) {
    Bench b(at28c256());
    b.erase_code();
    b.d.wait(1000);
    b.byte(0x0000, 0x01);
    ASSERT_ONLY_RULE(b.c, "t_wc_write", "AT28C_Software_Chip_Erase.pdf p.1");
}

void test_x2864a_bytes_closer_than_t_blc_min(void) {
    Bench b(x2864a());
    b.byte(0x0000, 0x01);
    b.byte(0x0001, 0x02); /* /CE falls 2 us apart */
    ASSERT_ONLY_RULE(b.c, "t_blc_min", "X2864A.pdf p.6");
}

void test_x2864a_page_load_longer_than_t_plw(void) {
    Bench b(x2864a());
    for (uint32_t i = 0; i < 16; i++) {
        b.byte(i, (uint8_t)i);
        b.d.wait(10); /* /CE falls 12 us apart: 180 us in all */
    }
    ASSERT_ONLY_RULE(b.c, "t_plw", "X2864A.pdf p.6");
}

void test_at28c256_byte_in_another_page(void) {
    Bench b(at28c256());
    b.byte(0x003F, 0x01);
    b.byte(0x0040, 0x02);
    ASSERT_ONLY_RULE(b.c, "page_leave", "AT28C256.pdf p.10");
}

void test_at28c256_identification_address_outside_the_bytes(void) {
    Bench b(at28c256());
    b.d.a9(VPE);
    b.read(0x0200);
    ASSERT_ONLY_RULE(b.c, "id_address", "AT28C256.pdf p.11");
}

void test_at28c256_identification_with_a9_not_at_vh(void) {
    Bench b(at28c256());
    b.d.a9(VPP);
    b.read(0x7FC0);
    ASSERT_ONLY_RULE(b.c, "vh_level", "AT28C256.pdf p.11");
}

void test_at28c256_chip_erase_with_oe_not_at_vh(void) {
    Bench b(at28c256());
    b.hv_erase(VPP, 5, 10000, 5);
    ASSERT_ONLY_RULE(b.c, "vh_level", "AT28C256.pdf p.15");
}

void test_at28c256_chip_erase_with_a_short_ts(void) {
    Bench b(at28c256());
    b.hv_erase(VPE, 4, 10000, 5);
    ASSERT_ONLY_RULE(b.c, "erase_ts", "AT28C256.pdf p.15");
}

void test_at28c256_chip_erase_with_a_short_tw(void) {
    Bench b(at28c256());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.hv_erase(VPE, 5, 9999, 5);
    ASSERT_ONLY_RULE(b.c, "erase_tw", "AT28C256.pdf p.15");
    TEST_ASSERT_EQUAL_UINT32(0, b.c.hv_erases);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x0000]);
}

void test_at28c256_chip_erase_with_a_short_th(void) {
    Bench b(at28c256());
    b.hv_erase(VPE, 5, 10000, 4);
    ASSERT_ONLY_RULE(b.c, "erase_th", "AT28C256.pdf p.15");
}

/* /OE leaves VH while /WE is still low. */
void test_at28c256_chip_erase_ended_by_oe(void) {
    Bench b(at28c256());
    b.d.ce(true);
    b.d.oe_hv(VPE);
    b.d.wait(5);
    b.d.we(true);
    b.d.wait(10000);
    b.d.oe_hv(LOGIC_LOW);
    b.d.we(false);
    b.d.ce(false);
    ASSERT_ONLY_RULE(b.c, "erase_th", "AT28C256.pdf p.15");
}

/* ------------------------------------------------------------ CAT28C256 */

/* Memory_Datasheets/06/CAT28C256.pdf p.7: 1 to 64 bytes, A6-A14 latched at
 * the last /WE fall, t_BLC 100 us from each /WE rise (p.5 note 4), t_WC 5 ms. */
void test_cat28c256_page_write(void) {
    Bench b(cat28c256());
    for (uint32_t i = 0; i < 64; i++) {
        b.byte(0x7FC0 + i, (uint8_t)i);
    }
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    TEST_ASSERT_EQUAL_HEX8(0x3F, b.c.mem[0x7FFF]);
    ASSERT_CLEAN(b.c);
}

/* p.9-10: AA/55/A0 at 5555/2AAA (15 address bits), then the data. */
void test_cat28c256_sdp_on_15_address_bits(void) {
    Bench b(cat28c256());
    b.sdp_enable_code();
    b.byte(0x0100, 0x10);
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    TEST_ASSERT_EQUAL_HEX8(0x10, b.c.mem[0x0100]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x5555]);
    ASSERT_CLEAN(b.c);
}

/* p.3: any pin VCC + 2.0 V max. */
void test_cat28c256_allows_no_high_voltage(void) {
    Eeprom28 c(cat28c256());
    TEST_ASSERT_EQUAL_HEX8(0, c.high_voltage_pins());
}

/* -------------------------------------------------------------- X28C256 */

/* Memory_Datasheets/06/X28C256.pdf p.3, p.13: 64 bytes with the same A6-A14,
 * each next /WE fall 1-100 us after the previous one. DATA polling and the
 * toggle bit during the cycle (p.3). */
void test_x28c256_page_write(void) {
    Bench b(x28c256());
    for (uint32_t i = 0; i < 64; i++) {
        b.byte(0x0040 + i, (uint8_t)(0x80 | i)); /* /CE falls 2 us apart */
    }
    b.d.wait(b.s.t_blc_us + 1);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x007F) & 0x80);
    TEST_ASSERT_NOT_EQUAL(b.read(0x007F) & 0x40, b.read(0x007F) & 0x40);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    TEST_ASSERT_EQUAL_HEX8(0xBF, b.read(0x007F));
    ASSERT_CLEAN(b.c);
}

/* p.3: with SDP on, an illegal write: "DATA Polling will not operate". The
 * datasheet gives no busy time, so the part is idle and stores nothing
 * (p.6). */
void test_x28c256_protected_write_gives_no_cycle(void) {
    Bench b(x28c256());
    b.c.sdp_enabled = true;
    b.byte(0x0100, 0x55);
    b.d.wait(b.s.t_blc_us + 1);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.read(0x0100), "no complement on I/O7");
    TEST_ASSERT_EQUAL_UINT32(0, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* p.7 Figure 6, p.13 note 8: AA/55/A0, then tWPH2 (1 us) before the first
 * data byte. */
void test_x28c256_sdp_enable_with_t_wph2(void) {
    Bench b(x28c256());
    b.sdp_enable_code();
    b.byte(0x0100, 0x10); /* 1 us after the A0 byte */
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    TEST_ASSERT_EQUAL_HEX8(0x10, b.c.mem[0x0100]);
    ASSERT_CLEAN(b.c);
}

/* p.13, p.15: after the read that shows the end of the cycle, tDW (10 us)
 * before the next write. */
void test_x28c256_next_write_after_t_dw(void) {
    Bench b(x28c256());
    b.byte(0x0000, 0x01);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x0000));
    b.d.wait(10);
    b.byte(0x0001, 0x02);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x02, b.c.mem[0x0001]);
    ASSERT_CLEAN(b.c);
}

/* p.10: any pin 7 V max. */
void test_x28c256_allows_no_high_voltage(void) {
    Eeprom28 c(x28c256());
    TEST_ASSERT_EQUAL_HEX8(0, c.high_voltage_pins());
}

/* ------------------------------------------------- AT28C010, AT28C040 */

/* Memory_Datasheets/31/AT28C010.pdf p.3: 1 to 128 bytes with the same A7-A16,
 * t_BLC 150 us, t_WC 10 ms (p.7). */
void test_at28c010_page_write(void) {
    Bench b(at28c010());
    for (uint32_t i = 0; i < 128; i++) {
        b.byte(0x1FF00 + i, (uint8_t)i);
    }
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    TEST_ASSERT_EQUAL_HEX8(0x7F, b.c.mem[0x1FF7F]);
    ASSERT_CLEAN(b.c);
}

/* p.4: A9 at 12 V +- 0.5 V, the 128 bytes at 1FF80H-1FFFFH. */
void test_at28c010_identification_bytes(void) {
    Bench b(at28c010());
    b.d.a9(VPE);
    b.byte(0x1FF80, 0x42);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x42, b.read(0x1FF80));
    TEST_ASSERT_EQUAL_HEX8(0x42, b.c.id_mem[0]);
    ASSERT_CLEAN(b.c);
}

/* p.7 Chip Erase Waveforms: tS 5 us, tW = tH = 10 ms. */
void test_at28c010_chip_erase_with_oe_at_vh(void) {
    Bench b(at28c010());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.hv_erase(VPE, 5, 10000, 10000);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.hv_erases);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1FFFF]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/31/AT28C040.pdf p.3: 1 to 256 bytes with the same A8-A18. */
void test_at28c040_page_write(void) {
    Bench b(at28c040());
    for (uint32_t i = 0; i < 256; i++) {
        b.byte(0x7FE00 + i, (uint8_t)i);
    }
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x7FEFF]);
    ASSERT_CLEAN(b.c);
}

/* p.3: A9 at 12 V +- 0.5 V, 7FF80H-7FFFFH. The part has no erase with /OE at
 * VH, so /OE allows no high voltage. */
void test_at28c040_identification_bytes(void) {
    Bench b(at28c040());
    TEST_ASSERT_EQUAL_HEX8(HV_A9, b.c.high_voltage_pins());
    b.d.a9(VPE);
    b.byte(0x7FFFF, 0x43);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x43, b.read(0x7FFFF));
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------- 28C16A, AT28C16, X2816A */

/* Memory_Datasheets/32/28C16A.pdf p.4, p.5 Figure 1-3, p.6 2.4-2.5: a byte
 * write with no page load. tWC (1 ms) counts from the fall of /WE. DATA
 * polling on I/O7. */
void test_28c16a_byte_write(void) {
    Bench b(mc28c16a());
    b.byte(0x07FF, 0x00);
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x07FF) & 0x80);
    b.d.wait(999);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x07FF));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* p.6 2.6: A9 at 12 V +- 0.5 V, the 32 bytes at 7E0H-7FFH. */
void test_28c16a_identification_bytes(void) {
    Bench b(mc28c16a());
    b.d.a9(VPE);
    b.byte(0x07E0, 0x42);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x42, b.read(0x07E0));
    ASSERT_CLEAN(b.c);
}

/* p.5 Figure 1-4, p.6 2.7: /CE low, /OE at VH, tS 1 us, /WE low 10 ms, tH
 * 1 us. Every byte goes to FFh, the extra row stays. */
void test_28c16a_chip_clear_with_oe_at_vh(void) {
    Bench b(mc28c16a());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.c.id_mem[0] = 0x42;
    b.hv_erase(VPE, 1, 10000, 1);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0000]);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x42, b.c.id_mem[0], "the extra row stays");
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/44/28C04A.pdf p.4 note 1, p.7: a byte write with tWC 1 ms.
 * The cycle counts from the fall of /WE, and data polling shows the
 * complement of I/O7 until it ends. */
void test_28c04a_byte_write(void) {
    Bench b(mc28c04a());
    b.byte(0x01FF, 0x00);
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x01FF) & 0x80);
    b.d.wait(500);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle runs for the whole tWC (1 ms)");
    b.d.wait(499);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x01FF));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/44/28C04A.pdf p.4 note 1, p.7: the F suffix, tWC 200 us. */
void test_28c04af_byte_write(void) {
    Bench b(mc28c04af());
    b.byte(0x01FF, 0x00);
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x01FF) & 0x80);
    b.d.wait(100);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle runs for the whole tWC (200 us)");
    b.d.wait(99);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x01FF));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/32/28C16A.pdf p.4, p.7: the F option, tWC 200 us. */
void test_28c16af_byte_write(void) {
    Bench b(mc28c16af());
    b.byte(0x0123, 0x5A);
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x0123) & 0x80);
    b.d.wait(100);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle runs for the whole tWC (200 us)");
    b.d.wait(99);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x0123));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/32/AT28C16.pdf p.6, p.9 Options: the E option, tWC 200 us. */
void test_at28c16e_byte_write(void) {
    Bench b(at28c16e());
    b.byte(0x0123, 0x5A);
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x0123) & 0x80);
    b.d.wait(100);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle runs for the whole tWC (200 us)");
    b.d.wait(99);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x0123));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/33/AT28C17.pdf p.6, p.9 Options: the E option, tWC 200 us. */
void test_at28c17e_byte_write_and_rdy_busy(void) {
    Bench b(at28c17e());
    b.d.lines(0);
    b.byte(0x07FF, 0x11);
    TEST_ASSERT_TRUE(b.c.busy(b.d.t));
    b.d.wait(b.s.t_wc_us);
    TEST_ASSERT_FALSE(b.c.busy(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x11, b.read(0x07FF));
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/33/AT28C64.pdf p.6, p.10 Options: the E option, tWC 200 us. */
void test_at28c64e_byte_write_and_rdy_busy(void) {
    Bench b(at28c64e());
    b.d.lines(0);
    b.byte(0x1FFF, 0x22);
    TEST_ASSERT_TRUE(b.c.busy(b.d.t));
    b.d.wait(b.s.t_wc_us);
    TEST_ASSERT_FALSE(b.c.busy(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x22, b.read(0x1FFF));
    ASSERT_CLEAN(b.c);
}

/* AT28C256.pdf p.14 Table 6-4: the F option, tWC 3 ms. The
 * page load ends after tBLC; the one internal cycle then runs for 3 ms, not 10. */
void test_at28c256f_page_write_cycle_is_3_ms(void) {
    Bench b(at28c256f());
    b.byte(0x0040, 0x80);
    b.byte(0x0041, 0x81);
    b.d.wait(b.s.t_blc_us + 2990);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle is still running at 2990 us after tBLC");
    b.d.wait(10);
    TEST_ASSERT_TRUE_MESSAGE(b.c.idle(b.d.t), "the cycle is over at tWC = 3 ms");
    TEST_ASSERT_EQUAL_HEX8(0x80, b.c.mem[0x0040]);
    TEST_ASSERT_EQUAL_HEX8(0x81, b.c.mem[0x0041]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/44/28C04A.pdf p.5 Figure 1-4, p.6 2.6: /CE and /WE low,
 * /OE at VH, tS 1 us, /WE low 10 ms, tH 1 us. Every byte goes to FFh. */
void test_28c04a_chip_clear_with_oe_at_vh(void) {
    Bench b(mc28c04a());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.hv_erase(VPE, 1, 10000, 1);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x01FF]);
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------------------ AT28C04, XL2804A */

/* Memory_Datasheets/44/AT28C04.pdf p.2, p.5: a byte write with tWC 1.0 ms
 * max. DATA polling shows the complement of I/O7 until the cycle ends. */
void test_at28c04_byte_write(void) {
    Bench b(at28c04());
    const uint64_t t0 = b.d.t;
    b.byte(0x01FF, 0x00);
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x01FF) & 0x80);
    b.d.wait(t0 + 999 - b.d.t);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle runs for the whole tWC (1 ms)");
    b.d.wait(2);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x01FF));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/44/AT28C04.pdf p.2 FAST BYTE WRITE, p.5: the AT28C04E/F,
 * tWC 200 us max. */
void test_at28c04f_byte_write(void) {
    Bench b(at28c04f());
    const uint64_t t0 = b.d.t;
    b.byte(0x01FF, 0x00);
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x01FF) & 0x80);
    b.d.wait(t0 + 199 - b.d.t);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle runs for the whole tWC (200 us)");
    b.d.wait(2);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x01FF));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/44/AT28C04.pdf p.2 CHIP CLEAR, p.6: /CE low, /OE at
 * 12 V, /WE low 10 ms, tS = tH = 1 us. Every byte goes to FFh. */
void test_at28c04_chip_clear_with_oe_at_vh(void) {
    Bench b(at28c04());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.hv_erase(VPE, 1, 10000, 1);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x01FF]);
    ASSERT_CLEAN(b.c);
}

/* p.6: tW is 10 ms min. */
void test_at28c04_chip_clear_with_a_short_tw(void) {
    Bench b(at28c04());
    b.hv_erase(VPE, 1, 9999, 1);
    ASSERT_ONLY_RULE(b.c, "erase_tw", "Memory_Datasheets/44/AT28C04.pdf p.2 CHIP CLEAR, p.6");
}

void test_at28c04_write_pulse_longer_than_t_wp_max(void) {
    Bench b(at28c04());
    b.we_byte(0x0000, 0x01, 2);
    ASSERT_ONLY_RULE(b.c, "t_wp_max", "Memory_Datasheets/44/AT28C04.pdf p.5");
}

/* p.2 WRITE PROTECTION: a write in the 5 ms power-on delay is inhibited. */
void test_at28c04_write_before_t_puw(void) {
    Bench b(at28c04());
    b.c.vcc_switched(false, b.d.t);
    b.c.vcc_switched(true, b.d.t);
    b.byte(0x0040, 0x12);
    ASSERT_ONLY_RULE(b.c, "tPUW", "Memory_Datasheets/44/AT28C04.pdf p.2");
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(0, b.c.write_cycles);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0040]);
}

/* The datasheet gives tWC (p.5) but not what the part does with a byte during
 * it: the rule reports the time left of tWC. */
void test_at28c04_write_during_the_write_cycle(void) {
    Bench b(at28c04());
    b.byte(0x0000, 0x01);
    b.byte(0x0001, 0x02);
    ASSERT_ONLY_RULE(b.c, "t_wc_write", "Memory_Datasheets/44/AT28C04.pdf p.2");
    TEST_ASSERT_TRUE_MESSAGE(b.c.text_of("t_wc_write").find("(tWC 1000 us)") != std::string::npos,
                             b.c.text_of("t_wc_write").c_str());
}

/* Memory_Datasheets/44/XL2804A.pdf p.3 (3-7): no DATA polling. The I/O pins
 * are high impedance during the 10 ms cycle (the bus floats, FFh). */
void test_xl2804a_byte_write_and_compare(void) {
    Bench b(xl2804a());
    const uint64_t t0 = b.d.t;
    b.byte(0x0100, 0x00);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.read(0x0100), "high impedance during the cycle");
    b.d.wait(t0 + 9999 - b.d.t);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle runs for tWC (10 ms max)");
    b.d.wait(2);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x0100));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* The chip erase (p.3 (3-7)) has no timing in the datasheet, so the model
 * allows no high voltage on any pin. */
void test_xl2804a_allows_no_high_voltage(void) {
    Eeprom28 c(xl2804a());
    TEST_ASSERT_EQUAL_HEX8(0, c.high_voltage_pins());
}

/* p.5 (3-9): a write in the 20 ms tINIT is inhibited. */
void test_xl2804a_write_before_t_init(void) {
    Bench b(xl2804a());
    b.c.vcc_switched(false, b.d.t);
    b.c.vcc_switched(true, b.d.t);
    b.d.wait(19999);
    b.byte(0x0040, 0x12);
    ASSERT_ONLY_RULE(b.c, "tPUW", "Memory_Datasheets/44/XL2804A.pdf p.5 (3-9)");
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(0, b.c.write_cycles);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0040]);
}

void test_xl2804a_write_during_the_write_cycle(void) {
    Bench b(xl2804a());
    b.byte(0x0000, 0x01);
    b.d.wait(100);
    b.byte(0x0001, 0x02);
    ASSERT_ONLY_RULE(b.c, "t_wc_write", "Memory_Datasheets/44/XL2804A.pdf p.3 (3-7)");
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0001]);
}

/* Memory_Datasheets/32/AT28C16.pdf p.3, p.6: a byte write with a /WE pulse of
 * 1 us (tWP 100-1000 ns). */
void test_at28c16_byte_write(void) {
    Bench b(at28c16());
    b.we_byte(0x0123, 0x5A);
    b.d.wait(b.s.t_wc_us);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x0123));
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/32/X2816A.pdf p.6: no DATA polling. D0-D7 are high
 * impedance during the cycle (the bus floats, FFh). The host reads a known
 * byte (00h) until it compares; then the part is ready. */
void test_x2816a_byte_write_and_compare(void) {
    Bench b(x2816a());
    b.byte(0x0100, 0x00);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.read(0x0100), "high impedance during the cycle");
    b.d.wait(b.s.t_wc_us);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x0100));
    ASSERT_CLEAN(b.c);
}

/* p.2: any pin 7 V max. */
void test_x2816a_allows_no_high_voltage(void) {
    Eeprom28 c(x2816a());
    TEST_ASSERT_EQUAL_HEX8(0, c.high_voltage_pins());
}

/* --------------------------------------------------- AT28C17, AT28C64 */

/* Memory_Datasheets/33/AT28C17.pdf p.3, p.6: the cycle starts at the end of
 * the pulse. RDY/BUSY (pin 1, bus line 15) is low for tWC, then released. The
 * shield holds line 15 low. */
void test_at28c17_byte_write_and_rdy_busy(void) {
    Bench b(at28c17());
    b.d.lines(0);
    b.byte(0x07FF, 0x11);
    TEST_ASSERT_TRUE(b.c.busy(b.d.t));
    b.d.wait(b.s.t_wc_us);
    TEST_ASSERT_FALSE(b.c.busy(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x11, b.read(0x07FF));
    ASSERT_CLEAN(b.c);
}

/* p.3: A9 at 12 +- 0.5 V, 7E0H-7FFH. */
void test_at28c17_identification_bytes(void) {
    Bench b(at28c17());
    b.d.a9(VPE);
    b.byte(0x07FF, 0x42);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x42, b.c.id_mem[31]);
    ASSERT_CLEAN(b.c);
}

/* p.3, p.7: CHIP CLEAR, /OE at 12 V, /WE low 10 ms, tS = tH = 1 us. */
void test_at28c17_chip_clear_with_oe_at_vh(void) {
    Bench b(at28c17());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.hv_erase(VPE, 1, 10000, 1);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x07FF]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/33/AT28C64.pdf p.3, p.6: byte write and RDY/BUSY; the 32
 * identification bytes at 1FE0H-1FFFH. */
void test_at28c64_byte_write_and_rdy_busy(void) {
    Bench b(at28c64());
    b.byte(0x1FFF, 0x22);
    TEST_ASSERT_TRUE(b.c.busy(b.d.t));
    b.d.wait(b.s.t_wc_us);
    TEST_ASSERT_FALSE(b.c.busy(b.d.t));
    b.d.a9(VPE);
    b.byte(0x1FE0, 0x42);
    b.d.wait(b.s.t_wc_us);
    TEST_ASSERT_EQUAL_HEX8(0x42, b.c.id_mem[0]);
    TEST_ASSERT_EQUAL_HEX8(0x22, b.c.mem[0x1FFF]);
    ASSERT_CLEAN(b.c);
}

/* -------------------------------------------- negative tests (PR O) */

/* tWP max 1000 ns: a /WE pulse of 2 us. */
void test_at28c16_write_pulse_longer_than_t_wp_max(void) {
    Bench b(at28c16());
    b.we_byte(0x0000, 0x01, 2);
    ASSERT_ONLY_RULE(b.c, "t_wp_max", "Memory_Datasheets/32/AT28C16.pdf p.6");
}

void test_at28c17_write_pulse_longer_than_t_wp_max(void) {
    Bench b(at28c17());
    b.we_byte(0x0000, 0x01, 2);
    ASSERT_ONLY_RULE(b.c, "t_wp_max", "Memory_Datasheets/33/AT28C17.pdf p.6");
}

void test_at28c64_write_pulse_longer_than_t_wp_max(void) {
    Bench b(at28c64());
    b.we_byte(0x0000, 0x01, 2);
    ASSERT_ONLY_RULE(b.c, "t_wp_max", "Memory_Datasheets/33/AT28C64.pdf p.6");
}

/* tDV: the byte on D0-D7 changes 2 us after /CE and /WE fell. */
static void data_late(const Eeprom28Spec& spec, const char* page) {
    Bench b(spec);
    b.d.address(0x0010);
    b.d.data(0x00);
    b.d.we(true);
    b.d.ce(true);
    b.d.wait(2);
    b.d.data(0x5A);
    b.d.ce(false);
    b.d.we(false);
    TEST_ASSERT_TRUE_MESSAGE(b.c.has("t_dv"), all_text(b.c).c_str());
    TEST_ASSERT_TRUE_MESSAGE(b.c.text_of("t_dv").find(page) != std::string::npos, b.c.text_of("t_dv").c_str());
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, (uint32_t)b.c.violations.size(), all_text(b.c).c_str());
}

void test_28c16a_data_valid_too_late(void) {
    data_late(mc28c16a(), "Memory_Datasheets/32/28C16A.pdf p.4");
}

void test_x2816a_data_valid_too_late(void) {
    data_late(x2816a(), "Memory_Datasheets/32/X2816A.pdf p.4");
}

void test_xl2804a_data_valid_too_late(void) {
    data_late(xl2804a(), "Memory_Datasheets/44/XL2804A.pdf p.5 (3-9)");
}

void test_x28c256_data_valid_too_late(void) {
    data_late(x28c256(), "Memory_Datasheets/06/X28C256.pdf p.13");
}

void test_x2864a_data_valid_too_late(void) {
    data_late(x2864a(), "X2864A.pdf p.4");
}

/* tWPH2: the first data byte right after the A0 byte (/CE falls 1 us after
 * the A0 byte's /CE fall, so t_BLC min holds). */
void test_x28c256_data_byte_right_after_the_sdp_code(void) {
    Bench b(x28c256());
    b.byte(0x5555, 0xAA);
    b.byte(0x2AAA, 0x55);
    b.d.write(0x5555, 0xA0);
    b.d.write(0x0100, 0x10);
    ASSERT_ONLY_RULE(b.c, "t_wph2", "Memory_Datasheets/06/X28C256.pdf p.13");
}

/* tDW: a write at once after the read that found the end of the cycle. */
void test_x28c256_write_sooner_than_t_dw(void) {
    Bench b(x28c256());
    b.byte(0x0000, 0x01);
    b.wait_cycle();
    b.read(0x0000);
    b.d.wait(9);
    b.byte(0x0001, 0x02);
    ASSERT_ONLY_RULE(b.c, "t_dw", "Memory_Datasheets/06/X28C256.pdf p.13, p.15");
}

/* RDY/BUSY pulls low while the shield holds bus line 15 high. */
void test_at28c17_rdy_busy_driven_high(void) {
    Bench b(at28c17());
    b.d.lines(1u << 15);
    b.byte(0x0000, 0x01);
    ASSERT_ONLY_RULE(b.c, "open_drain_driven", "Memory_Datasheets/33/AT28C17.pdf p.3");
}

void test_at28c64_rdy_busy_driven_high(void) {
    Bench b(at28c64());
    b.byte(0x0000, 0x01);
    b.d.lines(1u << 15); /* the shield drives the line during the cycle */
    ASSERT_ONLY_RULE(b.c, "open_drain_driven", "Memory_Datasheets/33/AT28C64.pdf p.3");
}

/* A byte during the cycle of a byte-write part. */
void test_x2816a_write_during_the_write_cycle(void) {
    Bench b(x2816a());
    b.byte(0x0000, 0x01);
    b.d.wait(100);
    b.byte(0x0001, 0x02);
    ASSERT_ONLY_RULE(b.c, "t_wc_write", "Memory_Datasheets/32/X2816A.pdf p.6");
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0001]);
}

void test_at28c17_write_during_the_write_cycle(void) {
    Bench b(at28c17());
    b.byte(0x0000, 0x01);
    b.byte(0x0001, 0x02);
    ASSERT_ONLY_RULE(b.c, "t_wc_write", "Memory_Datasheets/33/AT28C17.pdf p.3");
}

/* The 28C04A datasheet gives tWC (p.7) but not what the part does with a
 * byte during it: the rule reports the time left of tWC. */
void test_28c04a_write_during_the_write_cycle(void) {
    Bench b(mc28c04a());
    b.byte(0x0000, 0x01);
    b.byte(0x0001, 0x02);
    ASSERT_ONLY_RULE(b.c, "t_wc_write", "Memory_Datasheets/44/28C04A.pdf p.4 note 1, p.7");
    TEST_ASSERT_TRUE_MESSAGE(b.c.text_of("t_wc_write").find("(tWC 1000 us)") != std::string::npos,
                             b.c.text_of("t_wc_write").c_str());
}

/* The 32 identification bytes: 7DFH is outside them. */
void test_28c16a_identification_address_outside_the_bytes(void) {
    Bench b(mc28c16a());
    b.d.a9(VPE);
    b.read(0x07DF);
    ASSERT_ONLY_RULE(b.c, "id_address", "Memory_Datasheets/32/28C16A.pdf p.6 2.6");
}

/* AT28C010 tH is 10 ms. */
void test_at28c010_chip_erase_with_a_short_th(void) {
    Bench b(at28c010());
    b.hv_erase(VPE, 5, 10000, 9999);
    ASSERT_ONLY_RULE(b.c, "erase_th", "Memory_Datasheets/31/AT28C010.pdf p.7");
}

/* Memory_Datasheets/06/X28C256.pdf p.11: tPUR 100 us and tPUW 5 ms after VCC
 * rises. A write before tPUW is inhibited. */
void test_x28c256_power_up_times(void) {
    Bench b(x28c256());
    b.c.vcc_switched(false, b.d.t);
    b.c.vcc_switched(true, b.d.t);
    b.read(0x0040);
    ASSERT_RULE(b.c, "tPUR", "X28C256.pdf p.11");
    b.byte(0x0040, 0x12);
    ASSERT_RULE(b.c, "tPUW", "X28C256.pdf p.11");
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(0, b.c.write_cycles);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0040]);
}

/* After tPUW a write is normal. A part with VCC on from the start has no
 * power-up time. */
void test_x28c256_write_after_t_puw(void) {
    Bench b(x28c256());
    b.c.vcc_switched(false, b.d.t);
    b.c.vcc_switched(true, b.d.t);
    b.d.wait(b.s.t_puw_us);
    b.byte(0x0040, 0x12);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x12, b.read(0x0040));
    ASSERT_CLEAN(b.c);
    Bench on(x28c256());
    on.byte(0x0040, 0x34);
    on.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x34, on.read(0x0040));
    ASSERT_CLEAN(on.c);
}

/* ---------------------------------------------------------- truth tables */

namespace {

const uint8_t kTruthData = 0x00;          /* the byte of a write row */
const uint64_t kTruthSettle = 1000000000; /* a time after every load and cycle */

/* The rows of the table with (erase true) or without the ERASE rows. */
TruthTable truth_rows(const TruthTable& t, bool erase) {
    TruthTable out{t.cite, {}};
    for (const TruthRow& r : t.rows) {
        if ((r.mode == Mode::ERASE) == erase) {
            out.rows.push_back(r);
        }
    }
    return out;
}

/* Drives the truth table of the part (eeprom28c_parts.h) through the model.
 * The identification bytes hold 40h + their index, so an ID read is not
 * the main array. The address is the first identification byte (an ID row
 * needs it), else 1554h.
 *
 * did: the load ends and the cycle runs (Eeprom28::idle), then the byte of
 * the row must be in the main array or the identification bytes at one of
 * the addresses of the row (A0 and A9 from the row). An internal cycle that
 * stores nothing fails the test. A chip erase with /OE at VH counts in
 * hv_erases.
 *
 * Timing: the setup and hold minimums of these parts are in ns, below the
 * 1 us clock. The write rows run with 1 us steps and a 1 us pulse (tWP min
 * is 100 ns or less). A part with tWP max 1000 ns (AT28C16, AT28C17,
 * AT28C64, p.6) runs them with 0 us steps: /WE is low for the 1 us read
 * only. The ERASE rows run with the chip erase times of the part: steps of
 * max(tS, tH) and a pulse of tW. */
void check_28c_truth(const Eeprom28Spec& spec) {
    const Eeprom28Spec* s = &spec;
    TruthAdapter a;
    a.make = [s] {
        Eeprom28* c = new Eeprom28(*s);
        for (size_t i = 0; i < c->id_mem.size(); i++) {
            c->id_mem[i] = (uint8_t)(0x40 + i);
        }
        return std::unique_ptr<Chip>(c);
    };
    a.address = s->id_base ? s->id_base : 0x1554u % s->size;
    a.data = kTruthData;
    a.seed = [s](Chip& c, uint32_t at, uint8_t v) { static_cast<Eeprom28&>(c).mem[at % s->size] = v; };
    a.cell = [s](Chip& c, uint32_t at) { return static_cast<Eeprom28&>(c).mem[at % s->size]; };
    const uint32_t base = a.address;
    a.did = [s, base](Chip& c) {
        Eeprom28& e = static_cast<Eeprom28&>(c);
        e.idle(kTruthSettle);
        bool stored = false;
        for (uint32_t bits : {0x000u, 0x001u, 0x200u, 0x201u}) {
            const uint32_t at = ((base & ~0x201u) | bits) % s->size;
            stored = stored || e.mem[at] == kTruthData;
            if (s->id_base && at >= s->id_base && at - s->id_base < e.id_mem.size()) {
                stored = stored || e.id_mem[at - s->id_base] == kTruthData;
            }
        }
        TEST_ASSERT_FALSE_MESSAGE(e.write_cycles > 0 && !stored, "an internal cycle ran and stored nothing");
        /* An ERASE row seeds 00h: only a cycle counts as a stored byte. */
        return (e.write_cycles > 0 && stored) || e.hv_erases > 0;
    };
    if (s->id_base) {
        a.id = [s](uint32_t at) { return (uint8_t)(0x40 + (at % s->size) - s->id_base); };
    }
    a.step_us = s->t_wp_max_ns ? 0 : 1;
    a.pulse_us = s->t_wp_max_ns ? 0 : 1;
    check_truth_table(truth_rows(s->truth, false), a);

    const TruthTable erase = truth_rows(s->truth, true);
    if (!erase.rows.empty()) {
        a.step_us = s->hv_erase_ts_us > s->hv_erase_th_us ? s->hv_erase_ts_us : s->hv_erase_th_us;
        a.pulse_us = s->hv_erase_tw_us;
        a.erase_oe_low_us = s->hv_erase_oe_low_us;
        check_truth_table(erase, a);
    }
}

}  // namespace

/* AT28C256.pdf p.11 Table 6-1 Operating Modes: every row. */
void test_at28c256_truth_table(void) {
    check_28c_truth(at28c256());
}

/* AT28C64B.pdf p.5 6. Operating Modes: every row. */
void test_at28c64b_truth_table(void) {
    check_28c_truth(at28c64b());
}

/* CAT28C64B.pdf p.3 Mode Selection: every row. */
void test_cat28c64b_truth_table(void) {
    check_28c_truth(cat28c64b());
}

/* X2864A.pdf p.2 Mode Selection: every row. */
void test_x2864a_truth_table(void) {
    check_28c_truth(x2864a());
}

/* CAT28C256.pdf p.4 Mode Selection: every row. */
void test_cat28c256_truth_table(void) {
    check_28c_truth(cat28c256());
}

/* X28C256.pdf p.11 Mode Selection: every row. */
void test_x28c256_truth_table(void) {
    check_28c_truth(x28c256());
}

/* AT28C010.pdf p.4 Operating Modes: every row. */
void test_at28c010_truth_table(void) {
    check_28c_truth(at28c010());
}

/* AT28C040.pdf p.4 Operating Modes: every row. */
void test_at28c040_truth_table(void) {
    check_28c_truth(at28c040());
}

/* 28C16A.pdf p.6 2.0 table and p.5 Table 1-5: every row. */
void test_28c16a_truth_table(void) {
    check_28c_truth(mc28c16a());
}

/* AT28C16.pdf p.4 Operating Modes: every row. */
void test_at28c16_truth_table(void) {
    check_28c_truth(at28c16());
}

/* X2816A.pdf p.2 Mode Selection: every row. */
void test_x2816a_truth_table(void) {
    check_28c_truth(x2816a());
}

void test_28c04a_truth_table(void) {
    check_28c_truth(mc28c04a());
}

void test_28c04af_truth_table(void) {
    check_28c_truth(mc28c04af());
}

/* AT28C04.pdf p.2 Operating Modes: every row. */
void test_at28c04_truth_table(void) {
    check_28c_truth(at28c04());
}

void test_at28c04f_truth_table(void) {
    check_28c_truth(at28c04f());
}

/* XL2804A.pdf p.3 (3-7) Mode Selection: every row but Chip Erase. */
void test_xl2804a_truth_table(void) {
    check_28c_truth(xl2804a());
}

/* Memory_Datasheets/32/28C16A.pdf p.6 2.0: the F option has the table of 28C16A. */
void test_28c16af_truth_table(void) {
    check_28c_truth(mc28c16af());
}

/* AT28C16.pdf p.4 Operating Modes: the E option has the table of AT28C16. */
void test_at28c16e_truth_table(void) {
    check_28c_truth(at28c16e());
}

/* AT28C17.pdf p.4 Operating Modes: the E option has the table of AT28C17. */
void test_at28c17e_truth_table(void) {
    check_28c_truth(at28c17e());
}

/* AT28C64.pdf p.4 Operating Modes: the E option has the table of AT28C64. */
void test_at28c64e_truth_table(void) {
    check_28c_truth(at28c64e());
}

/* AT28C256.pdf p.11 Table 6-1: the F option has the table of AT28C256. */
void test_at28c256f_truth_table(void) {
    check_28c_truth(at28c256f());
}

/* AT28C17.pdf p.4 Operating Modes: every row. */
void test_at28c17_truth_table(void) {
    check_28c_truth(at28c17());
}

/* AT28C64.pdf p.4 Operating Modes: every row. */
void test_at28c64_truth_table(void) {
    check_28c_truth(at28c64());
}

/* The DIP pinout of each spec (eeprom28c_parts.h) agrees with the spec: one
 * pin for each address bit of the size and none above, D0-D7, /CE, /OE, /WE,
 * VCC and GND once each, and RDY/BUSY (AT28C17.pdf, AT28C64.pdf p.1 pin 1)
 * on the bus line rdy_busy_line. A part without RDY/BUSY has no such pin. */
void test_upd28c04_byte_write(void) {
    Bench b(upd28c04());
    b.byte(0x01FF, 0x00);
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x01FF) & 0x80);
    b.d.wait(5000);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle runs for the whole tWC (10 ms)");
    b.d.wait(4999);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x01FF));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

void test_upd28c04_chip_clear_with_oe_at_vihh(void) {
    Bench b(upd28c04());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.hv_erase(VPE, 1, 10000, 8);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x01FF]);
    ASSERT_CLEAN(b.c);
}

void test_upd28c04_chip_clear_hold_is_8_us(void) {
    Bench b(upd28c04());
    b.hv_erase(VPE, 1, 10000, 7);
    ASSERT_ONLY_RULE(b.c, "erase_th", "UPD28C04.pdf p.4");
}

void test_x2804a_byte_write_and_compare(void) {
    Bench b(x2804a());
    b.byte(0x0100, 0x00);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.read(0x0100), "high impedance during the cycle");
    b.d.wait(b.s.t_wc_us);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x0100));
    ASSERT_CLEAN(b.c);
}

void test_upd28c04_truth_table(void) {
    check_28c_truth(upd28c04());
}

void test_x2804a_truth_table(void) {
    check_28c_truth(x2804a());
}

void test_cat28c512_page_write_of_128_bytes(void) {
    Bench b(cat28c512());
    for (int i = 127; i >= 0; i--) {
        b.byte(0x0080 + (uint32_t)i, (uint8_t)(i ^ 0x5A));
    }
    b.byte(0x0085, 0x22);
    b.wait_cycle();
    for (int i = 0; i < 128; i++) {
        TEST_ASSERT_EQUAL_HEX8(i == 5 ? 0x22 : (uint8_t)(i ^ 0x5A), b.c.mem[0x0080 + (uint32_t)i]);
    }
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x007F]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0100]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

void test_cat28c512_truth_table(void) {
    check_28c_truth(cat28c512());
}

/* ------------------------------------------- WE128K8, WE256K8, WE512K8 */

/* WE256K8.pdf p.10 Fig. 10 and p.11 Fig. 11: the command bytes at
 * 5555/2AAA (A14-A0) of the block at `base`. */
static void we_enable_code(Bench& b, uint32_t base) {
    b.byte(base + 0x5555, 0xAA);
    b.byte(base + 0x2AAA, 0x55);
    b.byte(base + 0x5555, 0xA0);
}

static void we_disable_code(Bench& b, uint32_t base) {
    b.byte(base + 0x5555, 0xAA);
    b.byte(base + 0x2AAA, 0x55);
    b.byte(base + 0x5555, 0x80);
    b.byte(base + 0x5555, 0xAA);
    b.byte(base + 0x2AAA, 0x55);
    b.byte(base + 0x5555, 0x20);
}

/* WE256K8.pdf p.9: a page write of 64 bytes (A6-A14) in one block, in one
 * write cycle. */
void test_we256k8_page_write_of_64_bytes(void) {
    Bench b(we256k8());
    for (uint32_t i = 0; i < 64; i++) {
        b.byte(0x38040 + i, (uint8_t)(i ^ 0x5A));
    }
    b.wait_cycle();
    for (uint32_t i = 0; i < 64; i++) {
        TEST_ASSERT_EQUAL_HEX8((uint8_t)(i ^ 0x5A), b.c.mem[0x38040 + i]);
    }
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x3803F]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x38080]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* WE256K8.pdf p.10-11: the enable code in block 2 (A17-A15 = 010) turns on
 * SDP in that block only, at the end of the write. */
void test_we256k8_sdp_enable_turns_on_one_block(void) {
    Bench b(we256k8());
    we_enable_code(b, 0x10000);
    b.byte(0x10100, 0x10);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x10, b.c.mem[0x10100]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x15555]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x12AAA]);
    for (size_t blk = 0; blk < 8; blk++) {
        TEST_ASSERT_EQUAL(blk == 2, b.c.sdp_enabled.at(blk));
    }
    TEST_ASSERT_TRUE(b.c.sdp_enabled.any());
    TEST_ASSERT_FALSE(b.c.sdp_enabled.all());
    ASSERT_CLEAN(b.c);
}

/* WE256K8.pdf p.11: a write without the code to a protected block starts the
 * write timers and writes no data. A block with SDP off takes the write. */
void test_we256k8_protected_block_stores_nothing(void) {
    Bench b(we256k8());
    b.c.sdp_enabled.set(1, true);
    b.byte(0x08100, 0x55);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x08100]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    b.byte(0x00100, 0x55);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x55, b.c.mem[0x00100]);
    ASSERT_CLEAN(b.c);
}

/* WE256K8.pdf p.10 Fig. 10: the code of block 0 does not unlock the data of
 * block 1. The page and block address are the same for each byte of a load
 * (p.9), so the data byte is a load of its own in a protected block. */
void test_we256k8_code_of_one_block_does_not_unlock_another(void) {
    Bench b(we256k8());
    b.c.sdp_enabled = true;
    we_enable_code(b, 0x00000);
    b.wait_cycle();
    b.byte(0x08100, 0x10);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x08100]);
    TEST_ASSERT_TRUE(b.c.sdp_enabled.all());
    ASSERT_CLEAN(b.c);
}

/* WE256K8.pdf p.11 Fig. 11: the disable code in block 5 turns off SDP in
 * block 5 only. */
void test_we256k8_sdp_disable_turns_off_one_block(void) {
    Bench b(we256k8());
    b.c.sdp_enabled = true;
    we_disable_code(b, 0x28000);
    b.wait_cycle();
    for (size_t blk = 0; blk < 8; blk++) {
        TEST_ASSERT_EQUAL(blk != 5, b.c.sdp_enabled.at(blk));
    }
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x2D555]);
    ASSERT_CLEAN(b.c);
}

/* WE256K8.pdf p.9: the block address is the same for each byte of a load.
 * Bytes AA/55/A0 in two blocks are not a command, and the load leaves its
 * page. */
void test_we256k8_code_across_two_blocks_is_not_a_command(void) {
    Bench b(we256k8());
    b.byte(0x05555, 0xAA);
    b.byte(0x0AAAA, 0x55);
    b.byte(0x05555, 0xA0);
    b.wait_cycle();
    TEST_ASSERT_FALSE(b.c.sdp_enabled.any());
    ASSERT_ONLY_RULE(b.c, "page_leave", "WE256K8.pdf p.9");
}

/* WE256K8.pdf p.9-11: the WE512K8 has four 128K blocks (A17-A18), and the
 * command bytes use A14-A0. The code at 25555/22AAA turns on block 1. */
void test_we512k8_sdp_blocks_are_128k(void) {
    Bench b(we512k8());
    we_enable_code(b, 0x20000);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT(4, b.c.sdp_enabled.size());
    for (size_t blk = 0; blk < 4; blk++) {
        TEST_ASSERT_EQUAL(blk == 1, b.c.sdp_enabled.at(blk));
    }
    ASSERT_CLEAN(b.c);
}

/* WE256K8.pdf p.9: the WE512K8 page is 128 bytes (A7-A16). */
void test_we512k8_page_write_of_128_bytes(void) {
    Bench b(we512k8());
    for (uint32_t i = 0; i < 128; i++) {
        b.byte(0x60080 + i, (uint8_t)(i ^ 0x5A));
    }
    b.wait_cycle();
    for (uint32_t i = 0; i < 128; i++) {
        TEST_ASSERT_EQUAL_HEX8((uint8_t)(i ^ 0x5A), b.c.mem[0x60080 + i]);
    }
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* WE256K8.pdf p.9: the WE128K8 has four 32K blocks (A15-A16). */
void test_we128k8_has_four_sdp_blocks(void) {
    Bench b(we128k8());
    TEST_ASSERT_EQUAL_UINT(4, b.c.sdp_enabled.size());
    we_enable_code(b, 0x18000);
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled.at(3));
    TEST_ASSERT_FALSE(b.c.sdp_enabled.at(0));
    ASSERT_CLEAN(b.c);
}

void test_we128k8_truth_table(void) {
    check_28c_truth(we128k8());
}

void test_we256k8_truth_table(void) {
    check_28c_truth(we256k8());
}

void test_we512k8_truth_table(void) {
    check_28c_truth(we512k8());
}

/* ------------------------------------------- 28C64A, AT28HC64B, X28HC64 */

/* Memory_Datasheets/48/28C64A.pdf p.4 Table 1-4: tWC 1 ms from the fall of
 * /WE (note 1). DATA polling gives the complement of I/O7 (p.6 2.5), and
 * RDY/BUSY on pin 1 is low for the cycle (p.6 2.4). */
void test_28c64a_byte_write_and_rdy_busy(void) {
    Bench b(mc28c64a());
    b.byte(0x1234, 0x5A);
    TEST_ASSERT_TRUE(b.c.busy(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x1234) & 0x80);
    b.d.wait(500);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle runs for the whole tWC (1 ms)");
    b.d.wait(499);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_FALSE(b.c.busy(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x1234));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/28C64A.pdf p.4, p.7: the F option, tWC 200 us. */
void test_28c64af_byte_write(void) {
    Bench b(mc28c64af());
    b.byte(0x0123, 0x5A);
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    b.d.wait(100);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle runs for the whole tWC (200 us)");
    b.d.wait(99);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x0123));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/28C64A.pdf p.6 2.6: 32 bytes at 1FE0H-1FFFH with A9
 * at 12 V. */
void test_28c64a_identification_bytes(void) {
    Bench b(mc28c64a());
    b.d.a9(VPE);
    b.byte(0x1FE0, 0x42);
    b.d.wait(b.s.t_wc_us);
    TEST_ASSERT_EQUAL_HEX8(0x42, b.c.id_mem[0]);
    TEST_ASSERT_EQUAL_HEX8(0x42, b.read(0x1FE0));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1FE0]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/28C64A.pdf p.5 Figure 1-4, p.6 2.7: /OE at 12 V with
 * /WE and /CE low, tS = tH = 1 us, tW 10 ms. The extra row stays. */
void test_28c64a_chip_clear_with_oe_at_vh(void) {
    Bench b(mc28c64a());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.c.id_mem[0] = 0x42;
    b.hv_erase(VPE, 1, 10000, 1);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1FFF]);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x42, b.c.id_mem[0], "the extra row stays");
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/28C17A.pdf p.4 Table 1-4: tWC 1 ms from the fall of
 * /WE (note 1). DATA polling gives the complement of I/O7 (p.6 2.5), and
 * RDY/BUSY on pin 1 is low for the cycle (p.6 2.4). */
void test_28c17a_byte_write_and_rdy_busy(void) {
    Bench b(mc28c17a());
    b.byte(0x0234, 0x5A);
    TEST_ASSERT_TRUE(b.c.busy(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x0234) & 0x80);
    b.d.wait(500);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle runs for the whole tWC (1 ms)");
    b.d.wait(499);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_FALSE(b.c.busy(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x0234));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/28C17A.pdf p.4, p.7: the F option, tWC 200 us. */
void test_28c17af_byte_write(void) {
    Bench b(mc28c17af());
    b.byte(0x0123, 0x5A);
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    b.d.wait(100);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle runs for the whole tWC (200 us)");
    b.d.wait(99);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x0123));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/28C17A.pdf p.6 2.6: 32 bytes at 7E0H-7FFH with A9 at
 * 12 V. */
void test_28c17a_identification_bytes(void) {
    Bench b(mc28c17a());
    b.d.a9(VPE);
    b.byte(0x07E0, 0x42);
    b.d.wait(b.s.t_wc_us);
    TEST_ASSERT_EQUAL_HEX8(0x42, b.c.id_mem[0]);
    TEST_ASSERT_EQUAL_HEX8(0x42, b.read(0x07E0));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x07E0]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/28C17A.pdf p.5 Figure 1-4, p.6 2.7: /OE at 12 V with
 * /WE and /CE low, tS = tH = 1 us, tW 10 ms. The extra row stays. */
void test_28c17a_chip_clear_with_oe_at_vh(void) {
    Bench b(mc28c17a());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.c.id_mem[0] = 0x42;
    b.hv_erase(VPE, 1, 10000, 1);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x07FF]);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x42, b.c.id_mem[0], "the extra row stays");
    ASSERT_CLEAN(b.c);
}

/* 28C17A.pdf p.6 2.0, p.5 Table 1-5: every row. */
void test_28c17a_truth_table(void) {
    check_28c_truth(mc28c17a());
}

void test_28c17af_truth_table(void) {
    check_28c_truth(mc28c17af());
}

/* Memory_Datasheets/48/AT28HC64B.pdf p.9: 1 to 64 bytes with the same A6-A12,
 * then one write cycle. */
void test_at28hc64b_page_write(void) {
    Bench b(at28hc64b());
    for (uint32_t i = 0; i < 64; i++) {
        b.byte(0x0040 + i, (uint8_t)i);
    }
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x007F) & 0x80); /* ~3Fh on I/O7 */
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x3F, b.read(0x007F));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/AT28HC64B.pdf p.14 tWC: the AT28HC64BF cycle is 2 ms. */
void test_at28hc64bf_page_write_cycle_is_2_ms(void) {
    Bench b(at28hc64bf());
    b.byte(0x0040, 0x80);
    b.byte(0x0041, 0x81);
    b.d.wait(b.s.t_blc_us + 1990);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle is still running at 1990 us after tBLC");
    b.d.wait(10);
    TEST_ASSERT_TRUE_MESSAGE(b.c.idle(b.d.t), "the cycle is over at tWC = 2 ms");
    TEST_ASSERT_EQUAL_HEX8(0x80, b.c.mem[0x0040]);
    TEST_ASSERT_EQUAL_HEX8(0x81, b.c.mem[0x0041]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/AT28HC64B.pdf p.10, p.16-17: the SDP codes at
 * 1555H/0AAAH. */
void test_at28hc64b_sdp_on_13_address_bits(void) {
    Bench b(at28hc64b());
    b.c.sdp_enabled = true;
    b.byte(0x1555, 0xAA);
    b.byte(0x0AAA, 0x55);
    b.byte(0x1555, 0x80);
    b.byte(0x1555, 0xAA);
    b.byte(0x0AAA, 0x55);
    b.byte(0x1555, 0x20);
    b.byte(0x0000, 0x77);
    b.wait_cycle();
    TEST_ASSERT_FALSE(b.c.sdp_enabled);
    TEST_ASSERT_EQUAL_HEX8(0x77, b.c.mem[0x0000]);
    b.sdp_enable_code();
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/AT28HC64B.pdf p.10: 1FC0H-1FFFH with A9 at 12 V. */
void test_at28hc64b_identification_bytes(void) {
    Bench b(at28hc64b());
    b.d.a9(VPE);
    b.byte(0x1FC5, 0x99);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x99, b.read(0x1FC5));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1FC5]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/AT28HC64B.pdf p.15 6.19: tS = tH = 5 us, tW 10 ms. */
void test_at28hc64b_chip_erase_with_oe_at_vh(void) {
    Bench b(at28hc64b());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.hv_erase(VPE, 5, 10000, 5);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.hv_erases);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1234]);
    ASSERT_CLEAN(b.c);
}

/* p.15 6.19: tS min is 5 us. */
void test_at28hc64b_chip_erase_with_a_short_ts(void) {
    Bench b(at28hc64b());
    b.hv_erase(VPE, 1, 10000, 5);
    ASSERT_ONLY_RULE(b.c, "erase_ts", "Memory_Datasheets/48/AT28HC64B.pdf p.15");
}

/* Memory_Datasheets/48/X28HC64.pdf p.3: each byte within 100 us of the fall
 * of the preceding /WE, the same A6-A12; DATA polling and the toggle bit
 * (p.5). */
void test_x28hc64_page_write(void) {
    Bench b(x28hc64());
    for (uint32_t i = 0; i < 64; i++) {
        b.byte(0x0040 + i, (uint8_t)(0x80 | i));
    }
    b.d.wait(b.s.t_blc_us + 1);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x007F) & 0x80);
    TEST_ASSERT_NOT_EQUAL(b.read(0x007F) & 0x40, b.read(0x007F) & 0x40);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    TEST_ASSERT_EQUAL_HEX8(0xBF, b.read(0x007F));
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/X28HC64.pdf p.12 tWC, note 15: 5 ms max. */
void test_x28hc64_write_cycle_is_5_ms(void) {
    Bench b(x28hc64());
    b.byte(0x0040, 0x80);
    b.d.wait(b.s.t_blc_us + 4990);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle is still running at 4990 us after tBLC");
    b.d.wait(10);
    TEST_ASSERT_TRUE_MESSAGE(b.c.idle(b.d.t), "the cycle is over at tWC = 5 ms");
    TEST_ASSERT_EQUAL_HEX8(0x80, b.c.mem[0x0040]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/X28HC64.pdf p.6-7: with SDP on, a write without the
 * code stores nothing. */
void test_x28hc64_protected_write_stores_nothing(void) {
    Bench b(x28hc64());
    b.c.sdp_enabled = true;
    b.byte(0x0100, 0x55);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0100]);
    b.sdp_enable_code();
    b.byte(0x0100, 0x55);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x55, b.c.mem[0x0100]);
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/X28HC64.pdf p.12: tDW 10 us. */
void test_x28hc64_write_sooner_than_t_dw(void) {
    Bench b(x28hc64());
    b.byte(0x0000, 0x01);
    b.wait_cycle();
    b.read(0x0000);
    b.d.wait(9);
    b.byte(0x0001, 0x02);
    ASSERT_ONLY_RULE(b.c, "t_dw", "Memory_Datasheets/48/X28HC64.pdf p.12");
}

/* Memory_Datasheets/48/X28HC64.pdf p.10: tPUR 100 us, tPUW 5 ms. */
void test_x28hc64_power_up_times(void) {
    Bench b(x28hc64());
    b.c.vcc_switched(false, b.d.t);
    b.c.vcc_switched(true, b.d.t);
    b.read(0x0040);
    ASSERT_RULE(b.c, "tPUR", "X28HC64.pdf p.10");
    b.byte(0x0040, 0x12);
    ASSERT_RULE(b.c, "tPUW", "X28HC64.pdf p.10");
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(0, b.c.write_cycles);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0040]);
}

/* p.10: any pin 7 V max. */
void test_x28hc64_allows_no_high_voltage(void) {
    Eeprom28 c(x28hc64());
    TEST_ASSERT_EQUAL_HEX8(0, c.high_voltage_pins());
}

/* 28C64A.pdf p.6 2.0, p.5 Table 1-5: every row. */
void test_28c64a_truth_table(void) {
    check_28c_truth(mc28c64a());
}

void test_28c64af_truth_table(void) {
    check_28c_truth(mc28c64af());
}

/* AT28HC64B.pdf p.11 Table 6-2: every row. */
void test_at28hc64b_truth_table(void) {
    check_28c_truth(at28hc64b());
}

void test_at28hc64bf_truth_table(void) {
    check_28c_truth(at28hc64bf());
}

/* X28HC64.pdf p.10 Table 2: every row. */
void test_x28hc64_truth_table(void) {
    check_28c_truth(x28hc64());
}

/* ------------------------------------------------------- X2816B, X2816C */

/* X2816B.pdf and X2816C.pdf p.7 Page Write Operation: up to 16 bytes with the
 * same A4-A10, each within 3-20 us of the fall of the preceding /WE (p.4
 * tBLC). DATA polling on I/O7 (p.7). */
static void xicor2816_page_write(const Eeprom28Spec& spec) {
    Bench b(spec);
    for (uint32_t i = 0; i < 16; i++) {
        b.byte(0x0230 + i, (uint8_t)(0x20 + i));
        b.d.wait(3); /* /CE falls 5 us apart */
    }
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x023F) & 0x80);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    TEST_ASSERT_EQUAL_HEX8(0x2F, b.read(0x023F));
    ASSERT_CLEAN(b.c);
}

void test_x2816b_page_write(void) {
    xicor2816_page_write(x2816b());
}

void test_x2816c_page_write(void) {
    xicor2816_page_write(x2816c());
}

/* p.7: "the page write window is infinitely wide" while each byte comes within
 * 20 us of the preceding /WE fall. 16 bytes 12 us apart (180 us) is one page
 * load: the parts have no tPLW. */
static void xicor2816_long_page_load(const Eeprom28Spec& spec) {
    Bench b(spec);
    for (uint32_t i = 0; i < 16; i++) {
        b.byte(i, (uint8_t)i);
        b.d.wait(10);
    }
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    TEST_ASSERT_EQUAL_HEX8(0x0F, b.c.mem[0x000F]);
    ASSERT_CLEAN(b.c);
}

void test_x2816b_page_load_has_no_t_plw(void) {
    xicor2816_long_page_load(x2816b());
}

void test_x2816c_page_load_has_no_t_plw(void) {
    xicor2816_long_page_load(x2816c());
}

/* p.7: a byte 21 us after the preceding /WE fall comes after the load ended. */
static void xicor2816_byte_after_t_blc(Bench& b) {
    b.we_byte(0x0000, 0x01, 15);
    b.d.wait(5); /* 21 us after the fall */
    b.we_byte(0x0001, 0x02);
}

static void xicor2816_only_the_first_byte_stored(Bench& b) {
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x01, b.c.mem[0x0000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0001]);
}

void test_x2816b_t_blc_from_the_fall(void) {
    Bench b(x2816b());
    xicor2816_byte_after_t_blc(b);
    ASSERT_ONLY_RULE(b.c, "t_wc_write", "X2816B.pdf p.4 tBLC, p.7");
    xicor2816_only_the_first_byte_stored(b);
}

void test_x2816c_t_blc_from_the_fall(void) {
    Bench b(x2816c());
    xicor2816_byte_after_t_blc(b);
    ASSERT_ONLY_RULE(b.c, "t_wc_write", "X2816C.pdf p.4 tBLC, p.7");
    xicor2816_only_the_first_byte_stored(b);
}

void test_x2816b_bytes_closer_than_t_blc_min(void) {
    Bench b(x2816b());
    b.byte(0x0000, 0x01);
    b.byte(0x0001, 0x02); /* /CE falls 2 us apart */
    ASSERT_ONLY_RULE(b.c, "t_blc_min", "X2816B.pdf p.4 tBLC");
}

void test_x2816c_bytes_closer_than_t_blc_min(void) {
    Bench b(x2816c());
    b.byte(0x0000, 0x01);
    b.byte(0x0001, 0x02);
    ASSERT_ONLY_RULE(b.c, "t_blc_min", "X2816C.pdf p.4 tBLC");
}

/* p.7 DATA Polling: I/O7 only, no toggle bit. */
static void xicor2816_no_toggle_bit(const Eeprom28Spec& spec) {
    Bench b(spec);
    b.byte(0x0000, 0x00);
    TEST_ASSERT_EQUAL_HEX8(b.read(0x0000), b.read(0x0000));
    ASSERT_CLEAN(b.c);
}

void test_x2816b_has_no_toggle_bit(void) {
    xicor2816_no_toggle_bit(x2816b());
}

void test_x2816c_has_no_toggle_bit(void) {
    xicor2816_no_toggle_bit(x2816c());
}

/* p.7 Write Protection: noise protection, VCC sense and write inhibit. The
 * parts have no command decoder: AA at 555H is data. */
static void xicor2816_no_command_decoder(const Eeprom28Spec& spec) {
    Bench b(spec);
    b.byte(0x0555, 0xAA);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0xAA, b.c.mem[0x0555]);
    ASSERT_CLEAN(b.c);
}

void test_x2816b_has_no_command_decoder(void) {
    xicor2816_no_command_decoder(x2816b());
}

void test_x2816c_has_no_command_decoder(void) {
    xicor2816_no_command_decoder(x2816c());
}

/* p.4 tDV: X2816B 300 ns, X2816C 1 us. */
void test_x2816b_data_valid_too_late(void) {
    data_late(x2816b(), "Memory_Datasheets/48/X2816B.pdf p.4");
}

void test_x2816c_data_valid_too_late(void) {
    data_late(x2816c(), "Memory_Datasheets/48/X2816C.pdf p.4");
}

/* p.4 tDW: 500 us from the poll that found the end of the cycle. */
static void xicor2816_write_499_us_after_the_poll(Bench& b) {
    b.byte(0x0000, 0x01);
    b.wait_cycle();
    b.read(0x0000);
    b.d.wait(499);
    b.byte(0x0001, 0x02);
}

void test_x2816b_write_sooner_than_t_dw(void) {
    Bench b(x2816b());
    xicor2816_write_499_us_after_the_poll(b);
    ASSERT_ONLY_RULE(b.c, "t_dw", "Memory_Datasheets/48/X2816B.pdf p.4");
}

void test_x2816c_write_sooner_than_t_dw(void) {
    Bench b(x2816c());
    xicor2816_write_499_us_after_the_poll(b);
    ASSERT_ONLY_RULE(b.c, "t_dw", "Memory_Datasheets/48/X2816C.pdf p.4");
}

/* p.2 Typical Power-Up Timing: tPUR 1 ms, tPUW 5 ms. A write before tPUW
 * starts no cycle. */
static void xicor2816_power_up_then_read(Bench& b) {
    b.c.vcc_switched(false, b.d.t);
    b.c.vcc_switched(true, b.d.t);
    b.read(0x0040);
}

static void xicor2816_early_write_stores_nothing(Bench& b) {
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(0, b.c.write_cycles);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0040]);
}

void test_x2816b_power_up_times(void) {
    Bench b(x2816b());
    xicor2816_power_up_then_read(b);
    ASSERT_RULE(b.c, "tPUR", "X2816B.pdf p.2");
    b.byte(0x0040, 0x12);
    ASSERT_RULE(b.c, "tPUW", "X2816B.pdf p.2");
    xicor2816_early_write_stores_nothing(b);
}

void test_x2816c_power_up_times(void) {
    Bench b(x2816c());
    xicor2816_power_up_then_read(b);
    ASSERT_RULE(b.c, "tPUR", "X2816C.pdf p.2");
    b.byte(0x0040, 0x12);
    ASSERT_RULE(b.c, "tPUW", "X2816C.pdf p.2");
    xicor2816_early_write_stores_nothing(b);
}

/* p.2: any pin 7 V max. */
void test_x2816b_allows_no_high_voltage(void) {
    Eeprom28 c(x2816b());
    TEST_ASSERT_EQUAL_HEX8(0, c.high_voltage_pins());
}

void test_x2816c_allows_no_high_voltage(void) {
    Eeprom28 c(x2816c());
    TEST_ASSERT_EQUAL_HEX8(0, c.high_voltage_pins());
}

/* X2816B.pdf p.2, X2816C.pdf p.3 Mode Selection: every row. */
void test_x2816b_truth_table(void) {
    check_28c_truth(x2816b());
}

void test_x2816c_truth_table(void) {
    check_28c_truth(x2816c());
}

/* --------------------------------------------- X28C64, X28256, X28C010 */

/* p.7 Page Write Operation: 64 bytes with the same A6 and up, each /WE fall
 * within 100 us of the preceding one. DATA polling and the toggle bit. */
static void xicor_page_write(const Eeprom28Spec& spec, uint32_t base, uint32_t count) {
    Bench b(spec);
    for (uint32_t i = 0; i < count; i++) {
        b.byte(base + i, (uint8_t)(0x80 | i));
    }
    b.d.wait(b.s.t_blc_us + 1);
    const uint32_t last = base + count - 1;
    const uint8_t want = (uint8_t)(0x80 | (count - 1));
    TEST_ASSERT_EQUAL_HEX8((uint8_t)(~want & 0x80), b.read(last) & 0x80);
    TEST_ASSERT_NOT_EQUAL(b.read(last) & 0x40, b.read(last) & 0x40);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    TEST_ASSERT_EQUAL_HEX8(want, b.read(last));
    ASSERT_CLEAN(b.c);
}

void test_x28c64_page_write(void) {
    xicor_page_write(x28c64(), 0x0040, 64);
}

void test_x28256_page_write(void) {
    xicor_page_write(x28256(), 0x7FC0, 64);
}

/* X28C010.pdf p.4: 256 bytes with the same A8-A16. */
void test_x28c010_page_write(void) {
    xicor_page_write(x28c010(), 0x1FF00, 256);
}

/* A byte that leaves the page of the load. */
static void xicor_byte_leaves_the_page(const Eeprom28Spec& spec) {
    Bench b(spec);
    b.byte(0x0000, 0x01);
    b.byte((uint32_t)spec.page_size, 0x02);
    ASSERT_ONLY_RULE(b.c, "page_leave", "X28C010.pdf p.4");
}

void test_x28c010_byte_leaves_the_page(void) {
    xicor_byte_leaves_the_page(x28c010());
}

/* p.4 tWC: 10 ms max. */
static void xicor_write_cycle_is_10_ms(const Eeprom28Spec& spec) {
    Bench b(spec);
    b.byte(0x0040, 0x80);
    b.d.wait(b.s.t_blc_us + 9990);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle is still running at 9990 us after tBLC");
    b.d.wait(10);
    TEST_ASSERT_TRUE_MESSAGE(b.c.idle(b.d.t), "the cycle is over at tWC = 10 ms");
    TEST_ASSERT_EQUAL_HEX8(0x80, b.c.mem[0x0040]);
    ASSERT_CLEAN(b.c);
}

void test_x28c64_write_cycle_is_10_ms(void) {
    xicor_write_cycle_is_10_ms(x28c64());
}

void test_x28256_write_cycle_is_10_ms(void) {
    xicor_write_cycle_is_10_ms(x28256());
}

/* tBLC min: X28C64 1 us, X28256 2 us (p.4). /CE falls 1 us apart. */
void test_x28256_bytes_closer_than_t_blc_min(void) {
    Bench b(x28256());
    b.d.write(0x0000, 0x01);
    b.d.write(0x0001, 0x02);
    ASSERT_ONLY_RULE(b.c, "t_blc_min", "X28256.pdf p.4 tBLC");
}

void test_x28c64_bytes_1_us_apart(void) {
    Bench b(x28c64());
    b.d.write(0x0000, 0x01);
    b.d.write(0x0001, 0x02);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x02, b.c.mem[0x0001]);
    ASSERT_CLEAN(b.c);
}

/* p.7: with SDP on, an illegal write: "DATA Polling will not operate". The
 * part is idle and stores nothing. */
static void xicor_protected_write_gives_no_cycle(const Eeprom28Spec& spec) {
    Bench b(spec);
    b.c.sdp_enabled = true;
    b.byte(0x0100, 0x55);
    b.d.wait(b.s.t_blc_us + 1);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.read(0x0100), "no complement on I/O7");
    TEST_ASSERT_EQUAL_UINT32(0, b.c.write_cycles);
    b.sdp_enable_code();
    b.byte(0x0100, 0x55);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x55, b.c.mem[0x0100]);
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    ASSERT_CLEAN(b.c);
}

void test_x28c64_protected_write_gives_no_cycle(void) {
    xicor_protected_write_gives_no_cycle(x28c64());
}

void test_x28256_protected_write_gives_no_cycle(void) {
    xicor_protected_write_gives_no_cycle(x28256());
}

void test_x28c010_protected_write_gives_no_cycle(void) {
    xicor_protected_write_gives_no_cycle(x28c010());
}

/* X28C010.pdf p.7: "The state of A15 and A16 while executing the algorithm
 * is don't care." */
void test_x28c010_sdp_ignores_a15_a16(void) {
    Bench b(x28c010());
    b.byte(0x1D555, 0xAA);
    b.byte(0x0AAAA, 0x55);
    b.byte(0x15555, 0xA0);
    b.byte(0x00100, 0x10);
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    TEST_ASSERT_EQUAL_HEX8(0x10, b.c.mem[0x00100]);
    ASSERT_CLEAN(b.c);
}

/* X28C64.pdf p.4, p.11: tWPH2 (1 us) after the A0 byte before the first
 * data byte. */
void test_x28c64_sdp_data_byte_before_t_wph2(void) {
    Bench b(x28c64());
    b.byte(0x1555, 0xAA);
    b.byte(0x0AAA, 0x55);
    b.d.write(0x1555, 0xA0);
    b.d.write(0x0100, 0x10);
    ASSERT_ONLY_RULE(b.c, "t_wph2", "Memory_Datasheets/48/X28C64.pdf p.4");
}

void test_x28c64_data_valid_too_late(void) {
    data_late(x28c64(), "Memory_Datasheets/48/X28C64.pdf p.4");
}

void test_x28256_data_valid_too_late(void) {
    data_late(x28256(), "Memory_Datasheets/48/X28256.pdf p.4");
}

void test_x28c010_data_valid_too_late(void) {
    data_late(x28c010(), "Memory_Datasheets/48/X28C010.pdf p.12");
}

/* tDW 10 us: a write 9 us after the read that found the end of the cycle. */
static void xicor_write_9_us_after_the_poll(Bench& b) {
    b.byte(0x0000, 0x01);
    b.wait_cycle();
    b.read(0x0000);
    b.d.wait(9);
    b.byte(0x0001, 0x02);
}

void test_x28c64_write_sooner_than_t_dw(void) {
    Bench b(x28c64());
    xicor_write_9_us_after_the_poll(b);
    ASSERT_ONLY_RULE(b.c, "t_dw", "Memory_Datasheets/48/X28C64.pdf p.4");
}

void test_x28256_write_sooner_than_t_dw(void) {
    Bench b(x28256());
    xicor_write_9_us_after_the_poll(b);
    ASSERT_ONLY_RULE(b.c, "t_dw", "Memory_Datasheets/48/X28256.pdf p.4");
}

void test_x28c010_write_sooner_than_t_dw(void) {
    Bench b(x28c010());
    xicor_write_9_us_after_the_poll(b);
    ASSERT_ONLY_RULE(b.c, "t_dw", "Memory_Datasheets/48/X28C010.pdf p.12");
}

/* tPUR 100 us, tPUW 5 ms. A write before tPUW starts no cycle. */
void test_x28c64_power_up_times(void) {
    Bench b(x28c64());
    xicor2816_power_up_then_read(b);
    ASSERT_RULE(b.c, "tPUR", "X28C64.pdf p.2");
    b.byte(0x0040, 0x12);
    ASSERT_RULE(b.c, "tPUW", "X28C64.pdf p.2");
    xicor2816_early_write_stores_nothing(b);
}

void test_x28256_power_up_times(void) {
    Bench b(x28256());
    xicor2816_power_up_then_read(b);
    ASSERT_RULE(b.c, "tPUR", "X28256.pdf p.2");
    b.byte(0x0040, 0x12);
    ASSERT_RULE(b.c, "tPUW", "X28256.pdf p.2");
    xicor2816_early_write_stores_nothing(b);
}

void test_x28c010_power_up_times(void) {
    Bench b(x28c010());
    xicor2816_power_up_then_read(b);
    ASSERT_RULE(b.c, "tPUR", "X28C010.pdf p.10");
    b.byte(0x0040, 0x12);
    ASSERT_RULE(b.c, "tPUW", "X28C010.pdf p.10");
    xicor2816_early_write_stores_nothing(b);
}

/* X28C64.pdf p.2, X28256.pdf p.2, X28C010.pdf p.10: any pin 7 V max. */
void test_x28c64_allows_no_high_voltage(void) {
    Eeprom28 c(x28c64());
    TEST_ASSERT_EQUAL_HEX8(0, c.high_voltage_pins());
}

void test_x28256_allows_no_high_voltage(void) {
    Eeprom28 c(x28256());
    TEST_ASSERT_EQUAL_HEX8(0, c.high_voltage_pins());
}

void test_x28c010_allows_no_high_voltage(void) {
    Eeprom28 c(x28c010());
    TEST_ASSERT_EQUAL_HEX8(0, c.high_voltage_pins());
}

/* X28C64.pdf p.3, X28256.pdf p.2, X28C010.pdf p.11 Mode Selection: every row. */
void test_x28c64_truth_table(void) {
    check_28c_truth(x28c64());
}

void test_x28256_truth_table(void) {
    check_28c_truth(x28256());
}

void test_x28c010_truth_table(void) {
    check_28c_truth(x28c010());
}

/* ------------------------------------------- 1990 Atmel Data Book parts */

/* Memory_Datasheets/48/AT28HC64.pdf, AT28PC64.pdf p.2: 1 to 32 bytes with the
 * same A5-A12, each byte within 150 us of the first byte; p.6 tWC 2 ms max. */
static void atmel_page32_write(const Eeprom28Spec& spec) {
    Bench b(spec);
    for (uint32_t i = 0; i < 32; i++) {
        b.byte(0x0040 + i, (uint8_t)(0x80 | i));
    }
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x005F) & 0x80); /* ~9Fh on I/O7 */
    b.wait_cycle();
    for (uint32_t i = 0; i < 32; i++) {
        TEST_ASSERT_EQUAL_HEX8((uint8_t)(0x80 | i), b.c.mem[0x0040 + i]);
    }
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

void test_at28hc64_page_write(void) {
    atmel_page32_write(at28hc64());
}

void test_at28pc64_page_write(void) {
    atmel_page32_write(at28pc64());
}

/* p.6: the load ends 150 us after the first byte; the write cycle is 2 ms. */
static void atmel_page32_cycle_is_2_ms(const Eeprom28Spec& spec) {
    Bench b(spec);
    b.byte(0x0040, 0x80);
    b.d.wait(b.s.t_blc_us + 1990);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle is still running at 1990 us after the load");
    b.d.wait(10);
    TEST_ASSERT_TRUE_MESSAGE(b.c.idle(b.d.t), "the cycle is over at tWC = 2 ms");
    TEST_ASSERT_EQUAL_HEX8(0x80, b.c.mem[0x0040]);
    ASSERT_CLEAN(b.c);
}

void test_at28hc64_write_cycle_is_2_ms(void) {
    atmel_page32_cycle_is_2_ms(at28hc64());
}

void test_at28pc64_write_cycle_is_2_ms(void) {
    atmel_page32_cycle_is_2_ms(at28pc64());
}

/* p.2: each byte within 150 us of the first byte. A byte 100 us after the
 * one before it, but 200 us after the first, comes in the write cycle. */
void test_at28hc64_byte_later_than_150_us_after_the_first(void) {
    Bench b(at28hc64());
    b.byte(0x0040, 0x01);
    b.d.wait(100);
    b.byte(0x0041, 0x02);
    b.d.wait(100);
    b.byte(0x0042, 0x03);
    ASSERT_ONLY_RULE(b.c, "t_wc_write", "Memory_Datasheets/48/AT28HC64.pdf p.2");
}

/* p.2 Device Identification: 1FE0H-1FFFH with A9 at 12 V. */
void test_at28hc64_identification_bytes(void) {
    Bench b(at28hc64());
    b.d.a9(VPE);
    b.byte(0x1FE0, 0x42);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x42, b.c.id_mem[0]);
    TEST_ASSERT_EQUAL_HEX8(0x42, b.read(0x1FE0));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1FE0]);
    ASSERT_CLEAN(b.c);
}

/* p.2 Chip Clear, p.6: /OE at 12 V, /WE low 10 ms, tS = tH = 1 us. */
void test_at28pc64_chip_clear_with_oe_at_vh(void) {
    Bench b(at28pc64());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.hv_erase(VPE, 1, 10000, 1);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.hv_erases);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1FFF]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/AT28HC16.pdf p.2, p.5: byte write, tWC 1 ms; the 16
 * identification bytes at 7F0H-7FFH with A9 at 12 V. */
void test_at28hc16_byte_write(void) {
    Bench b(at28hc16());
    b.byte(0x07EF, 0x5A);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x07EF) & 0x80); /* ~5Ah on I/O7 */
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x07EF));
    b.d.a9(VPE);
    b.byte(0x07FF, 0x42);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x42, b.c.id_mem[15]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x07FF]);
    ASSERT_CLEAN(b.c);
}

/* p.5 tWP 100-1000 ns: a /WE pulse of 2 us. */
void test_at28hc16_write_pulse_longer_than_t_wp_max(void) {
    Bench b(at28hc16());
    b.we_byte(0x0000, 0x01, 2);
    ASSERT_ONLY_RULE(b.c, "t_wp_max", "Memory_Datasheets/48/AT28HC16.pdf p.5");
}

/* Memory_Datasheets/48/AT28HC256L.pdf p.6: chip erase with /OE at 12 V,
 * tS = tH = 5 us, tW 10 ms. */
void test_at28hc256l_chip_erase_with_oe_at_vh(void) {
    Bench b(at28hc256l());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.hv_erase(VPE, 5, 10000, 5);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.hv_erases);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x7FFF]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/AT28MC010.pdf p.2, p.6: 1 to 64 bytes with the same
 * A6-A16, then one write cycle. */
void test_at28mc010_page_write(void) {
    Bench b(at28mc010());
    for (uint32_t i = 0; i < 64; i++) {
        b.byte(0x1FFC0 + i, (uint8_t)i);
    }
    b.wait_cycle();
    for (uint32_t i = 0; i < 64; i++) {
        TEST_ASSERT_EQUAL_HEX8((uint8_t)i, b.c.mem[0x1FFC0 + i]);
    }
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* p.7 notes 1, 5, 6: the code on A14-A0; A15-A16 select the quadrant, and
 * each quadrant has its own protection. */
void test_at28mc010_sdp_for_each_quadrant(void) {
    Bench b(at28mc010());
    TEST_ASSERT_EQUAL_UINT(4, b.c.sdp_enabled.size());
    b.byte(0x10000 + 0x5555, 0xAA);
    b.byte(0x10000 + 0x2AAA, 0x55);
    b.byte(0x10000 + 0x5555, 0xA0);
    b.byte(0x10100, 0x10);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x10, b.c.mem[0x10100]);
    for (size_t q = 0; q < 4; q++) {
        TEST_ASSERT_EQUAL(q == 2, b.c.sdp_enabled.at(q));
    }
    ASSERT_CLEAN(b.c);
}

/* p.3: no identification bytes and no chip erase. */
void test_at28mc010_allows_no_high_voltage(void) {
    Eeprom28 c(at28mc010());
    TEST_ASSERT_EQUAL_HEX8(0, c.high_voltage_pins());
}

/* p.2 Operating Modes of each part: every row. */
void test_at28hc64_truth_table(void) {
    check_28c_truth(at28hc64());
}

void test_at28pc64_truth_table(void) {
    check_28c_truth(at28pc64());
}

void test_at28hc16_truth_table(void) {
    check_28c_truth(at28hc16());
}

void test_at28hc256l_truth_table(void) {
    check_28c_truth(at28hc256l());
}

void test_at28mc010_truth_table(void) {
    check_28c_truth(at28mc010());
}

/* -------------------------------------------------------- Catalyst 1992-2004 */

/* Memory_Datasheets/48/CAT28C16A.pdf p.5, p.7: byte write, tWC 10 ms max
 * (28C16A-20); DATA polling on I/O7. */
void test_cat28c16a_byte_write(void) {
    Bench b(cat28c16a());
    b.byte(0x07FF, 0x5A);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x07FF) & 0x80); /* I/O7 of 5Ah, inverted */
    b.d.wait(9000);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle is still running 9 ms after the write");
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x07FF));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* p.2: no identification bytes and no chip erase. */
void test_cat28c16a_allows_no_high_voltage(void) {
    Eeprom28 c(cat28c16a());
    TEST_ASSERT_EQUAL_HEX8(0, c.high_voltage_pins());
}

/* Memory_Datasheets/48/CAT28C17A.pdf p.2, p.6: RDY/BUSY (pin 1, bus line 15)
 * is low for the internal cycle, then released. The shield holds line 15
 * low. */
void test_cat28c17a_byte_write_and_rdy_busy(void) {
    Bench b(cat28c17a());
    b.d.lines(0);
    b.byte(0x0400, 0x11);
    TEST_ASSERT_TRUE(b.c.busy(b.d.t));
    b.wait_cycle();
    TEST_ASSERT_FALSE(b.c.busy(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x11, b.read(0x0400));
    ASSERT_CLEAN(b.c);
}

void test_cat28c17a_allows_no_high_voltage(void) {
    Eeprom28 c(cat28c17a());
    TEST_ASSERT_EQUAL_HEX8(0, c.high_voltage_pins());
}

/* Memory_Datasheets/48/CAT28C64A.pdf p.7: 1 to 32 bytes, the page (A5-A12)
 * from the last fall of /WE, each load within tBLC MIN (10 us) of the
 * preceding /WE rise. */
void test_cat28c64a_page_write(void) {
    Bench b(cat28c64a());
    b.byte(0x0001, 0x11);
    for (uint32_t i = 2; i < 32; i++) {
        b.byte(0x1FE0 + i, (uint8_t)i);
    }
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x11, b.c.mem[0x1FE1]);
    TEST_ASSERT_EQUAL_HEX8(0x1F, b.c.mem[0x1FFF]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0001]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* p.5, p.7 tBLC MIN 10 us: a byte 20 us after the /WE rise comes after the
 * load can end. */
void test_cat28c64a_byte_later_than_t_blc_min(void) {
    Bench b(cat28c64a());
    b.byte(0x0000, 0x01);
    b.d.wait(20);
    b.byte(0x0001, 0x02);
    ASSERT_ONLY_RULE(b.c, "t_wc_write", "CAT28C64A.pdf p.5");
}

void test_cat28c64a_allows_no_high_voltage(void) {
    Eeprom28 c(cat28c64a());
    TEST_ASSERT_EQUAL_HEX8(0, c.high_voltage_pins());
}

/* Memory_Datasheets/48/CAT28C65A.pdf p.2, p.8: RDY/BUSY on pin 1 is low for
 * the internal cycle of a page write. */
void test_cat28c65_page_write_and_rdy_busy(void) {
    Bench b(cat28c65());
    b.d.lines(0);
    for (uint32_t i = 0; i < 32; i++) {
        b.byte(0x0020 + i, (uint8_t)i);
    }
    b.d.wait(b.s.t_blc_us + 1);
    TEST_ASSERT_TRUE(b.c.busy(b.d.t));
    b.wait_cycle();
    TEST_ASSERT_FALSE(b.c.busy(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x1F, b.read(0x003F));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/CAT28C257.pdf and CAT28C010.pdf p.7: 1 to 128 bytes,
 * one write cycle. */
static void check_cat_page128(const Eeprom28Spec& s, uint32_t base) {
    Bench b(s);
    for (uint32_t i = 0; i < 128; i++) {
        b.byte(base + i, (uint8_t)i);
    }
    b.wait_cycle();
    for (uint32_t i = 0; i < 128; i++) {
        TEST_ASSERT_EQUAL_HEX8((uint8_t)i, b.c.mem[base + i]);
    }
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

void test_cat28c257_page_write_of_128_bytes(void) {
    check_cat_page128(cat28c257(), 0x7F80);
}

void test_cat28c010_page_write_of_128_bytes(void) {
    check_cat_page128(cat28c010(), 0x1FF80);
}

/* p.5 tWC 5 ms max. */
void test_cat28c257_write_cycle_is_5_ms(void) {
    Bench b(cat28c257());
    b.byte(0x0000, 0x01);
    b.d.wait(b.s.t_blc_us + 4900);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle is still running at 4900 us after tBLC");
    b.d.wait(100);
    TEST_ASSERT_TRUE_MESSAGE(b.c.idle(b.d.t), "the cycle is over at tWC = 5 ms");
    ASSERT_CLEAN(b.c);
}

/* p.9: SDP ships disabled; AA/55/A0 enables it at the end of the write. */
void test_cat28c010_sdp_enable(void) {
    Bench b(cat28c010());
    TEST_ASSERT_FALSE(b.c.sdp_enabled);
    b.sdp_enable_code();
    b.byte(0x00100, 0x10);
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    TEST_ASSERT_EQUAL_HEX8(0x10, b.c.mem[0x00100]);
    ASSERT_CLEAN(b.c);
}

/* CAT28C257.pdf, CAT28C010.pdf p.3: no identification bytes, no chip erase. */
void test_cat28c257_allows_no_high_voltage(void) {
    Eeprom28 c(cat28c257());
    TEST_ASSERT_EQUAL_HEX8(0, c.high_voltage_pins());
}

void test_cat28c010_allows_no_high_voltage(void) {
    Eeprom28 c(cat28c010());
    TEST_ASSERT_EQUAL_HEX8(0, c.high_voltage_pins());
}

/* Mode Selection of each part: every row. */
void test_cat28c16a_truth_table(void) {
    check_28c_truth(cat28c16a());
}

void test_cat28c17a_truth_table(void) {
    check_28c_truth(cat28c17a());
}

void test_cat28c64a_truth_table(void) {
    check_28c_truth(cat28c64a());
}

void test_cat28c65_truth_table(void) {
    check_28c_truth(cat28c65());
}

void test_cat28c257_truth_table(void) {
    check_28c_truth(cat28c257());
}

void test_cat28c010_truth_table(void) {
    check_28c_truth(cat28c010());
}

/* ------------------------------------------------------------- ST M28 */

/* Memory_Datasheets/48/M28C64.pdf p.5: 1 to 64 bytes with A12-A6 the same,
 * one write cycle. The cycle starts tWLQ5H after the last /WE fall. */
void test_m28c64_page_write(void) {
    Bench b(m28c64());
    for (uint32_t i = 0; i < 64; i++) {
        b.byte(0x1FC0 + i, (uint8_t)i);
    }
    b.wait_cycle();
    for (uint32_t i = 0; i < 64; i++) {
        TEST_ASSERT_EQUAL_HEX8((uint8_t)i, b.c.mem[0x1FC0 + i]);
    }
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* p.5: a byte with another page address stops the Page Write: the part
 * writes nothing. */
void test_m28c64_page_leave_writes_nothing(void) {
    Bench b(m28c64());
    b.byte(0x0000, 0x01);
    b.byte(0x0040, 0x02);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0040]);
    TEST_ASSERT_EQUAL_UINT32(0, b.c.write_cycles);
    ASSERT_ONLY_RULE(b.c, "page_leave", "p.5");
}

/* p.11 Table 10A: tWC 1 ms max on the M28C64-A. */
void test_m28c64a_write_cycle_is_1_ms(void) {
    Bench b(m28c64a());
    b.byte(0x0000, 0x01);
    b.d.wait(b.s.t_blc_us + 900);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle is still running at 900 us after tBLC");
    b.d.wait(100);
    TEST_ASSERT_TRUE_MESSAGE(b.c.idle(b.d.t), "the cycle is over at tWC = 1 ms");
    TEST_ASSERT_EQUAL_HEX8(0x01, b.c.mem[0x0000]);
    ASSERT_CLEAN(b.c);
}

/* p.6 Figure 6, p.7: DQ7 DATA polling, DQ6 the toggle bit, DQ5 low while the
 * page load timer runs and high during the cycle, DQ4-DQ0 high impedance. */
void test_m28c64_status_bits(void) {
    Bench b(m28c64());
    b.byte(0x0100, 0x00);
    const uint8_t load = b.read(0x0100);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x9F, load & 0xBF, "load: DQ7 complemented, DQ5 low, DQ4-DQ0 float");
    b.d.wait(b.s.t_blc_us + 1);
    const uint8_t first = b.read(0x0100);
    const uint8_t second = b.read(0x0100);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xBF, first & 0xBF, "cycle: DQ7 complemented, DQ5 high, DQ4-DQ0 float");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x40, (first ^ second) & 0x40, "DQ6 toggles");
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x0100));
    ASSERT_CLEAN(b.c);
}

/* p.5 Figure 4: SDP ships off; AA/55/A0 at 1555h/0AAAh/1555h turns it on
 * with the write that follows. */
void test_m28c64_sdp_enable(void) {
    Bench b(m28c64());
    TEST_ASSERT_FALSE(b.c.sdp_enabled.any());
    b.byte(0x1555, 0xAA);
    b.byte(0x0AAA, 0x55);
    b.byte(0x1555, 0xA0);
    b.byte(0x0100, 0x10);
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled.any());
    TEST_ASSERT_EQUAL_HEX8(0x10, b.c.mem[0x0100]);
    ASSERT_CLEAN(b.c);
}

/* The M28C64 chip erase (p.6, p.7 Figure 7, Table 5): /CE low, /OE at
 * VCC + 7 V, /WE low for tWLWH2 (10 ms), /OE low tGLWH (1 us) before /WE
 * rises. */
static void m28c64_chip_erase(Bench& b, bool oe_low_first) {
    b.d.ce(true);
    b.d.oe_hv(VPE);
    b.d.wait(1);
    b.d.we(true);
    b.d.wait(10000);
    if (oe_low_first) {
        b.d.oe(true);
        b.d.oe_hv(LOGIC_LOW);
        b.d.wait(1);
        b.d.we(false);
        b.d.oe(false);
    } else {
        b.d.we(false);
        b.d.wait(1);
        b.d.oe_hv(LOGIC_LOW);
    }
    b.d.ce(false);
}

void test_m28c64_chip_erase_with_oe_at_vh(void) {
    Bench b(m28c64());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    m28c64_chip_erase(b, true);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1FFF]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.hv_erases);
    ASSERT_CLEAN(b.c);
}

/* Table 5 tGLWH: /OE at VH until /WE rises breaks it. */
void test_m28c64_chip_erase_oe_low_before_we_rises(void) {
    Bench b(m28c64());
    m28c64_chip_erase(b, false);
    ASSERT_RULE(b.c, "erase_th", "p.7");
}

/* M28C64.pdf p.6: no chip erase on the M28C64-A. M28256.pdf and M28010.pdf
 * p.4 Table 3: no high-voltage mode. */
void test_m28c64a_m28256_m28010_allow_no_high_voltage(void) {
    TEST_ASSERT_EQUAL_HEX8(0, Eeprom28(m28c64a()).high_voltage_pins());
    TEST_ASSERT_EQUAL_HEX8(0, Eeprom28(m28256()).high_voltage_pins());
    TEST_ASSERT_EQUAL_HEX8(0, Eeprom28(m28010()).high_voltage_pins());
}

/* Memory_Datasheets/48/M28256.pdf p.5: 1 to 64 bytes with A14-A6 the same,
 * one write cycle of tWHRH (5 ms max, p.10 Table 12). */
void test_m28256_page_write(void) {
    Bench b(m28256());
    for (uint32_t i = 0; i < 64; i++) {
        b.byte(0x7FC0 + i, (uint8_t)(0x40 + i));
    }
    b.d.wait(b.s.t_blc_us + 4900);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle is still running at 4900 us after tWHWH");
    b.d.wait(100);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    for (uint32_t i = 0; i < 64; i++) {
        TEST_ASSERT_EQUAL_HEX8((uint8_t)(0x40 + i), b.c.mem[0x7FC0 + i]);
    }
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/M28010.pdf p.5: 1 to 128 bytes with A16-A7 the same,
 * one write cycle. */
void test_m28010_page_write(void) {
    Bench b(m28010());
    for (uint32_t i = 0; i < 128; i++) {
        b.byte(0x1FF80 + i, (uint8_t)i);
    }
    b.wait_cycle();
    for (uint32_t i = 0; i < 128; i++) {
        TEST_ASSERT_EQUAL_HEX8((uint8_t)i, b.c.mem[0x1FF80 + i]);
    }
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* p.5, p.8: a byte with another page address sets the Page Write Abort bit
 * (DQ1); the part writes nothing. */
void test_m28010_page_write_abort(void) {
    Bench b(m28010());
    b.byte(0x0000, 0x01);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.read(0x0000) & 0x22, "load: DQ5 and DQ1 low");
    b.byte(0x0080, 0x02);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x02, b.read(0x0080) & 0x02, "DQ1 (PWA) high");
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0080]);
    TEST_ASSERT_EQUAL_UINT32(0, b.c.write_cycles);
    ASSERT_ONLY_RULE(b.c, "page_leave", "p.5");
}

/* p.7 Figure 8: AA/55/20 at 5555h/2AAAh/5555h, then a read gives the SDP
 * state on DQ0. The next write ends it and is not stored. */
void test_m28010_sdp_status_read(void) {
    Bench b(m28010());
    b.c.mem[0x0100] = 0x00;
    b.byte(0x5555, 0xAA);
    b.byte(0x2AAA, 0x55);
    b.byte(0x5555, 0x20);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.read(0x0100) & 0x01, "SDP off");
    b.byte(0x0100, 0x33);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x0100));
    b.sdp_enable_code();
    b.byte(0x0200, 0x10);
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled.any());
    b.byte(0x5555, 0xAA);
    b.byte(0x2AAA, 0x55);
    b.byte(0x5555, 0x20);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, b.read(0x0100) & 0x01, "SDP on");
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* p.6-7 Figure 6: AA/55/80/AA/55/10 sets the whole array to FFh. */
void test_m28010_software_chip_erase(void) {
    Bench b(m28010());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.erase_code();
    b.d.wait(b.s.t_ec_us + 1);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x00000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1FFFF]);
    ASSERT_CLEAN(b.c);
}

void test_m28c64_truth_table(void) {
    check_28c_truth(m28c64());
}

void test_m28c64a_truth_table(void) {
    check_28c_truth(m28c64a());
}

void test_m28256_truth_table(void) {
    check_28c_truth(m28256());
}

void test_m28010_truth_table(void) {
    check_28c_truth(m28010());
}

/* ------------------------------------------------------------ Samsung KM28C */

/* Memory_Datasheets/48/KM28C64.pdf p.7: "The page address for the write is
 * the "X" address (A5-A12) latched on the last WE." A0-A4 of each byte select
 * the byte. */
void test_km28c64_page_address_from_the_last_byte(void) {
    Bench b(km28c64());
    b.byte(0x0001, 0x11);
    b.byte(0x0022, 0x22);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x11, b.c.mem[0x0021]);
    TEST_ASSERT_EQUAL_HEX8(0x22, b.c.mem[0x0022]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0001]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* p.4, p.7: t_BLC 30 us max, reset at the /WE fall and started at the /WE
 * rise. A gap above 30 us ends the load and starts the write cycle. */
void test_km28c64_t_blc_is_30_us(void) {
    Bench b(km28c64());
    b.byte(0x0000, 0x01);
    b.d.wait(25);
    b.byte(0x0001, 0x02);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    b.byte(0x0040, 0x03);
    b.d.wait(31);
    TEST_ASSERT_TRUE(b.c.busy(b.d.t));
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(2, b.c.write_cycles);
    TEST_ASSERT_EQUAL_HEX8(0x03, b.c.mem[0x0040]);
    ASSERT_CLEAN(b.c);
}

/* p.7 DATA Polling, p.6 note 1: during the write I/O8 gives the complement
 * of the last byte and I/O1-I/O7 are high impedance. No toggle bit. */
void test_km28c64_status_bits(void) {
    Bench b(km28c64());
    b.byte(0x0100, 0x00);
    b.d.wait(b.s.t_blc_us + 1);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x0100));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x0100));
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x0100));
    ASSERT_CLEAN(b.c);
}

/* The KM28C64 has no software data protection: the bytes of an SDP
 * sequence are data. p.7: they go to the page of the last byte. */
void test_km28c64_sdp_bytes_are_data(void) {
    Bench b(km28c64());
    b.sdp_enable_code();
    b.wait_cycle();
    TEST_ASSERT_FALSE(b.c.sdp_enabled.any());
    TEST_ASSERT_EQUAL_HEX8(0x55, b.c.mem[0x154A]);
    TEST_ASSERT_EQUAL_HEX8(0xA0, b.c.mem[0x1555]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/48/KM28C64A.pdf p.8: 1 to 64 bytes, the page address
 * A6-A12, one write cycle. */
void test_km28c64a_page_write(void) {
    Bench b(km28c64a());
    for (uint32_t i = 0; i < 64; i++) {
        b.byte(0x1FC0 + i, (uint8_t)i);
    }
    b.wait_cycle();
    for (uint32_t i = 0; i < 64; i++) {
        TEST_ASSERT_EQUAL_HEX8((uint8_t)i, b.c.mem[0x1FC0 + i]);
    }
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* p.9: DATA polling on I/O7, the toggle bit on I/O6. */
void test_km28c64a_status_bits(void) {
    Bench b(km28c64a());
    b.byte(0x0100, 0x00);
    b.d.wait(b.s.t_blc_us + 1);
    const uint8_t first = b.read(0x0100);
    const uint8_t second = b.read(0x0100);
    TEST_ASSERT_EQUAL_HEX8(0x80, first & 0x80);
    TEST_ASSERT_EQUAL_HEX8(0x40, (first ^ second) & 0x40);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x0100));
    ASSERT_CLEAN(b.c);
}

/* p.8, p.10: AA/55/A0 at 1555H/0AAAH/1555H turns SDP on with the write that
 * follows. */
void test_km28c64a_sdp_enable(void) {
    Bench b(km28c64a());
    TEST_ASSERT_FALSE(b.c.sdp_enabled.any());
    b.byte(0x1555, 0xAA);
    b.byte(0x0AAA, 0x55);
    b.byte(0x1555, 0xA0);
    b.byte(0x0100, 0x10);
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled.any());
    TEST_ASSERT_EQUAL_HEX8(0x10, b.c.mem[0x0100]);
    ASSERT_CLEAN(b.c);
}

/* p.1, p.9: the KM28C65A RDY/BUSY on pin 1 is low while the cycle runs. */
void test_km28c65a_rdy_busy(void) {
    Bench b(km28c65a());
    b.byte(0x0234, 0x5A);
    b.d.wait(b.s.t_blc_us + 1);
    TEST_ASSERT_TRUE(b.c.busy(b.d.t));
    b.wait_cycle();
    TEST_ASSERT_FALSE(b.c.busy(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x0234));
    ASSERT_CLEAN(b.c);
}

/* KM28C64.pdf, KM28C64A.pdf: no identification bytes and no chip erase. */
void test_km28c_allow_no_high_voltage(void) {
    TEST_ASSERT_EQUAL_HEX8(0, Eeprom28(km28c64()).high_voltage_pins());
    TEST_ASSERT_EQUAL_HEX8(0, Eeprom28(km28c64a()).high_voltage_pins());
    TEST_ASSERT_EQUAL_HEX8(0, Eeprom28(km28c65a()).high_voltage_pins());
}

void test_km28c64_truth_table(void) {
    check_28c_truth(km28c64());
}

void test_km28c64a_truth_table(void) {
    check_28c_truth(km28c64a());
}

void test_km28c65a_truth_table(void) {
    check_28c_truth(km28c65a());
}

/* The NEC sheets give t_BLC 3 us min (fall to fall) and, on the UPD28C256,
 * tWPH 2 us min: a byte, then 2 us more. */
static void nec_byte(Bench& b, uint32_t a, uint8_t v) {
    b.byte(a, v);
    b.d.wait(2);
}

/* Memory_Datasheets/48/UPD28C64.pdf p.5, p.9: 1 to 32 bytes, the page
 * address A5-A12, one write cycle of tWC 10 ms (p.3). */
void test_upd28c64_page_write(void) {
    Bench b(upd28c64());
    for (uint32_t i = 0; i < 32; i++) {
        nec_byte(b, 0x1FE0 + i, (uint8_t)i);
    }
    b.d.wait(b.s.t_blc_us + 1);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x80, b.read(0x1FFF) & 0x80, "p.5: DATA polling inverts I/O7");
    b.d.wait(9990);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the cycle runs for tWC 10 ms");
    b.wait_cycle();
    for (uint32_t i = 0; i < 32; i++) {
        TEST_ASSERT_EQUAL_HEX8((uint8_t)i, b.c.mem[0x1FE0 + i]);
    }
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* p.4: t_BLC 3 us min. */
void test_upd28c64_byte_load_min_is_3_us(void) {
    Bench b(upd28c64());
    b.byte(0x0000, 0x01);
    b.byte(0x0001, 0x02);
    ASSERT_ONLY_RULE(b.c, "t_blc_min", "UPD28C64.pdf p.4");
}

/* p.9 note 4: the page address stays the same during the load. */
void test_upd28c64_page_leave(void) {
    Bench b(upd28c64());
    nec_byte(b, 0x001F, 0x01);
    nec_byte(b, 0x0020, 0x02);
    ASSERT_ONLY_RULE(b.c, "page_leave", "UPD28C64.pdf p.4");
}

/* p.5: DATA polling on I/O7. The sheet gives no toggle bit. */
void test_upd28c64_has_no_toggle_bit(void) {
    Bench b(upd28c64());
    nec_byte(b, 0x0100, 0x00);
    b.d.wait(b.s.t_blc_us + 1);
    const uint8_t first = b.read(0x0100);
    const uint8_t second = b.read(0x0100);
    TEST_ASSERT_EQUAL_HEX8(0x80, first & 0x80);
    TEST_ASSERT_EQUAL_HEX8(first, second);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x0100));
    ASSERT_CLEAN(b.c);
}

/* p.2 Truth Table, p.4, p.5: the chip erase with /OE at VIHH, /WE low
 * tWP 10 ms, /OE held tCH + 3 us = 8 us. */
void test_upd28c64_chip_erase_with_oe_at_vihh(void) {
    Bench b(upd28c64());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.hv_erase(VPE, 1, 10000, 8);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1FFF]);
    ASSERT_CLEAN(b.c);
}

void test_upd28c64_chip_erase_hold_is_8_us(void) {
    Bench b(upd28c64());
    b.hv_erase(VPE, 1, 10000, 7);
    ASSERT_ONLY_RULE(b.c, "erase_th", "UPD28C64.pdf p.4");
}

/* Memory_Datasheets/48/UPD28C256.pdf p.5, p.13: 1 to 64 bytes, the page
 * address A6-A14, one write cycle. */
void test_upd28c256_page_write(void) {
    Bench b(upd28c256());
    for (uint32_t i = 0; i < 64; i++) {
        nec_byte(b, 0x7FC0 + i, (uint8_t)i);
    }
    b.wait_cycle();
    for (uint32_t i = 0; i < 64; i++) {
        TEST_ASSERT_EQUAL_HEX8((uint8_t)i, b.c.mem[0x7FC0 + i]);
    }
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* p.3: tWPH 2 us min between the bytes of a load. */
void test_upd28c256_write_pulse_high_is_2_us(void) {
    Bench b(upd28c256());
    b.we_byte(0x0000, 0x01, 2);
    b.we_byte(0x0001, 0x02, 2);
    ASSERT_ONLY_RULE(b.c, "t_wph", "UPD28C256.pdf p.3");
}

/* p.5-6 Figure 2: DATA polling on I/O7, the toggle bit on I/O6. */
void test_upd28c256_status_bits(void) {
    Bench b(upd28c256());
    nec_byte(b, 0x0100, 0x00);
    b.d.wait(b.s.t_blc_us + 1);
    const uint8_t first = b.read(0x0100);
    const uint8_t second = b.read(0x0100);
    TEST_ASSERT_EQUAL_HEX8(0x80, first & 0x80);
    TEST_ASSERT_EQUAL_HEX8(0x40, (first ^ second) & 0x40);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x0100));
    ASSERT_CLEAN(b.c);
}

/* p.7 Table 1: AA/55/A0 at 5555H/2AAAH/5555H, then the page data. */
void test_upd28c256_sdp_enable(void) {
    Bench b(upd28c256());
    nec_byte(b, 0x5555, 0xAA);
    nec_byte(b, 0x2AAA, 0x55);
    nec_byte(b, 0x5555, 0xA0);
    nec_byte(b, 0x0100, 0x10);
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled.any());
    TEST_ASSERT_EQUAL_HEX8(0x10, b.c.mem[0x0100]);
    ASSERT_CLEAN(b.c);
}

static void upd28c256_erase_code(Bench& b) {
    nec_byte(b, 0x5555, 0xAA);
    nec_byte(b, 0x2AAA, 0x55);
    nec_byte(b, 0x5555, 0x80);
    nec_byte(b, 0x5555, 0xAA);
    nec_byte(b, 0x2AAA, 0x55);
    nec_byte(b, 0x5555, 0x10);
}

/* p.4, p.9 Table 3, Figure 5: the erase code, then a /WE pulse of tEWP
 * 10 ms; the erase ends tECH 20 us after the pulse. */
void test_upd28c256_software_chip_erase(void) {
    Bench b(upd28c256());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    upd28c256_erase_code(b);
    b.we_byte(0x5555, 0x10, 10000);
    b.d.wait(b.s.t_ec_us);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x7FFF]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.chip_erases);
    ASSERT_CLEAN(b.c);
}

/* The six-byte code alone erases nothing: the part waits for the tEWP pulse. */
void test_upd28c256_erase_code_without_the_pulse(void) {
    Bench b(upd28c256());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    upd28c256_erase_code(b);
    b.d.wait(20000);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x0000]);
    ASSERT_ONLY_RULE(b.c, "erase_pulse", "UPD28C256.pdf p.4");
}

void test_upd28c256_erase_pulse_is_10_ms(void) {
    Bench b(upd28c256());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    upd28c256_erase_code(b);
    b.we_byte(0x5555, 0x10, 9999);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x0000]);
    ASSERT_ONLY_RULE(b.c, "erase_pulse", "UPD28C256.pdf p.4");
}

/* UPD28C256.pdf p.2: no chip erase with a high voltage, and the silicon
 * signature has no access in the sheet. */
void test_upd28c256_allows_no_high_voltage(void) {
    TEST_ASSERT_EQUAL_HEX8(0, Eeprom28(upd28c256()).high_voltage_pins());
}

void test_upd28c64_truth_table(void) {
    check_28c_truth(upd28c64());
}

void test_upd28c256_truth_table(void) {
    check_28c_truth(upd28c256());
}

/* Memory_Datasheets/48/HN58C256A.pdf p.12, p.17: 1 to 64 bytes, the page
 * address A6-A14, one write cycle. */
void test_hn58c256a_page_write(void) {
    Bench b(hn58c256a());
    for (uint32_t i = 0; i < 64; i++) {
        b.byte(0x7FC0 + i, (uint8_t)i);
    }
    b.wait_cycle();
    for (uint32_t i = 0; i < 64; i++) {
        TEST_ASSERT_EQUAL_HEX8((uint8_t)i, b.c.mem[0x7FC0 + i]);
    }
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* p.12 note 1: the page address is latched at the first /WE fall. */
void test_hn58c256a_page_leave(void) {
    Bench b(hn58c256a());
    b.byte(0x003F, 0x01);
    b.byte(0x0040, 0x02);
    ASSERT_ONLY_RULE(b.c, "page_leave", "HN58C256A.pdf p.9");
}

/* p.9 tBLC 30 us max; p.17: each byte starts within 30 us of the preceding
 * /WE fall. A later byte is a write during the write cycle. */
void test_hn58c256a_t_blc_is_30_us(void) {
    Bench b(hn58c256a());
    b.byte(0x0000, 0x01);
    b.d.wait(25);
    b.byte(0x0001, 0x02);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
    b.byte(0x0040, 0x03);
    b.d.wait(30);
    TEST_ASSERT_TRUE(b.c.busy(b.d.t));
    b.byte(0x0041, 0x04);
    ASSERT_ONLY_RULE(b.c, "t_wc_write", "HN58C256A.pdf p.9");
}

/* p.14, p.15, p.17: DATA polling on I/O7, the toggle bit on I/O6. */
void test_hn58c256a_status_bits(void) {
    Bench b(hn58c256a());
    b.byte(0x0100, 0x00);
    b.d.wait(b.s.t_blc_us + 1);
    const uint8_t first = b.read(0x0100);
    const uint8_t second = b.read(0x0100);
    TEST_ASSERT_EQUAL_HEX8(0x80, first & 0x80);
    TEST_ASSERT_EQUAL_HEX8(0x40, (first ^ second) & 0x40);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x0100));
    ASSERT_CLEAN(b.c);
}

/* p.16, p.18: AA/55/A0 at 5555/2AAA/5555 turns SDP on with the write that
 * follows. p.19: the six-byte code turns it off and writes nothing. */
void test_hn58c256a_sdp_enable_and_disable(void) {
    Bench b(hn58c256a());
    TEST_ASSERT_FALSE(b.c.sdp_enabled.any());
    b.sdp_enable_code();
    b.byte(0x0100, 0x10);
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled.any());
    TEST_ASSERT_EQUAL_HEX8(0x10, b.c.mem[0x0100]);
    b.sdp_disable_code();
    b.wait_cycle();
    TEST_ASSERT_FALSE(b.c.sdp_enabled.any());
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x5555]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x2AAA]);
    ASSERT_CLEAN(b.c);
}

/* HN58C256A.pdf p.4, p.5: no identification bytes and no chip erase; VH is
 * the RES level of the HN58C257A. */
void test_hn58c256a_allows_no_high_voltage(void) {
    TEST_ASSERT_EQUAL_HEX8(0, Eeprom28(hn58c256a()).high_voltage_pins());
}

void test_hn58c256a_truth_table(void) {
    check_28c_truth(hn58c256a());
}

/* Memory_Datasheets/48/WME128K8.pdf p.7: 1 to 128 bytes, A0-A6 select the
 * byte, one write cycle. */
void test_wme128k8_page_write(void) {
    Bench b(wme128k8());
    for (uint32_t i = 0; i < 128; i++) {
        b.byte(0x1FF80 + i, (uint8_t)i);
    }
    b.wait_cycle();
    for (uint32_t i = 0; i < 128; i++) {
        TEST_ASSERT_EQUAL_HEX8((uint8_t)i, b.c.mem[0x1FF80 + i]);
    }
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
    b.byte(0x007F, 0x01);
    b.byte(0x0080, 0x02);
    ASSERT_ONLY_RULE(b.c, "page_leave", "WME128K8.pdf p.4");
}

/* p.4, p.7: each /WE fall restarts the 150 us timer; a byte after the time
 * out is a write during the write cycle. */
void test_wme128k8_t_blc_restarts_at_each_we_fall(void) {
    Bench b(wme128k8());
    b.byte(0x0000, 0x01);
    b.d.wait(140);
    b.byte(0x0001, 0x02);
    b.d.wait(140);
    b.byte(0x0002, 0x03);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
    b.byte(0x0080, 0x04);
    b.d.wait(150);
    TEST_ASSERT_TRUE(b.c.busy(b.d.t));
    b.byte(0x0081, 0x05);
    ASSERT_ONLY_RULE(b.c, "t_wc_write", "WME128K8.pdf p.4");
}

/* p.6: DATA polling on I/O7, the toggle bit on I/O6. */
void test_wme128k8_status_bits(void) {
    Bench b(wme128k8());
    b.byte(0x10000, 0x00);
    b.d.wait(b.s.t_blc_us + 1);
    const uint8_t first = b.read(0x10000);
    const uint8_t second = b.read(0x10000);
    TEST_ASSERT_EQUAL_HEX8(0x80, first & 0x80);
    TEST_ASSERT_EQUAL_HEX8(0x40, (first ^ second) & 0x40);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x10000));
    ASSERT_CLEAN(b.c);
}

/* p.8: AA/55/A0 at 5555/2AAA/5555 turns SDP on at the end of the write that
 * follows. p.9: the six-byte code turns it off. */
void test_wme128k8_sdp_enable(void) {
    Bench b(wme128k8());
    TEST_ASSERT_FALSE(b.c.sdp_enabled.any());
    b.sdp_enable_code();
    b.byte(0x18000, 0x10);
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled.any());
    TEST_ASSERT_EQUAL_HEX8(0x10, b.c.mem[0x18000]);
    b.sdp_disable_code();
    b.wait_cycle();
    TEST_ASSERT_FALSE(b.c.sdp_enabled.any());
    ASSERT_CLEAN(b.c);
}

/* p.9: with SDP on, a write without the code starts the write timers for
 * tWC and stores nothing. */
void test_wme128k8_protected_write(void) {
    Bench b(wme128k8());
    b.sdp_enable_code();
    b.byte(0x0000, 0x00);
    b.wait_cycle();
    b.byte(0x1FFFF, 0x12);
    b.d.wait(b.s.t_blc_us + 1);
    TEST_ASSERT_TRUE(b.c.busy(b.d.t));
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1FFFF]);
    ASSERT_CLEAN(b.c);
}

/* WME128K8.pdf p.2: no identification bytes and no chip erase. */
void test_wme128k8_allows_no_high_voltage(void) {
    TEST_ASSERT_EQUAL_HEX8(0, Eeprom28(wme128k8()).high_voltage_pins());
}

void test_wme128k8_truth_table(void) {
    check_28c_truth(wme128k8());
}

void test_eeprom28c_pinouts_agree_with_the_specs(void) {
    const Eeprom28Spec* parts[] = {&at28c256(), &at28c64b(), &cat28c64b(), &x2864a(),  &cat28c256(),
                                   &x28c256(),  &at28c010(), &at28c040(),  &mc28c16a(), &at28c16(),
                                   &x2816a(),   &at28c17(),  &at28c64(), &mc28c04a(), &mc28c04af(),
                                   &at28c04(),  &at28c04f(), &xl2804a(),
                                   &at28c256f(), &at28c16e(), &at28c17e(), &at28c64e(), &mc28c16af(),
                                   &upd28c04(),  &x2804a(), &cat28c512(), &we128k8(), &we256k8(),
                                   &we512k8(), &mc28c64a(), &mc28c64af(), &mc28c17a(), &mc28c17af(), &at28hc64b(), &at28hc64bf(), &x2816b(), &x2816c(),
                                   &x28hc64(), &x28c64(), &x28256(), &x28c010(), &at28hc64(), &at28pc64(),
                                   &at28hc16(), &at28hc256l(), &at28mc010(),
                                   &cat28c16a(), &cat28c17a(), &cat28c64a(), &cat28c65(), &cat28c257(), &cat28c010(),
                                   &m28c64(), &m28c64a(), &m28256(), &m28010(), &km28c64(), &km28c64a(), &km28c65a(), &upd28c64(), &upd28c256(), &hn58c256a(), &wme128k8()};
    static const char* const kOnce[] = {"DQ0", "DQ1", "DQ2", "DQ3", "DQ4", "DQ5", "DQ6",
                                        "DQ7", "CE",  "OE",  "WE",  "VCC", "GND"};
    for (const Eeprom28Spec* s : parts) {
        const Pinout& p = s->pinout;
        TEST_ASSERT_NOT_NULL_MESSAGE(p.cite, s->part);
        TEST_ASSERT_EQUAL_UINT_MESSAGE(p.pins, p.pin.size(), p.cite);
        int bits = 0;
        while ((1u << bits) < s->size) bits++;
        int count[32] = {0};
        for (const std::string& name : p.pin) {
            const int a = address_bit(name);
            if (a < 0) continue;
            TEST_ASSERT_LESS_THAN_INT_MESSAGE(bits, a, p.cite);
            count[a]++;
        }
        for (int a = 0; a < bits; a++) {
            TEST_ASSERT_EQUAL_INT_MESSAGE(1, count[a], p.cite);
        }
        for (const char* token : kOnce) {
            int n = 0;
            for (const std::string& name : p.pin) n += has_token(name, token) ? 1 : 0;
            TEST_ASSERT_EQUAL_INT_MESSAGE(1, n, (std::string(p.cite) + ": " + token).c_str());
        }
        if (s->has_rdy_busy) {
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(s->rdy_busy_line, line_of(p, "RDY"), s->cite_rdy);
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(pin_with(p, "RDY"), pin_with(p, "BUSY"), p.cite);
        } else {
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, pin_with(p, "RDY"), p.cite);
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, pin_with(p, "BUSY"), p.cite);
        }
    }
}

void run_eeprom28c_tests(void) {
    RUN_TEST(test_at28c256_read);
    RUN_TEST(test_at28c256_byte_write_we_controlled);
    RUN_TEST(test_at28c256_byte_write_ce_controlled);
    RUN_TEST(test_at28c256_page_write);
    RUN_TEST(test_at28c256_write_inhibit_with_oe_low);
    RUN_TEST(test_at28c256_data_polling);
    RUN_TEST(test_at28c256_toggle_bit);
    RUN_TEST(test_at28c256_sdp_enable_with_data);
    RUN_TEST(test_at28c256_sdp_enable_without_data);
    RUN_TEST(test_at28c256_protected_write_stores_nothing);
    RUN_TEST(test_at28c256_protected_write_with_the_prefix);
    RUN_TEST(test_at28c256_sdp_disable_with_data);
    RUN_TEST(test_at28c256_sdp_disable_without_data);
    RUN_TEST(test_at28c256_unfinished_prefix_is_a_write);
    RUN_TEST(test_at28c256_software_chip_erase);
    RUN_TEST(test_at28c256_identification_bytes);
    RUN_TEST(test_at28c256_chip_erase_with_oe_at_vh);
    RUN_TEST(test_at28c64b_read_and_byte_write);
    RUN_TEST(test_at28c64b_page_write);
    RUN_TEST(test_at28c64b_sdp_on_13_address_bits);
    RUN_TEST(test_at28c64b_identification_bytes);
    RUN_TEST(test_at28c64b_chip_erase_with_oe_at_vh);
    RUN_TEST(test_at28c64b_has_no_software_chip_erase);
    RUN_TEST(test_cat28c64b_byte_write);
    RUN_TEST(test_cat28c64b_page_address_from_the_last_byte);
    RUN_TEST(test_cat28c64b_t_blc_from_the_rise);
    RUN_TEST(test_cat28c64b_sdp_disable_with_data);
    RUN_TEST(test_cat28c64b_allows_no_high_voltage);
    RUN_TEST(test_x2864a_byte_write);
    RUN_TEST(test_x2864a_page_write);
    RUN_TEST(test_x2864a_t_blc_from_the_fall);
    RUN_TEST(test_x2864a_has_no_toggle_bit);
    RUN_TEST(test_x2864a_has_no_command_decoder);
    RUN_TEST(test_x2864a_allows_no_high_voltage);
    RUN_TEST(test_at28c256_write_during_the_write_cycle);
    RUN_TEST(test_at28c256_write_during_the_erase_cycle);
    RUN_TEST(test_x2864a_bytes_closer_than_t_blc_min);
    RUN_TEST(test_x2864a_page_load_longer_than_t_plw);
    RUN_TEST(test_at28c256_byte_in_another_page);
    RUN_TEST(test_at28c256_identification_address_outside_the_bytes);
    RUN_TEST(test_at28c256_identification_with_a9_not_at_vh);
    RUN_TEST(test_at28c256_chip_erase_with_oe_not_at_vh);
    RUN_TEST(test_at28c256_chip_erase_with_a_short_ts);
    RUN_TEST(test_at28c256_chip_erase_with_a_short_tw);
    RUN_TEST(test_at28c256_chip_erase_with_a_short_th);
    RUN_TEST(test_at28c256_chip_erase_ended_by_oe);
    RUN_TEST(test_cat28c256_page_write);
    RUN_TEST(test_cat28c256_sdp_on_15_address_bits);
    RUN_TEST(test_cat28c256_allows_no_high_voltage);
    RUN_TEST(test_x28c256_page_write);
    RUN_TEST(test_x28c256_protected_write_gives_no_cycle);
    RUN_TEST(test_x28c256_sdp_enable_with_t_wph2);
    RUN_TEST(test_x28c256_next_write_after_t_dw);
    RUN_TEST(test_x28c256_allows_no_high_voltage);
    RUN_TEST(test_at28c010_page_write);
    RUN_TEST(test_at28c010_identification_bytes);
    RUN_TEST(test_at28c010_chip_erase_with_oe_at_vh);
    RUN_TEST(test_at28c040_page_write);
    RUN_TEST(test_at28c040_identification_bytes);
    RUN_TEST(test_28c16a_byte_write);
    RUN_TEST(test_28c16a_identification_bytes);
    RUN_TEST(test_28c16a_chip_clear_with_oe_at_vh);
    RUN_TEST(test_at28c16_byte_write);
    RUN_TEST(test_x2816a_byte_write_and_compare);
    RUN_TEST(test_x2816a_allows_no_high_voltage);
    RUN_TEST(test_at28c17_byte_write_and_rdy_busy);
    RUN_TEST(test_at28c17_identification_bytes);
    RUN_TEST(test_at28c17_chip_clear_with_oe_at_vh);
    RUN_TEST(test_at28c64_byte_write_and_rdy_busy);
    RUN_TEST(test_at28c16_write_pulse_longer_than_t_wp_max);
    RUN_TEST(test_at28c17_write_pulse_longer_than_t_wp_max);
    RUN_TEST(test_at28c64_write_pulse_longer_than_t_wp_max);
    RUN_TEST(test_28c16a_data_valid_too_late);
    RUN_TEST(test_x2816a_data_valid_too_late);
    RUN_TEST(test_x28c256_data_valid_too_late);
    RUN_TEST(test_x2864a_data_valid_too_late);
    RUN_TEST(test_x28c256_data_byte_right_after_the_sdp_code);
    RUN_TEST(test_x28c256_write_sooner_than_t_dw);
    RUN_TEST(test_at28c17_rdy_busy_driven_high);
    RUN_TEST(test_at28c64_rdy_busy_driven_high);
    RUN_TEST(test_x2816a_write_during_the_write_cycle);
    RUN_TEST(test_at28c17_write_during_the_write_cycle);
    RUN_TEST(test_28c04a_write_during_the_write_cycle);
    RUN_TEST(test_28c16a_identification_address_outside_the_bytes);
    RUN_TEST(test_at28c010_chip_erase_with_a_short_th);
    RUN_TEST(test_x28c256_power_up_times);
    RUN_TEST(test_x28c256_write_after_t_puw);
    RUN_TEST(test_at28c256_truth_table);
    RUN_TEST(test_at28c64b_truth_table);
    RUN_TEST(test_cat28c64b_truth_table);
    RUN_TEST(test_x2864a_truth_table);
    RUN_TEST(test_cat28c256_truth_table);
    RUN_TEST(test_x28c256_truth_table);
    RUN_TEST(test_at28c010_truth_table);
    RUN_TEST(test_at28c040_truth_table);
    RUN_TEST(test_28c16a_truth_table);
    RUN_TEST(test_at28c16_truth_table);
    RUN_TEST(test_x2816a_truth_table);
    RUN_TEST(test_28c04a_byte_write);
    RUN_TEST(test_28c04af_byte_write);
    RUN_TEST(test_28c16af_byte_write);
    RUN_TEST(test_upd28c04_byte_write);
    RUN_TEST(test_upd28c04_chip_clear_with_oe_at_vihh);
    RUN_TEST(test_upd28c04_chip_clear_hold_is_8_us);
    RUN_TEST(test_x2804a_byte_write_and_compare);
    RUN_TEST(test_at28c16e_byte_write);
    RUN_TEST(test_at28c17e_byte_write_and_rdy_busy);
    RUN_TEST(test_at28c64e_byte_write_and_rdy_busy);
    RUN_TEST(test_at28c256f_page_write_cycle_is_3_ms);
    RUN_TEST(test_28c04a_chip_clear_with_oe_at_vh);
    RUN_TEST(test_28c04a_truth_table);
    RUN_TEST(test_28c04af_truth_table);
    RUN_TEST(test_at28c04_byte_write);
    RUN_TEST(test_at28c04f_byte_write);
    RUN_TEST(test_at28c04_chip_clear_with_oe_at_vh);
    RUN_TEST(test_at28c04_chip_clear_with_a_short_tw);
    RUN_TEST(test_at28c04_write_pulse_longer_than_t_wp_max);
    RUN_TEST(test_at28c04_write_before_t_puw);
    RUN_TEST(test_at28c04_write_during_the_write_cycle);
    RUN_TEST(test_at28c04_truth_table);
    RUN_TEST(test_at28c04f_truth_table);
    RUN_TEST(test_xl2804a_byte_write_and_compare);
    RUN_TEST(test_xl2804a_allows_no_high_voltage);
    RUN_TEST(test_xl2804a_data_valid_too_late);
    RUN_TEST(test_xl2804a_write_before_t_init);
    RUN_TEST(test_xl2804a_write_during_the_write_cycle);
    RUN_TEST(test_xl2804a_truth_table);
    RUN_TEST(test_28c16af_truth_table);
    RUN_TEST(test_upd28c04_truth_table);
    RUN_TEST(test_x2804a_truth_table);
    RUN_TEST(test_cat28c512_page_write_of_128_bytes);
    RUN_TEST(test_cat28c512_truth_table);
    RUN_TEST(test_we256k8_page_write_of_64_bytes);
    RUN_TEST(test_we256k8_sdp_enable_turns_on_one_block);
    RUN_TEST(test_we256k8_protected_block_stores_nothing);
    RUN_TEST(test_we256k8_code_of_one_block_does_not_unlock_another);
    RUN_TEST(test_we256k8_sdp_disable_turns_off_one_block);
    RUN_TEST(test_we256k8_code_across_two_blocks_is_not_a_command);
    RUN_TEST(test_we512k8_sdp_blocks_are_128k);
    RUN_TEST(test_we512k8_page_write_of_128_bytes);
    RUN_TEST(test_we128k8_has_four_sdp_blocks);
    RUN_TEST(test_we128k8_truth_table);
    RUN_TEST(test_we256k8_truth_table);
    RUN_TEST(test_we512k8_truth_table);
    RUN_TEST(test_at28c16e_truth_table);
    RUN_TEST(test_at28c17e_truth_table);
    RUN_TEST(test_at28c64e_truth_table);
    RUN_TEST(test_at28c256f_truth_table);
    RUN_TEST(test_at28c17_truth_table);
    RUN_TEST(test_at28c64_truth_table);
    RUN_TEST(test_28c64a_byte_write_and_rdy_busy);
    RUN_TEST(test_28c64af_byte_write);
    RUN_TEST(test_28c64a_identification_bytes);
    RUN_TEST(test_28c64a_chip_clear_with_oe_at_vh);
    RUN_TEST(test_at28hc64b_page_write);
    RUN_TEST(test_at28hc64bf_page_write_cycle_is_2_ms);
    RUN_TEST(test_at28hc64b_sdp_on_13_address_bits);
    RUN_TEST(test_at28hc64b_identification_bytes);
    RUN_TEST(test_at28hc64b_chip_erase_with_oe_at_vh);
    RUN_TEST(test_at28hc64b_chip_erase_with_a_short_ts);
    RUN_TEST(test_x28hc64_page_write);
    RUN_TEST(test_x28hc64_write_cycle_is_5_ms);
    RUN_TEST(test_x28hc64_protected_write_stores_nothing);
    RUN_TEST(test_x28hc64_write_sooner_than_t_dw);
    RUN_TEST(test_x28hc64_power_up_times);
    RUN_TEST(test_x28hc64_allows_no_high_voltage);
    RUN_TEST(test_28c64a_truth_table);
    RUN_TEST(test_28c64af_truth_table);
    RUN_TEST(test_28c17a_byte_write_and_rdy_busy);
    RUN_TEST(test_28c17af_byte_write);
    RUN_TEST(test_28c17a_identification_bytes);
    RUN_TEST(test_28c17a_chip_clear_with_oe_at_vh);
    RUN_TEST(test_28c17a_truth_table);
    RUN_TEST(test_28c17af_truth_table);
    RUN_TEST(test_at28hc64b_truth_table);
    RUN_TEST(test_at28hc64bf_truth_table);
    RUN_TEST(test_x28hc64_truth_table);
    RUN_TEST(test_x2816b_page_write);
    RUN_TEST(test_x2816c_page_write);
    RUN_TEST(test_x2816b_page_load_has_no_t_plw);
    RUN_TEST(test_x2816c_page_load_has_no_t_plw);
    RUN_TEST(test_x2816b_t_blc_from_the_fall);
    RUN_TEST(test_x2816c_t_blc_from_the_fall);
    RUN_TEST(test_x2816b_bytes_closer_than_t_blc_min);
    RUN_TEST(test_x2816c_bytes_closer_than_t_blc_min);
    RUN_TEST(test_x2816b_has_no_toggle_bit);
    RUN_TEST(test_x2816c_has_no_toggle_bit);
    RUN_TEST(test_x2816b_has_no_command_decoder);
    RUN_TEST(test_x2816c_has_no_command_decoder);
    RUN_TEST(test_x2816b_data_valid_too_late);
    RUN_TEST(test_x2816c_data_valid_too_late);
    RUN_TEST(test_x2816b_write_sooner_than_t_dw);
    RUN_TEST(test_x2816c_write_sooner_than_t_dw);
    RUN_TEST(test_x2816b_power_up_times);
    RUN_TEST(test_x2816c_power_up_times);
    RUN_TEST(test_x2816b_allows_no_high_voltage);
    RUN_TEST(test_x2816c_allows_no_high_voltage);
    RUN_TEST(test_x2816b_truth_table);
    RUN_TEST(test_x2816c_truth_table);
    RUN_TEST(test_x28c64_page_write);
    RUN_TEST(test_x28256_page_write);
    RUN_TEST(test_x28c010_page_write);
    RUN_TEST(test_x28c010_byte_leaves_the_page);
    RUN_TEST(test_x28c64_write_cycle_is_10_ms);
    RUN_TEST(test_x28256_write_cycle_is_10_ms);
    RUN_TEST(test_x28256_bytes_closer_than_t_blc_min);
    RUN_TEST(test_x28c64_bytes_1_us_apart);
    RUN_TEST(test_x28c64_protected_write_gives_no_cycle);
    RUN_TEST(test_x28256_protected_write_gives_no_cycle);
    RUN_TEST(test_x28c010_protected_write_gives_no_cycle);
    RUN_TEST(test_x28c010_sdp_ignores_a15_a16);
    RUN_TEST(test_x28c64_sdp_data_byte_before_t_wph2);
    RUN_TEST(test_x28c64_data_valid_too_late);
    RUN_TEST(test_x28256_data_valid_too_late);
    RUN_TEST(test_x28c010_data_valid_too_late);
    RUN_TEST(test_x28c64_write_sooner_than_t_dw);
    RUN_TEST(test_x28256_write_sooner_than_t_dw);
    RUN_TEST(test_x28c010_write_sooner_than_t_dw);
    RUN_TEST(test_x28c64_power_up_times);
    RUN_TEST(test_x28256_power_up_times);
    RUN_TEST(test_x28c010_power_up_times);
    RUN_TEST(test_x28c64_allows_no_high_voltage);
    RUN_TEST(test_x28256_allows_no_high_voltage);
    RUN_TEST(test_x28c010_allows_no_high_voltage);
    RUN_TEST(test_x28c64_truth_table);
    RUN_TEST(test_x28256_truth_table);
    RUN_TEST(test_x28c010_truth_table);
    RUN_TEST(test_at28hc64_page_write);
    RUN_TEST(test_at28pc64_page_write);
    RUN_TEST(test_at28hc64_write_cycle_is_2_ms);
    RUN_TEST(test_at28pc64_write_cycle_is_2_ms);
    RUN_TEST(test_at28hc64_byte_later_than_150_us_after_the_first);
    RUN_TEST(test_at28hc64_identification_bytes);
    RUN_TEST(test_at28pc64_chip_clear_with_oe_at_vh);
    RUN_TEST(test_at28hc16_byte_write);
    RUN_TEST(test_at28hc16_write_pulse_longer_than_t_wp_max);
    RUN_TEST(test_at28hc256l_chip_erase_with_oe_at_vh);
    RUN_TEST(test_at28mc010_page_write);
    RUN_TEST(test_at28mc010_sdp_for_each_quadrant);
    RUN_TEST(test_at28mc010_allows_no_high_voltage);
    RUN_TEST(test_cat28c16a_byte_write);
    RUN_TEST(test_cat28c16a_allows_no_high_voltage);
    RUN_TEST(test_cat28c17a_byte_write_and_rdy_busy);
    RUN_TEST(test_cat28c17a_allows_no_high_voltage);
    RUN_TEST(test_cat28c64a_page_write);
    RUN_TEST(test_cat28c64a_byte_later_than_t_blc_min);
    RUN_TEST(test_cat28c64a_allows_no_high_voltage);
    RUN_TEST(test_cat28c65_page_write_and_rdy_busy);
    RUN_TEST(test_cat28c257_page_write_of_128_bytes);
    RUN_TEST(test_cat28c010_page_write_of_128_bytes);
    RUN_TEST(test_cat28c257_write_cycle_is_5_ms);
    RUN_TEST(test_cat28c010_sdp_enable);
    RUN_TEST(test_cat28c257_allows_no_high_voltage);
    RUN_TEST(test_cat28c010_allows_no_high_voltage);
    RUN_TEST(test_cat28c16a_truth_table);
    RUN_TEST(test_cat28c17a_truth_table);
    RUN_TEST(test_cat28c64a_truth_table);
    RUN_TEST(test_cat28c65_truth_table);
    RUN_TEST(test_cat28c257_truth_table);
    RUN_TEST(test_cat28c010_truth_table);
    RUN_TEST(test_at28hc64_truth_table);
    RUN_TEST(test_at28pc64_truth_table);
    RUN_TEST(test_at28hc16_truth_table);
    RUN_TEST(test_at28hc256l_truth_table);
    RUN_TEST(test_at28mc010_truth_table);
    RUN_TEST(test_m28c64_page_write);
    RUN_TEST(test_m28c64_page_leave_writes_nothing);
    RUN_TEST(test_m28c64a_write_cycle_is_1_ms);
    RUN_TEST(test_m28c64_status_bits);
    RUN_TEST(test_m28c64_sdp_enable);
    RUN_TEST(test_m28c64_chip_erase_with_oe_at_vh);
    RUN_TEST(test_m28c64_chip_erase_oe_low_before_we_rises);
    RUN_TEST(test_m28c64a_m28256_m28010_allow_no_high_voltage);
    RUN_TEST(test_m28256_page_write);
    RUN_TEST(test_m28010_page_write);
    RUN_TEST(test_m28010_page_write_abort);
    RUN_TEST(test_m28010_sdp_status_read);
    RUN_TEST(test_m28010_software_chip_erase);
    RUN_TEST(test_m28c64_truth_table);
    RUN_TEST(test_m28c64a_truth_table);
    RUN_TEST(test_m28256_truth_table);
    RUN_TEST(test_m28010_truth_table);
    RUN_TEST(test_km28c64_page_address_from_the_last_byte);
    RUN_TEST(test_km28c64_t_blc_is_30_us);
    RUN_TEST(test_km28c64_status_bits);
    RUN_TEST(test_km28c64_sdp_bytes_are_data);
    RUN_TEST(test_km28c64a_page_write);
    RUN_TEST(test_km28c64a_status_bits);
    RUN_TEST(test_km28c64a_sdp_enable);
    RUN_TEST(test_km28c65a_rdy_busy);
    RUN_TEST(test_km28c_allow_no_high_voltage);
    RUN_TEST(test_km28c64_truth_table);
    RUN_TEST(test_km28c64a_truth_table);
    RUN_TEST(test_km28c65a_truth_table);
    RUN_TEST(test_hn58c256a_page_write);
    RUN_TEST(test_hn58c256a_page_leave);
    RUN_TEST(test_hn58c256a_t_blc_is_30_us);
    RUN_TEST(test_hn58c256a_status_bits);
    RUN_TEST(test_hn58c256a_sdp_enable_and_disable);
    RUN_TEST(test_hn58c256a_allows_no_high_voltage);
    RUN_TEST(test_hn58c256a_truth_table);
    RUN_TEST(test_wme128k8_page_write);
    RUN_TEST(test_wme128k8_t_blc_restarts_at_each_we_fall);
    RUN_TEST(test_wme128k8_status_bits);
    RUN_TEST(test_wme128k8_sdp_enable);
    RUN_TEST(test_wme128k8_protected_write);
    RUN_TEST(test_wme128k8_allows_no_high_voltage);
    RUN_TEST(test_wme128k8_truth_table);
    RUN_TEST(test_upd28c64_page_write);
    RUN_TEST(test_upd28c64_byte_load_min_is_3_us);
    RUN_TEST(test_upd28c64_page_leave);
    RUN_TEST(test_upd28c64_has_no_toggle_bit);
    RUN_TEST(test_upd28c64_chip_erase_with_oe_at_vihh);
    RUN_TEST(test_upd28c64_chip_erase_hold_is_8_us);
    RUN_TEST(test_upd28c256_page_write);
    RUN_TEST(test_upd28c256_write_pulse_high_is_2_us);
    RUN_TEST(test_upd28c256_status_bits);
    RUN_TEST(test_upd28c256_sdp_enable);
    RUN_TEST(test_upd28c256_software_chip_erase);
    RUN_TEST(test_upd28c256_erase_code_without_the_pulse);
    RUN_TEST(test_upd28c256_erase_pulse_is_10_ms);
    RUN_TEST(test_upd28c256_allows_no_high_voltage);
    RUN_TEST(test_upd28c64_truth_table);
    RUN_TEST(test_upd28c256_truth_table);
    RUN_TEST(test_eeprom28c_pinouts_agree_with_the_specs);
}
