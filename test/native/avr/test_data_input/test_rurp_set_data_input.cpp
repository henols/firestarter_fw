/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Two Unity RUN_TEST cases under the include-as-source pattern:
 *
 *   1. test_board_setup_clears_a_stale_control_latch
 *      A reset can leave an HV route on in the shield's control latch.
 *      rurp_board_setup() must strobe 0 into that latch before setup() loads
 *      the config.
 *
 *   2. test_rurp_read_data_buffer_reassembles_data_bus
 *      Guards rurp_read_data_buffer()'s shift-and-mask reassembly of the
 *      data bus.
 *
 * Native-test integration uses the include-as-source pattern: this TU
 * #defines ARDUINO_AVR_LEONARDO and then #includes the production Leonardo
 * board source directly (FOUR dot-dot segments from this file's
 * location). The function compiles inside the
 * test TU only, without polluting sibling suites' build_src_filter. The
 * shared host stubs file is NOT included; see host_stubs.cpp for the
 * rationale.
 */

#include <Arduino.h>
#include <ArduinoFake.h>
#include <unity.h>
#include <stdint.h>

using namespace fakeit;

/* --- _BV() shim. avr-libc defines `_BV(n) ((1) << (n))` in <avr/io.h>.
 * ArduinoFake does NOT provide _BV (only `bit()` is provided). The included leonardo_rurp_shield.cpp uses _BV
 * extensively at lines 96-104 (rurp_write_data_buffer) and 119-126
 * (rurp_read_data_buffer), so we must define it before the source-include.
 * The 1U cast keeps the expression unsigned per the avr-libc convention. */
#ifndef _BV
#define _BV(n) (1U << (n))
#endif

/* --- Host-side AVR register shim. MUST be BEFORE leonardo_rurp_shield.cpp
 * is included so the included source sees these as plain uint8_t globals. */
static uint8_t PORTD = 0, PORTC = 0, PORTE = 0;
static uint8_t DDRD  = 0, DDRC  = 0, DDRE  = 0;
static uint8_t PIND  = 0, PINC  = 0, PINE  = 0;
/* PORTB carries the register strobes (rurp_set_control_pin). It models the
 * 74HC573 control latch: the latch holds the data bus on the falling edge of
 * the CONTROL_REGISTER strobe (logical bit 3 -> PB7). */
struct ControlLatchPort {
    uint8_t value;
    ControlLatchPort& operator=(uint8_t v);
    // The read-modify-write forms of the real register go through operator=.
    ControlLatchPort& operator|=(uint8_t v) { return *this = (uint8_t)(value | v); }
    ControlLatchPort& operator&=(uint8_t v) { return *this = (uint8_t)(value & v); }
    operator uint8_t() const { return value; }
};
static ControlLatchPort PORTB = {0};
static uint8_t DDRB = 0;
static uint8_t control_latch = 0;
static unsigned control_strobes = 0;

/* --- Enable the Leonardo board guard, then pull the source into THIS TU
 * so rurp_set_data_input / rurp_read_data_buffer are exposed to the tests.
 *
 * LANDMINE — path depth FOUR dot-dot segments:
 *   test/native/avr/test_data_input/test_rurp_set_data_input.cpp
 *   one  -> test/native/avr/
 *   two  -> test/native/
 *   three -> test/
 *   four -> repo root
 *   then src/boards/leonardo_rurp_shield.cpp (the file being included).
 */
#define ARDUINO_AVR_LEONARDO
#include "../../../../src/boards/leonardo_rurp_shield.cpp"
#include "../../../../src/boards/rurp_revision_adc.cpp"

ControlLatchPort& ControlLatchPort::operator=(uint8_t v) {
    const uint8_t strobe = (uint8_t)(CONTROL_REGISTER << 4);
    if ((value & strobe) && !(v & strobe)) {
        /* Read the driven data bus back through the board's own bit map. */
        const uint8_t pind = PIND, pinc = PINC, pine = PINE;
        PIND = PORTD; PINC = PORTC; PINE = PORTE;
        control_latch = rurp_read_data_buffer();
        PIND = pind; PINC = pinc; PINE = pine;
        control_strobes++;
    }
    value = v;
    return *this;
}

void setUp(void) {
    ArduinoFakeReset();
    /* Reset all host-shim register globals to a known state before each test.
     * The "residual pullups" pre-state is set inside each test body. */
    PORTD = 0; PORTC = 0; PORTE = 0;
    DDRD  = 0; DDRC  = 0; DDRE  = 0;
    PIND  = 0; PINC  = 0; PINE  = 0;
    PORTB = 0; DDRB  = 0;
}

void tearDown(void) {
}

/* ---------------------------------------------------------------------------
 * Test 1 — rurp_board_setup clears a stale control latch.
 *
 * The latch starts with every HV route on, as a reset in the middle of a
 * write leaves it. The register cache starts at its boot value (0xff). Board
 * setup must strobe 0 into the latch. If it skipped the write (for example,
 * because the cache already held 0), the latch would keep 0xFF.
 * --------------------------------------------------------------------------- */
void test_board_setup_clears_a_stale_control_latch(void) {
    When(Method(ArduinoFake(), delay)).AlwaysReturn();
    When(Method(ArduinoFake(), delayMicroseconds)).AlwaysReturn();
    When(Method(ArduinoFake(), millis)).AlwaysReturn(0);
    When(OverloadedMethod(ArduinoFake(Serial), begin, void(unsigned long))).AlwaysReturn();
    When(Method(ArduinoFake(Serial), flush)).AlwaysReturn();

    control_latch = 0xFF;
    control_strobes = 0;
    control_register = 0xff;

    rurp_board_setup();

    TEST_ASSERT_GREATER_THAN_UINT(0, control_strobes);
    TEST_ASSERT_EQUAL_HEX8(0x00, control_latch);
}

/* ---------------------------------------------------------------------------
 * rurp_set_control_pin changes only the port pin of each logical control bit:
 * bits 0-3 -> PB4-PB7, bit 4 -> PD6, bit 5 -> PC7. Every other port bit (the
 * data bus, the USB LEDs on PB0 and PD5) keeps its value.
 * --------------------------------------------------------------------------- */
void test_set_control_pin_changes_only_its_pin(void) {
    static const struct { uint8_t pin; volatile void* port; uint8_t bit; } map[] = {
        {0x01, &PORTB, 0x10}, {0x02, &PORTB, 0x20}, {0x04, &PORTB, 0x40},
        {0x08, &PORTB, 0x80}, {0x10, &PORTD, 0x40}, {0x20, &PORTC, 0x80},
    };
    for (uint8_t background = 0; background < 2; background++) {
        const uint8_t fill = background ? 0xFF : 0x00;
        for (const auto& m : map) {
            for (uint8_t state = 0; state < 2; state++) {
                PORTB.value = fill;
                PORTC = fill;
                PORTD = fill;
                PORTE = fill;
                rurp_set_control_pin(m.pin, state);
                const uint8_t want_b = m.port == &PORTB ? (state ? fill | m.bit : fill & ~m.bit) : fill;
                const uint8_t want_c = m.port == &PORTC ? (state ? fill | m.bit : fill & ~m.bit) : fill;
                const uint8_t want_d = m.port == &PORTD ? (state ? fill | m.bit : fill & ~m.bit) : fill;
                TEST_ASSERT_EQUAL_HEX8(want_b, PORTB.value);
                TEST_ASSERT_EQUAL_HEX8(want_c, PORTC);
                TEST_ASSERT_EQUAL_HEX8(want_d, PORTD);
                TEST_ASSERT_EQUAL_HEX8(fill, PORTE);
            }
        }
    }
}

/* ---------------------------------------------------------------------------
 * Test 2 — Guard for the rurp_read_data_buffer bit map.
 *
 * rurp_read_data_buffer has _NOP() settling delays between the three PINx
 * reads; this case checks the shift-and-mask reassembly.
 *
 * Bit map (per leonardo_rurp_shield.cpp:119-126):
 *   D0 = (PIND >> 2) & 1     // PD2
 *   D1 = (PIND >> 2) & 2     // PD3
 *   D2 = (PIND << 1) & 4     // PD1
 *   D3 = (PIND << 3) & 8     // PD0
 *   D4 =  PIND       & 16    // PD4
 *   D5 = (PINC >> 1) & 32    // PC6
 *   D6 = (PIND >> 1) & 64    // PD7
 *   D7 = (PINE << 1) & 128   // PE6
 * --------------------------------------------------------------------------- */
void test_rurp_read_data_buffer_reassembles_data_bus(void) {
    /* All-high data bus: PIND data bits + PINC bit 6 + PINE bit 6 all set.
     * Should reassemble to 0xFF. */
    PIND = PORTD_DATA_MASK;  /* 0x9F: bits 0,1,2,3,4,7 set */
    PINC = PORTC_DATA_MASK;  /* 0x40: bit 6 */
    PINE = PORTE_DATA_MASK;  /* 0x40: bit 6 */
    TEST_ASSERT_EQUAL_HEX8(0xFF, rurp_read_data_buffer());

    /* All-low: returns 0x00 */
    PIND = 0; PINC = 0; PINE = 0;
    TEST_ASSERT_EQUAL_HEX8(0x00, rurp_read_data_buffer());

    /* Single-bit walk over every data line D0-D7, from the pin map above. */
    const struct { uint8_t pind; uint8_t pinc; uint8_t pine; uint8_t data; } walk[] = {
        {_BV(2), 0, 0, 0x01},      /* D0 <- PD2 */
        {_BV(3), 0, 0, 0x02},      /* D1 <- PD3 */
        {_BV(1), 0, 0, 0x04},      /* D2 <- PD1 */
        {_BV(0), 0, 0, 0x08},      /* D3 <- PD0 */
        {_BV(4), 0, 0, 0x10},      /* D4 <- PD4 */
        {0, _BV(6), 0, 0x20},      /* D5 <- PC6 */
        {_BV(7), 0, 0, 0x40},      /* D6 <- PD7 */
        {0, 0, _BV(6), 0x80},      /* D7 <- PE6 */
    };
    for (const auto& w : walk) {
        PIND = w.pind; PINC = w.pinc; PINE = w.pine;
        TEST_ASSERT_EQUAL_HEX8(w.data, rurp_read_data_buffer());
    }
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();

    RUN_TEST(test_board_setup_clears_a_stale_control_latch);
    RUN_TEST(test_rurp_read_data_buffer_reassembles_data_bus);
    RUN_TEST(test_set_control_pin_changes_only_its_pin);

    return UNITY_END();
}
