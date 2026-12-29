/*
 * Project Name: Firestarter
 * Copyright (c) 2024 Henrik Olsson
 *
 * Permission is hereby granted under MIT license.
 */

#ifndef DS_DROP_PATH_H
#define DS_DROP_PATH_H

#include <stdint.h>

/* The shield drop-path ceiling: the highest VPP that the drop divider (Q0
 * VPE_TO_VPP) gives, 17.38 V. The boost converter cannot make more on that
 * path. The source is `drop_path_max_mv` in the `[vpp]` table of
 * tools/protocol/protocols.toml in the meta repository. The datasheet socket
 * takes no value from the firmware; test_hv_route_ceiling checks that this
 * value equals the firmware route-selection limit. */
constexpr uint16_t kDropDividerMaxVppMv = 17380;

#endif
