"""
Project Name: Firestarter
Copyright (c) 2026 Henrik Olsson
Permission is hereby granted under MIT license.

Compiles platform/py32f071/src/py32f071_vpp_dac.cpp on the host against a fake
HAL and a fake rail, and runs the seam through it. No ARM toolchain needed.
"""

import subprocess

from ._host_build import INCLUDE, REPO_ROOT, host_cxx, run_compiler

FAKE_ARDUINO = r"""#pragma once
#include <stdint.h>
#include <stddef.h>
typedef int HAL_StatusTypeDef;
#define HAL_OK 0
typedef struct { uint32_t DHR12R1; } DAC_TypeDef;
typedef struct { DAC_TypeDef *Instance; } DAC_HandleTypeDef;
typedef struct { uint32_t DAC_Trigger; uint32_t DAC_OutputBuffer; } DAC_ChannelConfTypeDef;
typedef struct { uint32_t Pin, Mode, Pull, Speed; } GPIO_InitTypeDef;
typedef struct { int d; } GPIO_TypeDef;
extern GPIO_TypeDef GPIOA_obj;
#define GPIOA (&GPIOA_obj)
#define GPIO_PIN_4 0x10
#define GPIO_MODE_ANALOG 3
#define GPIO_NOPULL 0
#define DAC_CHANNEL_1 0
#define DAC_ALIGN_12B_R 0
#define DAC_TRIGGER_NONE 0
#define DAC_OUTPUTBUFFER_ENABLE 0
extern DAC_TypeDef DAC_obj;
#define DAC1 (&DAC_obj)
#define __HAL_RCC_DAC1_CLK_ENABLE() ((void)0)
#define RURP_PY32F071_VPP_DAC_PORT GPIOA
#define RURP_PY32F071_VPP_DAC_PIN GPIO_PIN_4
void HAL_GPIO_Init(GPIO_TypeDef *, GPIO_InitTypeDef *);
HAL_StatusTypeDef HAL_DAC_Init(DAC_HandleTypeDef *);
HAL_StatusTypeDef HAL_DAC_ConfigChannel(DAC_HandleTypeDef *, DAC_ChannelConfTypeDef *, uint32_t);
HAL_StatusTypeDef HAL_DAC_SetValue(DAC_HandleTypeDef *, uint32_t, uint32_t, uint32_t);
HAL_StatusTypeDef HAL_DAC_Start(DAC_HandleTypeDef *, uint32_t);
unsigned long millis();
void delay(unsigned long ms);
"""

DRIVER = r"""
#include <stdio.h>
#include <stdlib.h>
#include "Arduino.h"
#include "rurp_vpp.h"
#include "py32f071_vpp_dac.h"

GPIO_TypeDef GPIOA_obj;
DAC_TypeDef DAC_obj;
static uint32_t dhr, now_ms_v, ctrl;
static int started, fail_start, rail_fail, order_ok = 1;

void HAL_GPIO_Init(GPIO_TypeDef *, GPIO_InitTypeDef *) {}
HAL_StatusTypeDef HAL_DAC_Init(DAC_HandleTypeDef *) { return 0; }
HAL_StatusTypeDef HAL_DAC_ConfigChannel(DAC_HandleTypeDef *, DAC_ChannelConfTypeDef *, uint32_t) { return 0; }
HAL_StatusTypeDef HAL_DAC_SetValue(DAC_HandleTypeDef *, uint32_t, uint32_t, uint32_t v) {
    if (!started && v != 4095) order_ok = 0;  // preload must be the safe code
    dhr = v;
    DAC_obj.DHR12R1 = v;
    return 0;
}
HAL_StatusTypeDef HAL_DAC_Start(DAC_HandleTypeDef *, uint32_t) { started = 1; return fail_start; }
unsigned long millis() { return now_ms_v; }
void delay(unsigned long ms) { now_ms_v += ms; }

extern "C" {
void rurp_write_to_register(uint8_t, uint32_t d) { ctrl = d; }
uint32_t rurp_read_from_register(uint8_t) { return ctrl; }
int py32_read_vpp_mv_checked(uint16_t *mv) {
    if (rail_fail) return 1;
    int v = 0;
    if (ctrl & 0x80) { v = 28000 - 5 * (int)dhr; if (v < 3000) v = 3000; }
    *mv = (uint16_t)v;
    return 0;
}
}

int main(int, char **argv) {
    int scenario = atoi(argv[1]);
    fail_start = scenario == 1;
    rail_fail = scenario == 2;
    int before = (int)rurp_vpp_control_mode();
    int init = py32_vpp_dac_init();
    int mode = (int)rurp_vpp_control_mode();
    int bad_code = py32_vpp_dac_write(4096);
    int r = (int)rurp_set_vpp_target_mv(12500, 100, 2000);
    rurp_disable_vpp_control();
    printf("before=%d init=%d mode=%d bad=%d r=%d order=%d dhr=%u ctrl=%u\n", before, init, mode, bad_code,
           r, order_ok, (unsigned)dhr, (unsigned)ctrl);
    return 0;
}
"""


def run(tmp_path, scenario):
    (tmp_path / "Arduino.h").write_text(FAKE_ARDUINO)
    (tmp_path / "boards").mkdir()
    (tmp_path / "boards" / "py32f071_rurp_shield.h").write_text("#pragma once\n")
    (tmp_path / "d.cpp").write_text(DRIVER)
    exe = tmp_path / "d"
    res = run_compiler(
        [
            host_cxx(), "-std=gnu++17", "-Wall", "-Wextra", "-DRURP_HAS_VPP_DAC=1",
            "-I", str(tmp_path), "-I", str(REPO_ROOT / "platform" / "py32f071" / "include"),
            "-I", str(INCLUDE), str(tmp_path / "d.cpp"),
            str(REPO_ROOT / "platform" / "py32f071" / "src" / "py32f071_vpp_dac.cpp"),
            "-x", "c", str(REPO_ROOT / "src" / "rurp_vpp_regulator.c"), "-o", str(exe),
        ]
    )
    assert res.returncode == 0, res.stderr
    out = subprocess.run([str(exe), str(scenario)], capture_output=True, text=True).stdout
    return dict(kv.split("=") for kv in out.split())


def test_init_preloads_safe_code_and_regulates(tmp_path):
    r = run(tmp_path, 0)
    assert r["before"] == "0" and r["init"] == "0" and r["mode"] == "1"
    assert r["order"] == "1" and r["bad"] == "1"
    assert r["r"] == "0"
    assert r["dhr"] == "4095" and r["ctrl"] == "0"


def test_failed_start_leaves_manual_and_refuses(tmp_path):
    r = run(tmp_path, 1)
    assert r["init"] != "0" and r["mode"] == "0" and r["r"] == "1"


def test_adc_failure_is_an_error_and_ends_safe(tmp_path):
    r = run(tmp_path, 2)
    assert r["r"] == "4"
    assert r["dhr"] == "4095" and r["ctrl"] == "0"
