"""Behavioral host harness for the write and read transfer loops.

Compiles production eprom_operations.cpp and operation_utils.cpp against a
scripted host byte stream and a capturing log stub. mem_util_operation_end comes
from production memory.cpp: the link drops every unused section of memory.o, so
the driver needs no stub for the rest of that file. Assertions operate on the
frames the firmware emits and the bytes it hands to the memory handler, never
on source text.

The host side of each scenario follows what the host sends:
"OK" acks, '#' data frames and a "DONE" only in answer to a data request
after its file is exhausted.
"""
import sys
from pathlib import Path

import pytest

from ._host_build import FAKE_ARDUINO_H, INCLUDE, REPO_ROOT, compile_ok, host_cxx, run_binary

# memory.cpp also calls delayMicroseconds().
ARDUINO_H = FAKE_ARDUINO_H + "void delayMicroseconds(unsigned int us);\n"
# Drop unreferenced sections at link time, with their undefined references.
GC_SECTIONS = "-Wl,-dead_strip" if sys.platform == "darwin" else "-Wl,--gc-sections"

DRIVER = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

#include <Arduino.h>
#include "eprom_operations.h"
#include "firestarter.h"
#include "memory_utils.h"
#include "messages.h"
#include "operation_utils.h"
#include "rurp_shield.h"

static unsigned long fake_ms = 0;
static std::string rx;
static size_t rx_pos = 0;
static std::vector<uint8_t> ids;
static std::vector<uint32_t> chunks;  // sizes of emitted read chunks
static std::vector<uint8_t> written;  // bytes handed to the write handler
static uint32_t written_at = 0xFFFFFFFF;

// The host write loop: on each data request it sends the next chunk
// of its file, or DONE once the file is exhausted.
static int host_file = -1;  // bytes left in the host's file; -1 = no host
static uint8_t host_chunk = 32;
static const char* host_reply = nullptr;  // a scripted reply instead
static void send(const char* text);
static void send_data(uint8_t n, uint8_t fill);
static void host_on_data_request() {
    if (host_reply) {
        send(host_reply);
        host_reply = nullptr;
    } else if (host_file > 0) {
        uint8_t n = host_file < host_chunk ? (uint8_t)host_file : host_chunk;
        send_data(n, 0x11);
        host_file -= n;
    } else if (host_file == 0) {
        send("DONE");
    }
}

unsigned long millis() { return fake_ms; }
#if defined(RURP_PLATFORM_PY32F071)
// On py32, RURP_MILLIS() is rurp_millis(), not the Arduino millis().
extern "C" uint32_t rurp_millis(void) { return (uint32_t)fake_ms; }
#endif
void delay(unsigned long ms) { fake_ms += ms; }
void op_reset_timeout() {}

extern "C" {
int rurp_communication_available() { return (int)(rx.size() - rx_pos); }
int rurp_communication_peak() { return rx_pos < rx.size() ? (uint8_t)rx[rx_pos] : -1; }
int rurp_communication_read() { return rx_pos < rx.size() ? (uint8_t)rx[rx_pos++] : -1; }
size_t rurp_communication_read_bytes(char* buf, size_t n) {
    size_t i = 0;
    while (i < n && rx_pos < rx.size()) buf[i++] = rx[rx_pos++];
    return i;
}
// Harness framing after '#': one length byte, then the payload.
int rurp_communication_read_data(char* buf, size_t cap) {
    size_t n = (uint8_t)rx[rx_pos++];
    assert(n <= cap);
    memcpy(buf, rx.data() + rx_pos, n);
    rx_pos += n;
    return (int)n;
}
#if RURP_HAS_HOST_SESSIONS
int rurp_communication_tx_failed(void) { return 0; }
#endif
void rurp_log_id(uint8_t id, const uint8_t*, uint8_t) {
    ids.push_back(id);
    if (id == MSG_OK_REQ_DATA) host_on_data_request();
    // The host acks each finished phase; the first ack starts INIT.
    if (id == MSG_INIT_DONE || id == MSG_MAIN_DONE || id == MSG_END_DONE) send("OK");
}
void rurp_log_id_u8(uint8_t id, uint8_t) { ids.push_back(id); }
void rurp_log_id_u16(uint8_t id, uint16_t) { ids.push_back(id); }
void rurp_log_id_u24(uint8_t id, uint32_t) { ids.push_back(id); }
void rurp_log_id_u32(uint8_t id, uint32_t) { ids.push_back(id); }
void rurp_log_id_wide(uint8_t id, const uint8_t*, uint16_t n) {
    ids.push_back(id);
    if (id == MSG_DATA_CHUNK) {
        chunks.push_back(n);
        send(host_reply ? host_reply : "OK");
    }
}
}

#if RURP_HAS_HOST_SESSIONS
static bool reopened = false;  // the host reopened the USB port
static bool reopen_in_read = false;  // the host reopens it during a chip read
bool fs_session_changed(void) { return reopened; }
#endif

#if RURP_STREAMED_READ
// The streamed read: the real memory_read_execute sends each chunk through
// these stubs while it reads the fake chip below.
void memory_read_execute(firestarter_handle_t* handle);
static uint8_t chip_byte(uint32_t address) { return (uint8_t)(address * 7 + 3); }
static uint8_t fake_get_data(firestarter_handle_t*, uint32_t address) { return chip_byte(address); }
static bool frame_open = false;
static uint16_t frame_len = 0;
static std::vector<uint8_t> frame;      // payload of the open frame
static std::vector<uint16_t> pieces;    // sizes of the writes of the open frame
static std::vector<uint8_t> streamed;   // payload of every finished frame
static bool refuse_begin = false;       // the host reopened the port
static int fail_write_at = -1;          // index of the write that fails
static unsigned failed_frames = 0;
#if RURP_HAS_HOST_SESSIONS
static int reopen_after_frame = -1;     // the host reopens the port after this frame
#endif
bool rurp_frame_stream_begin(uint8_t id, uint16_t n) {
    assert(id == MSG_DATA_CHUNK && !frame_open);
    if (refuse_begin) return false;
#if RURP_HAS_HOST_SESSIONS
    // As the real emitter: no frame starts after a reopen.
    if (fs_session_changed()) return false;
#endif
    frame_open = true;
    frame_len = n;
    frame.clear();
    pieces.clear();
    return true;
}
bool rurp_frame_stream_write(const uint8_t* data, uint16_t n) {
    assert(frame_open);
    if ((int)pieces.size() == fail_write_at) return false;
    pieces.push_back(n);
    frame.insert(frame.end(), data, data + n);
    return true;
}
void rurp_frame_stream_end(bool ok) {
    assert(frame_open);
    frame_open = false;
    if (!ok) {
        failed_frames++;
        return;
    }
    // Each write is one 64-byte piece, except the last of the frame.
    assert(frame.size() == frame_len);
    for (size_t i = 0; i + 1 < pieces.size(); i++) assert(pieces[i] == 64);
    assert(!pieces.empty() && pieces.back() >= 1 && pieces.back() <= 64);
    streamed.insert(streamed.end(), frame.begin(), frame.end());
    chunks.push_back(frame_len);
    send(host_reply ? host_reply : "OK");
#if RURP_HAS_HOST_SESSIONS
    if ((int)chunks.size() == reopen_after_frame) reopened = true;
#endif
}
#endif

static void write_main(firestarter_handle_t* h) {
    if (written_at == 0xFFFFFFFF) written_at = h->address;
    written.insert(written.end(), h->data_buffer, h->data_buffer + h->data_size);
}

static void read_main(firestarter_handle_t* h) {
#if RURP_HAS_HOST_SESSIONS
    if (reopen_in_read) reopened = true;
#endif
    // As memory_read_execute: up to a whole buffer, cut at the operation end.
    uint32_t remaining = mem_util_operation_end(h) - h->address;
    h->data_size = remaining < 64 ? remaining : 64;  // a 64-byte buffer
    memset(h->data_buffer, 0x5A, h->data_size);
}

static firestarter_handle_t handle;

static void reset(uint8_t cmd, uint32_t address, uint32_t mem_size, uint32_t region_end) {
    memset(&handle, 0, sizeof(handle));
    handle.cmd = cmd;
    handle.address = address;
    handle.mem_size = mem_size;
    handle.region_end = region_end;
    handle.firestarter_operation_main = cmd == CMD_WRITE ? write_main : read_main;
#if RURP_STREAMED_READ
    if (cmd == CMD_READ) handle.firestarter_operation_main = memory_read_execute;
    handle.firestarter_get_data = fake_get_data;
    streamed.clear();
    refuse_begin = false;
    fail_write_at = -1;
    failed_frames = 0;
#if RURP_HAS_HOST_SESSIONS
    reopen_after_frame = -1;
    reopened = false;
#endif
#endif
    rx.clear();
    rx_pos = 0;
    ids.clear();
    chunks.clear();
    written.clear();
    written_at = 0xFFFFFFFF;
    fake_ms = 0;
    host_file = -1;
    host_chunk = 32;
    host_reply = nullptr;
    send("OK");
}

static void send(const char* text) { rx += text; }
static void send_data(uint8_t n, uint8_t fill) {
    rx += '#';
    rx += (char)n;
    rx.append(n, (char)fill);
}

// Run the command until it finishes, as loop() does.
static void run(bool (*op)(firestarter_handle_t*)) {
    for (int i = 0; i < 1000; i++) {
        handle.response_code = RESPONSE_CODE_OK;
        if (op(&handle)) return;
    }
    assert(!"command did not finish");
}

static unsigned count(uint8_t id) {
    unsigned n = 0;
    for (uint8_t i : ids) n += i == id;
    return n;
}

static bool has_error() {
    for (uint8_t i : ids) if (i >= MSG_ERR_BAD_FRAME && i < MSG_DATA_PROGRESS) return true;
    return false;
}

int main() {
#if RURP_STREAMED_READ
    // A read without region-end runs to mem_size: whole buffers, then a
    // short chunk, with the chip bytes in address order.
    reset(CMD_READ, 0, 1100, 0);
    run(eprom_read);
    assert(!has_error() && count(MSG_MAIN_DONE) == 1);
    assert(chunks.size() == 3 && chunks[0] == DATA_BUFFER_SIZE && chunks[1] == DATA_BUFFER_SIZE);
    assert(chunks[2] == 1100 - 2 * DATA_BUFFER_SIZE && count(MSG_DATA_SENDING) == 3);
    assert(streamed.size() == 1100);
    for (uint32_t a = 0; a < 1100; a++) assert(streamed[a] == chip_byte(a));
    puts("PASS streamed read to mem_size");

    // A read with region-end stops there and cuts the last chunk.
    reset(CMD_READ, 16, 4096, 16 + DATA_BUFFER_SIZE + 88);
    run(eprom_read);
    assert(!has_error() && count(MSG_MAIN_DONE) == 1);
    assert(chunks.size() == 2 && chunks[0] == DATA_BUFFER_SIZE && chunks[1] == 88);
    assert(handle.address == 16 + DATA_BUFFER_SIZE + 88);
    for (uint32_t i = 0; i < streamed.size(); i++) assert(streamed[i] == chip_byte(16 + i));
    puts("PASS streamed read honours region end");

    // A refused frame (the host reopened the port) ends the read at once,
    // without an ack wait.
    reset(CMD_READ, 0, 1024, 0);
    refuse_begin = true;
    run(eprom_read);
    assert(chunks.empty() && count(MSG_MAIN_DONE) == 0 && fake_ms < 1000);
    puts("PASS streamed read ends on a refused frame");

    // A failed write ends the frame as incomplete and ends the read at once.
    reset(CMD_READ, 0, 1024, 0);
    fail_write_at = 2;
    run(eprom_read);
    assert(chunks.empty() && failed_frames == 1 && count(MSG_MAIN_DONE) == 0 && fake_ms < 1000);
    puts("PASS streamed read ends on a failed write");
#if RURP_HAS_HOST_SESSIONS
    // The host reopens the port after the first chunk. The read sends no
    // second frame and does not wait for an ack.
    reset(CMD_READ, 0, 4 * DATA_BUFFER_SIZE, 0);
    reopen_after_frame = 1;
    run(eprom_read);
    assert(chunks.size() == 1 && count(MSG_MAIN_DONE) == 0 && fake_ms < 1000);
    puts("PASS streamed read ends on a reopen");
#endif
    return 0;
#endif
#if RURP_HAS_HOST_SESSIONS
    // Only the reopen cases run on this platform.
    // The host reopens the port during a chip read. The read ends before it
    // sends a frame of that step, and does not wait for an ack.
    reset(CMD_READ, 0, 1024, 0);
    for (int i = 0; i < 10 && chunks.empty(); i++) {
        handle.response_code = RESPONSE_CODE_OK;
        assert(!eprom_read(&handle));
    }
    assert(chunks.size() == 1 && count(MSG_DATA_SENDING) == 1);
    reopen_in_read = true;
    handle.response_code = RESPONSE_CODE_OK;
    assert(eprom_read(&handle));
    assert(chunks.size() == 1 && count(MSG_DATA_SENDING) == 1 && fake_ms < 1000);
    reopen_in_read = reopened = false;
    puts("PASS reopen ends read");

    // The host reopens the port during a write and sends its next command.
    // The write ends at once and does not read the command bytes.
    reset(CMD_WRITE, 0, 1024, 64);
    host_file = 32;
    for (int i = 0; i < 100 && written.size() < 32; i++) {
        handle.response_code = RESPONSE_CODE_OK;
        assert(!eprom_write(&handle));
    }
    assert(written.size() == 32 && count(MSG_OK_REQ_DATA) == 1);
    host_file = -1;
    reopened = true;
    rx = "\x05\x01\x02\x03\x04";
    rx_pos = 0;
    handle.response_code = RESPONSE_CODE_OK;
    assert(eprom_write(&handle));
    assert(rx_pos == 0 && !has_error() && count(MSG_OK_REQ_DATA) == 1);
    puts("PASS reopen ends write");
    return 0;
#endif
    // Bounded write: region-end = address + file size. The file fills
    // the region, so the firmware ends at op_end and the host sends no DONE.
    reset(CMD_WRITE, 16, 1024, 16 + 48);
    host_file = 48;
    run(eprom_write);
    assert(!has_error());
    assert(count(MSG_MAIN_DONE) == 1);
    assert(written.size() == 48 && written_at == 16);
    assert(count(MSG_OK_REQ_DATA) == 2);
    assert(rx_pos == rx.size());
    puts("PASS bounded write ends at region end");

    // A DONE before region-end is refused: the host sent less than it declared.
    reset(CMD_WRITE, 0, 1024, 48);
    host_file = 32;
    run(eprom_write);
    assert(count(MSG_ERR_CMD) == 1);
    assert(count(MSG_MAIN_DONE) == 0);
    assert(written.size() == 32);
    puts("PASS early DONE refused");

    // Without region-end a DONE ends the write at any cursor: an empty file
    // has no region-end, and the host sends DONE at the first request.
    reset(CMD_WRITE, 0, 1024, 0);
    host_file = 40;
    run(eprom_write);
    assert(!has_error());
    assert(count(MSG_MAIN_DONE) == 1);
    assert(written.size() == 40);
    reset(CMD_WRITE, 0, 1024, 0);
    host_file = 0;
    run(eprom_write);
    assert(!has_error() && count(MSG_MAIN_DONE) == 1 && written.empty());
    puts("PASS unbounded DONE accepted");

    // Data past region-end is still refused as out of range.
    reset(CMD_WRITE, 0, 1024, 40);
    host_file = 48;
    run(eprom_write);
    assert(count(MSG_ERR_OUT_OF_RANGE) == 1 && written.size() == 32);
    puts("PASS late data refused");

    // A stray ACK in the write loop gets an error frame, not silence.
    reset(CMD_WRITE, 0, 1024, 64);
    host_file = 64;
    host_reply = "OK";
    run(eprom_write);
    assert(count(MSG_ERR_CMD) == 1);
    assert(count(MSG_MAIN_DONE) == 0);
    assert(written.empty());
    puts("PASS stray ACK refused");

    // A read without region-end runs to mem_size in whole chunks.
    reset(CMD_READ, 0, 160, 0);
    run(eprom_read);
    assert(!has_error());
    assert(chunks.size() == 3 && chunks[0] == 64 && chunks[1] == 64 && chunks[2] == 32);
    assert(count(MSG_MAIN_DONE) == 1);
    puts("PASS read to mem_size");

    // A read with region-end stops there and cuts the last chunk.
    reset(CMD_READ, 16, 1024, 16 + 100);
    run(eprom_read);
    assert(!has_error());
    assert(chunks.size() == 2 && chunks[0] == 64 && chunks[1] == 36);
    assert(handle.address == 116);
    puts("PASS read honours region end");

    // DONE where the read expects a chunk ACK ends the command at once.
    reset(CMD_READ, 0, 1024, 0);
    host_reply = "DONE";
    run(eprom_read);
    assert(count(MSG_ERR_CMD) == 1 && count(MSG_ERR_TIMEOUT) == 0);
    assert(fake_ms < 1000);
    puts("PASS DONE in ACK wait");
    return 0;
}
"""


# The py32 cases also set RURP_HAS_HOST_SESSIONS, as the CMake build does.
PY32 = ["-DRURP_PLATFORM_PY32F071", "-DRURP_HAS_HOST_SESSIONS=1"]


@pytest.mark.parametrize("defines", [[], PY32, ["-DRURP_STREAMED_READ=1"],
                                     [*PY32, "-DRURP_STREAMED_READ=1"]],
                         ids=["avr", "py32", "streamed", "py32_streamed"])
def test_write_and_read_transfer_loops(tmp_path: Path, defines: list[str]) -> None:
    (tmp_path / "Arduino.h").write_text(ARDUINO_H)
    driver = tmp_path / "driver.cpp"
    driver.write_text(DRIVER)
    includes = ["-I", str(tmp_path), "-I", str(INCLUDE)]
    memory_obj = tmp_path / "memory.o"
    exe = tmp_path / "driver"
    compile_ok([host_cxx(), "-std=c++17", "-c", "-ffunction-sections", "-fdata-sections",
                *defines, "-DRURP_HAS_VPP_DAC=0", *includes, str(REPO_ROOT / "src/proms/memory.cpp"), "-o", str(memory_obj)],
               cwd=REPO_ROOT, allow_warnings=True)
    compile_ok([host_cxx(), "-std=c++17", *defines, *includes, str(driver),
                str(REPO_ROOT / "src/eprom_operations.cpp"),
                str(REPO_ROOT / "src/operation_utils.cpp"), str(memory_obj), GC_SECTIONS,
                "-o", str(exe)],
               cwd=REPO_ROOT, allow_warnings=True)
    result = run_binary(exe, cwd=REPO_ROOT)
    assert result.returncode == 0, (
        f"transfer loop test failed:\n{result.stdout}\n{result.stderr}"
    )
    if "-DRURP_STREAMED_READ=1" in defines:
        assert result.stdout.splitlines() == [
            "PASS streamed read to mem_size",
            "PASS streamed read honours region end",
            "PASS streamed read ends on a refused frame",
            "PASS streamed read ends on a failed write",
        ] + (["PASS streamed read ends on a reopen"] if "-DRURP_HAS_HOST_SESSIONS=1" in defines else [])
        return
    if defines:
        assert result.stdout.splitlines() == ["PASS reopen ends read", "PASS reopen ends write"]
        return
    assert result.stdout.splitlines() == [
        "PASS bounded write ends at region end",
        "PASS early DONE refused",
        "PASS unbounded DONE accepted",
        "PASS late data refused",
        "PASS stray ACK refused",
        "PASS read to mem_size",
        "PASS read honours region end",
        "PASS DONE in ACK wait",
    ]
