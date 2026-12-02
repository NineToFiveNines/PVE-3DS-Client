// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z







#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "pve_model.h"
#include "widgets.h"


void cfgedit_reset(const char *node, PvType t, int vmid);

void cfgedit_on_config(const char *body, size_t len);
void cfgedit_on_current(const char *body, size_t len);
bool cfgedit_ready(void);

int  cfgedit_pending(char *keys, size_t n);

int  cfgedit_unsent(void);

bool cfgedit_take_reload(void);


void cfgedit_draw(float y0, float a);
void cfgedit_input(u32 down, u32 held);

void cfgedit_draw_top(float x, float y, float w, float a);

extern const Screen CFG_FIELD_SCREEN, CFG_REVIEW_SCREEN, HW_FORM_SCREEN;
