// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#include "dash.h"
#include <stdio.h>
#include <string.h>
#include "anim.h"
#include "audio.h"
#include "dashkit.h"
#include "i18n.h"
#include "kbd.h"
#include "live.h"
#include "render.h"
#include "storage.h"
#include "tasks.h"
#include "wizard.h"
#include "actions.h"
#include "worker.h"

enum { TAB_GUESTS, TAB_NODES, TAB_STORAGE, TAB_TASKS, TAB_COUNT };

#define LIST_ROWS 4

static int       s_tab;
static GuestList s_gl;
static WList     s_nl;
static StoreList s_sl;
static bool      s_inited;

static const char *const FILTER_KEYS[PVF_COUNT] = { "flt.all", "flt.running", "flt.stopped", "flt.ct", "flt.vm" };



static void search(void)
{
	char q[PV_QUERY_MAX];
	audio_play(SFX_SELECT);
	if (kbd_input(T("dash.search_hint"), s_gl.q, q, sizeof q, KBD_TEXT)) gl_set_query(&s_gl, q);
}

static void set_tab(int t)
{
	if (t < 0 || t >= TAB_COUNT || t == s_tab) return;
	s_tab = t;
	audio_play(SFX_TAB);
}

static void enter(void)
{
	if (!s_inited) {
		gl_init(&s_gl, NULL);
		s_gl.headRight = true;
		sl_init(&s_sl, NULL);
		s_inited = true;
	}
	s_gl.dirty = true;
	s_sl.dirty = true;
}

static const CtlMap *dash_ctl(void)
{
	static const CtlMap *const M[TAB_COUNT] = { &CTL_DASH_GUESTS, &CTL_DASH_NODES, &CTL_DASH_STORAGE, &CTL_DASH_TASKS };
	return M[s_tab];
}

static void input(u32 down, u32 held, float now)
{
	(void)now;
	gl_refresh(&s_gl, LIST_ROWS);
	sl_refresh(&s_sl, LIST_ROWS);
	wl_set_count(&s_nl, live_cluster()->nNodes, LIST_ROWS);
	tasks_tab_tick(s_tab == TAB_TASKS && ui_top() == &DASH_SCREEN);
	const CtlMap *m = dash_ctl();

	if (ctl_down(m, CB_B, down)) { audio_play(SFX_BACK); ui_pop(); return; }
	if (ctl_down(m, CB_L, down)) set_tab((s_tab + 1) % TAB_COUNT);
	if (ctl_down(m, CB_R, down)) { worker_refresh_now(); audio_play(SFX_SELECT); }

	switch (s_tab) {
	case TAB_GUESTS:
		if (ctl_down(m, CB_LEFTRIGHT, down & KEY_DLEFT) && s_gl.f > 0) { gl_set_filter(&s_gl, (PvFilter)(s_gl.f - 1)); audio_play(SFX_MOVE); }
		if (ctl_down(m, CB_LEFTRIGHT, down & KEY_DRIGHT) && s_gl.f < PVF_COUNT - 1) { gl_set_filter(&s_gl, (PvFilter)(s_gl.f + 1)); audio_play(SFX_MOVE); }
		if (ctl_down(m, CB_Y, down)) {
			if (s_gl.q[0]) { gl_set_query(&s_gl, ""); audio_play(SFX_BACK); }
			else search();
		}
		if (ctl_down(m, CB_X, down) && live_have()) { wizard_open(NULL); return; }
		gl_refresh(&s_gl, LIST_ROWS);
		gl_keys(&s_gl, down, held, LIST_ROWS);
		if (ctl_down(m, CB_A, down) && gl_selected_vmid(&s_gl)) {
			audio_play(SFX_SELECT);
			guest_open(gl_selected_vmid(&s_gl));
			ui_push(&GUEST_SCREEN);
		}
		if (ctl_down(m, CB_START, down) && gl_selected_vmid(&s_gl)) { audio_play(SFX_SELECT); actions_open(gl_selected_vmid(&s_gl)); }
		break;
	case TAB_NODES:
		if (wl_keys(&s_nl, down, held, LIST_ROWS)) audio_play(SFX_MOVE);
		if (ctl_down(m, CB_A, down) && s_nl.n) {
			audio_play(SFX_SELECT);
			node_open(live_cluster()->nodes[s_nl.sel].node);
			ui_push(&NODE_SCREEN);
		}
		break;
	case TAB_STORAGE:
		sl_keys(&s_sl, down, held, LIST_ROWS);
		if (ctl_down(m, CB_A, down) && sl_selected(&s_sl)) {
			audio_play(SFX_SELECT);
			storage_open(sl_selected(&s_sl)->id);
			ui_push(&STORAGE_SCREEN);
		}
		break;
	case TAB_TASKS:
		tasks_tab_input(down, held);
		break;
	}
}





static void filter_line(float y, float a)
{
	const float pw = 150.f, ph = 22.f;
	bool q = s_gl.q[0] != 0;
	r_round(DK_M, y, pw, ph, ph / 2.f, r_alpha(COL_PANEL_HI, a));
	if (q) {
		r_round_outline(DK_M, y, pw, ph, ph / 2.f, 1.f, r_alpha(COL_ACCENT, a));
		r_text_data(F_BODY, s_gl.q, DK_M + pw / 2.f, y + 5.f, TS_MIN, r_alpha(COL_TXT, a), AL_CENTER, pw - 16.f, true);
		if (w_hit(DK_M, y - 2.f, pw, ph + 4.f, a)) w_press(KEY_Y);
	} else {

		u32 cl = r_alpha(s_gl.f > 0 ? COL_ACCENT_HI : COL_FAINT, a), cr = r_alpha(s_gl.f < PVF_COUNT - 1 ? COL_ACCENT_HI : COL_FAINT, a);
		const float cy = y + ph / 2.f, lx = DK_M + 7.f, rx = DK_M + pw - 7.f;
		C2D_DrawTriangle(lx, cy, cl, lx + 6.f, cy - 5.f, cl, lx + 6.f, cy + 5.f, cl, 0.5f);
		C2D_DrawTriangle(rx, cy, cr, rx - 6.f, cy - 5.f, cr, rx - 6.f, cy + 5.f, cr, 0.5f);
		r_ui(FILTER_KEYS[s_gl.f], NULL, DK_M + pw / 2.f, y + 5.f, r_alpha(COL_TXT, a), AL_CENTER);

		if (w_hit(DK_M, y - 2.f, pw / 2.f, ph + 4.f, a)) w_press(KEY_DLEFT);
		else if (w_hit(DK_M + pw / 2.f, y - 2.f, pw / 2.f, ph + 4.f, a)) w_press(KEY_DRIGHT);
	}
}

static void list_or_state(float y, float a, bool (*draw)(float, float))
{
	LiveState st;
	live_state(&st);
	if (live_have()) { draw(y, a); return; }
	if (st.loading) { dk_skeleton_rows(y + DK_HEAD_H, LIST_ROWS, a); return; }
	const PvProfile *p = live_profile();
	const char *why = !p || !p->secret[0] ? "dash.why_token" : st.halted ? "dash.why_key" : st.auth ? "dash.why_auth" : st.online == WORKER_RETRYING ? "dash.why_retry" : "dash.why_off";
	dk_empty(T(why), y + 40.f, a);
}

static bool draw_guests(float y, float a)
{
	if (!s_gl.l.n) {
		gl_draw(&s_gl, y, LIST_ROWS, a);
		dk_empty(T(s_gl.q[0] || s_gl.f != PVF_ALL ? "dash.no_match" : "dash.no_guests"), y + 40.f, a);
		return false;
	}
	if (gl_draw(&s_gl, y, LIST_ROWS, a)) w_press(KEY_A);
	return true;
}


static bool draw_nodes(float y, float a)
{
	const PvCluster *c = live_cluster();
	const float xName = DK_M + 18.f, xCpu = DK_M + 168.f, xMem = DK_M + 216.f, xUp = DK_M + DK_W - 6.f;
	r_ui("col.name", "nodes", xName, y, r_alpha(COL_MUT, a), AL_LEFT);
	r_ui("ov.cpu", "nodes", xCpu, y, r_alpha(COL_MUT, a), AL_RIGHT);
	r_ui("col.mem", "nodes", xMem, y, r_alpha(COL_MUT, a), AL_RIGHT);
	r_ui("col.uptime", NULL, xUp, y, r_alpha(COL_MUT, a), AL_RIGHT);
	float y0 = y + DK_HEAD_H, fade = live_fade();
	for (int r = 0; r < LIST_ROWS; r++) {
		int i = s_nl.top + r;
		if (i >= c->nNodes) break;
		const PvNode *n = &c->nodes[i];
		float ry = y0 + DK_ROWH * (float)r;
		if (i == s_nl.sel) {
			r_round(DK_M, ry, DK_W, DK_ROWH - 2.f, 4.f, r_alpha(COL_PANEL_HI, a));
			r_rect(DK_M, ry + 5.f, 3.f, DK_ROWH - 12.f, r_alpha(COL_ACCENT, a));
		}
		float va = a * fade;
		r_circle(DK_M + 10.f, ry + 11.f, 3.5f, r_alpha(n->online ? COL_OK : COL_DOWN, a));
		r_text_data(F_BODY, n->node, xName, ry + 4.f, TS_BODY, r_alpha(n->online ? COL_TXT : COL_MUT, va), AL_LEFT, xCpu - 48.f - xName,
		            i == s_nl.sel);
		if (n->online) {
			char cpu[16], mem[16], up[24];
			dk_pct(n->cpu, cpu, sizeof cpu);
			dk_pct(n->maxmem ? (float)((double)n->mem / (double)n->maxmem) : -1.f, mem, sizeof mem);
			pv_fmt_uptime(n->uptime, up, sizeof up);
			r_text_fit(F_BODY, cpu, xCpu, ry + 5.f, TS_MIN, r_alpha(COL_TXT, va), AL_RIGHT, 46.f);
			r_text_fit(F_BODY, mem, xMem, ry + 5.f, TS_MIN, r_alpha(COL_TXT, va), AL_RIGHT, 46.f);
			r_text_fit(F_BODY, up, xUp, ry + 5.f, TS_MIN, r_alpha(COL_MUT, va), AL_RIGHT, 64.f);
		} else r_ui("st.offline", "row", xUp, ry + 5.f, r_alpha(COL_MUT, va), AL_RIGHT);
	}
	wl_scrollbar(&s_nl, 320.f - 6.f, y0, DK_ROWH * LIST_ROWS, LIST_ROWS, a);
	int before = s_nl.sel;
	if (wl_touch(&s_nl, DK_M, y0, DK_W, DK_ROWH, LIST_ROWS, a)) w_press(KEY_A);
	if (s_nl.sel != before) audio_play(SFX_MOVE);
	return true;
}

static bool draw_storage(float y, float a)
{
	if (sl_draw(&s_sl, y, LIST_ROWS, a)) w_press(KEY_A);
	if (!s_sl.l.n) dk_empty(T("dash.no_storage"), y + 40.f, a);
	return true;
}

static void draw_bottom(float now, float a)
{
	(void)now;
	const PvProfile *p = live_profile();
	dk_header(p ? p->name : "", a);
	static const char *tabKeys[TAB_COUNT] = { "tab.guests", "tab.nodes", "tab.storage", "tab.tasks" };
	const char *tabs[TAB_COUNT];
	for (int i = 0; i < TAB_COUNT; i++) tabs[i] = T(tabKeys[i]);
	int hit = w_tabs(DK_M, DK_TABS_Y, DK_W, tabs, TAB_COUNT, s_tab, a);
	if (hit >= 0) set_tab(hit);

	switch (s_tab) {
	case TAB_GUESTS:
		filter_line(DK_BODY_Y, a);
		list_or_state(DK_BODY_Y + 2.f, a, draw_guests);
		break;
	case TAB_NODES:   list_or_state(DK_BODY_Y + 4.f, a, draw_nodes); break;
	case TAB_STORAGE: list_or_state(DK_BODY_Y + 4.f, a, draw_storage); break;
	case TAB_TASKS:   tasks_tab_draw(DK_BODY_Y + 4.f, LIST_ROWS, a); break;
	}
	u32 hide = 0;
	if (s_tab == TAB_GUESTS && !gl_selected_vmid(&s_gl)) hide |= CTL_BIT(CB_A) | CTL_BIT(CB_START);
	if (!live_have()) hide |= CTL_BIT(CB_X);
	w_hints_ctl(dash_ctl(), hide, a);
}



#define SUM_X  16.f
#define SUM_W  184.f
#define NODE_X 208.f
#define NODE_W 176.f
#define CARD_Y 32.f
#define NODE_H 62.f
#define NODE_GAP 4.f
#define NODE_VISIBLE 3

static void summary_card(float a, bool loading)
{
	const PvProfile *p = live_profile();
	const LiveTotals *t = live_totals();
	w_card(SUM_X, CARD_Y, SUM_W, 196.f, 1.f);
	w_depth_push(1.f);
	float x = SUM_X + 8.f, w = SUM_W - 16.f, y = CARD_Y;
	r_text_data(F_BODY, p ? p->name : "", x, y + 7.f, TS_BODY, r_alpha(COL_TXT, a), AL_LEFT, w, true);
	r_rect(SUM_X + 1.f, y + 28.f, SUM_W - 2.f, 1.f, r_alpha(COL_BORDER, a));

	float va = a * live_fade();
	char v[48];
	if (loading) {
		w_skeleton(x, y + 36.f, w * 0.8f, 14.f);
		w_skeleton(x, y + 72.f, w * 0.8f, 14.f);
	} else if (live_have()) {
		snprintf(v, sizeof v, T("dash.nodes_line"), t->nodesOnline, t->nodes);
		r_ui_str("dash.nodes_line", NULL, v, x, y + 34.f, r_alpha(t->nodesOnline < t->nodes ? COL_WARN : COL_TXT, va), AL_LEFT);
		snprintf(v, sizeof v, T("dash.guests_line"), t->running, t->guests);
		r_ui_str("dash.guests_line", NULL, v, x, y + 70.f, r_alpha(COL_TXT, va), AL_LEFT);
	}

	static const char *const lab[3] = { "ov.cpu", "ov.memory", "ov.storage" };
	for (int i = 0; i < 3; i++) {
		float gy = y + 106.f + 30.f * (float)i;
		if (loading) {
			w_skeleton(x, gy + 1.f, w * 0.4f, 14.f);
			w_skeleton(x, gy + 19.f, w, 7.f);
			continue;
		}
		float f = -1.f;
		snprintf(v, sizeof v, "-");
		if (live_have()) {
			if (i == 0) { f = t->cpu; dk_pct(f, v, sizeof v); }
			else if (i == 1) { f = t->mem; dk_used(t->memUsed, t->memTotal, v, sizeof v); }
			else { f = t->disk; dk_used(t->diskUsed, t->diskTotal, v, sizeof v); }
		}
		w_alpha(va);
		w_gauge(x, gy, w, f, T(lab[i]), v);
		w_alpha(a);
	}
	w_depth_pop();
}

static int s_nodeTop;

static void node_cards(float a, bool loading)
{
	const PvCluster *c = live_cluster();
	int n = live_have() ? c->nNodes : 0;
	int focus = s_tab == TAB_NODES ? s_nl.sel : -1;
	if (focus >= 0) {
		if (focus < s_nodeTop) s_nodeTop = focus;
		if (focus >= s_nodeTop + NODE_VISIBLE) s_nodeTop = focus - NODE_VISIBLE + 1;
	}
	if (s_nodeTop > n - NODE_VISIBLE) s_nodeTop = n > NODE_VISIBLE ? n - NODE_VISIBLE : 0;
	float fade = live_fade();
	int cards = loading ? 2 : (n < NODE_VISIBLE ? n : NODE_VISIBLE);
	for (int k = 0; k < cards; k++) {
		int i = s_nodeTop + k;
		float y = CARD_Y + (NODE_H + NODE_GAP) * (float)k;
		w_card(NODE_X, y, NODE_W, NODE_H, 0.5f);
		w_depth_push(0.5f);
		float x = NODE_X + 8.f;
		if (loading) {
			w_skeleton(x, y + 6.f, 90.f, 14.f);
			w_skeleton(x, y + 26.f, 112.f, 12.f);
			w_skeleton(x, y + 44.f, 112.f, 12.f);
			w_skeleton(x + 122.f, y + 24.f, 46.f, 30.f);
			w_depth_pop();
			continue;
		}
		const PvNode *nd = &c->nodes[i];
		float va = a * fade;
		if (i == focus) r_rect(NODE_X + 1.f, y + 8.f, 3.f, NODE_H - 16.f, r_alpha(COL_ACCENT, a));
		r_circle(x + 3.f, y + 13.f, 3.5f, r_alpha(nd->online ? COL_OK : COL_DOWN, a));
		float uw;
		if (nd->online) {
			char up[24];
			pv_fmt_uptime(nd->uptime, up, sizeof up);
			uw = r_text_fit(F_BODY, up, NODE_X + NODE_W - 8.f, y + 7.f, TS_MIN, r_alpha(COL_MUT, a), AL_RIGHT, 70.f);
		} else uw = r_ui("st.offline", "card", NODE_X + NODE_W - 8.f, y + 7.f, r_alpha(COL_MUT, a), AL_RIGHT);
		r_text_data(F_BODY, nd->node, x + 10.f, y + 6.f, TS_BODY, r_alpha(COL_TXT, a), AL_LEFT, NODE_W - 34.f - uw, i == focus);
		char v[16];
		w_alpha(va);
		dk_pct(nd->online ? nd->cpu : -1.f, v, sizeof v);
		w_meter(x, y + 24.f, 112.f, 38.f, 42.f, nd->online ? nd->cpu : -1.f, T("ov.cpu"), v);
		float mf = nd->online && nd->maxmem ? (float)((double)nd->mem / (double)nd->maxmem) : -1.f;
		dk_pct(mf, v, sizeof v);
		w_meter(x, y + 42.f, 112.f, 38.f, 42.f, mf, T("col.mem"), v);
		w_spark(x + 118.f, y + 26.f, 42.f, 30.f, live_node_cpu(i), r_alpha(COL_ACCENT, va));
		w_alpha(a);
		w_depth_pop();
	}
	if (!loading && n > NODE_VISIBLE) {
		char m[24];
		snprintf(m, sizeof m, "%d / %d", s_nodeTop + 1, n);
		r_text_fit(F_BODY, m, NODE_X + NODE_W, CARD_Y + 3.f * (NODE_H + NODE_GAP), TS_MIN, r_alpha(COL_MUT, a), AL_RIGHT, 60.f);
	}
	if (!loading && !n) {
		w_card(NODE_X, CARD_Y, NODE_W, NODE_H, 0.5f);
		r_ui("ov.no_nodes", NULL, NODE_X + NODE_W / 2.f, CARD_Y + 22.f, r_alpha(COL_MUT, a), AL_CENTER);
	}
}

static void draw_top(float now, float a)
{
	(void)now;
	if (a <= 0.f) return;
	w_statusbar(a);
	w_alpha(a);
	C3D_Mtx m;
	C2D_ViewSave(&m);
	C2D_ViewTranslate(0.f, (1.f - an_out_cubic(a)) * W_G);
	LiveState st;
	live_state(&st);
	summary_card(a, st.loading);
	node_cards(a, st.loading);
	C2D_ViewRestore(&m);
	w_alpha(1.f);
}

const Screen DASH_SCREEN = { enter, input, draw_bottom, draw_top, &CTL_DASH_GUESTS, dash_ctl };
