/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Self-tests of the 5 V page-write flash model (_shared/ds_models/
 * page_flash.h) with the specs of page_flash_parts.h. A pin driver
 * (_shared/ds_pins.h) plays each waveform as the datasheet draws it.
 *
 * For each row of the feature matrix, a reference test does the function as
 * the datasheet shows: the model records no violation and gives the
 * documented result. For each rule(...) call of the model, a negative test
 * breaks that one rule: it fires, with its page.
 */

#include <unity.h>

#include <string.h>

#include "../_shared/ds_models/page_flash_parts.h"
#include "../_shared/ds_pins.h"
#include "selftest.h"

using namespace ds;

namespace {

struct Bench {
    explicit Bench(const PageFlashSpec& spec) : s(spec), c(spec), d(c, false) {}
    const PageFlashSpec& s;
    PageFlash c;
    PinDriver d;

    /* A /CE-controlled byte (/WE low first, a 1 us /CE pulse), then 1 us. */
    void byte(uint32_t a, uint8_t v) {
        d.write(a, v);
        d.wait(1);
    }
    /* A /WE-controlled byte: /CE low, a 1 us /WE pulse, /CE high, then 1 us. */
    void we_byte(uint32_t a, uint8_t v) {
        d.address(a);
        d.data(v);
        d.ce(true);
        d.we(true);
        d.wait(1);
        d.we(false);
        d.ce(false);
        d.wait(1);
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
    void code3(uint8_t last) {
        byte(0x5555, 0xAA);
        byte(0x2AAA, 0x55);
        byte(0x5555, last);
    }
    void code6(uint8_t last) {
        code3(0x80);
        byte(0x5555, 0xAA);
        byte(0x2AAA, 0x55);
        byte(0x5555, last);
    }
    /* `n` bytes from `base`: base + i gets seed + i. */
    void bytes(uint32_t base, uint8_t seed, uint32_t n) {
        for (uint32_t i = 0; i < n; i++) {
            byte(base + i, (uint8_t)(seed + i));
        }
    }
    /* The load ends, then the cycle runs for t_WC. The model moves to that
     * time (idle()). */
    void wait_cycle() {
        d.wait(s.t_load_end_us + s.t_wc_us);
        c.idle(d.t);
    }
    void wait(uint64_t us) {
        d.wait(us);
        c.idle(d.t);
    }
    /* The bytes base + i hold seed + i. */
    void assert_bytes(uint32_t base, uint8_t seed, uint32_t n) {
        for (uint32_t i = 0; i < n; i++) {
            TEST_ASSERT_EQUAL_HEX8_MESSAGE((uint8_t)(seed + i), c.mem[base + i], s.part);
        }
    }
};

}  // namespace

/* ------------------------------------------------------------ AT29C010A */

/* AT29C010A.pdf p.2 READ and p.5 Operating Modes: data out with /CE and /OE
 * low and /WE high, high impedance otherwise. */
void test_at29c010a_read(void) {
    Bench b(at29c010a());
    b.c.mem[0x1234] = 0xA5;
    TEST_ASSERT_EQUAL_HEX8(0xA5, b.read(0x1234));
    b.d.ce(true);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.d.read(), "/OE high: outputs off");
    ASSERT_CLEAN(b.c);
}

/* AT29C010A.pdf p.2 BYTE LOAD and PROGRAM, p.8 WE Controlled: 128 bytes of
 * one sector, then t_WC. Shipped with SDP off (p.3). */
void test_at29c010a_sector_write_we_controlled(void) {
    Bench b(at29c010a());
    TEST_ASSERT_FALSE(b.c.sdp_enabled);
    for (uint32_t i = 0; i < 128; i++) {
        b.we_byte(0x0200 + i, (uint8_t)(0x40 + i));
    }
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    b.assert_bytes(0x0200, 0x40, 128);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* AT29C010A.pdf p.8 CE Controlled; p.2: the bytes may be loaded in any order.
 * A full sector leaves no byte indeterminate (p.9 note 3). */
void test_at29c010a_sector_write_ce_controlled(void) {
    Bench b(at29c010a());
    for (uint32_t i = 0; i < 128; i++) {
        const uint32_t k = 127 - i;
        b.byte(0x1F000 + k, (uint8_t)(0x10 + k));
    }
    b.wait_cycle();
    b.assert_bytes(0x1F000, 0x10, 128);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.pages_stored);
    ASSERT_CLEAN(b.c);
}

/* AT29C010A.pdf p.3 HARDWARE DATA PROTECTION (c) and p.5: /OE low inhibits
 * the program cycle. */
void test_at29c010a_write_inhibit_with_oe_low(void) {
    Bench b(at29c010a());
    b.d.oe(true);
    b.byte(0x0100, 0x00);
    b.d.oe(false);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0100]);
    TEST_ASSERT_EQUAL_UINT32(0, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* AT29C010A.pdf p.3 DATA POLLING: during the program cycle a read of the last
 * byte loaded gives the complement of its I/O7. After t_WC, true data. Before
 * the program cycle starts (p.3: "once a programming operation has been
 * initiated"), a read gives the array. */
void test_at29c010a_data_polling(void) {
    Bench b(at29c010a());
    b.c.mem[0x007F] = 0x00;
    b.bytes(0x0000, 0x00, 127);
    b.byte(0x007F, 0x5A);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.read(0x007F), "the load: the old byte");
    b.wait(b.s.t_load_end_us + 1);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x80, b.read(0x007F) & 0x80, "I/O7 is the complement during t_WC");
    b.wait(b.s.t_wc_us);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x007F));
    ASSERT_CLEAN(b.c);
}

/* AT29C010A.pdf p.4 TOGGLE BIT and p.11 note 1: toggling /OE or /CE toggles
 * I/O6 during the cycle. It stops after the cycle. */
void test_at29c010a_toggle_bit(void) {
    Bench b(at29c010a());
    b.bytes(0x0000, 0x00, 128);
    b.wait(b.s.t_load_end_us + 1);
    const uint8_t r1 = b.read(0x0010);
    const uint8_t r2 = b.read(0x0010);
    TEST_ASSERT_NOT_EQUAL_MESSAGE(r1 & 0x40, r2 & 0x40, "I/O6 toggles");
    b.d.ce(true);
    b.d.oe(true);
    const uint8_t r3 = b.d.read();
    const uint8_t r4 = b.d.read();
    TEST_ASSERT_EQUAL_MESSAGE(r3 & 0x40, r4 & 0x40, "no new output enable: no toggle");
    b.d.oe(false);
    b.d.ce(false);
    b.wait(b.s.t_wc_us);
    TEST_ASSERT_EQUAL_HEX8(b.read(0x0010), b.read(0x0010));
    ASSERT_CLEAN(b.c);
}

/* AT29C010A.pdf p.10 Software Data Protection Enable Algorithm: AA/55/A0 and
 * the 128 bytes of a sector (note 4). Note 2: the data protect state is
 * active at the end of the program cycle. */
void test_at29c010a_sdp_enable_with_a_sector(void) {
    Bench b(at29c010a());
    b.code3(0xA0);
    b.bytes(0x0400, 0x20, 128);
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    b.assert_bytes(0x0400, 0x20, 128);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.c.mem[0x5555], "the code bytes are not data");
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* AT29C010A.pdf p.3: with SDP on, a write without the code starts the
 * timers. No data is written. For t_WC a read is a polling read. */
void test_at29c010a_protected_write_stores_nothing(void) {
    Bench b(at29c010a());
    b.c.sdp_enabled = true;
    b.bytes(0x0400, 0x20, 128);
    b.wait(b.s.t_load_end_us + 1);
    TEST_ASSERT_FALSE_MESSAGE(b.c.idle(b.d.t), "the timers run for t_WC");
    b.wait(b.s.t_wc_us);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0400]);
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    ASSERT_CLEAN(b.c);
}

/* AT29C010A.pdf p.10 Software Data Protection Disable Algorithm: the 6-byte
 * code, then LOAD DATA TO PAGE (128 bytes, note 4). Note 3: the protect state
 * is off at the end of the program period, and the sector is written. */
void test_at29c010a_sdp_disable_with_a_sector(void) {
    Bench b(at29c010a());
    b.c.sdp_enabled = true;
    b.code6(0x20);
    b.bytes(0x0800, 0x30, 128);
    b.wait_cycle();
    TEST_ASSERT_FALSE(b.c.sdp_enabled);
    b.assert_bytes(0x0800, 0x30, 128);
    ASSERT_CLEAN(b.c);
}

/* AT29C010A.pdf p.2: a byte at 5555 that does not start a code is a byte of
 * its sector (5500-557F). With SDP off it is written. */
void test_at29c010a_unfinished_prefix_is_a_write(void) {
    Bench b(at29c010a());
    b.byte(0x5555, 0xAA);
    for (uint32_t a = 0x5500; a < 0x5580; a++) {
        if (a != 0x5555) {
            b.byte(a, (uint8_t)a);
        }
    }
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8(0xAA, b.c.mem[0x5555]);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x5500]);
    ASSERT_CLEAN(b.c);
}

/* AT29C010A.pdf p.12 Boot Block Lockout Feature Enable Algorithm: 6 bytes,
 * then 00 to 00000H (note 2: the lower block), PAUSE 20 mS. p.4: the block
 * can no longer be programmed. */
void test_at29c010a_boot_block_lockout(void) {
    Bench b(at29c010a());
    b.code6(0x40);
    b.byte(0x00000, 0x00);
    TEST_ASSERT_TRUE(b.c.lower_boot_block_locked);
    TEST_ASSERT_FALSE(b.c.upper_boot_block_locked);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.c.mem[0], "the command bytes are not data");
    b.wait(b.s.t_lockout_us);
    b.bytes(0x0000, 0x00, 128);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.c.mem[0x0010], "p.4: a locked block is not programmed");
    b.bytes(0x2000, 0x00, 128);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x10, b.c.mem[0x2010], "p.4: other blocks are programmed");
    b.code6(0x40);
    b.byte(0x1FFFF, 0xFF);
    TEST_ASSERT_TRUE_MESSAGE(b.c.upper_boot_block_locked, "note 3: FF to 1FFFFH locks the upper block");
    b.wait(b.s.t_lockout_us);
    ASSERT_CLEAN(b.c);
}

/* AT29C010A.pdf p.4 BOOT BLOCK LOCKOUT DETECTION: in product ID mode, 00002
 * (lower) and 1FFF2 (upper) give FE (can be programmed) or FF (locked). */
void test_at29c010a_lockout_detection(void) {
    Bench b(at29c010a());
    b.c.upper_boot_block_locked = true;
    b.code3(0x90);
    b.wait(b.s.t_ida_us);
    TEST_ASSERT_EQUAL_HEX8(0xFE, b.read(0x00002));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x1FFF2));
    b.code3(0xF0);
    b.wait(b.s.t_ida_us);
    ASSERT_CLEAN(b.c);
}

/* AT29C010A.pdf p.12 Software Product Identification Entry and Exit: each
 * code, then PAUSE 10 mS. Note 2: A1-A15 low, A0 selects; note 5: 1F/D5. */
void test_at29c010a_software_product_id(void) {
    Bench b(at29c010a());
    b.c.mem[0] = 0x12;
    b.code3(0x90);
    TEST_ASSERT_TRUE(b.c.in_id_mode());
    b.wait(b.s.t_ida_us);
    TEST_ASSERT_EQUAL_HEX8(0x1F, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(0xD5, b.read(0x00001));
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xD5, b.read(0x10001), "note 2: A16 is not one of A1-A15");
    b.code3(0xF0);
    TEST_ASSERT_FALSE(b.c.in_id_mode());
    b.wait(b.s.t_ida_us);
    TEST_ASSERT_EQUAL_HEX8(0x12, b.read(0x00000));
    TEST_ASSERT_EQUAL_UINT32(0, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* AT29C010A.pdf p.5 Operating Modes, Product Identification Hardware: A9 at
 * VH (note 3: 12.0 V +-0.5 V), A1-A16 low, A0 selects. */
void test_at29c010a_hardware_product_id(void) {
    Bench b(at29c010a());
    TEST_ASSERT_EQUAL_HEX8(HV_A9, b.c.high_voltage_pins());
    b.d.a9(12000);
    TEST_ASSERT_EQUAL_HEX8(0x1F, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(0xD5, b.read(0x00001));
    b.d.a9(0);
    ASSERT_CLEAN(b.c);
}

/* -------------------------------------------------------------- W29C020C */

/* W29C020C.pdf p.3 Page Write Mode and p.6: shipped with SDP on; AA/55/A0,
 * then the bytes of one page (A7-A17). A byte not loaded is erased to FF.
 * p.4-5: DATA polling and the toggle bit during the cycle. */
void test_w29c020c_page_write(void) {
    Bench b(w29c020c());
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    memset(b.c.mem.data() + 0x3FF80, 0x00, 128);
    b.code3(0xA0);
    b.bytes(0x3FF80, 0x50, 64);
    b.wait(b.s.t_load_end_us + 1);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.read(0x3FF80 + 63) & 0x80, "the complement of bit 7 of 0x8F");
    TEST_ASSERT_NOT_EQUAL(b.read(0x3FF80) & 0x40, b.read(0x3FF80) & 0x40);
    b.wait(b.s.t_wc_us);
    b.assert_bytes(0x3FF80, 0x50, 64);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.c.mem[0x3FFFF], "p.3: a byte not loaded is erased to FF");
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    ASSERT_CLEAN(b.c);
}

/* W29C020C.pdf p.3: with SDP on, the write is not activated without the
 * 3-byte code: no cycle. A read gives the array. */
void test_w29c020c_protected_write_starts_nothing(void) {
    Bench b(w29c020c());
    b.c.mem[0x0100] = 0x5A;
    b.bytes(0x0100, 0x00, 16);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x5A, b.read(0x0100), "not a polling read");
    b.wait(b.s.t_load_end_us);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_UINT32(0, b.c.write_cycles);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.c.mem[0x0100]);
    ASSERT_CLEAN(b.c);
}

/* W29C020C.pdf p.6 Software Data Protection Disable Flow: the 6 bytes, then
 * Pause 10 mS. */
void test_w29c020c_sdp_disable(void) {
    Bench b(w29c020c());
    b.code6(0x20);
    b.wait_cycle();
    TEST_ASSERT_FALSE(b.c.sdp_enabled);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    b.bytes(0x0100, 0x00, 128);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x10, b.c.mem[0x0110], "SDP off: a write with no code");
    ASSERT_CLEAN(b.c);
}

/* W29C020C.pdf p.7 Software Chip Erase: the 6 bytes, then Pause 50 mS.
 * p.5: the toggle bit during the internal cycle. */
void test_w29c020c_chip_erase(void) {
    Bench b(w29c020c());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.code6(0x10);
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    TEST_ASSERT_NOT_EQUAL(b.read(0) & 0x40, b.read(0) & 0x40);
    b.wait(b.s.t_erase_us);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.chip_erases);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x3FFFF]);
    ASSERT_CLEAN(b.c);
}

/* W29C020C.pdf p.9 Boot Block Lockout Enable: the 6 bytes, then FF to 3FFFFH
 * (the last 8K), Pause 10 mS. p.4: then the chip erase is disabled. */
void test_w29c020c_boot_block_lockout_disables_the_chip_erase(void) {
    Bench b(w29c020c());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.code6(0x40);
    b.byte(0x3FFFF, 0xFF);
    TEST_ASSERT_TRUE(b.c.upper_boot_block_locked);
    b.wait(b.s.t_lockout_us);
    b.code6(0x10);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_UINT32(0, b.c.chip_erases);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0]);
    ASSERT_CLEAN(b.c);
}

/* W29C020C.pdf p.8: the 6-byte entry AA/55/80/AA/55/60, Pause 10 uS, DA/45 at
 * 00000/00001, FE at 00002 and 3FFF2 (no lockout), the exit, Pause 10 uS. */
void test_w29c020c_six_byte_product_id_entry(void) {
    Bench b(w29c020c());
    b.code6(0x60);
    b.wait(b.s.t_ida_us);
    TEST_ASSERT_EQUAL_HEX8(0xDA, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(0x45, b.read(0x00001));
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x45, b.read(0x20001), "note (2): A17 is not one of A1-A16");
    TEST_ASSERT_EQUAL_HEX8(0xFE, b.read(0x00002));
    TEST_ASSERT_EQUAL_HEX8(0xFE, b.read(0x3FFF2));
    b.code3(0xF0);
    b.wait(b.s.t_ida_us);
    TEST_ASSERT_FALSE(b.c.in_id_mode());
    ASSERT_CLEAN(b.c);
}

/* W29C020C.pdf p.5: /CE and /OE low, /WE high, A9 at VHH 12 V, A1-A17 low. */
void test_w29c020c_hardware_product_id(void) {
    Bench b(w29c020c());
    b.d.a9(12000);
    TEST_ASSERT_EQUAL_HEX8(0xDA, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(0x45, b.read(0x00001));
    b.d.a9(0);
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------------------------ SST29EE010 */

/* SST29EE010.pdf p.2 Write and p.6 Table 4: AA/55/A0, then 1 to 128 bytes;
 * the load ends T_BLCO after the last byte, then T_WC. p.3: shipped with SDP
 * off; DATA polling and the toggle bit. */
void test_sst29ee010_page_write(void) {
    Bench b(sst29ee010());
    TEST_ASSERT_FALSE(b.c.sdp_enabled);
    b.code3(0xA0);
    b.bytes(0x1FF80, 0x01, 128);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.read(0x1FFFF) & 0x80, "p.2: the load is a write operation: polling");
    b.wait(b.s.t_load_end_us + 1);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x1FFFF) & 0x80); /* 0x80 complemented */
    TEST_ASSERT_NOT_EQUAL(b.read(0x1FF80) & 0x40, b.read(0x1FF80) & 0x40);
    b.wait(b.s.t_wc_us);
    b.assert_bytes(0x1FF80, 0x01, 128);
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    ASSERT_CLEAN(b.c);
}

/* SST29EE010.pdf p.2: "The page to be loaded is determined by the page
 * address of the last byte loaded"; "Any byte not loaded with user data will
 * be written to FFH." */
void test_sst29ee010_page_from_the_last_byte(void) {
    Bench b(sst29ee010());
    memset(b.c.mem.data(), 0x00, 0x100);
    b.byte(0x00011, 0x11);
    b.byte(0x00090, 0x22);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.c.mem[0x0011], "page 0 does not change");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x11, b.c.mem[0x0091], "the first byte goes to the page of the last byte");
    TEST_ASSERT_EQUAL_HEX8(0x22, b.c.mem[0x0090]);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.c.mem[0x0081], "a byte not loaded is FFH");
    ASSERT_CLEAN(b.c);
}

/* SST29EE010.pdf p.3: with SDP on, a write without the code puts the part in
 * a non-accessible state for about 300 us. Nothing is written. */
void test_sst29ee010_protected_write_stores_nothing(void) {
    Bench b(sst29ee010());
    b.c.sdp_enabled = true;
    b.bytes(0x0100, 0x00, 16);
    b.wait(b.s.t_load_end_us + 1);
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    b.wait(b.s.t_protected_us);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0101]);
    ASSERT_CLEAN(b.c);
}

/* SST29EE010.pdf p.6 Table 4 and p.20 Figure 16: the 6-byte disable code,
 * wait T_BLCO, wait T_WC: SDP disabled. */
void test_sst29ee010_sdp_disable(void) {
    Bench b(sst29ee010());
    b.c.sdp_enabled = true;
    b.code6(0x20);
    b.wait_cycle();
    TEST_ASSERT_FALSE(b.c.sdp_enabled);
    ASSERT_CLEAN(b.c);
}

/* SST29EE010.pdf p.6 Table 4 and p.22 Figure 18: the 6-byte chip erase, wait
 * T_SCE (p.11: 20 ms). p.3: during the erase only the toggle bit is valid. */
void test_sst29ee010_chip_erase(void) {
    Bench b(sst29ee010());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.code6(0x10);
    TEST_ASSERT_NOT_EQUAL(b.read(0) & 0x40, b.read(0) & 0x40);
    b.wait(b.s.t_erase_us);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.chip_erases);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1FFFF]);
    ASSERT_CLEAN(b.c);
}

/* SST29EE010.pdf p.6 Table 4: ID entry AA/55/90 or AA/55/80/AA/55/60, exit
 * AA/55/F0; p.11 T_IDA 10 us; notes 1: A14-A1 = 0, BF at A0 = 0, 07 at
 * A0 = 1 (A15 and A16 don't care). */
void test_sst29ee010_software_product_id(void) {
    Bench b(sst29ee010());
    b.code3(0x90);
    b.wait(b.s.t_ida_us);
    TEST_ASSERT_EQUAL_HEX8(0xBF, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(0x07, b.read(0x18001));
    b.code3(0xF0);
    b.wait(b.s.t_ida_us);
    b.code6(0x60);
    b.wait(b.s.t_ida_us);
    TEST_ASSERT_EQUAL_HEX8(0x07, b.read(0x00001));
    b.code3(0xF0);
    b.wait(b.s.t_ida_us);
    TEST_ASSERT_FALSE(b.c.in_id_mode());
    ASSERT_CLEAN(b.c);
}

/* SST29EE010.pdf p.4: the product ID is accessed by software only. A9 at a
 * high voltage selects nothing (the socket records stray_hv). */
void test_sst29ee010_has_no_hardware_product_id(void) {
    Bench b(sst29ee010());
    TEST_ASSERT_EQUAL_HEX8(0, b.c.high_voltage_pins());
    b.c.mem[0] = 0x33;
    b.d.a9(12000);
    TEST_ASSERT_EQUAL_HEX8(0x33, b.read(0x00000));
    b.d.a9(0);
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------------------- negative tests */

/* t_wc_write: a byte during the program cycle (AT29C010A.pdf p.2). */
void test_page_flash_rule_t_wc_write(void) {
    Bench b(at29c010a());
    b.bytes(0x0000, 0x00, 128);
    b.wait(b.s.t_load_end_us + 1);
    b.byte(0x0100, 0x00);
    ASSERT_ONLY_RULE(b.c, "t_wc_write", "AT29C010A.pdf p.2");
}

/* t_wc_write during the chip erase cites the erase page (W29C020C.pdf p.7). */
void test_page_flash_rule_t_wc_write_during_the_erase(void) {
    Bench b(w29c020c());
    b.code6(0x10);
    b.byte(0x0100, 0x00);
    ASSERT_ONLY_RULE(b.c, "t_wc_write", "W29C020C.pdf p.7");
}

/* t_blc: the next byte 150 us after the rise, between T_BLC (100 us) and
 * T_BLCO (200 us) (SST29EE010.pdf p.2, p.11). */
void test_page_flash_rule_t_blc(void) {
    Bench b(sst29ee010());
    b.byte(0x0000, 0x01);
    b.d.wait(150);
    b.byte(0x0001, 0x02);
    ASSERT_ONLY_RULE(b.c, "t_blc", "SST29EE010.pdf p.2");
}

/* page_leave: a byte of another sector in the load (AT29C010A.pdf p.2). */
void test_page_flash_rule_page_leave(void) {
    Bench b(at29c010a());
    b.bytes(0x0000, 0x00, 128);
    b.byte(0x0080, 0x00);
    ASSERT_ONLY_RULE(b.c, "page_leave", "AT29C010A.pdf p.2");
}

/* sector_not_full: 64 bytes of a sector (AT29C010A.pdf p.2, p.9 note 3). */
void test_page_flash_rule_sector_not_full(void) {
    Bench b(at29c010a());
    b.bytes(0x0000, 0x00, 64);
    b.wait_cycle();
    ASSERT_ONLY_RULE(b.c, "sector_not_full", "AT29C010A.pdf p.2");
    TEST_ASSERT_NOT_EQUAL_MESSAGE(0xFF, b.c.mem[0x0070], "a byte not loaded is indeterminate");
}

/* sector_not_full: the enable code with no sector (AT29C010A.pdf p.10
 * note 4: "128 bytes of data MUST BE loaded"). */
void test_page_flash_rule_sector_not_full_after_the_code(void) {
    Bench b(at29c010a());
    b.code3(0xA0);
    b.wait_cycle();
    ASSERT_ONLY_RULE(b.c, "sector_not_full", "AT29C010A.pdf p.10 note 4");
}

/* disable_data: a data byte after the disable code (W29C020C.pdf p.6). */
void test_page_flash_rule_disable_data(void) {
    Bench b(w29c020c());
    b.code6(0x20);
    b.byte(0x0100, 0x12);
    b.wait_cycle();
    ASSERT_ONLY_RULE(b.c, "disable_data", "W29C020C.pdf p.6");
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0100]);
}

/* id_pause: a read right after the ID entry (AT29C010A.pdf p.12). */
void test_page_flash_rule_id_pause(void) {
    Bench b(at29c010a());
    b.code3(0x90);
    b.read(0x00000);
    ASSERT_ONLY_RULE(b.c, "id_pause", "AT29C010A.pdf p.12");
}

/* id_pause: a write right after the ID exit (W29C020C.pdf p.8). */
void test_page_flash_rule_id_pause_after_the_exit(void) {
    Bench b(w29c020c());
    b.code3(0x90);
    b.wait(b.s.t_ida_us);
    b.code3(0xF0);
    b.code3(0xA0);
    ASSERT_ONLY_RULE(b.c, "id_pause", "W29C020C.pdf p.8");
}

/* lockout_pause: a read right after the lockout command
 * (AT29C010A.pdf p.12: PAUSE 20 mS). */
void test_page_flash_rule_lockout_pause(void) {
    Bench b(at29c010a());
    b.code6(0x40);
    b.byte(0x00000, 0x00);
    b.read(0x00000);
    ASSERT_ONLY_RULE(b.c, "lockout_pause", "AT29C010A.pdf p.12 Boot Block Lockout");
}

/* id_address: a product ID read with A8 high (SST29EE010.pdf p.6 Table 4
 * note 1). */
void test_page_flash_rule_id_address(void) {
    Bench b(sst29ee010());
    b.code3(0x90);
    b.wait(b.s.t_ida_us);
    b.read(0x00100);
    ASSERT_ONLY_RULE(b.c, "id_address", "SST29EE010.pdf p.6");
}

/* id_mode_data: a data byte in product ID mode (AT29C010A.pdf p.12). */
void test_page_flash_rule_id_mode_data(void) {
    Bench b(at29c010a());
    b.code3(0x90);
    b.wait(b.s.t_ida_us);
    b.byte(0x0100, 0x12);
    b.wait_cycle();
    ASSERT_ONLY_RULE(b.c, "id_mode_data", "AT29C010A.pdf p.12");
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0100]);
}

/* vh_level: A9 at 11 V for the hardware ID (AT29C010A.pdf p.5 note 3). */
void test_page_flash_rule_vh_level(void) {
    Bench b(at29c010a());
    b.d.a9(11000);
    b.read(0x00000);
    ASSERT_ONLY_RULE(b.c, "vh_level", "AT29C010A.pdf p.5");
}

/* hw_id_address: A9 at VH with A8 high (W29C020C.pdf p.5: A1-A17 low). */
void test_page_flash_rule_hw_id_address(void) {
    Bench b(w29c020c());
    b.d.a9(12000);
    b.read(0x00100);
    ASSERT_ONLY_RULE(b.c, "hw_id_address", "W29C020C.pdf p.5");
}

/* hv_abs: A9 at 13 V (AT29C010A.pdf p.4, p.5 note 3). The read also has A9
 * outside VH. */
void test_page_flash_rule_hv_abs(void) {
    Bench b(at29c010a());
    b.d.a9(13000);
    ASSERT_ONLY_RULE(b.c, "hv_abs", "AT29C010A.pdf p.4");
}

void run_page_flash_tests(void) {
    RUN_TEST(test_at29c010a_read);
    RUN_TEST(test_at29c010a_sector_write_we_controlled);
    RUN_TEST(test_at29c010a_sector_write_ce_controlled);
    RUN_TEST(test_at29c010a_write_inhibit_with_oe_low);
    RUN_TEST(test_at29c010a_data_polling);
    RUN_TEST(test_at29c010a_toggle_bit);
    RUN_TEST(test_at29c010a_sdp_enable_with_a_sector);
    RUN_TEST(test_at29c010a_protected_write_stores_nothing);
    RUN_TEST(test_at29c010a_sdp_disable_with_a_sector);
    RUN_TEST(test_at29c010a_unfinished_prefix_is_a_write);
    RUN_TEST(test_at29c010a_boot_block_lockout);
    RUN_TEST(test_at29c010a_lockout_detection);
    RUN_TEST(test_at29c010a_software_product_id);
    RUN_TEST(test_at29c010a_hardware_product_id);
    RUN_TEST(test_w29c020c_page_write);
    RUN_TEST(test_w29c020c_protected_write_starts_nothing);
    RUN_TEST(test_w29c020c_sdp_disable);
    RUN_TEST(test_w29c020c_chip_erase);
    RUN_TEST(test_w29c020c_boot_block_lockout_disables_the_chip_erase);
    RUN_TEST(test_w29c020c_six_byte_product_id_entry);
    RUN_TEST(test_w29c020c_hardware_product_id);
    RUN_TEST(test_sst29ee010_page_write);
    RUN_TEST(test_sst29ee010_page_from_the_last_byte);
    RUN_TEST(test_sst29ee010_protected_write_stores_nothing);
    RUN_TEST(test_sst29ee010_sdp_disable);
    RUN_TEST(test_sst29ee010_chip_erase);
    RUN_TEST(test_sst29ee010_software_product_id);
    RUN_TEST(test_sst29ee010_has_no_hardware_product_id);
    RUN_TEST(test_page_flash_rule_t_wc_write);
    RUN_TEST(test_page_flash_rule_t_wc_write_during_the_erase);
    RUN_TEST(test_page_flash_rule_t_blc);
    RUN_TEST(test_page_flash_rule_page_leave);
    RUN_TEST(test_page_flash_rule_sector_not_full);
    RUN_TEST(test_page_flash_rule_sector_not_full_after_the_code);
    RUN_TEST(test_page_flash_rule_disable_data);
    RUN_TEST(test_page_flash_rule_id_pause);
    RUN_TEST(test_page_flash_rule_id_pause_after_the_exit);
    RUN_TEST(test_page_flash_rule_lockout_pause);
    RUN_TEST(test_page_flash_rule_id_address);
    RUN_TEST(test_page_flash_rule_id_mode_data);
    RUN_TEST(test_page_flash_rule_vh_level);
    RUN_TEST(test_page_flash_rule_hw_id_address);
    RUN_TEST(test_page_flash_rule_hv_abs);
}
