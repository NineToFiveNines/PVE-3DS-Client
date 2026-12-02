// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "help.h"
#include <stdio.h>
#include <string.h>
#include "anim.h"
#include "audio.h"
#include "i18n.h"
#include "render.h"
#include "sys3ds.h"

#define M 16.f
#define W 288.f



static const CtlMap *s_map;
static float s_at;
static WList s_l;

#define ROW_H 40.f
#define ROWS  4

void help_open(const CtlMap *m)
{
	if (!m || m->terminal || ui_top() == &HELP_SCREEN) return;
	s_map = m;
	memset(&s_l, 0, sizeof s_l);
	audio_play(SFX_TAB);
	ui_push(&HELP_SCREEN);
}


static const CtlRow HOME_ROWS[2] = { { CB_B, "help.k.home_hold", 0 }, { CB_TOUCH, "help.k.home_icon", 0 } };
static const char *const HOME_GLYPH[2] = { "help.g.hold_b", "help.g.home_icon" };


static int visible(const CtlRow *out[CTL_MAX_ROWS + 2])
{
	int n = 0;
	for (int i = 0; s_map && i < CTL_MAX_ROWS && s_map->rows[i].label; i++) {
		const CtlRow *r = &s_map->rows[i];
		if ((r->flags & CTLF_NEW) && !sys_has_cstick()) continue;
		out[n++] = r;
	}
	if (s_map && strncmp(s_map->id, "setup", 5)) {
		out[n++] = &HOME_ROWS[0];
		out[n++] = &HOME_ROWS[1];
	}
	return n;
}

static const char *glyph_of(const CtlRow *r)
{
	if (r == &HOME_ROWS[0] || r == &HOME_ROWS[1]) return T(HOME_GLYPH[r - HOME_ROWS]);
	const char *g = ctl_glyph(r->btn);
	return g[0] == '@' ? T(g + 1) : g;
}

static void enter(void) { s_at = w_now(); }

static void input(u32 down, u32 held, float now)
{
	(void)now;
	const CtlRow *r[CTL_MAX_ROWS + 2];
	wl_set_count(&s_l, visible(r), ROWS);
	wl_keys(&s_l, down, held, ROWS);
	if (ctl_down(&CTL_HELP, CB_B, down) || ctl_down(&CTL_HELP, CB_SELECT, down)) { audio_play(SFX_BACK); ui_pop(); }
}


static void draw_top(float now, float a)
{
	if (!s_map || a <= 0.f) return;
	float u = an_out_cubic(an_span(now - s_at, 0.f, W_SLIDE_S + 0.1f)) * a;
	w_statusbar(a);
	char k[48];
	w_card(16.f, 34.f, 368.f, 190.f, 0.5f);
	w_depth_push(0.5f);
	snprintf(k, sizeof k, "help.%s.title", s_map->help ? s_map->help : "controls");
	r_ui(k, NULL, 32.f, 48.f, r_alpha(COL_TXT, u), AL_LEFT);
	if (s_map->help) {
		snprintf(k, sizeof k, "help.%s.body", s_map->help);
		r_ui(k, NULL, 32.f, 82.f, r_alpha(COL_MUT, u), AL_LEFT);
	}
	w_depth_pop();
}


static void draw(float now, float a)
{
	if (!s_map) return;
	float u = an_out_cubic(an_span(now - s_at, 0.f, W_SLIDE_S + 0.1f)) * a;
	r_ui("help.controls.title", NULL, WG_TITLE_X, 12.f, r_alpha(COL_TXT, u), AL_LEFT);
	float y = 44.f;
	const CtlRow *r[CTL_MAX_ROWS + 2];
	int n = visible(r);
	const int rows = ROWS;
	wl_set_count(&s_l, n, rows);
	for (int i = 0; i < rows && s_l.top + i < n; i++) {
		const CtlRow *row = r[s_l.top + i];
		float ry = y + ROW_H * (float)i;
		const char *g = glyph_of(row);
		float bw = r_text_width(F_BODY, g, TS_MIN) + 12.f;
		if (bw < 24.f) bw = 24.f;
		if (bw > 84.f) bw = 84.f;
		r_round(M, ry + 2.f, bw, 20.f, 6.f, r_alpha(COL_PANEL_HI, u));
		r_text_fit(F_BODY, g, M + bw / 2.f, ry + 5.f, TS_MIN, r_alpha(COL_TXT, u), AL_CENTER, 84.f);
		r_ui(row->label, "help", M + 92.f, ry + 5.f, r_alpha(row->flags & CTLF_NEW ? COL_ACCENT_HI : COL_TXT, u), AL_LEFT);
	}
	wl_scrollbar(&s_l, 320.f - 6.f, y, ROW_H * (float)rows, rows, u);
	w_hints_ctl(&CTL_HELP, 0, a);
}

const Screen HELP_SCREEN = { enter, input, draw, draw_top, &CTL_HELP, NULL };
