/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * The Arduino analog-pin implementation of rurp_read_revision_adc10()
 * (declared in rurp_shield.h). PlatformIO compiles it for the AVR boards.
 * The PY32 build does not list this file; its board backend defines the
 * function.
 */
#ifdef HARDWARE_REVISION
#include <stdint.h>
#include <Arduino.h>
#include "rurp_pinout.h"
#include "rurp_shield.h"

/* A3 is averaged eight times; the Rev 0/1 A2 divider check reads once. With pull_up the
 * internal pull-up is on for the reading, so a pin that nothing drives reads
 * near 1023. Both pins are INPUT (high-Z) on return: A2 is the VPP divider. */
bool rurp_read_revision_adc10(bool divider, bool pull_up, uint16_t *out)
{
    const uint8_t pin = divider ? PIN_VPP_VOLTAGE_ADC : PIN_HW_REVISION_DETECT_ADC;
    pinMode(PIN_HW_REVISION_DETECT_ADC, INPUT);
    pinMode(PIN_VPP_VOLTAGE_ADC, INPUT);
    if (pull_up) {
        pinMode(pin, INPUT_PULLUP);
        delay(1);  // charge the net through the pull-up
    }
    if (divider) *out = static_cast<uint16_t>(analogRead(pin));
    else {
        uint16_t sum = 0;
        for (uint8_t i = 0; i < 8; ++i) sum += static_cast<uint16_t>(analogRead(pin));
        *out = sum >> 3;
    }
    pinMode(pin, INPUT);
    return true;
}
#endif
