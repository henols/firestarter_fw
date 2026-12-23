/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 *
 * Captures the rurp_log_id() frames that the firmware writes to Serial, and
 * gives the message ids of the captured frames.
 */

#pragma once

#include <Arduino.h>
#include <ArduinoFake.h>

#include <cstddef>
#include <cstdint>
#include <vector>

#include "ds_trace.h"

/* Every byte the firmware wrote with Serial.write. One buffer for the whole
 * program, even when several translation units include this. */
inline std::vector<uint8_t> captured_frames;

/* Routes every Serial.write, single byte and buffer form, into *sink. The
 * frame emitter writes one buffer per frame segment. */
inline void capture_serial_writes_to(std::vector<uint8_t>* sink) {
    using namespace fakeit;
    When(OverloadedMethod(ArduinoFake(Serial), write, size_t(uint8_t)))
        .AlwaysDo([sink](uint8_t b) -> size_t {
            sink->push_back(b);
            DS_TRACE_MIX(b);
            return (size_t)1;
        });
    When(OverloadedMethod(ArduinoFake(Serial), write, size_t(const uint8_t*, size_t)))
        .AlwaysDo([sink](const uint8_t* data, size_t count) -> size_t {
            sink->insert(sink->end(), data, data + count);
            for (size_t i = 0; i < count; i++) DS_TRACE_MIX(data[i]);
            return count;
        });
}

/* Routes every Serial.write into captured_frames. Call it after
 * ArduinoFakeReset(). */
inline void capture_serial_writes() {
    capture_serial_writes_to(&captured_frames);
}

/* Walks captured_frames with rurp_log_id()'s fixed wire layout (4-byte magic,
 * 2-byte big-endian length, 1 id byte, params, 1 crc byte, 1 anchor byte) and
 * appends each frame's id byte, in order, to *out_ids. The length field alone
 * finds the next frame, so no message-id lookup table is needed. */
inline void captured_frame_ids(std::vector<uint8_t>* out_ids) {
    size_t offset = 0;
    while (offset + 7 <= captured_frames.size()) {
        uint16_t len_value = (uint16_t)(((uint16_t)captured_frames[offset + 4] << 8) | captured_frames[offset + 5]);
        size_t frame_size = 4 + 2 + (size_t)len_value + 1;
        if (offset + frame_size > captured_frames.size()) {
            break; /* incomplete trailing frame -- not expected in these cases */
        }
        out_ids->push_back(captured_frames[offset + 6]);
        offset += frame_size;
    }
}

/* Membership check over an already-enumerated id list. */
inline bool ids_contains(const std::vector<uint8_t>& ids, uint8_t id) {
    for (size_t i = 0; i < ids.size(); i++) {
        if (ids[i] == id) {
            return true;
        }
    }
    return false;
}

/* Appends the params of each captured frame, in order, to *out_params. The
 * length field counts the id, the params and the crc byte. */
inline void captured_frame_params(std::vector<std::vector<uint8_t>>* out_params) {
    size_t offset = 0;
    while (offset + 7 <= captured_frames.size()) {
        uint16_t len_value = (uint16_t)(((uint16_t)captured_frames[offset + 4] << 8) | captured_frames[offset + 5]);
        size_t frame_size = 4 + 2 + (size_t)len_value + 1;
        if (offset + frame_size > captured_frames.size() || len_value < 2) {
            break;
        }
        out_params->push_back(std::vector<uint8_t>(captured_frames.begin() + offset + 7,
                                                   captured_frames.begin() + offset + 6 + len_value - 1));
        offset += frame_size;
    }
}
