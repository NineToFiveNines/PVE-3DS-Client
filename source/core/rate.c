// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "rate.h"

void rate_init(Rate *r, bool new3ds)
{
	r->baseMs = new3ds ? RATE_BASE_NEW : RATE_BASE_OLD;
	r->curMs = r->baseMs;
	r->fails = 0;
	r->paused = false;
	r->fixed = false;
}

void rate_set_fixed(Rate *r, int ms, bool new3ds)
{
	int fails = r->fails;
	bool paused = r->paused;
	rate_init(r, new3ds);
	if (ms > 0) {
		r->baseMs = r->curMs = ms;
		r->fixed = true;
	}
	r->fails = fails;
	r->paused = paused;
}

void rate_result(Rate *r, bool ok, float reqMs)
{
	if (!ok) {
		if (r->fails < 1000) r->fails++;
		return;
	}
	r->fails = 0;
	if (r->fixed || !(reqMs > 0.f)) return;
	float cur = (float)r->curMs;
	if (reqMs > 0.6f * cur) {
		cur *= 1.5f;
		r->curMs = cur > (float)RATE_MAX ? RATE_MAX : (int)cur;
	} else if (reqMs < 0.3f * cur && r->curMs > r->baseMs) {
		cur /= 1.5f;
		r->curMs = cur < (float)r->baseMs ? r->baseMs : (int)cur;
	}
}

int rate_next_ms(const Rate *r)
{
	if (r->paused) return -1;
	switch (r->fails) {
	case 0:  return r->curMs;
	case 1:  return 2000;
	case 2:  return 4000;
	case 3:  return 8000;
	default: return 15000;
	}
}
