// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z












#include "worker.h"
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "http.h"
#include "pbs_model.h"
#include "rate.h"
#include "sys3ds.h"
#include "waitres.h"

#define JOBQ        8
#define RESQ        8
#define STACK_SIZE  (128 * 1024)
#define POLL_PATH   "/api2/json/cluster/resources"
#define PBS_USAGE   "/api2/json/status/datastore-usage"
#define PBS_STORES  "/api2/json/admin/datastore"
#define PBS_TASKS   "/api2/json/nodes/localhost/tasks?limit=50"
#define PBS_CFG_EVERY 15
#define MIN_GAP_MS  200
#define AUTH_MAX    200

typedef struct {
	JobKind kind;
	int     tag;
	char    method[8];
	char    path[320];
	char    form[4096];
	bool    hasForm;
} Job;

typedef struct {

	PvProfile prof;
	char      auth[AUTH_MAX];


	PvConn    *conn;
	Rate       rate;
	PvCluster *work;
	PbsSite   *pbsWork;
	PbsStoreCfg cfg[PBS_MAX_STORES];
	int        nCfg, polls;
	PbsTask    lastTasks[PBS_MAX_TASKS];
	int        nLastTasks;


	PvCluster *pub;
	PbsSite   *pbsPub;
	RingSet    rings;
	int        online, fails, nextMs;
	bool       halted, authFailed, haveData;
	int        fixedMs;
	bool       rateDirty;
	u64        lastOkMs;
	u32        gen;
	char       err[96];
	Job        jobs[JOBQ];
	int        jobHead, jobCount;
	WorkerResult res[RESQ];
	int        resHead, resCount;
	bool       quit, paused, kick;
} W;

static W         *s_w;
static Thread     s_thr;
static LightLock  s_lock;
static LightEvent s_ev;
static bool       s_syncInit;
static int        s_fixedMs;



static void copy_cluster(PvCluster *dst, const PvCluster *src)
{
	int nn = src->nNodes < 0 ? 0 : (src->nNodes > PV_MAX_NODES ? PV_MAX_NODES : src->nNodes);
	int ng = src->nGuests < 0 ? 0 : (src->nGuests > PV_MAX_GUESTS ? PV_MAX_GUESTS : src->nGuests);
	int ns = src->nStores < 0 ? 0 : (src->nStores > PV_MAX_STORES ? PV_MAX_STORES : src->nStores);
	memcpy(dst->nodes, src->nodes, sizeof src->nodes[0] * (size_t)nn);
	memcpy(dst->guests, src->guests, sizeof src->guests[0] * (size_t)ng);
	memcpy(dst->stores, src->stores, sizeof src->stores[0] * (size_t)ns);
	dst->nNodes = nn;
	dst->nGuests = ng;
	dst->nStores = ns;
	dst->fetchedMs = src->fetchedMs;
}

static void release(W *w)
{
	if (!w) return;
	if (w->conn) http_close(w->conn);
	for (int i = 0; i < RESQ; i++) free(w->res[i].body);
	free(w->work);
	free(w->pub);
	free(w->pbsWork);
	free(w->pbsPub);
	pv_wipe(w, sizeof *w);
	free(w);
}

static bool ensure_conn(W *w, char *err, size_t n)
{
	if (w->conn) return true;
	w->conn = http_open(w->prof.host, w->prof.port, w->auth, w->prof.pin);
	if (!w->conn) snprintf(err, n, "net:open");
	return w->conn != NULL;
}


static void drop_conn(W *w)
{
	http_close(w->conn);
	w->conn = NULL;
}



static void push_result(W *w, const Job *j, PvResp *r)
{
	LightLock_Lock(&s_lock);
	if (w->resCount == RESQ) {
		free(w->res[w->resHead].body);
		w->res[w->resHead].body = NULL;
		w->resHead = (w->resHead + 1) % RESQ;
		w->resCount--;
	}
	WorkerResult *o = &w->res[(w->resHead + w->resCount) % RESQ];
	o->tag = j->tag;
	o->kind = j->kind;
	o->status = r->status;
	snprintf(o->err, sizeof o->err, "%s", r->err);
	o->body = r->body;
	o->len = r->len;
	r->body = NULL;
	r->len = 0;
	w->resCount++;
	LightLock_Unlock(&s_lock);
}

static void run_job(W *w, const Job *j)
{
	PvResp r;
	memset(&r, 0, sizeof r);
	if (ensure_conn(w, r.err, sizeof r.err)) {
		if (!http_req(w->conn, j->method, j->path, j->hasForm ? j->form : NULL, &r)) {
			bool pinBad = !strncmp(r.err, "tls:pin", 7);
			drop_conn(w);
			if (pinBad) {
				LightLock_Lock(&s_lock);
				w->halted = true;
				w->online = WORKER_OFF;
				snprintf(w->err, sizeof w->err, "%s", r.err);
				LightLock_Unlock(&s_lock);
			}
		} else if (r.status == 401 || r.status == 403) {


			PvError e;
			memset(&e, 0, sizeof e);
			pv_parse_error((int)r.status, r.body, &e);
			bool privilege = strstr(e.text, "Permission check failed") ||
			                 (r.body && strstr(r.body, "ermission check failed"));
			if (r.status == 401 || !privilege) {
				LightLock_Lock(&s_lock);
				w->authFailed = true;
				w->online = WORKER_AUTH;
				snprintf(w->err, sizeof w->err, "http:%ld %s", r.status, e.code);
				LightLock_Unlock(&s_lock);
			}
		}
	}
	push_result(w, j, &r);
	http_free(&r);
}


static bool get200(W *w, const char *path, PvResp *r, char *err, size_t n, bool *pinBad, bool *authBad)
{
	memset(r, 0, sizeof *r);
	if (!http_req(w->conn, "GET", path, NULL, r)) {
		snprintf(err, n, "%s", r->err);
		*pinBad = !strncmp(r->err, "tls:pin", 7);
		drop_conn(w);
		return false;
	}
	if (r->status == 200) return true;
	PvError e;
	memset(&e, 0, sizeof e);
	pv_parse_error((int)r->status, r->body, &e);
	snprintf(err, n, "http:%ld %s", r->status, e.code);
	*authBad = r->status == 401 || r->status == 403;
	return false;
}


static bool poll_pve(W *w, char *err, size_t n, bool *pinBad, bool *authBad, float *ms)
{
	PvResp r;
	bool ok = get200(w, POLL_PATH, &r, err, n, pinBad, authBad);
	if (ok) {
		PvError e;
		memset(&e, 0, sizeof e);
		ok = pv_parse_resources(r.body, r.len, w->work, &e);
		if (!ok) snprintf(err, n, "parse:%s", e.code);
	}
	*ms = r.ms;
	http_free(&r);
	return ok;
}



static bool poll_pbs(W *w, char *err, size_t n, bool *pinBad, bool *authBad, float *ms)
{
	PvResp r;
	PvError e;
	memset(&e, 0, sizeof e);
	bool ok = get200(w, PBS_USAGE, &r, err, n, pinBad, authBad);
	*ms = r.ms;
	if (ok && !pbs_parse_usage(r.body, r.len, w->pbsWork, &e)) { snprintf(err, n, "parse:%s", e.code); ok = false; }
	http_free(&r);
	if (!ok) return false;

	char e2[96];
	bool pb = false, ab = false;
	if (w->polls++ % PBS_CFG_EVERY == 0) {
		if (get200(w, PBS_STORES, &r, e2, sizeof e2, &pb, &ab)) {
			int c = pbs_parse_datastores(r.body, r.len, w->cfg, PBS_MAX_STORES, NULL);
			if (c >= 0) w->nCfg = c;
		}
		http_free(&r);
		if (pb) { snprintf(err, n, "%s", e2); *pinBad = true; return false; }
		if (!ensure_conn(w, err, n)) return false;
	}
	pbs_merge_cfg(w->pbsWork, w->cfg, w->nCfg);



	w->pbsWork->nTasks = 0;
	if (get200(w, PBS_TASKS, &r, e2, sizeof e2, &pb, &ab)) {
		pbs_parse_tasks(r.body, r.len, w->pbsWork, NULL);
		w->nLastTasks = w->pbsWork->nTasks;
		memcpy(w->lastTasks, w->pbsWork->tasks, sizeof w->lastTasks[0] * (size_t)w->nLastTasks);
	} else if (r.status == 0) {
		w->pbsWork->nTasks = w->nLastTasks;
		memcpy(w->pbsWork->tasks, w->lastTasks, sizeof w->lastTasks[0] * (size_t)w->nLastTasks);
	} else {
		w->nLastTasks = 0;
	}
	*ms += r.ms;
	http_free(&r);
	if (pb) { snprintf(err, n, "%s", e2); *pinBad = true; return false; }
	return true;
}


static u64 poll_once(W *w)
{
	u64 t0 = osGetTime();
	char err[96] = "";
	bool ok = false, pinBad = false, authBad = false;
	bool fresh = w->conn == NULL;
	float ms = 0.f;

	LightLock_Lock(&s_lock);
	bool dirty = w->rateDirty;
	int fixedMs = w->fixedMs;
	w->rateDirty = false;
	LightLock_Unlock(&s_lock);
	if (dirty) rate_set_fixed(&w->rate, fixedMs, sys_is_new3ds());

	if (ensure_conn(w, err, sizeof err))
		ok = w->pbsWork ? poll_pbs(w, err, sizeof err, &pinBad, &authBad, &ms)
		                : poll_pve(w, err, sizeof err, &pinBad, &authBad, &ms);

	rate_result(&w->rate, ok, fresh ? 0.f : ms);
	u64 t1 = osGetTime();

	LightLock_Lock(&s_lock);
	if (ok) {
		if (w->pbsWork) {
			w->pbsWork->fetchedMs = t1;
			PbsSite *t = w->pbsPub;
			w->pbsPub = w->pbsWork;
			w->pbsWork = t;
		} else {
			w->work->fetchedMs = t1;
			PvCluster *t = w->pub;
			w->pub = w->work;
			w->work = t;
			ringset_update(&w->rings, w->pub);
		}
		w->gen++;
		w->haveData = true;
		w->lastOkMs = t1;
		w->online = WORKER_OK;
		w->authFailed = false;
		w->err[0] = 0;
	} else {
		w->halted = pinBad;
		w->authFailed = authBad;
		w->online = pinBad ? WORKER_OFF : (authBad ? WORKER_AUTH : WORKER_RETRYING);
		snprintf(w->err, sizeof w->err, "%s", err);
	}
	w->fails = w->rate.fails;
	int next = rate_next_ms(&w->rate);
	if (next < 0) next = w->rate.curMs;
	w->nextMs = next;
	LightLock_Unlock(&s_lock);

	if (!ok) return t1 + (u64)next;
	u64 a = t0 + (u64)next, b = t1 + MIN_GAP_MS;
	return a > b ? a : b;
}

static void run(void *arg)
{
	W *w = arg;
	u64 nextPoll = 0;
	for (;;) {
		Job job = { 0 };
		bool have = false;
		LightLock_Lock(&s_lock);
		bool quit = w->quit, paused = w->paused, halted = w->halted || w->authFailed;
		if (w->kick) { w->kick = false; nextPoll = 0; }
		if (!quit && !paused && w->jobCount) {
			job = w->jobs[w->jobHead];
			pv_wipe(&w->jobs[w->jobHead], sizeof w->jobs[0]);
			w->jobHead = (w->jobHead + 1) % JOBQ;
			w->jobCount--;
			have = true;
		}
		LightLock_Unlock(&s_lock);
		w->rate.paused = paused;

		if (quit) break;
		if (have) {
			run_job(w, &job);
			if (job.kind == JOB_ACTION) nextPoll = 0;
			pv_wipe(&job, sizeof job);
			continue;
		}

		if (paused || halted) { LightEvent_WaitTimeout(&s_ev, 1000000000LL); continue; }
		u64 now = osGetTime();
		if (now >= nextPoll) { nextPoll = poll_once(w); continue; }
		LightEvent_WaitTimeout(&s_ev, (s64)(nextPoll - now) * 1000000LL);
	}
	if (w->conn) drop_conn(w);
}



bool worker_start(const PvProfile *p)
{
	if (!p || s_w || s_thr) return false;
	if (!s_syncInit) {
		LightLock_Init(&s_lock);
		s_syncInit = true;
	}
	LightEvent_Init(&s_ev, RESET_ONESHOT);

	W *w = calloc(1, sizeof *w);
	if (!w) return false;
	w->work = calloc(1, sizeof *w->work);
	w->pub = calloc(1, sizeof *w->pub);
	if (p->pbs) {
		w->pbsWork = calloc(1, sizeof *w->pbsWork);
		w->pbsPub = calloc(1, sizeof *w->pbsPub);
	}
	if (!w->work || !w->pub || (p->pbs && (!w->pbsWork || !w->pbsPub)) ||
	    !profile_auth_header(p, w->auth, sizeof w->auth)) {
		release(w);
		return false;
	}
	w->prof = *p;
	ringset_init(&w->rings);
	rate_set_fixed(&w->rate, s_fixedMs, sys_is_new3ds());
	w->fixedMs = s_fixedMs;
	w->nextMs = rate_next_ms(&w->rate);
	w->online = WORKER_OFF;

	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	if (prio < 0x3F) prio++;
	s_thr = threadCreate(run, w, STACK_SIZE, prio, -2, false);
	if (!s_thr) {
		release(w);
		return false;
	}
	s_w = w;
	return true;
}

bool worker_stop_async(void)
{
	if (!s_thr) return true;
	LightLock_Lock(&s_lock);
	s_w->quit = true;
	LightLock_Unlock(&s_lock);
	LightEvent_Signal(&s_ev);

	if (!pv_wait_signalled(threadJoin(s_thr, 0))) return false;
	threadFree(s_thr);
	s_thr = NULL;
	release(s_w);
	s_w = NULL;
	return true;
}

void worker_stop(void)
{
	if (!s_thr) return;
	worker_stop_async();
	if (!s_thr) return;
	threadJoin(s_thr, U64_MAX);
	worker_stop_async();
}

bool worker_running(void)
{
	if (!s_w) return false;
	LightLock_Lock(&s_lock);
	bool q = s_w->quit;
	LightLock_Unlock(&s_lock);
	return !q;
}

bool worker_is_for(const PvProfile *p)
{
	if (!p || !worker_running()) return false;
	const PvProfile *q = &s_w->prof;
	return q->port == p->port && q->pbs == p->pbs && !strcmp(q->host, p->host) && !strcmp(q->tokenId, p->tokenId) &&
	       !strcmp(q->pin, p->pin) && !strcmp(q->secret, p->secret);
}

bool worker_submit(JobKind k, const char *method, const char *path, const char *form, int tag)
{
	if (!s_w || !method || !path) return false;
	Job j;
	memset(&j, 0, sizeof j);
	if (strlen(method) >= sizeof j.method || strlen(path) >= sizeof j.path) return false;
	if (form && strlen(form) >= sizeof j.form) return false;
	j.kind = k;
	j.tag = tag;
	snprintf(j.method, sizeof j.method, "%s", method);
	snprintf(j.path, sizeof j.path, "%s", path);
	if (form) {
		snprintf(j.form, sizeof j.form, "%s", form);
		j.hasForm = true;
	}
	bool ok = false;
	LightLock_Lock(&s_lock);
	if (!s_w->quit && s_w->jobCount < JOBQ) {
		s_w->jobs[(s_w->jobHead + s_w->jobCount) % JOBQ] = j;
		s_w->jobCount++;
		ok = true;
	}
	LightLock_Unlock(&s_lock);
	pv_wipe(&j, sizeof j);
	if (ok) LightEvent_Signal(&s_ev);
	return ok;
}

bool worker_take_result(WorkerResult *out)
{
	if (!out || !s_w) return false;
	bool ok = false;
	LightLock_Lock(&s_lock);
	if (s_w->resCount) {
		WorkerResult *r = &s_w->res[s_w->resHead];
		*out = *r;
		r->body = NULL;
		r->len = 0;
		s_w->resHead = (s_w->resHead + 1) % RESQ;
		s_w->resCount--;
		ok = true;
	}
	LightLock_Unlock(&s_lock);
	return ok;
}

void worker_result_free(WorkerResult *r)
{
	if (!r) return;
	free(r->body);
	r->body = NULL;
	r->len = 0;
}

static uint64_t age_locked(const W *w)
{
	if (!w->haveData) return WORKER_AGE_NEVER;
	u64 now = osGetTime();
	return now > w->lastOkMs ? now - w->lastOkMs : 0;
}

void worker_snapshot(PvCluster *out, Ring cpu[], Ring mem[], int *online, uint64_t *ageMs)
{
	if (!s_w) {
		if (out) { out->nNodes = out->nGuests = out->nStores = 0; out->fetchedMs = 0; }
		if (online) *online = WORKER_OFF;
		if (ageMs) *ageMs = WORKER_AGE_NEVER;
		return;
	}
	LightLock_Lock(&s_lock);
	const PvCluster *c = s_w->pub;
	if (out) copy_cluster(out, c);
	int n = s_w->rings.n;
	for (int i = 0; i < n; i++) {
		int k = ringset_slot(&s_w->rings, i);
		if (cpu) { if (k >= 0) cpu[i] = s_w->rings.cpu[k]; else ring_reset(&cpu[i]); }
		if (mem) { if (k >= 0) mem[i] = s_w->rings.mem[k]; else ring_reset(&mem[i]); }
	}
	if (online) *online = s_w->online;
	if (ageMs) *ageMs = age_locked(s_w);
	LightLock_Unlock(&s_lock);
}

void worker_pbs_snapshot(PbsSite *out, int *online, uint64_t *ageMs)
{
	if (out) { out->nStores = out->nTasks = 0; out->fetchedMs = 0; }
	if (online) *online = WORKER_OFF;
	if (ageMs) *ageMs = WORKER_AGE_NEVER;
	if (!s_w) return;
	LightLock_Lock(&s_lock);
	if (out && s_w->pbsPub) *out = *s_w->pbsPub;
	if (online) *online = s_w->online;
	if (ageMs) *ageMs = age_locked(s_w);
	LightLock_Unlock(&s_lock);
}

uint32_t worker_generation(void)
{
	if (!s_w) return 0;
	LightLock_Lock(&s_lock);
	u32 g = s_w->gen;
	LightLock_Unlock(&s_lock);
	return g;
}

void worker_status(WorkerStatus *st)
{
	if (!st) return;
	memset(st, 0, sizeof *st);
	st->ageMs = WORKER_AGE_NEVER;
	if (!s_w) return;
	LightLock_Lock(&s_lock);
	st->online = s_w->online;
	st->nGuests = s_w->pub->nGuests;
	st->nNodes = s_w->pub->nNodes;
	st->pbs = s_w->pbsPub != NULL;
	st->nStores = s_w->pbsPub ? s_w->pbsPub->nStores : 0;
	st->ageMs = age_locked(s_w);
	st->nextMs = s_w->nextMs;
	st->fails = s_w->fails;
	st->halted = s_w->halted;
	st->authFailed = s_w->authFailed;
	st->paused = s_w->paused;
	snprintf(st->err, sizeof st->err, "%s", s_w->err);
	LightLock_Unlock(&s_lock);
}

void worker_pause(bool on)
{
	if (!s_w) return;
	LightLock_Lock(&s_lock);
	s_w->paused = on;
	if (!on) s_w->kick = true;
	LightLock_Unlock(&s_lock);
	LightEvent_Signal(&s_ev);
}

void worker_set_refresh(int sec)
{
	s_fixedMs = sec > 0 ? sec * 1000 : 0;
	if (!s_w) return;
	LightLock_Lock(&s_lock);
	s_w->fixedMs = s_fixedMs;
	s_w->rateDirty = true;
	LightLock_Unlock(&s_lock);
}

void worker_refresh_now(void)
{
	if (!s_w) return;
	LightLock_Lock(&s_lock);
	s_w->kick = true;
	if (s_w->authFailed) { s_w->authFailed = false; s_w->online = WORKER_RETRYING; }
	LightLock_Unlock(&s_lock);
	LightEvent_Signal(&s_ev);
}

void worker_retry(void)
{
	if (!s_w) return;
	LightLock_Lock(&s_lock);
	bool was = s_w->authFailed;
	if (was) {
		s_w->authFailed = false;
		s_w->online = WORKER_RETRYING;
		s_w->kick = true;
	}
	LightLock_Unlock(&s_lock);
	if (was) LightEvent_Signal(&s_ev);
}
