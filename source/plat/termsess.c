// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "termsess.h"
#include "http.h"
#include "keepawake.h"
#include "waitres.h"
#include "ws.h"
#include "ws_frame.h"

#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STACK_SIZE   (128 * 1024)
#define OUT_CAP      (256 * 1024)
#define IN_CAP       4096
#define LOGIN_MS     10000
#define POLL_MS      16

typedef struct {

	PvProfile prof;
	char      auth[256];
	char      node[64];
	PvTermTarget tgt;

	uint8_t  *out;  size_t outHead, outLen;
	uint8_t   in[IN_CAP]; size_t inLen;
	int       cols, rows;
	bool      resize, quit;
	TsState   state;
	TsEnd     end;
	int       code;
	char      detail[96];
	u64       sentAt;
	int       echoMs;
} Sess;

static Sess     *s_s;
static Thread    s_thr;
static LightLock s_lock;
static bool      s_lockInit;

static void wipe(void *p, size_t n)
{
	volatile unsigned char *v = p;
	while (n--) *v++ = 0;
}

static void set_state(Sess *s, TsState st)
{
	LightLock_Lock(&s_lock);
	s->state = st;
	LightLock_Unlock(&s_lock);
}

static void finish(Sess *s, TsEnd e, int code, const char *detail)
{
	LightLock_Lock(&s_lock);
	if (s->state != TS_ENDED) {
		s->end = e;
		s->code = code;
		snprintf(s->detail, sizeof s->detail, "%s", detail ? detail : "");
		s->state = TS_ENDED;
	}
	LightLock_Unlock(&s_lock);
}

static bool quitting(Sess *s)
{
	LightLock_Lock(&s_lock);
	bool q = s->quit;
	LightLock_Unlock(&s_lock);
	return q;
}


static size_t out_room(Sess *s)
{
	LightLock_Lock(&s_lock);
	size_t r = OUT_CAP - s->outLen;
	LightLock_Unlock(&s_lock);
	return r;
}

static void out_push(Sess *s, const uint8_t *p, size_t n)
{
	LightLock_Lock(&s_lock);
	if (s->sentAt) {
		s->echoMs = (int)(osGetTime() - s->sentAt);
		s->sentAt = 0;
	}
	for (size_t i = 0; i < n && s->outLen < OUT_CAP; i++) {
		s->out[(s->outHead + s->outLen) % OUT_CAP] = p[i];
		s->outLen++;
	}
	LightLock_Unlock(&s_lock);
}

static TsEnd ws_err_kind(const char *err)
{
	if (!strncmp(err, "tls:pin", 7)) return TSE_PIN;
	if (!strncmp(err, "ws:auth", 7)) return TSE_PERM;
	if (!strncmp(err, "net:nomem", 9)) return TSE_NOMEM;
	return TSE_CONNECT;
}

static void run(void *arg)
{
	Sess *s = arg;
	PvConn *c = NULL;
	PvWs *w = NULL;
	uint8_t *buf = malloc(16384);
	uint8_t *frame = malloc(IN_CAP + 32);
	PvTermTicket *tk = calloc(1, sizeof *tk);
	char *path = malloc(4096);
	if (!buf || !frame || !tk || !path) { finish(s, TSE_NOMEM, 0, ""); goto done; }


	set_state(s, TS_TICKET);
	c = http_open(s->prof.host, s->prof.port, s->auth, s->prof.pin);
	if (!c) { finish(s, TSE_TICKET, 0, "net:open"); goto done; }
	char form[32];
	if (!pvt_path_termproxy(&s->tgt, path, 4096, form, sizeof form)) { finish(s, TSE_TICKET, 0, "path"); goto done; }
	PvResp r;
	bool ok = http_req(c, "POST", path, form[0] ? form : NULL, &r);
	if (!ok) {
		finish(s, !strncmp(r.err, "tls:pin", 7) ? TSE_PIN : TSE_LOST, 0, r.err);
		goto done;
	}
	if (r.status == 401 || r.status == 403) {
		finish(s, TSE_PERM, (int)r.status, "");
		if (r.body) wipe(r.body, r.len);
		http_free(&r);
		goto done;
	}
	bool parsed = r.status == 200 && pvt_parse_ticket(r.body, r.len, tk);
	char st[16];
	snprintf(st, sizeof st, "HTTP %ld", r.status);
	if (r.body) wipe(r.body, r.len);
	http_free(&r);
	if (!parsed) { finish(s, TSE_TICKET, 0, st); goto done; }
	if (quitting(s)) goto done;


	set_state(s, TS_CONNECT);
	if (!pvt_path_websocket(&s->tgt, tk, path, 4096)) { finish(s, TSE_TICKET, 0, "path"); goto done; }
	char err[96];
	w = ws_open_ex(c, path, err, sizeof err);
	wipe(path, 4096);
	if (!w) { finish(s, ws_err_kind(err), 0, err); goto done; }


	set_state(s, TS_LOGIN);
	size_t ln = pvt_login((char *)frame, IN_CAP + 32, tk->user, tk->ticket);
	wipe(tk, sizeof *tk);
	bool sent = ln && ws_send(w, WS_OP_BIN, frame, ln);
	wipe(frame, IN_CAP + 32);
	if (!sent) { finish(s, TSE_LOST, ws_close_code(w), ws_close_reason(w)); goto done; }
	u64 until = osGetTime() + LOGIN_MS;
	int got = 0;
	while (!got && osGetTime() < until && !quitting(s)) got = ws_recv(w, buf, 16384, 100);
	if (got == WS_CLOSED) { finish(s, TSE_LOGIN, ws_close_code(w), ws_close_reason(w)); goto done; }
	if (got <= 0) { if (!quitting(s)) finish(s, TSE_LOGIN, 0, "timeout"); goto done; }
	if (!pvt_login_ok(buf, (size_t)got)) { finish(s, TSE_LOGIN, 0, "refused"); goto done; }
	if (got > 2) out_push(s, buf + 2, (size_t)got - 2);
	set_state(s, TS_LIVE);
	keepawake_start(s->prof.host);


	u64 lastSend = osGetTime();
	LightLock_Lock(&s_lock);
	s->resize = true;
	LightLock_Unlock(&s_lock);
	while (!quitting(s)) {

		char msg[32];
		size_t mn = 0;
		size_t kn = 0;
		uint8_t keys[IN_CAP];
		LightLock_Lock(&s_lock);
		if (s->resize) {
			mn = pvt_resize(msg, sizeof msg, s->cols, s->rows);
			s->resize = false;
		}
		if (s->inLen) {
			kn = s->inLen;
			memcpy(keys, s->in, kn);
			wipe(s->in, kn);
			s->inLen = 0;
			if (!s->sentAt) s->sentAt = osGetTime();
		}
		LightLock_Unlock(&s_lock);
		bool okSend = true;
		if (mn) okSend = ws_send(w, WS_OP_BIN, msg, mn);
		if (okSend && kn) {
			size_t fn = pvt_input(frame, IN_CAP + 32, keys, kn);
			okSend = fn && ws_send(w, WS_OP_BIN, frame, fn);
			wipe(frame, fn);
		}
		wipe(keys, kn);
		u64 now = osGetTime();
		if (okSend && now - lastSend >= PVT_KEEPALIVE_MS) {
			char ka[4];
			size_t n = pvt_keepalive(ka, sizeof ka);
			okSend = ws_send(w, WS_OP_BIN, ka, n);
			lastSend = now;
		}
		if (mn || kn) lastSend = now;
		if (!okSend) { finish(s, TSE_LOST, ws_close_code(w), ws_close_reason(w)); break; }


		size_t room = out_room(s);
		if (room < 1024) { svcSleepThread((s64)POLL_MS * 1000000); continue; }
		int n = ws_recv(w, buf, room < 16384 ? room : 16384, POLL_MS);
		if (n > 0) out_push(s, buf, (size_t)n);
		else if (n == WS_CLOSED) {
			int code = ws_close_code(w);
			finish(s, code == WS_CLOSE_ABNORMAL ? TSE_LOST : TSE_CLOSED, code, ws_close_reason(w));
			break;
		}
	}

done:
	keepawake_stop();
	if (quitting(s)) finish(s, TSE_NONE, 0, "");
	if (w) ws_close(w, WS_CLOSE_NORMAL);
	if (c) http_close(c);
	if (tk) { wipe(tk, sizeof *tk); free(tk); }
	if (buf) { wipe(buf, 16384); free(buf); }
	if (frame) { wipe(frame, IN_CAP + 32); free(frame); }
	free(path);
	wipe(s->auth, sizeof s->auth);
	wipe(s->prof.secret, sizeof s->prof.secret);
}

bool ts_start(const PvProfile *p, const PvTermTarget *t, int cols, int rows)
{
	if (!p || !t || !t->node || s_s || s_thr) return false;
	if (!s_lockInit) { LightLock_Init(&s_lock); s_lockInit = true; }
	Sess *s = calloc(1, sizeof *s);
	if (!s) return false;
	s->out = malloc(OUT_CAP);
	if (!s->out || !profile_auth_header(p, s->auth, sizeof s->auth)) {
		free(s->out);
		wipe(s, sizeof *s);
		free(s);
		return false;
	}
	s->prof = *p;
	snprintf(s->node, sizeof s->node, "%s", t->node);
	s->tgt = *t;
	s->tgt.node = s->node;
	s->cols = cols;
	s->rows = rows;
	s->state = TS_TICKET;
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	if (prio < 0x3F) prio++;
	s_s = s;
	s_thr = threadCreate(run, s, STACK_SIZE, prio, -2, false);
	if (!s_thr) {
		s_s = NULL;
		wipe(s->auth, sizeof s->auth);
		wipe(&s->prof, sizeof s->prof);
		free(s->out);
		free(s);
		return false;
	}
	return true;
}

TsState ts_state(void)
{
	if (!s_s) return TS_OFF;
	LightLock_Lock(&s_lock);
	TsState st = s_s->state;
	LightLock_Unlock(&s_lock);
	return st;
}

size_t ts_read(void *out, size_t cap)
{
	if (!s_s || !out) return 0;
	uint8_t *o = out;
	LightLock_Lock(&s_lock);
	size_t n = s_s->outLen < cap ? s_s->outLen : cap;
	for (size_t i = 0; i < n; i++) o[i] = s_s->out[(s_s->outHead + i) % OUT_CAP];
	s_s->outHead = (s_s->outHead + n) % OUT_CAP;
	s_s->outLen -= n;
	LightLock_Unlock(&s_lock);
	return n;
}

bool ts_write(const void *d, size_t n)
{
	if (!s_s || !d || !n) return false;
	LightLock_Lock(&s_lock);
	bool ok = s_s->state == TS_LIVE && s_s->inLen + n <= IN_CAP;
	if (ok) {
		memcpy(s_s->in + s_s->inLen, d, n);
		s_s->inLen += n;
	}
	LightLock_Unlock(&s_lock);
	return ok;
}

void ts_resize(int cols, int rows)
{
	if (!s_s) return;
	LightLock_Lock(&s_lock);
	if (cols != s_s->cols || rows != s_s->rows) {
		s_s->cols = cols;
		s_s->rows = rows;
		s_s->resize = true;
	}
	LightLock_Unlock(&s_lock);
}

TsEnd ts_end(int *code, char *detail, size_t n)
{
	if (!s_s) return TSE_NONE;
	LightLock_Lock(&s_lock);
	TsEnd e = s_s->end;
	if (code) *code = s_s->code;
	if (detail && n) snprintf(detail, n, "%s", s_s->detail);
	LightLock_Unlock(&s_lock);
	return e;
}

int ts_echo_ms(void)
{
	if (!s_s) return -1;
	LightLock_Lock(&s_lock);
	int e = s_s->echoMs;
	LightLock_Unlock(&s_lock);
	return e;
}

bool ts_stop_async(void)
{
	if (!s_thr) return true;
	LightLock_Lock(&s_lock);
	s_s->quit = true;
	LightLock_Unlock(&s_lock);
	if (!pv_wait_signalled(threadJoin(s_thr, 0))) return false;
	threadFree(s_thr);
	s_thr = NULL;
	wipe(s_s->in, sizeof s_s->in);
	free(s_s->out);
	wipe(s_s, sizeof *s_s);
	free(s_s);
	s_s = NULL;
	return true;
}

void ts_stop(void)
{
	if (!s_thr) return;
	if (ts_stop_async()) return;
	threadJoin(s_thr, U64_MAX);
	ts_stop_async();
}
