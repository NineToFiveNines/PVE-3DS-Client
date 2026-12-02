// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z



#ifndef PV_HOLDB_H
#define PV_HOLDB_H

#include <stdbool.h>

#define HB_HOLD_S 1.0f

typedef enum { HB_NONE, HB_BACK, HB_HOME } HbEvent;

typedef struct {
	bool  down;
	bool  fired;
	float since;
} HoldB;


HbEvent hb_step(HoldB *h, bool held, float now);
void    hb_reset(HoldB *h);

#endif
