// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#ifndef PV_RING_H
#define PV_RING_H

#include <stdbool.h>
#include "pve_model.h"

#define RING_N 120

typedef struct {
	float v[RING_N];
	int head, n;
} Ring;

void ring_reset(Ring *r);

void ring_push(Ring *r, float x);

int  ring_copy(const Ring *r, float *out, int max);




typedef struct {
	Ring  cpu[PV_MAX_GUESTS], mem[PV_MAX_GUESTS];
	int   slotVmid[PV_MAX_GUESTS];
	short guestSlot[PV_MAX_GUESTS];
	int   n;
} RingSet;

void ringset_init(RingSet *s);


void ringset_update(RingSet *s, const PvCluster *c);

int  ringset_slot(const RingSet *s, int i);

#endif
