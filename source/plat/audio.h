// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#pragma once
#include <stdbool.h>

typedef enum { SFX_MOVE, SFX_SELECT, SFX_BACK, SFX_TAB, SFX_OK, SFX_ALERT, SFX_TUDUM, SFX_COUNT } Sfx;

bool audio_init(void);
void audio_exit(void);
void audio_play(Sfx s);
