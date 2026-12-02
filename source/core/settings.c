// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "json_safe.h"
#include "settings.h"
#include <jansson.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const PV_LANGS[PV_LANG_COUNT] = { "en", "fr", "de", "es", "it", "nl", "pt", "ru", "ja" };
const char *const PV_LANG_NAMES[PV_LANG_COUNT] = {
	"English", "Fran\xC3\xA7" "ais", "Deutsch", "Espa\xC3\xB1" "ol", "Italiano", "Nederlands",
	"Portugu\xC3\xAA" "s",
	"\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9",
	"\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E",
};

static const int REFRESH[] = { 0, 1, 2, 5, 10 };
#define N_REFRESH (int)(sizeof REFRESH / sizeof REFRESH[0])

int settings_lang_index(const char *code)
{
	if (!code) return -1;
	for (int i = 0; i < PV_LANG_COUNT; i++)
		if (!strcmp(code, PV_LANGS[i])) return i;
	return -1;
}

void settings_defaults(PvSettings *s, const char *lang)
{
	memset(s, 0, sizeof *s);
	int i = settings_lang_index(lang);
	snprintf(s->lang, sizeof s->lang, "%s", PV_LANGS[i < 0 ? 0 : i]);
	s->refresh = 0;
	s->sound = true;
	s->effect3d = true;
	s->led = true;
	s->homeAlerts = true;
	s->marquee = PV_MARQUEE_MEDIUM;
}

float settings_marquee_speed(int marquee)
{
	static const float SPEED[PV_MARQUEE_COUNT] = { 12.f, 20.f, 28.f };
	return SPEED[marquee >= 0 && marquee < PV_MARQUEE_COUNT ? marquee : PV_MARQUEE_MEDIUM];
}

bool settings_refresh_ok(int sec)
{
	for (int i = 0; i < N_REFRESH; i++)
		if (REFRESH[i] == sec) return true;
	return false;
}

int settings_refresh_next(int sec)
{
	for (int i = 0; i < N_REFRESH; i++)
		if (REFRESH[i] == sec) return REFRESH[(i + 1) % N_REFRESH];
	return 0;
}



static void get_bool(json_t *o, const char *k, bool *dst)
{
	json_t *v = json_object_get(o, k);
	if (json_is_boolean(v)) *dst = json_is_true(v);
}

static bool parse_file(const char *path, PvSettings *s)
{
	json_t *root = pv_json_load_file(path, NULL);
	if (!json_is_object(root)) { json_decref(root); return false; }
	const char *l = json_string_value(json_object_get(root, "lang"));
	if (settings_lang_index(l) >= 0) snprintf(s->lang, sizeof s->lang, "%s", l);
	json_t *r = json_object_get(root, "refresh");
	if (json_is_integer(r) && settings_refresh_ok((int)json_integer_value(r)) &&
	    json_integer_value(r) == (int)json_integer_value(r))
		s->refresh = (int)json_integer_value(r);
	get_bool(root, "sound", &s->sound);
	get_bool(root, "effect3d", &s->effect3d);
	get_bool(root, "led", &s->led);
	get_bool(root, "homeAlerts", &s->homeAlerts);
	get_bool(root, "textLarge", &s->textLarge);
	get_bool(root, "highContrast", &s->highContrast);
	get_bool(root, "cpadScroll", &s->cpadScroll);
	json_t *m = json_object_get(root, "marquee");
	if (json_is_integer(m) && json_integer_value(m) >= 0 && json_integer_value(m) < PV_MARQUEE_COUNT)
		s->marquee = (int)json_integer_value(m);
	json_decref(root);
	return true;
}

static bool exists(const char *path)
{
	FILE *f = fopen(path, "rb");
	if (!f) return false;
	fclose(f);
	return true;
}

bool settings_load(const char *path, PvSettings *s, const char *defLang)
{
	settings_defaults(s, defLang);
	if (!path) return false;
	char bak[512];
	int w = snprintf(bak, sizeof bak, "%s.bak", path);
	bool haveBak = w > 0 && (size_t)w < sizeof bak;
	if (parse_file(path, s)) return true;
	settings_defaults(s, defLang);
	if (haveBak && parse_file(bak, s)) return true;
	settings_defaults(s, defLang);
	return exists(path) || (haveBak && exists(bak));
}



static bool write_all(const char *path, const char *data, size_t len)
{
	FILE *f = fopen(path, "wb");
	if (!f) return false;
	bool ok = fwrite(data, 1, len, f) == len;
	if (fflush(f) != 0) ok = false;
	if (fclose(f) != 0) ok = false;
	return ok;
}



static bool replace_file(const char *tmp, const char *path)
{
	if (rename(tmp, path) == 0) return true;
	char bak[512];
	int w = snprintf(bak, sizeof bak, "%s.bak", path);
	if (w < 0 || (size_t)w >= sizeof bak) return false;
	remove(bak);
	if (rename(path, bak) != 0) return false;
	if (rename(tmp, path) != 0) {
		rename(bak, path);
		return false;
	}
	remove(bak);
	return true;
}

bool settings_save(const char *path, const PvSettings *s)
{
	if (!path || !s || settings_lang_index(s->lang) < 0 || !settings_refresh_ok(s->refresh)) return false;
	if (s->marquee < 0 || s->marquee >= PV_MARQUEE_COUNT) return false;
	char tmp[512];
	int w = snprintf(tmp, sizeof tmp, "%s.tmp", path);
	if (w < 0 || (size_t)w >= sizeof tmp) return false;

	bool ok = false;
	char *text = NULL;
	json_t *root = json_object();
	if (!root ||
	    json_object_set_new(root, "v", json_integer(1)) ||
	    json_object_set_new(root, "lang", json_string(s->lang)) ||
	    json_object_set_new(root, "refresh", json_integer(s->refresh)) ||
	    json_object_set_new(root, "sound", json_boolean(s->sound)) ||
	    json_object_set_new(root, "effect3d", json_boolean(s->effect3d)) ||
	    json_object_set_new(root, "led", json_boolean(s->led)) ||
	    json_object_set_new(root, "homeAlerts", json_boolean(s->homeAlerts)) ||
	    json_object_set_new(root, "textLarge", json_boolean(s->textLarge)) ||
	    json_object_set_new(root, "marquee", json_integer(s->marquee)) ||
	    json_object_set_new(root, "highContrast", json_boolean(s->highContrast)) ||
	    json_object_set_new(root, "cpadScroll", json_boolean(s->cpadScroll)))
		goto done;
	text = json_dumps(root, JSON_INDENT(1) | JSON_PRESERVE_ORDER);
	if (!text) goto done;
	if (!write_all(tmp, text, strlen(text))) { remove(tmp); goto done; }
	if (!replace_file(tmp, path)) { remove(tmp); goto done; }
	ok = true;
done:
	free(text);
	json_decref(root);
	return ok;
}
