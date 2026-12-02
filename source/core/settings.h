// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#ifndef PV_SETTINGS_H
#define PV_SETTINGS_H

#include <stdbool.h>

#define PV_LANG_COUNT 9

typedef struct {
	char lang[4];
	int  refresh;
	bool sound;
	bool effect3d;
	bool led;
	bool homeAlerts;

	bool textLarge;
	int  marquee;
	bool highContrast;

	bool cpadScroll;
} PvSettings;

enum { PV_MARQUEE_SLOW, PV_MARQUEE_MEDIUM, PV_MARQUEE_FAST, PV_MARQUEE_COUNT };

float settings_marquee_speed(int marquee);


extern const char *const PV_LANGS[PV_LANG_COUNT];
extern const char *const PV_LANG_NAMES[PV_LANG_COUNT];
int  settings_lang_index(const char *code);


void settings_defaults(PvSettings *s, const char *lang);

bool settings_refresh_ok(int sec);
int  settings_refresh_next(int sec);




bool settings_load(const char *path, PvSettings *s, const char *defLang);


bool settings_save(const char *path, const PvSettings *s);

#endif
