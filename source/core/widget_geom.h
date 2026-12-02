// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z




#ifndef PV_WIDGET_GEOM_H
#define PV_WIDGET_GEOM_H

#include "typescale.h"

#define WG_SCREEN_W   320.f
#define WG_M          16.f
#define WG_W          288.f

#define WG_HOME_W     26.f
#define WG_TITLE_X    36.f
#define WG_TITLE_W    (WG_SCREEN_W - WG_M - WG_TITLE_X)


#define WG_HINT_Y     204.f
#define WG_HINT_H     36.f
#define WG_HINT_PX    TS_MIN
#define WG_HINT_SLOT  (WG_W / 3.f)
#define WG_HINT_CAP   20.f
#define WG_HINT_TEXT_W (WG_HINT_SLOT - WG_HINT_CAP - 4.f - 6.f)
#define WG_HINT_GAP   12.f


#define WG_TAB_H      24.f
#define WG_TAB_PX     TS_MIN
#define WG_TAB_TEXT_W(stripW, n) ((stripW) / (float)(n) - 4.f)


#define WG_CHIP_H     22.f
#define WG_CHIP_PX    TS_MIN
#define WG_CHIP_TEXT_W(maxW) ((maxW) - 26.f)
#define WG_CHIP_MAX   150.f


#define WG_TOAST_PX   TS_MIN
#define WG_TOAST_TEXT_W (WG_W - 24.f)
#define WG_TOAST_LINES 3


#define WG_BUTTON_PX(h) ((h) >= 32.f ? TS_BODY : TS_MIN)
#define WG_BUTTON_TEXT_W(w) ((w) - 12.f)


#define WG_GAUGE_PX   TS_MIN
#define WG_GAUGE_H    28.f
#define WG_GAUGE_TEXT_W(w) ((w) / 2.f - 4.f)
#define WG_METER_PX   TS_MIN
#define WG_METER_H    18.f


#define WG_BADGE_W    36.f
#define WG_BADGE_H    18.f
#define WG_BADGE_PX   TS_MIN

#endif
