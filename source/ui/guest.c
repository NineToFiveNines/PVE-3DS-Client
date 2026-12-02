// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z







#include <stdio.h>
#include <string.h>
#include "actions.h"
#include "cfgedit.h"
#include "sheet.h"
#include "worker.h"
#include "anim.h"
#include "audio.h"
#include "console.h"
#include "dash.h"
#include "dashkit.h"
#include "flavor.h"
#include "i18n.h"
#include "live.h"
#include "pve_action.h"
#include "pve_detail.h"
#include "pve_paths.h"
#include "render.h"

#define TIMEOUT_MS 20000
#define SNAP_ROWS  5
#define SNAP_ROWH  26.f
#define MAX_SNAPS  32

enum { GT_SUMMARY, GT_CONFIG, GT_SNAPS, GT_COUNT };


typedef struct { int seq; u64 at; bool have, failed; long status; } Req;

static int      s_vmid;
static char     s_node[32];
static PvType   s_type;
static int      s_tab;
static bool     s_hour;

static Req      s_cfgReq, s_curReq, s_snapReq, s_rrdReq;
static PvConfig s_cfg;
static PvSnap   s_snaps[MAX_SNAPS];
static int      s_nSnaps;
static PvRrd    s_rrd;
static WList    s_snapL;
static uint32_t s_doneSeen;



static bool req_done(Req *r, int seq, long status)
{
	if (seq != r->seq) return false;
	r->seq = 0;
	r->status = status;
	return true;
}

static void on_cfg(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	if (!req_done(&s_cfgReq, seq, status)) return;
	static PvConfig c;
	if (status == 200 && pv_parse_config(body, len, &c, NULL)) {
		s_cfg = c;
		s_cfgReq.have = true;
		s_cfgReq.failed = false;
		cfgedit_on_config(body, len);
	} else s_cfgReq.failed = true;
}


static void on_cur(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	if (!req_done(&s_curReq, seq, status)) return;
	if (status == 200) { s_curReq.have = true; cfgedit_on_current(body, len); }
	else s_curReq.failed = true;
}

static void on_snaps(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	if (!req_done(&s_snapReq, seq, status)) return;
	PvSnap tmp[MAX_SNAPS];
	int n = status == 200 ? pv_parse_snapshots(body, len, tmp, MAX_SNAPS, NULL) : -1;
	if (n >= 0) { memcpy(s_snaps, tmp, sizeof tmp[0] * (size_t)n); s_nSnaps = n; s_snapReq.have = true; s_snapReq.failed = false; }
	else s_snapReq.failed = true;
}

static void on_rrd(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	if (!req_done(&s_rrdReq, seq, status)) return;
	if (status == 200 && pv_parse_rrd(body, len, &s_rrd, NULL)) { s_rrdReq.have = true; s_rrdReq.failed = false; w_spark_invalidate(); }
	else s_rrdReq.failed = true;
}

static void ask_one(Req *r, JobKind k, const char *suffix, const char *query, LiveCb cb)
{
	u64 now = osGetTime();
	if (r->seq && now - r->at > TIMEOUT_MS) { r->seq = 0; r->failed = true; }
	if (r->seq || r->have || r->failed) return;
	char path[160];
	if (!pv_path_guest(path, sizeof path, s_node, s_type, s_vmid, suffix)) { r->failed = true; return; }
	if (query) strncat(path, query, sizeof path - strlen(path) - 1);
	r->seq = live_get(k, path, cb);
	r->at = now;
}

static void ask(void)
{
	LiveState st;
	live_state(&st);
	if (!st.running || st.online != WORKER_OK || !s_node[0]) return;
	ask_one(&s_cfgReq, JOB_FETCH, "config", NULL, on_cfg);
	if (s_cfgReq.have) ask_one(&s_curReq, JOB_FETCH, "config", "?current=1", on_cur);
	ask_one(&s_snapReq, JOB_FETCH, "snapshot", NULL, on_snaps);
	ask_one(&s_rrdReq, JOB_RRD, "rrddata", "?timeframe=hour&cf=AVERAGE", on_rrd);
}

static void reload(void)
{
	memset(&s_cfgReq, 0, sizeof s_cfgReq);
	memset(&s_curReq, 0, sizeof s_curReq);
	memset(&s_snapReq, 0, sizeof s_snapReq);
	memset(&s_rrdReq, 0, sizeof s_rrdReq);
}


static const PvGuest *guest(void)
{
	int i = live_find_guest(s_vmid);
	if (i < 0) return NULL;
	const PvGuest *g = &live_cluster()->guests[i];
	if (strcmp(g->node, s_node) || g->type != s_type) {
		snprintf(s_node, sizeof s_node, "%s", g->node);
		s_type = g->type;
		cfgedit_reset(s_node, s_type, s_vmid);
		reload();
	}
	return g;
}

void guest_open(int vmid)
{
	s_vmid = vmid;
	s_node[0] = 0;
	s_tab = GT_SUMMARY;
	s_hour = false;
	s_nSnaps = 0;
	s_doneSeen = actions_done_gen();
	memset(&s_snapL, 0, sizeof s_snapL);
	cfgedit_reset("", PV_QEMU, vmid);
	reload();
	live_focus(vmid);
	guest();
}





static bool console_possible(const PvGuest *g)
{
	if (!g || strcmp(g->status, "running")) return false;
	return g->type == PV_LXC || (s_cfgReq.have && s_cfg.serial >= 0);
}

static void open_console(const PvGuest *g)
{
	if (!g) return;
	if (strcmp(g->status, "running")) { w_toast(T("con.not_running"), W_INFO); audio_play(SFX_ALERT); return; }
	if (g->type == PV_QEMU && !s_cfgReq.have) { w_toast(T("con.wait_cfg"), W_INFO); audio_play(SFX_ALERT); return; }
	if (g->type == PV_QEMU && s_cfg.serial < 0) { w_toast(T("con.no_serial"), W_WARN); audio_play(SFX_ALERT); return; }
	audio_play(SFX_SELECT);
	console_open_guest(g->node, g->type, s_vmid, g->name, g->type == PV_QEMU ? s_cfg.serial : 0);
	ui_push(&CONSOLE_SCREEN);
}

static const CtlMap *guest_ctl(void)
{
	static const CtlMap *const M[GT_COUNT] = { &CTL_GUEST_SUMMARY, &CTL_GUEST_CONFIG, &CTL_GUEST_SNAPS };
	return M[s_tab];
}


enum { SN_ROLLBACK, SN_DELETE, SN_INFO };
static char s_snapName[41];

static void snap_info(const PvSnap *sn)
{
	uint32_t now = 0;
	int tz = 0;
	char when[24] = "-";
	if (live_server_time(&now, &tz)) pv_fmt_clock(sn->time, tz, now, when, sizeof when);
	const char *k[5] = { T("act.snapshot_name"), T("snap.date"), T("snap.parent"), T("snap.ram"), T("snap.notes") };
	const char *v[5] = { sn->name, when, sn->parent[0] ? sn->parent : "-", T(sn->vmstate ? "set.on" : "set.off"),
	                     sn->desc[0] ? sn->desc : "-" };
	sheet_info(sn->name, k, v, 5);
}

static void snap_pick(int id)
{
	const PvSnap *sn = NULL;
	for (int i = 0; i < s_nSnaps; i++)
		if (!strcmp(s_snaps[i].name, s_snapName)) sn = &s_snaps[i];
	if (!sn) return;
	if (id == SN_ROLLBACK) actions_begin_snap(PVA_ROLLBACK, s_vmid, sn->name);
	else if (id == SN_DELETE) actions_begin_snap(PVA_SNAPDEL, s_vmid, sn->name);
	else snap_info(sn);
}

static void snap_menu(void)
{
	if (!s_nSnaps || s_snapL.sel >= s_nSnaps) return;
	snprintf(s_snapName, sizeof s_snapName, "%s", s_snaps[s_snapL.sel].name);
	SheetItem it[3] = {
		{ "snap.restore", SN_ROLLBACK, true, true },
		{ "snap.delete", SN_DELETE, true, true },
		{ "snap.info", SN_INFO, true, false },
	};
	sheet_open(s_snapName, it, 3, snap_pick);
}

static void input(u32 down, u32 held, float now)
{
	(void)now;
	const PvGuest *g = guest();
	if (s_doneSeen != actions_done_gen()) { s_doneSeen = actions_done_gen(); reload(); }
	if (cfgedit_take_reload()) { memset(&s_cfgReq, 0, sizeof s_cfgReq); memset(&s_curReq, 0, sizeof s_curReq); }
	ask();
	const CtlMap *m = guest_ctl();
	if (ctl_down(m, CB_B, down)) {
		if (cfgedit_unsent()) w_toast(T("cfe.kept"), W_INFO);
		audio_play(SFX_BACK);
		live_focus(0);
		ui_pop();
		return;
	}
	if (ctl_down(m, CB_L, down)) { s_tab = (s_tab + 1) % GT_COUNT; audio_play(SFX_TAB); return; }
	if (ctl_down(m, CB_R, down)) { reload(); worker_refresh_now(); audio_play(SFX_SELECT); }
	if (ctl_down(m, CB_START, down) && g) { audio_play(SFX_SELECT); actions_open(s_vmid); return; }
	switch (s_tab) {
	case GT_SUMMARY:
		if (ctl_down(m, CB_LEFTRIGHT, down)) { s_hour = !s_hour; audio_play(SFX_TAB); }
		if (ctl_down(m, CB_X, down) && g) open_console(g);
		break;
	case GT_CONFIG:
		cfgedit_input(down, held);
		break;
	case GT_SNAPS:
		wl_set_count(&s_snapL, s_snapReq.have ? s_nSnaps : 0, SNAP_ROWS);
		if (wl_keys(&s_snapL, down, held, SNAP_ROWS)) audio_play(SFX_MOVE);
		if (ctl_down(m, CB_A, down)) snap_menu();
		if (ctl_down(m, CB_X, down) && g) { audio_play(SFX_SELECT); actions_begin(PVA_SNAPSHOT, s_vmid); }
		break;
	}
}



static void req_state(const Req *r, float y, float a)
{
	if (r->failed) {
		const char *k = r->status == 403 ? "guest.denied" : "guest.failed";
		dk_empty(T(k), y, a);
	} else {
		w_alpha(a);
		w_skeleton(DK_M, y, DK_W, 14.f);
		w_skeleton(DK_M, y + 24.f, DK_W * 0.7f, 14.f);
		w_alpha(1.f);
	}
}


static void draw_summary(const PvGuest *g, float a)
{
	char up[24], cpu[48], mem[48], disk[48];
	bool run = g && !strcmp(g->status, "running");
	if (run) pv_fmt_uptime(g->uptime, up, sizeof up); else snprintf(up, sizeof up, "-");
	snprintf(cpu, sizeof cpu, "-");
	if (g) {
		char p[16];
		dk_pct(run ? g->cpu : -1.f, p, sizeof p);
		snprintf(cpu, sizeof cpu, T("guest.cpu_fmt"), p, g->maxcpu);
	}
	dk_used(g ? g->mem : 0, g ? g->maxmem : 0, mem, sizeof mem);
	dk_used(g ? g->disk : 0, g ? g->maxdisk : 0, disk, sizeof disk);
	static const char *const K[5] = { "guest.status", "node.uptime", "ov.cpu", "ov.memory", "guest.bootdisk" };
	const char *v[5] = { g ? dk_guest_status(g) : "-", up, cpu, run ? mem : "-", g && g->maxdisk ? disk : "-" };
	float va = a * live_fade();
	for (int i = 0; i < 5; i++) {
		float ry = DK_BODY_Y + 2.f + 21.f * (float)i;
		r_ui(K[i], "kv", DK_M, ry, r_alpha(COL_MUT, a), AL_LEFT);
		r_text_data(F_BODY, v[i], DK_M + 140.f, ry, TS_MIN, r_alpha(i == 0 && g ? dk_guest_color(g) : COL_TXT, i ? va : a), AL_LEFT,
		            DK_W - 140.f, true);
	}
	if (!g) return;

	const float by = 176.f, bh = 24.f, bw = DK_W / 2.f - 4.f;
	w_button(DK_M, by, bw, bh, T("btn.actions"), false, KEY_START, a);
	bool con = console_possible(g);
	r_round(DK_M + DK_W / 2.f + 4.f, by, bw, bh, bh / 2.f, r_alpha(con ? COL_ACCENT : COL_BORDER, a));
	r_ui("btn.console", "button", DK_M + DK_W * 0.75f + 2.f, by + 5.f, r_alpha(con ? COL_ON_ACCENT : COL_MUT, a), AL_CENTER);
	if (w_hit(DK_M + DK_W / 2.f + 4.f, by, bw, bh, a)) w_press(KEY_X);
}

static void draw_config(float a)
{
	if (!cfgedit_ready()) { req_state(&s_cfgReq, 80.f, a); return; }
	cfgedit_draw(DK_BODY_Y + 2.f, a);
}

static void draw_snaps(float a)
{
	if (!s_snapReq.have) { req_state(&s_snapReq, 80.f, a); return; }
	if (!s_nSnaps) { dk_empty(T("guest.no_snaps"), 100.f, a); return; }
	wl_set_count(&s_snapL, s_nSnaps, SNAP_ROWS);
	const float y0 = DK_BODY_Y + 2.f;
	uint32_t now = 0;
	int tz = 0;
	bool clock = live_server_time(&now, &tz);
	for (int r = 0; r < SNAP_ROWS; r++) {
		int i = s_snapL.top + r;
		if (i >= s_nSnaps) break;
		const PvSnap *sn = &s_snaps[i];
		float ry = y0 + SNAP_ROWH * (float)r;
		bool sel = i == s_snapL.sel;
		if (sel) {
			r_round(DK_M, ry, DK_W, SNAP_ROWH - 2.f, 4.f, r_alpha(COL_PANEL_HI, a));
			r_rect(DK_M, ry + 6.f, 3.f, SNAP_ROWH - 14.f, r_alpha(COL_ACCENT, a));
		}
		char when[24];
		if (clock) pv_fmt_clock(sn->time, tz, now, when, sizeof when);
		else snprintf(when, sizeof when, "-");
		float ww = r_text_fit(F_BODY, when, DK_M + DK_W - 6.f, ry + 6.f, TS_MIN, r_alpha(COL_MUT, a), AL_RIGHT, 96.f);
		r_text_data(F_BODY, sn->name, DK_M + 10.f, ry + 5.f, TS_BODY, r_alpha(COL_TXT, a), AL_LEFT, DK_W - 24.f - ww, sel);
		if (w_hit(DK_M, ry, DK_W, SNAP_ROWH - 2.f, a)) {
			if (sel) w_press(KEY_A);
			else { s_snapL.sel = i; audio_play(SFX_MOVE); }
		}
	}
	wl_scrollbar(&s_snapL, 320.f - 6.f, y0, SNAP_ROWH * SNAP_ROWS, SNAP_ROWS, a);
}

static void draw_bottom(float now, float a)
{
	(void)now;
	const PvGuest *g = guest();
	char title[96];
	if (g) snprintf(title, sizeof title, "%d \xC2\xB7 %s", s_vmid, g->name[0] ? g->name : dk_type_badge(g->type));
	else snprintf(title, sizeof title, "%d", s_vmid);
	dk_header(title, a);
	const char *tabs[GT_COUNT] = { T("tab.summary"), T("tab.config"), T("tab.snapshots") };
	int hit = w_tabs(DK_M, DK_TABS_Y, DK_W, tabs, GT_COUNT, s_tab, a);
	if (hit >= 0 && hit != s_tab) { s_tab = hit; audio_play(SFX_TAB); }
	if (!g && live_have()) dk_empty(T("guest.gone"), 110.f, a);
	else if (s_tab == GT_SUMMARY) draw_summary(g, a);
	else if (s_tab == GT_CONFIG) draw_config(a);
	else draw_snaps(a);
	u32 hide = g ? 0 : CTL_BIT(CB_START) | CTL_BIT(CB_X);
	if (s_tab == GT_SUMMARY && !console_possible(g)) hide |= CTL_BIT(CB_X);
	if (s_tab == GT_CONFIG && !cfgedit_unsent()) hide |= CTL_BIT(CB_X);
	if (s_tab == GT_SNAPS && !s_nSnaps) hide |= CTL_BIT(CB_A);
	w_hints_ctl(guest_ctl(), hide, a);
}




typedef struct { const Ring *r; const float *v; int n; } Series;

static void series(float x, float y, float w, float h, const Series *s, u32 c)
{
	if (s->r) w_spark(x, y, w, h, s->r, c);
	else w_spark_v(x, y, w, h, s->v, s->n, c);
}

static float series_last(const Series *s)
{
	if (s->r) return s->r->n ? s->r->v[(s->r->head + RING_N - 1) % RING_N] : 0.f;
	return s->n ? s->v[s->n - 1] : 0.f;
}


static void panel(float x, float y, const char *title, const char *value, const Series *s1, u32 c1, const Series *s2,
                  u32 c2, float a)
{
	const float w = 180.f, h = 64.f;
	w_card(x, y, w, h, 0.5f);
	w_depth_push(0.5f);
	r_text_fit(F_BODY, title, x + 8.f, y + 6.f, TS_MIN, r_alpha(COL_MUT, a), AL_LEFT, 80.f);
	r_text_data(F_BODY, value, x + w - 8.f, y + 6.f, TS_MIN, r_alpha(COL_TXT, a), AL_RIGHT, w - 96.f, true);
	if (!s2) series(x + 8.f, y + 26.f, w - 16.f, 32.f, s1, c1);
	else {
		series(x + 8.f, y + 26.f, w - 16.f, 14.f, s1, c1);
		series(x + 8.f, y + 44.f, w - 16.f, 14.f, s2, c2);
	}
	w_depth_pop();
}

static void draw_top(float now, float a)
{
	(void)now;
	if (a <= 0.f) return;
	w_statusbar(a);
	w_alpha(a);
	const PvGuest *g = guest();
	int gi = live_find_guest(s_vmid);


	w_card(16.f, 32.f, 368.f, 52.f, 1.f);
	w_depth_push(1.f);
	if (g) w_badge(24.f, 39.f, dk_type_badge(g->type), g->type == PV_LXC ? COL_CT : COL_VM);
	char t[96];
	snprintf(t, sizeof t, "%d", s_vmid);
	float iw = r_text_fit(F_TITLE, t, 66.f, 38.f, TS_TITLE, r_alpha(COL_MUT, a), AL_LEFT, 80.f);
	float cw = g ? w_chip(376.f, 38.f, dk_guest_status(g), r_alpha(dk_guest_color(g), a), AL_RIGHT, WG_CHIP_MAX) : 0.f;
	if (!g) r_ui(live_have() ? "guest.gone" : "live.no_data", "title", 74.f + iw, 38.f, r_alpha(COL_TXT, a), AL_LEFT);
	else r_text_data(F_TITLE, g->name, 74.f + iw, 38.f, TS_TITLE, r_alpha(COL_TXT, a),
	                 AL_LEFT, 376.f - cw - 8.f - (74.f + iw), true);
	if (g) {
		char up[24], line[160];
		if (!strcmp(g->status, "running")) pv_fmt_uptime(g->uptime, up, sizeof up);
		else snprintf(up, sizeof up, "-");
		snprintf(line, sizeof line, T("guest.line"), g->node, up);
		float lw = r_ui_str("guest.line", NULL, line, 24.f, 64.f, r_alpha(COL_MUT, a), AL_LEFT);
		if (g->lock[0]) {
			char lk[48];
			snprintf(lk, sizeof lk, T("guest.locked"), g->lock);
			lw += 8.f + r_ui_str("guest.locked", NULL, lk, 24.f + lw + 8.f, 64.f, r_alpha(COL_WARN, a), AL_LEFT);
		}
		if (g->tags[0]) r_text_data(F_BODY, g->tags, 376.f, 64.f, TS_MIN, r_alpha(COL_ACCENT_HI, a), AL_RIGHT, 352.f - lw - 16.f, true);
	}
	w_depth_pop();


	if (s_tab == GT_CONFIG && cfgedit_ready()) {
		w_card(16.f, 92.f, 368.f, 132.f, 0.5f);
		w_depth_push(0.5f);
		cfgedit_draw_top(32.f, 104.f, 336.f, a);
		w_depth_pop();
		w_alpha(1.f);
		return;
	}
	if (s_tab == GT_SNAPS && s_snapReq.have && s_nSnaps && s_snapL.sel < s_nSnaps) {
		const PvSnap *sn = &s_snaps[s_snapL.sel];
		w_card(16.f, 92.f, 368.f, 132.f, 0.5f);
		w_depth_push(0.5f);
		r_text_data(F_BODY, sn->name, 32.f, 104.f, TS_BODY, r_alpha(COL_TXT, a), AL_LEFT, 336.f, true);
		char d[200];
		if (sn->parent[0]) {
			snprintf(d, sizeof d, T("guest.snap_parent"), sn->parent, sn->desc[0] ? sn->desc : "-");
			r_ui_str("guest.snap_parent", NULL, d, 32.f, 130.f, r_alpha(COL_MUT, a), AL_LEFT);
		} else if (sn->desc[0]) r_text_box(F_BODY, sn->desc, 32.f, 130.f, TS_MIN, r_alpha(COL_MUT, a), AL_LEFT, 336.f, 4);
		else r_ui("guest.no_desc", NULL, 32.f, 130.f, r_alpha(COL_MUT, a), AL_LEFT);
		if (sn->vmstate) w_badge(348.f, 102.f, "RAM", COL_VM);
		w_depth_pop();
		w_alpha(1.f);
		return;
	}


	float va = a * live_fade();
	bool hour = s_hour && s_rrdReq.have;
	Series sr[6];
	memset(sr, 0, sizeof sr);
	if (hour) {
		const float *src[6] = { s_rrd.cpu, s_rrd.mem, s_rrd.netin, s_rrd.netout, s_rrd.diskread, s_rrd.diskwrite };
		for (int k = 0; k < 6; k++) { sr[k].v = src[k]; sr[k].n = s_rrd.n; }
	} else {
		sr[0].r = live_guest_cpu(gi);
		sr[1].r = live_guest_mem(gi);
		for (int k = 0; k < LIVE_RATES; k++) sr[2 + k].r = live_focus_ring(k);
	}
	char v[64], r1[24], r2[24];
	bool run = g && !strcmp(g->status, "running");
	dk_pct(run ? g->cpu : -1.f, v, sizeof v);
	w_alpha(va);
	panel(16.f, 92.f, T("ov.cpu"), v, &sr[0], r_alpha(COL_ACCENT, va), NULL, 0, va);
	dk_pct(run && g->maxmem ? (float)((double)g->mem / (double)g->maxmem) : -1.f, v, sizeof v);
	panel(204.f, 92.f, T("ov.memory"), v, &sr[1], r_alpha(COL_VM, va), NULL, 0, va);

	pv_fmt_rate(series_last(&sr[2]), r1, sizeof r1);
	pv_fmt_rate(series_last(&sr[3]), r2, sizeof r2);
	snprintf(v, sizeof v, "\xE2\x86\x93%s \xE2\x86\x91%s", r1, r2);
	panel(16.f, 160.f, T("guest.net"), v, &sr[2], r_alpha(COL_OK, va), &sr[3], r_alpha(COL_VM, va), va);
	pv_fmt_rate(series_last(&sr[4]), r1, sizeof r1);
	pv_fmt_rate(series_last(&sr[5]), r2, sizeof r2);
	snprintf(v, sizeof v, "R %s  W %s", r1, r2);
	panel(204.f, 160.f, T("guest.disk"), v, &sr[4], r_alpha(COL_ACCENT_HI, va), &sr[5], r_alpha(COL_WARN, va), va);
	w_alpha(a);
	const char *mode = T(s_hour ? "hist.hour" : "hist.live");
	if (s_hour && !s_rrdReq.have) mode = T(s_rrdReq.failed ? "hist.unavailable" : "hist.loading");
	r_text_fit(F_BODY, mode, 384.f, 226.f, TS_MIN, r_alpha(COL_MUT, a), AL_RIGHT, 192.f);
	if (cfgedit_pending(NULL, 0)) r_ui("cfe.pending_top", NULL, 16.f, 226.f, r_alpha(COL_WARN, a), AL_LEFT);
	w_alpha(1.f);
}

const Screen GUEST_SCREEN = { NULL, input, draw_bottom, draw_top, &CTL_GUEST_SUMMARY, guest_ctl };
