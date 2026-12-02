// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z




#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "pve_model.h"
#include "widgets.h"

extern const Screen CONSOLE_SCREEN;


void console_open_guest(const char *node, PvType type, int vmid, const char *name, int serial);
void console_open_node(const char *node);


bool console_active(void);

void console_stats(char *out, size_t n);

void console_exit(void);
