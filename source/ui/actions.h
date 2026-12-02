// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z



#pragma once
#include <3ds.h>
#include <stdbool.h>
#include <stdint.h>
#include "pve_paths.h"

void actions_tick(void);
void actions_open(int vmid);
void actions_begin(PvAction a, int vmid);

void actions_begin_snap(PvAction a, int vmid, const char *snap);
void actions_open_log(const char *upid);
void actions_open_activity(void);
uint32_t actions_done_gen(void);




bool actions_send(PvAction a, int vmid, const char *name, const char *method, const char *path, const char *form);


bool actions_follow(PvAction a, int vmid, const char *name, const char *upid);
