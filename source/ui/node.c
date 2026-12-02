// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z



#include <stdio.h>
#include <string.h>
#include "anim.h"
#include "audio.h"
#include "console.h"
#include "dash.h"
#include "dashkit.h"
#include "i18n.h"
#include "live.h"
#include "pve_detail.h"
#include "pve_paths.h"
#include "render.h"
#include "wizard.h"
#include "storage.h"
#include "sheet.h"
#include "worker.h"

#define ROWS        4
#define STATUS_MS   15000
#define TIMEOUT_MS  20000

static char         s_name[32];
static int          s_tab;
static GuestList    s_gl;
static StoreList    s_sl;
static PvNodeStatus s_st;
static bool         s_haveSt, s_stFail;
static int          s_stSeq;
static u64          s_stAt, s_stAsked;
static PvRrd        s_rrd;
static bool         s_haveRrd, s_rrdFail, s_hour;
static int          s_rrdSeq;
static u64          s_rrdAsked;



static void on_status(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	if (seq != s_stSeq) return;
	s_stSeq = 0;
	s_stAt = osGetTime();
	PvNodeStatus st;
	if (status == 200 && pv_parse_node_status(body, len, &st, NULL)) { s_st = st; s_haveSt = true; s_stFail = false; }
	else s_stFail = true;
}

static void on_rrd(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	if (seq != s_rrdSeq) return;
	s_rrdSeq = 0;
	if (status == 200 && pv_parse_rrd(body, len, &s_rrd, NULL)) { s_haveRrd = true; s_rrdFail = false; w_spark_invalidate(); }
	else s_rrdFail = true;
}

static void ask(void)
{
	if (!pv_safe_id(s_name, 31)) return;
	LiveState st;
	live_state(&st);
	if (!st.running || st.online != WORKER_OK) return;
	u64 now = osGetTime();
	char path[128];
	if (s_stSeq && now - s_stAsked > TIMEOUT_MS) { s_stSeq = 0; s_stFail = true; }
	if (!s_stSeq && (!s_stAt || now - s_stAt > STATUS_MS)) {
		snprintf(path, sizeof path, "/api2/json/nodes/%s/status", s_name);
		s_stSeq = live_get(JOB_FETCH, path, on_status);
		s_stAsked = now;
		if (!s_stSeq) s_stAt = now;
	}
	if (s_rrdSeq && now - s_rrdAsked > TIMEOUT_MS) { s_rrdSeq = 0; s_rrdFail = true; }
	if (!s_haveRrd && !s_rrdFail && !s_rrdSeq) {
		snprintf(path, sizeof path, "/api2/json/nodes/%s/rrddata?timeframe=hour&cf=AVERAGE", s_name);
		s_rrdSeq = live_get(JOB_RRD, path, on_rrd);
		s_rrdAsked = now;
	}
}

void node_open(const char *name)
{
	snprintf(s_name, sizeof s_name, "%s", name ? name : "");
	s_tab = 0;
	gl_init(&s_gl, s_name);
	sl_init(&s_sl, s_name);
	s_haveSt = s_stFail = s_haveRrd = s_rrdFail = s_hour = false;
	s_stSeq = s_rrdSeq = 0;
	s_stAt = 0;
}



static const CtlMap *node_ctl(void) { return &CTL_NODE; }

static void open_shell(void)
{
	int ni = live_find_node(s_name);
	if (ni < 0 || !live_cluster()->nodes[ni].online) { w_toast(T("st.offline"), W_WARN); audio_play(SFX_ALERT); return; }
	audio_play(SFX_SELECT);
	console_open_node(s_name);
	ui_push(&CONSOLE_SCREEN);
}


enum { NM_SHELL, NM_NEW };
static void node_menu_pick(int id)
{
	if (id == NM_SHELL) open_shell();
	else if (id == NM_NEW) wizard_open(s_name);
}

static void input(u32 down, u32 held, float now)
{
	(void)now;
	gl_refresh(&s_gl, ROWS);
	sl_refresh(&s_sl, ROWS);
	ask();
	if (ctl_down(&CTL_NODE, CB_B, down)) { audio_play(SFX_BACK); ui_pop(); return; }
	if (ctl_down(&CTL_NODE, CB_L, down)) { s_tab ^= 1; audio_play(SFX_TAB); }
	if (ctl_down(&CTL_NODE, CB_R, down)) { worker_refresh_now(); s_stAt = 0; audio_play(SFX_SELECT); }
	if (ctl_down(&CTL_NODE, CB_LEFTRIGHT, down)) { s_hour = !s_hour; audio_play(SFX_TAB); }
	if (ctl_down(&CTL_NODE, CB_X, down)) { wizard_open(s_name); return; }
	if (ctl_down(&CTL_NODE, CB_START, down)) {
		SheetItem it[2] = { { "act.shell", NM_SHELL, true, false }, { "btn.new", NM_NEW, live_have(), false } };
		sheet_open(s_name, it, 2, node_menu_pick);
		return;
	}
	if (s_tab == 0) {
		gl_keys(&s_gl, down, held, ROWS);
		if (ctl_down(&CTL_NODE, CB_A, down) && gl_selected_vmid(&s_gl)) {
			audio_play(SFX_SELECT);
			guest_open(gl_selected_vmid(&s_gl));
			ui_push(&GUEST_SCREEN);
		}
	} else {
		sl_keys(&s_sl, down, held, ROWS);
		if (ctl_down(&CTL_NODE, CB_A, down) && sl_selected(&s_sl)) {
			audio_play(SFX_SELECT);
			storage_open(sl_selected(&s_sl)->id);
			ui_push(&STORAGE_SCREEN);
		}
	}
}



static void draw_bottom(float now, float a)
{
	(void)now;
	dk_header(s_name, a);
	const char *tabs[2] = { T("tab.guests"), T("tab.storage") };
	int hit = w_tabs(DK_M, DK_TABS_Y, DK_W, tabs, 2, s_tab, a);
	if (hit >= 0 && hit != s_tab) { s_tab = hit; audio_play(SFX_TAB); }
	LiveState st;
	live_state(&st);
	const float y = DK_BODY_Y + 4.f;
	if (!live_have()) {
		if (st.loading) dk_skeleton_rows(y + DK_HEAD_H, ROWS, a);
		else dk_empty(T("live.no_data"), 110.f, a);
	} else if (live_find_node(s_name) < 0) {
		dk_empty(T("node.gone"), 110.f, a);
	} else if (s_tab == 0) {
		if (gl_draw(&s_gl, y, ROWS, a)) w_press(KEY_A);
		if (!s_gl.l.n) dk_empty(T("dash.no_guests"), 110.f, a);
	} else {
		if (sl_draw(&s_sl, y, ROWS, a)) w_press(KEY_A);
		if (!s_sl.l.n) dk_empty(T("dash.no_storage"), 110.f, a);
	}
	w_hints_ctl(&CTL_NODE, live_have() ? 0 : CTL_BIT(CB_A), a);
}



static void info_card(float a, const PvNode *n)
{
	const float X = 16.f, W = 152.f, x = X + 8.f, w = W - 16.f;
	w_card(X, 32.f, W, 192.f, 0.5f);
	w_depth_push(0.5f);
	r_circle(x + 4.f, 47.f, 4.f, r_alpha(n && n->online ? COL_OK : COL_DOWN, a));
	r_text_data(F_TITLE, s_name, x + 14.f, 38.f, TS_TITLE, r_alpha(COL_TXT, a), AL_LEFT, w - 14.f, true);
	r_rect(X + 1.f, 60.f, W - 2.f, 1.f, r_alpha(COL_BORDER, a));
	char up[24], load[48], cpu[96];
	if (n && n->online) pv_fmt_uptime(n->uptime, up, sizeof up);
	else snprintf(up, sizeof up, "%s", T("st.offline"));
	const char *k[5] = { T("node.uptime"), T("node.version"), T("node.kernel"), T("node.cpus"), T("node.load") };
	const char *v[5] = { up, "-", "-", "-", "-" };
	if (s_haveSt) {
		v[1] = s_st.pveVersion[0] ? s_st.pveVersion : "-";
		v[2] = s_st.kernel[0] ? s_st.kernel : "-";
		snprintf(cpu, sizeof cpu, T("node.cpu_fmt"), s_st.cpus, s_st.sockets);
		v[3] = cpu;
		snprintf(load, sizeof load, "%.2f  %.2f  %.2f", (double)s_st.load[0], (double)s_st.load[1], (double)s_st.load[2]);
		v[4] = load;
	}

	for (int i = 0; i < 5; i++) {
		float ry = 66.f + 31.f * (float)i;
		r_text_fit(F_BODY, k[i], x, ry, TS_MIN, r_alpha(COL_MUT, a), AL_LEFT, w);
		if (i > 0 && !s_haveSt && !s_stFail) w_skeleton(x, ry + 15.f, w * 0.7f, 12.f);
		else r_text_data(F_BODY, v[i], x, ry + 15.f, TS_MIN, r_alpha(COL_TXT, a), AL_LEFT, w, true);
	}
	w_depth_pop();
}

static void usage_card(float a, const PvNode *n)
{
	const float X = 176.f, W = 208.f, x = X + 8.f, w = W - 16.f;
	w_card(X, 32.f, W, 192.f, 1.f);
	w_depth_push(1.f);
	float va = a * live_fade();
	bool on = n && n->online;
	char v[48];
	w_alpha(va);
	dk_pct(on ? n->cpu : -1.f, v, sizeof v);
	w_gauge(x, 40.f, w, on ? n->cpu : -1.f, T("ov.cpu"), v);
	dk_used(on ? n->mem : 0, on ? n->maxmem : 0, v, sizeof v);
	w_gauge(x, 70.f, w, on && n->maxmem ? (float)((double)n->mem / (double)n->maxmem) : -1.f, T("ov.memory"), v);
	float sf = s_haveSt && s_st.swapTotal ? (float)((double)s_st.swapUsed / (double)s_st.swapTotal) : -1.f;
	dk_used(s_haveSt ? s_st.swapUsed : 0, s_haveSt ? s_st.swapTotal : 0, v, sizeof v);
	w_gauge(x, 100.f, w, sf, T("node.swap"), v);
	dk_used(on ? n->disk : 0, on ? n->maxdisk : 0, v, sizeof v);
	w_gauge(x, 130.f, w, on && n->maxdisk ? (float)((double)n->disk / (double)n->maxdisk) : -1.f, T("node.root"), v);
	w_alpha(a);

	bool hour = s_hour && s_haveRrd;
	if (s_hour && !s_haveRrd) r_ui(s_rrdFail ? "hist.unavailable" : "hist.loading", NULL, x, 162.f, r_alpha(COL_MUT, a), AL_LEFT);
	else r_ui(s_hour ? "hist.hour" : "hist.live", NULL, x, 162.f, r_alpha(COL_MUT, a), AL_LEFT);
	const float sw = w / 2.f - 4.f;
	int ni = live_find_node(s_name);
	if (hour) {
		w_spark_v(x, 182.f, sw, 34.f, s_rrd.cpu, s_rrd.n, r_alpha(COL_ACCENT, va));
		w_spark_v(x + sw + 8.f, 182.f, sw, 34.f, s_rrd.mem, s_rrd.n, r_alpha(COL_VM, va));
	} else {
		w_spark(x, 182.f, sw, 34.f, live_node_cpu(ni), r_alpha(COL_ACCENT, va));
		w_spark(x + sw + 8.f, 182.f, sw, 34.f, live_node_mem(ni), r_alpha(COL_VM, va));
	}
	w_depth_pop();
}

static void draw_top(float now, float a)
{
	(void)now;
	if (a <= 0.f) return;
	w_statusbar(a);
	w_alpha(a);
	int i = live_find_node(s_name);
	const PvNode *n = i >= 0 ? &live_cluster()->nodes[i] : NULL;
	info_card(a, n);
	usage_card(a, n);
	w_alpha(1.f);
}

const Screen NODE_SCREEN = { NULL, input, draw_bottom, draw_top, &CTL_NODE, node_ctl };
