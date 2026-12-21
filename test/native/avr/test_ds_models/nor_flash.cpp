/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Self-tests of the NOR flash model (_shared/ds_models/nor_flash.h) with the
 * specs of nor_flash_parts.h. A pin driver (_shared/ds_pins.h) plays each
 * waveform as the datasheet draws it.
 *
 * For each row of the feature matrix, a reference test does the function as
 * the datasheet shows: the model records no violation and gives the
 * documented result. For each rule(...) call of the model, a negative test
 * breaks that one rule: it fires, with its page.
 */

#include <unity.h>

#include <string.h>

#include "../_shared/ds_models/nor_flash_parts.h"
#include "../_shared/ds_pins.h"
#include "selftest.h"

using namespace ds;

namespace {

struct Bench {
    explicit Bench(const NorSpec& spec) : s(spec), c(spec), d(c, false) {}
    const NorSpec& s;
    NorFlash c;
    PinDriver d;

    /* One /CE-controlled write cycle, then 1 us. */
    void w(uint32_t a, uint8_t v) {
        d.write(a, v);
        d.wait(1);
    }
    void unlock() {
        w(s.unlock1, 0xAA);
        w(s.unlock2, 0x55);
    }
    void program(uint32_t a, uint8_t v) {
        unlock();
        w(s.unlock1, 0xA0);
        w(a, v);
    }
    void erase6(uint32_t a, uint8_t v) {
        unlock();
        w(s.unlock1, 0x80);
        unlock();
        w(a, v);
    }
    void chip_erase() { erase6(s.unlock1, 0x10); }
    void sector_erase(uint32_t a) { erase6(a, 0x30); }
    void autoselect() {
        unlock();
        w(s.unlock1, 0x90);
    }
    void reset() { w(0, 0xF0); }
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
    void wait(uint64_t us) {
        d.wait(us);
        c.advance(d.t);
    }
    void fill(uint32_t from, uint32_t len, uint8_t v) { memset(c.mem.data() + from, v, len); }
};

}  // namespace

/* ------------------------------------------------------------ Am29F040B */

/* AM29F040B.pdf p.6 Table 1: Read with /CE and /OE low, /WE high. */
void test_am29f040b_read(void) {
    Bench b(am29f040b());
    b.c.mem[0x1234] = 0xA5;
    TEST_ASSERT_EQUAL_HEX8(0xA5, b.read(0x1234));
    b.d.ce(true);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.d.read(), "/OE high: outputs off");
    ASSERT_CLEAN(b.c);
}

/* AM29F040B.pdf p.9 and p.12 Table 4: AA/55/A0, then PA/PD; note 4: A18-A11
 * are don't care in the command cycles. p.13: DQ7 is the complement until
 * the program ends (p.25: 300 us max). */
void test_am29f040b_program(void) {
    Bench b(am29f040b());
    b.w(0x7F555, 0xAA);
    b.w(0x402AA, 0x55);
    b.w(0x00555, 0xA0);
    b.w(0x60100, 0x5A);
    TEST_ASSERT_TRUE(b.c.busy());
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x60100) & 0x80);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x60100));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.programs_started);
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    ASSERT_CLEAN(b.c);
}

/* AM29F040B.pdf p.9 and p.15: a 0 to 1 program does not end, DQ5 goes to 1
 * past the limit. Table 4 note 6: the reset then returns to read mode. */
void test_am29f040b_zero_to_one_sets_dq5(void) {
    Bench b(am29f040b());
    b.c.mem[0x10] = 0x00;
    b.program(0x10, 0xFF);
    b.wait(b.s.program_max_us - 10);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x10) & 0x20);
    b.wait(20);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x20, b.read(0x10) & 0x20, "DQ5 = 1");
    b.reset();
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.read(0x10), "p.9: the data is still 0");
    ASSERT_CLEAN(b.c);
}

/* AM29F040B.pdf p.10 and p.12 Table 4: the chip erase; DQ7 = 0 and DQ3 = 1
 * while it runs (p.13, p.15). */
void test_am29f040b_chip_erase(void) {
    Bench b(am29f040b());
    b.fill(0, b.s.size, 0x00);
    b.chip_erase();
    const uint8_t st = b.read(0x00000);
    TEST_ASSERT_EQUAL_HEX8(0x00, st & 0x80);
    TEST_ASSERT_EQUAL_HEX8(0x08, st & 0x08);
    b.wait(b.s.chip_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x7FFFF]);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.chip_erases);
    ASSERT_CLEAN(b.c);
}

/* AM29F040B.pdf p.10: in the 50 us time-out more sector addresses can be
 * written; the time-out starts again (p.15). DQ3 is 0 in the window, 1
 * after it. */
void test_am29f040b_sector_erase_window_adds_sectors(void) {
    Bench b(am29f040b());
    b.fill(0, b.s.size, 0x00);
    b.sector_erase(0x10000);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.read(0x10000) & 0x08, "DQ3 = 0 in the window");
    b.wait(30);
    b.w(0x30000, 0x30);
    b.wait(30);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.read(0x30000) & 0x08, "the window started again");
    b.wait(b.s.erase_window_us);
    TEST_ASSERT_EQUAL_HEX8(0x08, b.read(0x30000) & 0x08);
    b.wait(b.s.sector_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x10000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x3FFFF]);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x20000]);
    ASSERT_CLEAN(b.c);
}

/* AM29F040B.pdf p.10: any command other than Sector Erase or Erase Suspend
 * in the time-out resets the part to read mode. */
void test_am29f040b_command_in_the_window_cancels_the_erase(void) {
    Bench b(am29f040b());
    b.fill(0x10000, 0x10000, 0x00);
    b.sector_erase(0x10000);
    b.reset();
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    b.wait(b.s.sector_erase_us + 100);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x10000));
    ASSERT_CLEAN(b.c);
}

/* AM29F040B.pdf p.11: B0 suspends the sector erase within 20 us. Then a read
 * in the erasing sector gives DQ7 = 1, DQ6 stops and DQ2 toggles (p.16 Table
 * 5); other sectors read and program; autoselect works and its reset goes
 * back to erase suspend; 30 resumes. */
void test_am29f040b_erase_suspend_and_resume(void) {
    Bench b(am29f040b());
    b.fill(0x10000, 0x10000, 0x00);
    b.sector_erase(0x10000);
    b.wait(b.s.erase_window_us + 10);
    b.w(0x0, 0xB0);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.read(0x10000) & 0x80, "not yet suspended");
    b.wait(b.s.suspend_us);
    TEST_ASSERT_TRUE(b.c.erase_suspended());
    const uint8_t r1 = b.read(0x10000);
    const uint8_t r2 = b.read(0x10000);
    TEST_ASSERT_EQUAL_HEX8(0x80, r1 & 0x80);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(r1 & 0x40, r2 & 0x40, "DQ6 does not toggle");
    TEST_ASSERT_NOT_EQUAL_MESSAGE(r1 & 0x04, r2 & 0x04, "DQ2 toggles");
    b.c.mem[0x20000] = 0x77;
    TEST_ASSERT_EQUAL_HEX8(0x77, b.read(0x20000));
    b.program(0x20005, 0x12);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x80, b.read(0x20005) & 0x80, "p.13: DQ7 also in erase-suspend-program");
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0x12, b.c.mem[0x20005]);
    b.autoselect();
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x00000));
    b.reset();
    TEST_ASSERT_TRUE_MESSAGE(b.c.erase_suspended(), "p.11: the part reverts to erase suspend");
    b.w(0x0, 0x30);
    TEST_ASSERT_TRUE(b.c.busy());
    b.wait(b.s.sector_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x10000]);
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    ASSERT_CLEAN(b.c);
}

/* AM29F040B.pdf p.11: Erase Suspend is ignored during the chip erase and the
 * program. */
void test_am29f040b_erase_suspend_ignored_in_a_chip_erase(void) {
    Bench b(am29f040b());
    b.chip_erase();
    b.w(0x0, 0xB0);
    b.wait(b.s.suspend_us + 1);
    TEST_ASSERT_FALSE(b.c.erase_suspended());
    TEST_ASSERT_TRUE(b.c.busy());
    b.wait(b.s.chip_erase_us);
    b.program(0x10, 0x00);
    b.w(0x0, 0xB0);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x10]);
    ASSERT_CLEAN(b.c);
}

/* AM29F040B.pdf p.14: DQ6 toggles with each read cycle under /OE or /CE.
 * /OE held low: no new read cycle, no toggle. */
void test_am29f040b_status_bits(void) {
    Bench b(am29f040b());
    b.program(0x100, 0x00);
    const uint8_t r1 = b.read(0x100);
    const uint8_t r2 = b.read(0x100);
    TEST_ASSERT_NOT_EQUAL(r1 & 0x40, r2 & 0x40);
    b.d.ce(true);
    b.d.oe(true);
    const uint8_t r3 = b.d.read();
    const uint8_t r4 = b.d.read();
    TEST_ASSERT_EQUAL(r3 & 0x40, r4 & 0x40);
    b.d.oe(false);
    b.d.ce(false);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, r1 & 0x04, "p.16 Table 5: DQ2 does not toggle in a program");
    ASSERT_CLEAN(b.c);
}

/* AM29F040B.pdf p.13 Figure 3 note 1 and p.23 Figure 12: DQ7 needs a valid
 * address (the program address); DQ6 does not. */
void test_am29f040b_status_at_another_address(void) {
    Bench b(am29f040b());
    b.program(0x100, 0x00);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x80, b.read(0x100) & 0x80, "VA: the complement");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.read(0x200) & 0x80, "not VA: DQ7 is not valid");
    TEST_ASSERT_NOT_EQUAL(b.read(0x200) & 0x40, b.read(0x200) & 0x40);
    ASSERT_CLEAN(b.c);
}

/* AM29F040B.pdf p.9: once the program begins, the part ignores the reset. */
void test_am29f040b_reset_is_ignored_during_a_program(void) {
    Bench b(am29f040b());
    b.program(0x10, 0x5A);
    b.reset();
    TEST_ASSERT_TRUE(b.c.busy());
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.c.mem[0x10]);
    ASSERT_CLEAN(b.c);
}

/* AM29F040B.pdf p.9 and p.12 notes 7-8: AA/55/90, then XX00 = 01, XX01 =
 * A4, SA X02 = 01 (protected) or 00. The reset exits. */
void test_am29f040b_software_autoselect(void) {
    Bench b(am29f040b());
    b.c.protected_sectors.insert(3);
    b.c.mem[0] = 0x33;
    b.autoselect();
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(0xA4, b.read(0x71201));
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x30002));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x20002));
    b.reset();
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    TEST_ASSERT_EQUAL_HEX8(0x33, b.read(0x00000));
    ASSERT_CLEAN(b.c);
}

/* AM29F040B.pdf p.7 and p.8 Table 3: A9 at VID (11.5-12.5 V), A6 low, A1-A0
 * select the manufacturer, the device or the sector protect code. */
void test_am29f040b_hardware_autoselect(void) {
    Bench b(am29f040b());
    b.c.protected_sectors.insert(7);
    TEST_ASSERT_EQUAL_HEX8(HV_A9 | HV_OE, b.c.high_voltage_pins());
    b.d.a9(12000);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(0xA4, b.read(0x00001));
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x70002));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x00002));
    b.d.a9(0);
    ASSERT_CLEAN(b.c);
}

/* AM29F040B.pdf p.13: a program in a protected sector is busy about 2 us and
 * changes nothing. An erase of protected sectors only is busy about 100 us.
 * A chip erase skips the protected sectors. */
void test_am29f040b_protected_sectors(void) {
    Bench b(am29f040b());
    b.c.protected_sectors.insert(1);
    b.fill(0, b.s.size, 0x00);
    b.c.mem[0x10000] = 0xFF;
    b.program(0x10000, 0x00);
    TEST_ASSERT_TRUE(b.c.busy());
    b.wait(b.s.protected_program_us);
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x10000]);
    b.sector_erase(0x10010);
    b.wait(b.s.erase_window_us + b.s.protected_erase_us);
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x10010]);
    b.chip_erase();
    b.wait(b.s.chip_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x10010]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x20000]);
    ASSERT_CLEAN(b.c);
}

/* ----------------------------------------------------------- Am29F002BT */

/* AM29F002B.pdf p.10 Table 2: SA5 is 3A000h-3BFFFh. */
void test_am29f002bt_boot_sector_map(void) {
    Bench b(am29f002bt());
    b.fill(0, b.s.size, 0x00);
    TEST_ASSERT_EQUAL(6, b.c.sector_of(0x3C000));
    b.sector_erase(0x3A123);
    b.wait(b.s.erase_window_us + b.s.sector_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x3A000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x3BFFF]);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x39FFF]);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x3C000]);
    b.autoselect();
    TEST_ASSERT_EQUAL_HEX8(0xB0, b.read(0x00001));
    b.reset();
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------------------------ HY29F040A */

/* HY29F040A.pdf p.9: a further SA/30 within 80 us adds a sector and starts
 * the timer again. */
void test_hy29f040a_sector_erase_window(void) {
    Bench b(hy29f040a());
    b.fill(0, b.s.size, 0x00);
    b.sector_erase(0x10000);
    b.wait(b.s.erase_window_us - 10);
    b.w(0x20000, 0x30);
    b.wait(b.s.erase_window_us - 10);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.read(0x20000) & 0x08, "p.12: DQ3 low in the window");
    b.wait(20);
    TEST_ASSERT_EQUAL_HEX8(0x08, b.read(0x20000) & 0x08);
    b.wait(b.s.sector_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x10000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x2FFFF]);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x30000]);
    ASSERT_CLEAN(b.c);
}

/* HY29F040A.pdf p.10: B0 in the time-out suspends at once; "any subsequent
 * writes of the Sector Erase command will be taken as the Erase Resume
 * command". */
void test_hy29f040a_erase_suspend_and_resume(void) {
    Bench b(hy29f040a());
    b.fill(0x10000, 0x10000, 0x00);
    b.sector_erase(0x10000);
    b.w(0x0, 0xB0);
    TEST_ASSERT_TRUE(b.c.erase_suspended());
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x10000) & 0x80);
    b.w(0x10000, 0x30);
    TEST_ASSERT_TRUE(b.c.busy());
    b.wait(b.s.sector_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x10000]);
    ASSERT_CLEAN(b.c);
}

/* HY29F040A.pdf p.4-5 and p.8: software ID AD/A4; hardware ID with A9 at
 * VID. */
void test_hy29f040a_electronic_id(void) {
    Bench b(hy29f040a());
    b.autoselect();
    TEST_ASSERT_EQUAL_HEX8(0xAD, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(0xA4, b.read(0x00001));
    b.reset();
    b.d.a9(12000);
    TEST_ASSERT_EQUAL_HEX8(0xAD, b.read(0x00000));
    b.d.a9(0);
    ASSERT_CLEAN(b.c);
}

/* HY29F040A.pdf p.6 and p.30 Figure 13: A9 and /OE at VID, /CE low, a /WE
 * pulse of 100 us protects the sector at A18-A16. The verify reads 01 with
 * A9 at VID, A6 = 0, A1 = 1, A0 = 0. */
void test_hy29f040a_sector_protect(void) {
    Bench b(hy29f040a());
    b.d.address(0x50000);
    b.d.a9(12000);
    b.d.oe_hv(12000);
    b.d.ce(true);
    b.d.we(true);
    b.d.wait(b.s.protect_pulse_us);
    b.d.we(false);
    b.d.ce(false);
    b.d.oe_hv(0);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x50002));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x40002));
    b.d.a9(0);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.c.mem[0x50000], "the pulse is not a write");
    ASSERT_CLEAN(b.c);
}

/* ----------------------------------------------------------- SST39SF040 */

/* SST39SF0x0A.pdf p.5 and p.8 Table 4-2 note 1: A14-A0 decoded; the program
 * ends within 20 us; p.6 3.6: DQ0-DQ6 are valid 1 us after DQ7. */
void test_sst39sf040_program(void) {
    Bench b(sst39sf040());
    b.w(0x45555, 0xAA);
    b.w(0x32AAA, 0x55);
    b.w(0x75555, 0xA0);
    b.w(0x7FF00, 0x5A);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x7FF00) & 0x80);
    b.wait(b.s.program_us);
    b.wait(b.s.outputs_settle_us);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x7FF00));
    ASSERT_CLEAN(b.c);
}

/* SST39SF0x0A.pdf p.5 and p.11: a 4 KB sector in TSE, no time-out window. */
void test_sst39sf040_sector_erase(void) {
    Bench b(sst39sf040());
    b.fill(0x7E000, 0x2000, 0x00);
    b.sector_erase(0x7F000);
    TEST_ASSERT_TRUE(b.c.busy());
    b.wait(b.s.sector_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x7F000]);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x7EFFF]);
    ASSERT_CLEAN(b.c);
}

/* SST39SF0x0A.pdf p.6 3.6-3.7: DQ7 is the complement in a program, 0 in an
 * erase; DQ6 toggles. The datasheet gives no valid-address rule. */
void test_sst39sf040_status_bits(void) {
    Bench b(sst39sf040());
    b.program(0x100, 0x00);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x200) & 0x80);
    b.wait(b.s.program_us);
    b.chip_erase();
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x300) & 0x80);
    TEST_ASSERT_NOT_EQUAL(b.read(0x300) & 0x40, b.read(0x300) & 0x40);
    b.wait(b.s.chip_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x100));
    ASSERT_CLEAN(b.c);
}

/* SST39SF0x0A.pdf p.6-8: Software ID Entry AA/55/90, BF at 0, B7 at 1; exit
 * with F0 or AA/55/F0 (note 6: equivalent). */
void test_sst39sf040_software_id(void) {
    Bench b(sst39sf040());
    b.autoselect();
    TEST_ASSERT_EQUAL_HEX8(0xBF, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(0xB7, b.read(0x00001));
    b.reset();
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    b.autoselect();
    b.unlock();
    b.w(0x5555, 0xF0);
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    ASSERT_CLEAN(b.c);
}

/* SST39SF0x0A.pdf p.8 Table 4-2: no Erase Suspend. p.9: A9 has no
 * high-voltage function. */
void test_sst39sf040_has_no_erase_suspend(void) {
    Bench b(sst39sf040());
    TEST_ASSERT_EQUAL_HEX8(0, b.c.high_voltage_pins());
    b.sector_erase(0x1000);
    b.w(0x0, 0xB0);
    b.wait(30);
    TEST_ASSERT_FALSE(b.c.erase_suspended());
    TEST_ASSERT_TRUE(b.c.busy());
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------------------- negative tests */

/* hv_abs: A9 at 13 V (AM29F040B.pdf p.17). */
void test_nor_rule_hv_abs_a9(void) {
    Bench b(am29f040b());
    b.d.a9(13000);
    ASSERT_ONLY_RULE(b.c, "hv_abs", "AM29F040B.pdf p.17");
}

/* hv_abs: /OE at 13 V (AM29F040B.pdf p.17). */
void test_nor_rule_hv_abs_oe(void) {
    Bench b(am29f040b());
    b.d.oe_hv(13000);
    ASSERT_ONLY_RULE(b.c, "hv_abs", "AM29F040B.pdf p.17");
}

/* command_during_erase: a reset while the sector erase runs
 * (HY29F040A.pdf p.9-10). */
void test_nor_rule_command_during_erase(void) {
    Bench b(hy29f040a());
    b.sector_erase(0x10000);
    b.wait(b.s.erase_window_us + 1);
    b.reset();
    ASSERT_ONLY_RULE(b.c, "command_during_erase", "HY29F040A.pdf p.9");
}

/* suspended_sector_program: a program in the suspended sector
 * (AM29F040B.pdf p.11). */
void test_nor_rule_suspended_sector_program(void) {
    Bench b(am29f040b());
    b.sector_erase(0x10000);
    b.w(0x0, 0xB0);
    b.program(0x10005, 0x12);
    ASSERT_ONLY_RULE(b.c, "suspended_sector_program", "AM29F040B.pdf p.10");
}

/* program_not_erased: a program of a byte that is not erased
 * (SST39SF0x0A.pdf p.5). */
void test_nor_rule_program_not_erased(void) {
    Bench b(sst39sf040());
    b.c.mem[0x10] = 0x0F;
    b.program(0x10, 0x05);
    ASSERT_ONLY_RULE(b.c, "program_not_erased", "SST39SF0x0A.pdf p.5");
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0x05, b.c.mem[0x10]);
}

/* id_address: an SST ID read at address 2 (SST39SF0x0A.pdf p.8 note 5). */
void test_nor_rule_id_address_sst(void) {
    Bench b(sst39sf040());
    b.autoselect();
    b.read(0x00002);
    ASSERT_ONLY_RULE(b.c, "id_address", "SST39SF0x0A.pdf p.8");
}

/* id_address: an autoselect read at XX03 (AM29F040B.pdf p.9). */
void test_nor_rule_id_address_amd(void) {
    Bench b(am29f040b());
    b.autoselect();
    b.read(0x00003);
    ASSERT_ONLY_RULE(b.c, "id_address", "AM29F040B.pdf p.7-9");
}

/* vh_level: A9 at 11 V for the autoselect (AM29F040B.pdf p.7). */
void test_nor_rule_vh_level(void) {
    Bench b(am29f040b());
    b.d.a9(11000);
    b.read(0x00000);
    ASSERT_ONLY_RULE(b.c, "vh_level", "AM29F040B.pdf p.7");
}

/* hw_id_address: A9 at VID with A6 high (AM29F040B.pdf p.8 Table 3). */
void test_nor_rule_hw_id_address(void) {
    Bench b(am29f040b());
    b.d.a9(12000);
    b.read(0x00040);
    ASSERT_ONLY_RULE(b.c, "hw_id_address", "AM29F040B.pdf p.7");
}

/* vh_level: /OE at 11 V for the sector protect (HY29F040A.pdf p.6). */
void test_nor_rule_vh_level_protect(void) {
    Bench b(hy29f040a());
    b.d.a9(12000);
    b.d.oe_hv(11000);
    b.d.ce(true);
    b.d.we(true);
    ASSERT_ONLY_RULE(b.c, "vh_level", "HY29F040A.pdf p.4-6");
}

void run_nor_flash_tests(void) {
    RUN_TEST(test_am29f040b_read);
    RUN_TEST(test_am29f040b_program);
    RUN_TEST(test_am29f040b_zero_to_one_sets_dq5);
    RUN_TEST(test_am29f040b_chip_erase);
    RUN_TEST(test_am29f040b_sector_erase_window_adds_sectors);
    RUN_TEST(test_am29f040b_command_in_the_window_cancels_the_erase);
    RUN_TEST(test_am29f040b_erase_suspend_and_resume);
    RUN_TEST(test_am29f040b_erase_suspend_ignored_in_a_chip_erase);
    RUN_TEST(test_am29f040b_status_bits);
    RUN_TEST(test_am29f040b_status_at_another_address);
    RUN_TEST(test_am29f040b_reset_is_ignored_during_a_program);
    RUN_TEST(test_am29f040b_software_autoselect);
    RUN_TEST(test_am29f040b_hardware_autoselect);
    RUN_TEST(test_am29f040b_protected_sectors);
    RUN_TEST(test_am29f002bt_boot_sector_map);
    RUN_TEST(test_hy29f040a_sector_erase_window);
    RUN_TEST(test_hy29f040a_erase_suspend_and_resume);
    RUN_TEST(test_hy29f040a_electronic_id);
    RUN_TEST(test_hy29f040a_sector_protect);
    RUN_TEST(test_sst39sf040_program);
    RUN_TEST(test_sst39sf040_sector_erase);
    RUN_TEST(test_sst39sf040_status_bits);
    RUN_TEST(test_sst39sf040_software_id);
    RUN_TEST(test_sst39sf040_has_no_erase_suspend);
    RUN_TEST(test_nor_rule_hv_abs_a9);
    RUN_TEST(test_nor_rule_hv_abs_oe);
    RUN_TEST(test_nor_rule_command_during_erase);
    RUN_TEST(test_nor_rule_suspended_sector_program);
    RUN_TEST(test_nor_rule_program_not_erased);
    RUN_TEST(test_nor_rule_id_address_sst);
    RUN_TEST(test_nor_rule_id_address_amd);
    RUN_TEST(test_nor_rule_vh_level);
    RUN_TEST(test_nor_rule_hw_id_address);
    RUN_TEST(test_nor_rule_vh_level_protect);
}
