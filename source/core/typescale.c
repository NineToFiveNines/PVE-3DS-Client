// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "typescale.h"

const float TS_TIER_PX[2][TS_TIERS] = { { 14.f, 16.f, 18.f }, { 20.f, 22.f, 24.f } };

float ts_px(int fam, float px, float offset)
{
	const float *t = TS_TIER_PX[fam ? 1 : 0];
	float p = px + offset;
	float out = t[0];
	for (int i = 0; i < TS_TIERS; i++)
		if (p + 0.01f >= t[i]) out = t[i];
	return out;
}

float ts_down(int fam, float px)
{
	const float *t = TS_TIER_PX[fam ? 1 : 0];
	for (int i = TS_TIERS - 1; i >= 0; i--)
		if (t[i] < px - 0.01f && t[i] >= TS_MIN) return t[i];
	return 0.f;
}

int ts_tier(int fam, float px)
{
	for (int i = 0; i < TS_TIERS; i++)
		if (TS_TIER_PX[fam ? 1 : 0][i] == px) return i;
	return -1;
}
