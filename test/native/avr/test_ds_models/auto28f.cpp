/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Self-tests of the models of the protocol 0x10 parts that have their own
 * algorithm: Auto28F (_shared/ds_models/auto28f.h) for the AMD embedded
 * algorithm and the Macronix auto algorithm, and Sst28SF
 * (_shared/ds_models/sst28sf.h) for the SST28SF040A. The specs are in
 * intel28f_parts.h.
 *
 * For each row of the feature matrix, a reference test does the function as
 * the datasheet shows: the model records no violation and gives the
 * documented result. Each negative test changes one value, so that it
 * breaks that one rule: it fires, with its page.
 */

#include <unity.h>

#include <string.h>

#include "../_shared/ds_models/intel28f_parts.h"
#include "bench28f.h"
#include "selftest.h"

using namespace ds;

namespace {

const uint16_t kVpph = 12000;

struct Auto : IntelBench<Auto28F, Auto28FSpec> {
    explicit Auto(const Auto28FSpec& spec = am28f010a()) : IntelBench(spec) {}
    /* AMD: 10H; Macronix: 40H. */
    void program(uint32_t a, uint8_t v) {
        w(a, s.amd ? 0x10 : 0x40);
        w(a, v);
    }
    void chip_erase() {
        w(0, 0x30);
        w(0, 0x30);
    }
    /* Two status reads: DQ6 toggles between them. */
    void assert_toggles(uint32_t a) {
        const uint8_t v1 = read(a);
        const uint8_t v2 = read(a);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x40, (v1 ^ v2) & 0x40, "DQ6 toggles during the operation");
    }
};

struct Sst : IntelBench<Sst28SF, Sst28SFSpec> {
    Sst() : IntelBench(sst28sf040a()) {}
    void sequence(uint16_t last, uint32_t high = 0) {
        static const uint16_t seq[6] = {0x1823, 0x1820, 0x1822, 0x0418, 0x041B, 0x0419};
        for (uint16_t a : seq) {
            read(high | a);
        }
        read(high | last);
    }
    void unprotect() { sequence(0x041A); }
    void protect() { sequence(0x040A); }
};

}  // namespace

/* -------------------------------------------------- AMD embedded (Am28F010A) */

/* Memory_Datasheets/34/AM28F010A.pdf p.11: with VPP low the command register
 * is 00H, and the part is read only. */
void test_auto_amd_read_only_with_vpp_low(void) {
    Auto b;
    b.c.mem[0x100] = 0x5A;
    b.program(0x100, 0x00);
    b.chip_erase();
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x100));
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    ASSERT_CLEAN(b.c);
}

/* p.13, p.14, p.16: 10H or 50H, then PA/PD. Until the end DQ7 is the
 * complement of the data and DQ6 toggles. Then the part is in read mode. */
void test_auto_amd_embedded_program(void) {
    Auto b;
    b.d.vpp(VPP);
    b.program(0x100, 0x5A);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x100) & 0x80);
    b.assert_toggles(0x100);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x100));
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x100));
    b.w(0x101, 0x50);
    b.w(0x101, 0xA5);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0xA5, b.read(0x101));
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    ASSERT_CLEAN(b.c);
}

/* p.12, p.14: 30H, 30H. The part programs 00H itself, so the bytes need no
 * 00H first. DQ7 is 0 until the end, then 1. */
void test_auto_amd_embedded_erase(void) {
    Auto b;
    b.fill(0, b.s.size, 0x5A);
    b.d.vpp(VPP);
    b.chip_erase();
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0) & 0x80);
    b.assert_toggles(0x1234);
    b.wait(b.s.chip_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(b.s.size - 1));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.chip_erases);
    ASSERT_CLEAN(b.c);
}

/* p.17: after 10H the first Reset is program data (FFH programs nothing),
 * the second one aborts the program and gives read mode. */
void test_auto_amd_reset_after_program_setup(void) {
    Auto b;
    b.c.mem[0x10] = 0x3C;
    b.d.vpp(VPP);
    b.w(0x10, 0x10);
    b.w(0x10, 0xFF);
    b.w(0x10, 0xFF);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0x3C, b.read(0x10));
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    ASSERT_CLEAN(b.c);
}

/* p.17: one Reset (00H) aborts the erase. The data is then not defined: the
 * model leaves the bytes. */
void test_auto_amd_reset_aborts_the_erase(void) {
    Auto b;
    b.fill(0, 16, 0x5A);
    b.d.vpp(VPP);
    b.chip_erase();
    b.wait(1000);
    b.w(0, 0x00);
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0));
    ASSERT_CLEAN(b.c);
}

/* p.11 Table 3, p.18: 80H or 90H, then 01H at 0000H and A2H at 0001H. A
 * Reset (00H or FFH) ends it. */
void test_auto_amd_auto_select_command(void) {
    Auto b;
    b.c.mem[0] = 0x11;
    b.d.vpp(VPP);
    b.w(0, 0x80);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0xA2, b.read(1));
    b.w(0, 0x00);
    TEST_ASSERT_EQUAL_HEX8(0x11, b.read(0));
    b.w(0, 0x90);
    TEST_ASSERT_EQUAL_HEX8(0xA2, b.read(1));
    b.w(0, 0xFF);
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    ASSERT_CLEAN(b.c);
}

/* p.9 Table 1, p.10: A9 at VID, VPP at most VCC + 2 V, the other addresses
 * low. */
void test_auto_amd_identifier_with_a9_at_vid(void) {
    Auto b;
    TEST_ASSERT_EQUAL_HEX8(HV_A9, b.c.high_voltage_pins());
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0xA2, b.read(1));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* p.17, p.31 note 3: a byte that takes longer than 96 ms sets DQ5. Data#
 * Polling is then the only function: a Reset does not end it. */
void test_auto_amd_dq5_reports_a_failure(void) {
    Auto b;
    b.d.vpp(VPP);
    b.c.fail_next_program = true;
    b.program(0x100, 0x00);
    b.wait(b.s.dq5_program_us - 10);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x100) & 0xA0);
    b.wait(20);
    TEST_ASSERT_EQUAL_HEX8(0xA0, b.read(0x100) & 0xA0);
    b.w(0, 0xFF);
    TEST_ASSERT_EQUAL_HEX8(0xA0, b.read(0x100) & 0xA0);
    TEST_ASSERT_FALSE(b.c.in_read_mode());
    ASSERT_CLEAN(b.c);
}

/* p.11 Table 3 has no 20H, D0H, 40H, A0H or C0H, and the datasheet does not
 * say what the part does with them: the model ignores them (no rule). */
void test_auto_amd_codes_not_in_the_table(void) {
    Auto b;
    b.c.mem[0] = 0x5A;
    b.d.vpp(VPP);
    b.w(0, 0x20);
    b.w(0, 0xD0);
    b.w(0, 0x40);
    b.w(0, 0x00);
    b.w(0, 0xA0);
    b.w(0, 0xC0);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0));
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/34/AM28F020A.pdf: the same algorithm, device code 29H. */
void test_auto_am28f020a_algorithms(void) {
    Auto b(am28f020a());
    b.d.vpp(VPP);
    b.w(0, 0x90);
    TEST_ASSERT_EQUAL_HEX8(0x01, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0x29, b.read(1));
    b.w(0, 0x00);
    b.program(0x3FFFF, 0x12);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0x12, b.read(0x3FFFF));
    b.chip_erase();
    b.wait(b.s.chip_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x3FFFF));
    ASSERT_CLEAN(b.c);
}

/* ----------------------------------------------- Macronix auto (MX28F1000P) */

/* Memory_Datasheets/37/MX28F1000P.pdf p.9, p.10, p.16: 40H, then PA/PD.
 * DQ7 is the complement of the data, DQ6 toggles, Q0-Q5 are high impedance
 * (the shield reads 1). Then the part is in read mode. */
void test_auto_mx_auto_program(void) {
    Auto b(mx28f1000p());
    b.d.vpp(VPP);
    b.program(0x100, 0xA5);
    TEST_ASSERT_EQUAL_HEX8(0x7F, b.read(0x100) | 0x40);
    b.assert_toggles(0x100);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0xA5, b.read(0x100));
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    ASSERT_CLEAN(b.c);
}

/* p.8, p.19: 30H, 30H. The part programs 00H itself. DQ7 is 0 until the
 * end. */
void test_auto_mx_auto_chip_erase(void) {
    Auto b(mx28f1000p());
    b.fill(0, b.s.size, 0x5A);
    b.d.vpp(VPP);
    b.chip_erase();
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0) & 0x80);
    b.wait(b.s.chip_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(b.s.size - 1));
    ASSERT_CLEAN(b.c);
}

/* p.9, p.14, p.21: 20H, D0H with the block address, more block addresses
 * within tBALC, then 200 us before the poll. Only the loaded blocks (p.2)
 * are erased. */
void test_auto_mx_auto_block_erase(void) {
    Auto b(mx28f1000p());
    b.fill(0, b.s.size, 0x5A);
    b.d.vpp(VPP);
    b.w(0, 0x20);
    b.w(0x1C010, 0xD0);
    b.w(0x1E020, 0xD0);
    b.wait(b.s.t_bal_us);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x1C000) & 0x80);
    b.wait(b.s.block_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x1C000));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x1CFFF));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x1E000));
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x1D000));
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x1BFFF));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.block_erases);
    ASSERT_CLEAN(b.c);
}

/* p.9: a load that starts later than tBALC after the one before it is not a
 * block address: the erase has started. */
void test_auto_mx_block_load_window_ends(void) {
    Auto b(mx28f1000p());
    b.fill(0, b.s.size, 0x5A);
    b.d.vpp(VPP);
    b.w(0, 0x20);
    b.w(0x04000, 0xD0);
    b.wait(b.s.t_balc_max_us + 1);
    b.w(0x08000, 0xD0);
    b.wait(b.s.t_bal_us + b.s.block_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x04000));
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x08000));
    ASSERT_CLEAN(b.c);
}

/* p.23-24: every byte of the block 00H, 60H, 60H with the block address,
 * 10 ms, then A0H and 6 us for each byte. */
void test_auto_mx_compat_block_erase(void) {
    Auto b(mx28f1000p());
    b.fill(0, b.s.size, 0x5A);
    b.fill(0x4000, 0x4000, 0x00);
    b.d.vpp(VPP);
    b.w(0, 0x60);
    b.w(0x4000, 0x60);
    b.wait(b.s.compat_wait_us);
    b.w(0x4000, 0xA0);
    b.wait(b.s.t_cesv_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0));
    b.w(0x7FFF, 0xA0);
    b.wait(b.s.t_cesv_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0));
    b.w(0, 0x00);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x3FFF));
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x8000));
    ASSERT_CLEAN(b.c);
}

/* p.6 Table 1, p.22: 20H, 20H, the erase, then A0H and tCESV. */
void test_auto_mx_compat_chip_erase(void) {
    Auto b(mx28f1000p());
    b.fill(0, b.s.size, 0x00);
    b.d.vpp(VPP);
    b.w(0, 0x20);
    b.w(0, 0x20);
    b.wait(10000);
    b.w(0x1FFFF, 0xA0);
    b.wait(b.s.t_cesv_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0));
    TEST_ASSERT_EQUAL_UINT32(1, b.c.chip_erases);
    ASSERT_CLEAN(b.c);
}

/* p.10: FFH, FFH after a setup command aborts it; the memory does not
 * change. */
void test_auto_mx_reset_aborts_the_setup(void) {
    Auto b(mx28f1000p());
    b.c.mem[0x10] = 0x3C;
    b.d.vpp(VPP);
    b.w(0x10, 0x40);
    b.w(0x10, 0xFF);
    b.w(0x10, 0xFF);
    TEST_ASSERT_EQUAL_HEX8(0x3C, b.read(0x10));
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    TEST_ASSERT_EQUAL_UINT32(0, b.c.programs);
    ASSERT_CLEAN(b.c);
}

/* p.7 Table 2, p.8: 90H with VPP high; with VPP low the register is 00H. */
void test_auto_mx_identifier_command(void) {
    Auto b(mx28f1000p());
    b.c.mem[0] = 0x11;
    b.w(0, 0x90);
    TEST_ASSERT_EQUAL_HEX8(0x11, b.read(0));
    b.d.vpp(VPP);
    b.w(0, 0x90);
    TEST_ASSERT_EQUAL_HEX8(0xC2, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0x1A, b.read(1));
    b.w(0, 0x00);
    TEST_ASSERT_EQUAL_HEX8(0x11, b.read(0));
    ASSERT_CLEAN(b.c);
}

/* p.7 Table 2: A9 at VID and VPP at VPPL. Note 2: the other addresses are
 * don't care. */
void test_auto_mx_identifier_with_a9_at_vid(void) {
    Auto b(mx28f1000p());
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0xC2, b.read(0x100));
    TEST_ASSERT_EQUAL_HEX8(0x1A, b.read(0x101));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/37/MX28F2000P.pdf p.2: 4 KB blocks at both ends, device
 * code 2AH (p.7). */
void test_auto_mx28f2000p_blocks(void) {
    Auto b(mx28f2000p());
    b.fill(0, b.s.size, 0x5A);
    b.d.vpp(VPP);
    b.w(0, 0x90);
    TEST_ASSERT_EQUAL_HEX8(0x2A, b.read(1));
    b.w(0, 0x20);
    b.w(0x01000, 0xD0);
    b.w(0x3F000, 0xD0);
    b.wait(b.s.t_bal_us + b.s.block_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x01FFF));
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x02000));
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x00FFF));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x3F000));
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x3EFFF));
    ASSERT_CLEAN(b.c);
}

/* Memory_Datasheets/37/MX28F2000T.pdf p.2: eight 4 KB blocks at the top,
 * device code 3CH (p.7). */
void test_auto_mx28f2000t_blocks(void) {
    Auto b(mx28f2000t());
    b.fill(0, b.s.size, 0x5A);
    b.d.vpp(VPP);
    b.w(0, 0x90);
    TEST_ASSERT_EQUAL_HEX8(0x3C, b.read(1));
    b.w(0, 0x20);
    b.w(0x38000, 0xD0);
    b.wait(b.s.t_bal_us + b.s.block_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x38FFF));
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x39000));
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x37FFF));
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------------------ SST28SF040A */

/* Memory_Datasheets/36/SST28SF040A.pdf p.3: protected after power-up. The
 * seven reads that end with 041AH unprotect, 040AH protects. */
void test_sst_sdp_sequences(void) {
    Sst b;
    TEST_ASSERT_TRUE(b.c.is_protected());
    b.unprotect();
    TEST_ASSERT_FALSE(b.c.is_protected());
    b.protect();
    TEST_ASSERT_TRUE(b.c.is_protected());
    ASSERT_CLEAN(b.c);
}

/* p.15 note C: the addresses above A12 are don't care. A read that is not
 * in the sequence starts it again. */
void test_sst_sdp_decodes_a12_to_a0(void) {
    Sst b;
    b.read(0x1823);
    b.read(0x1820);
    b.read(0x0000);
    b.read(0x1822);
    b.read(0x0418);
    b.read(0x041B);
    b.read(0x0419);
    b.read(0x041A);
    TEST_ASSERT_TRUE(b.c.is_protected());
    b.sequence(0x041A, 0x7E000);
    TEST_ASSERT_FALSE(b.c.is_protected());
    ASSERT_CLEAN(b.c);
}

/* p.2, p.3: 10H, then PA/PD on the internal timer. DQ7 is the complement of
 * the data, DQ6 toggles. */
void test_sst_byte_program(void) {
    Sst b;
    b.unprotect();
    b.w(0, 0x10);
    b.w(0x12345, 0x5A);
    TEST_ASSERT_EQUAL_HEX8(0x80, b.read(0x12345) & 0x80);
    const uint8_t v1 = b.read(0x12345);
    TEST_ASSERT_EQUAL_HEX8(0x40, (v1 ^ b.read(0x12345)) & 0x40);
    b.wait(b.s.program_us);
    TEST_ASSERT_EQUAL_HEX8(0x5A, b.read(0x12345));
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    ASSERT_CLEAN(b.c);
}

/* p.2, p.6 Table 4: 20H, then D0H with the sector address (A18-A8): the
 * 256 bytes of the sector. */
void test_sst_sector_erase(void) {
    Sst b;
    b.fill(0, b.s.size, 0x00);
    b.unprotect();
    b.w(0, 0x20);
    b.w(0x12345, 0xD0);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x12300) & 0x80);
    b.wait(b.s.sector_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x12300));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0x123FF));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x12400));
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0x122FF));
    ASSERT_CLEAN(b.c);
}

/* p.2: 30H, 30H; at most 20 ms. */
void test_sst_chip_erase(void) {
    Sst b;
    b.fill(0, b.s.size, 0x00);
    b.unprotect();
    b.w(0, 0x30);
    b.w(0, 0x30);
    b.wait(b.s.chip_erase_us);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.read(b.s.size - 1));
    ASSERT_CLEAN(b.c);
}

/* p.2: FFH after a setup command aborts it, and the memory does not
 * change. Reset does not protect the part. */
void test_sst_reset_aborts_the_setup(void) {
    Sst b;
    b.c.mem[0x10] = 0x3C;
    b.unprotect();
    b.w(0x10, 0x10);
    b.w(0x10, 0xFF);
    b.wait(b.s.t_rst_us);
    TEST_ASSERT_EQUAL_HEX8(0x3C, b.read(0x10));
    TEST_ASSERT_FALSE(b.c.is_protected());
    TEST_ASSERT_EQUAL_UINT32(0, b.c.programs);
    ASSERT_CLEAN(b.c);
}

/* p.2: a Reset ends an erase; the sector "may not be fully erased". The
 * model leaves the bytes. */
void test_sst_reset_ends_the_erase(void) {
    Sst b;
    b.fill(0, 0x100, 0x00);
    b.unprotect();
    b.w(0, 0x20);
    b.w(0, 0xD0);
    b.wait(1000);
    b.w(0, 0xFF);
    b.wait(b.s.t_rst_us);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.read(0));
    TEST_ASSERT_TRUE(b.c.in_read_mode());
    ASSERT_CLEAN(b.c);
}

/* p.3, p.6 Table 4: 90H works while protected; BFH at 0000H, 04H at
 * 0001H. FFH ends it. */
void test_sst_read_id_command(void) {
    Sst b;
    b.c.mem[0] = 0x11;
    b.w(0, 0x90);
    TEST_ASSERT_EQUAL_HEX8(0xBF, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0x04, b.read(1));
    b.w(0, 0xFF);
    b.wait(b.s.t_rst_us);
    TEST_ASSERT_EQUAL_HEX8(0x11, b.read(0));
    ASSERT_CLEAN(b.c);
}

/* p.6 Table 3, p.8: A9 at VH, A18-A1 low. */
void test_sst_identifier_with_a9_at_vh(void) {
    Sst b;
    TEST_ASSERT_EQUAL_HEX8(HV_A9, b.c.high_voltage_pins());
    b.d.a9(VPE);
    TEST_ASSERT_EQUAL_HEX8(0xBF, b.read(0));
    TEST_ASSERT_EQUAL_HEX8(0x04, b.read(1));
    b.d.a9(LOGIC_LOW);
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------------------ negative tests */

/* MX28F1000P p.14 note 1: /CE and /OE high while VPP switches. */
void test_auto_rule_vpp_switch(void) {
    Auto b(mx28f1000p());
    b.d.ce(true);
    b.d.vpp(VPP);
    ASSERT_ONLY_RULE(b.c, "vpp_switch", "Memory_Datasheets/37/MX28F1000P.pdf p.13 note 4, p.14 note 1");
}

/* A write with VPP at VPE: the bus operations table gives a write with VPP
 * at VPPH (VPP) only. */
void test_auto_rule_vpp_level(void) {
    Auto b;
    b.d.vpp(VPE);
    b.w(0, 0x90);
    ASSERT_ONLY_RULE(b.c, "vpp_level", "Memory_Datasheets/34/AM28F010A.pdf p.9 Table 1");
}

void test_auto_rule_vpp_level_mx(void) {
    Auto b(mx28f1000p());
    b.d.vpp(VPE);
    b.w(0, 0x90);
    ASSERT_ONLY_RULE(b.c, "vpp_level", "Memory_Datasheets/37/MX28F1000P.pdf p.7 Table 2");
}

void test_auto_rule_vh_level(void) {
    Auto b;
    b.d.a9(VPP);
    b.read(0);
    ASSERT_ONLY_RULE(b.c, "vh_level", "Memory_Datasheets/34/AM28F010A.pdf p.10");
}

void test_auto_rule_id_vpp(void) {
    Auto b;
    b.d.vpp(VPP);
    b.d.a9(VPE);
    b.read(0);
    ASSERT_ONLY_RULE(b.c, "id_vpp", "Memory_Datasheets/34/AM28F010A.pdf p.10");
}

void test_auto_rule_hw_id_address(void) {
    Auto b;
    b.d.a9(VPE);
    b.read(0x100);
    ASSERT_ONLY_RULE(b.c, "hw_id_address", "Memory_Datasheets/34/AM28F010A.pdf p.9 Table 1 note 7");
}

/* MX28F1000P p.21: a poll right after the block address. */
void test_auto_rule_t_bal(void) {
    Auto b(mx28f1000p());
    b.d.vpp(VPP);
    b.w(0, 0x20);
    b.w(0, 0xD0);
    b.read(0);
    ASSERT_ONLY_RULE(b.c, "t_bal", "Memory_Datasheets/37/MX28F1000P.pdf p.9, p.14 tBAL, p.21");
}

/* MX28F1000P p.23: A0H 1 ms after the block erase. */
void test_auto_rule_compat_erase_wait(void) {
    Auto b(mx28f1000p());
    b.fill(0, 0x4000, 0x00);
    b.d.vpp(VPP);
    b.w(0, 0x60);
    b.w(0, 0x60);
    b.wait(1000);
    b.w(0, 0xA0);
    ASSERT_ONLY_RULE(b.c, "compat_erase_wait", "Memory_Datasheets/37/MX28F1000P.pdf p.23");
}

/* MX28F1000P p.23: a block erase of a block that is not all 00H. */
void test_auto_rule_erase_not_zeroed(void) {
    Auto b(mx28f1000p());
    b.fill(0, 0x4000, 0x00);
    b.c.mem[0x3FFF] = 0x01;
    b.d.vpp(VPP);
    b.w(0, 0x60);
    b.w(0, 0x60);
    ASSERT_ONLY_RULE(b.c, "erase_not_zeroed", "Memory_Datasheets/37/MX28F1000P.pdf p.23");
}

/* MX28F1000P p.23: one block erase more than N = 0 to 1024. */
void test_auto_rule_erase_pulses(void) {
    Auto b(mx28f1000p());
    b.d.vpp(VPP);
    for (uint32_t n = 0; n <= b.s.max_compat_erases; n++) {
        b.fill(0, 0x4000, 0x00);
        b.w(0, 0x60);
        b.w(0, 0x60);
        b.wait(b.s.t_balc_max_us + 1);
        b.read(0);
    }
    ASSERT_ONLY_RULE(b.c, "erase_pulses", "Memory_Datasheets/37/MX28F1000P.pdf p.23");
}

/* MX28F1000P p.14, p.24: the verify read right after A0H. */
void test_auto_rule_t_cesv(void) {
    Auto b(mx28f1000p());
    b.d.vpp(VPP);
    b.w(0, 0xA0);
    b.read(0);
    ASSERT_ONLY_RULE(b.c, "t_cesv", "Memory_Datasheets/37/MX28F1000P.pdf p.14 tCESV, p.24");
}

void test_sst_rule_sdp_locked(void) {
    Sst b;
    b.w(0, 0x10);
    ASSERT_ONLY_RULE(b.c, "sdp_locked", "Memory_Datasheets/36/SST28SF040A.pdf p.2");
}

void test_sst_rule_write_while_busy(void) {
    Sst b;
    b.unprotect();
    b.w(0, 0x10);
    b.w(0, 0x00);
    b.w(0, 0x10);
    ASSERT_ONLY_RULE(b.c, "write_while_busy", "Memory_Datasheets/36/SST28SF040A.pdf p.3");
}

void test_sst_rule_t_rst(void) {
    Sst b;
    b.w(0, 0xFF);
    b.read(0);
    ASSERT_ONLY_RULE(b.c, "t_rst", "Memory_Datasheets/36/SST28SF040A.pdf p.11");
}

void test_sst_rule_vh_level(void) {
    Sst b;
    b.d.a9(VPP);
    b.read(0);
    ASSERT_ONLY_RULE(b.c, "vh_level", "Memory_Datasheets/36/SST28SF040A.pdf p.8");
}

void test_sst_rule_hw_id_address(void) {
    Sst b;
    b.d.a9(VPE);
    b.read(0x100);
    ASSERT_ONLY_RULE(b.c, "hw_id_address", "Memory_Datasheets/36/SST28SF040A.pdf p.4");
}

/* Memory_Datasheets/36/SST28SF040A.pdf p.9: TPU-READ and TPU-WRITE 10 ms
 * after VCC rises. */
void test_sst_power_up_times(void) {
    Sst b;
    b.c.vcc_switched(false, b.d.t);
    b.c.vcc_switched(true, b.d.t);
    b.read(0x0000);
    ASSERT_RULE(b.c, "tPUR", "SST28SF040A.pdf p.9");
    b.w(0x0000, 0xFF);
    ASSERT_RULE(b.c, "tPUW", "SST28SF040A.pdf p.9");
}

/* ------------------------------------------------------- truth tables */

void auto_truth_table(const Auto28FSpec& spec, uint8_t mfr, uint8_t dev) {
    check_truth_table(spec.truth, flash_truth<Auto28F>(spec, mfr, dev));
}

/* AM28F010A.pdf p.9 Table 1: 01h, A2h. */
void test_am28f010a_truth_table(void) {
    auto_truth_table(am28f010a(), 0x01, 0xA2);
}

/* AM28F020A.pdf p.9 Table 1: 01h, 29h. */
void test_am28f020a_truth_table(void) {
    auto_truth_table(am28f020a(), 0x01, 0x29);
}

/* MX28F1000P.pdf p.7 Table 2: C2H, 1AH. */
void test_mx28f1000p_truth_table(void) {
    auto_truth_table(mx28f1000p(), 0xC2, 0x1A);
}

/* MX28F2000P.pdf p.7 Table 2: C2H, 2AH. */
void test_mx28f2000p_truth_table(void) {
    auto_truth_table(mx28f2000p(), 0xC2, 0x2A);
}

/* MX28F2000T.pdf p.7 Table 2: C2H, 3CH. */
void test_mx28f2000t_truth_table(void) {
    auto_truth_table(mx28f2000t(), 0xC2, 0x3C);
}

/* SST28SF040A.pdf p.6 Table 3: BFH, 04H. */
void test_sst28sf040a_truth_table(void) {
    check_truth_table(sst28sf040a().truth, flash_truth<Sst28SF>(sst28sf040a(), 0xBF, 0x04));
}

/* AM28F010A.pdf p.9 Table 1: the Read row at VPPL has WE# X. With WE# low
 * the part drives the array byte. At VPPH the Read row has WE# at VIH: with
 * WE# low the outputs are off. */
void test_auto_amd_read_with_we_low_at_vppl(void) {
    Auto b;
    b.c.mem[0x123] = 0x3C;
    b.d.address(0x123);
    b.d.we(true);
    b.d.oe(true);
    b.d.ce(true);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x3C, b.d.read(), "p.9 Table 1: Read at VPPL, WE# X");
    b.d.ce(false);
    b.d.oe(false);
    b.d.vpp(VPP);
    b.d.oe(true);
    b.d.ce(true);
    TEST_ASSERT_EQUAL_HEX8_MESSAGE(0xFF, b.d.read(), "p.9 Table 1: Read at VPPH needs WE# at VIH");
    b.d.ce(false);
    b.d.oe(false);
    b.d.we(false);
    TEST_ASSERT_EQUAL_UINT32(0, b.c.command_writes);
    ASSERT_CLEAN(b.c);
}

/* MX28F1000P.pdf p.7 Table 2: the Read row has WE at VIH, also at VPPL.
 * With WE low the outputs are off. */
void test_auto_mx_read_needs_we_high(void) {
    Auto b(mx28f1000p());
    b.c.mem[0x123] = 0x3C;
    b.d.address(0x123);
    b.d.we(true);
    b.d.oe(true);
    b.d.ce(true);
    TEST_ASSERT_EQUAL_HEX8(0xFF, b.d.read());
    b.d.ce(false);
    b.d.oe(false);
    b.d.we(false);
    ASSERT_CLEAN(b.c);
}

/* ------------------------------------------------------- DIP pinouts */

/* The pinout of each spec: VPP on the VPP pin of the model, and no VPP pin
 * on the SST28SF040A (SST28SF040A.pdf p.5 Figure 3: pin 1 is A18). */
void test_auto_pinouts_agree_with_the_specs(void) {
    const Auto28FSpec* specs[] = {&am28f010a(), &am28f020a(), &mx28f1000p(), &mx28f2000p(), &mx28f2000t()};
    for (const Auto28FSpec* s : specs) {
        assert_pinout_agrees<Auto28F>(*s);
    }
    assert_pinout_agrees<Sst28SF>(sst28sf040a());
    TEST_ASSERT_EQUAL_UINT8(0, pin_with(sst28sf040a().pinout, "VPP"));
}

void run_auto28f_tests(void) {
    RUN_TEST(test_auto_amd_read_only_with_vpp_low);
    RUN_TEST(test_auto_amd_embedded_program);
    RUN_TEST(test_auto_amd_embedded_erase);
    RUN_TEST(test_auto_amd_reset_after_program_setup);
    RUN_TEST(test_auto_amd_reset_aborts_the_erase);
    RUN_TEST(test_auto_amd_auto_select_command);
    RUN_TEST(test_auto_amd_identifier_with_a9_at_vid);
    RUN_TEST(test_auto_amd_dq5_reports_a_failure);
    RUN_TEST(test_auto_amd_codes_not_in_the_table);
    RUN_TEST(test_auto_am28f020a_algorithms);
    RUN_TEST(test_auto_mx_auto_program);
    RUN_TEST(test_auto_mx_auto_chip_erase);
    RUN_TEST(test_auto_mx_auto_block_erase);
    RUN_TEST(test_auto_mx_block_load_window_ends);
    RUN_TEST(test_auto_mx_compat_block_erase);
    RUN_TEST(test_auto_mx_compat_chip_erase);
    RUN_TEST(test_auto_mx_reset_aborts_the_setup);
    RUN_TEST(test_auto_mx_identifier_command);
    RUN_TEST(test_auto_mx_identifier_with_a9_at_vid);
    RUN_TEST(test_auto_mx28f2000p_blocks);
    RUN_TEST(test_auto_mx28f2000t_blocks);
    RUN_TEST(test_sst_sdp_sequences);
    RUN_TEST(test_sst_sdp_decodes_a12_to_a0);
    RUN_TEST(test_sst_byte_program);
    RUN_TEST(test_sst_sector_erase);
    RUN_TEST(test_sst_chip_erase);
    RUN_TEST(test_sst_reset_aborts_the_setup);
    RUN_TEST(test_sst_reset_ends_the_erase);
    RUN_TEST(test_sst_read_id_command);
    RUN_TEST(test_sst_identifier_with_a9_at_vh);
    RUN_TEST(test_auto_rule_vpp_switch);
    RUN_TEST(test_auto_rule_vpp_level);
    RUN_TEST(test_auto_rule_vpp_level_mx);
    RUN_TEST(test_auto_rule_vh_level);
    RUN_TEST(test_auto_rule_id_vpp);
    RUN_TEST(test_auto_rule_hw_id_address);
    RUN_TEST(test_auto_rule_t_bal);
    RUN_TEST(test_auto_rule_compat_erase_wait);
    RUN_TEST(test_auto_rule_erase_not_zeroed);
    RUN_TEST(test_auto_rule_erase_pulses);
    RUN_TEST(test_auto_rule_t_cesv);
    RUN_TEST(test_sst_rule_sdp_locked);
    RUN_TEST(test_sst_rule_write_while_busy);
    RUN_TEST(test_sst_rule_t_rst);
    RUN_TEST(test_sst_rule_vh_level);
    RUN_TEST(test_sst_rule_hw_id_address);
    RUN_TEST(test_sst_power_up_times);
    RUN_TEST(test_am28f010a_truth_table);
    RUN_TEST(test_am28f020a_truth_table);
    RUN_TEST(test_mx28f1000p_truth_table);
    RUN_TEST(test_mx28f2000p_truth_table);
    RUN_TEST(test_mx28f2000t_truth_table);
    RUN_TEST(test_sst28sf040a_truth_table);
    RUN_TEST(test_auto_amd_read_with_we_low_at_vppl);
    RUN_TEST(test_auto_mx_read_needs_we_high);
    RUN_TEST(test_auto_pinouts_agree_with_the_specs);
}
