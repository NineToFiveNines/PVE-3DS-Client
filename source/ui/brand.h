// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#pragma once



#define BRAND_DOCK_AT   1.9f
#define BRAND_DOCK_LEN  0.5f


void  brand_draw_top(float t, float eye, float slider);
float brand_dock(float t);

void  brand_draw_logo(float cx, float cy, float sc, float a);

float brand_bar_right(void);
