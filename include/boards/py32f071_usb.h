#pragma once

/*
 * The PY32F071 USB CDC transport, implemented in
 * platform/py32f071/src/usb_cdc.c. The serial-port backend
 * (platform/py32f071/src/serial_port.cpp) and the frame code in
 * src/boards/rurp_serial_utils.cpp use it.
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void rurp_communication_begin(void);
int py32_usb_available(void);
int py32_usb_read(void);
int py32_usb_peek(void);
size_t py32_usb_read_bytes(char *buffer, size_t length);
size_t py32_usb_write(const uint8_t *buffer, size_t length);
void py32_usb_flush(void);

/* The MicroPetal has a fixed 1.5k pull-up on D+ (PA12), so stopping USB alone
 * does not tell the host that the device left. py32_usb_detach_hold() stops and
 * resets the USB controller, then sinks D+ as an open-drain output (~2.2 mA)
 * for 100 ms. D+ stays low until py32_usb_detach_release(). Uses HAL_Delay.
 * In src/usb_detach.c. */
void py32_usb_detach_hold(void);
void py32_usb_detach_release(void);

#ifdef __cplusplus
}
#endif
