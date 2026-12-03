#ifndef PY32F071_VPP_DAC_H
#define PY32F071_VPP_DAC_H

/* PA4 / DAC channel 1 driver for the closed-loop VPP regulator (issue #194).
 * Compiled only when RURP_MICROPETAL_VPP_DAC=ON. */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Lower DAC code raises the rail; this code is the safe idle level. */
#define PY32_VPP_DAC_SAFE_CODE 4095U

/* Preloads the safe code, then enables the output. 0 = ok. Any HAL failure
 * returns non-zero and leaves the driver refusing writes. */
int py32_vpp_dac_init(void);

/* 12-bit write. 0 = ok. Refuses (non-zero) before a successful init, for a
 * code above 4095, or when the HAL rejects or reads back a different value. */
int py32_vpp_dac_write(uint16_t code);

/* Checked rail read in mV (py32f071_rurp_shield.cpp). 0 = ok. A failed
 * conversion is an error, never a low reading. */
int py32_read_vpp_mv_checked(uint16_t *out_mv);

#ifdef __cplusplus
}
#endif

#endif
