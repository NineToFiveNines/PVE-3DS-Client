// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z



#pragma once
#include "widgets.h"

extern const Screen DASH_SCREEN;
extern const Screen NODE_SCREEN;
extern const Screen GUEST_SCREEN;
extern const Screen STORAGE_SCREEN;
extern const Screen TASK_SCREEN;

void node_open(const char *name);
void guest_open(int vmid);
void storage_open(const char *id);
