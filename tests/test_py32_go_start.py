"""The PY32F071 start after the ROM loader GO command resets the chip once."""
from ._host_build import INCLUDE, compile_ok, host_cc, run_binary

DRIVER = r"""
#include <stdio.h>
#include "boards/py32f071_go_start.h"
int main(void) {
    static const struct { uint32_t mem_mode; bool boot0_high; } cases[] = {
        {0U, false}, {0U, true}, {1U, false}, {1U, true}, {3U, false}, {3U, true},
    };
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i)
        printf("%u %d %d\n", (unsigned)cases[i].mem_mode, cases[i].boot0_high,
               py32_go_start_needs_reset(cases[i].mem_mode, cases[i].boot0_high));
    return 0;
}
"""


def test_reset_only_after_go_with_boot0_low(tmp_path):
    src = tmp_path / "driver.c"
    src.write_text(DRIVER)
    exe = tmp_path / "driver"
    compile_ok([host_cc(), "-std=c11", "-Wall", "-Wextra", "-Werror", f"-I{INCLUDE}", src, "-o", exe])
    result = run_binary(exe)
    assert result.returncode == 0, result.stderr
    # mem_mode 0: main flash at 0 (cold start, IWDG or ROM-touch reset): no reset.
    # BOOT0 high: a reset would boot the ROM loader: no reset.
    assert result.stdout.splitlines() == [
        "0 0 0",
        "0 1 0",
        "1 0 1",
        "1 1 0",
        "3 0 1",
        "3 1 0",
    ]
