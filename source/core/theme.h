// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z



#ifndef PV_THEME_H
#define PV_THEME_H

#include <stdint.h>

typedef enum {

	TC_BG, TC_BG2, TC_PANEL, TC_PANEL_HI, TC_BORDER,

	TC_ACCENT, TC_ACCENT_HI, TC_ACCENT_DK,

	TC_ON_ACCENT,
	TC_TXT,
	TC_MUT,
	TC_ACCENT_TXT,
	TC_OK_TXT, TC_WARN_TXT, TC_DOWN_TXT, TC_VM_TXT,

	TC_DIM, TC_OK, TC_WARN, TC_DOWN, TC_VM,
	TC_COUNT
} ThemeColor;

typedef struct { const char *name; uint32_t c[TC_COUNT]; } PvTheme;

extern const PvTheme PV_THEME_DARK;
extern const PvTheme PV_THEME_HIGH_CONTRAST;


extern const ThemeColor TH_TEXT[];
extern const ThemeColor TH_SURFACES[];


double th_contrast(uint32_t a, uint32_t b);

#endif
