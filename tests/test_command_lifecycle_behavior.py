"""Behavioral host harness for the real firmware command dispatcher.

Runs production firestarter.cpp and command_decoder.c against stubbed
transport/hardware functions; assertions operate on register writes and command
outcomes, never source-code spellings. Frames are built from the generated
include/command_frame.h offsets.
"""
from pathlib import Path

import pytest

from ._host_build import (
    FAKE_ARDUINO_H, INCLUDE, REPO_ROOT, compile_ok, host_cc, host_cxx, run_binary,
)

DRIVER = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>

#define RURP_BOARD_NAME "unit"
#include "src/firestarter.cpp"

static unsigned long fake_ms = 100;
static std::string incoming;
static unsigned reads = 0;
static unsigned configured = 0;
static unsigned writes = 0;
static unsigned simple_ops = 0;
static unsigned logged = 0;
static int ce_level = 0;
static int cleared[3] = {};
static rurp_register_t latch[256] = {};
static std::string boot_order;
static unsigned wdt_resets = 0;
static std::string ready_ack;
static uint16_t supply_mv = 0;

unsigned long millis() { return fake_ms; }
#if defined(RURP_PLATFORM_PY32F071)
// On py32, RURP_MILLIS() is rurp_millis(), not the Arduino millis().
extern "C" uint32_t rurp_millis(void) { return (uint32_t)fake_ms; }
#endif
extern "C" void rurp_watchdog_start() { boot_order += "wdt;"; }
extern "C" void rurp_watchdog_reset() { wdt_resets++; }
extern "C" bool rurp_serial_port_host_gone() { return false; }
extern "C" void rurp_disable_vpp_control(void) {}
extern "C" void rurp_load_config() { boot_order += "config;"; }
extern "C" void rurp_board_setup() { boot_order += "board;"; }
extern "C" uint8_t rurp_get_physical_hardware_revision() { return 0; }
#ifdef HARDWARE_REVISION
extern "C" void rurp_detect_hardware_revision() { boot_order += "detect;"; }
extern "C" uint8_t rurp_get_hardware_revision() { return 0; }
#endif
// The live configuration. rurp_config_commit is the real one, linked from
// src/rurp_config_migrate.cpp.
static rurp_configuration_t live_config = {};
static unsigned saves = 0;
extern "C" rurp_configuration_t* rurp_get_config() { return &live_config; }
extern "C" void rurp_save_config(rurp_configuration_t*) { saves++; }
extern "C" void rurp_set_control_pin(uint8_t pin, uint8_t value) {
    if (pin == CHIP_ENABLE) ce_level = value;
}
extern "C" void rurp_write_to_register(uint8_t reg, rurp_register_t value) {
    latch[reg] = value;
    if (value == 0) {
        if (reg == CONTROL_REGISTER) cleared[0]++;
        if (reg == LEAST_SIGNIFICANT_BYTE) cleared[1]++;
        if (reg == MOST_SIGNIFICANT_BYTE) cleared[2]++;
    }
}
extern "C" void rurp_log_id(uint8_t id, const uint8_t* params, uint8_t count) {
    logged++;
    if (id == MSG_OK_READY) ready_ack.assign((const char*)params, count);
}
extern "C" uint16_t rurp_read_vcc_mv() { return supply_mv; }
extern "C" void rurp_log_id_u8(uint8_t, uint8_t) { logged++; }
extern "C" void rurp_log_id_u16(uint8_t, uint16_t) { logged++; }
extern "C" void rurp_log_id_u24(uint8_t, uint32_t) { logged++; }
extern "C" void rurp_log_id_u32(uint8_t, uint32_t) { logged++; }
extern "C" int rurp_communication_available() { return incoming.empty() ? 0 : 1; }
#if RURP_HAS_HOST_SESSIONS
// The USB session generation; a DTR edge changes it.
static uint32_t usb_session = 1;
extern "C" uint32_t rurp_communication_session(void) { return usb_session; }
extern "C" int rurp_communication_tx_failed(void) { return 0; }
#endif
extern "C" int rurp_communication_read_data(char* buf, size_t capacity) {
    if (incoming.empty()) return 0;
    assert(incoming.size() <= capacity);
    memcpy(buf, incoming.data(), incoming.size());
    int length = static_cast<int>(incoming.size());
    incoming.clear();
    return length;
}
extern "C" bool op_execute_function(void (*fn)(firestarter_handle_t*),
                                      firestarter_handle_t* h) {
    fn(h);
    return h->response_code != RESPONSE_CODE_ERROR;
}
extern "C" void configure_memory(firestarter_handle_t* h) {
    configured++;
    assert(h->protocol != 0 && h->mem_size != 0);
    assert(h->pins != 0 && h->vpp_mv != 0);
}
extern "C" bool eprom_read(firestarter_handle_t*) { reads++; return true; }
extern "C" bool eprom_write(firestarter_handle_t*) { writes++; return true; }
extern "C" bool eprom_erase(firestarter_handle_t*) { writes++; return true; }
extern "C" bool eprom_check_chip_id(firestarter_handle_t*) { return true; }
extern "C" bool op_execute_simple_operation(firestarter_handle_t*) { simple_ops++; return true; }
extern "C" bool hw_read_voltage(firestarter_handle_t*) { return true; }
extern "C" bool hw_get_version(firestarter_handle_t*) { return true; }
extern "C" bool hw_get_config(firestarter_handle_t*) { return true; }
extern "C" bool fw_get_version(firestarter_handle_t*) { return true; }

static void arm() {
    latch[CONTROL_REGISTER] = 0xFF;
    latch[LEAST_SIGNIFICANT_BYTE] = 0xA5;
    latch[MOST_SIGNIFICANT_BYTE] = 0x5A;
    ce_level = 0;
}
static void assert_idle() {
    assert(handle.cmd == CMD_IDLE);
    assert(ce_level == 1);
    assert(latch[CONTROL_REGISTER] == 0);
    assert(latch[LEAST_SIGNIFICANT_BYTE] == 0);
    assert(latch[MOST_SIGNIFICANT_BYTE] == 0);
    for (int n : cleared) assert(n > 0);
}
static void reset() {
    handle = {};
    handle.cmd = CMD_IDLE;
    fake_ms = 100;
    timeout_started_ms = 0;
    incoming.clear();
    reads = configured = writes = simple_ops = logged = 0;
    ce_level = 0;
    memset(latch, 0, sizeof(latch));
    memset(cleared, 0, sizeof(cleared));
}
static void put32(std::string& s, size_t off, uint32_t v) {
    s[off] = (char)(v >> 24);
    s[off + 1] = (char)(v >> 16);
    s[off + 2] = (char)(v >> 8);
    s[off + 3] = (char)v;
}
// A memory-command frame with no address lines; every other field is zero.
static std::string memory_frame(uint8_t cmd, uint32_t mem_size, uint32_t address,
                                uint8_t pins, uint16_t vpp_mv) {
    std::string f(CF_HEADER_SIZE + CF_MEMORY_SIZE, '\0');
    f[CF_OFF_MAGIC] = (char)CF_MAGIC;
    f[CF_OFF_VERSION] = (char)CF_VERSION;
    f[CF_OFF_CMD] = (char)cmd;
    f[CF_OFF_LENGTH] = (char)(CF_MEMORY_SIZE >> 8);
    f[CF_OFF_LENGTH + 1] = (char)(CF_MEMORY_SIZE & 0xFF);
    const size_t p = CF_HEADER_SIZE;
    put32(f, p + CF_MEMORY_OFF_MEM_SIZE, mem_size);
    put32(f, p + CF_MEMORY_OFF_ADDRESS, address);
    f[p + CF_MEMORY_OFF_PROTOCOL] = 7;
    f[p + CF_MEMORY_OFF_PINS] = (char)pins;
    f[p + CF_MEMORY_OFF_VPP_MV] = (char)(vpp_mv >> 8);
    f[p + CF_MEMORY_OFF_VPP_MV + 1] = (char)(vpp_mv & 0xFF);
    for (int i = 0; i < CF_ADDRESS_LINES; i++) {
        f[p + CF_MEMORY_OFF_ADDRESS_LINES + i] = (char)CF_LINE_ABSENT;
    }
    f[p + CF_MEMORY_OFF_RW_LINE] = (char)CF_LINE_ABSENT;
    f[p + CF_MEMORY_OFF_VPP_LINE] = (char)CF_LINE_ABSENT;
    return f;
}
// A stored configuration that every field band accepts.
static rurp_configuration_t good_config() {
    rurp_configuration_t c = {};
    strcpy(c.version, CONFIG_VERSION);
    c.r1 = VALUE_R1;
    c.r2 = VALUE_R2;
    c.hardware_revision = 0xFF;
    c.bandgap_mv = 1100;
    return c;
}
// A CMD_CONFIG frame that sets r1 and the bandgap.
static std::string config_frame(uint32_t r1, uint16_t bandgap_mv) {
    std::string f(CF_HEADER_SIZE + CF_CONFIG_SIZE, '\0');
    f[CF_OFF_MAGIC] = (char)CF_MAGIC;
    f[CF_OFF_VERSION] = (char)CF_VERSION;
    f[CF_OFF_CMD] = (char)CMD_CONFIG;
    f[CF_OFF_LENGTH] = (char)(CF_CONFIG_SIZE >> 8);
    f[CF_OFF_LENGTH + 1] = (char)(CF_CONFIG_SIZE & 0xFF);
    const size_t p = CF_HEADER_SIZE;
    f[p + CF_CONFIG_OFF_PRESENT] = (char)(CF_CONFIG_PRESENT_R1 | CF_CONFIG_PRESENT_BG);
    put32(f, p + CF_CONFIG_OFF_R1, r1);
    f[p + CF_CONFIG_OFF_BG] = (char)(bandgap_mv >> 8);
    f[p + CF_CONFIG_OFF_BG + 1] = (char)(bandgap_mv & 0xFF);
    return f;
}
static void frame(const std::string& bytes) {
    incoming = bytes;
    loop();
}
static const std::string read_cmd = memory_frame(CMD_READ, 65536, 0, 28, 12500);

// The setup ack ends with the measured supply, big-endian, after the version.
static void check_ready_ack_supply() {
    reset();
    supply_mv = 3301;
    ready_ack.clear();
    frame(read_cmd);
    assert(handle.cmd == CMD_READ);
    const size_t ver_len = (uint8_t)ready_ack[3];
    assert(ready_ack.size() == 4 + ver_len + 2);
    assert(ready_ack.compare(4, ver_len, FW_VERSION) == 0);
    assert((uint8_t)ready_ack[4 + ver_len] == 0x0C);
    assert((uint8_t)ready_ack[5 + ver_len] == 0xE5);
    command_done(&handle);
    puts("PASS ready ack reports supply");
}

int main() {
#if defined(RURP_PLATFORM_PY32F071)
    // The host reopens the port while a read runs and sends its next command
    // at once. The read ends with the safe cleanup and the command is read.
    // Only this case runs: the config bands of this platform are different.
    reset();
    frame(read_cmd);
    assert(handle.cmd == CMD_READ && configured == 1);
    arm();
    ++usb_session;
    frame(memory_frame(CMD_WRITE, 65536, 0, 28, 12500));
    assert(reads == 0 && ce_level == 1);
    for (int n : cleared) assert(n > 0);
    assert(handle.cmd == CMD_WRITE && configured == 2);
    // No reopen: the command runs.
    loop();
    assert(writes == 1);
    assert_idle();
    puts("PASS reopen ends command");
    check_ready_ack_supply();
    return 0;
#endif
    check_ready_ack_supply();
    reset();
    boot_order.clear();
    handle.cmd = CMD_READ;
    setup();
    // The shield latches are cleared before the config load can write EEPROM.
    // Detection runs after the load, so the EEPROM revision override is set.
    // The watchdog starts last, after the serial wait in board setup.
#ifdef HARDWARE_REVISION
    assert(boot_order == "board;config;detect;wdt;");
#else
    assert(boot_order == "board;config;wdt;");
#endif
    assert(handle.cmd == CMD_IDLE);
    puts("PASS boot order");

    // Every loop pass resets the watchdog: idle, mid-command and on timeout.
    reset();
    wdt_resets = 0;
    loop();
    assert(wdt_resets == 1);
    frame(read_cmd);
    loop();
    assert(wdt_resets == 3);
    handle.cmd = CMD_READ;
    timeout_started_ms = fake_ms - TIMEOUT_MS;
    loop();
    assert(wdt_resets == 4);
    assert_idle();
    puts("PASS watchdog reset");

    reset();
    arm();
    handle.cmd = CMD_WRITE;
    command_done(&handle);
    assert_idle();
    puts("PASS cleanup");

    reset();
    arm();
    handle.cmd = CMD_READ;
    timeout_started_ms = fake_ms - TIMEOUT_MS;  // started one timeout ago; abort before dispatch
    loop();
    assert_idle();
    assert(reads == 0);
    puts("PASS timeout");

    reset();
    frame(read_cmd);
    assert(handle.cmd == CMD_READ && configured == 1);
    arm();
    loop();
    assert(reads == 1);
    assert_idle();
    puts("PASS completion");

    reset();
    timeout_started_ms = fake_ms;  // unexpired timer carried over from prior command
    arm();
    frame(memory_frame(CMD_WRITE, 65536, 0xFFFFFF00UL, 28, 12500));  // -256 as u32
    assert_idle();
    loop();
    assert(configured == 0 && writes == 0);
    puts("PASS address-range rejection");

    reset();
    frame(read_cmd);
    assert(configured == 1);
    command_done(&handle);
    arm();
    frame(memory_frame(CMD_WRITE, 65536, 0, 0, 0));  // no pin-count, no vpp_mv
    assert_idle();
    assert(configured == 1 && writes == 0);
    puts("PASS required-fields rejection");

    reset();
    arm();
    std::string bad_bus = memory_frame(CMD_WRITE, 65536, 0, 28, 12500);
    bad_bus[CF_HEADER_SIZE + CF_MEMORY_OFF_ADDRESS_LINES] = (char)CF_BUS_LINES;  // off the bus
    frame(bad_bus);
    assert_idle();
    assert(configured == 0 && writes == 0);
    puts("PASS malformed bus rejection");

    // r1 390000 decodes, but the field band refuses it: the live configuration
    // must not change and nothing is saved.
    reset();
    live_config = good_config();
    const rurp_configuration_t before = live_config;
    saves = 0;
    frame(config_frame(390000, 1050));
    assert(memcmp(&live_config, &before, sizeof(before)) == 0);
    assert(saves == 0);
    puts("PASS out-of-band config refused");

    reset();
    live_config = good_config();
    saves = 0;
    frame(config_frame(300000, 1050));
    assert(live_config.r1 == 300000);
    assert(live_config.bandgap_mv == 1050);
    assert(live_config.r2 == VALUE_R2);
    assert(saves == 1);
    puts("PASS in-band config applied");

    reset();
    frame(memory_frame(CMD_RAM_TEST, 32768, 0, 28, 5000));
    assert(handle.cmd == CMD_RAM_TEST && configured == 1);
    arm();
    loop();
    assert(simple_ops == 1);
    assert_idle();
    puts("PASS ram-test dispatch");
    return 0;
}
"""

# AVR builds define HARDWARE_REVISION; the py32 build does not. The py32
# build sets RURP_HAS_HOST_SESSIONS.
@pytest.mark.parametrize("defines", [[], ["-DHARDWARE_REVISION"],
                                     ["-DRURP_PLATFORM_PY32F071", "-DRURP_HAS_HOST_SESSIONS=1"]],
                         ids=["no-hw-revision", "hw-revision", "py32"])
def test_command_lifecycle_and_safe_cleanup(tmp_path: Path, defines: list[str]) -> None:
    defines = [*defines, "-DRURP_HAS_VPP_DAC=0"]
    (tmp_path / "Arduino.h").write_text(FAKE_ARDUINO_H)
    main = tmp_path / "driver.cpp"
    main.write_text(DRIVER)
    includes = [
        "-I", str(tmp_path), "-I", str(REPO_ROOT),
        "-I", str(INCLUDE),
    ]
    decoder_obj = tmp_path / "command_decoder.o"
    migrate_obj = tmp_path / "rurp_config_migrate.o"
    exe = tmp_path / "driver"
    compile_ok([host_cc(), "-std=c11", "-c", *defines, *includes,
                str(REPO_ROOT / "src/command_decoder.c"), "-o", str(decoder_obj)],
               cwd=REPO_ROOT, allow_warnings=True)
    compile_ok([host_cxx(), "-std=c++17", "-c", *defines, *includes,
                str(REPO_ROOT / "src/rurp_config_migrate.cpp"), "-o", str(migrate_obj)],
               cwd=REPO_ROOT, allow_warnings=True)
    compile_ok([host_cxx(), "-std=c++17", *defines, *includes, str(main),
                str(decoder_obj), str(migrate_obj), "-o", str(exe)], cwd=REPO_ROOT,
               allow_warnings=True)
    result = run_binary(exe, cwd=REPO_ROOT)
    assert result.returncode == 0, (
        f"dispatcher integration test failed:\n{result.stdout}\n{result.stderr}"
    )
    if "-DRURP_PLATFORM_PY32F071" in defines:
        assert result.stdout.splitlines() == [
            "PASS reopen ends command", "PASS ready ack reports supply",
        ]
        return
    assert set(result.stdout.splitlines()) == {
        "PASS ready ack reports supply",
        "PASS boot order",
        "PASS watchdog reset",
        "PASS cleanup",
        "PASS timeout",
        "PASS completion",
        "PASS address-range rejection",
        "PASS required-fields rejection",
        "PASS malformed bus rejection",
        "PASS out-of-band config refused",
        "PASS in-band config applied",
        "PASS ram-test dispatch",
    }
