cmake_minimum_required(VERSION 3.20)

set(
    CMAKE_TOOLCHAIN_FILE
    "${CMAKE_CURRENT_LIST_DIR}/cmake/arm-none-eabi.cmake"
    CACHE FILEPATH ""
)

project(firestarter_py32f071 C CXX ASM)

include(FetchContent)

FetchContent_Declare(
    py32f071_sdk
    GIT_REPOSITORY https://github.com/OpenPuya/PY32F071_Firmware.git
    GIT_TAG 0ed2f4b4d3391eccfd4491006a30295fd78e32c2
    GIT_SHALLOW FALSE
)

FetchContent_GetProperties(py32f071_sdk)
if(NOT py32f071_sdk_POPULATED)
    FetchContent_Populate(py32f071_sdk)
endif()

# Host release assets must be named firestarter_<board>.hex using the
# RURP_BOARD_NAME reported by firmware.
set(RURP_BOARD "py32f071" CACHE STRING "PY32F071 board: py32f071 or micropetal_uno")
set(RURP_BOARDS py32f071 micropetal_uno)
set_property(CACHE RURP_BOARD PROPERTY STRINGS ${RURP_BOARDS})
if(NOT RURP_BOARD IN_LIST RURP_BOARDS)
    message(FATAL_ERROR "Unknown RURP_BOARD: ${RURP_BOARD}")
endif()
set(RURP_PROVISIONAL_py32f071 1)
set(RURP_PROVISIONAL_micropetal_uno 1)
# 1 when the board reads the shield revision on an ADC input. The pin map must
# then set RURP_PY32F071_HAS_REVISION_ADC 1; the board header checks this.
set(RURP_HARDWARE_REVISION_py32f071 0)
set(RURP_HARDWARE_REVISION_micropetal_uno 1)
option(RURP_MICROPETAL_ROM_TOUCH "Experimental 1200-baud touch into factory ROM USB loader" OFF)
if(RURP_MICROPETAL_ROM_TOUCH AND NOT RURP_BOARD STREQUAL "micropetal_uno")
    message(FATAL_ERROR "ROM touch requires MicroPetal")
endif()
option(RURP_MICROPETAL_FULL "Enable all implemented MicroPetal socket operations (experimental)" OFF)
option(RURP_DEV_TOOLS "Include development diagnostics" OFF)
# Closed-loop VPP regulation through a DAC on PA4. Needs the one-resistor shield
# modification (issue #194). Off by default: no released image enables it.
option(RURP_MICROPETAL_VPP_DAC "Experimental DAC-controlled VPP on a modified MicroPetal shield" OFF)
if(RURP_MICROPETAL_VPP_DAC)
    if(NOT RURP_BOARD STREQUAL "micropetal_uno" OR NOT RURP_MICROPETAL_FULL)
        message(FATAL_ERROR
            "RURP_MICROPETAL_VPP_DAC=ON requires RURP_BOARD=micropetal_uno "
            "and RURP_MICROPETAL_FULL=ON")
    endif()
    set(RURP_VPP_DAC_VALUE 1)
else()
    set(RURP_VPP_DAC_VALUE 0)
endif()
# Optional version for an untagged local build: -DRURP_BUILD_VERSION=<text>.
# -D writes the cache. Copy the value, then remove the cache entry, so that
# a later configure of this build directory does not use an old value.
set(RURP_LOCAL_BUILD_VERSION "${RURP_BUILD_VERSION}")
# An earlier revision of this file kept the value as a cache option with this
# help text. Do not use such an old value.
get_property(RURP_BUILD_VERSION_HELP CACHE RURP_BUILD_VERSION PROPERTY HELPSTRING)
if(RURP_BUILD_VERSION_HELP STREQUAL "Version for an untagged local build")
    message(WARNING
        "Ignored RURP_BUILD_VERSION from an old CMake cache. "
        "Give -DRURP_BUILD_VERSION=<text> again to label this build.")
    set(RURP_LOCAL_BUILD_VERSION "")
endif()
unset(RURP_BUILD_VERSION CACHE)
if(RURP_MICROPETAL_FULL)
    if(NOT RURP_BOARD STREQUAL "micropetal_uno")
        message(FATAL_ERROR "Full operation mode requires MicroPetal")
    endif()
    set(RURP_PROVISIONAL_micropetal_uno 0)
endif()
# A provisional build blocks all register writes, so the dev commands would
# report values that the shield never received.
if(RURP_DEV_TOOLS AND NOT RURP_MICROPETAL_FULL)
    message(FATAL_ERROR
        "RURP_DEV_TOOLS=ON requires RURP_MICROPETAL_FULL=ON "
        "(and RURP_BOARD=micropetal_uno)")
endif()
set(TARGET_NAME firestarter_${RURP_BOARD}.elf)
set(REPOSITORY_ROOT "${CMAKE_CURRENT_LIST_DIR}/../..")
set(PY32_SDK_ROOT "${py32f071_sdk_SOURCE_DIR}")
set(LINKER_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/linker/PY32F071xB_FLASH.ld")

# PY32_EXCLUDED: src/boards/uno_rurp_shield.cpp -- AVR board impl, no ARM analogue
# PY32_EXCLUDED: src/boards/leonardo_rurp_shield.cpp -- AVR board impl, no ARM analogue
# PY32_EXCLUDED: src/boards/rurp_common.cpp -- AVR-specific common
# PY32_EXCLUDED: src/boards/rurp_config_storage_eeprom.cpp -- AVR EEPROM backend, no ARM analogue
# PY32_EXCLUDED: src/boards/rurp_revision_adc.cpp -- AVR analog-pin reader; py32f071_rurp_shield.cpp has the ARM one
# PY32_EXCLUDED: src/boards/rurp_serial_port_arduino.cpp -- Arduino Serial backend; ARM uses src/serial_port.cpp
set(FIRESTARTER_COMMON_SOURCES
    "${REPOSITORY_ROOT}/src/firestarter.cpp"
    "${REPOSITORY_ROOT}/src/eprom_operations.cpp"
    "${REPOSITORY_ROOT}/src/hardware_operations.cpp"
    "${REPOSITORY_ROOT}/src/operation_utils.cpp"
    "${REPOSITORY_ROOT}/src/command_decoder.c"
    "${REPOSITORY_ROOT}/src/boards/rurp_serial_utils.cpp"
    "${REPOSITORY_ROOT}/src/rurp_vpp_regulator.c"
    "${REPOSITORY_ROOT}/src/rurp_config_utils.cpp"
    "${REPOSITORY_ROOT}/src/rurp_config_migrate.cpp"
    "${REPOSITORY_ROOT}/src/rurp_voltage_math.c"
    "${REPOSITORY_ROOT}/src/proms/memory.cpp"
    "${REPOSITORY_ROOT}/src/proms/eprom.cpp"
    "${REPOSITORY_ROOT}/src/proms/eprom_params.cpp"
    "${REPOSITORY_ROOT}/src/proms/eeprom_28c.cpp"
    "${REPOSITORY_ROOT}/src/proms/flash_nor_unlock.cpp"
    "${REPOSITORY_ROOT}/src/proms/flash_5v_page.cpp"
    "${REPOSITORY_ROOT}/src/proms/flash_intel.cpp"
    "${REPOSITORY_ROOT}/src/proms/flash_utils.cpp"
    "${REPOSITORY_ROOT}/src/proms/sram.cpp"
    "${REPOSITORY_ROOT}/src/proms/march.cpp"
    "${REPOSITORY_ROOT}/src/proms/not_implemented.cpp"
)

# Exactly one implementation of the VPP seam is linked.
if(RURP_MICROPETAL_VPP_DAC)
    list(APPEND FIRESTARTER_COMMON_SOURCES "${CMAKE_CURRENT_LIST_DIR}/src/py32f071_vpp_dac.cpp")
else()
    list(APPEND FIRESTARTER_COMMON_SOURCES "${REPOSITORY_ROOT}/src/rurp_vpp.cpp")
endif()

if(RURP_DEV_TOOLS)
    list(APPEND FIRESTARTER_COMMON_SOURCES "${REPOSITORY_ROOT}/src/dev_tools.cpp")
endif()

set(PY32_PLATFORM_SOURCES
    startup/startup_py32f071.s
    src/main.cpp
    src/rom_boot.cpp
    src/serial_port.cpp
    src/timing.cpp
    src/usb_cdc.c
    src/py32f071_rurp_shield.cpp
    src/config_storage_flash.cpp
    src/config_storage_dualslot.cpp
)

set(PY32_SDK_SOURCES
    "${PY32_SDK_ROOT}/Templates/PY32F071xx_Templates/Src/system_py32f071.c"
    "${PY32_SDK_ROOT}/Drivers/PY32F071_HAL_Driver/Src/py32f071_hal.c"
    "${PY32_SDK_ROOT}/Drivers/PY32F071_HAL_Driver/Src/py32f071_hal_rcc.c"
    "${PY32_SDK_ROOT}/Drivers/PY32F071_HAL_Driver/Src/py32f071_hal_rcc_ex.c"
    "${PY32_SDK_ROOT}/Drivers/PY32F071_HAL_Driver/Src/py32f071_hal_gpio.c"
    "${PY32_SDK_ROOT}/Drivers/PY32F071_HAL_Driver/Src/py32f071_hal_cortex.c"
    "${PY32_SDK_ROOT}/Drivers/PY32F071_HAL_Driver/Src/py32f071_hal_pwr.c"
    "${PY32_SDK_ROOT}/Drivers/PY32F071_HAL_Driver/Src/py32f071_hal_dma.c"
    "${PY32_SDK_ROOT}/Drivers/PY32F071_HAL_Driver/Src/py32f071_hal_adc.c"
    "${PY32_SDK_ROOT}/Drivers/PY32F071_HAL_Driver/Src/py32f071_hal_adc_ex.c"
    "${PY32_SDK_ROOT}/Drivers/PY32F071_HAL_Driver/Src/py32f071_hal_tim.c"
    "${PY32_SDK_ROOT}/Drivers/PY32F071_HAL_Driver/Src/py32f071_hal_flash.c"
    "${PY32_SDK_ROOT}/Drivers/PY32F071_HAL_Driver/Src/py32f071_hal_iwdg.c"
    $<$<BOOL:${RURP_MICROPETAL_VPP_DAC}>:${PY32_SDK_ROOT}/Drivers/PY32F071_HAL_Driver/Src/py32f071_hal_dac.c>
    "${PY32_SDK_ROOT}/Middlewares/Third_Party/CherryUSB/core/usbd_core.c"
    "${PY32_SDK_ROOT}/Middlewares/Third_Party/CherryUSB/class/cdc/usbd_cdc.c"
    "${PY32_SDK_ROOT}/Middlewares/Third_Party/CherryUSB/port/usb_dc_py32.c"
)

add_executable(
    ${TARGET_NAME}
    ${FIRESTARTER_COMMON_SOURCES}
    ${PY32_PLATFORM_SOURCES}
    ${PY32_SDK_SOURCES}
)

target_include_directories(
    ${TARGET_NAME}
    PRIVATE
        "${CMAKE_CURRENT_LIST_DIR}/include"
        "${REPOSITORY_ROOT}/include"
        "${PY32_SDK_ROOT}/Drivers/PY32F071_HAL_Driver/Inc"
        "${PY32_SDK_ROOT}/Drivers/PY32F071_HAL_Driver/Inc/Legacy"
        "${PY32_SDK_ROOT}/Drivers/CMSIS/Device/PY32F071/Include"
        "${PY32_SDK_ROOT}/Drivers/CMSIS/Include"
        "${PY32_SDK_ROOT}/Middlewares/Third_Party/CherryUSB/port"
        "${PY32_SDK_ROOT}/Middlewares/Third_Party/CherryUSB/core"
        "${PY32_SDK_ROOT}/Middlewares/Third_Party/CherryUSB/common"
        "${PY32_SDK_ROOT}/Middlewares/Third_Party/CherryUSB/class/cdc"
)

# Development diagnostics are opt-in through RURP_DEV_TOOLS below.
# The pin-map guard requires an explicitly configured board to avoid silently
# compiling provisional GPIO mappings. The VPP DAC capability is
# off unless RURP_MICROPETAL_VPP_DAC=ON (bench builds on a modified shield).
target_compile_definitions(
    ${TARGET_NAME}
    PRIVATE
        USE_HAL_DRIVER
        PY32F071xB
        RURP_PLATFORM_PY32F071=1
        RURP_BOARD_NAME="${RURP_BOARD}"
        MONITOR_SPEED=250000
        # Keep bring-up RAM small until socket operations are validated.
        DATA_BUFFER_SIZE=512
        RURP_PY32_PINMAP_HEADER="boards/${RURP_BOARD}_pinmap.h"
        RURP_PY32F071_PINMAP_CONFIGURED=1
        # Shared handlers do not include the board header. Apply the refusal
        # to every translation unit, not only the hardware backend.
        RURP_PINMAP_PROVISIONAL=${RURP_PROVISIONAL_${RURP_BOARD}}
        RURP_HAS_VPP_DAC=${RURP_VPP_DAC_VALUE}
        # USB CDC starts a new host session on each port open (rurp_shield.h).
        RURP_HAS_HOST_SESSIONS=1
)

if(RURP_HARDWARE_REVISION_${RURP_BOARD})
    target_compile_definitions(${TARGET_NAME} PRIVATE HARDWARE_REVISION=1)
endif()

if(RURP_DEV_TOOLS)
    target_compile_definitions(${TARGET_NAME} PRIVATE DEV_TOOLS=1)
endif()
if(RURP_LOCAL_BUILD_VERSION)
    message(STATUS "Local build version: ${RURP_LOCAL_BUILD_VERSION}")
    target_compile_definitions(${TARGET_NAME} PRIVATE VERSION="${RURP_LOCAL_BUILD_VERSION}")
endif()


if(RURP_MICROPETAL_ROM_TOUCH)
    target_compile_definitions(${TARGET_NAME} PRIVATE RURP_MICROPETAL_ROM_TOUCH=1)
endif()

target_compile_features(${TARGET_NAME} PRIVATE c_std_11 cxx_std_17)

target_compile_options(
    ${TARGET_NAME}
    PRIVATE
        -mcpu=cortex-m0plus
        -mthumb
        -ffunction-sections
        -fdata-sections
        -fno-common
        -Wall
        -Wextra
        -Os
        $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>
        $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>
)

target_link_options(
    ${TARGET_NAME}
    PRIVATE
        -mcpu=cortex-m0plus
        -mthumb
        "-T${LINKER_SCRIPT}"
        -nostartfiles
        --specs=nano.specs
        --specs=nosys.specs
        -Wl,--gc-sections
        "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/firestarter_${RURP_BOARD}.map,--cref"
)

target_link_libraries(${TARGET_NAME} PRIVATE m)

set_target_properties(
    ${TARGET_NAME}
    PROPERTIES
        LINK_DEPENDS "${LINKER_SCRIPT}"
)

set(BIN_FILE "${CMAKE_CURRENT_BINARY_DIR}/firestarter_${RURP_BOARD}.bin")
set(HEX_FILE "${CMAKE_CURRENT_BINARY_DIR}/firestarter_${RURP_BOARD}.hex")

add_custom_command(
    TARGET ${TARGET_NAME}
    POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${TARGET_NAME}> "${BIN_FILE}"
    COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:${TARGET_NAME}> "${HEX_FILE}"
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${TARGET_NAME}>
    BYPRODUCTS
        "${BIN_FILE}"
        "${HEX_FILE}"
    VERBATIM
)
