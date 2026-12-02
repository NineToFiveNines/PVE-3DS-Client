// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#pragma once

#include <math.h>

static inline float an_clamp(float x) { return x < 0 ? 0 : (x > 1 ? 1 : x); }
static inline float an_lerp(float a, float b, float t) { return a + (b - a) * t; }
static inline float an_out_cubic(float x) { x = an_clamp(x); float u = 1 - x; return 1 - u * u * u; }
static inline float an_in_out_cubic(float x)
{
	x = an_clamp(x);
	return x < .5f ? 4 * x * x * x : 1 - powf(-2 * x + 2, 3) / 2;
}
static inline float an_out_back(float x)
{
	x = an_clamp(x);
	const float c1 = 1.70158f, c3 = c1 + 1, u = x - 1;
	return 1 + c3 * u * u * u + c1 * u * u;
}

static inline float an_span(float t, float t0, float dur) { return an_clamp((t - t0) / dur); }
