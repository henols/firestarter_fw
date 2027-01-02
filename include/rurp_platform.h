#pragma once

#include <stddef.h>
#include <stdint.h>

#if defined(RURP_PLATFORM_PY32F071) || defined(PY32F071xB)

#ifndef RURP_PLATFORM_PY32F071
#define RURP_PLATFORM_PY32F071 1
#endif

#ifdef __cplusplus
extern "C" {
#endif

uint32_t rurp_millis(void);
uint32_t rurp_micros(void);
void rurp_delay_ms(uint32_t milliseconds);
void rurp_delay_us(uint32_t microseconds);

#ifdef __cplusplus
}
#endif

#define RURP_DELAY_US(value) rurp_delay_us((uint32_t)(value))
#define RURP_DELAY_MS(value) rurp_delay_ms((uint32_t)(value))
#define RURP_MILLIS() rurp_millis()
#define RURP_MICROS() rurp_micros()

/* The platform writes a latch (LSB, MSB or control register) itself, with
 * direct GPIO register writes: rurp_latch_write(). It runs for every byte on
 * the bus, and the generic path through rurp_write_data_buffer() and
 * rurp_set_control_pin() costs about 5 us there. */
#define RURP_HAS_LATCH_WRITE 1
#ifdef __cplusplus
extern "C" {
#endif
void rurp_latch_write(uint8_t reg, uint8_t data);
#ifdef __cplusplus
}
#endif
/* The default read strobe (/CE low before the data is sampled) when the host
 * sends none. The TIM3 delay is accurate to 1 us and returns no earlier, so
 * 1 us is more than the access time of any supported EPROM (450 ns or less).
 * The host can still ask for a longer strobe (read-strobe-us). */
#define RURP_DEFAULT_READ_STROBE_US 1
/* The shortest /CE write pulse: RURP_WRITE_PULSE_MIN() runs between the fall
 * and the rise of /CE in each write strobe. Two GPIO stores in a row give a
 * pulse of one or two cycles (21-42 ns at 48 MHz). The longest write pulse
 * minimum of the write parts is 150 ns (X2864A tWP), and the shortest maximum
 * is 1000 ns (AT28C16, AT28C17, AT28C64 tWP max). Ten NOPs take 10 to 20
 * cycles (208-417 ns). The "memory" clobber keeps the two /CE stores on each
 * side of the NOPs. */
#define RURP_WRITE_PULSE_MIN() \
    __asm__ volatile("nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n" ::: "memory")

#elif defined(__AVR__)

#define RURP_PLATFORM_AVR 1

/* Declare the Arduino AVR core functions that shared code uses here, not
 * through <Arduino.h>, so that shared code cannot use other Arduino names.
 * The declarations are the same as those in the core's Arduino.h. The core's
 * main() calls setup() and loop() with C linkage. */
#ifdef __cplusplus
extern "C" {
#endif

unsigned long millis(void);
unsigned long micros(void);
void delay(unsigned long ms);
void delayMicroseconds(unsigned int us);
void setup(void);
void loop(void);

#ifdef __cplusplus
}
#endif

#define RURP_DELAY_US(value) delayMicroseconds(value)
#define RURP_DELAY_MS(value) delay(value)
#define RURP_MILLIS() millis()
#define RURP_MICROS() micros()

#elif defined(ARDUINO)

/* Every Arduino core defines ARDUINO. Only the AVR core is supported. */
#error "Unsupported Firestarter target platform"

#else

/*
 * Host builds: the PlatformIO native tests and the tests/ harness. There,
 * <Arduino.h> is a test fake (ArduinoFake, or the header that the harness
 * writes), so the tests can stub and count the timing calls.
 */
#include <Arduino.h>

#define RURP_DELAY_US(value) delayMicroseconds(value)
#define RURP_DELAY_MS(value) delay(value)
#define RURP_MILLIS() millis()
#define RURP_MICROS() micros()

#endif

/* The default for the platforms that do not set it. On AVR,
 * delayMicroseconds() is not accurate below about 3 us at 16 MHz, so the AVR
 * value stays as it was. */
#ifndef RURP_DEFAULT_READ_STROBE_US
#define RURP_DEFAULT_READ_STROBE_US 3
#endif

/* The platforms that do not set it add no time to a write pulse. */
#ifndef RURP_WRITE_PULSE_MIN
#define RURP_WRITE_PULSE_MIN() ((void)0)
#endif
