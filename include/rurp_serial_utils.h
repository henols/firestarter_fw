#ifndef __RURP_SERIAL_UTILS_H__
#define __RURP_SERIAL_UTILS_H__

#include "firestarter.h"
#include "rurp_platform_compat.h"
#include "rurp_serial_port.h"

// Board-agnostic ID-encoded frame emitter, defined in rurp_serial_utils.cpp.
// param_count is uint16_t so a MSG_DATA_CHUNK payload (512 / 1024 bytes) fits;
// the frame's u16 len field carries up to 65533 parameter bytes.
void _firestarter_emit_frame_wide(uint8_t id, const uint8_t* params, uint16_t param_count);

// A frame sent in parts, for a payload that is produced while it is sent.
// rurp_frame_stream_begin() writes the header of a frame with param_count
// parameter bytes. Then rurp_frame_stream_write() calls must give exactly
// param_count bytes in total. rurp_frame_stream_end(true) writes the CRC and
// the anchor. rurp_frame_stream_end(false) ends a frame whose write failed:
// the frame is incomplete. The bytes on the wire are the same as those of
// _firestarter_emit_frame_wide(). Only one frame is open at a time.
bool rurp_frame_stream_begin(uint8_t id, uint16_t param_count);
bool rurp_frame_stream_write(const uint8_t* data, uint16_t count);
void rurp_frame_stream_end(bool ok);

// Narrow form for rurp_log_id. The Uno strong override of rurp_log_id calls
// it after applying the com_mode gate. A uint8_t count always fits the frame.
static inline void _firestarter_emit_frame(uint8_t id, const uint8_t* params, uint8_t param_count) {
    _firestarter_emit_frame_wide(id, params, param_count);
}

void rurp_serial_begin(unsigned long baud);

void rurp_serial_end();

int rurp_communication_available();

int rurp_communication_read();

int rurp_communication_peak();

size_t rurp_communication_read_bytes(char* buffer, size_t size);

int rurp_communication_read_data(char* buffer, size_t cap);

#endif  // __RURP_SERIAL_UTILS_H__
