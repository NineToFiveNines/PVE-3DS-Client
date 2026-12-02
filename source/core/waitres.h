// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z



#ifndef PV_WAITRES_H
#define PV_WAITRES_H

#include <stdbool.h>
#include <stdint.h>

#define PV_WAIT_TIMEOUT ((int32_t)0x09401BFE)

static inline bool pv_wait_signalled(int32_t rc) { return rc == 0; }

#endif
