// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#ifndef PV_RATE_H
#define PV_RATE_H

#include <stdbool.h>

#define RATE_BASE_OLD  1000
#define RATE_BASE_NEW  1000
#define RATE_MAX       5000

typedef struct {
	int  baseMs, curMs, fails;
	bool paused;
	bool fixed;
} Rate;

void rate_init(Rate *r, bool new3ds);


void rate_set_fixed(Rate *r, int ms, bool new3ds);


void rate_result(Rate *r, bool ok, float reqMs);

int  rate_next_ms(const Rate *r);

#endif
