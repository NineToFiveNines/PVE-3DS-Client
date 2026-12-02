// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "dashkit.h"
#include <stdio.h>
#include <string.h>
#include "audio.h"
#include "i18n.h"
#include "live.h"
#include "render.h"

void dk_header(const char *title, float a)
{
	const char *label;
	u32 dot;
	live_chip(&label, &dot);
	float cw = w_chip(DK_M + DK_W, 7.f, label, r_alpha(dot, a), AL_RIGHT, WG_CHIP_MAX);

	r_text_data(F_TITLE, title ? title : "", WG_TITLE_X, 10.f, TS_TITLE, r_alpha(COL_TXT, a), AL_LEFT,
	            DK_M + DK_W - cw - 8.f - WG_TITLE_X, true);
}

void dk_pct(float frac, char *out, size_t n)
{
	if (frac < 0.f) snprintf(out, n, "-");
	else snprintf(out, n, T("ov.percent"), pv_pct(frac));
}

void dk_used(uint64_t used, uint64_t total, char *out, size_t n)
{
	if (!total) { snprintf(out, n, "-"); return; }
	char u[16], t[16];
	pv_fmt_bytes(used, u, sizeof u);
	pv_fmt_bytes(total, t, sizeof t);

	const char *su = strrchr(u, ' '), *st = strrchr(t, ' ');
	if (su && st && !strcmp(su, st)) snprintf(out, n, "%.*s / %s", (int)(su - u), u, t);
	else snprintf(out, n, "%s / %s", u, t);
}

const char *dk_guest_status(const PvGuest *g)
{
	if (g->template_) return T("gs.template");
	if (!strcmp(g->status, "running")) return T("gs.running");
	if (!strcmp(g->status, "stopped")) return T("gs.stopped");
	if (!strcmp(g->status, "paused")) return T("gs.paused");
	return g->status[0] ? g->status : T("gs.unknown");
}

u32 dk_guest_color(const PvGuest *g)
{
	if (g->template_) return COL_MUT;
	if (!strcmp(g->status, "running")) return g->lock[0] ? COL_WARN : COL_OK;
	if (!strcmp(g->status, "paused")) return COL_WARN;
	return COL_DIM;
}

const char *dk_type_badge(PvType t) { return t == PV_LXC ? "CT" : "VM"; }

void dk_skeleton_rows(float y, int rows, float a)
{
	w_alpha(a);
	for (int i = 0; i < rows; i++) {
		float ry = y + DK_ROWH * (float)i + 5.f;
		w_skeleton(DK_M + 4.f, ry, 36.f, 14.f);
		w_skeleton(DK_M + 48.f, ry, DK_W - 140.f - (float)(i % 3) * 20.f, 14.f);
		w_skeleton(DK_M + DK_W - 72.f, ry, 64.f, 14.f);
	}
	w_alpha(1.f);
}

void dk_empty(const char *msg, float y, float a)
{
	r_text_box(F_BODY, msg, 160.f, y, TS_MIN, r_alpha(COL_MUT, a), AL_CENTER, DK_W, 3);
}



void gl_init(GuestList *g, const char *node)
{
	memset(g, 0, sizeof *g);
	snprintf(g->node, sizeof g->node, "%s", node ? node : "");
	g->dirty = true;
}

void gl_set_filter(GuestList *g, PvFilter f)
{
	if (f == g->f) return;
	g->f = f;
	g->dirty = true;
}

void gl_set_query(GuestList *g, const char *q)
{
	snprintf(g->q, sizeof g->q, "%s", q ? q : "");
	g->dirty = true;
}

void gl_refresh(GuestList *g, int rows)
{
	if (!g->dirty && g->gen == live_gen()) return;
	const PvCluster *c = live_cluster();
	int keep = g->selVmid;
	int n = pv_guest_index(c, g->f, g->q, g->node, g->ix, PV_MAX_GUESTS);
	wl_set_count(&g->l, n, rows);
	if (keep)
		for (int i = 0; i < n; i++)
			if (c->guests[g->ix[i]].vmid == keep) {
				g->l.sel = i;
				if (i < g->l.top) g->l.top = i;
				if (i >= g->l.top + rows) g->l.top = i - rows + 1;
				break;
			}
	g->selVmid = n ? c->guests[g->ix[g->l.sel]].vmid : 0;
	g->gen = live_gen();
	g->dirty = false;
}

int gl_selected_vmid(const GuestList *g) { return g->l.n ? g->selVmid : 0; }

static void sync_sel(GuestList *g)
{
	const PvCluster *c = live_cluster();
	if (g->l.n && g->l.sel < g->l.n) g->selVmid = c->guests[g->ix[g->l.sel]].vmid;
}

void gl_keys(GuestList *g, u32 down, u32 held, int rows)
{
	if (wl_keys(&g->l, down, held, rows)) audio_play(SFX_MOVE);
	sync_sel(g);
}



bool gl_draw(GuestList *g, float y, int rows, float a)
{
	const PvCluster *c = live_cluster();
	float fade = live_fade();
	const float xId = DK_M + 4.f, xName = DK_M + 60.f, xCpu = DK_M + DK_W - 58.f, xMem = DK_M + DK_W - 6.f;
	if (!g->headRight) {
		r_ui("col.id", NULL, xId, y, r_alpha(COL_MUT, a), AL_LEFT);
		r_ui("col.name", "guests", xName, y, r_alpha(COL_MUT, a), AL_LEFT);
	}
	r_ui("ov.cpu", "guests", xCpu, y, r_alpha(COL_MUT, a), AL_RIGHT);
	r_ui("col.mem", "guests", xMem, y, r_alpha(COL_MUT, a), AL_RIGHT);
	float y0 = y + DK_HEAD_H;
	for (int r = 0; r < rows; r++) {
		int i = g->l.top + r;
		if (i >= g->l.n) break;
		const PvGuest *gu = &c->guests[g->ix[i]];
		float ry = y0 + DK_ROWH * (float)r;
		bool sel = i == g->l.sel;
		if (sel) {
			r_round(DK_M, ry, DK_W, DK_ROWH - 2.f, 4.f, r_alpha(COL_PANEL_HI, a));
			r_rect(DK_M, ry + 5.f, 3.f, DK_ROWH - 12.f, r_alpha(COL_ACCENT, a));
		} else if (r % 2) r_rect(DK_M, ry, DK_W, DK_ROWH - 2.f, r_alpha(COL_PANEL, 0.6f * a));
		bool run = !gu->template_ && !strcmp(gu->status, "running");
		float va = a * fade;
		char id[12];
		snprintf(id, sizeof id, "%d", gu->vmid);
		u32 tc = gu->type == PV_LXC ? COL_CT : COL_VM;
		r_round(xId, ry + 3.f, 48.f, DK_ROWH - 8.f, 4.f, r_alpha(r_mix(COL_PANEL, tc, 0.22f), a));
		r_text_fit(F_BODY, id, xId + 24.f, ry + 5.f, TS_MIN, r_alpha(tc, a), AL_CENTER, 46.f);
		r_circle(xName - 1.f, ry + 11.f, 3.5f, r_alpha(dk_guest_color(gu), a));
		r_text_data(F_BODY, gu->name[0] ? gu->name : id, xName + 8.f, ry + 4.f, TS_BODY, r_alpha(run ? COL_TXT : COL_MUT, va),
		            AL_LEFT, xCpu - 48.f - xName - 8.f, sel);
		char cpu[16] = "-", mem[16] = "-";
		if (run) {
			dk_pct(gu->cpu, cpu, sizeof cpu);
			dk_pct(gu->maxmem ? (float)((double)gu->mem / (double)gu->maxmem) : -1.f, mem, sizeof mem);
		}
		r_text_fit(F_BODY, cpu, xCpu, ry + 5.f, TS_MIN, r_alpha(COL_TXT, va), AL_RIGHT, 46.f);
		r_text_fit(F_BODY, mem, xMem, ry + 5.f, TS_MIN, r_alpha(COL_TXT, va), AL_RIGHT, 46.f);
	}
	wl_scrollbar(&g->l, 320.f - 6.f, y0, DK_ROWH * (float)rows, rows, a);
	int before = g->l.sel;
	bool open = wl_touch(&g->l, DK_M, y0, DK_W, DK_ROWH, rows, a);
	if (g->l.sel != before) audio_play(SFX_MOVE);
	sync_sel(g);
	return open;
}
