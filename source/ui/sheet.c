// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "sheet.h"
#include <stdio.h>
#include <string.h>
#include "anim.h"
#include "audio.h"
#include "i18n.h"
#include "render.h"

#define ROW_H  44.f
#define ROWS   3
#define TOP_Y  64.f

static char      s_title[96];
static const char *s_titleKey;
static const char *s_infoKey[SHEET_MAX];
static char      s_label[SHEET_MAX][64];
static char      s_val[SHEET_MAX][128];
static SheetItem s_it[SHEET_MAX];
static int       s_n;
static bool      s_info;
static void    (*s_pick)(int id);
static WList     s_l;
static float     s_at;

static void reset(const char *title, int n)
{
	s_titleKey = title ? i18n_key_of(title) : NULL;
	snprintf(s_title, sizeof s_title, "%s", title ? title : "");
	s_n = n < 0 ? 0 : (n > SHEET_MAX ? SHEET_MAX : n);
	memset(&s_l, 0, sizeof s_l);
	s_pick = NULL;
}

void sheet_open(const char *title, const SheetItem *items, int n, void (*pick)(int id))
{
	reset(title, n);
	s_info = false;
	for (int i = 0; i < s_n; i++) s_it[i] = items[i];

	for (int i = 0; i < s_n; i++) if (s_it[i].enabled) { s_l.sel = i; break; }
	s_pick = pick;
	audio_play(SFX_TAB);
	ui_push(&SHEET_SCREEN);
}

void sheet_info(const char *title, const char *const *keys, const char *const *vals, int n)
{
	reset(title, n);
	s_info = true;
	for (int i = 0; i < s_n; i++) {
		s_infoKey[i] = keys[i] ? i18n_key_of(keys[i]) : NULL;
		snprintf(s_label[i], sizeof s_label[i], "%s", keys[i] ? keys[i] : "");
		snprintf(s_val[i], sizeof s_val[i], "%s", vals[i] ? vals[i] : "");
	}
	audio_play(SFX_TAB);
	ui_push(&SHEET_SCREEN);
}

static void enter(void) { s_at = w_now(); }

static void input(u32 down, u32 held, float now)
{
	(void)now;
	wl_set_count(&s_l, s_n, ROWS);
	if (wl_keys(&s_l, down, held, ROWS)) audio_play(SFX_MOVE);
	if (ctl_down(&CTL_MENU, CB_B, down)) { audio_play(SFX_BACK); ui_pop(); return; }
	if (!s_info && ctl_down(&CTL_MENU, CB_A, down) && s_n) {
		const SheetItem *it = &s_it[s_l.sel];
		if (!it->enabled) { audio_play(SFX_ALERT); return; }
		void (*pick)(int) = s_pick;
		int id = it->id;
		audio_play(SFX_SELECT);
		ui_pop();
		if (pick) pick(id);
	}
}

static void draw(float now, float a)
{
	float u = an_out_cubic(an_span(now - s_at, 0.f, W_SLIDE_S + 0.1f)) * a;
	if (s_titleKey) r_ui(s_titleKey, "sheet_title", WG_TITLE_X, 10.f, r_alpha(COL_TXT, u), AL_LEFT);
	else r_text_data(F_TITLE, s_title, WG_TITLE_X, 10.f, TS_TITLE, r_alpha(COL_TXT, u), AL_LEFT, WG_TITLE_W, true);
	wl_set_count(&s_l, s_n, ROWS);
	for (int r = 0; r < ROWS && s_l.top + r < s_n; r++) {
		int i = s_l.top + r;
		float y = TOP_Y + ROW_H * (float)r;
		bool sel = !s_info && i == s_l.sel;
		r_round(WG_M, y, WG_W, ROW_H - 3.f, 6.f, r_alpha(sel ? COL_PANEL_HI : COL_PANEL, u));
		if (sel) r_rect(WG_M, y + 6.f, 3.f, ROW_H - 15.f, r_alpha(COL_ACCENT, u));
		if (s_info) {
			if (s_infoKey[i]) r_ui(s_infoKey[i], "info", WG_M + 10.f, y + 8.f, r_alpha(COL_MUT, u), AL_LEFT);
			else r_text_data(F_BODY, s_label[i], WG_M + 10.f, y + 8.f, TS_MIN, r_alpha(COL_MUT, u), AL_LEFT, 112.f, true);
			r_text_data(F_BODY, s_val[i], WG_M + 126.f, y + 8.f, TS_MIN, r_alpha(COL_TXT, u), AL_LEFT, WG_W - 134.f, true);
		} else {
			const SheetItem *it = &s_it[i];
			u32 c = !it->enabled ? COL_MUT : it->danger ? COL_DOWN : COL_TXT;
			r_ui(it->key, "sheet", WG_M + 14.f, y + 7.f, r_alpha(c, u), AL_LEFT);
			if (w_hit(WG_M, y, WG_W, ROW_H - 3.f, u)) {
				if (sel) w_press(KEY_A);
				else { s_l.sel = i; audio_play(SFX_MOVE); }
			}
		}
	}
	wl_scrollbar(&s_l, 320.f - 6.f, TOP_Y, ROW_H * ROWS, ROWS, u);
	w_hints_ctl(&CTL_MENU, s_info ? CTL_BIT(CB_A) : 0, a);
}


static void draw_top(float now, float a)
{
	const Screen *u = ui_under();
	if (u && u->draw_top) u->draw_top(now, a);
}

const Screen SHEET_SCREEN = { enter, input, draw, draw_top, &CTL_MENU, NULL };
