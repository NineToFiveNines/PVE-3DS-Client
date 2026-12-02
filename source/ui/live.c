// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "live.h"
#include <stdio.h>
#include <string.h>
#include "i18n.h"
#include "pve_detail.h"
#include "pve_paths.h"
#include "pve_view.h"
#include "render.h"
#include "servers.h"
#include "widgets.h"



typedef struct { char host[64]; int port; char tokenId[96]; } Key;

static Key       s_key;
static bool      s_keySet;
static int       s_idx = -1;

static PvCluster s_c;
static PbsSite   s_pbs;
static bool      s_isPbs;
static Ring      s_gcpu[PV_MAX_GUESTS], s_gmem[PV_MAX_GUESTS];
static uint32_t  s_workerGen, s_gen;
static bool      s_have;
static LiveTotals s_tot = { -1.f, -1.f, -1.f, 0, 0, 0, 0, 0, 0, 0, 0 };
static Ring      s_clusterCpu;

typedef struct { char name[32]; Ring cpu, mem; bool used; } NodeHist;
static NodeHist  s_nh[PV_MAX_NODES];
static short     s_nodeSlot[PV_MAX_NODES];

static int       s_focus;
static uint64_t  s_fPrev[LIVE_RATES], s_fPrevMs;
static bool      s_fPrevOk;
static Ring      s_fRing[LIVE_RATES];

#define PENDING 16
typedef struct { int seq; LiveCb cb; bool keep; } Pending;
static Pending   s_pend[PENDING];
static int       s_seq;

static bool      s_timeKnown, s_timeAsked;
static uint32_t  s_srvNow;
static int       s_tz;
static u64       s_srvAt;

typedef struct { bool used; Key k; LiveSeen v; u64 okAt; } Seen;
static Seen      s_seen[PV_MAX_PROFILES];

static const Ring s_empty;
static LiveState  s_state;
static uint32_t   s_epoch;



static void key_of(const PvProfile *p, Key *k)
{
	memset(k, 0, sizeof *k);
	snprintf(k->host, sizeof k->host, "%s", p->host);
	k->port = p->port;
	snprintf(k->tokenId, sizeof k->tokenId, "%s", p->tokenId);
}

static bool key_eq(const Key *a, const Key *b)
{
	return a->port == b->port && !strcmp(a->host, b->host) && !strcmp(a->tokenId, b->tokenId);
}

static void reset_model(void)
{
	w_spark_invalidate();
	s_have = false;
	s_gen = 0;
	s_c.nNodes = s_c.nGuests = s_c.nStores = 0;
	s_c.fetchedMs = 0;
	s_pbs.nStores = s_pbs.nTasks = 0;
	s_pbs.fetchedMs = 0;
	ring_reset(&s_clusterCpu);
	for (int i = 0; i < PV_MAX_NODES; i++) { s_nh[i].used = false; ring_reset(&s_nh[i].cpu); ring_reset(&s_nh[i].mem); }
	for (int i = 0; i < LIVE_RATES; i++) ring_reset(&s_fRing[i]);
	s_fPrevOk = false;
	memset(s_pend, 0, sizeof s_pend);
	s_timeKnown = s_timeAsked = false;
	LiveTotals none = { -1.f, -1.f, -1.f, 0, 0, 0, 0, 0, 0, 0, 0 };
	s_tot = none;
}

static void resolve_profile(void)
{
	int n = servers_count(), found = -1;
	if (s_keySet)
		for (int i = 0; i < n && found < 0; i++) {
			Key k;
			key_of(servers_get(i), &k);
			if (key_eq(&k, &s_key)) found = i;
		}
	if (found < 0 && n > 0) {
		found = 0;
		key_of(servers_get(0), &s_key);
		s_keySet = true;
		s_epoch++;
		reset_model();
	}
	if (n == 0 && s_idx >= 0) reset_model();
	s_idx = found;
}

static void totals(void)
{
	LiveTotals t = { -1.f, -1.f, -1.f, 0, 0, 0, 0, 0, 0, 0, 0 };
	double cpuW = 0, cpuN = 0;
	for (int i = 0; i < s_c.nNodes; i++) {
		const PvNode *n = &s_c.nodes[i];
		t.nodes++;
		if (!n->online) continue;
		t.nodesOnline++;
		int c = n->maxcpu > 0 ? n->maxcpu : 1;
		cpuW += (double)n->cpu * c;
		cpuN += c;
		t.memUsed += n->mem;
		t.memTotal += n->maxmem;
	}
	short ix[PV_MAX_STORES];
	int ns = pv_store_index_unique(&s_c, ix, PV_MAX_STORES);
	for (int i = 0; i < ns; i++) {
		const PvStore *s = &s_c.stores[ix[i]];
		if (!s->active || !s->total) continue;
		t.diskUsed += s->used;
		t.diskTotal += s->total;
	}
	if (cpuN > 0) t.cpu = (float)(cpuW / cpuN);
	if (t.memTotal) t.mem = (float)((double)t.memUsed / (double)t.memTotal);
	if (t.diskTotal) t.disk = (float)((double)t.diskUsed / (double)t.diskTotal);
	pv_guest_counts(&s_c, NULL, &t.guests, &t.running);
	s_tot = t;
}

static void node_history(void)
{
	bool keep[PV_MAX_NODES] = { false };
	for (int i = 0; i < s_c.nNodes; i++) {
		int k = -1;
		for (int j = 0; j < PV_MAX_NODES && k < 0; j++)
			if (s_nh[j].used && !strcmp(s_nh[j].name, s_c.nodes[i].node)) k = j;
		for (int j = 0; j < PV_MAX_NODES && k < 0; j++)
			if (!s_nh[j].used) {
				k = j;
				s_nh[j].used = true;
				snprintf(s_nh[j].name, sizeof s_nh[j].name, "%s", s_c.nodes[i].node);
				ring_reset(&s_nh[j].cpu);
				ring_reset(&s_nh[j].mem);
			}
		s_nodeSlot[i] = (short)k;
		if (k < 0) continue;
		keep[k] = true;
		const PvNode *n = &s_c.nodes[i];
		ring_push(&s_nh[k].cpu, n->online ? n->cpu : 0.f);
		ring_push(&s_nh[k].mem, n->online && n->maxmem ? (float)((double)n->mem / (double)n->maxmem) : 0.f);
	}
	for (int j = 0; j < PV_MAX_NODES; j++) if (!keep[j]) s_nh[j].used = false;
}

static void focus_sample(void)
{
	int i = s_focus ? live_find_guest(s_focus) : -1;
	if (i < 0) { s_fPrevOk = false; return; }
	const PvGuest *g = &s_c.guests[i];
	uint64_t cur[LIVE_RATES] = { g->netin, g->netout, g->diskread, g->diskwrite };
	if (s_fPrevOk && s_c.fetchedMs > s_fPrevMs) {
		uint64_t dt = s_c.fetchedMs - s_fPrevMs;
		for (int k = 0; k < LIVE_RATES; k++) ring_push(&s_fRing[k], (float)pv_counter_rate(s_fPrev[k], cur[k], dt));
	}
	memcpy(s_fPrev, cur, sizeof cur);
	s_fPrevMs = s_c.fetchedMs;
	s_fPrevOk = true;
}

static Seen *seen_slot(const Key *k, bool create)
{
	for (int i = 0; i < PV_MAX_PROFILES; i++)
		if (s_seen[i].used && key_eq(&s_seen[i].k, k)) return &s_seen[i];
	if (!create) return NULL;
	int best = 0;
	for (int i = 0; i < PV_MAX_PROFILES; i++) {
		if (!s_seen[i].used) { best = i; break; }
		if (s_seen[i].okAt < s_seen[best].okAt) best = i;
	}
	memset(&s_seen[best], 0, sizeof s_seen[best]);
	s_seen[best].used = true;
	s_seen[best].k = *k;
	return &s_seen[best];
}

static void time_cb(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)seq;
	(void)err;
	uint32_t now;
	int tz;
	if (status == 200 && pv_parse_node_time(body, len, &now, &tz, NULL)) {
		s_srvNow = now;
		s_tz = tz;
		s_srvAt = osGetTime();
		s_timeKnown = true;
	}
}

static void ask_time(void)
{
	if (s_timeAsked || !s_have) return;
	if (s_isPbs) {
		if (live_get(JOB_FETCH, "/api2/json/nodes/localhost/time", time_cb)) s_timeAsked = true;
		return;
	}
	for (int i = 0; i < s_c.nNodes; i++) {
		if (!s_c.nodes[i].online || !pv_safe_id(s_c.nodes[i].node, 31)) continue;
		char path[96];
		snprintf(path, sizeof path, "/api2/json/nodes/%s/time", s_c.nodes[i].node);
		if (live_get(JOB_FETCH, path, time_cb)) s_timeAsked = true;
		return;
	}
}

static void drain_results(void)
{
	WorkerResult r;
	while (worker_take_result(&r)) {
		LiveCb cb = NULL;
		for (int i = 0; i < PENDING; i++)
			if (s_pend[i].seq && s_pend[i].seq == r.tag) { cb = s_pend[i].cb; s_pend[i].seq = 0; break; }
		if (cb) cb(r.tag, r.status, r.err, r.body ? r.body : "", r.len);
		worker_result_free(&r);
	}
}



static void compute_state(LiveState *s);
static void live_tick_model(void);

void live_tick(void)
{
	live_tick_model();
	compute_state(&s_state);
}

static void live_tick_model(void)
{
	resolve_profile();
	drain_results();
	const PvProfile *p = live_profile();
	s_isPbs = p && p->pbs;
	if (!p || !worker_is_for(p)) {
		if (s_have || s_workerGen) { reset_model(); s_workerGen = 0; }
		return;
	}
	uint32_t g = worker_generation();
	if (g < s_workerGen) reset_model();
	if (g != s_workerGen && g && s_isPbs) {
		worker_pbs_snapshot(&s_pbs, NULL, NULL);
		s_have = true;
		s_gen++;
		Key k;
		key_of(p, &k);
		Seen *s = seen_slot(&k, true);
		s->v.known = true;
		s->v.pbs = true;
		s->v.stores = s_pbs.nStores;
		s->v.failed = pbs_failed_tasks(&s_pbs);
		pbs_totals(&s_pbs, &s->v.used, &s->v.total, &s->v.usage);
		s->v.cpu = s->v.mem = -1.f;
		s->okAt = osGetTime();
	} else if (g != s_workerGen && g) {
		worker_snapshot(&s_c, s_gcpu, s_gmem, NULL, NULL);
		w_spark_invalidate();
		s_have = true;
		s_gen++;
		totals();
		ring_push(&s_clusterCpu, s_tot.cpu < 0.f ? 0.f : s_tot.cpu);
		node_history();
		focus_sample();
		Key k;
		key_of(p, &k);
		Seen *s = seen_slot(&k, true);
		s->v.known = true;
		s->v.nodes = s_tot.nodes;
		s->v.nodesOnline = s_tot.nodesOnline;
		s->v.guests = s_tot.guests;
		s->v.running = s_tot.running;
		s->v.cpu = s_tot.cpu;
		s->v.mem = s_tot.mem;
		s->okAt = osGetTime();
	}
	s_workerGen = g;
	ask_time();
}



const PvProfile *live_profile(void) { return s_idx >= 0 ? servers_get(s_idx) : NULL; }
int live_profile_index(void) { return s_idx; }

void live_select(int i)
{
	const PvProfile *p = servers_get(i);
	if (!p) return;
	Key k;
	key_of(p, &k);
	if (s_keySet && key_eq(&k, &s_key)) return;
	s_key = k;
	s_keySet = true;
	s_idx = i;
	s_epoch++;
	reset_model();
	s_workerGen = 0;
}

bool live_have(void) { return s_have; }
bool live_is_pbs(void) { return s_isPbs; }
const PbsSite *live_pbs(void) { return &s_pbs; }
const PvCluster *live_cluster(void) { return &s_c; }
uint32_t live_gen(void) { return s_gen; }
const Ring *live_guest_cpu(int i) { return i >= 0 && i < s_c.nGuests ? &s_gcpu[i] : &s_empty; }
const Ring *live_guest_mem(int i) { return i >= 0 && i < s_c.nGuests ? &s_gmem[i] : &s_empty; }
const Ring *live_cluster_cpu(void) { return &s_clusterCpu; }
const LiveTotals *live_totals(void) { return &s_tot; }

const Ring *live_node_cpu(int i)
{
	if (i < 0 || i >= s_c.nNodes || s_nodeSlot[i] < 0) return &s_empty;
	return &s_nh[s_nodeSlot[i]].cpu;
}

const Ring *live_node_mem(int i)
{
	if (i < 0 || i >= s_c.nNodes || s_nodeSlot[i] < 0) return &s_empty;
	return &s_nh[s_nodeSlot[i]].mem;
}

int live_find_guest(int vmid)
{
	for (int i = 0; i < s_c.nGuests; i++) if (s_c.guests[i].vmid == vmid) return i;
	return -1;
}

int live_find_node(const char *name)
{
	if (!name) return -1;
	for (int i = 0; i < s_c.nNodes; i++) if (!strcmp(s_c.nodes[i].node, name)) return i;
	return -1;
}

uint32_t live_epoch(void) { return s_epoch; }

void live_state(LiveState *s) { *s = s_state; }

static void compute_state(LiveState *s)
{
	memset(s, 0, sizeof *s);
	s->ageMs = WORKER_AGE_NEVER;
	const PvProfile *p = live_profile();
	if (!p || !worker_is_for(p)) return;
	WorkerStatus st;
	worker_status(&st);
	s->running = true;
	s->online = st.authFailed ? WORKER_AUTH : st.online;
	s->halted = st.halted;
	s->auth = st.authFailed;
	s->ageMs = s_have ? st.ageMs : WORKER_AGE_NEVER;
	s->periodMs = st.nextMs;
	s->loading = !s_have && !st.halted && !st.authFailed && s->online != WORKER_RETRYING;
	if (s->ageMs != WORKER_AGE_NEVER)
		s->stale = s->online != WORKER_OK ? s->ageMs > 4000u : pv_is_stale(s->ageMs, st.nextMs);
}

void live_chip(const char **label, u32 *dot)
{
	LiveState s;
	live_state(&s);
	const PvProfile *p = live_profile();
	if (!s.running) { *label = T(p && !p->secret[0] ? "srv.token_needed" : "st.connecting"); *dot = p && !p->secret[0] ? COL_WARN : COL_MUT; }
	else if (s.halted) { *label = T("st.key_changed"); *dot = COL_WARN; }
	else if (s.auth) { *label = T("st.auth"); *dot = COL_DOWN; }
	else if (s.online == WORKER_OK) { *label = T(s.stale ? "st.stale" : "st.online"); *dot = s.stale ? COL_WARN : COL_OK; }
	else if (s.online == WORKER_RETRYING) { *label = T("st.retrying"); *dot = COL_WARN; }
	else { *label = T("st.connecting"); *dot = COL_MUT; }
}

bool live_age_text(char *out, size_t n)
{
	LiveState s;
	live_state(&s);
	unsigned v = 0;
	switch (pv_age_split(s.ageMs, &v)) {
	case PV_AGE_NONE: snprintf(out, n, "%s", T("live.no_data")); return false;
	case PV_AGE_SEC:  snprintf(out, n, T("live.updated_s"), v); break;
	case PV_AGE_MIN:  snprintf(out, n, T("live.updated_min"), v); break;
	case PV_AGE_HOUR: snprintf(out, n, T("live.updated_h"), v); break;
	}
	return s.stale;
}

void live_ago(uint64_t ms, char *out, size_t n)
{
	unsigned v = 0;
	switch (pv_age_split(ms, &v)) {
	case PV_AGE_NONE: snprintf(out, n, "-"); break;
	case PV_AGE_SEC:  snprintf(out, n, T("live.ago_s"), v); break;
	case PV_AGE_MIN:  snprintf(out, n, T("live.ago_min"), v); break;
	case PV_AGE_HOUR: snprintf(out, n, T("live.ago_h"), v); break;
	}
}

float live_fade(void)
{
	LiveState s;
	live_state(&s);
	return s.stale ? 0.5f : 1.f;
}

void live_focus(int vmid)
{
	if (vmid == s_focus) return;
	s_focus = vmid;
	s_fPrevOk = false;
	w_spark_invalidate();
	for (int i = 0; i < LIVE_RATES; i++) ring_reset(&s_fRing[i]);
}

const Ring *live_focus_ring(int which) { return which >= 0 && which < LIVE_RATES ? &s_fRing[which] : &s_empty; }

int live_get(JobKind kind, const char *path, LiveCb cb) { return live_request(kind, "GET", path, NULL, cb); }

int live_request(JobKind kind, const char *method, const char *path, const char *form, LiveCb cb)
{
	if (!method || !path || !cb) return 0;
	int seq = ++s_seq;
	if (s_seq >= 0x3FFFFFFF) s_seq = 0;
	bool keep = kind == JOB_ACTION;
	int slot = -1;
	for (int i = 0; i < PENDING && slot < 0; i++) if (!s_pend[i].seq) slot = i;
	if (slot < 0 && !keep) {
		for (int i = 0; i < PENDING; i++)
			if (!s_pend[i].keep && (slot < 0 || s_pend[i].seq < s_pend[slot].seq)) slot = i;
	}
	if (slot < 0) return 0;
	if (!worker_submit(kind, method, path, form, seq)) return 0;
	s_pend[slot].seq = seq;
	s_pend[slot].cb = cb;
	s_pend[slot].keep = keep;
	return seq;
}

bool live_server_time(uint32_t *nowSrv, int *tz)
{
	if (!s_timeKnown) return false;
	if (nowSrv) *nowSrv = s_srvNow + (uint32_t)((osGetTime() - s_srvAt) / 1000u);
	if (tz) *tz = s_tz;
	return true;
}

void live_seen(const PvProfile *p, LiveSeen *out)
{
	memset(out, 0, sizeof *out);
	out->cpu = out->mem = out->usage = -1.f;
	if (!p) return;
	out->pbs = p->pbs;
	Key k;
	key_of(p, &k);
	const Seen *s = seen_slot(&k, false);
	if (s && s->v.pbs == p->pbs) {
		*out = s->v;
		u64 now = osGetTime();
		out->seenAgoMs = now > s->okAt ? now - s->okAt : 0;
	}
	if (s_keySet && key_eq(&k, &s_key) && worker_is_for(p)) {
		LiveState st;
		live_state(&st);
		out->live = true;
		out->online = st.online;
		if (st.ageMs != WORKER_AGE_NEVER) out->seenAgoMs = st.ageMs;
	}
}
