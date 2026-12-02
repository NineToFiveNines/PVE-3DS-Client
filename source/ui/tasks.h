// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#pragma once
#include <3ds.h>
#include <stdbool.h>
#include <stddef.h>

void tasks_tab_tick(bool visible);
void tasks_tab_input(u32 down, u32 held);
void tasks_tab_draw(float y, int rows, float a);

void tasks_label(const char *type, const char *id, char *out, size_t n);
