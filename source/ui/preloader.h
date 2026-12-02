// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#pragma once


#define PRE_BAR_END   1.15f
#define PRE_FADE_AT   1.10f
#define PRE_FADE_LEN  0.30f
#define PRE_TOTAL     (PRE_FADE_AT + PRE_FADE_LEN)

float pre_progress(float t);
int   pre_stage(float t);
void  pre_draw_bottom(float t, float a);
