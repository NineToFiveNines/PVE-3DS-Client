// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z











#include "json_safe.h"
#include "servers.h"
#include <jansson.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "anim.h"
#include "audio.h"
#include "config.h"
#include "home.h"
#include "http.h"
#include "i18n.h"
#include "kbd.h"
#include "pve_paths.h"
#include "qr.h"
#include "render.h"
#include "seal.h"
#include "widgets.h"
#include "worker.h"
#include "prefs.h"
#include "dash.h"
#include "live.h"
#include "pbs.h"
#include "pbs_model.h"
#include "sheet.h"
#include "textfit.h"



typedef enum {
	SV_LIST, SV_ADD, SV_FORM, SV_BUSY, SV_FINGER, SV_CHANGED, SV_CHANGED_CONFIRM, SV_MSG, SV_DELETE, SV_CORRUPT
} View;

static View      s_view;
static PvProfile s_p[PV_MAX_PROFILES];
static int       s_n, s_sel, s_top;
static bool      s_loadFailed, s_sealOk, s_netOk;

static PvProfile s_draft;
static int       s_editIdx;
static bool      s_fromQr;
static bool      s_fromForm;
static int       s_menuSel, s_field;
static char      s_newPin[45];
static char      s_oldPin[45];
static int       s_conflictIdx;
static unsigned char s_newCert[32];
static bool      s_newCertOk;

static char  s_msgTitle[64], s_msgBody[2][128], s_msgDetail[64];
static bool  s_msgCanSave;
static View  s_msgBack;
static float s_now, s_viewAt, s_enterAt;
static int   s_viewDir = 1;

static void reload(void);



typedef enum { JOB_CONTACT, JOB_VERIFY } CheckKind;

typedef struct {
	CheckKind kind;
	PvProfile p;
	bool done;
	bool ok;
	long status;
	char err[96];
	char version[24];
	char pin[45];
	unsigned char cert[32];
	bool certOk;
} Job;

static Job    s_job;
static Thread s_thr;
static bool   s_jobRunning, s_jobAbandoned;

static void contact(Job *j)
{
	PvConn *c = http_open(j->p.host, j->p.port, NULL, HTTP_FIRST_CONTACT);
	if (!c) { snprintf(j->err, sizeof j->err, "net:open"); return; }
	j->ok = http_peer_pin(c, j->pin);
	j->certOk = j->ok && http_peer_cert_sha256(c, j->cert);
	if (!j->ok) snprintf(j->err, sizeof j->err, "%s", http_peer_err(c));
	http_close(c);
}

static void verify(Job *j)
{
	char auth[200];
	if (!profile_auth_header(&j->p, auth, sizeof auth)) { snprintf(j->err, sizeof j->err, "token:invalid"); return; }
	PvConn *c = http_open(j->p.host, j->p.port, auth, j->p.pin);
	pv_wipe(auth, sizeof auth);
	if (!c) { snprintf(j->err, sizeof j->err, "net:open"); return; }
	PvResp r;
	memset(&r, 0, sizeof r);
	j->ok = http_req(c, "GET", "/api2/json/version", NULL, &r);
	j->status = r.status;
	snprintf(j->err, sizeof j->err, "%s", r.err);
	if (j->ok && r.status == 200 && r.body) {
		json_t *root = pv_json_loads(r.body, NULL);
		const char *v = json_string_value(json_object_get(json_object_get(root, "data"), "version"));
		if (v) snprintf(j->version, sizeof j->version, "%s", v);
		json_decref(root);
	}
	http_free(&r);
	http_close(c);

	if (!j->ok && !strncmp(j->err, "tls:pin", 7)) {
		PvConn *f = http_open(j->p.host, j->p.port, NULL, HTTP_FIRST_CONTACT);
		if (f) {
			if (http_peer_pin(f, j->pin)) j->certOk = http_peer_cert_sha256(f, j->cert);
			http_close(f);
		}
	}
}

static void job_main(void *arg)
{
	Job *j = arg;
	if (j->kind == JOB_CONTACT) contact(j);
	else verify(j);
	__atomic_store_n(&j->done, true, __ATOMIC_RELEASE);
}

static void job_release(void)
{
	if (!s_jobRunning) return;
	threadJoin(s_thr, U64_MAX);
	threadFree(s_thr);
	s_jobRunning = false;
	pv_wipe(&s_job.p, sizeof s_job.p);
}

static bool job_start(CheckKind k)
{
	if (s_jobRunning) return false;
	memset(&s_job, 0, sizeof s_job);
	s_job.kind = k;
	s_job.p = s_draft;
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);



	prio += 2;
	if (prio > 0x3F) prio = 0x3F;
	s_thr = threadCreate(job_main, &s_job, 128 * 1024, prio, -2, false);
	if (!s_thr) { pv_wipe(&s_job.p, sizeof s_job.p); return false; }
	s_jobRunning = true;
	s_jobAbandoned = false;
	return true;
}



static void go(View v)
{
	s_viewDir = v < s_view ? -1 : 1;
	s_view = v;
	s_viewAt = s_now;
}

static void toast(const char *key, int kind) { w_toast(T(key), kind); }

static void begin(CheckKind k)
{
	if (job_start(k)) go(SV_BUSY);
	else toast("srv.busy", W_WARN);
}


static void message(const char *title, const char *l1, const char *l2, bool canSave, View back)
{
	snprintf(s_msgTitle, sizeof s_msgTitle, "%s", T(title));
	snprintf(s_msgBody[0], sizeof s_msgBody[0], "%s", l1 ? l1 : "");
	snprintf(s_msgBody[1], sizeof s_msgBody[1], "%s", l2 ? l2 : "");
	s_msgDetail[0] = 0;
	s_msgCanSave = canSave;
	s_msgBack = back;
	audio_play(SFX_ALERT);
	go(SV_MSG);
}

static void clear_draft(void)
{
	pv_wipe(&s_draft, sizeof s_draft);
	pv_wipe(s_newPin, sizeof s_newPin);
	pv_wipe(s_newCert, sizeof s_newCert);
	s_newCertOk = false;
}


static void hex_group(const unsigned char *d, int from, char out[24])
{
	static const char hx[] = "0123456789ABCDEF";
	int o = 0;
	for (int i = from; i < from + 8; i++) {
		if (i > from) out[o++] = ':';
		out[o++] = hx[d[i] >> 4];
		out[o++] = hx[d[i] & 15];
	}
	out[o] = 0;
}

static bool save_list(const PvProfile *arr, int n)
{
	if (!s_sealOk) return false;
	if (s_loadFailed) return false;
	mkdir("sdmc:/3ds", 0777);
	mkdir(APP_DIR, 0777);
	return profiles_save(PROFILES_PATH, arr, n, seal_seal);
}


static bool commit_draft(void)
{
	PvProfile next[PV_MAX_PROFILES];
	int n = s_n, idx = s_editIdx;
	memcpy(next, s_p, sizeof next);
	if (idx < 0) {
		if (n >= PV_MAX_PROFILES) { pv_wipe(next, sizeof next); return false; }
		idx = n++;
	}
	next[idx] = s_draft;
	bool ok = save_list(next, n);
	if (ok) {
		memcpy(s_p, next, sizeof s_p);
		s_n = n;
		s_sel = idx;
	}
	pv_wipe(next, sizeof next);
	return ok;
}

static void err_text(const char *err, char *out, size_t n)
{
	if (!strncmp(err, "net:dns", 7)) snprintf(out, n, "%s", T("err.dns"));
	else if (!strncmp(err, "net:timeout", 11)) snprintf(out, n, "%s", T("err.timeout"));
	else if (!strncmp(err, "net:connect", 11)) snprintf(out, n, "%s", T("err.connect"));
	else if (!strncmp(err, "net:ipv6", 8)) snprintf(out, n, "%s", T("err.ipv6"));
	else if (!strncmp(err, "tls:", 4)) {
		char what[49];
		snprintf(what, sizeof what, "%.48s", err + 4);
		snprintf(out, n, T("err.tls"), what);
	} else snprintf(out, n, "%.64s", err[0] ? err : T("err.unknown"));
}


static void err_detail(const char *err)
{
	const char *sp = strncmp(err, "net:", 4) ? NULL : strchr(err, ' ');
	snprintf(s_msgDetail, sizeof s_msgDetail, "%.60s", sp ? sp + 1 : "");
}



static void after_contact(const Job *j)
{
	View back = s_fromForm ? SV_FORM : SV_LIST;
	if (!j->ok) {
		char e[96];
		err_text(j->err, e, sizeof e);
		message("msg.unreachable", e, T("msg.unreachable_hint"), false, back);
		err_detail(j->err);
		return;
	}
	memcpy(s_newPin, j->pin, sizeof s_newPin);
	memcpy(s_newCert, j->cert, sizeof s_newCert);
	s_newCertOk = j->certOk;
	if (s_fromQr) {
		if (strcmp(j->pin, s_draft.pin) != 0) {
			message("msg.mismatch", T("msg.mismatch1"), T("msg.mismatch2"), false, SV_LIST);
			return;
		}



		if (s_conflictIdx >= 0) {
			snprintf(s_oldPin, sizeof s_oldPin, "%s", s_p[s_conflictIdx].pin);
			audio_play(SFX_ALERT);
			go(SV_CHANGED);
			return;
		}
		begin(JOB_VERIFY);
		return;
	}
	audio_play(SFX_OK);
	go(SV_FINGER);
}

static void after_verify(const Job *j)
{
	View back = s_fromForm ? SV_FORM : SV_LIST;
	char e[96];
	if (j->ok && j->status == 200) {
		bool same = s_editIdx >= 0 && !memcmp(&s_p[s_editIdx], &s_draft, sizeof s_draft);
		if (!same && !commit_draft()) {
			message("msg.not_saved", T(s_sealOk ? "msg.sd_write" : "msg.no_seal"), T("msg.not_added"), false, SV_LIST);
			return;
		}
		char t[96];
		if (j->version[0]) snprintf(t, sizeof t, T("msg.connected_ver"), j->version);
		else snprintf(t, sizeof t, "%s", T("msg.connected"));
		w_toast(t, W_OK);
		worker_retry();
		audio_play(SFX_OK);
		clear_draft();
		go(SV_LIST);
		return;
	}
	if (j->ok && (j->status == 401 || j->status == 403)) {
		snprintf(e, sizeof e, T("msg.token_rejected1"), j->status);
		message("msg.token_rejected", e, T("msg.token_rejected2"), false, back);
		return;
	}
	if (!j->ok && !strncmp(j->err, "tls:pin", 7)) {
		if (!j->pin[0]) {
			message("chg.title", T("msg.key_unreadable"), T("msg.try_later"), false, SV_LIST);
			return;
		}
		memcpy(s_newPin, j->pin, sizeof s_newPin);
		memcpy(s_newCert, j->cert, sizeof s_newCert);
		s_newCertOk = j->certOk;
		snprintf(s_oldPin, sizeof s_oldPin, "%s", s_draft.pin);
		audio_play(SFX_ALERT);
		go(SV_CHANGED);
		return;
	}

	bool canSave = s_editIdx < 0;
	if (j->ok) snprintf(e, sizeof e, T("msg.http"), j->status);
	else err_text(j->err, e, sizeof e);
	message("msg.check_failed", e, canSave ? T("msg.save_later") : "", canSave, back);
	if (!j->ok) err_detail(j->err);
}

static void poll_job(void)
{
	if (!s_jobRunning || !__atomic_load_n(&s_job.done, __ATOMIC_ACQUIRE)) return;
	job_release();

	Job r = s_job;
	pv_wipe(&s_job, sizeof s_job);
	bool use = !s_jobAbandoned && s_view == SV_BUSY;
	s_jobAbandoned = false;
	if (use) {
		if (r.kind == JOB_CONTACT) after_contact(&r);
		else after_verify(&r);
	}
	pv_wipe(&r, sizeof r);
}



enum { F_KIND, F_NAME, F_HOST, F_PORT, F_TOKEN, F_SECRET, F_GO, F_COUNT };

#define PVE_PORT 8006

static void start_manual(int editIdx)
{
	clear_draft();
	s_editIdx = editIdx;
	s_fromQr = false;
	s_fromForm = true;
	if (editIdx >= 0) s_draft = s_p[editIdx];
	else s_draft.port = PVE_PORT;
	s_field = editIdx >= 0 ? F_SECRET : F_HOST;
	go(SV_FORM);
}

static void start_qr(void)
{
	char text[512];
	bool got = qr_scan(text, sizeof text);
	if (!got) {
		pv_wipe(text, sizeof text);
		if (qr_error()[0]) message("msg.camera", qr_error(), T("msg.use_manual"), false, SV_ADD);
		return;
	}
	clear_draft();
	bool ok = profile_from_qr(text, &s_draft);
	pv_wipe(text, sizeof text);
	if (!ok) {
		message("msg.not_qr", T("msg.not_qr1"), T("msg.not_qr2"), false, SV_ADD);
		return;
	}
	s_fromQr = true;
	s_fromForm = false;
	s_editIdx = -1;
	s_conflictIdx = profile_qr_pin_conflict(s_p, s_n, &s_draft);
	for (int i = 0; i < s_n; i++)
		if (profile_same_server(&s_p[i], &s_draft) && !strcmp(s_p[i].tokenId, s_draft.tokenId)) {
			s_editIdx = i;
			memcpy(s_draft.name, s_p[i].name, sizeof s_draft.name);
		}
	if (s_editIdx < 0 && s_n >= PV_MAX_PROFILES) {
		clear_draft();
		char l1[96];
		snprintf(l1, sizeof l1, T("msg.list_full1"), PV_MAX_PROFILES);
		message("msg.list_full", l1, T("msg.list_full2"), false, SV_LIST);
		return;
	}
	begin(JOB_CONTACT);
}

static void form_edit(void)
{
	char tmp[96];
	switch (s_field) {
	case F_KIND:
		s_draft.pbs = !s_draft.pbs;
		if (s_draft.port == (s_draft.pbs ? PVE_PORT : PBS_PORT)) {
			s_draft.port = s_draft.pbs ? PBS_PORT : PVE_PORT;
			s_draft.pin[0] = 0;
		}
		audio_play(SFX_MOVE);
		break;
	case F_NAME:
		if (kbd_input(T("kb.name"), s_draft.name, tmp, sizeof s_draft.name, KBD_TEXT)) {
			if (profile_name_ok(tmp)) memcpy(s_draft.name, tmp, strlen(tmp) + 1);
			else toast("form.bad_name", W_ERROR);
		}
		break;
	case F_HOST:
		if (kbd_input(T("kb.host"), s_draft.host, tmp, sizeof s_draft.host, KBD_TEXT)) {
			if (pv_host_ok(tmp)) {
				if (strcmp(tmp, s_draft.host)) s_draft.pin[0] = 0;
				memcpy(s_draft.host, tmp, strlen(tmp) + 1);
			} else toast("form.bad_host", W_ERROR);
		}
		break;
	case F_PORT: {
		char init[8];
		snprintf(init, sizeof init, "%d", s_draft.port);
		if (kbd_input(T("kb.port"), init, tmp, 6, KBD_NUMBER)) {
			int v = atoi(tmp);
			if (pv_port_ok(v)) {
				if (v != s_draft.port) s_draft.pin[0] = 0;
				s_draft.port = v;
			} else toast("form.bad_port", W_ERROR);
		}
		break;
	}
	case F_TOKEN:
		if (kbd_input(T("kb.token"), s_draft.tokenId, tmp, sizeof s_draft.tokenId, KBD_TEXT)) {
			if (profile_token_id_ok(tmp)) {
				memcpy(s_draft.tokenId, tmp, strlen(tmp) + 1);
				const char *b = strchr(tmp, '!');
				size_t l = (size_t)(b - tmp);
				if (l < sizeof s_draft.user) { memcpy(s_draft.user, tmp, l); s_draft.user[l] = 0; }
			} else toast("form.bad_token", W_ERROR);
		}
		break;
	case F_SECRET:
		if (kbd_input(T("kb.secret"), NULL, tmp, sizeof s_draft.secret, KBD_PASSWORD)) {
			if (profile_secret_ok(tmp)) memcpy(s_draft.secret, tmp, strlen(tmp) + 1);
			else toast("form.bad_secret", W_ERROR);
		}
		break;
	case F_GO:
		if (!pv_host_ok(s_draft.host)) { toast("form.need_host", W_WARN); s_field = F_HOST; break; }
		if (!profile_token_id_ok(s_draft.tokenId)) { toast("form.need_token", W_WARN); s_field = F_TOKEN; break; }
		if (!profile_secret_ok(s_draft.secret)) { toast("form.need_secret", W_WARN); s_field = F_SECRET; break; }
		if (!s_draft.name[0] || !profile_name_ok(s_draft.name)) {
			size_t l = strlen(s_draft.host);
			if (l >= sizeof s_draft.name) l = sizeof s_draft.name - 1;
			memcpy(s_draft.name, s_draft.host, l);
			s_draft.name[l] = 0;
		}
		if (s_editIdx < 0 && s_n >= PV_MAX_PROFILES) { toast("srv.list_full", W_WARN); break; }

		audio_play(SFX_SELECT);
		begin(pv_pin_valid(s_draft.pin) ? JOB_VERIFY : JOB_CONTACT);
		break;
	}
	pv_wipe(tmp, sizeof tmp);
}




#define ROW_ADD      (s_n)
#define ROW_SETTINGS (s_n + 1)
#define LIST_ROWS    (s_n + 2)

static void open_server(bool check)
{
	audio_play(SFX_SELECT);
	if (!s_p[s_sel].secret[0]) { start_manual(s_sel); return; }
	if (!check) {
		WorkerStatus ws;
		worker_status(&ws);
		bool mine = worker_is_for(&s_p[s_sel]);
		if (!(mine && ws.halted)) {
			if (mine) worker_retry();
			live_select(s_sel);
			ui_push(s_p[s_sel].pbs ? &PBS_SCREEN : &DASH_SCREEN);
			return;
		}
	}
	clear_draft();
	s_draft = s_p[s_sel];
	s_editIdx = s_sel;
	s_fromQr = false;
	s_fromForm = false;
	begin(JOB_VERIFY);
}

static void add_server(void)
{
	if (s_n >= PV_MAX_PROFILES) { toast("srv.list_full", W_WARN); return; }
	audio_play(SFX_SELECT);
	s_menuSel = 0;
	go(SV_ADD);
}



enum { SM_OPEN, SM_CHECK, SM_EDIT, SM_DELETE, SM_QUIT, SM_QUIT_YES, SM_QUIT_NO };

static void server_menu_pick(int id)
{
	if (id == SM_QUIT) {
		SheetItem q[2] = { { "srv.quit", SM_QUIT_YES, true, true }, { "btn.cancel", SM_QUIT_NO, true, false } };
		sheet_open(T("srv.quit_q"), q, 2, server_menu_pick);
		return;
	}
	if (id == SM_QUIT_YES) { ui_request_quit(); return; }
	if (id == SM_QUIT_NO || s_sel >= s_n) return;
	switch (id) {
	case SM_OPEN:   open_server(false); break;
	case SM_CHECK:  open_server(true); break;
	case SM_EDIT:   audio_play(SFX_SELECT); start_manual(s_sel); break;
	case SM_DELETE: audio_play(SFX_ALERT); go(SV_DELETE); break;
	}
}

static void server_menu(void)
{
	SheetItem it[5];
	int n = 0;
	if (s_sel < s_n) {
		it[n++] = (SheetItem){ "btn.open", SM_OPEN, true, false };
		it[n++] = (SheetItem){ "help.k.check", SM_CHECK, s_p[s_sel].secret[0] != 0, false };
		it[n++] = (SheetItem){ "btn.edit", SM_EDIT, true, false };
		it[n++] = (SheetItem){ "btn.delete", SM_DELETE, true, true };
	}
	it[n++] = (SheetItem){ "srv.quit", SM_QUIT, true, false };
	sheet_open(s_sel < s_n ? s_p[s_sel].name : T("srv.title"), it, n, server_menu_pick);
}

static const CtlMap *servers_ctl(void)
{
	switch (s_view) {
	case SV_LIST:            return s_loadFailed ? &CTL_SERVERS_BROKEN : s_n ? &CTL_SERVERS : &CTL_SERVERS_EMPTY;
	case SV_ADD:             return &CTL_SRV_ADD;
	case SV_FORM:            return &CTL_SRV_FORM;
	case SV_BUSY:            return &CTL_SRV_BUSY;
	case SV_FINGER:          return &CTL_SRV_FINGER;
	case SV_CHANGED:         return &CTL_SRV_CHANGED;
	case SV_CHANGED_CONFIRM: return &CTL_SRV_CONFIRM;
	case SV_MSG:             return &CTL_SRV_MSG;
	case SV_DELETE:          return &CTL_SRV_DELETE;
	case SV_CORRUPT:         return &CTL_SRV_CORRUPT;
	}
	return &CTL_SERVERS;
}

static void servers_input(u32 down, u32 held, float now)
{
	s_now = now;
	poll_job();
	switch (s_view) {
	case SV_LIST:
		if (s_loadFailed) {
			if (ctl_down(&CTL_SERVERS_BROKEN, CB_A, down)) { audio_play(SFX_ALERT); go(SV_CORRUPT); }
			if (ctl_down(&CTL_SERVERS_BROKEN, CB_START, down)) { server_menu(); break; }
			if (ctl_down(&CTL_SERVERS_BROKEN, CB_R, down)) {
				audio_play(SFX_SELECT);
				reload();
				if (s_loadFailed) toast("srv.still_unreadable", W_ERROR);
				else toast("srv.loaded", W_OK);
			}
			break;
		}
		if (s_n == 0) {
			if (ctl_down(&CTL_SERVERS_EMPTY, CB_A, down)) { audio_play(SFX_SELECT); s_menuSel = 0; go(SV_ADD); }
			if (ctl_down(&CTL_SERVERS_EMPTY, CB_X, down)) { audio_play(SFX_TAB); ui_push(&PREFS_SCREEN); }
			if (ctl_down(&CTL_SERVERS_EMPTY, CB_START, down)) server_menu();
			break;
		}
		if (w_repeat(down, held, KEY_DOWN) && s_sel < LIST_ROWS - 1) { s_sel++; audio_play(SFX_MOVE); }
		if (w_repeat(down, held, KEY_UP) && s_sel > 0) { s_sel--; audio_play(SFX_MOVE); }
		if (ctl_down(&CTL_SERVERS, CB_X, down)) { add_server(); break; }
		if (ctl_down(&CTL_SERVERS, CB_A, down)) {
			if (s_sel == ROW_ADD) add_server();
			else if (s_sel == ROW_SETTINGS) { audio_play(SFX_TAB); ui_push(&PREFS_SCREEN); }
			else open_server(false);
			break;
		}
		if (ctl_down(&CTL_SERVERS, CB_START, down)) { server_menu(); break; }
		if (s_sel < s_n && ctl_down(&CTL_SERVERS, CB_R, down)) open_server(true);
		break;
	case SV_ADD:
		if (down & (KEY_UP | KEY_DOWN)) { s_menuSel ^= 1; audio_play(SFX_MOVE); }
		if (ctl_down(&CTL_SRV_ADD, CB_B, down)) { audio_play(SFX_BACK); go(SV_LIST); }
		if (ctl_down(&CTL_SRV_ADD, CB_A, down)) {
			audio_play(SFX_SELECT);
			if (s_menuSel == 0) start_qr();
			else start_manual(-1);
		}
		break;
	case SV_FORM:
		if (w_repeat(down, held, KEY_DOWN) && s_field < F_COUNT - 1) { s_field++; audio_play(SFX_MOVE); }
		if (w_repeat(down, held, KEY_UP) && s_field > 0) { s_field--; audio_play(SFX_MOVE); }
		if (ctl_down(&CTL_SRV_FORM, CB_B, down)) { audio_play(SFX_BACK); clear_draft(); go(s_editIdx >= 0 ? SV_LIST : SV_ADD); }
		if (ctl_down(&CTL_SRV_FORM, CB_A, down)) form_edit();
		break;
	case SV_BUSY:
		if (ctl_down(&CTL_SRV_BUSY, CB_B, down)) {
			audio_play(SFX_BACK);
			s_jobAbandoned = true;
			if (s_fromForm) go(SV_FORM);
			else { clear_draft(); go(SV_LIST); }
		}
		break;
	case SV_FINGER:
		if (ctl_down(&CTL_SRV_FINGER, CB_A, down)) {
			memcpy(s_draft.pin, s_newPin, sizeof s_draft.pin);
			audio_play(SFX_SELECT);
			begin(JOB_VERIFY);
		}
		if (ctl_down(&CTL_SRV_FINGER, CB_B, down)) { audio_play(SFX_BACK); go(SV_FORM); }
		break;
	case SV_CHANGED:
		if (ctl_down(&CTL_SRV_CHANGED, CB_X, down)) { audio_play(SFX_ALERT); go(SV_CHANGED_CONFIRM); }
		if (ctl_down(&CTL_SRV_CHANGED, CB_B, down)) {
			audio_play(SFX_BACK);
			if (s_fromForm) go(SV_FORM);
			else { clear_draft(); go(SV_LIST); }
		}
		break;
	case SV_CHANGED_CONFIRM:
		if (ctl_down(&CTL_SRV_CONFIRM, CB_A, down)) {
			memcpy(s_draft.pin, s_newPin, sizeof s_draft.pin);
			audio_play(SFX_SELECT);
			begin(JOB_VERIFY);
		}
		if (ctl_down(&CTL_SRV_CONFIRM, CB_B, down)) { audio_play(SFX_BACK); go(SV_CHANGED); }
		break;
	case SV_MSG:
		if (s_msgCanSave && ctl_down(&CTL_SRV_MSG, CB_A, down)) {
			if (commit_draft()) { toast("msg.saved_unchecked", W_OK); clear_draft(); go(SV_LIST); }
			else message("msg.not_saved", T("msg.storage_unavail"), "", false, SV_LIST);
			break;
		}
		if (ctl_down(&CTL_SRV_MSG, CB_A, down) || ctl_down(&CTL_SRV_MSG, CB_B, down)) {
			audio_play(SFX_BACK);
			if (s_msgBack == SV_LIST || s_msgBack == SV_ADD) clear_draft();
			go(s_msgBack);
		}
		break;
	case SV_CORRUPT:
		if (ctl_down(&CTL_SRV_CORRUPT, CB_A, down)) {
			char moved[160];
			if (profiles_quarantine(PROFILES_PATH, (long)time(NULL), moved, sizeof moved)) {
				reload();
				toast("cor.moved", W_OK);
				audio_play(SFX_OK);
				go(SV_LIST);
			} else {
				message("msg.not_moved", T("msg.rename_failed"), T("msg.check_sd"), false, SV_LIST);
			}
		}
		if (ctl_down(&CTL_SRV_CORRUPT, CB_B, down)) { audio_play(SFX_BACK); go(SV_LIST); }
		break;
	case SV_DELETE:
		if (ctl_down(&CTL_SRV_DELETE, CB_A, down)) {
			PvProfile next[PV_MAX_PROFILES];
			memcpy(next, s_p, sizeof next);
			memmove(&next[s_sel], &next[s_sel + 1], (size_t)(s_n - s_sel - 1) * sizeof next[0]);
			pv_wipe(&next[s_n - 1], sizeof next[0]);

			bool ok = save_list(next, s_n - 1);
			if (ok) {
				http_forget_profile(s_p[s_sel].host, s_p[s_sel].port, s_p[s_sel].pin);
				memcpy(s_p, next, sizeof s_p);
				s_n--;
				if (s_sel >= s_n && s_sel > 0) s_sel--;
				toast("del.done", W_OK);
				audio_play(SFX_OK);
				go(SV_LIST);
			} else {
				message("msg.not_deleted", T("msg.storage_unavail"), "", false, SV_LIST);
			}
			pv_wipe(next, sizeof next);
		}
		if (ctl_down(&CTL_SRV_DELETE, CB_B, down)) { audio_play(SFX_BACK); go(SV_LIST); }
		break;
	}
}



#define M    16.f
#define W    288.f

static void title(const char *key, float a)
{
	r_ui(key, "screen", M, 12.f, r_alpha(COL_TXT, a), AL_LEFT);
}

static const char *banner_key(void)
{
	if (!s_netOk || !s_sealOk) return "srv.banner.noseal";
	if (s_loadFailed) return "srv.banner.unreadable";
	return NULL;
}

static void banner(float y, float a)
{
	const char *k = banner_key();
	if (!k) return;
	r_round(M, y, W, 40.f, 6.f, r_alpha(r_mix(COL_PANEL, COL_DOWN, 0.25f), a));
	r_ui(k, NULL, 160.f, y + 5.f, r_alpha(COL_TXT, a), AL_CENTER);
}

static void draw_corrupt(bool fromList, float a);




typedef struct { const char *label; u32 dot; char sub[160]; } RowState;

static void row_state(const PvProfile *p, RowState *rs)
{
	rs->sub[0] = 0;
	if (!worker_is_for(p)) {
		rs->label = T(p->secret[0] ? "srv.ready" : "srv.token_needed");
		rs->dot = p->secret[0] ? COL_FAINT : COL_WARN;
		LiveSeen sv;
		live_seen(p, &sv);
		if (sv.known && p->secret[0]) {
			char ago[24];
			live_ago(sv.seenAgoMs, ago, sizeof ago);
			if (sv.pbs) snprintf(rs->sub, sizeof rs->sub, T("srv.seen_pbs"), sv.stores, ago);
			else snprintf(rs->sub, sizeof rs->sub, T("srv.seen"), sv.guests, ago);
		}
		return;
	}
	WorkerStatus st;
	worker_status(&st);
	if (st.halted) {
		rs->label = T("st.key_changed");
		rs->dot = COL_WARN;
		snprintf(rs->sub, sizeof rs->sub, "%s", T("st.a_check"));
	} else if (st.authFailed) {
		rs->label = T("st.auth");
		rs->dot = COL_DOWN;
		snprintf(rs->sub, sizeof rs->sub, "%s", T("st.a_retry"));
	} else if (st.online == WORKER_OK) {
		rs->label = T("st.online");
		rs->dot = COL_OK;
		if (st.pbs) snprintf(rs->sub, sizeof rs->sub, T(st.nStores == 1 ? "st.stores_1" : "st.stores_n"), st.nStores);
		else snprintf(rs->sub, sizeof rs->sub, T(st.nGuests == 1 ? "st.guests_1" : "st.guests_n"), st.nGuests);
	} else if (st.online == WORKER_RETRYING) {
		rs->label = T("st.retrying");
		rs->dot = COL_WARN;
		uint64_t s = st.ageMs == WORKER_AGE_NEVER ? 0 : st.ageMs / 1000u;
		if (st.ageMs == WORKER_AGE_NEVER) snprintf(rs->sub, sizeof rs->sub, "%s", T("st.no_data"));
		else if (s < 120) snprintf(rs->sub, sizeof rs->sub, T("st.age_s"), (unsigned)s);
		else snprintf(rs->sub, sizeof rs->sub, T("st.age_min"), (unsigned)(s / 60u));
	} else {
		rs->label = T("st.connecting");
		rs->dot = COL_MUT;
	}
}

#define ROW_Y    44.f
#define ROW_H    50.f
#define ROW_FIT  3

static void draw_list(float th, float now, float a)
{
	if (s_loadFailed) { draw_corrupt(true, a); return; }
	if (s_n == 0) {
		home_draw_bottom(th, now, a);
		banner(0.f, a);
		return;
	}
	float y0 = ROW_Y;
	if (banner_key()) { banner(4.f, a); y0 = 50.f; }
	else {
		title("srv.title", a);
		char cnt[16];
		snprintf(cnt, sizeof cnt, T("srv.count"), s_n, PV_MAX_PROFILES);
		r_ui_str("srv.count", NULL, cnt, 320.f - M, 16.f, r_alpha(COL_MUT, a), AL_RIGHT);
	}
	int n = LIST_ROWS;
	if (s_sel >= n) s_sel = n - 1;
	if (s_sel < s_top) s_top = s_sel;
	if (s_sel >= s_top + ROW_FIT) s_top = s_sel - ROW_FIT + 1;
	for (int r = 0; r < ROW_FIT && s_top + r < n; r++) {
		int i = s_top + r;
		float y = y0 + ROW_H * (float)r;
		bool sel = i == s_sel;
		r_round(M, y, W, ROW_H - 4.f, 6.f, r_alpha(sel ? COL_PANEL_HI : COL_PANEL, a));
		if (sel) r_rect(M, y + 10.f, 3.f, ROW_H - 24.f, r_alpha(COL_ACCENT, a));
		if (w_hit(M, y, W, ROW_H - 4.f, a)) {
			if (sel) w_press(KEY_A);
			else { s_sel = i; audio_play(SFX_MOVE); }
		}
		if (i >= s_n) {
			bool add = i == ROW_ADD;
			r_sprite_tint(add ? SPR_IC_PLUS : SPR_IC_INFO, M + 10.f, y + 11.f, 0.75f, r_alpha(sel ? COL_ACCENT : COL_MUT, a));
			r_ui(add ? "srv.add_row" : "btn.settings", "row", M + 44.f, y + 15.f, r_alpha(COL_TXT, a), AL_LEFT);
			continue;
		}
		const PvProfile *p = &s_p[i];
		r_sprite_tint(SPR_IC_SERVER, M + 10.f, y + 11.f, 0.75f, r_alpha(sel ? COL_ACCENT : COL_MUT, a));
		RowState rs;
		row_state(p, &rs);
		r_text_data(F_BODY, p->name, M + 44.f, y + 6.f, TS_BODY, r_alpha(COL_TXT, a), AL_LEFT, W - 52.f, sel);
		float cw = w_chip(320.f - M - 6.f, y + 22.f, rs.label, r_alpha(rs.dot, a), AL_RIGHT, WG_CHIP_MAX);
		char hp[256];
		if (rs.sub[0]) snprintf(hp, sizeof hp, "%s \xC2\xB7 %s", p->host, rs.sub);
		else snprintf(hp, sizeof hp, "%s:%d", p->host, p->port);
		tf_utf8_clip(hp);
		r_text_data(F_BODY, hp, M + 44.f, y + 27.f, TS_MIN, r_alpha(COL_MUT, a), AL_LEFT, W - 60.f - cw, sel);
	}
	if (n > ROW_FIT) {
		float h = ROW_H * ROW_FIT * (float)ROW_FIT / (float)n, y = y0 + ROW_H * ROW_FIT * (float)s_top / (float)n;
		r_round(320.f - 6.f, y, 3.f, h - 8.f, 1.5f, r_alpha(COL_BORDER, a));
	}
	w_hints_ctl(&CTL_SERVERS, 0, a);
}

static void menu_item(float y, bool sel, int icon, const char *tk, const char *sk, float a)
{
	r_round(M, y, W, 64.f, 8.f, r_alpha(sel ? COL_ACCENT : COL_BORDER, a));
	r_round(M + (sel ? 2.f : 1.f), y + (sel ? 2.f : 1.f), W - (sel ? 4.f : 2.f), 64.f - (sel ? 4.f : 2.f), 7.f,
	        r_alpha(sel ? COL_PANEL_HI : COL_PANEL, a));
	r_sprite_tint(icon, M + 10.f, y + 16.f, 1.f, r_alpha(sel ? COL_ACCENT : COL_MUT, a));
	r_ui(tk, "menu", M + 50.f, y + 8.f, r_alpha(COL_TXT, a), AL_LEFT);
	r_ui(sk, NULL, M + 50.f, y + 28.f, r_alpha(COL_MUT, a), AL_LEFT);
}


static void menu_touch(float y, int idx, float a)
{
	if (!w_hit(M, y, W, 64.f, a)) return;
	s_menuSel = idx;
	w_press(KEY_A);
}

static void draw_add(float a)
{
	title("add.title", a);
	menu_item(40.f, s_menuSel == 0, SPR_IC_PLUS, "add.qr", "add.qr_sub", a);
	menu_item(110.f, s_menuSel == 1, SPR_IC_INFO, "add.manual", "add.manual_sub", a);
	menu_touch(40.f, 0, a);
	menu_touch(110.f, 1, a);
	r_ui("add.hint", NULL, 160.f, 178.f, r_alpha(COL_MUT, a), AL_CENTER);
	w_hints_ctl(&CTL_SRV_ADD, 0, a);
}

static void draw_form(float a)
{
	title(s_editIdx >= 0 ? "form.edit" : "form.new", a);
	static const char *const label[F_COUNT] = { "form.kind", "form.name", "form.host", "form.port", "form.token", "form.secret", "" };
	const float rh = 22.f;
	for (int f = 0; f < F_COUNT; f++) {
		float y = 40.f + rh * (float)f;
		bool sel = f == s_field;
		if (f == F_GO) {
			w_button(80.f, y + 4.f, 160.f, 26.f, T("form.connect"), sel, sel ? KEY_A : 0, a);
			continue;
		}
		if (w_hit(M - 4.f, y - 2.f, W + 8.f, rh, a)) {
			if (sel) w_press(KEY_A);
			else { s_field = f; audio_play(SFX_MOVE); }
		}
		if (sel) {
			r_round(M - 4.f, y - 2.f, W + 8.f, rh, 5.f, r_alpha(COL_PANEL_HI, a));
			r_rect(M - 4.f, y + 3.f, 3.f, rh - 10.f, r_alpha(COL_ACCENT, a));
		}
		r_ui(label[f], NULL, M + 4.f, y + 2.f, r_alpha(COL_MUT, a), AL_LEFT);
		char v[100];
		switch (f) {
		case F_KIND:   snprintf(v, sizeof v, "%s", T(s_draft.pbs ? "form.kind_pbs" : "form.kind_pve")); break;
		case F_NAME:   snprintf(v, sizeof v, "%s", s_draft.name[0] ? s_draft.name : T("form.name_ph")); break;
		case F_HOST:   snprintf(v, sizeof v, "%s", s_draft.host[0] ? s_draft.host : "-"); break;
		case F_PORT:   snprintf(v, sizeof v, "%d", s_draft.port); break;
		case F_TOKEN:  snprintf(v, sizeof v, "%s", s_draft.tokenId[0] ? s_draft.tokenId : "-"); break;
		default:       snprintf(v, sizeof v, "%s", s_draft.secret[0] ? "********" : "-"); break;
		}
		r_text_data(F_BODY, v, M + 100.f, y + 2.f, TS_MIN, r_alpha(COL_TXT, a), AL_LEFT, W - 104.f, sel);
	}
	w_hints_ctl(&CTL_SRV_FORM, 0, a);
}

static void draw_busy(float now, float a)
{
	float ang = now * 5.f;
	r_ring(160.f, 80.f, 18.f, 22.f, 0.f, 6.2832f, r_alpha(COL_PANEL_HI, a));
	r_ring(160.f, 80.f, 18.f, 22.f, ang, ang + 2.2f + 0.8f * sinf(now * 2.f), r_alpha(COL_ACCENT, a));
	char t[128];
	snprintf(t, sizeof t, T(s_job.kind == JOB_CONTACT ? "busy.reading" : "busy.connecting"), s_draft.host);
	r_ui_str(s_job.kind == JOB_CONTACT ? "busy.reading" : "busy.connecting", NULL, t, 160.f, 116.f, r_alpha(COL_TXT, a), AL_CENTER);
	r_ui(s_job.kind == JOB_CONTACT ? "busy.reading_sub" : "busy.connecting_sub", NULL, 160.f, 140.f, r_alpha(COL_MUT, a), AL_CENTER);
	w_hints_ctl(&CTL_SRV_BUSY, 0, a);
}


static void draw_fingerprint(float y, const unsigned char *cert, bool certOk, const char *pin, const char *oldPin, float a)
{
	r_round(M, y, W, 86.f, 6.f, r_alpha(COL_BORDER, a));
	r_round(M + 1.f, y + 1.f, W - 2.f, 84.f, 5.f, r_alpha(COL_PANEL, a));
	if (certOk) {
		for (int g = 0; g < 4; g++) {
			char hx[24];
			hex_group(cert, g * 8, hx);
			r_text_fit(F_BODY, hx, 160.f, y + 4.f + 16.f * (float)g, TS_MIN, r_alpha(COL_TXT, a), AL_CENTER, W - 16.f);
		}
	} else {
		r_ui("fp.unavailable", NULL, 160.f, y + 20.f, r_alpha(COL_WARN, a), AL_CENTER);
	}
	char k[96], both[48];
	if (oldPin && oldPin[0]) {
		snprintf(both, sizeof both, "%.5s.. \xE2\x86\x92 %.5s..", oldPin, pin);
		pin = both;
	} else {
		snprintf(both, sizeof both, "%.16s..", pin);
		pin = both;
	}
	snprintf(k, sizeof k, T("fp.key"), pin);
	r_ui_str("fp.key", NULL, k, 160.f, y + 68.f, r_alpha(COL_MUT, a), AL_CENTER);
}

static void draw_finger(float a)
{
	title("fp.title", a);
	r_ui("fp.line1", NULL, M, 40.f, r_alpha(COL_MUT, a), AL_LEFT);
	draw_fingerprint(78.f, s_newCert, s_newCertOk, s_newPin, NULL, a);
	r_ui("fp.warn", NULL, 160.f, 168.f, r_alpha(COL_WARN, a), AL_CENTER);
	w_hints_ctl(&CTL_SRV_FINGER, 0, a);
}

static void draw_changed(bool confirm, float a)
{
	title("chg.title", a);
	r_ui("chg.line1", NULL, M, 40.f, r_alpha(COL_WARN, a), AL_LEFT);
	draw_fingerprint(78.f, s_newCert, s_newCertOk, s_newPin, s_oldPin, a);
	if (confirm) {
		r_round(M, 166.f, W, 38.f, 6.f, r_alpha(r_mix(COL_PANEL, COL_DOWN, 0.25f), a));
		r_ui("chg.confirm", NULL, 160.f, 168.f, r_alpha(COL_TXT, a), AL_CENTER);
		w_hints_ctl(&CTL_SRV_CONFIRM, 0, a);
	} else {
		r_ui("chg.compare", NULL, 160.f, 168.f, r_alpha(COL_MUT, a), AL_CENTER);
		w_hints_ctl(&CTL_SRV_CHANGED, 0, a);
	}
}

static void draw_msg(float a)
{
	r_sprite_tint(SPR_IC_INFO, 160.f - 16.f, 16.f, 1.f, r_alpha(COL_WARN, a));
	r_text_box(F_TITLE, s_msgTitle, 160.f, 58.f, TS_TITLE, r_alpha(COL_TXT, a), AL_CENTER, W, 2);
	r_text_box(F_BODY, s_msgBody[0], 160.f, 108.f, TS_MIN, r_alpha(COL_MUT, a), AL_CENTER, W, 2);
	r_text_box(F_BODY, s_msgBody[1], 160.f, 146.f, TS_MIN, r_alpha(COL_MUT, a), AL_CENTER, W, 1);
	if (s_msgDetail[0]) r_text_data(F_BODY, s_msgDetail, 160.f, 172.f, TS_MIN, r_alpha(COL_MUT, a), AL_CENTER, W, true);
	w_hints_ctl(&CTL_SRV_MSG, s_msgCanSave ? 0 : CTL_BIT(CB_A), a);
}

static void draw_delete(float a)
{
	const PvProfile *p = &s_p[s_sel];
	title("del.title", a);
	r_text_data(F_BODY, p->name, 160.f, 72.f, TS_BODY, r_alpha(COL_TXT, a), AL_CENTER, W, true);
	r_ui("del.line1", NULL, 160.f, 108.f, r_alpha(COL_MUT, a), AL_CENTER);
	r_ui("del.line2", NULL, 160.f, 146.f, r_alpha(COL_MUT, a), AL_CENTER);
	w_hints_ctl(&CTL_SRV_DELETE, 0, a);
}

static void draw_corrupt(bool fromList, float a)
{
	title("cor.title", a);
	r_ui("cor.line1", NULL, 160.f, 48.f, r_alpha(COL_MUT, a), AL_CENTER);
	r_ui("cor.line3", NULL, 160.f, 104.f, r_alpha(COL_TXT, a), AL_CENTER);
	r_ui("cor.line4", NULL, 160.f, 142.f, r_alpha(COL_MUT, a), AL_CENTER);
	w_hints_ctl(fromList ? &CTL_SERVERS_BROKEN : &CTL_SRV_CORRUPT, 0, a);
}

static void servers_draw(float now, float a)
{
	float th = now - s_enterAt;
	float k = an_out_cubic(an_span(now - s_viewAt, 0.f, W_SLIDE_S));
	bool home = s_view == SV_LIST && s_n == 0 && !s_loadFailed;
	float va = home ? a : a * k;
	C3D_Mtx m;
	C2D_ViewSave(&m);
	if (!home && k < 1.f) C2D_ViewTranslate((float)s_viewDir * (1.f - k) * 24.f, 0.f);
	switch (s_view) {
	case SV_LIST:            draw_list(th, now, va); break;
	case SV_ADD:             draw_add(va); break;
	case SV_FORM:            draw_form(va); break;
	case SV_BUSY:            draw_busy(now, va); break;
	case SV_FINGER:          draw_finger(va); break;
	case SV_CHANGED:         draw_changed(false, va); break;
	case SV_CHANGED_CONFIRM: draw_changed(true, va); break;
	case SV_MSG:             draw_msg(va); break;
	case SV_DELETE:          draw_delete(va); break;
	case SV_CORRUPT:         draw_corrupt(false, va); break;
	}
	C2D_ViewRestore(&m);
}

static void servers_enter(void) { s_enterAt = w_now(); }

const Screen SERVERS_SCREEN = { servers_enter, servers_input, servers_draw, NULL, &CTL_SERVERS, servers_ctl };



static void reload(void)
{
	pv_wipe(s_p, sizeof s_p);
	bool upgrade = false;
	int n = profiles_load_ex(PROFILES_PATH, s_p, PV_MAX_PROFILES, s_sealOk ? seal_open : NULL, &upgrade);
	s_loadFailed = n < 0;
	s_n = n < 0 ? 0 : n;
	s_sel = s_top = 0;

	if (upgrade && s_n > 0) save_list(s_p, s_n);
}

void servers_boot_load(void)
{
	s_view = SV_LIST;
	s_editIdx = -1;
	s_netOk = http_init();
	s_sealOk = s_netOk && seal_init();
	reload();
}

void servers_start_add(bool qr)
{
	s_now = w_now();
	if (s_loadFailed) return;
	if (s_n >= PV_MAX_PROFILES) { toast("srv.list_full", W_WARN); return; }
	s_menuSel = qr ? 0 : 1;
	if (qr) {
		go(SV_ADD);
		start_qr();
	} else start_manual(-1);
}

int servers_count(void) { return s_n; }
int servers_selected(void) { return s_sel; }
const PvProfile *servers_get(int i) { return i >= 0 && i < s_n ? &s_p[i] : NULL; }

void servers_exit(void)
{
	job_release();
	pv_wipe(&s_job, sizeof s_job);
	clear_draft();
	pv_wipe(s_p, sizeof s_p);
	s_n = 0;
	seal_exit();
}
