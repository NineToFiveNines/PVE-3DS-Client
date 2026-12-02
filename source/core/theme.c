// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "theme.h"
#include <math.h>


const PvTheme PV_THEME_DARK = { "dark", {
	0x1B1D21, 0x16181B, 0x24272C, 0x2D3036, 0x464A52,
	0xFF8C1A, 0xFFA347, 0xA85200,
	0x111214,
	0xF0F1F3, 0xC4CAD0, 0xFFAD5C,
	0x6EE07F, 0xF2C15A, 0xFFA8A3, 0x9FCBF5,
	0x6B7178, 0x3FB950, 0xD29922, 0xF85149, 0x5BA4E6,
} };

const PvTheme PV_THEME_HIGH_CONTRAST = { "high-contrast", {
	0x000000, 0x000000, 0x101214, 0x1A1C20, 0x9AA0A8,
	0xFFA030, 0xFFB860, 0xC06000,
	0x000000,
	0xFFFFFF, 0xE6E6E6, 0xFFB060,
	0x7CFF8F, 0xFFD34D, 0xFF9C96, 0x9FD0FF,
	0xA0A6AE, 0x4CD964, 0xFFCC00, 0xFF5A52, 0x6AB8FF,
} };

const ThemeColor TH_TEXT[] = { TC_TXT, TC_MUT, TC_ACCENT_TXT, TC_OK_TXT, TC_WARN_TXT, TC_DOWN_TXT, TC_VM_TXT, TC_COUNT };
const ThemeColor TH_SURFACES[] = { TC_BG, TC_BG2, TC_PANEL, TC_PANEL_HI, TC_COUNT };

static double lum(uint32_t c)
{
	double ch[3];
	for (int i = 0; i < 3; i++) {
		double v = (double)((c >> (16 - 8 * i)) & 0xFF) / 255.0;
		ch[i] = v <= 0.03928 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4);
	}
	return 0.2126 * ch[0] + 0.7152 * ch[1] + 0.0722 * ch[2];
}

double th_contrast(uint32_t a, uint32_t b)
{
	double la = lum(a), lb = lum(b);
	return la > lb ? (la + 0.05) / (lb + 0.05) : (lb + 0.05) / (la + 0.05);
}
