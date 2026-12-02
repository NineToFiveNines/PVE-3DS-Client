// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z




#ifndef PV_SHARE_MAP_H
#define PV_SHARE_MAP_H

#include <stdbool.h>
#include <stdint.h>

#define PVS_SLOTS 8

typedef struct {
	bool     used, doomed;
	char     key[320];
	int      refs;
	uint32_t stamp;
} PvShareSlot;

typedef struct { PvShareSlot s[PVS_SLOTS]; uint32_t clock; } PvShareMap;




int  pvs_acquire(PvShareMap *m, const char *host, int port, const char *pin, bool *create);

void pvs_ref(PvShareMap *m, int slot);

bool pvs_release(PvShareMap *m, int slot);


int  pvs_forget(PvShareMap *m, const char *host, int port, const char *pin);

int  pvs_find(const PvShareMap *m, const char *host, int port, const char *pin);

#endif
