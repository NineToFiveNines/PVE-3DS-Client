// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#pragma once
#include <3ds.h>
#include "profile.h"
#include "widgets.h"

#define PROFILES_PATH "sdmc:/3ds/PocketVE/profiles.json"

extern const Screen SERVERS_SCREEN;



void servers_boot_load(void);

void servers_start_add(bool qr);
int  servers_count(void);
int  servers_selected(void);
const PvProfile *servers_get(int i);
void servers_exit(void);
