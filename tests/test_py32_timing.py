"""Compile platform/py32f071/src/timing.cpp on the host against a fake HAL.

The fake TIM3 counter is 16 bits wide. Each counter read moves it by a fixed
number of timer ticks, so a test can give slow polls or late polls.
"""
import subprocess

import pytest

from ._host_build import REPO_ROOT, host_cxx, run_compiler

FAKE_BOARD = r"""
#pragma once
#include <stdint.h>
#define HAL_OK 0
#define TIM3 ((void *)3)
#define TIM_COUNTERMODE_UP 0U
#define TIM_CLOCKDIVISION_DIV1 0U
#define TIM_AUTORELOAD_PRELOAD_DISABLE 0U
struct TIM_Base_InitTypeDef {
    uint32_t Prescaler, CounterMode, Period, ClockDivision, RepetitionCounter, AutoReloadPreload;
};
struct TIM_HandleTypeDef { void *Instance; TIM_Base_InitTypeDef Init; };
extern uint32_t fake_pclk, fake_prescaler, fake_period;
uint32_t fake_counter_read(void);
#define __HAL_RCC_TIM3_CLK_ENABLE() ((void)0)
#define __HAL_TIM_GET_COUNTER(h) fake_counter_read()
inline uint32_t HAL_RCC_GetPCLK1Freq(void) { return fake_pclk; }
inline int HAL_TIM_Base_Init(TIM_HandleTypeDef *h) {
    fake_prescaler = h->Init.Prescaler;
    fake_period = h->Init.Period;
    return HAL_OK;
}
inline int HAL_TIM_Base_Start(TIM_HandleTypeDef *) { return HAL_OK; }
inline uint32_t HAL_GetTick(void) { return 0U; }
inline void HAL_Delay(uint32_t) {}
inline void HAL_IncTick(void) {}
inline uint32_t __get_PRIMASK(void) { return 0U; }
inline void __disable_irq(void) {}
inline void __enable_irq(void) {}
struct FakeScb { uint32_t ICSR; };
struct FakeSysTick { uint32_t VAL, LOAD; };
extern FakeScb fake_scb;
extern FakeSysTick fake_systick;
#define SCB (&fake_scb)
#define SysTick (&fake_systick)
#define SCB_ICSR_PENDSTSET_Msk (1UL << 26)
"""

DRIVER = r"""
#include <cstdio>
#include <cstdlib>
#include "boards/py32f071_rurp_shield.h"

uint32_t fake_pclk, fake_prescaler, fake_period;
FakeScb fake_scb;
FakeSysTick fake_systick;

/* The absolute tick count. A read gives its low 16 bits, then moves it by
 * the step. */
static unsigned long long ticks = 12345;
static unsigned long long step = 1;
static unsigned long long first_read = 0, last_read = 0;
static unsigned long reads = 0;

uint32_t fake_counter_read(void) {
    if (reads == 0) {
        first_read = ticks;
    }
    last_read = ticks;
    reads++;
    const uint32_t value = (uint32_t)(ticks & 0xFFFFU);
    ticks += step;
    return value;
}

extern "C" void rurp_timing_init(void);
extern "C" void rurp_delay_us(uint32_t microseconds);

int main(int, char **argv) {
    fake_pclk = (uint32_t)strtoul(argv[1], nullptr, 10);
    step = strtoull(argv[2], nullptr, 10);
    const uint32_t us = (uint32_t)strtoul(argv[3], nullptr, 10);
    rurp_timing_init();
    rurp_delay_us(us);
    printf("prescaler=%u period=%u reads=%lu waited=%llu\n", (unsigned)fake_prescaler,
           (unsigned)fake_period, reads, reads ? last_read - first_read : 0ULL);
    return 0;
}
"""


@pytest.fixture(scope="module")
def delay_exe(tmp_path_factory):
    tmp = tmp_path_factory.mktemp("py32_timing")
    (tmp / "boards").mkdir()
    (tmp / "boards" / "py32f071_rurp_shield.h").write_text(FAKE_BOARD)
    (tmp / "driver.cpp").write_text(DRIVER)
    exe = tmp / "delay"
    res = run_compiler(
        [
            host_cxx(), "-std=gnu++17", "-Wall", "-Wextra", "-I", str(tmp),
            str(tmp / "driver.cpp"), str(REPO_ROOT / "platform" / "py32f071" / "src" / "timing.cpp"),
            "-o", str(exe),
        ]
    )
    assert res.returncode == 0, res.stderr
    return exe


def delay(exe, pclk_hz, step, us):
    out = subprocess.run([str(exe), str(pclk_hz), str(step), str(us)], capture_output=True, text=True,
                         timeout=30, check=True).stdout
    return {k: int(v) for k, v in (kv.split("=") for kv in out.split())}


def test_the_timer_counts_at_the_timer_clock(delay_exe):
    r = delay(delay_exe, 48_000_000, 1, 1)
    assert r["prescaler"] == 0
    assert r["period"] == 0xFFFF


@pytest.mark.parametrize("pclk_hz", [48_000_000, 72_000_000])
def test_one_microsecond_is_one_microsecond_of_ticks(delay_exe, pclk_hz):
    per_us = pclk_hz // 1_000_000
    for step in (1, 5):
        r = delay(delay_exe, pclk_hz, step, 1)
        assert per_us <= r["waited"] < per_us + step


@pytest.mark.parametrize("pclk_hz", [48_000_000, 72_000_000])
def test_a_long_wait_crosses_counter_wraps(delay_exe, pclk_hz):
    per_us = pclk_hz // 1_000_000
    chunks = -(-5000 // (0x8000 // per_us))
    r = delay(delay_exe, pclk_hz, 7, 5000)
    # Each part can end up to one step late, and the next part starts one
    # step later.
    assert 5000 * per_us <= r["waited"] <= 5000 * per_us + chunks * 2 * 7


def test_a_late_poll_does_not_add_a_counter_period(delay_exe):
    # Each poll is 30000 ticks late, as after a long interrupt. A part of the
    # wait that used the whole 16-bit range would read past the wrap and wait
    # at least 65536 ticks more, or never end.
    per_us = 48
    chunks = -(-5000 // (0x8000 // per_us))
    r = delay(delay_exe, 48_000_000, 30_000, 5000)
    assert 5000 * per_us <= r["waited"] <= 5000 * per_us + chunks * 2 * 30_000


def test_no_wait_for_zero(delay_exe):
    assert delay(delay_exe, 48_000_000, 1, 0)["reads"] == 0
