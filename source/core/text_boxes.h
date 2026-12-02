// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z









#ifndef PV_TEXT_BOXES_H
#define PV_TEXT_BOXES_H

#include <stdbool.h>

enum { TB_BODY = 0, TB_TITLE = 1 };

typedef struct {
	const char *key;
	const char *ctx;
	float maxW;
	int   maxLines;
	float px;
	int   font;
	const char *arg;
} TBox;

extern const TBox TBOXES[];
extern const int  TBOX_COUNT;



const TBox *tbox_get(const char *key, const char *ctx);
const TBox *tbox_find(const char *key);

int tbox_lines(const char *key);

bool tbox_matches(const TBox *b, const char *key);

#endif
