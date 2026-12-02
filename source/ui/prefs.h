// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#pragma once
#include <stdbool.h>
#include "widgets.h"



void prefs_boot(void);

bool prefs_first_run(void);

bool prefs_finish_setup(void);

bool prefs_save(void);


void prefs_set_lang(const char *code);
void prefs_set_refresh(int sec);

bool prefs_reset_first_run(void);


extern const Screen PREFS_SCREEN;
