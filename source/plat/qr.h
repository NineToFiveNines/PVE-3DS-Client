// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z

#pragma once
#include <stdbool.h>
#include <stddef.h>




bool qr_scan(char *out, size_t n);

const char *qr_error(void);
