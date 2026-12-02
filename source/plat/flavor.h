// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef POCKETVE_DEV
#define PV_HAS_DEV_OPTIONS 1
void dev_open_options(void);
void dev_init(void);
bool dev_frame(uint32_t down, uint32_t held);
bool dev_draw_bottom(void);
void dev_exit(void);
#else
#define PV_HAS_DEV_OPTIONS 0
static inline void dev_open_options(void) {}
static inline void dev_init(void) {}
static inline bool dev_frame(uint32_t down, uint32_t held) { (void)down; (void)held; return false; }
static inline bool dev_draw_bottom(void) { return false; }
static inline void dev_exit(void) {}
#endif
