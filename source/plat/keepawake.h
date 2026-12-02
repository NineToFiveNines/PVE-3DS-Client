// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z





#pragma once
#include <stdbool.h>

#define KEEPAWAKE_EVERY_MS 90
#define KEEPAWAKE_PORT     9




bool keepawake_start(const char *host);

void keepawake_stop(void);
bool keepawake_active(void);


bool keepawake_stop_wait(void);

bool keepawake_wait(int ms);
