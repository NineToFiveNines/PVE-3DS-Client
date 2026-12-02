// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#include "storage.h"
#include <stdio.h>
#include <string.h>
#include "anim.h"
#include "audio.h"
#include "dash.h"
#include "dashkit.h"
#include "i18n.h"
#include "live.h"
#include "render.h"
#include "worker.h"

static float frac_of(const PvStore *s)
{
	return s->active && s->total ? (float)((double)s->used / (double)s->total) : -1.f;
}



void sl_init(StoreList *s, const char *node)
{
	memset(s, 0, sizeof *s);
	snprintf(s->node, sizeof s->node, "%s", node ? node : "");
	s->dirty = true;
}

void sl_refresh(StoreList *s, int rows)
{
	if (!s->dirty && s->gen == live_gen()) return;
	const PvCluster *c = live_cluster();
	int n = s->node[0] ? pv_store_index(c, s->node, s->ix, PV_MAX_STORES) : pv_store_index_unique(c, s->ix, PV_MAX_STORES);
	wl_set_count(&s->l, n, rows);
	s->gen = live_gen();
	s->dirty = false;
}

void sl_keys(StoreList *s, u32 down, u32 held, int rows)
{
	if (wl_keys(&s->l, down, held, rows)) audio_play(SFX_MOVE);
}

const PvStore *sl_selected(const StoreList *s)
{
	return s->l.n ? &live_cluster()->stores[s->ix[s->l.sel]] : NULL;
}


bool sl_draw(StoreList *s, float y, int rows, float a)
{
	const PvCluster *c = live_cluster();
	const float xName = DK_M + 18.f, xType = DK_M + 136.f, xBar = DK_M + 196.f;
	r_ui("col.storage", NULL, xName, y, r_alpha(COL_MUT, a), AL_LEFT);
	r_ui("col.type", NULL, xType, y, r_alpha(COL_MUT, a), AL_LEFT);
	r_ui("col.usage", NULL, xBar, y, r_alpha(COL_MUT, a), AL_LEFT);
	float y0 = y + DK_HEAD_H, fade = live_fade();
	for (int r = 0; r < rows; r++) {
		int i = s->l.top + r;
		if (i >= s->l.n) break;
		const PvStore *st = &c->stores[s->ix[i]];
		float ry = y0 + DK_ROWH * (float)r;
		if (i == s->l.sel) {
			r_round(DK_M, ry, DK_W, DK_ROWH - 2.f, 4.f, r_alpha(COL_PANEL_HI, a));
			r_rect(DK_M, ry + 5.f, 3.f, DK_ROWH - 12.f, r_alpha(COL_ACCENT, a));
		}
		float va = a * fade;
		r_circle(DK_M + 10.f, ry + 11.f, 3.5f, r_alpha(st->active ? COL_OK : COL_FAINT, a));
		r_text_data(F_BODY, st->id, xName, ry + 4.f, TS_BODY, r_alpha(st->active ? COL_TXT : COL_MUT, va), AL_LEFT, xType - xName - 8.f,
		            i == s->l.sel);
		r_text_data(F_BODY, st->type, xType, ry + 5.f, TS_MIN, r_alpha(COL_MUT, va), AL_LEFT, xBar - xType - 6.f, i == s->l.sel);
		char v[16];
		dk_pct(frac_of(st), v, sizeof v);
		w_alpha(va);
		w_meter(xBar, ry + 3.f, DK_M + DK_W - 6.f - xBar, 0.f, 44.f, frac_of(st), "", v);
		w_alpha(1.f);
	}
	wl_scrollbar(&s->l, 320.f - 6.f, y0, DK_ROWH * (float)rows, rows, a);
	int before = s->l.sel;
	bool open = wl_touch(&s->l, DK_M, y0, DK_W, DK_ROWH, rows, a);
	if (s->l.sel != before) audio_play(SFX_MOVE);
	return open;
}



#define ROWS 4

static char  s_id[48];
static short s_ix[PV_MAX_STORES];
static WList s_l;

void storage_open(const char *id)
{
	snprintf(s_id, sizeof s_id, "%s", id ? id : "");
	memset(&s_l, 0, sizeof s_l);
}

static int entries(void)
{
	const PvCluster *c = live_cluster();
	int n = 0;
	for (int i = 0; i < c->nStores && n < PV_MAX_STORES; i++)
		if (!strcmp(c->stores[i].id, s_id)) s_ix[n++] = (short)i;
	return n;
}

static void input(u32 down, u32 held, float now)
{
	(void)now;
	wl_set_count(&s_l, entries(), ROWS);
	if (ctl_down(&CTL_STORAGE, CB_B, down)) { audio_play(SFX_BACK); ui_pop(); return; }
	if (ctl_down(&CTL_STORAGE, CB_R, down)) { worker_refresh_now(); audio_play(SFX_SELECT); }
	if (wl_keys(&s_l, down, held, ROWS)) audio_play(SFX_MOVE);
}

static void draw_bottom(float now, float a)
{
	(void)now;
	dk_header(s_id, a);
	const PvCluster *c = live_cluster();
	int n = entries();
	r_ui("sto.per_node", NULL, DK_M, 40.f, r_alpha(COL_MUT, a), AL_LEFT);
	if (!n) dk_empty(T(live_have() ? "sto.gone" : "live.no_data"), 110.f, a);
	const float y0 = 62.f, rh = 34.f;
	float fade = live_fade();
	for (int r = 0; r < ROWS && s_l.top + r < n; r++) {
		int i = s_l.top + r;
		const PvStore *st = &c->stores[s_ix[i]];
		float ry = y0 + rh * (float)r;
		if (i == s_l.sel) r_round(DK_M, ry, DK_W, rh - 2.f, 4.f, r_alpha(COL_PANEL_HI, a));
		r_circle(DK_M + 10.f, ry + 9.f, 3.5f, r_alpha(st->active ? COL_OK : COL_FAINT, a));
		r_text_data(F_BODY, st->node, DK_M + 18.f, ry + 3.f, TS_MIN, r_alpha(COL_TXT, a), AL_LEFT, 120.f, i == s_l.sel);
		char v[48];
		dk_used(st->used, st->total, v, sizeof v);
		w_alpha(a * fade);
		w_meter(DK_M + 18.f, ry + 14.f, DK_W - 26.f, 0.f, 150.f, frac_of(st), "", st->active ? v : T("sto.inactive"));
		w_alpha(1.f);
	}
	wl_scrollbar(&s_l, 320.f - 6.f, y0, rh * ROWS, ROWS, a);
	if (wl_touch(&s_l, DK_M, y0, DK_W, rh, ROWS, a)) {                                      }
	w_hints_ctl(&CTL_STORAGE, 0, a);
}


static void content_text(const char *in, char *out, size_t n)
{
	size_t o = 0;
	for (; *in && o + 2 < n; in++) {
		if (*in == ',') { out[o++] = ','; out[o++] = ' '; }
		else out[o++] = *in;
	}
	out[o] = 0;
}

static void draw_top(float now, float a)
{
	(void)now;
	if (a <= 0.f) return;
	w_statusbar(a);
	w_alpha(a);
	const PvCluster *c = live_cluster();
	int n = entries();
	const PvStore *st = n ? &c->stores[s_ix[s_l.sel < n ? s_l.sel : 0]] : NULL;
	const float x = 24.f, w = 352.f;
	w_card(16.f, 32.f, 368.f, 192.f, 1.f);
	w_depth_push(1.f);
	r_text_data(F_TITLE, s_id, x, 42.f, TS_TITLE, r_alpha(COL_TXT, a), AL_LEFT, w - 140.f, true);
	if (!st) {
		if (live_have()) r_ui("sto.gone", NULL, x, 90.f, r_alpha(COL_MUT, a), AL_LEFT);
		else { w_skeleton(x, 90.f, w, 14.f); w_skeleton(x, 114.f, w * 0.6f, 14.f); }
		w_depth_pop();
		w_alpha(1.f);
		return;
	}
	w_chip(x + w, 40.f, T(st->active ? "sto.active" : "sto.inactive"), r_alpha(st->active ? COL_OK : COL_FAINT, a), AL_RIGHT, WG_CHIP_MAX);
	float fade = live_fade();
	char v[64], ct[96];
	struct { const char *k; const char *v; } rows[4];
	content_text(st->content, ct, sizeof ct);
	rows[0].k = T("col.type");    rows[0].v = st->type;
	rows[1].k = T("sto.content"); rows[1].v = ct[0] ? ct : "-";
	rows[2].k = T("sto.scope");   rows[2].v = T(st->shared ? "sto.shared" : "sto.local");
	rows[3].k = T("sto.node");    rows[3].v = st->node;
	for (int i = 0; i < 4; i++) {
		float ry = 72.f + 21.f * (float)i;
		r_text_fit(F_BODY, rows[i].k, x, ry, TS_MIN, r_alpha(COL_MUT, a), AL_LEFT, 110.f);
		r_text_data(F_BODY, rows[i].v, x + 116.f, ry, TS_MIN, r_alpha(COL_TXT, a), AL_LEFT, w - 116.f, true);
	}
	dk_used(st->used, st->total, v, sizeof v);
	w_alpha(a * fade);
	w_gauge(x, 158.f, w, frac_of(st), T("col.usage"), st->active ? v : "-");
	w_alpha(a);
	char pc[16];
	dk_pct(frac_of(st), pc, sizeof pc);
	r_text_fit(F_TITLE, pc, x + w, 194.f, TS_TITLE + 4.f, r_alpha(COL_ACCENT_HI, a * fade), AL_RIGHT, 120.f);
	w_depth_pop();
	w_alpha(1.f);
}

const Screen STORAGE_SCREEN = { NULL, input, draw_bottom, draw_top, &CTL_STORAGE, NULL };
