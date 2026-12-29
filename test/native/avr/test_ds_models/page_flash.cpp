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
 *
 * "Note 0550B" is the Atmel "Software Chip Erase" application note,
 * Memory_Datasheets/04/Atmel_AT29_Software_Chip_Erase_0550B.pdf.
 */

#include <unity.h>

#include <string.h>

#include <string>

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
    /* One full page as the datasheet flow loads it: AA/55/A0 first when SDP
     * is on. */
    void page(uint32_t base, uint8_t seed) {
        if (c.sdp_enabled) {
            code3(0xA0);
        }
        bytes(base, seed, s.page_size);
    }
    /* The product ID entry that the part documents (the 6-byte entry when
     * it has no AA/55/90), then the pause. */
    void id_entry() {
        if (s.no_short_id_entry) {
            code6(0x60);
        } else {
            code3(0x90);
        }
        wait(s.t_ida_us);
    }
    void id_exit() {
        code3(0xF0);
        wait(s.t_ida_us);
    }
};

/* The reference flows. Each runs one function of a part as its datasheet
 * draws it. The model records no violation. */

/* A full page at the top of the part (A from the highest address line), as
 * the datasheet flow loads it. DATA polling: I/O7 is the complement of the
 * last byte during the cycle. */
void ref_page_write(const PageFlashSpec& spec) {
    Bench b(spec);
    const uint32_t base = spec.size - spec.page_size;
    b.page(base, 0x5A);
    b.wait(spec.t_load_end_us + 1);
    const uint8_t last = (uint8_t)(0x5A + spec.page_size - 1);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE((uint8_t)(~last & 0x80), b.read(spec.size - 1) & 0x80, "I/O7 during the cycle");
    b.wait(spec.t_wc_us);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    b.assert_bytes(base, 0x5A, spec.page_size);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* SDP off: AA/55/A0 and a page write the page and turn SDP on. With SDP on,
 * a page without the code stores nothing. The part is busy for
 * t_protected (0: no cycle starts). */
void ref_sdp_enable_and_protected_write(const PageFlashSpec& spec) {
    Bench b(spec);
    b.c.sdp_enabled = false;
    b.code3(0xA0);
    b.bytes(0x0000, 0x10, spec.page_size);
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    b.assert_bytes(0x0000, 0x10, spec.page_size);
    b.bytes(spec.page_size, 0x20, spec.page_size);
    b.wait(spec.t_load_end_us + 1);
    TEST_ASSERT_EQUAL_MESSAGE(spec.t_protected_us == 0, b.c.idle(b.d.t), "busy only for t_protected");
    b.wait(spec.t_protected_us);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.c.mem[spec.page_size], "nothing is written");
    TEST_ASSERT_EQUAL_UINT32(1, b.c.pages_stored);
    ASSERT_CLEAN(b.c);
}

/* The 6-byte disable code (and the page of data where the flow has it). SDP
 * is off at the end of the cycle. */
void ref_sdp_disable(const PageFlashSpec& spec) {
    Bench b(spec);
    b.c.sdp_enabled = true;
    b.code6(0x20);
    if (spec.disable_takes_data) {
        b.bytes(0x0100 % spec.size, 0x30, spec.page_size);
    }
    b.wait_cycle();
    TEST_ASSERT_FALSE(b.c.sdp_enabled);
    if (spec.disable_takes_data) {
        b.assert_bytes(0x0100 % spec.size, 0x30, spec.page_size);
    }
    ASSERT_CLEAN(b.c);
}

/* The 6-byte chip erase: the toggle bit during the erase, then every byte is
 * FFh. SDP does not change (note 0550B p.1). */
void ref_chip_erase(const PageFlashSpec& spec) {
    Bench b(spec);
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    const bool sdp = b.c.sdp_enabled;
    b.code6(0x10);
    TEST_ASSERT_NOT_EQUAL(b.read(0) & 0x40, b.read(0) & 0x40);
    b.wait(spec.t_erase_us);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.chip_erases);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[spec.size - 1]);
    TEST_ASSERT_EQUAL_MESSAGE(sdp, b.c.sdp_enabled, "the chip erase does not change SDP");
    ASSERT_CLEAN(b.c);
}

/* The product ID entry, the codes at A0 = 0 and 1 (the bits above the mask
 * do not care), FE at the lock status bytes, the exit. */
void ref_software_product_id(const PageFlashSpec& spec) {
    Bench b(spec);
    b.c.mem[0] = 0x12;
    b.id_entry();
    TEST_ASSERT_TRUE(b.c.in_id_mode());
    TEST_ASSERT_EQUAL_HEX8(spec.manufacturer_id, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(spec.device_id, b.read(0x00001));
    const uint32_t above = (spec.id_mask + 2) % spec.size; /* the first bit above the mask, 0 if none */
    TEST_ASSERT_EQUAL_HEX8(spec.device_id, b.read(above | 1));
    if (spec.has_boot_blocks) {
        TEST_ASSERT_EQUAL_HEX8(0xFE, b.read(0x00002));
        TEST_ASSERT_EQUAL_HEX8(0xFE, b.read(spec.size - 14));
    }
    b.id_exit();
    TEST_ASSERT_FALSE(b.c.in_id_mode());
    TEST_ASSERT_EQUAL_HEX8(0x12, b.read(0x00000));
    TEST_ASSERT_EQUAL_UINT32(0, b.c.write_cycles);
    ASSERT_CLEAN(b.c);
}

/* A9 at VH (12 V), /CE and /OE low, /WE high, the other address bits low. */
void ref_hardware_product_id(const PageFlashSpec& spec) {
    Bench b(spec);
    TEST_ASSERT_TRUE(b.c.high_voltage_pins() & HV_A9);
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(spec.manufacturer_id, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(spec.device_id, b.read(0x00001));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* The lockout of each boot block (7 bytes, then the pause): a page in a
 * locked block does not change, the page after it does. The lock status
 * bytes give FF. The chip erase does nothing. */
void ref_boot_block_lockout(const PageFlashSpec& spec, uint32_t upper_address) {
    Bench b(spec);
    const uint32_t bb = spec.boot_block_size;
    b.code6(0x40);
    b.byte(0x00000, 0x00);
    TEST_ASSERT_TRUE(b.c.lower_boot_block_locked);
    b.wait(spec.t_lockout_us);
    b.page(bb - spec.page_size, 0x5A);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.c.mem[bb - spec.page_size], "the last page of the block is locked");
    b.page(bb, 0x5A);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x5A, b.c.mem[bb], "the first page after the block is programmed");
    b.code6(0x40);
    b.byte(upper_address, 0xFF);
    TEST_ASSERT_TRUE(b.c.upper_boot_block_locked);
    b.wait(spec.t_lockout_us);
    b.page(spec.size - bb, 0x5A);
    b.wait_cycle();
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.c.mem[spec.size - bb], "the first page of the upper block is locked");
    b.id_entry();
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x00002));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(spec.size - 14));
    b.id_exit();
    b.code6(0x10);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, b.c.chip_erases, "a lockout disables the chip erase");
    ASSERT_CLEAN(b.c);
}

/* A part whose bytes not loaded go to FFh: half a page, then the cycle. */
void ref_bytes_not_loaded_read_ff(const PageFlashSpec& spec) {
    Bench b(spec);
    memset(b.c.mem.data(), 0x00, spec.page_size);
    if (b.c.sdp_enabled) {
        b.code3(0xA0);
    }
    b.bytes(0x0000, 0x40, spec.page_size / 2);
    b.wait_cycle();
    b.assert_bytes(0x0000, 0x40, spec.page_size / 2);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[spec.page_size - 1]);
    ASSERT_CLEAN(b.c);
}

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
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0x1F, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(0xD5, b.read(0x00001));
    b.d.a9(LOGIC_LOW);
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
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0xDA, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(0x45, b.read(0x00001));
    b.d.a9(LOGIC_LOW);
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
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0x33, b.read(0x00000));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}


/* AT29C010A.pdf p.4: the optional chip erase, "see Software Chip Erase
 * application note". Note 0550B p.1: AA/55/80/AA/55/10, tEC 20 ms max. */
void test_at29c010a_chip_erase(void) {
    ref_chip_erase(at29c010a());
}

/* ------------------------------------------------------------- AT29C256 */

/* Memory_Datasheets/08/AT29C256.pdf p.2, p.7: 64 bytes of a page (A6-A14), t_BLC 150 us, t_WC
 * 10 ms. p.3: DATA polling. Shipped with SDP off (p.2). */
void test_at29c256_page_write(void) {
    ref_page_write(at29c256());
}

/* Memory_Datasheets/08/AT29C256.pdf p.8 and p.3: AA/55/A0 and a page turn SDP on. A page with no
 * code starts the timers for t_WC and writes nothing. */
void test_at29c256_sdp_enable_and_protected_write(void) {
    ref_sdp_enable_and_protected_write(at29c256());
}

/* Memory_Datasheets/08/AT29C256.pdf p.8: the disable code, then the 64 bytes of a page (note 4). */
void test_at29c256_sdp_disable_with_a_page(void) {
    ref_sdp_disable(at29c256());
}

/* Memory_Datasheets/08/AT29C256.pdf p.3 and note 0550B p.1: the 6-byte chip erase. p.1 gives
 * 10 ms. */
void test_at29c256_chip_erase(void) {
    ref_chip_erase(at29c256());
}

/* Memory_Datasheets/08/AT29C256.pdf p.4 Operating Modes, High Voltage Chip Erase: /CE low, /OE at
 * VH (12.0 V +-0.5 V, note 3), /WE low. The file gives no time. */
void test_at29c256_chip_erase_with_oe_at_vh(void) {
    Bench b(at29c256());
    TEST_ASSERT_EQUAL_HEX8(HV_A9 | HV_OE, b.c.high_voltage_pins());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.d.oe_hv(VPE);
    b.byte(0x1234, 0xFF);
    b.d.oe_hv(LOGIC_LOW);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.hv_erases);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x7FFF]);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, b.c.write_cycles, "the byte is not a page load");
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/08/AT29C256.pdf p.10: AA/55/90, PAUSE 10 mS, 1F/DC (note 5), A1-A14 low. */
void test_at29c256_software_product_id(void) {
    ref_software_product_id(at29c256());
}

/* Memory_Datasheets/08/AT29C256.pdf p.4: A9 at VH, A1-A14 low. */
void test_at29c256_hardware_product_id(void) {
    ref_hardware_product_id(at29c256());
}

/* ------------------------------------------------------------ AT29LV256 */

/* Memory_Datasheets/08/AT29LV256.pdf p.2, p.7: AA/55/A0 before each 64-byte sector (the part
 * has no other write), t_WC 20 ms. */
void test_at29lv256_sector_write(void) {
    Bench b(at29lv256());
    TEST_ASSERT_TRUE_MESSAGE(b.c.sdp_enabled, "p.2: only programmed with the SDP feature");
    ref_page_write(at29lv256());
}

/* Memory_Datasheets/08/AT29LV256.pdf p.2: a write without the code starts the timers for t_WC.
 * No data is written. */
void test_at29lv256_write_without_the_code_stores_nothing(void) {
    Bench b(at29lv256());
    b.bytes(0x0400, 0x20, 64);
    b.wait(b.s.t_load_end_us + 1);
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    b.wait(b.s.t_wc_us);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0400]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/08/AT29LV256.pdf p.2 and p.7 give no disable code: AA/55/80/AA/55/20 is not a
 * command. The bytes are a load without the code (in two sectors): SDP stays
 * on and nothing is written. */
void test_at29lv256_has_no_sdp_disable(void) {
    Bench b(at29lv256());
    b.code6(0x20);
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x5555]);
    ASSERT_ONLY_RULE(b.c, "page_leave", "Memory_Datasheets/08/AT29LV256.pdf p.2");
}

/* Memory_Datasheets/08/AT29LV256.pdf p.2: "Any byte that is not loaded ... will be erased to read
 * FFh" (p.7 note 3 says indeterminate; the model takes FFh). */
void test_at29lv256_bytes_not_loaded_read_ff(void) {
    ref_bytes_not_loaded_read_ff(at29lv256());
}

/* Memory_Datasheets/08/AT29LV256.pdf p.3 and note 0550B p.1: the 6-byte chip erase. */
void test_at29lv256_chip_erase(void) {
    ref_chip_erase(at29lv256());
}

/* Memory_Datasheets/08/AT29LV256.pdf p.9: AA/55/90, PAUSE 20 mS, 1F/BC (note 5). */
void test_at29lv256_software_product_id(void) {
    ref_software_product_id(at29lv256());
}

/* Memory_Datasheets/08/AT29LV256.pdf p.4: A9 at VH; p.3 rates A9 at 13.5 V. */
void test_at29lv256_hardware_product_id(void) {
    ref_hardware_product_id(at29lv256());
}

/* ------------------------------------------------------------- AT29C020 */

/* Memory_Datasheets/09/AT29C020.pdf p.2, p.7: 256 bytes of a sector (A8-A17). */
void test_at29c020_sector_write(void) {
    ref_page_write(at29c020());
}

/* Memory_Datasheets/09/AT29C020.pdf p.8, p.2-3. */
void test_at29c020_sdp_enable_and_protected_write(void) {
    ref_sdp_enable_and_protected_write(at29c020());
}

/* Memory_Datasheets/09/AT29C020.pdf p.8 note 4: 256 bytes after the disable code. */
void test_at29c020_sdp_disable_with_a_sector(void) {
    ref_sdp_disable(at29c020());
}

/* Memory_Datasheets/09/AT29C020.pdf p.3 and note 0550B p.1. */
void test_at29c020_chip_erase(void) {
    ref_chip_erase(at29c020());
}

/* Memory_Datasheets/09/AT29C020.pdf p.3: two 8K boot blocks; p.10: 00 to 00000H, FF to FFFFFH
 * (3FFFFH on the pins), PAUSE 10 mS; p.4: FF at 00002 and FFFF2H. */
void test_at29c020_boot_block_lockout(void) {
    ref_boot_block_lockout(at29c020(), 0x3FFFF);
}

/* Memory_Datasheets/09/AT29C020.pdf p.10: 1F/DA, A1-A17 low; p.4: FE at 00002 and 3FFF2. */
void test_at29c020_software_product_id(void) {
    ref_software_product_id(at29c020());
}

/* Memory_Datasheets/09/AT29C020.pdf p.4. */
void test_at29c020_hardware_product_id(void) {
    ref_hardware_product_id(at29c020());
}

/* ------------------------------------------------------------ AT29C040A */

/* Memory_Datasheets/09/AT29C040A.pdf p.2, p.9: 256 bytes of a sector (A8-A18). */
void test_at29c040a_sector_write(void) {
    ref_page_write(at29c040a());
}

/* Memory_Datasheets/09/AT29C040A.pdf p.2: bytes not loaded read FFH (p.9 note 3: indeterminate;
 * the model takes FFH). */
void test_at29c040a_bytes_not_loaded_read_ff(void) {
    ref_bytes_not_loaded_read_ff(at29c040a());
}

/* Memory_Datasheets/09/AT29C040A.pdf p.10, p.3. */
void test_at29c040a_sdp_enable_and_protected_write(void) {
    ref_sdp_enable_and_protected_write(at29c040a());
}

/* Memory_Datasheets/09/AT29C040A.pdf p.10: LOAD DATA TO PAGE (256 BYTES) after the disable code. */
void test_at29c040a_sdp_disable_with_a_sector(void) {
    ref_sdp_disable(at29c040a());
}

/* Memory_Datasheets/09/AT29C040A.pdf p.3 and note 0550B p.1. */
void test_at29c040a_chip_erase(void) {
    ref_chip_erase(at29c040a());
}

/* Memory_Datasheets/09/AT29C040A.pdf p.4: two 16K boot blocks; p.12: the 7th byte FF to FFFFFH
 * (7FFFFH on the pins), PAUSE 10 mS. */
void test_at29c040a_boot_block_lockout_of_16k(void) {
    ref_boot_block_lockout(at29c040a(), 0x7FFFF);
}

/* Memory_Datasheets/09/AT29C040A.pdf p.12: 1F/A4, A1-A18 low; p.4: FE at 00002 and 7FFF2. */
void test_at29c040a_software_product_id(void) {
    ref_software_product_id(at29c040a());
}

/* Memory_Datasheets/09/AT29C040A.pdf p.5. */
void test_at29c040a_hardware_product_id(void) {
    ref_hardware_product_id(at29c040a());
}

/* ------------------------------------------------------------- AT29C512 */

/* Memory_Datasheets/09/AT29C512.pdf p.2, p.7: 128 bytes of a sector (A7-A15). */
void test_at29c512_sector_write(void) {
    ref_page_write(at29c512());
}

/* Memory_Datasheets/09/AT29C512.pdf p.8, p.3. */
void test_at29c512_sdp_enable_and_protected_write(void) {
    ref_sdp_enable_and_protected_write(at29c512());
}

/* Memory_Datasheets/09/AT29C512.pdf p.8: LOAD DATA TO PAGE (128 BYTES) after the disable code. */
void test_at29c512_sdp_disable_with_a_sector(void) {
    ref_sdp_disable(at29c512());
}

/* Memory_Datasheets/09/AT29C512.pdf p.3 and note 0550B p.1. */
void test_at29c512_chip_erase(void) {
    ref_chip_erase(at29c512());
}

/* Memory_Datasheets/09/AT29C512.pdf p.10: 1F/5D, A1-A15 low. No boot blocks. */
void test_at29c512_software_product_id(void) {
    ref_software_product_id(at29c512());
}

/* Memory_Datasheets/09/AT29C512.pdf p.4. */
void test_at29c512_hardware_product_id(void) {
    ref_hardware_product_id(at29c512());
}

/* ------------------------------------------- W29C010M and W29EE011 */

/* Memory_Datasheets/10/W29C010M.pdf p.3, p.6: shipped with SDP on; AA/55/A0, then the bytes of a
 * page; the load ends TBLCO (300 us, p.11) after the last byte. */
void test_w29c010m_page_write(void) {
    ref_page_write(w29c010m());
}

/* Memory_Datasheets/10/W29C010M.pdf p.3: a byte not loaded is erased to FFh. */
void test_w29c010m_bytes_not_loaded_read_ff(void) {
    ref_bytes_not_loaded_read_ff(w29c010m());
}

/* Memory_Datasheets/10/W29C010M.pdf p.3: with SDP on, a load without the code is not activated. */
void test_w29c010m_sdp_enable_and_protected_write(void) {
    ref_sdp_enable_and_protected_write(w29c010m());
}

/* Memory_Datasheets/10/W29C010M.pdf p.6: the 6-byte disable code, no data. */
void test_w29c010m_sdp_disable(void) {
    ref_sdp_disable(w29c010m());
}

/* Memory_Datasheets/10/W29C010M.pdf p.7: the 6-byte chip erase, Pause 50 mS. */
void test_w29c010m_chip_erase(void) {
    ref_chip_erase(w29c010m());
}

/* Memory_Datasheets/10/W29C010M.pdf p.8: the 6-byte entry (the only one), DA/C1, Pause 10 uS. */
void test_w29c010m_six_byte_product_id_entry(void) {
    ref_software_product_id(w29c010m());
}

/* Memory_Datasheets/10/W29C010M.pdf p.5: A9 at VHH 12 V. */
void test_w29c010m_hardware_product_id(void) {
    ref_hardware_product_id(w29c010m());
}

/* ------------------------------------------- W29C010 */

/* Memory_Datasheets/10/W29C010.pdf p.3, p.11: page write, 128-byte load, TBLCO 300 uS. */
void test_w29c010_page_write(void) {
    ref_page_write(w29c010());
}

/* Memory_Datasheets/10/W29C010.pdf p.3: a byte not loaded is erased to FFh. */
void test_w29c010_bytes_not_loaded_read_ff(void) {
    ref_bytes_not_loaded_read_ff(w29c010());
}

/* Memory_Datasheets/10/W29C010.pdf p.3, p.6: shipped with SDP on; a load
 * with no 3-byte code is not activated. */
void test_w29c010_sdp_enable_and_protected_write(void) {
    ref_sdp_enable_and_protected_write(w29c010());
}

/* Memory_Datasheets/10/W29C010.pdf p.6: the 6-byte SDP disable code. */
void test_w29c010_sdp_disable(void) {
    ref_sdp_disable(w29c010());
}

/* Memory_Datasheets/10/W29C010.pdf p.4, p.7: the 6-byte chip erase, Pause 50 mS. */
void test_w29c010_chip_erase(void) {
    ref_chip_erase(w29c010());
}

/* Memory_Datasheets/10/W29C010.pdf p.8 note (5): the 3-byte entry
 * AA/55/90, Pause 10 mS, DA/C1. */
void test_w29c010_three_byte_product_id_entry(void) {
    ref_software_product_id(w29c010());
}

/* Memory_Datasheets/10/W29C010.pdf p.8: the 6-byte entry AA/55/80/AA/55/60,
 * Pause 10 mS, DA/C1 at 00000/00001 (note (2): A1-A16 low), the exit. */
void test_w29c010_six_byte_product_id_entry(void) {
    Bench b(w29c010());
    b.code6(0x60);
    b.wait(b.s.t_ida_us);
    TEST_ASSERT_EQUAL_HEX8(0xDA, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(0xC1, b.read(0x00001));
    b.id_exit();
    TEST_ASSERT_FALSE(b.c.in_id_mode());
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/10/W29C010.pdf p.4, p.5: A9 at VHH 12 V. */
void test_w29c010_hardware_product_id(void) {
    ref_hardware_product_id(w29c010());
}

/* Memory_Datasheets/10/W29EE011.pdf p.3, p.6, p.11: as the W29C010M. */
void test_w29ee011_page_write(void) {
    ref_page_write(w29ee011());
}

/* Memory_Datasheets/10/W29EE011.pdf p.3. */
void test_w29ee011_sdp_enable_and_protected_write(void) {
    ref_sdp_enable_and_protected_write(w29ee011());
}

/* Memory_Datasheets/10/W29EE011.pdf p.6. */
void test_w29ee011_sdp_disable(void) {
    ref_sdp_disable(w29ee011());
}

/* Memory_Datasheets/10/W29EE011.pdf p.7. */
void test_w29ee011_chip_erase(void) {
    ref_chip_erase(w29ee011());
}

/* Memory_Datasheets/10/W29EE011.pdf p.4, p.8: "a six-byte command sequence", DA/C1. */
void test_w29ee011_six_byte_product_id_entry(void) {
    ref_software_product_id(w29ee011());
}

/* Memory_Datasheets/10/W29EE011.pdf p.5. */
void test_w29ee011_hardware_product_id(void) {
    ref_hardware_product_id(w29ee011());
}

/* -------------------------------------------------------------- W29C040 */

/* Memory_Datasheets/10/W29C040.pdf p.3: 256 bytes of a page (A8-A18), shipped with SDP on. */
void test_w29c040_page_write(void) {
    ref_page_write(w29c040());
}

/* Memory_Datasheets/10/W29C040.pdf p.3. */
void test_w29c040_sdp_enable_and_protected_write(void) {
    ref_sdp_enable_and_protected_write(w29c040());
}

/* Memory_Datasheets/10/W29C040.pdf p.6. */
void test_w29c040_sdp_disable(void) {
    ref_sdp_disable(w29c040());
}

/* Memory_Datasheets/10/W29C040.pdf p.7. */
void test_w29c040_chip_erase(void) {
    ref_chip_erase(w29c040());
}

/* Memory_Datasheets/10/W29C040.pdf p.4: two 16K boot blocks; p.9: the 7th byte of the last 16K is
 * FF to 3FFFFH. p.20: A4 changed it to 7FFFF. Both lock the upper block. */
void test_w29c040_boot_block_lockout_of_16k(void) {
    ref_boot_block_lockout(w29c040(), 0x3FFFF);
    ref_boot_block_lockout(w29c040(), 0x7FFFF);
}

/* Memory_Datasheets/10/W29C040.pdf p.8: AA/55/90 or the 6-byte entry, DA/46; FE at 00002 and
 * 7FFF2 (p.4). */
void test_w29c040_software_product_id(void) {
    ref_software_product_id(w29c040());
    Bench b(w29c040());
    b.code6(0x60);
    b.wait(b.s.t_ida_us);
    TEST_ASSERT_EQUAL_HEX8(0x46, b.read(0x00001));
    b.id_exit();
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/10/W29C040.pdf p.5: A9 at VHH, A1-A18 low. */
void test_w29c040_hardware_product_id(void) {
    ref_hardware_product_id(w29c040());
}

/* ------------------------------------------------------------- W29C512A */

/* Memory_Datasheets/10/W29C512A.pdf p.3: 128 bytes of a page (A7-A15), TBLC 150 us (p.11). */
void test_w29c512a_page_write(void) {
    ref_page_write(w29c512a());
}

/* Memory_Datasheets/10/W29C512A.pdf p.3. */
void test_w29c512a_sdp_enable_and_protected_write(void) {
    ref_sdp_enable_and_protected_write(w29c512a());
}

/* Memory_Datasheets/10/W29C512A.pdf p.6. */
void test_w29c512a_sdp_disable(void) {
    ref_sdp_disable(w29c512a());
}

/* Memory_Datasheets/10/W29C512A.pdf p.7. */
void test_w29c512a_chip_erase(void) {
    ref_chip_erase(w29c512a());
}

/* Memory_Datasheets/10/W29C512A.pdf p.8: either entry, DA/C8. */
void test_w29c512a_software_product_id(void) {
    ref_software_product_id(w29c512a());
}

/* Memory_Datasheets/10/W29C512A.pdf p.5. */
void test_w29c512a_hardware_product_id(void) {
    ref_hardware_product_id(w29c512a());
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

/* vh_level: A9 at VPP, not VH (VPE), for the hardware ID (AT29C010A.pdf p.5 note 3). */
void test_page_flash_rule_vh_level(void) {
    Bench b(at29c010a());
    b.d.a9(VPP);
    b.read(0x00000);
    ASSERT_ONLY_RULE(b.c, "vh_level", "AT29C010A.pdf p.5");
}

/* hw_id_address: A9 at VH with A8 high (W29C020C.pdf p.5: A1-A17 low). */
void test_page_flash_rule_hw_id_address(void) {
    Bench b(w29c020c());
    b.d.a9(VPE);
    b.read(0x00100);
    ASSERT_ONLY_RULE(b.c, "hw_id_address", "W29C020C.pdf p.5");
}

/* vh_level: /OE at VPP, not VH (VPE), for the chip erase (Memory_Datasheets/08/AT29C256.pdf
 * p.4). */
void test_page_flash_rule_vh_level_on_oe(void) {
    Bench b(at29c256());
    b.d.oe_hv(VPP);
    b.byte(0x0000, 0xFF);
    ASSERT_ONLY_RULE(b.c, "vh_level", "Memory_Datasheets/08/AT29C256.pdf p.4 Operating Modes");
}

/* id_entry_short: AA/55/90 on the W29EE011 (p.4, p.8: the 6-byte entry).
 * The three bytes are then data of one load at 5555 and 2AAA, so page_leave
 * (p.3) is also recorded. */
void test_page_flash_rule_id_entry_short(void) {
    Bench b(w29ee011());
    b.code3(0x90);
    TEST_ASSERT_FALSE(b.c.in_id_mode());
    ASSERT_RULE(b.c, "id_entry_short", "Memory_Datasheets/10/W29EE011.pdf p.4, p.8");
    ASSERT_RULE(b.c, "page_leave", "Memory_Datasheets/10/W29EE011.pdf p.3");
    TEST_ASSERT_EQUAL_UINT32(2, (uint32_t)b.c.violations.size());
}

/* Memory_Datasheets/08/AT29C256.pdf p.3: once VCC reaches the sense level,
 * the part times out 5 ms (typical) before a program. A page in that time
 * writes nothing. */
void test_at29c256_power_up_write_inhibit(void) {
    Bench b(at29c256());
    b.c.vcc_switched(false, b.d.t);
    b.c.vcc_switched(true, b.d.t);
    b.page(0x0000, 0x10);
    b.wait_cycle();
    ASSERT_RULE(b.c, "tPUW", "AT29C256.pdf p.3");
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0000]);
}

/* Memory_Datasheets/10/W29C512A.pdf p.10: TPU.READ 100 us. */
void test_w29c512a_power_up_read(void) {
    Bench b(w29c512a());
    b.c.vcc_switched(false, b.d.t);
    b.c.vcc_switched(true, b.d.t);
    b.read(0x0000);
    ASSERT_RULE(b.c, "tPUR", "W29C512A.pdf p.10");
}

/* ------------------------------------------------------- truth tables */

/* The truth-table adapter (truth_table.h) of a page-write flash.
 *   - The ID rows give A1-An = VIL: the address of every row is 0, A0 comes
 *     from the row.
 *   - step_us and pulse_us are 1 us. The setup, hold and pulse minimums of
 *     the AC write tables (tAS, tCS, tOES, tDS 0-50 ns, tWP 70-120 ns, tWPH
 *     100 ns) are shorter. The row has one byte, and the whole row is
 *     shorter than the shortest byte load cycle time (SST29EE010.pdf p.11
 *     TBLC 100 us max), so the load of the byte is still open at the end.
 *   - did: the part took the byte of the write cycle into a load
 *     (PageFlash::bytes_loaded), or it erased the array (chip_erases). */
static TruthAdapter page_flash_truth_adapter(const PageFlashSpec& spec) {
    TruthAdapter a;
    a.make = [&spec] { return std::unique_ptr<Chip>(new PageFlash(spec)); };
    a.address = 0x00000;
    a.step_us = 1;
    a.pulse_us = 1;
    a.seed = [](Chip& c, uint32_t at, uint8_t v) { static_cast<PageFlash&>(c).mem[at] = v; };
    a.cell = [](Chip& c, uint32_t at) { return static_cast<PageFlash&>(c).mem[at]; };
    a.did = [](Chip& c) {
        const PageFlash& f = static_cast<PageFlash&>(c);
        return f.bytes_loaded > 0 || f.chip_erases > 0;
    };
    a.id = [&spec](uint32_t at) { return (at & 1) ? spec.device_id : spec.manufacturer_id; };
    return a;
}

/* AT29C010A.pdf p.5 Operating Modes: every row that the check can run. */
void test_at29c010a_truth_table(void) {
    check_truth_table(at29c010a().truth, page_flash_truth_adapter(at29c010a()));
}

/* W29C020C.pdf p.5 Table of Operating Modes: every row that the check can run. */
void test_w29c020c_truth_table(void) {
    check_truth_table(w29c020c().truth, page_flash_truth_adapter(w29c020c()));
}

/* SST29EE010.pdf p.6 Table 3 Operation Modes Selection: every row that the check can run. */
void test_sst29ee010_truth_table(void) {
    check_truth_table(sst29ee010().truth, page_flash_truth_adapter(sst29ee010()));
}

/* Memory_Datasheets/08/AT29C256.pdf p.4 Operating Modes: every row that the check can run. */
void test_at29c256_truth_table(void) {
    check_truth_table(at29c256().truth, page_flash_truth_adapter(at29c256()));
}

/* Memory_Datasheets/08/AT29LV256.pdf p.4 Operating Modes: every row that the check can run. */
void test_at29lv256_truth_table(void) {
    check_truth_table(at29lv256().truth, page_flash_truth_adapter(at29lv256()));
}

/* Memory_Datasheets/09/AT29C020.pdf p.4 Operating Modes: every row that the check can run. */
void test_at29c020_truth_table(void) {
    check_truth_table(at29c020().truth, page_flash_truth_adapter(at29c020()));
}

/* Memory_Datasheets/09/AT29C040A.pdf p.5 Operating Modes: every row that the check can run. */
void test_at29c040a_truth_table(void) {
    check_truth_table(at29c040a().truth, page_flash_truth_adapter(at29c040a()));
}

/* Memory_Datasheets/09/AT29C512.pdf p.4 Operating Modes: every row that the check can run. */
void test_at29c512_truth_table(void) {
    check_truth_table(at29c512().truth, page_flash_truth_adapter(at29c512()));
}

/* Memory_Datasheets/10/W29C010M.pdf p.5 Table of Operating Modes: every row that the check can run. */
void test_w29c010m_truth_table(void) {
    check_truth_table(w29c010m().truth, page_flash_truth_adapter(w29c010m()));
}

/* Memory_Datasheets/10/W29C010.pdf p.5 Table of Operating Modes. */
void test_w29c010_truth_table(void) {
    check_truth_table(w29c010().truth, page_flash_truth_adapter(w29c010()));
}

/* Memory_Datasheets/10/W29EE011.pdf p.5 Table of Operating Modes: every row that the check can run. */
void test_w29ee011_truth_table(void) {
    check_truth_table(w29ee011().truth, page_flash_truth_adapter(w29ee011()));
}

/* Memory_Datasheets/10/W29C040.pdf p.5 Table of Operating Modes: every row that the check can run. */
void test_w29c040_truth_table(void) {
    check_truth_table(w29c040().truth, page_flash_truth_adapter(w29c040()));
}

/* Memory_Datasheets/10/W29C512A.pdf p.5 Table of Operating Modes: every row that the check can run. */
void test_w29c512a_truth_table(void) {
    check_truth_table(w29c512a().truth, page_flash_truth_adapter(w29c512a()));
}

/* Memory_Datasheets/47/SST29EE020.pdf p.2 Write and p.6 Table 4: AA/55/A0, then 1 to 128 bytes;
 * the load ends T_BLCO after the last byte, then T_WC. p.3: shipped with SDP
 * off; DATA polling and the toggle bit. */
void test_sst29ee020_page_write(void) {
    Bench b(sst29ee020());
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

/* Memory_Datasheets/47/SST29EE020.pdf p.2: "The page to be loaded is determined by the page
 * address of the last byte loaded"; "Any byte not loaded with user data will
 * be written to FFH." */
void test_sst29ee020_page_from_the_last_byte(void) {
    Bench b(sst29ee020());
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

/* Memory_Datasheets/47/SST29EE020.pdf p.3: with SDP on, a write without the code puts the part in
 * a non-accessible state for about 300 us. Nothing is written. */
void test_sst29ee020_protected_write_stores_nothing(void) {
    Bench b(sst29ee020());
    b.c.sdp_enabled = true;
    b.bytes(0x0100, 0x00, 16);
    b.wait(b.s.t_load_end_us + 1);
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    b.wait(b.s.t_protected_us);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0101]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/47/SST29EE020.pdf p.6 Table 4 and p.20 Figure 17: the 6-byte disable code,
 * wait T_BLCO, wait T_WC: SDP disabled. */
void test_sst29ee020_sdp_disable(void) {
    Bench b(sst29ee020());
    b.c.sdp_enabled = true;
    b.code6(0x20);
    b.wait_cycle();
    TEST_ASSERT_FALSE(b.c.sdp_enabled);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/47/SST29EE020.pdf p.6 Table 4 and p.22 Figure 19: the 6-byte chip erase, wait
 * T_SCE (p.11: 20 ms). p.3: during the erase only the toggle bit is valid. */
void test_sst29ee020_chip_erase(void) {
    Bench b(sst29ee020());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.code6(0x10);
    TEST_ASSERT_NOT_EQUAL(b.read(0) & 0x40, b.read(0) & 0x40);
    b.wait(b.s.t_erase_us);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.chip_erases);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1FFFF]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/47/SST29EE020.pdf p.6 Table 4: ID entry AA/55/90 or AA/55/80/AA/55/60, exit
 * AA/55/F0; p.11 T_IDA 10 us; notes 1: A14-A1 = 0, BF at A0 = 0, 10 at
 * A0 = 1 (A15 and A16 are not used by the ID read). */
void test_sst29ee020_software_product_id(void) {
    Bench b(sst29ee020());
    b.code3(0x90);
    b.wait(b.s.t_ida_us);
    TEST_ASSERT_EQUAL_HEX8(0xBF, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(0x10, b.read(0x08001));
    b.code3(0xF0);
    b.wait(b.s.t_ida_us);
    b.code6(0x60);
    b.wait(b.s.t_ida_us);
    TEST_ASSERT_EQUAL_HEX8(0x10, b.read(0x00001));
    b.code3(0xF0);
    b.wait(b.s.t_ida_us);
    TEST_ASSERT_FALSE(b.c.in_id_mode());
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/47/SST29EE020.pdf p.4: the product ID is accessed by software only. A9 at a
 * high voltage selects nothing (the socket records stray_hv). */
void test_sst29ee020_has_no_hardware_product_id(void) {
    Bench b(sst29ee020());
    TEST_ASSERT_EQUAL_HEX8(0, b.c.high_voltage_pins());
    b.c.mem[0] = 0x33;
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0x33, b.read(0x00000));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/47/SST29EE020.pdf p.6 Table 3 Operation Modes Selection: every row that the check can run. */
void test_sst29ee020_truth_table(void) {
    check_truth_table(sst29ee020().truth, page_flash_truth_adapter(sst29ee020()));
}

/* Memory_Datasheets/47/SST29EE512.pdf p.2 Write and p.6 Table 4: AA/55/A0, then 1 to 128 bytes;
 * the load ends T_BLCO after the last byte, then T_WC. p.3: shipped with SDP
 * off; DATA polling and the toggle bit. */
void test_sst29ee512_page_write(void) {
    Bench b(sst29ee512());
    TEST_ASSERT_FALSE(b.c.sdp_enabled);
    b.code3(0xA0);
    b.bytes(0xFF80, 0x01, 128);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.read(0xFFFF) & 0x80, "p.2: the load is a write operation: polling");
    b.wait(b.s.t_load_end_us + 1);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0xFFFF) & 0x80); /* 0x80 complemented */
    TEST_ASSERT_NOT_EQUAL(b.read(0xFF80) & 0x40, b.read(0xFF80) & 0x40);
    b.wait(b.s.t_wc_us);
    b.assert_bytes(0xFF80, 0x01, 128);
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/47/SST29EE512.pdf p.2: "The page to be loaded is determined by the page
 * address of the last byte loaded"; "Any byte not loaded with user data will
 * be written to FFH." */
void test_sst29ee512_page_from_the_last_byte(void) {
    Bench b(sst29ee512());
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

/* Memory_Datasheets/47/SST29EE512.pdf p.3: with SDP on, a write without the code puts the part in
 * a non-accessible state for about 300 us. Nothing is written. */
void test_sst29ee512_protected_write_stores_nothing(void) {
    Bench b(sst29ee512());
    b.c.sdp_enabled = true;
    b.bytes(0x0100, 0x00, 16);
    b.wait(b.s.t_load_end_us + 1);
    TEST_ASSERT_FALSE(b.c.idle(b.d.t));
    b.wait(b.s.t_protected_us);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0101]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/47/SST29EE512.pdf p.6 Table 4 and p.20 Figure 17: the 6-byte disable code,
 * wait T_BLCO, wait T_WC: SDP disabled. */
void test_sst29ee512_sdp_disable(void) {
    Bench b(sst29ee512());
    b.c.sdp_enabled = true;
    b.code6(0x20);
    b.wait_cycle();
    TEST_ASSERT_FALSE(b.c.sdp_enabled);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/47/SST29EE512.pdf p.6 Table 4 and p.22 Figure 19: the 6-byte chip erase, wait
 * T_SCE (p.11: 20 ms). p.3: during the erase only the toggle bit is valid. */
void test_sst29ee512_chip_erase(void) {
    Bench b(sst29ee512());
    memset(b.c.mem.data(), 0x00, b.c.mem.size());
    b.code6(0x10);
    TEST_ASSERT_NOT_EQUAL(b.read(0) & 0x40, b.read(0) & 0x40);
    b.wait(b.s.t_erase_us);
    TEST_ASSERT_TRUE(b.c.idle(b.d.t));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.chip_erases);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0xFFFF]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/47/SST29EE512.pdf p.6 Table 4: ID entry AA/55/90 or AA/55/80/AA/55/60, exit
 * AA/55/F0; p.11 T_IDA 10 us; notes 1: A14-A1 = 0, BF at A0 = 0, 5D at
 * A0 = 1 (A15 and A16 are not used by the ID read). */
void test_sst29ee512_software_product_id(void) {
    Bench b(sst29ee512());
    b.code3(0x90);
    b.wait(b.s.t_ida_us);
    TEST_ASSERT_EQUAL_HEX8(0xBF, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(0x5D, b.read(0x00001));
    b.code3(0xF0);
    b.wait(b.s.t_ida_us);
    b.code6(0x60);
    b.wait(b.s.t_ida_us);
    TEST_ASSERT_EQUAL_HEX8(0x5D, b.read(0x00001));
    b.code3(0xF0);
    b.wait(b.s.t_ida_us);
    TEST_ASSERT_FALSE(b.c.in_id_mode());
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/47/SST29EE512.pdf p.4: the product ID is accessed by software only. A9 at a
 * high voltage selects nothing (the socket records stray_hv). */
void test_sst29ee512_has_no_hardware_product_id(void) {
    Bench b(sst29ee512());
    TEST_ASSERT_EQUAL_HEX8(0, b.c.high_voltage_pins());
    b.c.mem[0] = 0x33;
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0x33, b.read(0x00000));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/47/SST29EE512.pdf p.6 Table 3 Operation Modes Selection: every row that the check can run. */
void test_sst29ee512_truth_table(void) {
    check_truth_table(sst29ee512().truth, page_flash_truth_adapter(sst29ee512()));
}

/* Memory_Datasheets/08/AT29C257.pdf p.2, p.7: the page write. */
void test_at29c257_page_write(void) {
    ref_page_write(at29c257());
}

/* Memory_Datasheets/08/AT29C257.pdf p.8: SDP on; a load without the code is not activated. */
void test_at29c257_sdp_enable_and_protected_write(void) {
    ref_sdp_enable_and_protected_write(at29c257());
}

/* Memory_Datasheets/08/AT29C257.pdf p.8: the SDP disable code. */
void test_at29c257_sdp_disable(void) {
    ref_sdp_disable(at29c257());
}

/* Memory_Datasheets/08/AT29C257.pdf p.1, p.4: the software chip erase. */
void test_at29c257_chip_erase(void) {
    ref_chip_erase(at29c257());
}

/* Memory_Datasheets/08/AT29C257.pdf p.10: the software product ID entry and exit. */
void test_at29c257_software_product_id(void) {
    ref_software_product_id(at29c257());
}

/* Memory_Datasheets/08/AT29C257.pdf p.4: the hardware product ID (A9 at VHH). */
void test_at29c257_hardware_product_id(void) {
    ref_hardware_product_id(at29c257());
}

/* Memory_Datasheets/08/AT29C257.pdf p.4 Table of Operating Modes: every row that the check can run. */
void test_at29c257_truth_table(void) {
    check_truth_table(at29c257().truth, page_flash_truth_adapter(at29c257()));
}

/* Memory_Datasheets/47/W29C011A.pdf p.3, p.11: the page write. */
void test_w29c011a_page_write(void) {
    ref_page_write(w29c011a());
}

/* Memory_Datasheets/47/W29C011A.pdf p.6: SDP on; a load without the code is not activated. */
void test_w29c011a_sdp_enable_and_protected_write(void) {
    ref_sdp_enable_and_protected_write(w29c011a());
}

/* Memory_Datasheets/47/W29C011A.pdf p.6: the SDP page has the enable sequence only. A disable code leaves SDP on. */
void test_w29c011a_no_sdp_disable(void) {
    Bench b(w29c011a());
    b.code6(0x20);
    b.wait_cycle();
    TEST_ASSERT_TRUE(b.c.sdp_enabled);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x5555]);
    ASSERT_ONLY_RULE(b.c, "page_leave", "Memory_Datasheets/47/W29C011A.pdf p.3, p.11");
}

/* Memory_Datasheets/47/W29C011A.pdf p.7: the software chip erase. */
void test_w29c011a_chip_erase(void) {
    ref_chip_erase(w29c011a());
}

/* Memory_Datasheets/47/W29C011A.pdf p.8: the software product ID entry and exit. */
void test_w29c011a_software_product_id(void) {
    ref_software_product_id(w29c011a());
}

/* Memory_Datasheets/47/W29C011A.pdf p.5: the hardware product ID (A9 at VHH). */
void test_w29c011a_hardware_product_id(void) {
    ref_hardware_product_id(w29c011a());
}

/* Memory_Datasheets/47/W29C011A.pdf p.5 Table of Operating Modes: every row that the check can run. */
void test_w29c011a_truth_table(void) {
    check_truth_table(w29c011a().truth, page_flash_truth_adapter(w29c011a()));
}

/* Memory_Datasheets/47/W29EE012.pdf p.3, p.11: the page write. */
void test_w29ee012_page_write(void) {
    ref_page_write(w29ee012());
}

/* Memory_Datasheets/47/W29EE012.pdf p.6: SDP on; a load without the code is not activated. */
void test_w29ee012_sdp_enable_and_protected_write(void) {
    ref_sdp_enable_and_protected_write(w29ee012());
}

/* Memory_Datasheets/47/W29EE012.pdf p.6: the SDP disable code. */
void test_w29ee012_sdp_disable(void) {
    ref_sdp_disable(w29ee012());
}

/* Memory_Datasheets/47/W29EE012.pdf p.7: the software chip erase. */
void test_w29ee012_chip_erase(void) {
    ref_chip_erase(w29ee012());
}

/* Memory_Datasheets/47/W29EE012.pdf p.8: the software product ID entry and exit. */
void test_w29ee012_software_product_id(void) {
    ref_software_product_id(w29ee012());
}

/* Memory_Datasheets/47/W29EE012.pdf p.5: the hardware product ID (A9 at VHH). */
void test_w29ee012_hardware_product_id(void) {
    ref_hardware_product_id(w29ee012());
}

/* Memory_Datasheets/47/W29EE012.pdf p.5 Table of Operating Modes: every row that the check can run. */
void test_w29ee012_truth_table(void) {
    check_truth_table(w29ee012().truth, page_flash_truth_adapter(w29ee012()));
}

/* Memory_Datasheets/47/W29C020.pdf p.3, p.12: the page write. */
void test_w29c020_page_write(void) {
    ref_page_write(w29c020());
}

/* Memory_Datasheets/47/W29C020.pdf p.6: SDP on; a load without the code is not activated. */
void test_w29c020_sdp_enable_and_protected_write(void) {
    ref_sdp_enable_and_protected_write(w29c020());
}

/* Memory_Datasheets/47/W29C020.pdf p.6: the SDP disable code. */
void test_w29c020_sdp_disable(void) {
    ref_sdp_disable(w29c020());
}

/* Memory_Datasheets/47/W29C020.pdf p.7: the software chip erase. */
void test_w29c020_chip_erase(void) {
    ref_chip_erase(w29c020());
}

/* Memory_Datasheets/47/W29C020.pdf p.8: the software product ID entry and exit. */
void test_w29c020_software_product_id(void) {
    ref_software_product_id(w29c020());
}

/* Memory_Datasheets/47/W29C020.pdf p.5: the hardware product ID (A9 at VHH). */
void test_w29c020_hardware_product_id(void) {
    ref_hardware_product_id(w29c020());
}

/* Memory_Datasheets/47/W29C020.pdf p.9: the boot block lockout. */
void test_w29c020_boot_block_lockout(void) {
    ref_boot_block_lockout(w29c020(), 0x3FFFF);
}

/* Memory_Datasheets/47/W29C020.pdf p.5 Table of Operating Modes: every row that the check can run. */
void test_w29c020_truth_table(void) {
    check_truth_table(w29c020().truth, page_flash_truth_adapter(w29c020()));
}

/* Memory_Datasheets/47/W29C022.pdf p.3, p.12: the page write. */
void test_w29c022_page_write(void) {
    ref_page_write(w29c022());
}

/* Memory_Datasheets/47/W29C022.pdf p.3, p.6: SDP on; a load without the code is not activated. */
void test_w29c022_sdp_enable_and_protected_write(void) {
    ref_sdp_enable_and_protected_write(w29c022());
}

/* Memory_Datasheets/47/W29C022.pdf p.3, p.6: the SDP disable code. */
void test_w29c022_sdp_disable(void) {
    ref_sdp_disable(w29c022());
}

/* Memory_Datasheets/47/W29C022.pdf p.7: the software chip erase. */
void test_w29c022_chip_erase(void) {
    ref_chip_erase(w29c022());
}

/* Memory_Datasheets/47/W29C022.pdf p.8: the software product ID entry and exit. */
void test_w29c022_software_product_id(void) {
    ref_software_product_id(w29c022());
}

/* Memory_Datasheets/47/W29C022.pdf p.5: the hardware product ID (A9 at VHH). */
void test_w29c022_hardware_product_id(void) {
    ref_hardware_product_id(w29c022());
}

/* Memory_Datasheets/47/W29C022.pdf p.9: the boot block lockout. */
void test_w29c022_boot_block_lockout(void) {
    ref_boot_block_lockout(w29c022(), 0x3FFFF);
}

/* Memory_Datasheets/47/W29C022.pdf p.5 Table of Operating Modes: every row that the check can run. */
void test_w29c022_truth_table(void) {
    check_truth_table(w29c022().truth, page_flash_truth_adapter(w29c022()));
}

/* Memory_Datasheets/47/W29C042.pdf p.3, p.13: the page write. */
void test_w29c042_page_write(void) {
    ref_page_write(w29c042());
}

/* Memory_Datasheets/47/W29C042.pdf p.6: SDP on; a load without the code is not activated. */
void test_w29c042_sdp_enable_and_protected_write(void) {
    ref_sdp_enable_and_protected_write(w29c042());
}

/* Memory_Datasheets/47/W29C042.pdf p.6: the SDP disable code. */
void test_w29c042_sdp_disable(void) {
    ref_sdp_disable(w29c042());
}

/* Memory_Datasheets/47/W29C042.pdf p.7: the software chip erase. */
void test_w29c042_chip_erase(void) {
    ref_chip_erase(w29c042());
}

/* Memory_Datasheets/47/W29C042.pdf p.8: the software product ID entry and exit. */
void test_w29c042_software_product_id(void) {
    ref_software_product_id(w29c042());
}

/* Memory_Datasheets/47/W29C042.pdf p.5: the hardware product ID (A9 at VHH). */
void test_w29c042_hardware_product_id(void) {
    ref_hardware_product_id(w29c042());
}

/* Memory_Datasheets/47/W29C042.pdf p.9: the boot block lockout. */
void test_w29c042_boot_block_lockout(void) {
    ref_boot_block_lockout(w29c042(), 0x7FFFF);
}

/* Memory_Datasheets/47/W29C042.pdf p.5 Table of Operating Modes: every row that the check can run. */
void test_w29c042_truth_table(void) {
    check_truth_table(w29c042().truth, page_flash_truth_adapter(w29c042()));
}

/* Memory_Datasheets/47/W29EE512.pdf p.3, p.11: the page write. */
void test_w29ee512_page_write(void) {
    ref_page_write(w29ee512());
}

/* Memory_Datasheets/47/W29EE512.pdf p.6: SDP on; a load without the code is not activated. */
void test_w29ee512_sdp_enable_and_protected_write(void) {
    ref_sdp_enable_and_protected_write(w29ee512());
}

/* Memory_Datasheets/47/W29EE512.pdf p.6: the SDP disable code. */
void test_w29ee512_sdp_disable(void) {
    ref_sdp_disable(w29ee512());
}

/* Memory_Datasheets/47/W29EE512.pdf p.7: the software chip erase. */
void test_w29ee512_chip_erase(void) {
    ref_chip_erase(w29ee512());
}

/* Memory_Datasheets/47/W29EE512.pdf p.8: the software product ID entry and exit. */
void test_w29ee512_software_product_id(void) {
    ref_software_product_id(w29ee512());
}

/* Memory_Datasheets/47/W29EE512.pdf p.5: the hardware product ID (A9 at VHH). */
void test_w29ee512_hardware_product_id(void) {
    ref_hardware_product_id(w29ee512());
}

/* Memory_Datasheets/47/W29EE512.pdf p.5 Table of Operating Modes: every row that the check can run. */
void test_w29ee512_truth_table(void) {
    check_truth_table(w29ee512().truth, page_flash_truth_adapter(w29ee512()));
}

/* The DIP pinout of each spec agrees with the spec: one pin for each
 * address input A0..An of the size, DQ0-DQ7, /CE, /OE, /WE, VCC and GND, and
 * no VPP pin (the part has none). A part with the hardware product ID has A9
 * on socket 26, the pin of the A9 VH route. A part with the high-voltage chip
 * erase has /OE on socket 24 (the ~ROM_OE net). A spec with no DIP drawing
 * has no pins. */
void test_page_flash_pinouts_agree_with_the_specs(void) {
    const PageFlashSpec* const parts[] = {&at29c010a(), &w29c020c(), &sst29ee010(), &at29c256(),
                                          &at29lv256(), &at29c020(),  &at29c040a(),  &at29c512(),
                                          &w29c010m(),  &w29ee011(),  &w29c040(),    &w29c512a(),
                                          &at29c257(), &sst29ee020(), &sst29ee512(), &w29c010(),
                                          &w29c011a(), &w29ee012(),   &w29c020(),    &w29c022(),
                                          &w29c042(),  &w29ee512()};
    for (const PageFlashSpec* sp : parts) {
        const Pinout& p = sp->pinout;
        if (!p.cite) {
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, p.pins, sp->part);
            TEST_ASSERT_TRUE_MESSAGE(p.pin.empty(), sp->part);
            continue;
        }
        char m[200];
        snprintf(m, sizeof(m), "%s [%s]", sp->part, p.cite);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(p.pins, (uint32_t)p.pin.size(), m);
        int bits = 0;
        while (((uint32_t)1 << bits) < sp->size) bits++;
        int address_pins = 0;
        for (const std::string& name : p.pin) {
            const int a = address_bit(name);
            if (a < 0) continue;
            address_pins++;
            TEST_ASSERT_TRUE_MESSAGE(a < bits, m);
        }
        TEST_ASSERT_EQUAL_INT_MESSAGE(bits, address_pins, m);
        for (int a = 0; a < bits; a++) {
            TEST_ASSERT_NOT_EQUAL_MESSAGE(0, pin_with(p, ("A" + std::to_string(a)).c_str()), m);
        }
        for (int d = 0; d < 8; d++) {
            TEST_ASSERT_NOT_EQUAL_MESSAGE(0, pin_with(p, ("DQ" + std::to_string(d)).c_str()), m);
        }
        for (const char* t : {"CE", "OE", "WE", "VCC", "GND"}) {
            TEST_ASSERT_NOT_EQUAL_MESSAGE(0, pin_with(p, t), m);
        }
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, pin_with(p, "VPP"), m);
        if (sp->has_vh) {
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(26, socket_pin(pin_with(p, "A9"), p.pins), m);
        }
        if (sp->hv_erase) {
            TEST_ASSERT_EQUAL_STRING_MESSAGE("OE", kSocketNet[socket_pin(pin_with(p, "OE"), p.pins)], m);
        }
    }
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
    RUN_TEST(test_at29c010a_chip_erase);
    RUN_TEST(test_at29c256_page_write);
    RUN_TEST(test_at29c256_sdp_enable_and_protected_write);
    RUN_TEST(test_at29c256_sdp_disable_with_a_page);
    RUN_TEST(test_at29c256_chip_erase);
    RUN_TEST(test_at29c256_chip_erase_with_oe_at_vh);
    RUN_TEST(test_at29c256_software_product_id);
    RUN_TEST(test_at29c256_hardware_product_id);
    RUN_TEST(test_at29lv256_sector_write);
    RUN_TEST(test_at29lv256_write_without_the_code_stores_nothing);
    RUN_TEST(test_at29lv256_has_no_sdp_disable);
    RUN_TEST(test_at29lv256_bytes_not_loaded_read_ff);
    RUN_TEST(test_at29lv256_chip_erase);
    RUN_TEST(test_at29lv256_software_product_id);
    RUN_TEST(test_at29lv256_hardware_product_id);
    RUN_TEST(test_at29c020_sector_write);
    RUN_TEST(test_at29c020_sdp_enable_and_protected_write);
    RUN_TEST(test_at29c020_sdp_disable_with_a_sector);
    RUN_TEST(test_at29c020_chip_erase);
    RUN_TEST(test_at29c020_boot_block_lockout);
    RUN_TEST(test_at29c020_software_product_id);
    RUN_TEST(test_at29c020_hardware_product_id);
    RUN_TEST(test_at29c040a_sector_write);
    RUN_TEST(test_at29c040a_bytes_not_loaded_read_ff);
    RUN_TEST(test_at29c040a_sdp_enable_and_protected_write);
    RUN_TEST(test_at29c040a_sdp_disable_with_a_sector);
    RUN_TEST(test_at29c040a_chip_erase);
    RUN_TEST(test_at29c040a_boot_block_lockout_of_16k);
    RUN_TEST(test_at29c040a_software_product_id);
    RUN_TEST(test_at29c040a_hardware_product_id);
    RUN_TEST(test_at29c512_sector_write);
    RUN_TEST(test_at29c512_sdp_enable_and_protected_write);
    RUN_TEST(test_at29c512_sdp_disable_with_a_sector);
    RUN_TEST(test_at29c512_chip_erase);
    RUN_TEST(test_at29c512_software_product_id);
    RUN_TEST(test_at29c512_hardware_product_id);
    RUN_TEST(test_w29c010m_page_write);
    RUN_TEST(test_w29c010m_bytes_not_loaded_read_ff);
    RUN_TEST(test_w29c010m_sdp_enable_and_protected_write);
    RUN_TEST(test_w29c010m_sdp_disable);
    RUN_TEST(test_w29c010m_chip_erase);
    RUN_TEST(test_w29c010m_six_byte_product_id_entry);
    RUN_TEST(test_w29c010m_hardware_product_id);
    RUN_TEST(test_w29c010_page_write);
    RUN_TEST(test_w29c010_bytes_not_loaded_read_ff);
    RUN_TEST(test_w29c010_sdp_enable_and_protected_write);
    RUN_TEST(test_w29c010_sdp_disable);
    RUN_TEST(test_w29c010_chip_erase);
    RUN_TEST(test_w29c010_three_byte_product_id_entry);
    RUN_TEST(test_w29c010_six_byte_product_id_entry);
    RUN_TEST(test_w29c010_hardware_product_id);
    RUN_TEST(test_w29ee011_page_write);
    RUN_TEST(test_w29ee011_sdp_enable_and_protected_write);
    RUN_TEST(test_w29ee011_sdp_disable);
    RUN_TEST(test_w29ee011_chip_erase);
    RUN_TEST(test_w29ee011_six_byte_product_id_entry);
    RUN_TEST(test_w29ee011_hardware_product_id);
    RUN_TEST(test_w29c040_page_write);
    RUN_TEST(test_w29c040_sdp_enable_and_protected_write);
    RUN_TEST(test_w29c040_sdp_disable);
    RUN_TEST(test_w29c040_chip_erase);
    RUN_TEST(test_w29c040_boot_block_lockout_of_16k);
    RUN_TEST(test_w29c040_software_product_id);
    RUN_TEST(test_w29c040_hardware_product_id);
    RUN_TEST(test_w29c512a_page_write);
    RUN_TEST(test_w29c512a_sdp_enable_and_protected_write);
    RUN_TEST(test_w29c512a_sdp_disable);
    RUN_TEST(test_w29c512a_chip_erase);
    RUN_TEST(test_w29c512a_software_product_id);
    RUN_TEST(test_w29c512a_hardware_product_id);
    RUN_TEST(test_page_flash_rule_vh_level_on_oe);
    RUN_TEST(test_page_flash_rule_id_entry_short);
    RUN_TEST(test_at29c256_power_up_write_inhibit);
    RUN_TEST(test_w29c512a_power_up_read);
    RUN_TEST(test_at29c010a_truth_table);
    RUN_TEST(test_w29c020c_truth_table);
    RUN_TEST(test_sst29ee010_truth_table);
    RUN_TEST(test_at29c256_truth_table);
    RUN_TEST(test_at29lv256_truth_table);
    RUN_TEST(test_at29c020_truth_table);
    RUN_TEST(test_at29c040a_truth_table);
    RUN_TEST(test_at29c512_truth_table);
    RUN_TEST(test_w29c010m_truth_table);
    RUN_TEST(test_w29c010_truth_table);
    RUN_TEST(test_w29ee011_truth_table);
    RUN_TEST(test_w29c040_truth_table);
    RUN_TEST(test_w29c512a_truth_table);
    RUN_TEST(test_sst29ee020_page_write);
    RUN_TEST(test_sst29ee020_page_from_the_last_byte);
    RUN_TEST(test_sst29ee020_protected_write_stores_nothing);
    RUN_TEST(test_sst29ee020_sdp_disable);
    RUN_TEST(test_sst29ee020_chip_erase);
    RUN_TEST(test_sst29ee020_software_product_id);
    RUN_TEST(test_sst29ee020_has_no_hardware_product_id);
    RUN_TEST(test_sst29ee020_truth_table);
    RUN_TEST(test_sst29ee512_page_write);
    RUN_TEST(test_sst29ee512_page_from_the_last_byte);
    RUN_TEST(test_sst29ee512_protected_write_stores_nothing);
    RUN_TEST(test_sst29ee512_sdp_disable);
    RUN_TEST(test_sst29ee512_chip_erase);
    RUN_TEST(test_sst29ee512_software_product_id);
    RUN_TEST(test_sst29ee512_has_no_hardware_product_id);
    RUN_TEST(test_sst29ee512_truth_table);
    RUN_TEST(test_at29c257_page_write);
    RUN_TEST(test_at29c257_sdp_enable_and_protected_write);
    RUN_TEST(test_at29c257_sdp_disable);
    RUN_TEST(test_at29c257_chip_erase);
    RUN_TEST(test_at29c257_software_product_id);
    RUN_TEST(test_at29c257_hardware_product_id);
    RUN_TEST(test_at29c257_truth_table);
    RUN_TEST(test_w29c011a_page_write);
    RUN_TEST(test_w29c011a_sdp_enable_and_protected_write);
    RUN_TEST(test_w29c011a_no_sdp_disable);
    RUN_TEST(test_w29c011a_chip_erase);
    RUN_TEST(test_w29c011a_software_product_id);
    RUN_TEST(test_w29c011a_hardware_product_id);
    RUN_TEST(test_w29c011a_truth_table);
    RUN_TEST(test_w29ee012_page_write);
    RUN_TEST(test_w29ee012_sdp_enable_and_protected_write);
    RUN_TEST(test_w29ee012_sdp_disable);
    RUN_TEST(test_w29ee012_chip_erase);
    RUN_TEST(test_w29ee012_software_product_id);
    RUN_TEST(test_w29ee012_hardware_product_id);
    RUN_TEST(test_w29ee012_truth_table);
    RUN_TEST(test_w29c020_page_write);
    RUN_TEST(test_w29c020_sdp_enable_and_protected_write);
    RUN_TEST(test_w29c020_sdp_disable);
    RUN_TEST(test_w29c020_chip_erase);
    RUN_TEST(test_w29c020_software_product_id);
    RUN_TEST(test_w29c020_hardware_product_id);
    RUN_TEST(test_w29c020_boot_block_lockout);
    RUN_TEST(test_w29c020_truth_table);
    RUN_TEST(test_w29c022_page_write);
    RUN_TEST(test_w29c022_sdp_enable_and_protected_write);
    RUN_TEST(test_w29c022_sdp_disable);
    RUN_TEST(test_w29c022_chip_erase);
    RUN_TEST(test_w29c022_software_product_id);
    RUN_TEST(test_w29c022_hardware_product_id);
    RUN_TEST(test_w29c022_boot_block_lockout);
    RUN_TEST(test_w29c022_truth_table);
    RUN_TEST(test_w29c042_page_write);
    RUN_TEST(test_w29c042_sdp_enable_and_protected_write);
    RUN_TEST(test_w29c042_sdp_disable);
    RUN_TEST(test_w29c042_chip_erase);
    RUN_TEST(test_w29c042_software_product_id);
    RUN_TEST(test_w29c042_hardware_product_id);
    RUN_TEST(test_w29c042_boot_block_lockout);
    RUN_TEST(test_w29c042_truth_table);
    RUN_TEST(test_w29ee512_page_write);
    RUN_TEST(test_w29ee512_sdp_enable_and_protected_write);
    RUN_TEST(test_w29ee512_sdp_disable);
    RUN_TEST(test_w29ee512_chip_erase);
    RUN_TEST(test_w29ee512_software_product_id);
    RUN_TEST(test_w29ee512_hardware_product_id);
    RUN_TEST(test_w29ee512_truth_table);
    RUN_TEST(test_page_flash_pinouts_agree_with_the_specs);
}
