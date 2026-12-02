// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z










#pragma once
#include <stdbool.h>
#include <stddef.h>



bool seal_init(void);
void seal_exit(void);
bool seal_ready(void);

bool seal_seal(const char *plain, const char *ctx, char *outB64, size_t n);
bool seal_open(const char *b64, const char *ctx, char *plain, size_t n);


bool seal_random(void *buf, size_t n, void *ctx);
