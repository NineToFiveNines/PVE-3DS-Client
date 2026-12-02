// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#include "tasks.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "actions.h"
#include "audio.h"
#include "dash.h"
#include "dashkit.h"
#include "i18n.h"
#include "live.h"
#include "pve_detail.h"
#include "render.h"
#include "worker.h"

#define MAX_TASKS   50
#define REFRESH_MS  5000
#define TIMEOUT_MS  20000

static PvTask s_t[MAX_TASKS], s_tmp[MAX_TASKS];
static int    s_n, s_seq;
static bool   s_have, s_failed;
static u64    s_askedAt, s_gotAt;
static uint32_t s_epoch = UINT32_MAX;
static WList  s_l;
static PvTask s_detail;



static const struct { const char *type, *prefix, *key; } TYPES[] = {
	{ "qmstart", "VM", "act.start" },       { "vzstart", "CT", "act.start" },
	{ "qmstop", "VM", "act.stop" },         { "vzstop", "CT", "act.stop" },
	{ "qmshutdown", "VM", "act.shutdown" }, { "vzshutdown", "CT", "act.shutdown" },
	{ "qmreboot", "VM", "act.reboot" },     { "vzreboot", "CT", "act.reboot" },
	{ "qmreset", "VM", "act.reset" },
	{ "qmsuspend", "VM", "act.suspend" },   { "vzsuspend", "CT", "act.suspend" },
	{ "qmpause", "VM", "act.suspend" },
	{ "qmresume", "VM", "act.resume" },     { "vzresume", "CT", "act.resume" },
	{ "qmcreate", "VM", "act.create" },     { "vzcreate", "CT", "act.create" },
	{ "qmdestroy", "VM", "act.destroy" },   { "vzdestroy", "CT", "act.destroy" },
	{ "qmclone", "VM", "act.clone" },       { "vzclone", "CT", "act.clone" },
	{ "qmigrate", "VM", "act.migrate" },    { "vzmigrate", "CT", "act.migrate" },
	{ "qmsnapshot", "VM", "act.snapshot" }, { "vzsnapshot", "CT", "act.snapshot" },
	{ "qmdelsnapshot", "VM", "act.delsnapshot" }, { "vzdelsnapshot", "CT", "act.delsnapshot" },
	{ "qmrollback", "VM", "act.rollback" }, { "vzrollback", "CT", "act.rollback" },
	{ "vzdump", "", "act.backup" },         { "vncproxy", "", "act.console" },
	{ "vncshell", "", "act.shell" },        { "termproxy", "", "act.console" },
	{ "startall", "", "act.startall" },     { "stopall", "", "act.stopall" },
	{ "aptupdate", "", "act.aptupdate" },   { "download", "", "act.download" },
	{ "imgdel", "", "act.imgdel" },         { "clustercreate", "", "act.clustercreate" },
	{ "clusterjoin", "", "act.clusterjoin" },

	{ "verify", "", "act.verify" },        { "verificationjob", "", "act.verify" },
	{ "verify_group", "", "act.verify" },  { "verify_snapshot", "", "act.verify" },
	{ "garbage_collection", "", "act.gc" }, { "prune", "", "act.prune" },
	{ "prunejob", "", "act.prune" },       { "backup", "", "act.backup" },
	{ "reader", "", "act.reader" },        { "sync", "", "act.sync" },
	{ "syncjob", "", "act.sync" },         { "logrotate", "", "act.logrotate" },
};

void tasks_label(const char *type, const char *id, char *out, size_t n)
{
	for (size_t i = 0; i < sizeof TYPES / sizeof TYPES[0]; i++) {
		if (strcmp(type, TYPES[i].type)) continue;
		if (TYPES[i].prefix[0] && id[0]) snprintf(out, n, "%s %s \xC2\xB7 %s", TYPES[i].prefix, id, T(TYPES[i].key));
		else if (id[0]) snprintf(out, n, "%s \xC2\xB7 %s", T(TYPES[i].key), id);
		else snprintf(out, n, "%s", T(TYPES[i].key));
		return;
	}
	if (id[0]) snprintf(out, n, "%s \xC2\xB7 %s", type, id);
	else snprintf(out, n, "%s", type[0] ? type : "-");
}

static void task_label(const PvTask *t, char *out, size_t n) { tasks_label(t->type, t->id, out, n); }

static u32 state_color(const PvTask *t)
{
	switch (t->state) {
	case PVT_RUNNING: return COL_ACCENT;
	case PVT_OK:      return COL_OK;
	case PVT_WARN:    return COL_WARN;
	default:          return COL_DOWN;
	}
}

static const char *state_text(const PvTask *t)
{
	switch (t->state) {
	case PVT_RUNNING: return T("task.running");
	case PVT_OK:      return T("task.ok");
	case PVT_WARN:    return t->status;
	default:          return T("task.error");
	}
}

static void when(uint32_t t, char *out, size_t n)
{
	uint32_t now;
	int tz;
	if (live_server_time(&now, &tz)) pv_fmt_clock(t, tz, now, out, n);
	else snprintf(out, n, "-");
}

static void duration(const PvTask *t, char *out, size_t n)
{
	uint32_t end = t->end;
	if (t->state == PVT_RUNNING) {
		uint32_t now;
		end = live_server_time(&now, NULL) ? now : 0;
	}
	if (!end || end < t->start) { snprintf(out, n, "-"); return; }
	uint32_t d = end - t->start;
	if (d == 0) snprintf(out, n, "<1s");
	else pv_fmt_uptime(d, out, n);
}



static void on_tasks(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	if (seq != s_seq) return;
	s_seq = 0;
	s_gotAt = osGetTime();
	int n = status == 200 ? pv_parse_tasks(body, len, s_tmp, MAX_TASKS, NULL) : -1;
	if (n < 0) { s_failed = true; return; }
	memcpy(s_t, s_tmp, sizeof s_t[0] * (size_t)n);
	s_n = n;
	s_have = true;
	s_failed = false;
}

void tasks_tab_tick(bool visible)
{
	if (s_epoch != live_epoch()) {
		s_epoch = live_epoch();
		s_n = 0;
		s_have = s_failed = false;
		s_seq = 0;
		s_gotAt = 0;
		memset(&s_l, 0, sizeof s_l);
	}
	wl_set_count(&s_l, s_n, 4);
	if (!visible) return;
	LiveState st;
	live_state(&st);
	if (!st.running || st.online != WORKER_OK) return;
	u64 now = osGetTime();
	if (s_seq && now - s_askedAt > TIMEOUT_MS) { s_seq = 0; s_failed = true; }
	if (s_seq || (s_gotAt && now - s_gotAt < REFRESH_MS)) return;
	s_seq = live_get(JOB_FETCH, "/api2/json/cluster/tasks", on_tasks);
	s_askedAt = now;
	if (!s_seq) s_gotAt = now;
}

void tasks_tab_input(u32 down, u32 held)
{
	if (wl_keys(&s_l, down, held, 4)) audio_play(SFX_MOVE);
	if (ctl_down(&CTL_DASH_TASKS, CB_A, down) && s_n) {
		audio_play(SFX_SELECT);
		s_detail = s_t[s_l.sel];
		ui_push(&TASK_SCREEN);
	}
}



void tasks_tab_draw(float y, int rows, float a)
{
	const float xDesc = DK_M + 18.f, xNode = DK_M + 164.f, xStart = DK_M + DK_W - 6.f;
	r_ui("col.task", NULL, xDesc, y, r_alpha(COL_MUT, a), AL_LEFT);
	r_ui("col.node", NULL, xNode, y, r_alpha(COL_MUT, a), AL_LEFT);
	r_ui("col.start", NULL, xStart, y, r_alpha(COL_MUT, a), AL_RIGHT);
	float y0 = y + DK_HEAD_H;
	if (!s_have) {
		if (s_failed) dk_empty(T("task.failed"), y0 + 30.f, a);
		else dk_skeleton_rows(y0, rows, a);
		return;
	}
	if (!s_n) { dk_empty(T("task.none"), y0 + 30.f, a); return; }
	float fade = s_failed ? 0.6f : 1.f;
	float pulse = 0.6f + 0.4f * sinf(w_now() * 5.f);
	for (int r = 0; r < rows; r++) {
		int i = s_l.top + r;
		if (i >= s_n) break;
		const PvTask *t = &s_t[i];
		float ry = y0 + DK_ROWH * (float)r;
		bool sel = i == s_l.sel;
		if (sel) {
			r_round(DK_M, ry, DK_W, DK_ROWH - 2.f, 4.f, r_alpha(COL_PANEL_HI, a));
			r_rect(DK_M, ry + 5.f, 3.f, DK_ROWH - 12.f, r_alpha(COL_ACCENT, a));
		}
		float va = a * fade;
		r_circle(DK_M + 10.f, ry + 11.f, 3.5f, r_alpha(state_color(t), a * (t->state == PVT_RUNNING ? pulse : 1.f)));
		char lab[96], st[24];
		task_label(t, lab, sizeof lab);
		when(t->start, st, sizeof st);
		r_text_data(F_BODY, lab, xDesc, ry + 5.f, TS_MIN, r_alpha(t->state == PVT_ERROR ? COL_DOWN : COL_TXT, va), AL_LEFT,
		            xNode - xDesc - 8.f, sel);
		float sw = r_text_fit(F_BODY, st, xStart, ry + 5.f, TS_MIN, r_alpha(COL_MUT, va), AL_RIGHT, 70.f);
		r_text_data(F_BODY, t->node, xNode, ry + 5.f, TS_MIN, r_alpha(COL_MUT, va), AL_LEFT, xStart - sw - 6.f - xNode, sel);
	}
	wl_scrollbar(&s_l, 320.f - 6.f, y0, DK_ROWH * (float)rows, rows, a);
	int before = s_l.sel;
	if (wl_touch(&s_l, DK_M, y0, DK_W, DK_ROWH, rows, a)) w_press(KEY_A);
	if (s_l.sel != before) audio_play(SFX_MOVE);
}



static void input(u32 down, u32 held, float now)
{
	(void)held;
	(void)now;
	if (ctl_down(&CTL_TASK, CB_B, down)) { audio_play(SFX_BACK); ui_pop(); }
	else if (ctl_down(&CTL_TASK, CB_A, down)) { audio_play(SFX_SELECT); actions_open_log(s_detail.upid); }
	else if (ctl_down(&CTL_TASK, CB_R, down)) { worker_refresh_now(); audio_play(SFX_SELECT); }
}

static void draw_bottom(float now, float a)
{
	(void)now;
	char lab[96];
	task_label(&s_detail, lab, sizeof lab);
	dk_header(lab, a);
	r_ui("task.status", NULL, DK_M, 44.f, r_alpha(COL_MUT, a), AL_LEFT);
	r_circle(DK_M + 5.f, 72.f, 4.5f, r_alpha(state_color(&s_detail), a));
	r_text_data(F_BODY, state_text(&s_detail), DK_M + 16.f, 64.f, TS_BODY, r_alpha(COL_TXT, a), AL_LEFT, DK_W - 16.f, true);

	if (s_detail.state == PVT_ERROR) r_text_box(F_BODY, s_detail.status, DK_M, 92.f, TS_MIN, r_alpha(COL_TXT, a), AL_LEFT, DK_W, 6);
	w_hints_ctl(&CTL_TASK, 0, a);
}

static void draw_top(float now, float a)
{
	(void)now;
	if (a <= 0.f) return;
	w_statusbar(a);
	w_alpha(a);
	const float x = 24.f, w = 352.f;
	w_card(16.f, 32.f, 368.f, 192.f, 1.f);
	w_depth_push(1.f);
	char lab[96], st[24], en[24], du[24];
	task_label(&s_detail, lab, sizeof lab);
	r_text_data(F_TITLE, lab, x, 42.f, TS_TITLE, r_alpha(COL_TXT, a), AL_LEFT, w - 140.f, true);
	w_chip(x + w, 40.f, s_detail.state == PVT_WARN ? T("task.warn") : state_text(&s_detail), r_alpha(state_color(&s_detail), a),
	       AL_RIGHT, WG_CHIP_MAX);
	when(s_detail.start, st, sizeof st);
	when(s_detail.end, en, sizeof en);
	duration(&s_detail, du, sizeof du);
	struct { const char *k, *v; } rows[6] = {
		{ T("col.node"), s_detail.node }, { T("task.user"), s_detail.user[0] ? s_detail.user : "-" },
		{ T("col.start"), st },           { T("task.end"), s_detail.state == PVT_RUNNING ? "-" : en },
		{ T("col.duration"), du },        { "UPID", s_detail.upid },
	};
	for (int i = 0; i < 6; i++) {
		float ry = 76.f + 24.f * (float)i;
		r_text_fit(F_BODY, rows[i].k, x, ry, TS_MIN, r_alpha(COL_MUT, a), AL_LEFT, 104.f);
		r_text_data(F_BODY, rows[i].v, x + 112.f, ry, TS_MIN, r_alpha(COL_TXT, a), AL_LEFT, w - 112.f, true);
	}
	w_depth_pop();
	w_alpha(1.f);
}

const Screen TASK_SCREEN = { NULL, input, draw_bottom, draw_top, &CTL_TASK, NULL };
