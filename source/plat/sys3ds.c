// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "sys3ds.h"
#include <3ds.h>

#define BATTERY_EVERY_MS 2000

static const SysModelInfo MODELS[SYS_MODEL_COUNT] = {
	[SYS_O3DS]   = { "Old 3DS",    false, true,  false },
	[SYS_O3DSXL] = { "Old 3DS XL", false, true,  false },
	[SYS_2DS]    = { "2DS",        false, false, false },
	[SYS_N3DS]   = { "New 3DS",    true,  true,  true  },
	[SYS_N3DSXL] = { "New 3DS XL", true,  true,  true  },
	[SYS_N2DSXL] = { "New 2DS XL", true,  false, true  },
};

static SysModel s_model = SYS_O3DS;
static int  s_region = -1;
static bool s_ptm;
static u64  s_batAt;
static int  s_batLevel = -1;
static bool s_batCharging;

void sys_init(void)
{
	bool isNew = false;
	APT_CheckNew3DS(&isNew);
	u8 m = 0xFF, not2ds = 1, reg = 0xFF;
	if (R_SUCCEEDED(cfguInit())) {
		if (R_FAILED(CFGU_GetSystemModel(&m))) m = 0xFF;
		if (R_FAILED(CFGU_GetModelNintendo2DS(&not2ds))) not2ds = 1;
		if (R_SUCCEEDED(CFGU_SecureInfoGetRegion(&reg))) s_region = reg;
		cfguExit();
	}
	switch (m) {
	case CFG_MODEL_3DS:    s_model = SYS_O3DS; break;
	case CFG_MODEL_3DSXL:  s_model = SYS_O3DSXL; break;
	case CFG_MODEL_N3DS:   s_model = SYS_N3DS; break;
	case CFG_MODEL_2DS:    s_model = SYS_2DS; break;
	case CFG_MODEL_N3DSXL: s_model = SYS_N3DSXL; break;
	case CFG_MODEL_N2DSXL: s_model = SYS_N2DSXL; break;
	default:
		s_model = isNew ? (not2ds ? SYS_N3DS : SYS_N2DSXL) : (not2ds ? SYS_O3DS : SYS_2DS);
		break;
	}
	if (MODELS[s_model].isNew) osSetSpeedupEnable(true);
	s_ptm = R_SUCCEEDED(ptmuInit());
}

void sys_exit(void)
{
	if (s_ptm) ptmuExit();
	s_ptm = false;
}

SysModel sys_model(void) { return s_model; }
const SysModelInfo *sys_model_info(void) { return &MODELS[s_model]; }
const SysModelInfo *sys_model_table(SysModel m) { return (unsigned)m < SYS_MODEL_COUNT ? &MODELS[m] : NULL; }
bool sys_is_new3ds(void) { return MODELS[s_model].isNew; }
bool sys_has_3d(void) { return MODELS[s_model].has3D; }
bool sys_has_cstick(void) { return MODELS[s_model].hasCStick; }
const char *sys_model_name(void) { return MODELS[s_model].name; }

const char *sys_region_name(void)
{
	static const char *const R[] = { "JPN", "USA", "EUR", "AUS", "CHN", "KOR", "TWN" };
	return s_region >= 0 && s_region < 7 ? R[s_region] : "?";
}

int sys_wifi_bars(void)
{
	u8 s = osGetWifiStrength();
	return s > 3 ? 3 : s;
}

bool sys_battery(int *level, bool *charging)
{
	u64 now = osGetTime();
	if (s_ptm && (s_batLevel < 0 || now - s_batAt >= BATTERY_EVERY_MS)) {
		u8 l = 0, c = 0;
		if (R_SUCCEEDED(PTMU_GetBatteryLevel(&l))) s_batLevel = l > 5 ? 5 : l;
		if (R_SUCCEEDED(PTMU_GetBatteryChargeState(&c))) s_batCharging = c != 0;
		s_batAt = now;
	}
	if (level) *level = s_batLevel < 0 ? 0 : s_batLevel;
	if (charging) *charging = s_batCharging;
	return s_batLevel >= 0;
}

const char *sys_language_code(int l)
{
	switch (l) {
	case CFG_LANGUAGE_JP: return "ja";
	case CFG_LANGUAGE_FR: return "fr";
	case CFG_LANGUAGE_DE: return "de";
	case CFG_LANGUAGE_IT: return "it";
	case CFG_LANGUAGE_ES: return "es";
	case CFG_LANGUAGE_NL: return "nl";
	case CFG_LANGUAGE_PT: return "pt";
	case CFG_LANGUAGE_RU: return "ru";
	case CFG_LANGUAGE_ZH: case CFG_LANGUAGE_KO: case CFG_LANGUAGE_TW:
	case CFG_LANGUAGE_EN:
	default:              return "en";
	}
}

const char *sys_language(void)
{
	u8 lang = CFG_LANGUAGE_EN;
	if (R_SUCCEEDED(cfguInit())) {
		if (R_FAILED(CFGU_GetSystemLanguage(&lang))) lang = CFG_LANGUAGE_EN;
		cfguExit();
	}
	return sys_language_code(lang);
}
