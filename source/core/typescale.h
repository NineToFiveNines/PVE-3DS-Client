// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z




#ifndef PV_TYPESCALE_H
#define PV_TYPESCALE_H

#include <stdbool.h>

#define TS_MIN    14.f
#define TS_BODY   16.f
#define TS_TITLE  20.f
#define TS_LARGE  2.f

enum { TS_FAM_BODY = 0, TS_FAM_TITLE = 1 };
#define TS_TIERS 3
extern const float TS_TIER_PX[2][TS_TIERS];



float ts_px(int fam, float px, float offset);


float ts_down(int fam, float px);

int   ts_tier(int fam, float px);

#endif
