// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z

#pragma once
#include "pve_model.h"
#include "widgets.h"

typedef struct {
	WList    l;
	short    ix[PV_MAX_STORES];
	char     node[32];
	uint32_t gen;
	bool     dirty;
} StoreList;

void sl_init(StoreList *s, const char *node);
void sl_refresh(StoreList *s, int rows);
void sl_keys(StoreList *s, u32 down, u32 held, int rows);

bool sl_draw(StoreList *s, float y, int rows, float a);
const PvStore *sl_selected(const StoreList *s);
