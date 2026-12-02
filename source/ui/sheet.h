// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z



#pragma once
#include <stdbool.h>
#include "widgets.h"

#define SHEET_MAX 12

typedef struct {
	const char *key;
	int  id;
	bool enabled;
	bool danger;
} SheetItem;



void sheet_open(const char *title, const SheetItem *items, int n, void (*pick)(int id));

void sheet_info(const char *title, const char *const *keys, const char *const *vals, int n);

extern const Screen SHEET_SCREEN;
