// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "prefs.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "about.h"
#include "anim.h"
#include "audio.h"
#include "config.h"
#include "flavor.h"
#include "i18n.h"
#include "render.h"
#include "sys3ds.h"
#include "worker.h"

static bool s_firstRun;




static void apply_display(void)
{
	r_set_text_offset(g_cfg.textLarge ? TS_LARGE : 0.f);
	r_set_marquee_speed(settings_marquee_speed(g_cfg.marquee));
	r_set_theme(g_cfg.highContrast);
	w_set_cpad_scroll(g_cfg.cpadScroll);
}

void prefs_boot(void)
{
	s_firstRun = !settings_load(SETTINGS_PATH, &g_cfg, sys_language());
	if (!i18n_init(I18N_DIR, g_cfg.lang)) snprintf(g_cfg.lang, sizeof g_cfg.lang, "%s", i18n_lang());
	worker_set_refresh(g_cfg.refresh);
	apply_display();
}

bool prefs_first_run(void) { return s_firstRun; }

static bool write_now(void)
{
	mkdir("sdmc:/3ds", 0777);
	mkdir(APP_DIR, 0777);
	if (settings_save(SETTINGS_PATH, &g_cfg)) return true;
	w_toast(T("set.not_saved"), W_WARN);
	return false;
}

bool prefs_finish_setup(void)
{
	if (!write_now()) return false;
	s_firstRun = false;
	return true;
}

bool prefs_save(void) { return s_firstRun ? true : write_now(); }

void prefs_set_lang(const char *code)
{
	if (settings_lang_index(code) < 0 || !strcmp(code, i18n_lang())) return;

	i18n_init(I18N_DIR, code);
	snprintf(g_cfg.lang, sizeof g_cfg.lang, "%s", i18n_lang());
}

void prefs_set_refresh(int sec)
{
	if (!settings_refresh_ok(sec)) return;
	g_cfg.refresh = sec;
	worker_set_refresh(sec);
}

bool prefs_reset_first_run(void)
{
	remove(SETTINGS_PATH);
	remove(SETTINGS_PATH ".bak");
	FILE *f = fopen(SETTINGS_PATH, "rb");
	if (f) { fclose(f); return false; }
	settings_defaults(&g_cfg, sys_language());
	i18n_init(I18N_DIR, g_cfg.lang);
	worker_set_refresh(g_cfg.refresh);
	apply_display();
	s_firstRun = true;
	return true;
}




enum { P_LANG, P_REFRESH, P_SOUND, P_3D, P_LED, P_HOME, P_DISPLAY, P_CONTROLS, P_ABOUT, P_DEV,
       P_TEXT, P_MARQUEE, P_CONTRAST, P_CPAD, P_ALL };
enum { PG_MAIN, PG_DISPLAY, PG_CONTROLS };
#define ROWS   5
#define ROW_Y  44.f
#define ROW_H  31.f
#define M      16.f
#define W      288.f

static int   s_sel, s_top, s_page;
static int   s_mainSel;
static float s_at;


static int s_items[P_ALL], s_nItems;

static void build_items(void)
{
	s_nItems = 0;
	if (s_page == PG_DISPLAY) {
		s_items[s_nItems++] = P_TEXT;
		s_items[s_nItems++] = P_MARQUEE;
		s_items[s_nItems++] = P_CONTRAST;
		return;
	}
	if (s_page == PG_CONTROLS) { s_items[s_nItems++] = P_CPAD; return; }
	for (int i = 0; i <= P_DEV; i++) {
		if (i == P_3D && !sys_has_3d()) continue;
		if (i == P_DEV && !PV_HAS_DEV_OPTIONS) continue;
		s_items[s_nItems++] = i;
	}
}

static int count(void) { return s_nItems; }
static int item(int row) { return row >= 0 && row < s_nItems ? s_items[row] : P_ALL; }

static void open_page(int page)
{
	if (page != PG_MAIN && s_page == PG_MAIN) s_mainSel = s_sel;
	s_page = page;
	s_sel = page == PG_MAIN ? s_mainSel : 0;
	s_top = 0;
	s_at = w_now();
	build_items();
}

static void enter(void) { s_at = w_now(); s_sel = s_top = s_mainSel = 0; s_page = PG_MAIN; build_items(); }

static int refresh_prev(int sec)
{
	int p = sec;
	for (int i = 0; i < 8; i++) {
		int n = settings_refresh_next(p);
		if (n == sec) return p;
		p = n;
	}
	return 0;
}

static void change(int dir)
{
	switch (item(s_sel)) {
	case P_LANG: {
		int i = settings_lang_index(g_cfg.lang);
		i = ((i < 0 ? 0 : i) + dir + PV_LANG_COUNT) % PV_LANG_COUNT;
		prefs_set_lang(PV_LANGS[i]);
		break;
	}
	case P_REFRESH:  prefs_set_refresh(dir > 0 ? settings_refresh_next(g_cfg.refresh) : refresh_prev(g_cfg.refresh)); break;
	case P_SOUND:    g_cfg.sound = !g_cfg.sound; break;
	case P_3D:       g_cfg.effect3d = !g_cfg.effect3d; break;
	case P_LED:      g_cfg.led = !g_cfg.led; break;
	case P_HOME:     g_cfg.homeAlerts = !g_cfg.homeAlerts; break;
	case P_TEXT:     g_cfg.textLarge = !g_cfg.textLarge; break;
	case P_MARQUEE:  g_cfg.marquee = (g_cfg.marquee + dir + PV_MARQUEE_COUNT) % PV_MARQUEE_COUNT; break;
	case P_CONTRAST: g_cfg.highContrast = !g_cfg.highContrast; break;
	case P_CPAD:     g_cfg.cpadScroll = !g_cfg.cpadScroll; break;
	default: return;
	}
	apply_display();
	audio_play(SFX_SELECT);
	prefs_save();
}

static void input(u32 down, u32 held, float now)
{
	(void)now;
	int n = count();
	int before = s_sel;
	if (w_repeat(down, held, KEY_DOWN) && s_sel < n - 1) s_sel++;
	if (w_repeat(down, held, KEY_UP) && s_sel > 0) s_sel--;
	if (s_sel != before) audio_play(SFX_MOVE);
	if (ctl_down(&CTL_SETTINGS, CB_B, down)) {
		audio_play(SFX_BACK);
		if (s_page != PG_MAIN) open_page(PG_MAIN);
		else ui_pop();
		return;
	}
	bool right = ctl_down(&CTL_SETTINGS, CB_LEFTRIGHT, down & KEY_DRIGHT) || (down & KEY_CPAD_RIGHT);
	bool left = ctl_down(&CTL_SETTINGS, CB_LEFTRIGHT, down & KEY_DLEFT) || (down & KEY_CPAD_LEFT);
	int it = item(s_sel);
	if (ctl_down(&CTL_SETTINGS, CB_A, down)) {
		audio_play(SFX_TAB);
		if (it == P_ABOUT) ui_push(&ABOUT_SCREEN);
		else if (it == P_DEV) dev_open_options();
		else if (it == P_DISPLAY) open_page(PG_DISPLAY);
		else if (it == P_CONTROLS) open_page(PG_CONTROLS);
		else change(+1);
	} else if (right && it < P_DISPLAY) change(+1);
	else if (right && it >= P_TEXT) change(+1);
	else if (left && (it < P_DISPLAY || it >= P_TEXT)) change(-1);
}

static const char *onoff(bool on) { return T(on ? "set.on" : "set.off"); }

static void value_text(int item, char *out, size_t n)
{
	static const char *const SPEED[PV_MARQUEE_COUNT] = { "set.speed_slow", "set.speed_medium", "set.speed_fast" };
	int li;
	switch (item) {
	case P_LANG:
		li = settings_lang_index(g_cfg.lang);
		snprintf(out, n, "%s", PV_LANG_NAMES[li < 0 ? 0 : li]);
		break;
	case P_REFRESH:
		if (g_cfg.refresh == 0) snprintf(out, n, "%s", T("set.refresh_auto"));
		else snprintf(out, n, T("set.refresh_s"), g_cfg.refresh);
		break;
	case P_SOUND:    snprintf(out, n, "%s", onoff(g_cfg.sound)); break;
	case P_3D:       snprintf(out, n, "%s", onoff(g_cfg.effect3d)); break;
	case P_LED:      snprintf(out, n, "%s", onoff(g_cfg.led)); break;
	case P_HOME:     snprintf(out, n, "%s", onoff(g_cfg.homeAlerts)); break;
	case P_TEXT:     snprintf(out, n, "%s", T(g_cfg.textLarge ? "set.text_large" : "set.text_normal")); break;
	case P_MARQUEE:  snprintf(out, n, "%s", T(SPEED[g_cfg.marquee])); break;
	case P_CONTRAST: snprintf(out, n, "%s", onoff(g_cfg.highContrast)); break;
	case P_CPAD:     snprintf(out, n, "%s", T(g_cfg.cpadScroll ? "set.cpad_scroll" : "set.cpad_dpad")); break;
	default:         snprintf(out, n, "\xE2\x80\xBA"); break;
	}
}

static const char *label_key(int item)
{
	static const char *const k[P_ALL] = {
		"set.language", "set.refresh", "set.sound", "set.effect3d", "set.led", "set.home", "set.display",
		"set.controls", "set.about", NULL, "set.text_size", "set.marquee", "set.contrast", "set.cpad"
	};
	return k[item];
}

static bool is_on(int i)
{
	return (i == P_SOUND && g_cfg.sound) || (i == P_3D && g_cfg.effect3d) || (i == P_LED && g_cfg.led) ||
	       (i == P_HOME && g_cfg.homeAlerts) || (i == P_CONTRAST && g_cfg.highContrast);
}

static void draw(float now, float a)
{
	float u = an_out_cubic(an_span(now - s_at, 0.f, W_SLIDE_S + 0.1f)) * a;
	static const char *const TITLE[3] = { "set.title", "set.display", "set.controls" };
	r_ui(TITLE[s_page], "title", WG_TITLE_X, 12.f, r_alpha(COL_TXT, u), AL_LEFT);
	int n = count();
	if (s_sel < s_top) s_top = s_sel;
	if (s_sel >= s_top + ROWS) s_top = s_sel - ROWS + 1;
	for (int r = 0; r < ROWS && s_top + r < n; r++) {
		int row = s_top + r, i = item(row);
		float y = ROW_Y + ROW_H * (float)r;
		bool sel = row == s_sel;
		r_round(M, y, W, ROW_H - 3.f, 6.f, r_alpha(sel ? COL_PANEL_HI : COL_PANEL, u));
		if (sel) r_rect(M, y + 6.f, 3.f, ROW_H - 15.f, r_alpha(COL_ACCENT, u));
		char v[48];
		value_text(i, v, sizeof v);
		u32 vc = r_alpha(sel || is_on(i) ? COL_ACCENT_HI : COL_MUT, u);
		if (i == P_DEV) {
#if PV_HAS_DEV_OPTIONS
			r_text_fit(F_BODY, "Dev options", M + 12.f, y + 7.f, TS_BODY, r_alpha(COL_TXT, u), AL_LEFT, 160.f);
#endif
		} else {
			r_ui(label_key(i), "row", M + 12.f, y + 7.f, r_alpha(COL_TXT, u), AL_LEFT);
		}
		if (i == P_LANG || i == P_REFRESH) r_text_fit(F_BODY, v, M + W - 10.f, y + 8.f, TS_MIN, vc, AL_RIGHT, 104.f);
		else r_ui_str(i == P_TEXT ? "set.text_normal" : i == P_MARQUEE ? "set.speed_medium" : i == P_CPAD ? "set.cpad_dpad" : "set.on",
		              "value", v, M + W - 10.f, y + 8.f, vc, AL_RIGHT);

		if (w_hit(M, y, W, ROW_H - 3.f, u)) {
			if (sel) w_press(KEY_A);
			else { s_sel = row; audio_play(SFX_MOVE); }
		}
	}
	if (n > ROWS) {
		float h = ROW_H * ROWS * (float)ROWS / (float)n, y = ROW_Y + ROW_H * ROWS * (float)s_top / (float)n;
		r_round(320.f - 6.f, y, 3.f, h - 4.f, 1.5f, r_alpha(COL_BORDER, u));
	}
	w_hints_ctl(&CTL_SETTINGS, 0, a);
}

const Screen PREFS_SCREEN = { enter, input, draw, NULL, &CTL_SETTINGS, NULL };
