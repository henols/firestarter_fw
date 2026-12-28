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

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <utility>

#include "../_shared/ds_models/nor_flash_parts.h"
#include "../_shared/ds_pins.h"
#include "selftest.h"

using namespace ds;

namespace {

struct Bench {
    /* /RESET (if the part has it) is held high. */
    explicit Bench(const NorSpec& spec) : s(spec), c(spec), d(c, false) {
        if (s.reset_line) {
            d.lines(1u << s.reset_line);
        }
    }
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
    void sector_erase(uint32_t a) { erase6(a, s.sector_erase_cmd ? s.sector_erase_cmd : 0x30); }
    void autoselect() {
        unlock();
        w(s.unlock1, 0x90);
    }
    void reset() { w(0, 0xF0); }
    /* The ID entry and the ID exit with the pause of the datasheet. */
    void id_entry() {
        autoselect();
        wait(s.id_pause_us);
    }
    void id_exit() {
        reset();
        wait(s.id_pause_us);
    }
    void reset_pin(bool high) { d.lines(high ? 1u << s.reset_line : 0); }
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
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x00000));
    TEST_ASSERT_EQUAL_HEX8(0xA4, b.read(0x00001));
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x70002));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x00002));
    b.d.a9(LOGIC_LOW);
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
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0xAD, b.read(0x00000));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* HY29F040A.pdf p.6 and p.30 Figure 13: A9 and /OE at VID, /CE low, a /WE
 * pulse of 100 us protects the sector at A18-A16. The verify reads 01 with
 * A9 at VID, A6 = 0, A1 = 1, A0 = 0. */
void test_hy29f040a_sector_protect(void) {
    Bench b(hy29f040a());
    b.d.address(0x50000);
    b.d.a9(VPE);
    b.d.oe_hv(VPE);
    b.d.ce(true);
    b.d.we(true);
    b.d.wait(b.s.protect_pulse_us);
    b.d.we(false);
    b.d.ce(false);
    b.d.oe_hv(LOGIC_LOW);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x50002));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x40002));
    b.d.a9(LOGIC_LOW);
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

/* vh_level: A9 at VPP, not VID (VPE), for the autoselect (AM29F040B.pdf p.7). */
void test_nor_rule_vh_level(void) {
    Bench b(am29f040b());
    b.d.a9(VPP);
    b.read(0x00000);
    ASSERT_ONLY_RULE(b.c, "vh_level", "AM29F040B.pdf p.7");
}

/* hw_id_address: A9 at VID with A6 high (AM29F040B.pdf p.8 Table 3). */
void test_nor_rule_hw_id_address(void) {
    Bench b(am29f040b());
    b.d.a9(VPE);
    b.read(0x00040);
    ASSERT_ONLY_RULE(b.c, "hw_id_address", "AM29F040B.pdf p.7");
}

/* vh_level: /OE at VPP, not VID (VPE), for the sector protect (HY29F040A.pdf p.6). */
void test_nor_rule_vh_level_protect(void) {
    Bench b(hy29f040a());
    b.d.a9(VPE);
    b.d.oe_hv(VPP);
    b.d.ce(true);
    b.d.we(true);
    ASSERT_ONLY_RULE(b.c, "vh_level", "HY29F040A.pdf p.4-6");
}

/* ----------------------------------------- the parts of folders 12-17 */

/* Each reference helper plays one function of the feature matrix with the
 * values of the spec, and asserts the documented result with no rule broken.
 * NOR_PART_SELFTESTS makes the tests of one part. */

/* An address in the middle of the part, not in a boot block. */
static uint32_t mid_address(const NorSpec& s) {
    return s.size / 2 + 0x123;
}

/* Program AA/55/A0, PA/PD; DQ7 is the complement while it runs (program
 * section of the part); then the datum. */
static void ref_program(const NorSpec& s) {
    Bench b(s);
    const uint32_t a = mid_address(s);
    b.program(a, 0x5A);
    TEST_ASSERT_TRUE_MESSAGE(b.c.busy(), s.part);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x80, b.read(a) & 0x80, s.part);
    b.wait(b.s.program_us);
    b.wait(b.s.outputs_settle_us);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x5A, b.read(a), s.part);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.programs_started);
    TEST_ASSERT_TRUE_MESSAGE(b.c.in_read_mode(), s.part);
    ASSERT_CLEAN(b.c);
}

/* DQ6 toggles on each read cycle while the program runs. */
static void ref_toggle(const NorSpec& s) {
    Bench b(s);
    b.program(mid_address(s), 0x00);
    const uint8_t r1 = b.read(mid_address(s));
    const uint8_t r2 = b.read(mid_address(s));
    TEST_ASSERT_NOT_EQUAL_MESSAGE(r1 & 0x40, r2 & 0x40, s.part);
    ASSERT_CLEAN(b.c);
}

/* Chip erase AA/55/80/AA/55/10: every byte FF. */
static void ref_chip_erase(const NorSpec& s) {
    Bench b(s);
    b.fill(0, s.size, 0x00);
    b.chip_erase();
    TEST_ASSERT_TRUE_MESSAGE(b.c.busy(), s.part);
    b.wait(s.chip_erase_us);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.read(0), s.part);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.c.mem[s.size - 1], s.part);
    TEST_ASSERT_EQUAL_UINT32(1, b.c.chip_erases);
    ASSERT_CLEAN(b.c);
}

/* Sector erase of sector `sec`: the sectors of its group (the sector alone
 * without erase_groups) are FF, the others keep their data. */
static void ref_sector_erase(const NorSpec& s, int sec) {
    Bench b(s);
    b.fill(0, s.size, 0x00);
    b.sector_erase(s.sector_starts[sec] + 0x10);
    b.wait(s.erase_window_us + s.sector_erase_us + 1);
    const uint32_t group = s.erase_groups ? s.erase_groups[sec] : 0;
    for (int i = 0; i < s.sector_count; i++) {
        const bool erased = s.erase_groups ? ((group >> i) & 1u) != 0 : i == sec;
        const uint32_t end = b.c.sector_end(i);
        char msg[96];
        snprintf(msg, sizeof(msg), "%s: sector %d of a sector erase of sector %d", s.part, i, sec);
        if (i < 64 || erased) {
            TEST_ASSERT_EQUAL_HEX8_MESSAGE(erased ? 0xFF : 0x00, b.c.mem[s.sector_starts[i]], msg);
            TEST_ASSERT_EQUAL_HEX8_MESSAGE(erased ? 0xFF : 0x00, b.c.mem[end - 1], msg);
        }
    }
    TEST_ASSERT_TRUE_MESSAGE(b.c.in_read_mode(), s.part);
    ASSERT_CLEAN(b.c);
}

/* Software ID: the entry, the codes, the exit (with the pauses of the
 * datasheet). */
static void ref_software_id(const NorSpec& s) {
    Bench b(s);
    b.c.mem[0] = 0x33;
    b.id_entry();
    if (s.ids) {
        for (int i = 0; i < s.id_count; i++) {
            TEST_ASSERT_EQUAL_HEX8_MESSAGE(s.ids[i].value, b.read(s.ids[i].address), s.part);
        }
    } else {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(s.manufacturer_id, b.read(0), s.part);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(s.device_id, b.read(1), s.part);
    }
    b.id_exit();
    TEST_ASSERT_TRUE_MESSAGE(b.c.in_read_mode(), s.part);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x33, b.read(0), s.part);
    ASSERT_CLEAN(b.c);
}

/* The lock query in ID mode: unlocked, then locked (fault injection). */
static void ref_lock_query(const NorSpec& s) {
    Bench b(s);
    uint32_t a = 0x02;
    uint8_t unlocked = 0x00, locked = 0x01;
    if (s.lock_query == NOR_LQ_BOOT) {
        a = s.lock_address;
        unlocked = s.lock_bits ? (uint8_t)~s.lock_bits : 0x00;
        locked = s.lock_bits ? 0xFF : 0x01;
    }
    b.id_entry();
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(unlocked, b.read(a), s.part);
    b.c.protected_sectors.insert(b.c.sector_of(a));
    b.c.chip_protected = s.lock_query == NOR_LQ_CHIP;
    b.c.boot_locked = s.lock_query == NOR_LQ_BOOT;
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(locked, b.read(a), s.part);
    b.id_exit();
    ASSERT_CLEAN(b.c);
}

/* Hardware ID: A9 at VID, the other address bits low. */
static void ref_hardware_id(const NorSpec& s) {
    Bench b(s);
    TEST_ASSERT_TRUE_MESSAGE((b.c.high_voltage_pins() & HV_A9) != 0, s.part);
    b.d.a9(VPE);
    if (s.ids) {
        for (int i = 0; i < s.id_count; i++) {
            const uint32_t a = s.ids[i].address;
            if ((a & ~(0x3u | s.hw_id_select)) == 0) {
                TEST_ASSERT_EQUAL_HEX8_MESSAGE(s.ids[i].value, b.read(a), s.part);
            }
        }
    } else {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(s.manufacturer_id, b.read(0), s.part);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(s.device_id, b.read(1), s.part);
    }
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* /RESET low stops a program, sets the outputs off; high again: read mode. */
static void ref_reset_pin(const NorSpec& s) {
    Bench b(s);
    const uint32_t a = mid_address(s);
    b.program(a, 0x00);
    TEST_ASSERT_TRUE(b.c.busy());
    b.reset_pin(false);
    TEST_ASSERT_FALSE_MESSAGE(b.c.busy(), "the operation stops");
    Pins read_pins = b.d.p;
    read_pins.ce_low = true;
    read_pins.oe_low = true;
    read_pins.oe = LOGIC_LOW;
    TEST_ASSERT_FALSE_MESSAGE(b.c.outputs_enabled(read_pins), "the outputs are off");
    b.reset_pin(true);
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    ASSERT_CLEAN(b.c);
}

#define NOR_PART_SELFTESTS(name, SPEC, SEC)                                       \
    void test_##name##_program(void) { ref_program(SPEC); }                       \
    void test_##name##_toggle_bit(void) { ref_toggle(SPEC); }                     \
    void test_##name##_chip_erase(void) { ref_chip_erase(SPEC); }                 \
    void test_##name##_sector_erase(void) {                                       \
        if (!(SPEC).no_sector_erase) {                                            \
            ref_sector_erase(SPEC, SEC);                                          \
        }                                                                         \
    }                                                                             \
    void test_##name##_software_id(void) { ref_software_id(SPEC); }               \
    void test_##name##_lock_query(void) {                                         \
        if ((SPEC).lock_query != NOR_LQ_NONE) {                                   \
            ref_lock_query(SPEC);                                                 \
        }                                                                         \
    }                                                                             \
    void test_##name##_hardware_id(void) {                                        \
        if ((SPEC).has_vid) {                                                      \
            ref_hardware_id(SPEC);                                                \
        }                                                                         \
    }                                                                             \
    void test_##name##_reset_pin(void) {                                          \
        if ((SPEC).reset_line) {                                                  \
            ref_reset_pin(SPEC);                                                  \
        }                                                                         \
    }

#define NOR_PART_RUN(name)                   \
    RUN_TEST(test_##name##_program);         \
    RUN_TEST(test_##name##_toggle_bit);      \
    RUN_TEST(test_##name##_chip_erase);      \
    RUN_TEST(test_##name##_sector_erase);    \
    RUN_TEST(test_##name##_software_id);     \
    RUN_TEST(test_##name##_lock_query);      \
    RUN_TEST(test_##name##_hardware_id);     \
    RUN_TEST(test_##name##_reset_pin)

/* The sector of each part for its sector erase test: one in the middle, or
 * the MMB1 group of the five-block parts. */
NOR_PART_SELFTESTS(am29f002nbt, am29f002nbt(), 4)
NOR_PART_SELFTESTS(at49f002, at49f002(), 3)
NOR_PART_SELFTESTS(at49f002n, at49f002n(), 1)
NOR_PART_SELFTESTS(at49f002t, at49f002t(), 1)
NOR_PART_SELFTESTS(at49f002nt, at49f002nt(), 3)
NOR_PART_SELFTESTS(at49f002a, at49f002a(), 3)
NOR_PART_SELFTESTS(at49f002an, at49f002an(), 5)
NOR_PART_SELFTESTS(at49f002at, at49f002at(), 4)
NOR_PART_SELFTESTS(at49f002ant, at49f002ant(), 2)
NOR_PART_SELFTESTS(at49f001, at49f001(), 3)
NOR_PART_SELFTESTS(at49f001t, at49f001t(), 1)
NOR_PART_SELFTESTS(at49f001a, at49f001a(), 3)
NOR_PART_SELFTESTS(at49f001at, at49f001at(), 1)
NOR_PART_SELFTESTS(at49f040, at49f040(), 1)
NOR_PART_SELFTESTS(w49f002u, w49f002u(), 1)
NOR_PART_SELFTESTS(sst29sf512, sst29sf512(), 100)
NOR_PART_SELFTESTS(sst29sf010, sst29sf010(), 513)
NOR_PART_SELFTESTS(sst29sf020, sst29sf020(), 2047)
NOR_PART_SELFTESTS(sst29sf040, sst29sf040(), 4000)
NOR_PART_SELFTESTS(am29f010b, am29f010b(), 5)
NOR_PART_SELFTESTS(a29002t, a29002t(), 4)
NOR_PART_SELFTESTS(a29002u, a29002u(), 1)
NOR_PART_SELFTESTS(a290021t, a290021t(), 2)
NOR_PART_SELFTESTS(a290021u, a290021u(), 6)
NOR_PART_SELFTESTS(a29001t, a29001t(), 4)
NOR_PART_SELFTESTS(a29001u, a29001u(), 1)
NOR_PART_SELFTESTS(am29f002bb, am29f002bb(), 4)
NOR_PART_SELFTESTS(am29f002nbb, am29f002nbb(), 4)
NOR_PART_SELFTESTS(a290011t, a290011t(), 4)
NOR_PART_SELFTESTS(a290011u, a290011u(), 1)
NOR_PART_SELFTESTS(at49f040t, at49f040t(), 0)
NOR_PART_SELFTESTS(sst39sf010a, sst39sf010a(), 5)
NOR_PART_SELFTESTS(sst39sf020a, sst39sf020a(), 40)
NOR_PART_SELFTESTS(as29f002t, as29f002t(), 5)
NOR_PART_SELFTESTS(as29f002b, as29f002b(), 2)
NOR_PART_SELFTESTS(f49b002ua, f49b002ua(), 2)
NOR_PART_SELFTESTS(hy29f002t, hy29f002t(), 3)
NOR_PART_SELFTESTS(m29f002t, m29f002t(), 4)
NOR_PART_SELFTESTS(m29f002b, m29f002b(), 3)
NOR_PART_SELFTESTS(m29f002nt, m29f002nt(), 1)
NOR_PART_SELFTESTS(mbm29f002t, mbm29f002t(), 6)
NOR_PART_SELFTESTS(mbm29f002b, mbm29f002b(), 0)
NOR_PART_SELFTESTS(mx29f001t, mx29f001t(), 4)
NOR_PART_SELFTESTS(mx29f001b, mx29f001b(), 2)
NOR_PART_SELFTESTS(mx29f002t, mx29f002t(), 5)
NOR_PART_SELFTESTS(mx29f002b, mx29f002b(), 1)
NOR_PART_SELFTESTS(mx29f002nt, mx29f002nt(), 6)
NOR_PART_SELFTESTS(mx29f002nb, mx29f002nb(), 3)
NOR_PART_SELFTESTS(mx29f004t, mx29f004t(), 9)
NOR_PART_SELFTESTS(mx29f004b, mx29f004b(), 2)
NOR_PART_SELFTESTS(mx29f022t, mx29f022t(), 4)
NOR_PART_SELFTESTS(mx29f022b, mx29f022b(), 1)
NOR_PART_SELFTESTS(mx29f022nt, mx29f022nt(), 0)
NOR_PART_SELFTESTS(mx29f022nb, mx29f022nb(), 6)
NOR_PART_SELFTESTS(pm29f002t, pm29f002t(), 1)
NOR_PART_SELFTESTS(pm29f002b, pm29f002b(), 3)
NOR_PART_SELFTESTS(a29010, a29010(), 2)
NOR_PART_SELFTESTS(a29512, a29512(), 1)
NOR_PART_SELFTESTS(a29040, a29040(), 6)
NOR_PART_SELFTESTS(en29f010, en29f010(), 3)
NOR_PART_SELFTESTS(en29f512, en29f512(), 2)
NOR_PART_SELFTESTS(en29f040, en29f040(), 7)
NOR_PART_SELFTESTS(m29f040b, m29f040b(), 4)
NOR_PART_SELFTESTS(m29f010b, m29f010b(), 7)
NOR_PART_SELFTESTS(nx29f010, nx29f010(), 2)
NOR_PART_SELFTESTS(pm39f010, pm39f010(), 17)
NOR_PART_SELFTESTS(pm39f020, pm39f020(), 40)
NOR_PART_SELFTESTS(pm39f040, pm39f040(), 120)
NOR_PART_SELFTESTS(s29c51002t, s29c51002t(), 300)
NOR_PART_SELFTESTS(s29c51002b, s29c51002b(), 40)
NOR_PART_SELFTESTS(v29c51002t, v29c51002t(), 100)
NOR_PART_SELFTESTS(v29c51002b, v29c51002b(), 500)
NOR_PART_SELFTESTS(s29c51001t, s29c51001t(), 100)
NOR_PART_SELFTESTS(s29c51001b, s29c51001b(), 200)
NOR_PART_SELFTESTS(f29c51001t, f29c51001t(), 100)
NOR_PART_SELFTESTS(f29c51001b, f29c51001b(), 200)
NOR_PART_SELFTESTS(im29f001t, im29f001t(), 100)
NOR_PART_SELFTESTS(im29f001b, im29f001b(), 200)
NOR_PART_SELFTESTS(v29c51001t, v29c51001t(), 100)
NOR_PART_SELFTESTS(v29c51001b, v29c51001b(), 200)
NOR_PART_SELFTESTS(s29c51004t, s29c51004t(), 300)
NOR_PART_SELFTESTS(s29c51004b, s29c51004b(), 40)
NOR_PART_SELFTESTS(f29c51004t, f29c51004t(), 300)
NOR_PART_SELFTESTS(f29c51004b, f29c51004b(), 40)
NOR_PART_SELFTESTS(v29c51004t, v29c51004t(), 300)
NOR_PART_SELFTESTS(v29c51004b, v29c51004b(), 40)
NOR_PART_SELFTESTS(w39f010, w39f010(), 9)

/* ------------------------------------------------ functions of one part */

/* Memory_Datasheets/12/AT49F002.pdf p.5, p.11: the lockout AA/55/80/AA/55/40, then PAUSE 1 s.
 * p.3: then a program in the boot block changes nothing and a chip erase
 * skips the boot block. p.4: 00002H reads I/O0 = 1. */
void test_at49f002_boot_block_lockout(void) {
    Bench b(at49f002());
    b.erase6(b.s.unlock1, 0x40);
    b.wait(b.s.lockout_us);
    TEST_ASSERT_TRUE(b.c.boot_locked);
    b.program(0x0100, 0x00);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0100]);
    b.fill(0, b.s.size, 0x00);
    b.chip_erase();
    b.wait(b.s.chip_erase_us);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.c.mem[0x3FFF], "p.3: the boot block stays");
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x4000]);
    b.autoselect();
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x00002) & 0x01);
    b.reset();
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/12/AT49F002.pdf p.5 note 4: SA in the boot block: "Nothing will happen". */
void test_at49f002_boot_block_sector_erase_does_nothing(void) {
    Bench b(at49f002());
    b.fill(0, b.s.size, 0x00);
    b.sector_erase(0x01000);
    b.wait(b.s.sector_erase_us);
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x01000]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/12/AT49F002A.pdf p.14 note 2: the additional device code 0FH at 0003H. */
void test_at49f002a_additional_device_code(void) {
    Bench b(at49f002a());
    b.autoselect();
    TEST_ASSERT_EQUAL_HEX8(0x0F, b.read(0x00003));
    b.reset();
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/13/W49F002U.pdf p.6 note 3: an SA in MMB1 erases MMB1, PB1 and PB2. */
void test_w49f002u_mmb1_erase_takes_the_parameter_blocks(void) {
    Bench b(w49f002u());
    b.fill(0, b.s.size, 0x00);
    b.sector_erase(0x20000);
    b.wait(b.s.sector_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x37FFF]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x38000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x3BFFF]);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.c.mem[0x3C000], "the boot block stays");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.c.mem[0x1FFFF], "MMB2 stays");
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/14/SST29SF512-010-020-040.pdf p.7: SAX/20H erases one 128-byte sector; 30H
 * is not the sector erase. */
void test_sst29sf040_sector_erase_code_20(void) {
    Bench b(sst29sf040());
    b.fill(0, 0x400, 0x00);
    b.erase6(0x180, 0x30);
    TEST_ASSERT_TRUE_MESSAGE(b.c.in_read_mode(), "30H aborts to read mode");
    b.sector_erase(0x180);
    b.wait(b.s.sector_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x180]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1FF]);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x17F]);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x200]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/16/MX29F001.pdf p.6 Table 2, p.30-31: A9 and /OE at VID, a /WE pulse of
 * tWPP1 protects the chip (A6 low), of tWPP2 unprotects it (A6 high). */
void test_mx29f001_chip_protect_and_unprotect_12v(void) {
    Bench b(mx29f001t());
    b.d.address(0x00000);
    b.d.a9(VPE);
    b.d.oe_hv(VPE);
    b.d.ce(true);
    b.d.we(true);
    b.d.wait(b.s.protect_pulse_us);
    b.d.we(false);
    b.d.ce(false);
    b.d.oe_hv(LOGIC_LOW);
    TEST_ASSERT_TRUE(b.c.chip_protected);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x00002));
    b.d.address(0x00040);
    b.d.oe_hv(VPE);
    b.d.ce(true);
    b.d.we(true);
    b.d.wait(b.s.unprotect_pulse_us);
    b.d.we(false);
    b.d.ce(false);
    b.d.oe_hv(LOGIC_LOW);
    b.d.a9(LOGIC_LOW);
    TEST_ASSERT_FALSE(b.c.chip_protected);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/16/MX29F001.pdf p.5 Table 1, p.6 note 6, p.34: AA/55/80/AA/55/20, then a
 * write with A9 high and A6 low protects the chip (no 12 V); the verify
 * reads A1 and A9 high. A6 high unprotects. */
void test_mx29f001_chip_protect_without_12v(void) {
    Bench b(mx29f001t());
    b.erase6(b.s.unlock1, 0x20);
    b.w(0x00200, 0x00);
    TEST_ASSERT_TRUE(b.c.chip_protected);
    b.wait(b.s.protect_pulse_us);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x00202));
    b.program(0x100, 0x00);
    b.wait(b.s.protected_program_us);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.c.mem[0x100], "p.12: no program");
    b.erase6(b.s.unlock1, 0x20);
    b.w(0x00240, 0x00);
    b.wait(b.s.unprotect_pulse_us);
    TEST_ASSERT_FALSE(b.c.chip_protected);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/16/MX29F002-002N.pdf p.12: A9 and /OE at VID and a /WE pulse protect the
 * sector at the address. */
void test_mx29f002_sector_protect(void) {
    Bench b(mx29f002nt());
    b.d.address(0x20000);
    b.d.a9(VPE);
    b.d.oe_hv(VPE);
    b.d.ce(true);
    b.d.we(true);
    b.d.wait(b.s.protect_pulse_us);
    b.d.we(false);
    b.d.ce(false);
    b.d.oe_hv(LOGIC_LOW);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x20002));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x10002));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/16/PM29F002.pdf p.7, p.11: the lockout, a 500 ms pause; the part is then in
 * ID mode: the query reads 01 at the boot block with A1 = 1, A0 = 0, and the
 * Product ID Exit is needed. */
void test_pm29f002_boot_block_lockout(void) {
    Bench b(pm29f002t());
    b.erase6(b.s.unlock1, 0x40);
    b.wait(b.s.lockout_us);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x3C352 & ~0x1u));
    b.reset();
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    b.program(0x3C000, 0x00);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x3C000]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/17/M29F040B.pdf p.7: Unlock Bypass 20, then A0/PA-PD; 90/00 ends it. */
void test_m29f040b_unlock_bypass(void) {
    Bench b(m29f040b());
    b.unlock();
    b.w(b.s.unlock1, 0x20);
    TEST_ASSERT_TRUE(b.c.in_bypass());
    b.w(0x0, 0xA0);
    b.w(0x12345, 0x5A);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.c.mem[0x12345]);
    b.w(0x0, 0x90);
    b.w(0x0, 0x00);
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/17/M29F040B.pdf p.6: a reset during a block erase aborts it in 10 us. */
void test_m29f040b_reset_ends_an_erase(void) {
    Bench b(m29f040b());
    b.sector_erase(0x10000);
    b.wait(b.s.erase_window_us + 10);
    b.reset();
    b.wait(b.s.reset_abort_us);
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/17/PM39F010-020-040.pdf p.9 Table 3: BA/50 erases one 64 KB block. */
void test_pm39f040_block_erase(void) {
    Bench b(pm39f040());
    b.fill(0, b.s.size, 0x00);
    b.erase6(0x23456, 0x50);
    b.wait(b.s.block_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x20000]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x2FFFF]);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x1FFFF]);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.c.mem[0x30000]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/17/S29C51002.pdf p.9 Table 1, p.10: /OE and A9 at VH, /CE low, /WE low lock
 * the 16 KB boot block; p.11: 3CXX2h reads 01. */
void test_s29c51002t_boot_block_lock(void) {
    Bench b(s29c51002t());
    b.d.address(0x00000);
    b.d.a9(VPE);
    b.d.oe_hv(VPE);
    b.d.ce(true);
    b.d.we(true);
    b.d.wait(b.s.protect_pulse_us);
    b.d.we(false);
    b.d.ce(false);
    b.d.oe_hv(LOGIC_LOW);
    b.d.a9(LOGIC_LOW);
    TEST_ASSERT_TRUE(b.c.boot_locked);
    b.autoselect();
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x3C552 & ~0x1u));
    b.reset();
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/17/W39F010.pdf p.8, p.12-13: 70, then a write at 1FFFF locks the top 16 KB;
 * 1FFF2h shows it, 00002h does not. */
void test_w39f010_top_boot_block_lockout(void) {
    Bench b(w39f010());
    b.erase6(b.s.unlock1, 0x70);
    b.w(0x1FFFF, 0x00);
    b.wait(b.s.lockout_us);
    b.id_entry();
    TEST_ASSERT_EQUAL_HEX8(0x03, b.read(0x1FFF2) & 0x03);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x00002) & 0x03);
    b.id_exit();
    b.program(0x1C000, 0x00);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x1C000]);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/17/EN29F040.pdf p.8 Table 5: 000h gives 7Fh, 100h gives 1Ch. */
void test_en29f040_configuration_code(void) {
    Bench b(en29f040());
    b.autoselect();
    TEST_ASSERT_EQUAL_HEX8(0x7F, b.read(0x000));
    TEST_ASSERT_EQUAL_HEX8(0x7F, b.read(0x001));
    TEST_ASSERT_EQUAL_HEX8(0x1C, b.read(0x100));
    TEST_ASSERT_EQUAL_HEX8(0x04, b.read(0x101));
    b.reset();
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/17/A29010.pdf p.11 note 4: the part decodes A11-A0, so 2AAAH is AAAH and not
 * the second unlock cycle. */
void test_a29010_unlock_decodes_a11(void) {
    Bench b(a29010());
    b.w(0x5555, 0xAA);
    b.w(0x2AAA, 0x55);
    b.w(0x5555, 0xA0);
    b.w(0x100, 0x00);
    TEST_ASSERT_FALSE_MESSAGE(b.c.busy(), "5555/2AAA is not a command");
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x100]);
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------- negative tests of more rules */

/* AM29F002B.pdf p.10: with RESET# low the part "ignores all read/write
 * attempts" and the outputs are off. The program command does not reach
 * the part, a read gives no data, the model records no violation, and
 * RESET# high gives read mode with the cell as it was. */
void test_nor_reset_low_ignores_reads_and_writes(void) {
    Bench b(am29f002bt());
    const uint32_t a = 0x1234;
    b.c.mem[a] = 0xA5;
    b.reset_pin(false);
    b.program(a, 0x00);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, b.c.bus_writes, "the writes do not reach the part");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xA5, b.c.mem[a], "the cell is not programmed");
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.read(a), "the outputs are off");
    b.reset_pin(true);
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    TEST_ASSERT_EQUAL_HEX8(0xA5, b.read(a));
    ASSERT_CLEAN(b.c);
}

/* no_sector_erase: SA/30 on the AT49F040 (Memory_Datasheets/12/AT49F040.pdf p.3). */
void test_nor_rule_no_sector_erase(void) {
    Bench b(at49f040());
    b.sector_erase(0x10000);
    ASSERT_ONLY_RULE(b.c, "no_sector_erase", "Memory_Datasheets/12/AT49F040.pdf p.3");
}

/* id_pause: a read at once after the ID entry (Memory_Datasheets/13/W49F002U.pdf p.10). */
void test_nor_rule_id_pause(void) {
    Bench b(w49f002u());
    b.autoselect();
    b.read(0x0);
    ASSERT_ONLY_RULE(b.c, "id_pause", "Memory_Datasheets/13/W49F002U.pdf p.10");
}

/* id_pause: a write at once after the ID exit (Memory_Datasheets/17/W39F010.pdf p.13). */
void test_nor_rule_id_pause_after_exit(void) {
    Bench b(w39f010());
    b.id_entry();
    b.reset();
    b.unlock();
    ASSERT_ONLY_RULE(b.c, "id_pause", "Memory_Datasheets/17/W39F010.pdf p.13");
}

/* lockout_pause: a command 1 ms after the lockout (Memory_Datasheets/12/AT49F002.pdf p.11). */
void test_nor_rule_lockout_pause(void) {
    Bench b(at49f002());
    b.erase6(b.s.unlock1, 0x40);
    b.wait(1000);
    b.unlock();
    ASSERT_ONLY_RULE(b.c, "lockout_pause", "Memory_Datasheets/12/AT49F002.pdf p.11");
}

/* cycle_gap: 60 us between two command cycles (Memory_Datasheets/17/A29010.pdf p.11 note 11). */
void test_nor_rule_cycle_gap(void) {
    Bench b(a29010());
    b.w(b.s.unlock1, 0xAA);
    b.wait(60);
    b.w(b.s.unlock2, 0x55);
    ASSERT_ONLY_RULE(b.c, "cycle_gap", "Memory_Datasheets/17/A29010.pdf p.11");
}

/* reset_wait: a read 2 us after the reset that ended an erase
 * (Memory_Datasheets/17/M29F040B.pdf p.6). */
void test_nor_rule_reset_wait(void) {
    Bench b(m29f040b());
    b.sector_erase(0x10000);
    b.wait(b.s.erase_window_us + 10);
    b.reset();
    b.read(0x10000);
    ASSERT_ONLY_RULE(b.c, "reset_wait", "Memory_Datasheets/17/M29F040B.pdf p.6");
}

/* hw_id_address: A10 high in the hardware ID (Memory_Datasheets/16/MBM29F002.pdf p.12). */
void test_nor_rule_hw_id_address_a10(void) {
    Bench b(mbm29f002t());
    b.d.a9(VPE);
    b.read(0x00400);
    ASSERT_ONLY_RULE(b.c, "hw_id_address", "Memory_Datasheets/16/MBM29F002.pdf p.12");
}

/* id_address: an AT49F002T lock query at 00002H; the top boot part reads
 * 3C002H (Memory_Datasheets/12/AT49F002.pdf p.6). */
void test_nor_rule_id_address_top_boot_lock(void) {
    Bench b(at49f002t());
    b.autoselect();
    b.read(0x00002);
    ASSERT_ONLY_RULE(b.c, "id_address", "Memory_Datasheets/12/AT49F002.pdf p.6");
}

/* program_not_erased: Memory_Datasheets/17/S29C51002.pdf p.9, a sector must be erased first. */
void test_nor_rule_program_not_erased_s29c(void) {
    Bench b(s29c51002t());
    b.c.mem[0x10] = 0x0F;
    b.program(0x10, 0x05);
    ASSERT_ONLY_RULE(b.c, "program_not_erased", "Memory_Datasheets/17/S29C51002.pdf p.9");
}

/* ------------------------------------------- fixes from the truth tables */

/* A9 and /OE at VID, /CE low and a /WE pulse of `us` at `a`. */
static void hv_we_pulse(Bench& b, uint32_t a, uint64_t us) {
    b.d.address(a);
    b.d.a9(VPE);
    b.d.oe_hv(VPE);
    b.d.ce(true);
    b.d.we(true);
    b.d.wait(us);
    b.d.we(false);
    b.d.ce(false);
    b.d.oe_hv(LOGIC_LOW);
}

/* HY29F040A.pdf p.4 Table 1 note 3 and Memory_Datasheets/16/MBM29F002.pdf
 * p.10 Table 2 note 3: /WE can be VIL in a read; /OE high then starts the
 * write. */
static void ref_read_with_we_low(const NorSpec& s) {
    Bench b(s);
    b.c.mem[0x1234] = 0xA5;
    b.d.address(0x1234);
    b.d.ce(true);
    b.d.oe(true);
    b.d.we(true);
    TEST_ASSERT_EQUAL_HEX8(0xA5, b.d.read());
    b.d.data(0xF0);
    b.d.oe(false);
    b.d.we(false);
    b.d.ce(false);
    b.d.release();
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, b.c.bus_writes, "/OE high starts the write");
    ASSERT_CLEAN(b.c);
}
void test_hy29f040a_read_with_we_low(void) { ref_read_with_we_low(hy29f040a()); }
void test_mbm29f002t_read_with_we_low(void) { ref_read_with_we_low(mbm29f002t()); }

/* The parts without the note: /WE low turns the outputs off. */
void test_am29f040b_read_with_we_low_is_off(void) {
    Bench b(am29f040b());
    b.c.mem[0x1234] = 0xA5;
    b.d.address(0x1234);
    b.d.ce(true);
    b.d.oe(true);
    b.d.we(true);
    TEST_ASSERT_FALSE(b.c.outputs_enabled(b.d.p));
}

/* Memory_Datasheets/16/HY29F002T.pdf p.6 Table 3, p.8 Figure 1, p.29: the
 * protect is A9 and OE# at VID and WE# low for tWPP1 (min 100 us). */
void test_hy29f002t_sector_protect(void) {
    Bench b(hy29f002t());
    hv_we_pulse(b, 0x10000, b.s.protect_pulse_us - 1);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x00, b.read(0x10002), "a pulse shorter than tWPP1");
    hv_we_pulse(b, 0x10000, b.s.protect_pulse_us);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x10002));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x20002));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/16/AS29F002.pdf p.3 Operating modes: "Enable sector
 * protect" with A6 L, "Sector unprotect" with A6 H (all sectors, p.4). */
void test_as29f002t_sector_protect_and_unprotect(void) {
    Bench b(as29f002t());
    hv_we_pulse(b, 0x10002, b.s.protect_pulse_us);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x10002));
    hv_we_pulse(b, 0x10042, b.s.unprotect_pulse_us);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x10002));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/17/EN29F010.pdf p.5 Table 3: SECTOR PROTECTION (A6 L),
 * VERIFY SECTOR UNPROTECTION (A6 H), SECTOR UNPROTECTION (A6 H, A1 H);
 * Table 4: the device ID with A8 X. */
void test_en29f010_sector_protect_and_unprotect(void) {
    Bench b(en29f010());
    hv_we_pulse(b, 0x04000, b.s.protect_pulse_us);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x04002));
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x01, b.read(0x04042), "the verify with A6 H");
    TEST_ASSERT_EQUAL_HEX8(0x20, b.read(0x00101));
    hv_we_pulse(b, 0x04042, b.s.unprotect_pulse_us);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x04042));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/16/F49B002UA.pdf p.4 Table 3: A3 or A2 high gives 7FH,
 * both low 8CH. */
void test_f49b002ua_hardware_id_a3_a2(void) {
    Bench b(f49b002ua());
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0x7F, b.read(0x4));
    TEST_ASSERT_EQUAL_HEX8(0x7F, b.read(0x8));
    TEST_ASSERT_EQUAL_HEX8(0x7F, b.read(0xC));
    TEST_ASSERT_EQUAL_HEX8(0x8C, b.read(0x0));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x1));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/16/MX29F001.pdf p.12: in the protect verify the address
 * bits except A1 are don't care (A0 too). */
void test_mx29f001_protect_verify_a0_dont_care(void) {
    Bench b(mx29f001t());
    hv_we_pulse(b, 0x00000, b.s.protect_pulse_us);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x00002));
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x00003));
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x1FFFF));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/17/NX29F010.pdf p.5 Table 4: A8-A2 X in the
 * hardware ID. */
void test_nx29f010_hardware_id_a8_a2_dont_care(void) {
    Bench b(nx29f010());
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0x1FC));
    TEST_ASSERT_EQUAL_HEX8(0x20, b.read(0x1FD));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x1FE));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* ---------------------------------------------------------------- pinouts */

/* Every spec of nor_flash_parts.h. */
static const NorSpec& (*const kNorAllSpecs[])() = {
    am29f040b, am29f002bt, am29f002nbt, hy29f040a, sst39sf040, at49f002, at49f002n, at49f002t,
    at49f002nt, at49f002a, at49f002an, at49f002at, at49f002ant, at49f001, at49f001t, at49f001a,
    at49f001at, at49f040, w49f002u, sst29sf512,
    sst29sf010, sst29sf020, sst29sf040, am29f010b, a29002t, a29002u, a290021t, a290021u, a29001t, a29001u,
    a290011t, a290011u, am29f002bb, am29f002nbb, at49f040t, sst39sf010a, sst39sf020a, as29f002t,
    as29f002b, f49b002ua, hy29f002t, m29f002t, m29f002b, m29f002nt, mbm29f002t, mbm29f002b,
    mx29f001t, mx29f001b, mx29f002t, mx29f002b, mx29f002nt, mx29f002nb, mx29f004t, mx29f004b,
    mx29f022t, mx29f022b, mx29f022nt, mx29f022nb, pm29f002t, pm29f002b, a29010, a29512, a29040,
    en29f010, en29f512, en29f040, m29f040b, m29f010b, nx29f010, pm39f010, pm39f020, pm39f040,
    s29c51002t, s29c51002b, v29c51002t, v29c51002b,
    s29c51001t, s29c51001b, f29c51001t, f29c51001b, im29f001t, im29f001b, v29c51001t, v29c51001b,
    s29c51004t, s29c51004b, f29c51004t, f29c51004b, v29c51004t, v29c51004b, w39f010,
};

/* Each difference between the DIP pinout of a spec and its other fields:
 * the pinout has 32 pins, each of A0 to A(n-1) of the part size, DQ0-DQ7,
 * CE, OE, WE, VCC and GND on one pin, and no higher address pin. reset_line
 * is the bus line of the RESET pin, 0 when the drawing has none. A spec with
 * no DIP pinout (cite nullptr) has no pins. */
static std::vector<std::string> nor_pinout_problems(const NorSpec& s) {
    std::vector<std::string> out;
    const Pinout& p = s.pinout;
    const std::string part = s.part;
    if (p.cite == nullptr) {
        if (p.pins != 0 || !p.pin.empty()) {
            out.push_back(part + ": pins without a cite");
        }
        return out;
    }
    if (p.pins != 32 || p.pin.size() != 32) {
        out.push_back(part + ": not 32 pins");
        return out;
    }
    auto count = [&p](const std::string& token) {
        int n = 0;
        for (const std::string& name : p.pin) {
            n += has_token(name, token.c_str()) ? 1 : 0;
        }
        return n;
    };
    int bits = 0;
    while (((uint32_t)1 << bits) < s.size) {
        bits++;
    }
    for (int a = 0; a < bits; a++) {
        if (count("A" + std::to_string(a)) != 1) {
            out.push_back(part + ": A" + std::to_string(a) + " is not on one pin");
        }
    }
    for (const std::string& name : p.pin) {
        if (address_bit(name) >= bits) {
            out.push_back(part + ": " + name + " is above the part size");
        }
    }
    for (int d = 0; d < 8; d++) {
        if (count("DQ" + std::to_string(d)) != 1) {
            out.push_back(part + ": DQ" + std::to_string(d) + " is not on one pin");
        }
    }
    for (const char* t : {"CE", "OE", "WE", "VCC", "GND"}) {
        if (count(t) != 1) {
            out.push_back(part + ": " + t + " is not on one pin");
        }
    }
    const uint8_t reset = pin_with(p, "RESET") ? line_of(p, "RESET") : 0;
    if (s.reset_line != reset) {
        out.push_back(part + ": reset_line " + std::to_string(s.reset_line) + ", the RESET pin of " + p.cite +
                      " is on line " + std::to_string(reset));
    }
    return out;
}

/* The DIP pinout of every spec agrees with the spec (nor_pinout_problems). */
void test_nor_pinouts_agree_with_the_specs(void) {
    std::vector<std::string> all;
    for (const auto spec : kNorAllSpecs) {
        const std::vector<std::string> v = nor_pinout_problems(spec());
        all.insert(all.end(), v.begin(), v.end());
    }
    TEST_ASSERT_TRUE_MESSAGE(all.empty(), joined(all).c_str());
}

/* Negative: a reset_line that is not the line of the RESET pin, a missing
 * address pin and an address pin above the part size each fail. */
void test_nor_pinout_problems_are_found(void) {
    NorSpec s = am29f002bt();
    s.reset_line = 0;
    TEST_ASSERT_TRUE(joined(nor_pinout_problems(s)).find("reset_line 0") != std::string::npos);
    s = am29f002nbt();
    s.reset_line = 21;
    TEST_ASSERT_TRUE(joined(nor_pinout_problems(s)).find("reset_line 21") != std::string::npos);
    s = am29f040b();
    s.pinout.pin[0] = "NC";
    TEST_ASSERT_TRUE(joined(nor_pinout_problems(s)).find("A18 is not on one pin") != std::string::npos);
    s = am29f010b();
    s.pinout.pin[29] = "A17";
    TEST_ASSERT_TRUE(joined(nor_pinout_problems(s)).find("A17 is above the part size") != std::string::npos);
}

/* ------------------------------------------------------------ truth tables */

/* The code that an identifier row reads at `at`: NorSpec::truth_ids, the
 * values of the datasheet table. */
static uint8_t nor_truth_id(const NorSpec& s, uint32_t at) {
    for (const NorId& x : s.truth_ids) {
        if (x.address == at) {
            return x.value;
        }
    }
    char b[96];
    snprintf(b, sizeof(b), "%s: truth_ids has no code at 0x%05X", s.part, (unsigned)at);
    TEST_FAIL_MESSAGE(b);
    return 0;
}

/* The setup of a truth-table row (NorSpec::truth_setup), or nullptr. */
static const NorTruthSetup* nor_truth_setup(const NorSpec& s, const char* row) {
    for (const NorTruthSetup& x : s.truth_setup) {
        if (strcmp(x.row, row) == 0) {
            return &x;
        }
    }
    return nullptr;
}

/* Drives every row of the truth table of the part (NorSpec::truth). A row
 * runs at address 0, or at each address of NorSpec::truth_address. RESET#
 * is the aux pin on bus line reset_line, high at rest. A Write row is a
 * write cycle that reaches the command interface (NorFlash::bus_writes); a
 * protect row is a protect or unprotect operation (NorFlash::protect_ops).
 * A row of NorSpec::truth_setup comes after its bus writes, in a table of
 * its own: the other rows start from read mode. */
static void check_nor_truth(const NorSpec& s) {
    TruthAdapter a;
    a.make = [&s] { return std::unique_ptr<Chip>(new NorFlash(s)); };
    if (s.reset_line) {
        a.aux_line = s.reset_line;
        a.idle.aux = T::H;
    }
    /* The datasheet setup and hold times are in ns: 10 us is longer. The
     * row time is the protect (or unprotect) pulse width of the part. */
    a.step_us = 10;
    a.pulse_us = std::max<uint64_t>(1, std::max(s.protect_pulse_us, s.unprotect_pulse_us));
    a.data = 0x00;
    a.seed = [](Chip& c, uint32_t at, uint8_t v) {
        NorFlash& n = static_cast<NorFlash&>(c);
        n.mem[at % n.mem.size()] = v;
    };
    a.cell = [](Chip& c, uint32_t at) {
        NorFlash& n = static_cast<NorFlash&>(c);
        return n.mem[at % n.mem.size()];
    };
    /* The writes and protect operations before the row. */
    std::shared_ptr<uint32_t> before = std::make_shared<uint32_t>(0);
    a.did = [before](Chip& c) {
        NorFlash& n = static_cast<NorFlash&>(c);
        return n.bus_writes + n.protect_ops > *before;
    };
    a.before = [&s, before](Chip& c, PinDriver& d, const TruthRow& r) {
        NorFlash& n = static_cast<NorFlash&>(c);
        const NorTruthSetup* x = nor_truth_setup(s, r.name);
        if (x) {
            /* The command writes come after the power-up write time. */
            if (d.t < s.t_puw_us) {
                d.wait(s.t_puw_us - d.t);
            }
            for (const auto& w : x->writes) {
                d.write(w.first, w.second);
                d.wait(1);
            }
            d.release();
            d.wait(x->wait_us);
            n.advance(d.t);
        }
        *before = n.bus_writes + n.protect_ops;
    };
    a.id = [&s](uint32_t at) { return nor_truth_id(s, at); };

    auto names_a_row = [&s](const char* row, const char* field) {
        bool found = false;
        for (const TruthRow& r : s.truth.rows) {
            found = found || strcmp(r.name, row) == 0;
        }
        TEST_ASSERT_TRUE_MESSAGE(found, (std::string(s.part) + ": " + field + " names no row: " + row).c_str());
    };
    for (const NorTruthAddress& x : s.truth_address) {
        names_a_row(x.row, "truth_address");
    }
    for (const NorTruthSetup& x : s.truth_setup) {
        names_a_row(x.row, "truth_setup");
    }
    /* Key: the address, and the row name for a row with a setup. */
    std::map<std::pair<uint32_t, std::string>, TruthTable> groups;
    for (const TruthRow& r : s.truth.rows) {
        const std::string own = nor_truth_setup(s, r.name) ? r.name : "";
        bool listed = false;
        for (const NorTruthAddress& x : s.truth_address) {
            if (strcmp(r.name, x.row) == 0) {
                listed = true;
                groups[{x.address, own}].rows.push_back(r);
            }
        }
        if (!listed) {
            groups[{0, own}].rows.push_back(r);
        }
    }
    for (auto& g : groups) {
        g.second.cite = s.truth.cite;
        a.address = g.first.first;
        check_truth_table(g.second, a);
    }
}

#define NOR_TRUTH_TEST(name) \
    void test_##name##_truth_table(void) { check_nor_truth(name()); }
NOR_TRUTH_TEST(am29f040b)
NOR_TRUTH_TEST(am29f002bt)
NOR_TRUTH_TEST(am29f002nbt)
NOR_TRUTH_TEST(hy29f040a)
NOR_TRUTH_TEST(sst39sf040)
NOR_TRUTH_TEST(at49f002)
NOR_TRUTH_TEST(at49f002n)
NOR_TRUTH_TEST(at49f002t)
NOR_TRUTH_TEST(at49f002nt)
NOR_TRUTH_TEST(at49f002a)
NOR_TRUTH_TEST(at49f002an)
NOR_TRUTH_TEST(at49f002at)
NOR_TRUTH_TEST(at49f002ant)
NOR_TRUTH_TEST(at49f001)
NOR_TRUTH_TEST(at49f001t)
NOR_TRUTH_TEST(at49f001a)
NOR_TRUTH_TEST(at49f001at)
NOR_TRUTH_TEST(at49f040)
NOR_TRUTH_TEST(w49f002u)
NOR_TRUTH_TEST(sst29sf512)
NOR_TRUTH_TEST(sst29sf010)
NOR_TRUTH_TEST(sst29sf020)
NOR_TRUTH_TEST(sst29sf040)
NOR_TRUTH_TEST(am29f010b)
NOR_TRUTH_TEST(a29002t)
NOR_TRUTH_TEST(a29002u)
NOR_TRUTH_TEST(a290021t)
NOR_TRUTH_TEST(a290021u)
NOR_TRUTH_TEST(a29001t)
NOR_TRUTH_TEST(a29001u)
NOR_TRUTH_TEST(am29f002bb)
NOR_TRUTH_TEST(am29f002nbb)
NOR_TRUTH_TEST(a290011t)
NOR_TRUTH_TEST(a290011u)
NOR_TRUTH_TEST(at49f040t)
NOR_TRUTH_TEST(sst39sf010a)
NOR_TRUTH_TEST(sst39sf020a)
NOR_TRUTH_TEST(as29f002t)
NOR_TRUTH_TEST(as29f002b)
NOR_TRUTH_TEST(f49b002ua)
NOR_TRUTH_TEST(hy29f002t)
NOR_TRUTH_TEST(m29f002t)
NOR_TRUTH_TEST(m29f002b)
NOR_TRUTH_TEST(m29f002nt)
NOR_TRUTH_TEST(mbm29f002t)
NOR_TRUTH_TEST(mbm29f002b)
NOR_TRUTH_TEST(mx29f001t)
NOR_TRUTH_TEST(mx29f001b)
NOR_TRUTH_TEST(mx29f002t)
NOR_TRUTH_TEST(mx29f002b)
NOR_TRUTH_TEST(mx29f002nt)
NOR_TRUTH_TEST(mx29f002nb)
NOR_TRUTH_TEST(mx29f004t)
NOR_TRUTH_TEST(mx29f004b)
NOR_TRUTH_TEST(mx29f022t)
NOR_TRUTH_TEST(mx29f022b)
NOR_TRUTH_TEST(mx29f022nt)
NOR_TRUTH_TEST(mx29f022nb)
NOR_TRUTH_TEST(pm29f002t)
NOR_TRUTH_TEST(pm29f002b)
NOR_TRUTH_TEST(a29010)
NOR_TRUTH_TEST(a29512)
NOR_TRUTH_TEST(a29040)
NOR_TRUTH_TEST(en29f010)
NOR_TRUTH_TEST(en29f512)
NOR_TRUTH_TEST(en29f040)
NOR_TRUTH_TEST(m29f040b)
NOR_TRUTH_TEST(m29f010b)
NOR_TRUTH_TEST(nx29f010)
NOR_TRUTH_TEST(pm39f010)
NOR_TRUTH_TEST(pm39f020)
NOR_TRUTH_TEST(pm39f040)
NOR_TRUTH_TEST(s29c51002t)
NOR_TRUTH_TEST(s29c51002b)
NOR_TRUTH_TEST(v29c51002t)
NOR_TRUTH_TEST(v29c51002b)
NOR_TRUTH_TEST(s29c51001t)
NOR_TRUTH_TEST(s29c51001b)
NOR_TRUTH_TEST(f29c51001t)
NOR_TRUTH_TEST(f29c51001b)
NOR_TRUTH_TEST(im29f001t)
NOR_TRUTH_TEST(im29f001b)
NOR_TRUTH_TEST(v29c51001t)
NOR_TRUTH_TEST(v29c51001b)
NOR_TRUTH_TEST(s29c51004t)
NOR_TRUTH_TEST(s29c51004b)
NOR_TRUTH_TEST(f29c51004t)
NOR_TRUTH_TEST(f29c51004b)
NOR_TRUTH_TEST(v29c51004t)
NOR_TRUTH_TEST(v29c51004b)
NOR_TRUTH_TEST(w39f010)

/* Memory_Datasheets/13/W49F002U.pdf p.13: TPU.READ 100 us, TPU.WRITE 5 ms.
 * A program before TPU.WRITE is inhibited. */
void test_w49f002u_power_up_times(void) {
    Bench b(w49f002u());
    b.c.vcc_switched(false, b.d.t);
    b.c.vcc_switched(true, b.d.t);
    b.read(0x0100);
    ASSERT_RULE(b.c, "tPUR", "W49F002U.pdf p.13");
    b.program(0x0100, 0x5A);
    ASSERT_RULE(b.c, "tPUW", "W49F002U.pdf p.13");
    b.wait(b.s.program_us + b.s.outputs_settle_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.c.mem[0x0100]);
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
    RUN_TEST(test_nor_rule_command_during_erase);
    RUN_TEST(test_nor_rule_suspended_sector_program);
    RUN_TEST(test_nor_rule_program_not_erased);
    RUN_TEST(test_nor_rule_id_address_sst);
    RUN_TEST(test_nor_rule_id_address_amd);
    RUN_TEST(test_nor_rule_vh_level);
    RUN_TEST(test_nor_rule_hw_id_address);
    RUN_TEST(test_nor_rule_vh_level_protect);
    NOR_PART_RUN(am29f002nbt);
    NOR_PART_RUN(at49f002);
    NOR_PART_RUN(at49f002n);
    NOR_PART_RUN(at49f002t);
    NOR_PART_RUN(at49f002nt);
    NOR_PART_RUN(at49f002a);
    NOR_PART_RUN(at49f002an);
    NOR_PART_RUN(at49f002at);
    NOR_PART_RUN(at49f002ant);
    NOR_PART_RUN(at49f001);
    NOR_PART_RUN(at49f001t);
    NOR_PART_RUN(at49f001a);
    NOR_PART_RUN(at49f001at);
    NOR_PART_RUN(at49f040);
    NOR_PART_RUN(w49f002u);
    NOR_PART_RUN(sst29sf512);
    NOR_PART_RUN(sst29sf010);
    NOR_PART_RUN(sst29sf020);
    NOR_PART_RUN(sst29sf040);
    NOR_PART_RUN(am29f010b);
    NOR_PART_RUN(a29002t);
    NOR_PART_RUN(a29002u);
    NOR_PART_RUN(a290021t);
    NOR_PART_RUN(a290021u);
    NOR_PART_RUN(a29001t);
    NOR_PART_RUN(a29001u);
    NOR_PART_RUN(am29f002bb);
    NOR_PART_RUN(am29f002nbb);
    NOR_PART_RUN(a290011t);
    NOR_PART_RUN(a290011u);
    NOR_PART_RUN(at49f040t);
    NOR_PART_RUN(sst39sf010a);
    NOR_PART_RUN(sst39sf020a);
    NOR_PART_RUN(as29f002t);
    NOR_PART_RUN(as29f002b);
    NOR_PART_RUN(f49b002ua);
    NOR_PART_RUN(hy29f002t);
    NOR_PART_RUN(m29f002t);
    NOR_PART_RUN(m29f002b);
    NOR_PART_RUN(m29f002nt);
    NOR_PART_RUN(mbm29f002t);
    NOR_PART_RUN(mbm29f002b);
    NOR_PART_RUN(mx29f001t);
    NOR_PART_RUN(mx29f001b);
    NOR_PART_RUN(mx29f002t);
    NOR_PART_RUN(mx29f002b);
    NOR_PART_RUN(mx29f002nt);
    NOR_PART_RUN(mx29f002nb);
    NOR_PART_RUN(mx29f004t);
    NOR_PART_RUN(mx29f004b);
    NOR_PART_RUN(mx29f022t);
    NOR_PART_RUN(mx29f022b);
    NOR_PART_RUN(mx29f022nt);
    NOR_PART_RUN(mx29f022nb);
    NOR_PART_RUN(pm29f002t);
    NOR_PART_RUN(pm29f002b);
    NOR_PART_RUN(a29010);
    NOR_PART_RUN(a29512);
    NOR_PART_RUN(a29040);
    NOR_PART_RUN(en29f010);
    NOR_PART_RUN(en29f512);
    NOR_PART_RUN(en29f040);
    NOR_PART_RUN(m29f040b);
    NOR_PART_RUN(m29f010b);
    NOR_PART_RUN(nx29f010);
    NOR_PART_RUN(pm39f010);
    NOR_PART_RUN(pm39f020);
    NOR_PART_RUN(pm39f040);
    NOR_PART_RUN(s29c51002t);
    NOR_PART_RUN(s29c51002b);
    NOR_PART_RUN(v29c51002t);
    NOR_PART_RUN(v29c51002b);
    NOR_PART_RUN(s29c51001t);
    NOR_PART_RUN(s29c51001b);
    NOR_PART_RUN(f29c51001t);
    NOR_PART_RUN(f29c51001b);
    NOR_PART_RUN(im29f001t);
    NOR_PART_RUN(im29f001b);
    NOR_PART_RUN(v29c51001t);
    NOR_PART_RUN(v29c51001b);
    NOR_PART_RUN(s29c51004t);
    NOR_PART_RUN(s29c51004b);
    NOR_PART_RUN(f29c51004t);
    NOR_PART_RUN(f29c51004b);
    NOR_PART_RUN(v29c51004t);
    NOR_PART_RUN(v29c51004b);
    NOR_PART_RUN(w39f010);
    RUN_TEST(test_at49f002_boot_block_lockout);
    RUN_TEST(test_at49f002_boot_block_sector_erase_does_nothing);
    RUN_TEST(test_at49f002a_additional_device_code);
    RUN_TEST(test_w49f002u_mmb1_erase_takes_the_parameter_blocks);
    RUN_TEST(test_sst29sf040_sector_erase_code_20);
    RUN_TEST(test_mx29f001_chip_protect_and_unprotect_12v);
    RUN_TEST(test_mx29f001_chip_protect_without_12v);
    RUN_TEST(test_mx29f002_sector_protect);
    RUN_TEST(test_pm29f002_boot_block_lockout);
    RUN_TEST(test_m29f040b_unlock_bypass);
    RUN_TEST(test_m29f040b_reset_ends_an_erase);
    RUN_TEST(test_pm39f040_block_erase);
    RUN_TEST(test_s29c51002t_boot_block_lock);
    RUN_TEST(test_w39f010_top_boot_block_lockout);
    RUN_TEST(test_en29f040_configuration_code);
    RUN_TEST(test_a29010_unlock_decodes_a11);
    RUN_TEST(test_nor_reset_low_ignores_reads_and_writes);
    RUN_TEST(test_nor_rule_no_sector_erase);
    RUN_TEST(test_nor_rule_id_pause);
    RUN_TEST(test_nor_rule_id_pause_after_exit);
    RUN_TEST(test_nor_rule_lockout_pause);
    RUN_TEST(test_nor_rule_cycle_gap);
    RUN_TEST(test_nor_rule_reset_wait);
    RUN_TEST(test_nor_rule_hw_id_address_a10);
    RUN_TEST(test_nor_rule_id_address_top_boot_lock);
    RUN_TEST(test_nor_rule_program_not_erased_s29c);
    RUN_TEST(test_w49f002u_power_up_times);
    RUN_TEST(test_hy29f040a_read_with_we_low);
    RUN_TEST(test_mbm29f002t_read_with_we_low);
    RUN_TEST(test_am29f040b_read_with_we_low_is_off);
    RUN_TEST(test_hy29f002t_sector_protect);
    RUN_TEST(test_as29f002t_sector_protect_and_unprotect);
    RUN_TEST(test_en29f010_sector_protect_and_unprotect);
    RUN_TEST(test_f49b002ua_hardware_id_a3_a2);
    RUN_TEST(test_mx29f001_protect_verify_a0_dont_care);
    RUN_TEST(test_nx29f010_hardware_id_a8_a2_dont_care);
    RUN_TEST(test_nor_pinouts_agree_with_the_specs);
    RUN_TEST(test_nor_pinout_problems_are_found);
    RUN_TEST(test_am29f040b_truth_table);
    RUN_TEST(test_am29f002bt_truth_table);
    RUN_TEST(test_am29f002nbt_truth_table);
    RUN_TEST(test_hy29f040a_truth_table);
    RUN_TEST(test_sst39sf040_truth_table);
    RUN_TEST(test_at49f002_truth_table);
    RUN_TEST(test_at49f002n_truth_table);
    RUN_TEST(test_at49f002t_truth_table);
    RUN_TEST(test_at49f002nt_truth_table);
    RUN_TEST(test_at49f002a_truth_table);
    RUN_TEST(test_at49f002an_truth_table);
    RUN_TEST(test_at49f002at_truth_table);
    RUN_TEST(test_at49f002ant_truth_table);
    RUN_TEST(test_at49f001_truth_table);
    RUN_TEST(test_at49f001t_truth_table);
    RUN_TEST(test_at49f001a_truth_table);
    RUN_TEST(test_at49f001at_truth_table);
    RUN_TEST(test_at49f040_truth_table);
    RUN_TEST(test_w49f002u_truth_table);
    RUN_TEST(test_sst29sf512_truth_table);
    RUN_TEST(test_sst29sf010_truth_table);
    RUN_TEST(test_sst29sf020_truth_table);
    RUN_TEST(test_sst29sf040_truth_table);
    RUN_TEST(test_am29f010b_truth_table);
    RUN_TEST(test_a29002t_truth_table);
    RUN_TEST(test_a29002u_truth_table);
    RUN_TEST(test_a290021t_truth_table);
    RUN_TEST(test_a290021u_truth_table);
    RUN_TEST(test_a29001t_truth_table);
    RUN_TEST(test_a29001u_truth_table);
    RUN_TEST(test_am29f002bb_truth_table);
    RUN_TEST(test_am29f002nbb_truth_table);
    RUN_TEST(test_a290011t_truth_table);
    RUN_TEST(test_a290011u_truth_table);
    RUN_TEST(test_at49f040t_truth_table);
    RUN_TEST(test_sst39sf010a_truth_table);
    RUN_TEST(test_sst39sf020a_truth_table);
    RUN_TEST(test_as29f002t_truth_table);
    RUN_TEST(test_as29f002b_truth_table);
    RUN_TEST(test_f49b002ua_truth_table);
    RUN_TEST(test_hy29f002t_truth_table);
    RUN_TEST(test_m29f002t_truth_table);
    RUN_TEST(test_m29f002b_truth_table);
    RUN_TEST(test_m29f002nt_truth_table);
    RUN_TEST(test_mbm29f002t_truth_table);
    RUN_TEST(test_mbm29f002b_truth_table);
    RUN_TEST(test_mx29f001t_truth_table);
    RUN_TEST(test_mx29f001b_truth_table);
    RUN_TEST(test_mx29f002t_truth_table);
    RUN_TEST(test_mx29f002b_truth_table);
    RUN_TEST(test_mx29f002nt_truth_table);
    RUN_TEST(test_mx29f002nb_truth_table);
    RUN_TEST(test_mx29f004t_truth_table);
    RUN_TEST(test_mx29f004b_truth_table);
    RUN_TEST(test_mx29f022t_truth_table);
    RUN_TEST(test_mx29f022b_truth_table);
    RUN_TEST(test_mx29f022nt_truth_table);
    RUN_TEST(test_mx29f022nb_truth_table);
    RUN_TEST(test_pm29f002t_truth_table);
    RUN_TEST(test_pm29f002b_truth_table);
    RUN_TEST(test_a29010_truth_table);
    RUN_TEST(test_a29512_truth_table);
    RUN_TEST(test_a29040_truth_table);
    RUN_TEST(test_en29f010_truth_table);
    RUN_TEST(test_en29f512_truth_table);
    RUN_TEST(test_en29f040_truth_table);
    RUN_TEST(test_m29f040b_truth_table);
    RUN_TEST(test_m29f010b_truth_table);
    RUN_TEST(test_nx29f010_truth_table);
    RUN_TEST(test_pm39f010_truth_table);
    RUN_TEST(test_pm39f020_truth_table);
    RUN_TEST(test_pm39f040_truth_table);
    RUN_TEST(test_s29c51002t_truth_table);
    RUN_TEST(test_s29c51002b_truth_table);
    RUN_TEST(test_v29c51002t_truth_table);
    RUN_TEST(test_v29c51002b_truth_table);
    RUN_TEST(test_s29c51001t_truth_table);
    RUN_TEST(test_s29c51001b_truth_table);
    RUN_TEST(test_f29c51001t_truth_table);
    RUN_TEST(test_f29c51001b_truth_table);
    RUN_TEST(test_im29f001t_truth_table);
    RUN_TEST(test_im29f001b_truth_table);
    RUN_TEST(test_v29c51001t_truth_table);
    RUN_TEST(test_v29c51001b_truth_table);
    RUN_TEST(test_s29c51004t_truth_table);
    RUN_TEST(test_s29c51004b_truth_table);
    RUN_TEST(test_f29c51004t_truth_table);
    RUN_TEST(test_f29c51004b_truth_table);
    RUN_TEST(test_v29c51004t_truth_table);
    RUN_TEST(test_v29c51004b_truth_table);
    RUN_TEST(test_w39f010_truth_table);
}
