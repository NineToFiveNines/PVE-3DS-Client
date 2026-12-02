// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z






#include "pbs.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "actions.h"
#include "anim.h"
#include "audio.h"
#include "dashkit.h"
#include "i18n.h"
#include "live.h"
#include "pbs_model.h"
#include "pve_view.h"
#include "render.h"
#include "tasks.h"
#include "sheet.h"
#include "worker.h"

enum { TAB_STORES, TAB_TASKS, TAB_COUNT };

#define STORE_ROWS  3
#define STORE_ROWH  44.f
#define TASK_ROWS   5
#define GROUP_ROWS  5
#define REFETCH_MS  30000
#define CONFIRM_GUARD_S 0.3f

static int      s_tab;
static WList    s_sl, s_tl, s_gl;
static uint32_t s_listEpoch = UINT32_MAX;


static char     s_store[32];
static PbsGroup s_g[PBS_MAX_GROUPS];
static int      s_nG, s_seqG, s_seqS, s_seqGc;
static bool     s_haveG, s_failG, s_haveGc;
static PbsGc    s_gc;
static u64      s_fetchAt;
static uint32_t s_fetchDone, s_fetchEpoch;


static PvAction s_act;
static float    s_confirmAt;

extern const Screen PBS_STORE_SCREEN;
extern const Screen PBS_CONFIRM_SCREEN;



static uint32_t now_epoch(void)
{
	uint32_t n;
	if (live_server_time(&n, NULL)) return n;
	time_t t = time(NULL);
	return t > 0 ? (uint32_t)t : 0;
}


static void ago(uint32_t when, char *out, size_t n)
{
	uint32_t now = now_epoch();
	if (!when || !now) { snprintf(out, n, "-"); return; }
	live_ago(now > when ? (uint64_t)(now - when) * 1000u : 0, out, n);
}

static const PbsStore *find_store(const char *name)
{
	const PbsSite *s = live_pbs();
	for (int i = 0; i < s->nStores; i++)
		if (!strcmp(s->stores[i].store, name)) return &s->stores[i];
	return NULL;
}

static u32 task_color(PvTaskState st)
{
	switch (st) {
	case PVT_RUNNING: return COL_ACCENT;
	case PVT_OK:      return COL_OK;
	case PVT_WARN:    return COL_WARN;
	default:          return COL_DOWN;
	}
}

static const char *task_state_text(PvTaskState st)
{
	return T(st == PVT_RUNNING ? "task.running" : st == PVT_OK ? "task.ok" : st == PVT_WARN ? "task.warn" : "task.error");
}


static u32 store_color(const PbsStore *s)
{
	if (s->error) return COL_DOWN;
	float f = pbs_store_frac(s);
	if (s->maintenance[0] || f >= 0.9f) return COL_WARN;
	return COL_OK;
}

static void store_used(const PbsStore *s, char *out, size_t n)
{
	if (s->error) snprintf(out, n, "%s", T(!strcmp(s->mount, "notmounted") ? "pbs.unmounted" : "pbs.error"));
	else dk_used(s->used, s->total, out, n);
}



static const char *verify_state(const char *store, char *out, size_t n, u32 *col)
{
	int k = pbs_last_task(live_pbs(), store, PBS_K_VERIFY);
	if (k < 0) { out[0] = 0; *col = COL_DIM; return "pbs.v_unknown"; }
	const PbsTask *t = &live_pbs()->tasks[k];
	char a[24];
	ago(t->start, a, sizeof a);
	snprintf(out, n, "%s \xC2\xB7 %s", task_state_text(t->state), a);
	*col = task_color(t->state);
	return NULL;
}

static void task_label(const PbsTask *t, char *out, size_t n) { tasks_label(t->type, t->id, out, n); }



static void set_tab(int t)
{
	if (t < 0 || t >= TAB_COUNT || t == s_tab) return;
	s_tab = t;
	audio_play(SFX_TAB);
}

static void open_store(const char *name);

static void list_input(u32 down, u32 held, float now)
{
	(void)now;
	const PbsSite *s = live_pbs();
	wl_set_count(&s_sl, s->nStores, STORE_ROWS);
	wl_set_count(&s_tl, s->nTasks, TASK_ROWS);
	if (ctl_down(&CTL_PBS_LIST, CB_B, down)) { audio_play(SFX_BACK); ui_pop(); return; }
	if (ctl_down(&CTL_PBS_LIST, CB_L, down)) set_tab(s_tab == TAB_STORES ? TAB_TASKS : TAB_STORES);
	if (ctl_down(&CTL_PBS_LIST, CB_R, down)) { worker_refresh_now(); audio_play(SFX_SELECT); }
	if (ctl_down(&CTL_PBS_LIST, CB_X, down)) { audio_play(SFX_SELECT); actions_open_activity(); return; }
	if (s_tab == TAB_STORES) {
		if (wl_keys(&s_sl, down, held, STORE_ROWS)) audio_play(SFX_MOVE);
		if (ctl_down(&CTL_PBS_LIST, CB_A, down) && s_sl.n) { audio_play(SFX_SELECT); open_store(s->stores[s_sl.sel].store); }
	} else {
		if (wl_keys(&s_tl, down, held, TASK_ROWS)) audio_play(SFX_MOVE);
		if (ctl_down(&CTL_PBS_LIST, CB_A, down) && s_tl.n) { audio_play(SFX_SELECT); actions_open_log(s->tasks[s_tl.sel].upid); }
	}
}

static void why_empty(float y, float a)
{
	LiveState st;
	live_state(&st);
	if (st.loading) { dk_skeleton_rows(y, 4, a); return; }
	const PvProfile *p = live_profile();
	const char *why = !p || !p->secret[0] ? "dash.why_token" : st.halted ? "dash.why_key" : st.auth ? "dash.why_auth"
	                  : st.online == WORKER_RETRYING ? "dash.why_retry" : "dash.why_off";
	dk_empty(T(why), y + 48.f, a);
}

static void draw_stores(float y, float a)
{
	const PbsSite *s = live_pbs();
	if (!s->nStores) { dk_empty(T("pbs.no_stores"), y + 48.f, a); return; }
	float fade = live_fade();
	for (int r = 0; r < STORE_ROWS; r++) {
		int i = s_sl.top + r;
		if (i >= s->nStores) break;
		const PbsStore *st = &s->stores[i];
		float ry = y + STORE_ROWH * (float)r;
		if (i == s_sl.sel) {
			r_round(DK_M, ry, DK_W, STORE_ROWH - 2.f, 4.f, r_alpha(COL_PANEL_HI, a));
			r_rect(DK_M, ry + 6.f, 3.f, STORE_ROWH - 14.f, r_alpha(COL_ACCENT, a));
		}
		float va = a * fade;
		r_circle(DK_M + 10.f, ry + 11.f, 3.5f, r_alpha(store_color(st), a));
		char v[64];
		u32 vc;
		const char *vk = verify_state(st->store, v, sizeof v, &vc);
		float vw = vk ? r_ui(vk, "list", DK_M + DK_W - 6.f, ry + 5.f, r_alpha(vc, va), AL_RIGHT)
		              : r_text_fit(F_BODY, v, DK_M + DK_W - 6.f, ry + 5.f, TS_MIN, r_alpha(vc, va), AL_RIGHT, 120.f);
		r_text_data(F_BODY, st->store, DK_M + 18.f, ry + 4.f, TS_BODY, r_alpha(COL_TXT, va), AL_LEFT, DK_W - 36.f - vw, i == s_sl.sel);
		store_used(st, v, sizeof v);
		w_alpha(va);
		w_meter(DK_M + 18.f, ry + 23.f, DK_W - 26.f, 0.f, 150.f, pbs_store_frac(st), "", v);
		w_alpha(1.f);
	}
	wl_scrollbar(&s_sl, 320.f - 6.f, y, STORE_ROWH * STORE_ROWS, STORE_ROWS, a);
	int before = s_sl.sel;
	if (wl_touch(&s_sl, DK_M, y, DK_W, STORE_ROWH, STORE_ROWS, a)) w_press(KEY_A);
	if (s_sl.sel != before) audio_play(SFX_MOVE);
}

static void draw_tasks(float y, float a)
{
	const PbsSite *s = live_pbs();
	if (!s->nTasks) { dk_empty(T("pbs.no_tasks"), y + 48.f, a); return; }
	const float xAge = DK_M + DK_W - 8.f;
	float fade = live_fade();
	for (int r = 0; r < TASK_ROWS; r++) {
		int i = s_tl.top + r;
		if (i >= s->nTasks) break;
		const PbsTask *t = &s->tasks[i];
		float ry = y + DK_ROWH * (float)r;
		if (i == s_tl.sel) {
			r_round(DK_M, ry, DK_W, DK_ROWH - 2.f, 4.f, r_alpha(COL_PANEL_HI, a));
			r_rect(DK_M, ry + 5.f, 3.f, DK_ROWH - 12.f, r_alpha(COL_ACCENT, a));
		}
		float va = a * fade;
		r_circle(DK_M + 10.f, ry + 10.f, 3.f, r_alpha(task_color(t->state), a));
		float aw;
		if (t->state == PVT_RUNNING) aw = r_ui("task.running", "age", xAge, ry + 5.f, r_alpha(COL_ACCENT_HI, va), AL_RIGHT);
		else {
			char age[48];
			ago(t->start, age, sizeof age);
			aw = r_text_fit(F_BODY, age, xAge, ry + 5.f, TS_MIN, r_alpha(COL_MUT, va), AL_RIGHT, 90.f);
		}
		char lbl[96];
		task_label(t, lbl, sizeof lbl);
		r_text_data(F_BODY, lbl, DK_M + 18.f, ry + 5.f, TS_MIN, r_alpha(COL_TXT, va), AL_LEFT, xAge - aw - 8.f - (DK_M + 18.f), i == s_tl.sel);
	}
	wl_scrollbar(&s_tl, 320.f - 6.f, y, DK_ROWH * TASK_ROWS, TASK_ROWS, a);
	int before = s_tl.sel;
	if (wl_touch(&s_tl, DK_M, y, DK_W, DK_ROWH, TASK_ROWS, a)) w_press(KEY_A);
	if (s_tl.sel != before) audio_play(SFX_MOVE);
}

static void list_draw(float now, float a)
{
	(void)now;
	const PvProfile *p = live_profile();
	dk_header(p ? p->name : "", a);
	const char *tabs[TAB_COUNT] = { T("tab.datastores"), T("tab.tasks") };
	int hit = w_tabs(DK_M, DK_TABS_Y, DK_W, tabs, TAB_COUNT, s_tab, a);
	if (hit >= 0) set_tab(hit);
	if (!live_have()) why_empty(DK_BODY_Y + 2.f, a);
	else if (s_tab == TAB_STORES) draw_stores(DK_BODY_Y + 2.f, a);
	else draw_tasks(DK_BODY_Y + 2.f, a);
	w_hints_ctl(&CTL_PBS_LIST, live_have() ? 0 : CTL_BIT(CB_A), a);
}



#define SUM_X  16.f
#define SUM_W  184.f
#define CARD_X 208.f
#define CARD_W 176.f
#define CARD_Y 32.f
#define CARD_H 62.f
#define CARD_GAP 4.f
#define CARDS  3

static void summary_card(float a, const PbsStore *focus)
{
	const PvProfile *p = live_profile();
	const PbsSite *s = live_pbs();
	LiveState st;
	live_state(&st);
	w_card(SUM_X, CARD_Y, SUM_W, 192.f, 1.f);
	w_depth_push(1.f);
	float x = SUM_X + 8.f, w = SUM_W - 16.f, y = CARD_Y;
	const char *label;
	u32 dot;
	live_chip(&label, &dot);
	(void)label;
	r_circle(x + 4.f, y + 14.f, 4.f, r_alpha(dot, a));
	r_text_data(F_BODY, p ? p->name : "", x + 14.f, y + 7.f, TS_BODY, r_alpha(COL_TXT, a), AL_LEFT, w - 14.f, true);
	r_rect(SUM_X + 1.f, y + 28.f, SUM_W - 2.f, 1.f, r_alpha(COL_BORDER, a));
	r_ui("pbs.server", NULL, x, y + 35.f, r_alpha(COL_MUT, a), AL_LEFT);

	float va = a * live_fade();
	char v[64];
	int failed = pbs_failed_tasks(s);
	if (st.loading) {
		w_skeleton(x, y + 54.f, w, 14.f);
		w_skeleton(x, y + 72.f, w, 14.f);
	} else if (live_have()) {
		snprintf(v, sizeof v, T(s->nStores == 1 ? "st.stores_1" : "st.stores_n"), s->nStores);
		r_ui_str(s->nStores == 1 ? "st.stores_1" : "st.stores_n", "card", v, x, y + 54.f, r_alpha(COL_TXT, va), AL_LEFT);
		snprintf(v, sizeof v, T("pbs.failed_n"), failed);
		r_ui_str(failed ? "pbs.failed_n" : "pbs.no_failed", "card", failed ? v : T("pbs.no_failed"), x, y + 72.f, r_alpha(failed ? COL_DOWN : COL_OK, va), AL_LEFT);
	}
	uint64_t used = 0, total = 0;
	float f = -1.f;
	pbs_totals(s, &used, &total, &f);
	dk_used(used, total, v, sizeof v);
	w_alpha(va);
	r_ui("pbs.used_all", NULL, x, y + 92.f, r_alpha(COL_MUT, a), AL_LEFT);
	if (st.loading) w_skeleton(x, y + 110.f, w, 24.f);
	else w_gauge(x, y + 110.f, w, live_have() ? f : -1.f, "", live_have() ? v : "-");
	w_alpha(a);


	float sy = y + 142.f;
	snprintf(v, sizeof v, T("pbs.history"), focus ? focus->store : "-");
	r_ui_str("pbs.history", NULL, v, x, sy, r_alpha(COL_MUT, a), AL_LEFT);
	if (focus && focus->nHist > 1) w_spark_v(x, sy + 36.f, w, 14.f, focus->hist, focus->nHist, r_alpha(COL_ACCENT, va));
	else r_ui("pbs.no_history", NULL, x + w / 2.f, sy + 36.f, r_alpha(COL_MUT, a), AL_CENTER);
	w_depth_pop();
}

static int s_cardTop;

static void store_cards(float a, int focus)
{
	const PbsSite *s = live_pbs();
	int n = live_have() ? s->nStores : 0;
	if (focus >= 0) {
		if (focus < s_cardTop) s_cardTop = focus;
		if (focus >= s_cardTop + CARDS) s_cardTop = focus - CARDS + 1;
	}
	if (s_cardTop > n - CARDS) s_cardTop = n > CARDS ? n - CARDS : 0;
	float fade = live_fade();
	for (int k = 0; k < CARDS && s_cardTop + k < n; k++) {
		int i = s_cardTop + k;
		const PbsStore *st = &s->stores[i];
		float y = CARD_Y + (CARD_H + CARD_GAP) * (float)k;
		w_card(CARD_X, y, CARD_W, CARD_H, 0.5f);
		w_depth_push(0.5f);
		float x = CARD_X + 8.f, va = a * fade;
		if (i == focus) r_rect(CARD_X + 1.f, y + 8.f, 3.f, CARD_H - 16.f, r_alpha(COL_ACCENT, a));
		r_circle(x + 3.f, y + 13.f, 3.5f, r_alpha(store_color(st), a));
		char v[64];
		dk_pct(pbs_store_frac(st), v, sizeof v);
		float pw = r_text_fit(F_BODY, v, CARD_X + CARD_W - 8.f, y + 6.f, TS_MIN, r_alpha(COL_ACCENT_HI, va), AL_RIGHT, 52.f);
		r_text_data(F_BODY, st->store, x + 10.f, y + 5.f, TS_BODY, r_alpha(COL_TXT, a), AL_LEFT, CARD_W - 34.f - pw, i == focus);
		store_used(st, v, sizeof v);
		w_alpha(va);
		w_meter(x, y + 24.f, CARD_W - 16.f, 0.f, 130.f, pbs_store_frac(st), "", v);
		w_alpha(a);
		u32 vc;
		const char *vk = verify_state(st->store, v, sizeof v, &vc);
		if (vk) r_ui(vk, "card", x, y + 43.f, r_alpha(vc, va), AL_LEFT);
		else r_text_data(F_BODY, v, x, y + 43.f, TS_MIN, r_alpha(vc, va), AL_LEFT, CARD_W - 16.f, i == focus);
		w_depth_pop();
	}
	if (n > CARDS) {
		char m[32];
		snprintf(m, sizeof m, "%d / %d", s_cardTop + 1, n);
		r_text_fit(F_BODY, m, CARD_X + CARD_W, CARD_Y + CARDS * (CARD_H + CARD_GAP), TS_MIN, r_alpha(COL_MUT, a), AL_RIGHT, 60.f);
	}
	if (live_have() && !n) {
		w_card(CARD_X, CARD_Y, CARD_W, CARD_H, 0.5f);
		r_ui("pbs.no_stores", NULL, CARD_X + CARD_W / 2.f, CARD_Y + 24.f, r_alpha(COL_DIM, a), AL_CENTER);
	}
}

static void list_draw_top(float now, float a)
{
	(void)now;
	if (a <= 0.f) return;
	w_statusbar(a);
	w_alpha(a);
	C3D_Mtx m;
	C2D_ViewSave(&m);
	C2D_ViewTranslate(0.f, (1.f - an_out_cubic(a)) * W_G);
	const PbsSite *s = live_pbs();
	int focus = s_tab == TAB_STORES && s_sl.sel < s->nStores ? s_sl.sel : (s->nStores ? 0 : -1);
	summary_card(a, focus >= 0 && live_have() ? &s->stores[focus] : NULL);
	store_cards(a, s_tab == TAB_STORES ? focus : -1);
	C2D_ViewRestore(&m);
	w_alpha(1.f);
}

static void list_enter(void)
{
	if (s_listEpoch != live_epoch()) {
		s_listEpoch = live_epoch();
		memset(&s_sl, 0, sizeof s_sl);
		memset(&s_tl, 0, sizeof s_tl);
		s_tab = TAB_STORES;
	}
}

const Screen PBS_SCREEN = { list_enter, list_input, list_draw, list_draw_top, &CTL_PBS_LIST, NULL };



static void on_groups(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	if (seq != s_seqG) return;
	s_seqG = 0;
	int n = status == 200 ? pbs_parse_groups(body, len, s_g, PBS_MAX_GROUPS, NULL) : -1;
	if (n < 0) { s_failG = !s_haveG; return; }
	s_nG = n;
	s_haveG = true;
	s_failG = false;
	wl_set_count(&s_gl, s_nG, GROUP_ROWS);
}

static void on_snaps(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	if (seq != s_seqS) return;
	s_seqS = 0;
	if (status == 200 && s_haveG) pbs_apply_snapshots(body, len, s_g, s_nG, NULL);
}

static void on_gc(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	if (seq != s_seqGc) return;
	s_seqGc = 0;
	PbsGc g;
	if (status == 200 && pbs_parse_gc(body, len, &g, NULL)) { s_gc = g; s_haveGc = true; }
}


static void fetch(void)
{
	char p[128];
	s_fetchAt = osGetTime();
	s_fetchDone = actions_done_gen();
	if (pbs_path_store(p, sizeof p, s_store, "groups")) s_seqG = live_get(JOB_FETCH, p, on_groups);
	if (pbs_path_store(p, sizeof p, s_store, "snapshots")) s_seqS = live_get(JOB_FETCH, p, on_snaps);
	if (pbs_path_store(p, sizeof p, s_store, "gc")) s_seqGc = live_get(JOB_FETCH, p, on_gc);
}

static void open_store(const char *name)
{
	if (!pbs_store_ok(name)) return;
	snprintf(s_store, sizeof s_store, "%s", name);
	s_nG = 0;
	s_haveG = s_failG = s_haveGc = false;
	memset(&s_gc, 0, sizeof s_gc);
	memset(&s_gl, 0, sizeof s_gl);
	s_fetchEpoch = live_epoch();
	fetch();
	ui_push(&PBS_STORE_SCREEN);
}

static bool online_now(void)
{
	LiveState st;
	live_state(&st);
	return st.running && st.online == WORKER_OK;
}

static void ask(PvAction a)
{
	if (!find_store(s_store)) { w_toast(T("pbs.store_gone"), W_WARN); audio_play(SFX_ALERT); return; }
	if (!online_now()) { w_toast(T("act.offline"), W_WARN); audio_play(SFX_ALERT); return; }
	s_act = a;
	s_confirmAt = w_now();
	audio_play(SFX_SELECT);
	ui_push(&PBS_CONFIRM_SCREEN);
}

static void store_menu_pick(int id) { ask((PvAction)id); }

static void store_input(u32 down, u32 held, float now)
{
	(void)now;
	if (s_fetchEpoch != live_epoch()) { ui_pop(); return; }
	wl_set_count(&s_gl, s_nG, GROUP_ROWS);
	u64 t = osGetTime();
	bool idle = !s_seqG && !s_seqS && !s_seqGc;
	if (idle && online_now() && (t - s_fetchAt > REFETCH_MS || s_fetchDone != actions_done_gen() || (!s_haveG && t - s_fetchAt > 5000)))
		fetch();
	if (ctl_down(&CTL_PBS_STORE, CB_B, down)) { audio_play(SFX_BACK); ui_pop(); return; }
	if (ctl_down(&CTL_PBS_STORE, CB_X, down)) { ask(PVA_VERIFY); return; }
	if (ctl_down(&CTL_PBS_STORE, CB_R, down)) { fetch(); audio_play(SFX_SELECT); }
	if (ctl_down(&CTL_PBS_STORE, CB_START, down)) {
		SheetItem it[2] = { { "btn.verify", PVA_VERIFY, true, false }, { "btn.gc", PVA_GC, true, false } };
		sheet_open(s_store, it, 2, store_menu_pick);
		return;
	}
	if (wl_keys(&s_gl, down, held, GROUP_ROWS)) audio_play(SFX_MOVE);
}

static const char *group_badge(const char *type) { return !strcmp(type, "vm") ? "VM" : !strcmp(type, "ct") ? "CT" : T("pbs.host"); }

static u32 verify_color(PbsVerify v) { return v == PBS_VERIFY_OK ? COL_OK : v == PBS_VERIFY_FAILED ? COL_DOWN : COL_DIM; }

static void store_draw(float now, float a)
{
	(void)now;
	dk_header(s_store, a);
	float y = DK_TOP;
	char v[96];
	if (s_haveG) {
		int snaps = 0;
		for (int i = 0; i < s_nG; i++) snaps += s_g[i].count;
		snprintf(v, sizeof v, T("pbs.groups_fmt"), s_nG, snaps);
	} else snprintf(v, sizeof v, "%s", T("pbs.groups"));
	r_ui_str("pbs.groups_fmt", NULL, v, DK_M, y, r_alpha(COL_MUT, a), AL_LEFT);
	float y0 = DK_TOP + 22.f;
	if (!s_haveG) {
		if (s_failG) dk_empty(T("pbs.groups_failed"), 110.f, a);
		else dk_skeleton_rows(y0, 4, a);
	} else if (!s_nG) {
		dk_empty(T("pbs.no_groups"), 104.f, a);
		r_ui("pbs.no_groups2", NULL, 160.f, 128.f, r_alpha(COL_MUT, a), AL_CENTER);
	} else {
		const float xCount = DK_M + DK_W - 8.f;
		for (int r = 0; r < GROUP_ROWS; r++) {
			int i = s_gl.top + r;
			if (i >= s_nG) break;
			const PbsGroup *g = &s_g[i];
			float ry = y0 + DK_ROWH * (float)r;
			if (i == s_gl.sel) {
				r_round(DK_M, ry, DK_W, DK_ROWH - 2.f, 4.f, r_alpha(COL_PANEL_HI, a));
				r_rect(DK_M, ry + 5.f, 3.f, DK_ROWH - 12.f, r_alpha(COL_ACCENT, a));
			}
			r_circle(DK_M + 10.f, ry + 11.f, 3.5f, r_alpha(verify_color(g->lastVerify), a));
			w_badge(DK_M + 18.f, ry + 3.f, group_badge(g->type), !strcmp(g->type, "vm") ? COL_VM : !strcmp(g->type, "ct") ? COL_CT : COL_MUT);
			snprintf(v, sizeof v, T(g->count == 1 ? "pbs.snaps_1" : "pbs.snaps_n"), g->count);
			float cw = r_ui_str(g->count == 1 ? "pbs.snaps_1" : "pbs.snaps_n", NULL, v, xCount, ry + 5.f, r_alpha(COL_MUT, a), AL_RIGHT);
			if (g->comment[0]) snprintf(v, sizeof v, "%s \xC2\xB7 %s", g->id, g->comment);
			else snprintf(v, sizeof v, "%s", g->id);
			r_text_data(F_BODY, v, DK_M + 60.f, ry + 5.f, TS_MIN, r_alpha(COL_TXT, a), AL_LEFT, xCount - cw - 8.f - (DK_M + 60.f),
			            i == s_gl.sel);
		}
		wl_scrollbar(&s_gl, 320.f - 6.f, y0, DK_ROWH * GROUP_ROWS, GROUP_ROWS, a);
		int before = s_gl.sel;
		wl_touch(&s_gl, DK_M, y0, DK_W, DK_ROWH, GROUP_ROWS, a);
		if (s_gl.sel != before) audio_play(SFX_MOVE);
	}
	w_hints_ctl(&CTL_PBS_STORE, 0, a);
}

static void kv(float y, const char *k, const char *v, u32 c, float a)
{
	r_text_fit(F_BODY, k, 24.f, y, TS_MIN, r_alpha(COL_MUT, a), AL_LEFT, 140.f);
	r_text_data(F_BODY, v, 168.f, y, TS_MIN, r_alpha(c, a), AL_LEFT, 208.f, true);
}

static void store_draw_top(float now, float a)
{
	(void)now;
	if (a <= 0.f) return;
	w_statusbar(a);
	w_alpha(a);
	w_card(16.f, 32.f, 368.f, 192.f, 1.f);
	w_depth_push(1.f);
	const PbsStore *st = find_store(s_store);
	const float x = 24.f, w = 352.f;
	r_text_data(F_TITLE, s_store, x, 40.f, TS_TITLE, r_alpha(COL_TXT, a), AL_LEFT, w - 140.f, true);
	if (!st) {
		if (live_have()) r_ui("pbs.store_gone", NULL, x, 90.f, r_alpha(COL_MUT, a), AL_LEFT);
		else { w_skeleton(x, 90.f, w, 14.f); w_skeleton(x, 114.f, w * 0.6f, 14.f); }
		w_depth_pop();
		w_alpha(1.f);
		return;
	}
	float va = a * live_fade();
	char v[96], b1[16], b2[16];
	const char *chip = st->error ? T("pbs.error") : st->maintenance[0] ? T("pbs.maint") : T("sto.active");
	w_chip(x + w, 40.f, chip, r_alpha(store_color(st), a), AL_RIGHT, WG_CHIP_MAX);
	store_used(st, v, sizeof v);
	w_alpha(va);
	w_gauge(x, 66.f, w, pbs_store_frac(st), T("col.usage"), v);
	w_alpha(a);

	float y = 100.f;

	uint32_t now2 = now_epoch();
	pv_fmt_bytes(st->avail, b1, sizeof b1);
	if (st->fullDate > 0 && now2 && st->fullDate > (int64_t)now2) {
		int days = (int)((st->fullDate - (int64_t)now2) / 86400);
		snprintf(v, sizeof v, T("pbs.avail_full"), b1, days);
	} else snprintf(v, sizeof v, "%s", st->error ? "-" : b1);
	kv(y, T("pbs.avail"), v, COL_TXT, va);
	y += 21.f;

	u32 c;
	const char *vk = verify_state(st->store, v, sizeof v, &c);
	if (vk) {
		r_ui("pbs.verify", NULL, 24.f, y, r_alpha(COL_MUT, va), AL_LEFT);
		r_ui(vk, "kv", 168.f, y, r_alpha(c, va), AL_LEFT);
	} else kv(y, T("pbs.verify"), v, c, va);
	y += 21.f;


	const PbsGc *g = s_haveGc ? &s_gc : &st->gc;
	int k = pbs_last_task(live_pbs(), st->store, PBS_K_GC);
	if (k >= 0) {
		const PbsTask *t = &live_pbs()->tasks[k];
		char ag[24];
		ago(t->start, ag, sizeof ag);
		snprintf(v, sizeof v, "%s \xC2\xB7 %s", task_state_text(t->state), ag);
		c = task_color(t->state);
	} else if (g->lastEnd) {
		char ag[24];
		ago(g->lastEnd, ag, sizeof ag);
		snprintf(v, sizeof v, "%s \xC2\xB7 %s", g->lastState[0] ? g->lastState : "-", ag);
		c = !strcmp(g->lastState, "ok") ? COL_OK : COL_WARN;
	} else {
		snprintf(v, sizeof v, "%s", T(g->upid[0] ? "pbs.gc_done" : "pbs.gc_never"));
		c = COL_DIM;
	}
	kv(y, T("pbs.gc"), v, c, va);
	y += 21.f;
	if (g->known && (g->removedBytes || g->pendingBytes)) {
		pv_fmt_bytes(g->removedBytes, b1, sizeof b1);
		pv_fmt_bytes(g->pendingBytes, b2, sizeof b2);
		snprintf(v, sizeof v, T("pbs.gc_bytes"), b1, b2);
		kv(y, "", v, COL_MUT, va);
		y += 21.f;
	}
	if (s_haveGc && s_gc.schedule[0]) { kv(y, T("pbs.schedule"), s_gc.schedule, COL_TXT, va); y += 21.f; }


	if (s_haveG && s_nG && s_gl.sel < s_nG && y <= 184.f) {
		const PbsGroup *gr = &s_g[s_gl.sel];
		char ag[24];
		ago(gr->last, ag, sizeof ag);
		const char *vs = T(gr->lastVerify == PBS_VERIFY_OK ? "pbs.v_ok" : gr->lastVerify == PBS_VERIFY_FAILED ? "pbs.v_failed" : "pbs.v_none");
		snprintf(v, sizeof v, "%s %s \xC2\xB7 %s \xC2\xB7 %s", group_badge(gr->type), gr->id, ag, vs);
		kv(184.f, T("pbs.last_backup"), v, gr->lastVerify == PBS_VERIFY_FAILED ? COL_DOWN : COL_TXT, va);
		if (gr->owner[0]) r_text_data(F_BODY, gr->owner, x + w, 204.f, TS_MIN, r_alpha(COL_MUT, a), AL_RIGHT, w, true);
	}
	w_depth_pop();
	w_alpha(1.f);
}

const Screen PBS_STORE_SCREEN = { NULL, store_input, store_draw, store_draw_top, &CTL_PBS_STORE, NULL };



static void start_task(void)
{
	char p[128];
	if (!pbs_path_store(p, sizeof p, s_store, s_act == PVA_VERIFY ? "verify" : "gc")) { w_toast(T("act.invalid"), W_ERROR); return; }
	if (actions_send(s_act, 0, s_store, "POST", p, NULL)) ui_pop();
}

static void confirm_input(u32 down, u32 held, float now)
{
	(void)held;
	if (ctl_down(&CTL_PBS_CONFIRM, CB_B, down)) { audio_play(SFX_BACK); ui_pop(); return; }
	if (ctl_down(&CTL_PBS_CONFIRM, CB_A, down) && now - s_confirmAt > CONFIRM_GUARD_S) start_task();
}

static void big_button(float x, float y, float w, float h, const char *label, u32 fill, u32 fg, u32 key, float a)
{
	r_round(x, y, w, h, 8.f, r_alpha(fill, a));
	r_text_fit(F_BODY, label, x + w / 2.f, y + (h - TS_BODY) / 2.f + 2.f, TS_BODY, r_alpha(fg, a), AL_CENTER, w - 16.f);
	if (w_hit(x, y, w, h, a)) w_press(key);
}

static void confirm_draw(float now, float a)
{
	(void)now;
	bool verify = s_act == PVA_VERIFY;
	dk_header(T(verify ? "act.verify" : "act.gc"), a);
	char q[128];
	snprintf(q, sizeof q, T(verify ? "pbs.q_verify" : "pbs.q_gc"), s_store);
	r_ui_str(verify ? "pbs.q_verify" : "pbs.q_gc", NULL, q, 160.f, 44.f, r_alpha(COL_TXT, a), AL_CENTER);
	r_ui(verify ? "pbs.d_verify" : "pbs.d_gc", NULL, 160.f, 88.f, r_alpha(COL_MUT, a), AL_CENTER);
	r_ui(verify ? "pbs.n_verify" : "pbs.n_gc", NULL, 160.f, 126.f, r_alpha(COL_MUT, a), AL_CENTER);
	big_button(DK_M, 160.f, 136.f, 40.f, T("btn.cancel"), COL_PANEL_HI, COL_TXT, KEY_B, a);
	big_button(DK_M + DK_W - 136.f, 160.f, 136.f, 40.f, T("pbs.start"), COL_ACCENT, COL_ON_ACCENT, KEY_A, a);
	w_hints_ctl(&CTL_PBS_CONFIRM, 0, a);
}

static void confirm_draw_top(float now, float a) { store_draw_top(now, a); }

const Screen PBS_CONFIRM_SCREEN = { NULL, confirm_input, confirm_draw, confirm_draw_top, &CTL_PBS_CONFIRM, NULL };
