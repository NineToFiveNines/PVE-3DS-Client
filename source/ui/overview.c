// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z




#include "overview.h"
#include <stdio.h>
#include <string.h>
#include "anim.h"
#include "i18n.h"
#include "live.h"
#include "pve_view.h"
#include "render.h"
#include "servers.h"
#include "widgets.h"
#include "worker.h"

#define X     16.f
#define W     368.f
#define ROW_Y 92.f
#define ROW_H 44.f
#define ROWS  3

static int s_top;

static void empty_card(float a)
{
	const float x = 40.f, y = 72.f, w = 320.f, h = 96.f;
	w_card(x, y, w, h, 1.f);
	w_depth_push(1.f);
	r_sprite_tint(SPR_IC_SERVER, x + 16.f, y + 32.f, 1.f, r_alpha(COL_ACCENT, a));
	r_ui("ov.empty.title", NULL, x + 64.f, y + 28.f, r_alpha(COL_TXT, a), AL_LEFT);
	r_ui("ov.empty.line", NULL, x + 64.f, y + 56.f, r_alpha(COL_MUT, a), AL_LEFT);
	w_depth_pop();
}

static void header_card(float a, int n)
{
	int guests = 0, running = 0, known = 0, backups = 0;
	for (int i = 0; i < n; i++) {
		LiveSeen s;
		live_seen(servers_get(i), &s);
		backups += s.pbs;
		if (!s.known) continue;
		known++;
		guests += s.guests;
		running += s.running;
	}
	w_card(X, 32.f, W, 52.f, 1.f);
	w_depth_push(1.f);
	r_sprite_tint(SPR_IC_SERVER, X + 8.f, 40.f, 0.5f, r_alpha(COL_ACCENT, a));
	r_ui("all.title", NULL, X + 32.f, 38.f, r_alpha(COL_TXT, a), AL_LEFT);
	char t[96];
	if (backups) snprintf(t, sizeof t, T("all.totals_pbs"), n - backups, backups, guests, running);
	else snprintf(t, sizeof t, T("all.totals"), n, guests, running);
	r_ui_str(backups ? "all.totals_pbs" : "all.totals", NULL, t, X + 32.f, 62.f, r_alpha(COL_MUT, a), AL_LEFT);
	(void)known;
	w_depth_pop();
}


static void row(float a, int i, float y, bool sel)
{
	const PvProfile *p = servers_get(i);
	LiveSeen s;
	live_seen(p, &s);
	float d = sel ? 0.8f : 0.4f;
	w_card(X, y, W, ROW_H - 4.f, d);
	w_depth_push(d);
	if (sel) r_rect(X + 1.f, y + 6.f, 3.f, ROW_H - 16.f, r_alpha(COL_ACCENT, a));
	u32 dot = s.live ? w_state_color(s.online) : (s.known ? COL_FAINT : COL_BORDER);
	r_circle(X + 13.f, y + 12.f, 4.f, r_alpha(dot, a));
	char v[96], c1[16], c2[16];

	float aw = 0.f;
	if (s.live) aw = r_ui("all.live", NULL, X + W - 10.f, y + 5.f, r_alpha(COL_OK, a), AL_RIGHT);
	else if (s.known) {
		live_ago(s.seenAgoMs, v, sizeof v);
		aw = r_text_fit(F_BODY, v, X + W - 10.f, y + 5.f, TS_MIN, r_alpha(COL_MUT, a), AL_RIGHT, 110.f);
	}
	r_text_data(F_BODY, p->name, X + 24.f, y + 4.f, TS_BODY, r_alpha(COL_TXT, a), AL_LEFT, W - 44.f - aw, sel);
	float va = a * (s.live ? 1.f : 0.75f);
	if (!s.known) {
		r_ui(s.live ? "live.no_data" : "all.not_seen", NULL, X + 24.f, y + 23.f, r_alpha(COL_MUT, a), AL_LEFT);
	} else if (s.pbs) {
		snprintf(c1, sizeof c1, T("ov.percent"), pv_pct(s.usage));
		if (s.failed) snprintf(c2, sizeof c2, "%d", s.failed); else snprintf(c2, sizeof c2, "0");
		snprintf(v, sizeof v, T("all.row_pbs"), s.stores, c2, s.usage < 0.f ? "-" : c1);
		r_ui_str("all.row_pbs", NULL, v, X + 24.f, y + 23.f, r_alpha(s.failed ? COL_WARN : COL_MUT, va), AL_LEFT);
	} else {
		snprintf(c1, sizeof c1, T("ov.percent"), pv_pct(s.cpu));
		snprintf(c2, sizeof c2, T("ov.percent"), pv_pct(s.mem));
		snprintf(v, sizeof v, T("all.row_pve"), s.running, s.guests, s.cpu < 0.f ? "-" : c1, s.mem < 0.f ? "-" : c2);
		r_ui_str("all.row_pve", NULL, v, X + 24.f, y + 23.f, r_alpha(COL_MUT, va), AL_LEFT);
	}
	w_depth_pop();
}

void overview_draw_top(float now, float a)
{
	(void)now;
	if (a <= 0.f) return;
	w_statusbar(a);
	w_alpha(a);
	C3D_Mtx m;
	C2D_ViewSave(&m);
	C2D_ViewTranslate(0.f, (1.f - an_out_cubic(a)) * W_G);
	int n = servers_count();
	if (!n) {
		empty_card(a);
	} else {
		header_card(a, n);
		int sel = servers_selected();
		if (sel < s_top) s_top = sel;
		if (sel >= s_top + ROWS) s_top = sel - ROWS + 1;
		if (s_top > n - ROWS) s_top = n > ROWS ? n - ROWS : 0;
		if (s_top < 0) s_top = 0;
		for (int r = 0; r < ROWS && s_top + r < n; r++) row(a, s_top + r, ROW_Y + ROW_H * (float)r, s_top + r == sel);
	}
	C2D_ViewRestore(&m);
	w_alpha(1.f);
}
