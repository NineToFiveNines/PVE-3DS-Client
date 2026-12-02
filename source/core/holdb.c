// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "holdb.h"

void hb_reset(HoldB *h) { h->down = h->fired = false; h->since = 0.f; }

HbEvent hb_step(HoldB *h, bool held, float now)
{
	if (held) {
		if (!h->down) { h->down = true; h->fired = false; h->since = now; return HB_NONE; }
		if (!h->fired && now - h->since >= HB_HOLD_S) { h->fired = true; return HB_HOME; }
		return HB_NONE;
	}
	if (!h->down) return HB_NONE;
	bool early = !h->fired;
	hb_reset(h);
	return early ? HB_BACK : HB_NONE;
}
