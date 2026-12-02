// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z






#include "actions.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "audio.h"
#include "dash.h"
#include "dashkit.h"
#include "i18n.h"
#include "kbd.h"
#include "live.h"
#include "pbs_model.h"
#include "pve_action.h"
#include "pve_create.h"
#include "pve_detail.h"
#include "pve_task.h"
#include "pve_view.h"
#include "render.h"
#include "tasks.h"

#define SUBMIT_WAIT_MS 20000
#define HOLD_MS        10000
#define LOG_LIMIT      200
#define LOG_ROWS       8
#define LOG_ROWH       19.f
#define LOG_REFRESH_MS 2000
#define MENU_ROWS      5
#define MENU_ROWH      31.f
#define PICK_ROWS      3
#define PICK_ROWH      50.f
#define PICK_MAX       32
#define STEP2_GUARD_S  0.6f
#define STALE_MS       5000


static const char *const K_VERB[PVA_COUNT] = {
	"act.start", "act.shutdown", "act.reboot", "act.stop", "act.suspend", "act.resume", "act.snapshot",
	"act.rollback", "act.backup", "act.migrate", "act.delete", "act.create", "act.download", "act.verify", "act.gc",
	"act.snapdel", "hwe.resize",
};
static const char *const K_DESC[PVA_COUNT] = {
	"act.d.start", "act.d.shutdown", "act.d.reboot", "act.d.stop", "act.d.suspend", "act.d.resume",
	"act.d.snapshot", "act.d.rollback", "act.d.backup", "act.d.migrate", "act.d.delete", NULL, NULL, NULL, NULL,
	"act.d.snapdel",
};
static const char *const K_ASK[PVA_COUNT] = {
	"act.q.start", "act.q.shutdown", "act.q.reboot", "act.q.stop", "act.q.suspend", "act.q.resume",
	"act.q.snapshot", "act.q.rollback", "act.q.backup", "act.q.migrate", "act.q.delete", NULL, NULL, NULL, NULL,
	"act.q.snapdel",
};
static const char *const K_WARN[PVA_COUNT] = {
	NULL, NULL, NULL, "act.w.stop", NULL, NULL, NULL, "act.w.rollback", NULL, NULL, "act.w.delete", NULL, NULL, NULL, NULL,
	"act.w.snapdel",
};


static const PvAction ORDER[] = {
	PVA_START, PVA_SHUTDOWN, PVA_REBOOT, PVA_SUSPEND, PVA_RESUME, PVA_SNAPSHOT, PVA_BACKUP, PVA_MIGRATE,
	PVA_STOP, PVA_ROLLBACK, PVA_DELETE,
};
#define ORDER_N ((int)(sizeof ORDER / sizeof ORDER[0]))

static const char *TA(const char *const tab[PVA_COUNT], PvAction a)
{
	return (unsigned)a < PVA_COUNT && tab[a] ? T(tab[a]) : "";
}

static bool danger(PvAction a) { return pv_action_confirm_level(a) == 2; }



typedef struct { int seq; PvAction a; int vmid; char name[64]; u64 at; } Submit;

static PvTracker s_tt;
static bool      s_told[PV_TRACK_MAX];
static Submit    s_sub[PV_TRACK_MAX];
static uint32_t  s_doneGen;
static uint32_t  s_epoch = UINT32_MAX;


static struct {
	PvAction a;
	int      vmid;
	PvType   type;
	char     node[32], name[64];
	bool     running;
	char     snap[41], storage[48], target[32];
	bool     pbs;
	int      step;
	float    stepAt;
	float    enterAt;
	int      depth;
} s_f;

static int   s_menuVmid;
static WList s_ml;
static char     s_qmp[16];
static int      s_qmpSeq;
static u64      s_qmpAt;
static uint32_t s_qmpDone;
static bool     s_qmpAsked;




static void copy_cut(char *dst, size_t n, const char *src)
{
	size_t l = strlen(src);
	if (l >= n) {
		l = n - 1;
		while (l > 0 && ((unsigned char)src[l] & 0xC0) == 0x80) l--;
	}
	memcpy(dst, src, l);
	dst[l] = 0;
}

static const PvGuest *guest_of(int vmid)
{
	int i = live_find_guest(vmid);
	return i >= 0 ? &live_cluster()->guests[i] : NULL;
}

static void guest_label(int vmid, const char *name, char *out, size_t n)
{
	if (name && name[0]) snprintf(out, n, "%d \xC2\xB7 %s", vmid, name);
	else snprintf(out, n, "%d", vmid);
}


static void act_label(PvAction a, int vmid, const char *name, char *out, size_t n)
{
	char v[16];
	snprintf(v, sizeof v, "%d", vmid);
	snprintf(out, n, "%s \xC2\xB7 %s", TA(K_VERB, a), name && name[0] ? name : v);
}


static bool flow_load(PvAction a, int vmid)
{
	const PvGuest *g = guest_of(vmid);
	if (!g) { w_toast(T("guest.gone"), W_WARN); audio_play(SFX_ALERT); return false; }
	memset(&s_f, 0, sizeof s_f);
	s_f.a = a;
	s_f.vmid = vmid;
	s_f.type = g->type;
	snprintf(s_f.node, sizeof s_f.node, "%s", g->node);
	snprintf(s_f.name, sizeof s_f.name, "%s", g->name);
	s_f.running = !strcmp(g->status, "running");
	s_f.enterAt = w_now();
	return true;
}

static void flow_push(const Screen *s)
{
	s_f.depth++;
	s_f.enterAt = w_now();
	ui_push(s);
}

static void flow_back(void)
{
	if (s_f.depth > 0) s_f.depth--;
	ui_pop();
}

static void flow_end(void)
{
	while (s_f.depth > 0) { s_f.depth--; ui_pop(); }
}


static void wrap(const char *s, float x, float y, float w, float px, float lh, int lines, u32 c)
{
	(void)lh;
	r_text_box(F_BODY, s, x, y, px, c, AL_LEFT, w, lines);
}


static void big_button(float x, float y, float w, float h, const char *label, u32 fill, u32 fg, u32 key, float a)
{
	r_round(x, y, w, h, 8.f, r_alpha(fill, a));
	r_text_fit(F_BODY, label, x + w / 2.f, y + (h - TS_BODY) / 2.f + 2.f, TS_BODY, r_alpha(fg, a), AL_CENTER, w - 16.f);
	if (w_hit(x, y, w, h, a)) w_press(key);
}

static bool online_now(void)
{
	LiveState st;
	live_state(&st);
	return st.running && (st.online == WORKER_OK || st.online == WORKER_RETRYING);
}



static bool model_stale(void)
{
	LiveState st;
	live_state(&st);
	uint64_t limit = STALE_MS;
	if (st.periodMs > 0 && (uint64_t)st.periodMs + 2000u > limit) limit = (uint64_t)st.periodMs + 2000u;
	return st.online != WORKER_OK || st.ageMs == WORKER_AGE_NEVER || st.ageMs > limit;
}




static const char *pbs_priv(PvAction a) { return a == PVA_VERIFY ? "Datastore.Verify" : a == PVA_GC ? "Datastore.Modify" : NULL; }

static void err_text(PvAction a, long status, const char *err, const char *body, char *out, size_t n)
{
	if (status == 0) { snprintf(out, n, "%s", T("act.net")); (void)err; return; }
	if (status == 401) { snprintf(out, n, "%s", T("act.token_rejected")); return; }
	PvError e;
	memset(&e, 0, sizeof e);
	pv_parse_error((int)status, body, &e);
	char priv[48], path[64];
	if (status == 403 && pv_perm_missing(e.text, priv, sizeof priv, path, sizeof path)) {
		if (path[0]) snprintf(out, n, T("act.denied_path_fmt"), priv, path);
		else snprintf(out, n, T("act.denied_fmt"), priv);
		return;
	}
	if (status == 403 && pbs_priv(a) && body && strstr(body, "ermission check failed")) {
		snprintf(out, n, "%s", T("act.denied_pbs_admin"));
		return;
	}
	if (status == 403) { snprintf(out, n, "%s", T("act.token_rejected")); return; }
	if (status == 400 && pv_parse_param_error(body, strlen(body), out, n)) return;
	char *nl = strchr(e.text, '\n');
	if (nl) *nl = 0;
	if (e.text[0]) copy_cut(out, n, e.text);
	else snprintf(out, n, "HTTP %ld", status);
}

static void on_submit(int seq, long status, const char *err, const char *body, size_t len)
{
	Submit *s = NULL;
	for (int i = 0; i < PV_TRACK_MAX; i++)
		if (s_sub[i].seq == seq) s = &s_sub[i];
	if (!s) return;
	s->seq = 0;
	char lab[96], msg[96];
	act_label(s->a, s->vmid, s->name, lab, sizeof lab);
	char upid[PV_UPID_MAX];
	if (status == 200 && pv_parse_upid_answer(body, len, upid, NULL)) {
		int i = tt_add(&s_tt, upid, s->a, s->vmid, s->name, osGetTime());
		if (i < 0) { snprintf(msg, sizeof msg, T("act.t.untracked"), lab); w_toast(msg, W_INFO); return; }
		s_told[i] = false;
		snprintf(msg, sizeof msg, T("act.t.running"), lab);
		w_toast(msg, W_INFO);
		return;
	}
	char why[96];
	if (status == 200) snprintf(why, sizeof why, "%s", T("act.no_task"));
	else err_text(s->a, status, err, body, why, sizeof why);
	snprintf(msg, sizeof msg, T("act.t.refused"), lab, why);
	w_toast(msg, W_ERROR);
	audio_play(SFX_ALERT);
}


static bool send_call(PvAction a, int vmid, const char *name, const char *method, const char *path, const char *form)
{
	if (!online_now()) { w_toast(T("act.offline"), W_WARN); audio_play(SFX_ALERT); return false; }
	Submit *s = NULL;
	int inflight = 0;
	for (int i = 0; i < PV_TRACK_MAX; i++) {
		if (s_sub[i].seq) inflight++;
		else if (!s) s = &s_sub[i];
	}
	if (!s || tt_running(&s_tt) + inflight >= PV_TRACK_MAX) { w_toast(T("act.busy"), W_WARN); audio_play(SFX_ALERT); return false; }
	int seq = live_request(JOB_ACTION, method, path, form && form[0] ? form : NULL, on_submit);
	if (!seq) { w_toast(T("act.busy"), W_WARN); audio_play(SFX_ALERT); return false; }
	s->seq = seq;
	s->a = a;
	s->vmid = vmid;
	s->at = osGetTime();
	copy_cut(s->name, sizeof s->name, name ? name : "");
	char lab[96], msg[96];
	act_label(a, vmid, s->name, lab, sizeof lab);
	snprintf(msg, sizeof msg, T("act.t.sending"), lab);
	w_toast(msg, W_INFO);
	audio_play(SFX_OK);
	return true;
}

static void submit(void)
{
	PvActArgs x = { .node = s_f.node, .type = s_f.type, .vmid = s_f.vmid, .snap = s_f.snap, .storage = s_f.storage,
	                .storagePbs = s_f.pbs, .target = s_f.target, .running = s_f.running };
	PvCall c;
	if (!pv_path_action(s_f.a, &x, &c)) { w_toast(T("act.invalid"), W_ERROR); audio_play(SFX_ALERT); return; }
	bool ok = send_call(s_f.a, s_f.vmid, s_f.name, c.method, c.path, c.form);
	pv_wipe(&c, sizeof c);
	if (ok) flow_end();
}

bool actions_follow(PvAction a, int vmid, const char *name, const char *upid)
{
	char lab[96], msg[96];
	act_label(a, vmid, name ? name : "", lab, sizeof lab);
	int i = upid && upid[0] ? tt_add(&s_tt, upid, a, vmid, name ? name : "", osGetTime()) : -1;
	if (i < 0) { snprintf(msg, sizeof msg, T("act.t.untracked"), lab); w_toast(msg, W_INFO); return false; }
	s_told[i] = false;
	snprintf(msg, sizeof msg, T("act.t.running"), lab);
	w_toast(msg, W_INFO);
	audio_play(SFX_OK);
	return true;
}

bool actions_send(PvAction a, int vmid, const char *name, const char *method, const char *path, const char *form)
{
	if (a != PVA_CREATE && a != PVA_DOWNLOAD && a != PVA_VERIFY && a != PVA_GC) return false;
	return method && path && send_call(a, vmid, name, method, path, form);
}

static void on_status(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	int i = tt_find_seq(&s_tt, seq);
	if (i < 0) return;
	PvTaskStatus st;
	if (status == 200 && pv_parse_task_status(body, len, &st, NULL)) tt_on_status(&s_tt, i, &st, osGetTime());
	else tt_on_status(&s_tt, i, NULL, osGetTime());
}

static void tell_outcome(int i)
{
	const PvTrack *t = &s_tt.t[i];
	char lab[96], msg[96];
	act_label(t->act, t->vmid, t->name, lab, sizeof lab);
	if (t->state == PVT_OK) {
		snprintf(msg, sizeof msg, T("act.t.ok"), lab);
		w_toast(msg, W_OK);
		audio_play(SFX_OK);
	} else if (t->state == PVT_WARN) {
		snprintf(msg, sizeof msg, T("act.t.warn"), lab);
		w_toast(msg, W_WARN);
		audio_play(SFX_OK);
	} else {
		snprintf(msg, sizeof msg, T("act.t.failed"), lab, t->lost ? T("act.unknown") : (t->exitstatus[0] ? t->exitstatus : "-"));
		w_toast(msg, W_ERROR);
		audio_play(SFX_ALERT);
	}
	s_doneGen++;
}

extern const Screen ACT_LOG_SCREEN;



static char      s_logUpid[PV_UPID_MAX];
static PvLogLine s_log[LOG_LIMIT];
static int       s_nLog, s_logTotal, s_logBack, s_logStart, s_logSeq;
static bool      s_logHave, s_logFailed, s_logFollow;
static u64       s_logAt, s_logGot;
static WList     s_ll;

static void log_ask(void);

static void on_log(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	if (seq != s_logSeq) return;
	s_logSeq = 0;
	s_logGot = osGetTime();
	static PvLogLine tmp[LOG_LIMIT];
	int total = 0;
	int n = status == 200 ? pv_parse_task_log(body, len, tmp, LOG_LIMIT, &total, NULL) : -1;
	if (n < 0) { s_logFailed = true; return; }
	int want = pv_log_window_start(total, LOG_LIMIT, s_logBack);
	bool atEnd = !s_logHave || s_ll.sel >= s_nLog - 1;
	memcpy(s_log, tmp, sizeof tmp[0] * (size_t)n);
	s_nLog = n;
	s_logTotal = total;
	s_logHave = true;
	s_logFailed = false;
	wl_set_count(&s_ll, s_nLog, LOG_ROWS);
	if (s_logBack == 0 && (atEnd || s_logFollow) && n) { s_ll.sel = n - 1; s_logFollow = false; wl_set_count(&s_ll, s_nLog, LOG_ROWS); }
	if (want != s_logStart) { s_logStart = want; s_logFollow = true; log_ask(); }
}

static void log_ask(void)
{
	if (s_logSeq || !online_now()) return;
	char q[48], p[320];
	snprintf(q, sizeof q, "?start=%d&limit=%d", s_logStart, LOG_LIMIT);
	if (!pv_path_task(p, sizeof p, s_logUpid, "log", q)) { s_logFailed = true; return; }
	s_logSeq = live_get(JOB_TASKLOG, p, on_log);
	s_logAt = osGetTime();
}


static const PvTrack *log_track(void)
{
	for (int i = 0; i < PV_TRACK_MAX; i++)
		if (s_tt.t[i].used && !strcmp(s_tt.t[i].upid, s_logUpid)) return &s_tt.t[i];
	return NULL;
}

static bool log_task_running(void)
{
	const PvTrack *t = log_track();
	if (t) return !t->done;
	return s_logHave && s_nLog && s_logBack == 0 && strncmp(s_log[s_nLog - 1].t, "TASK ", 5) != 0;
}



void actions_tick(void)
{
	if (s_epoch != live_epoch()) {
		s_epoch = live_epoch();
		tt_init(&s_tt);
		memset(s_told, 0, sizeof s_told);
		memset(s_sub, 0, sizeof s_sub);
		s_logSeq = 0;
	}
	u64 now = osGetTime();
	for (int i = 0; i < PV_TRACK_MAX; i++) {
		Submit *s = &s_sub[i];
		if (!s->seq || now - s->at < SUBMIT_WAIT_MS) continue;
		s->seq = 0;
		char lab[96], msg[96];
		act_label(s->a, s->vmid, s->name, lab, sizeof lab);
		snprintf(msg, sizeof msg, T("act.t.unknown"), lab);
		w_toast(msg, W_WARN);
	}
	if (online_now()) {
		for (int n = 0; n < 2; n++) {
			int i = tt_due(&s_tt, now);
			if (i < 0) break;
			char p[320];
			int seq = 0;
			if (pv_path_task(p, sizeof p, s_tt.t[i].upid, "status", NULL)) seq = live_get(JOB_FETCH, p, on_status);
			tt_sent(&s_tt, i, seq, now);
			if (!seq) break;
		}
		if (s_logUpid[0] && ui_top() == &ACT_LOG_SCREEN && s_logBack == 0 && !s_logSeq && s_logHave &&
		    now - s_logGot > LOG_REFRESH_MS && log_task_running())
			log_ask();
		if (s_logSeq && now - s_logAt > SUBMIT_WAIT_MS) { s_logSeq = 0; s_logFailed = true; }
	} else {
		tt_due(&s_tt, now);
	}

	int newest = -1, running = 0;
	for (int i = 0; i < PV_TRACK_MAX; i++) {
		const PvTrack *t = &s_tt.t[i];
		if (!t->used) continue;
		if (t->done && !s_told[i]) { s_told[i] = true; tell_outcome(i); }
		if (!t->done) {
			running++;
			if (newest < 0 || t->addedMs > s_tt.t[newest].addedMs) newest = i;
		}
	}
	if (newest >= 0 && now - s_tt.t[newest].addedMs < HOLD_MS) {
		char lab[96], msg[96];
		if (running > 1) snprintf(msg, sizeof msg, T("act.t.many"), running);
		else {
			const PvTrack *t = &s_tt.t[newest];
			act_label(t->act, t->vmid, t->name, lab, sizeof lab);
			snprintf(msg, sizeof msg, T("act.t.running"), lab);
		}
		w_toast_hold(msg, W_INFO);
	}
}

uint32_t actions_done_gen(void) { return s_doneGen; }



static u32 track_color(const PvTrack *t)
{
	if (!t->done) return COL_ACCENT;
	return t->state == PVT_OK ? COL_OK : t->state == PVT_WARN ? COL_WARN : COL_DOWN;
}

static void track_state(const PvTrack *t, char *out, size_t n)
{
	if (!t->done) {
		uint64_t s = (osGetTime() - t->addedMs) / 1000u;
		snprintf(out, n, "%llu s", (unsigned long long)s);
	} else if (t->state == PVT_OK) snprintf(out, n, "%s", T("task.ok"));
	else if (t->state == PVT_WARN) snprintf(out, n, "%s", T("task.warn"));
	else snprintf(out, n, "%s", t->lost ? T("act.unknown") : T("task.error"));
}


static void activity_card(float y0, float a)
{
	w_card(16.f, y0, 368.f, 224.f - y0, 1.f);
	w_depth_push(1.f);
	r_ui("act.activity", NULL, 28.f, y0 + 8.f, r_alpha(COL_TXT, a), AL_LEFT);
	char n[24];
	snprintf(n, sizeof n, "%d / %d", tt_running(&s_tt), PV_TRACK_MAX);
	r_text_fit(F_BODY, n, 372.f, y0 + 10.f, TS_MIN, r_alpha(COL_MUT, a), AL_RIGHT, 80.f);
	int idx[PV_TRACK_MAX];
	int cnt = tt_order(&s_tt, idx);
	if (!cnt) r_ui("act.no_activity", NULL, 200.f, y0 + 50.f, r_alpha(COL_MUT, a), AL_CENTER);
	float pulse = 0.55f + 0.45f * sinf(w_now() * 5.f);
	int fit = (int)((224.f - 8.f - (y0 + 38.f)) / 20.f);
	for (int r = 0; r < cnt && r < fit; r++) {
		const PvTrack *t = &s_tt.t[idx[r]];
		float y = y0 + 38.f + 20.f * (float)r;
		r_circle(34.f, y + 7.f, 4.f, r_alpha(track_color(t), a * (t->done ? 1.f : pulse)));
		char lab[96], st[48];
		act_label(t->act, t->vmid, t->name, lab, sizeof lab);
		track_state(t, st, sizeof st);
		float sw = r_text_fit(F_BODY, st, 372.f, y, TS_MIN, r_alpha(t->done && t->state != PVT_OK ? track_color(t) : COL_MUT, a),
		                      AL_RIGHT, 120.f);
		r_text_data(F_BODY, lab, 46.f, y, TS_MIN, r_alpha(COL_TXT, a), AL_LEFT, 372.f - sw - 12.f - 46.f, r == 0);
	}
	w_depth_pop();
}

static void draw_activity_top(float now, float a)
{
	(void)now;
	if (a <= 0.f) return;
	w_statusbar(a);
	w_alpha(a);
	activity_card(32.f, a);
	w_alpha(1.f);
}



static void on_qmp(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	if (seq != s_qmpSeq) return;
	s_qmpSeq = 0;
	char q[16];
	if (status == 200 && pv_parse_qmpstatus(body, len, q, sizeof q)) snprintf(s_qmp, sizeof s_qmp, "%s", q);
}


static void qmp_tick(const PvGuest *g)
{
	bool vmRun = g && g->type == PV_QEMU && !strcmp(g->status, "running");
	if (!vmRun) { s_qmp[0] = 0; s_qmpAsked = false; return; }
	if (s_qmpSeq && osGetTime() - s_qmpAt > SUBMIT_WAIT_MS) { s_qmpSeq = 0; s_qmpAsked = false; }
	if (s_qmpAsked && s_qmpDone == s_doneGen) return;
	if (s_qmpSeq || !online_now()) return;
	char p[160];
	if (!pv_path_guest(p, sizeof p, g->node, g->type, g->vmid, "status/current")) return;
	s_qmpSeq = live_get(JOB_FETCH, p, on_qmp);
	if (!s_qmpSeq) return;
	s_qmpAt = osGetTime();
	s_qmpAsked = true;
	s_qmpDone = s_doneGen;
}

static int menu_items(PvAction out[PVA_COUNT])
{
	const PvGuest *g = guest_of(s_menuVmid);
	if (!g) return 0;
	int n = 0;
	for (int k = 0; k < ORDER_N; k++)
		if (pv_action_offered(ORDER[k], g->type, g->status, g->template_, live_cluster()->nNodes) &&
		    pv_pause_offered(ORDER[k], s_qmp))
			out[n++] = ORDER[k];
	return n;
}

static void menu_input(u32 down, u32 held, float now)
{
	(void)now;
	qmp_tick(guest_of(s_menuVmid));
	PvAction it[PVA_COUNT];
	int n = menu_items(it);
	wl_set_count(&s_ml, n, MENU_ROWS);
	if (ctl_down(&CTL_ACT_MENU, CB_B, down)) { audio_play(SFX_BACK); ui_pop(); return; }
	if (ctl_down(&CTL_ACT_MENU, CB_X, down)) { audio_play(SFX_SELECT); actions_open_activity(); return; }
	if (wl_keys(&s_ml, down, held, MENU_ROWS)) audio_play(SFX_MOVE);
	if (ctl_down(&CTL_ACT_MENU, CB_A, down) && n) { audio_play(SFX_SELECT); actions_begin(it[s_ml.sel], s_menuVmid); }
}

static void menu_draw(float now, float a)
{
	(void)now;
	const PvGuest *g = guest_of(s_menuVmid);
	char title[96], gl[80];
	guest_label(s_menuVmid, g ? g->name : NULL, gl, sizeof gl);
	snprintf(title, sizeof title, "%s \xC2\xB7 %s", T("act.title"), gl);
	dk_header(title, a);
	PvAction it[PVA_COUNT];
	int n = menu_items(it);
	if (!g) dk_empty(T("guest.gone"), 110.f, a);
	wl_set_count(&s_ml, n, MENU_ROWS);
	const float y0 = DK_TOP + 4.f;
	for (int r = 0; r < MENU_ROWS; r++) {
		int i = s_ml.top + r;
		if (i >= n) break;
		float ry = y0 + MENU_ROWH * (float)r;
		bool d = danger(it[i]);
		if (i == s_ml.sel) {
			r_round(DK_M, ry, DK_W, MENU_ROWH - 3.f, 6.f, r_alpha(COL_PANEL_HI, a));
			r_rect(DK_M, ry + 6.f, 3.f, MENU_ROWH - 15.f, r_alpha(d ? COL_DOWN : COL_ACCENT, a));
		}
		r_ui(K_VERB[it[i]], "menu", DK_M + 14.f, ry + 7.f, r_alpha(d ? COL_DOWN : COL_TXT, a), AL_LEFT);
	}
	wl_scrollbar(&s_ml, 320.f - 6.f, y0, MENU_ROWH * MENU_ROWS, MENU_ROWS, a);
	int before = s_ml.sel;
	if (wl_touch(&s_ml, DK_M, y0, DK_W, MENU_ROWH, MENU_ROWS, a)) w_press(KEY_A);
	if (s_ml.sel != before) audio_play(SFX_MOVE);
	w_hints_ctl(&CTL_ACT_MENU, n ? 0 : CTL_BIT(CB_A), a);
}


static void menu_draw_top(float now, float a)
{
	(void)now;
	if (a <= 0.f) return;
	w_statusbar(a);
	w_alpha(a);
	PvAction it[PVA_COUNT];
	int n = menu_items(it);
	w_card(16.f, 32.f, 368.f, 76.f, 0.5f);
	w_depth_push(0.5f);
	if (n && s_ml.sel < n) {
		PvAction act = it[s_ml.sel];
		r_ui(K_VERB[act], "top", 28.f, 42.f, r_alpha(danger(act) ? COL_DOWN : COL_TXT, a), AL_LEFT);
		if (K_DESC[act]) r_ui(K_DESC[act], NULL, 28.f, 66.f, r_alpha(COL_MUT, a), AL_LEFT);
	}
	w_depth_pop();
	activity_card(116.f, a);
	w_alpha(1.f);
}

const Screen ACT_MENU_SCREEN = { NULL, menu_input, menu_draw, menu_draw_top, &CTL_ACT_MENU, NULL };

void actions_open(int vmid)
{
	s_menuVmid = vmid;
	memset(&s_ml, 0, sizeof s_ml);
	s_qmp[0] = 0;
	s_qmpSeq = 0;
	s_qmpAsked = false;
	ui_push(&ACT_MENU_SCREEN);
}



typedef enum { PK_SNAP, PK_STORE, PK_NODE } PickKind;

typedef struct {
	char value[48], label[64], sub[96];
	bool enabled, pbs;
} PickItem;

static PickKind s_pk;
static PickItem s_pi[PICK_MAX];
static int      s_nPi, s_pkSeq;
static bool     s_pkHave, s_pkFailed;
static u64      s_pkAt;
static WList    s_pl;

extern const Screen ACT_PICK_SCREEN, ACT_CONFIRM_SCREEN;

static void pick_nodes_from_model(const char *json, size_t len)
{
	const PvCluster *c = live_cluster();
	char allowed[PV_MAX_NODES][32];
	int na = json ? pv_parse_migrate_allowed(json, len, allowed, PV_MAX_NODES, NULL) : -1;
	s_nPi = 0;
	for (int i = 0; i < c->nNodes && s_nPi < PICK_MAX; i++) {
		const PvNode *nd = &c->nodes[i];
		if (!strcmp(nd->node, s_f.node)) continue;
		PickItem *p = &s_pi[s_nPi++];
		memset(p, 0, sizeof *p);
		snprintf(p->value, sizeof p->value, "%s", nd->node);
		snprintf(p->label, sizeof p->label, "%s", nd->node);
		bool ok = nd->online;
		if (ok && na >= 0) {
			ok = false;
			for (int k = 0; k < na; k++) ok |= !strcmp(allowed[k], nd->node);
		}
		p->enabled = ok;
		char why[80];
		if (!nd->online) snprintf(p->sub, sizeof p->sub, "%s", T("act.node_offline"));
		else if (!ok && json && pv_migrate_reason(json, len, nd->node, why, sizeof why)) snprintf(p->sub, sizeof p->sub, "%s", why);
		else if (!ok) snprintf(p->sub, sizeof p->sub, "%s", T("act.not_allowed_here"));
		else snprintf(p->sub, sizeof p->sub, "%s",
		              T(!s_f.running ? "act.mig_offline" : (s_f.type == PV_QEMU ? "act.mig_online" : "act.mig_restart")));
	}
}

static void on_pick(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	if (seq != s_pkSeq) return;
	s_pkSeq = 0;
	if (s_pk == PK_NODE) {
		pick_nodes_from_model(status == 200 ? body : NULL, status == 200 ? len : 0);
		s_pkHave = true;
		return;
	}
	static PvSnap sn[PICK_MAX];
	int n = status == 200 ? pv_parse_snapshots(body, len, sn, PICK_MAX, NULL) : -1;
	if (n < 0) { s_pkFailed = true; return; }
	uint32_t now = 0;
	int tz = 0;
	bool clock = live_server_time(&now, &tz);
	s_nPi = 0;
	for (int i = 0; i < n; i++) {
		if (!pv_snap_name_ok(sn[i].name)) continue;
		PickItem *p = &s_pi[s_nPi++];
		memset(p, 0, sizeof *p);
		copy_cut(p->value, sizeof p->value, sn[i].name);
		copy_cut(p->label, sizeof p->label, sn[i].name);
		char when[24];
		if (clock) pv_fmt_clock(sn[i].time, tz, now, when, sizeof when);
		else snprintf(when, sizeof when, "-");
		snprintf(p->sub, sizeof p->sub, "%s%s%s", when, sn[i].desc[0] ? " \xC2\xB7 " : "", sn[i].desc);
		p->enabled = true;
	}
	s_pkHave = true;
}

static bool has_content(const char *list, const char *what)
{
	size_t wl = strlen(what);
	for (const char *p = list; *p;) {
		const char *e = strchr(p, ',');
		size_t l = e ? (size_t)(e - p) : strlen(p);
		if (l == wl && !strncmp(p, what, l)) return true;
		if (!e) break;
		p = e + 1;
	}
	return false;
}

static void pick_stores(void)
{
	const PvCluster *c = live_cluster();
	s_nPi = 0;
	for (int i = 0; i < c->nStores && s_nPi < PICK_MAX; i++) {
		const PvStore *st = &c->stores[i];
		if (strcmp(st->node, s_f.node) || !has_content(st->content, "backup")) continue;
		PickItem *p = &s_pi[s_nPi++];
		memset(p, 0, sizeof *p);
		snprintf(p->value, sizeof p->value, "%s", st->id);
		snprintf(p->label, sizeof p->label, "%s", st->id);
		p->pbs = !strcmp(st->type, "pbs");
		p->enabled = st->active && pv_safe_id(st->id, 47);
		char used[48];
		dk_used(st->used, st->total, used, sizeof used);
		snprintf(p->sub, sizeof p->sub, "%s \xC2\xB7 %s", p->pbs ? T("act.pbs") : (st->type[0] ? st->type : "-"),
		         st->active ? used : T("act.store_off"));
	}
	s_pkHave = true;
}

static void pick_load(void)
{
	s_pkHave = s_pkFailed = false;
	s_pkSeq = 0;
	s_nPi = 0;
	memset(&s_pl, 0, sizeof s_pl);
	if (s_pk == PK_STORE) { pick_stores(); return; }
	const char *suffix = s_pk == PK_SNAP ? "snapshot" : "migrate";
	char p[160];
	if (!pv_path_guest(p, sizeof p, s_f.node, s_f.type, s_f.vmid, suffix)) { s_pkFailed = true; return; }
	s_pkSeq = live_get(JOB_FETCH, p, on_pick);
	s_pkAt = osGetTime();
	if (!s_pkSeq) s_pkFailed = true;
}

static void pick_input(u32 down, u32 held, float now)
{
	if (s_pkSeq && osGetTime() - s_pkAt > SUBMIT_WAIT_MS) {
		s_pkSeq = 0;
		if (s_pk == PK_NODE) { pick_nodes_from_model(NULL, 0); s_pkHave = true; }
		else s_pkFailed = true;
	}
	if (ctl_down(&CTL_ACT_PICK, CB_B, down)) { audio_play(SFX_BACK); flow_back(); return; }
	if (ctl_down(&CTL_ACT_PICK, CB_R, down)) { audio_play(SFX_SELECT); pick_load(); return; }
	int n = s_pkHave ? s_nPi : 0;
	wl_set_count(&s_pl, n, PICK_ROWS);
	if (wl_keys(&s_pl, down, held, PICK_ROWS)) audio_play(SFX_MOVE);
	if (ctl_down(&CTL_ACT_PICK, CB_A, down) && n && now - s_f.enterAt >= STEP2_GUARD_S) {
		const PickItem *p = &s_pi[s_pl.sel];
		if (!p->enabled) { audio_play(SFX_ALERT); w_toast(p->sub, W_WARN); return; }
		audio_play(SFX_SELECT);
		if (s_pk == PK_SNAP) snprintf(s_f.snap, sizeof s_f.snap, "%s", p->value);
		else if (s_pk == PK_STORE) { snprintf(s_f.storage, sizeof s_f.storage, "%s", p->value); s_f.pbs = p->pbs; }
		else snprintf(s_f.target, sizeof s_f.target, "%s", p->value);
		s_f.step = 0;
		flow_push(&ACT_CONFIRM_SCREEN);
	}
}

static void pick_draw(float now, float a)
{
	(void)now;
	static const char *const TITLE[] = { "act.pick_snap", "act.pick_store", "act.pick_node" };
	static const char *const EMPTY[] = { "guest.no_snaps", "act.no_store", "act.no_node" };
	dk_header(T(TITLE[s_pk]), a);
	const float y0 = DK_TOP + 2.f;
	if (!s_pkHave) {
		if (s_pkFailed) dk_empty(T("guest.failed"), 100.f, a);
		else dk_skeleton_rows(y0 + 4.f, 4, a);
	} else if (!s_nPi) {
		dk_empty(T(EMPTY[s_pk]), 100.f, a);
	} else {
		wl_set_count(&s_pl, s_nPi, PICK_ROWS);
		for (int r = 0; r < PICK_ROWS; r++) {
			int i = s_pl.top + r;
			if (i >= s_nPi) break;
			const PickItem *p = &s_pi[i];
			float ry = y0 + PICK_ROWH * (float)r;
			if (i == s_pl.sel) {
				r_round(DK_M, ry, DK_W, PICK_ROWH - 3.f, 6.f, r_alpha(COL_PANEL_HI, a));
				r_rect(DK_M, ry + 6.f, 3.f, PICK_ROWH - 15.f, r_alpha(COL_ACCENT, a));
			}
			r_text_data(F_BODY, p->label, DK_M + 12.f, ry + 6.f, TS_BODY, r_alpha(p->enabled ? COL_TXT : COL_MUT, a), AL_LEFT, DK_W - 24.f,
			            i == s_pl.sel);
			r_text_data(F_BODY, p->sub, DK_M + 12.f, ry + 27.f, TS_MIN, r_alpha(p->enabled ? COL_MUT : COL_WARN, a), AL_LEFT, DK_W - 24.f,
			            i == s_pl.sel);
		}
		wl_scrollbar(&s_pl, 320.f - 6.f, y0, PICK_ROWH * PICK_ROWS, PICK_ROWS, a);
		int before = s_pl.sel;
		if (wl_touch(&s_pl, DK_M, y0, DK_W, PICK_ROWH, PICK_ROWS, a)) w_press(KEY_A);
		if (s_pl.sel != before) audio_play(SFX_MOVE);
	}
	w_hints_ctl(&CTL_ACT_PICK, s_pkHave && s_nPi ? 0 : CTL_BIT(CB_A), a);
}

const Screen ACT_PICK_SCREEN = { NULL, pick_input, pick_draw, draw_activity_top, &CTL_ACT_PICK, NULL };

static void pick_open(PickKind k)
{
	s_pk = k;
	pick_load();
	flow_push(&ACT_PICK_SCREEN);
}



static bool ask_snap_name(void)
{
	char name[41];
	if (!kbd_input(T("act.snap_hint"), s_f.snap, name, sizeof name, KBD_TEXT)) return false;
	if (!pv_snap_name_ok(name)) { w_toast(T("act.snap_bad"), W_WARN); audio_play(SFX_ALERT); return false; }
	snprintf(s_f.snap, sizeof s_f.snap, "%s", name);
	return true;
}



static bool still_same(void)
{
	PvGuestRef r = { .vmid = s_f.vmid, .type = s_f.type, .running = s_f.running };
	snprintf(r.node, sizeof r.node, "%s", s_f.node);
	copy_cut(r.name, sizeof r.name, s_f.name);
	PvRecheck k = pv_guest_recheck(live_cluster(), &r, s_f.a);
	if (k == PV_RECHECK_OK) return true;
	w_toast(T(k == PV_RECHECK_NOT_OFFERED ? "act.not_now" : "act.changed"), W_WARN);
	audio_play(SFX_ALERT);
	flow_end();
	return false;
}

static void confirm_go(void)
{
	if (danger(s_f.a) && model_stale()) { w_toast(T("act.stale"), W_WARN); audio_play(SFX_ALERT); return; }
	if (!still_same()) return;
	if (pv_action_needs_vmid(s_f.a)) {
		char hint[64], typed[12], want[12];
		snprintf(hint, sizeof hint, T("act.type_vmid"), s_f.vmid);
		snprintf(want, sizeof want, "%d", s_f.vmid);
		if (!kbd_input(hint, NULL, typed, sizeof typed, KBD_NUMBER)) return;
		if (strcmp(typed, want)) { w_toast(T("act.vmid_wrong"), W_WARN); audio_play(SFX_ALERT); return; }
		if (model_stale()) { w_toast(T("act.stale"), W_WARN); audio_play(SFX_ALERT); return; }
		if (!still_same()) return;
	}
	submit();
}

static void confirm_input(u32 down, u32 held, float now)
{
	(void)held;
	if (ctl_down(&CTL_ACT_CONFIRM, CB_B, down)) {
		audio_play(SFX_BACK);
		if (s_f.step) s_f.step = 0;
		else flow_back();
		return;
	}
	if (ctl_down(&CTL_ACT_CONFIRM, CB_X, down) && s_f.a == PVA_SNAPSHOT) { ask_snap_name(); return; }
	if (!ctl_down(&CTL_ACT_CONFIRM, CB_A, down)) return;
	if (now - s_f.enterAt < STEP2_GUARD_S) return;
	if (!guest_of(s_f.vmid)) { w_toast(T("guest.gone"), W_WARN); return; }
	if (pv_action_confirm_level(s_f.a) == 2 && s_f.step == 0) {
		if (model_stale()) { w_toast(T("act.stale"), W_WARN); audio_play(SFX_ALERT); return; }
		s_f.step = 1;
		s_f.stepAt = now;
		audio_play(SFX_ALERT);
		return;
	}
	if (s_f.step && now - s_f.stepAt < STEP2_GUARD_S) return;
	confirm_go();
}

static void confirm_draw(float now, float a)
{
	(void)now;
	bool d = danger(s_f.a);
	dk_header(TA(K_VERB, s_f.a), a);
	char gl[80];
	guest_label(s_f.vmid, s_f.name, gl, sizeof gl);
	r_text_data(F_BODY, gl, DK_M, 42.f, TS_BODY, r_alpha(COL_TXT, a), AL_LEFT, DK_W, true);

	char det[128] = "";
	if (s_f.a == PVA_SNAPSHOT || s_f.a == PVA_ROLLBACK || s_f.a == PVA_SNAPDEL) snprintf(det, sizeof det, "%s: %s", T("act.snapshot_name"), s_f.snap);
	else if (s_f.a == PVA_BACKUP) snprintf(det, sizeof det, "%s: %s", T("act.storage"), s_f.storage);
	else if (s_f.a == PVA_MIGRATE)
		snprintf(det, sizeof det, "%s \xE2\x86\x92 %s \xC2\xB7 %s", s_f.node, s_f.target,
		         T(!s_f.running ? "act.mig_offline" : (s_f.type == PV_QEMU ? "act.mig_online" : "act.mig_restart")));
	else snprintf(det, sizeof det, "%s: %s", T("col.node"), s_f.node);
	r_text_data(F_BODY, det, DK_M, 62.f, TS_MIN, r_alpha(COL_MUT, a), AL_LEFT, DK_W, true);

	r_ui(K_ASK[s_f.a], NULL, DK_M, 84.f, r_alpha(COL_TXT, a), AL_LEFT);
	if (d) {

		r_round(DK_M, 124.f, DK_W, 40.f, 6.f, r_alpha(COL_PANEL_HI, a));
		r_rect(DK_M, 128.f, s_f.step ? 5.f : 3.f, 32.f, r_alpha(COL_DOWN, a));
		r_ui(s_f.step ? "act.sure" : "act.careful", NULL, DK_M + 12.f, 128.f, r_alpha(COL_DOWN, a), AL_LEFT);
	} else if (s_f.a == PVA_MIGRATE && s_f.type == PV_QEMU && s_f.running) {
		r_ui("act.mig_note", NULL, DK_M, 132.f, r_alpha(COL_WARN, a), AL_LEFT);
	}

	const float by = 168.f, bh = 34.f;
	big_button(DK_M, by, 104.f, bh, T("btn.cancel"), COL_PANEL_HI, COL_TXT, KEY_B, a);
	char yes[64];
	if (d && s_f.step) snprintf(yes, sizeof yes, T("act.yes_fmt"), TA(K_VERB, s_f.a));
	else snprintf(yes, sizeof yes, "%s", TA(K_VERB, s_f.a));

	u32 fill = d ? (s_f.step ? COL_DOWN : COL_PANEL_HI) : COL_ACCENT;
	big_button(DK_M + 112.f, by, DK_W - 112.f, bh, yes, fill, d && !s_f.step ? COL_DOWN : COL_ON_ACCENT, KEY_A, a);
	w_hints_ctl(&CTL_ACT_CONFIRM, s_f.a == PVA_SNAPSHOT ? 0 : CTL_BIT(CB_X), a);
}


static void confirm_draw_top(float now, float a)
{
	(void)now;
	if (a <= 0.f) return;
	w_statusbar(a);
	w_alpha(a);
	float y = 32.f;
	const char *warn = K_WARN[s_f.a];
	bool mig = s_f.a == PVA_MIGRATE && s_f.type == PV_QEMU && s_f.running;
	if (warn || mig) {
		w_card(16.f, y, 368.f, 96.f, 0.5f);
		w_depth_push(0.5f);
		r_rect(17.f, y + 8.f, 3.f, 80.f, r_alpha(warn ? COL_DOWN : COL_WARN, a));
		r_ui(warn ? warn : "act.mig_disks", NULL, 30.f, y + 10.f, r_alpha(COL_TXT, a), AL_LEFT);
		w_depth_pop();
		y += 104.f;
	}
	activity_card(y, a);
	w_alpha(1.f);
}

const Screen ACT_CONFIRM_SCREEN = { NULL, confirm_input, confirm_draw, confirm_draw_top, &CTL_ACT_CONFIRM, NULL };

void actions_begin(PvAction a, int vmid)
{
	if ((unsigned)a >= PVA_COUNT || !flow_load(a, vmid)) return;
	const PvGuest *g = guest_of(vmid);
	if (!pv_action_offered(a, g->type, g->status, g->template_, live_cluster()->nNodes)) {
		w_toast(T("act.not_now"), W_WARN);
		audio_play(SFX_ALERT);
		return;
	}
	switch (a) {
	case PVA_SNAPSHOT: {
		uint32_t now = 0;
		int tz = 0;
		uint32_t local = live_server_time(&now, &tz) ? (uint32_t)((int64_t)now + tz) : (uint32_t)time(NULL);
		pv_snap_autoname(local, s_f.snap, sizeof s_f.snap);
		if (!ask_snap_name()) return;
		flow_push(&ACT_CONFIRM_SCREEN);
		return;
	}
	case PVA_ROLLBACK: pick_open(PK_SNAP); return;
	case PVA_BACKUP:   pick_open(PK_STORE); return;
	case PVA_MIGRATE:  pick_open(PK_NODE); return;
	default:           flow_push(&ACT_CONFIRM_SCREEN); return;
	}
}

void actions_begin_snap(PvAction a, int vmid, const char *snap)
{
	if ((a != PVA_ROLLBACK && a != PVA_SNAPDEL) || !snap || !pv_snap_name_ok(snap) || !flow_load(a, vmid)) return;
	snprintf(s_f.snap, sizeof s_f.snap, "%s", snap);
	flow_push(&ACT_CONFIRM_SCREEN);
}



static WList s_al;

static void activity_input(u32 down, u32 held, float now)
{
	(void)now;
	int idx[PV_TRACK_MAX];
	int n = tt_order(&s_tt, idx);
	wl_set_count(&s_al, n, 5);
	if (ctl_down(&CTL_ACT_ACTIVITY, CB_B, down)) { audio_play(SFX_BACK); ui_pop(); return; }
	if (wl_keys(&s_al, down, held, 5)) audio_play(SFX_MOVE);
	if (ctl_down(&CTL_ACT_ACTIVITY, CB_A, down) && n) { audio_play(SFX_SELECT); actions_open_log(s_tt.t[idx[s_al.sel]].upid); }
}

static void activity_draw(float now, float a)
{
	(void)now;
	dk_header(T("act.activity"), a);
	int idx[PV_TRACK_MAX];
	int n = tt_order(&s_tt, idx);
	wl_set_count(&s_al, n, 5);
	const float y0 = DK_TOP + 2.f, rh = 31.f;
	if (!n) dk_empty(T("act.no_activity"), 100.f, a);
	float pulse = 0.55f + 0.45f * sinf(w_now() * 5.f);
	for (int r = 0; r < 5; r++) {
		int i = s_al.top + r;
		if (i >= n) break;
		const PvTrack *t = &s_tt.t[idx[i]];
		float ry = y0 + rh * (float)r;
		if (i == s_al.sel) {
			r_round(DK_M, ry, DK_W, rh - 3.f, 6.f, r_alpha(COL_PANEL_HI, a));
			r_rect(DK_M, ry + 5.f, 3.f, rh - 13.f, r_alpha(COL_ACCENT, a));
		}
		r_circle(DK_M + 14.f, ry + 14.f, 4.f, r_alpha(track_color(t), a * (t->done ? 1.f : pulse)));
		char lab[96], st[48];
		act_label(t->act, t->vmid, t->name, lab, sizeof lab);
		track_state(t, st, sizeof st);
		float sw = r_text_fit(F_BODY, st, DK_M + DK_W - 8.f, ry + 8.f, TS_MIN, r_alpha(COL_MUT, a), AL_RIGHT, 100.f);
		r_text_data(F_BODY, lab, DK_M + 26.f, ry + 7.f, TS_BODY, r_alpha(COL_TXT, a), AL_LEFT, DK_W - 26.f - sw - 16.f, i == s_al.sel);
	}
	wl_scrollbar(&s_al, 320.f - 6.f, y0, rh * 5.f, 5, a);
	int before = s_al.sel;
	if (wl_touch(&s_al, DK_M, y0, DK_W, rh, 5, a)) w_press(KEY_A);
	if (s_al.sel != before) audio_play(SFX_MOVE);
	w_hints_ctl(&CTL_ACT_ACTIVITY, n ? 0 : CTL_BIT(CB_A), a);
}

const Screen ACT_ACTIVITY_SCREEN = { NULL, activity_input, activity_draw, draw_activity_top, &CTL_ACT_ACTIVITY, NULL };

void actions_open_activity(void)
{
	memset(&s_al, 0, sizeof s_al);
	ui_push(&ACT_ACTIVITY_SCREEN);
}



static void log_reload(void)
{
	s_nLog = 0;
	s_logHave = s_logFailed = false;
	s_logSeq = 0;
	s_logGot = 0;
	memset(&s_ll, 0, sizeof s_ll);
	log_ask();
}

static void log_input(u32 down, u32 held, float now)
{
	(void)now;
	if (!s_logHave && !s_logSeq && !s_logFailed) log_ask();
	if (ctl_down(&CTL_ACT_LOG, CB_B, down)) { audio_play(SFX_BACK); s_logSeq = 0; ui_pop(); return; }
	if (ctl_down(&CTL_ACT_LOG, CB_R, down)) { audio_play(SFX_SELECT); s_logFollow = true; log_reload(); return; }
	bool older = ctl_down(&CTL_ACT_LOG, CB_LEFTRIGHT, down & KEY_DLEFT) && s_logStart > 0;
	bool newer = ctl_down(&CTL_ACT_LOG, CB_LEFTRIGHT, down & KEY_DRIGHT) && s_logBack > 0;
	if (older || newer) {
		s_logBack += older ? 1 : -1;
		s_logStart = pv_log_window_start(s_logTotal, LOG_LIMIT, s_logBack);
		s_logFollow = newer && s_logBack == 0;
		audio_play(SFX_TAB);
		log_reload();
		return;
	}
	wl_set_count(&s_ll, s_nLog, LOG_ROWS);
	if (wl_keys(&s_ll, down, held, LOG_ROWS)) audio_play(SFX_MOVE);
}

static void log_draw(float now, float a)
{
	(void)now;
	dk_header(T("act.log_title"), a);
	const float y0 = DK_TOP;
	if (!s_logHave) {
		if (s_logFailed) dk_empty(T("act.log_failed"), 100.f, a);
		else dk_skeleton_rows(y0 + 4.f, 4, a);
	} else if (!s_nLog) {
		dk_empty(T("act.log_empty"), 100.f, a);
	} else {
		wl_set_count(&s_ll, s_nLog, LOG_ROWS);
		for (int r = 0; r < LOG_ROWS; r++) {
			int i = s_ll.top + r;
			if (i >= s_nLog) break;
			float ry = y0 + LOG_ROWH * (float)r;
			if (i == s_ll.sel) r_rect(DK_M - 4.f, ry, DK_W + 4.f, LOG_ROWH, r_alpha(COL_PANEL_HI, a));
			const char *t = s_log[i].t;
			u32 c = !strncmp(t, "TASK ERROR", 10) || strstr(t, "ERROR:") ? COL_DOWN
			        : !strncmp(t, "TASK OK", 7) ? COL_OK : !strncmp(t, "WARN", 4) ? COL_WARN : COL_TXT;
			r_text_data(F_BODY, t, DK_M, ry + 2.f, TS_MIN, r_alpha(c, a), AL_LEFT, DK_W - 4.f, i == s_ll.sel);
		}
		wl_scrollbar(&s_ll, 320.f - 6.f, y0, LOG_ROWH * LOG_ROWS, LOG_ROWS, a);
		int before = s_ll.sel;
		wl_touch(&s_ll, DK_M, y0, DK_W, LOG_ROWH, LOG_ROWS, a);
		if (s_ll.sel != before) audio_play(SFX_MOVE);
	}
	w_hints_ctl(&CTL_ACT_LOG, 0, a);
}

static void log_draw_top(float now, float a)
{
	(void)now;
	if (a <= 0.f) return;
	w_statusbar(a);
	w_alpha(a);
	w_card(16.f, 32.f, 368.f, 192.f, 1.f);
	w_depth_push(1.f);
	PvUpid u;
	memset(&u, 0, sizeof u);
	bool isPbs = false;
	pv_upid_parse_any(s_logUpid, &u, &isPbs);
	char lab[96], id[96];
	if (isPbs) pbs_unescape(u.id, id, sizeof id);
	else snprintf(id, sizeof id, "%s", u.id);
	tasks_label(u.type, id, lab, sizeof lab);
	const PvTrack *t = log_track();
	const char *state = "-";
	u32 dot = COL_DIM;
	bool run = log_task_running();
	if (t) {
		state = !t->done ? T("task.running") : t->state == PVT_OK ? T("task.ok") : t->state == PVT_WARN ? T("task.warn") : T("task.error");
		dot = track_color(t);
	} else if (s_logHave && s_nLog) {
		const char *last = s_log[s_nLog - 1].t;
		if (run) { state = T("task.running"); dot = COL_ACCENT; }
		else if (!strncmp(last, "TASK OK", 7)) { state = T("task.ok"); dot = COL_OK; }
		else if (!strncmp(last, "TASK WARNINGS", 13)) { state = T("task.warn"); dot = COL_WARN; }
		else if (!strncmp(last, "TASK ", 5)) { state = T("task.error"); dot = COL_DOWN; }
	}
	float cw = w_chip(376.f, 40.f, state, r_alpha(dot, a), AL_RIGHT, WG_CHIP_MAX);
	r_text_data(F_TITLE, lab, 24.f, 40.f, TS_TITLE, r_alpha(COL_TXT, a), AL_LEFT, 352.f - cw - 8.f, true);
	struct { const char *k, *v; } rows[3] = { { T("col.node"), u.node[0] ? u.node : "-" }, { T("task.user"), u.user[0] ? u.user : "-" },
	                                          { "UPID", s_logUpid } };
	for (int i = 0; i < 3; i++) {
		float ry = 70.f + 21.f * (float)i;
		r_text_fit(F_BODY, rows[i].k, 24.f, ry, TS_MIN, r_alpha(COL_MUT, a), AL_LEFT, 92.f);
		r_text_data(F_BODY, rows[i].v, 120.f, ry, TS_MIN, r_alpha(COL_TXT, a), AL_LEFT, 256.f, true);
	}

	if (s_logHave && s_nLog && s_ll.sel < s_nLog) {
		r_rect(24.f, 135.f, 352.f, 1.f, r_alpha(COL_BORDER, a));
		wrap(s_log[s_ll.sel].t, 24.f, 142.f, 352.f, TS_MIN, 18.f, 3, r_alpha(COL_TXT, a));
	} else if (t && t->done && t->state != PVT_OK && t->exitstatus[0]) {
		r_ui("task.status", "log", 24.f, 142.f, r_alpha(COL_MUT, a), AL_LEFT);
		wrap(t->exitstatus, 120.f, 142.f, 256.f, TS_MIN, 18.f, 3, r_alpha(COL_DOWN, a));
	}
	char pg[64];
	int from = s_nLog ? s_log[0].n : 0, to = s_nLog ? s_log[s_nLog - 1].n : 0;
	snprintf(pg, sizeof pg, T("act.log_page_fmt"), from, to, s_logTotal);
	r_ui_str("act.log_page_fmt", NULL, pg, 376.f, 204.f, r_alpha(COL_MUT, a), AL_RIGHT);
	w_depth_pop();
	w_alpha(1.f);
}

const Screen ACT_LOG_SCREEN = { NULL, log_input, log_draw, log_draw_top, &CTL_ACT_LOG, NULL };

void actions_open_log(const char *upid)
{
	if (!pv_upid_parse_any(upid, NULL, NULL)) { w_toast(T("act.log_failed"), W_WARN); return; }
	snprintf(s_logUpid, sizeof s_logUpid, "%s", upid);
	s_logBack = 0;
	s_logStart = 0;
	s_logTotal = 0;
	s_logFollow = true;
	log_reload();
	ui_push(&ACT_LOG_SCREEN);
}
