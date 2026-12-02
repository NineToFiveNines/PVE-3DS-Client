// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "json_safe.h"
#include "pbs_model.h"

#include <jansson.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pve_paths.h"



static void copy_utf8(char *dst, size_t n, const char *src)
{
	if (!src) src = "";
	size_t l = strlen(src);
	if (l >= n) {
		l = n - 1;
		while (l > 0 && ((unsigned char)src[l] & 0xC0) == 0x80) l--;
	}
	memcpy(dst, src, l);
	dst[l] = 0;
	for (char *c = dst; *c; c++)
		if ((unsigned char)*c < 0x20 || *c == 0x7f) *c = ' ';
}

static void set_err(PvError *e, const char *text)
{
	if (!e) return;
	e->http = 0;
	snprintf(e->code, sizeof e->code, "server");
	copy_utf8(e->text, sizeof e->text, text);
}

static const char *jstr(const json_t *o, const char *k)
{
	const json_t *v = json_object_get(o, k);
	return json_is_string(v) ? json_string_value(v) : "";
}

static uint64_t ju64(const json_t *o, const char *k)
{
	const json_t *v = json_object_get(o, k);
	double d = json_is_number(v) ? json_number_value(v) : 0.0;
	return !(d > 0.0) ? 0 : (d >= 1.8e19 ? UINT64_MAX : (uint64_t)d);
}

static uint32_t ju32(const json_t *o, const char *k)
{
	uint64_t v = ju64(o, k);
	return v > UINT32_MAX ? UINT32_MAX : (uint32_t)v;
}


static json_t *load_data(const char *json, size_t len, bool array, json_t **root, PvError *err)
{
	*root = NULL;
	if (!json || !len) { set_err(err, "empty answer"); return NULL; }
	json_t *r = pv_json_loadb(json, len, NULL);
	if (!r) { set_err(err, "invalid JSON"); return NULL; }
	json_t *d = json_is_object(r) ? json_object_get(r, "data") : NULL;
	if (array ? !json_is_array(d) : !json_is_object(d)) {
		json_decref(r);
		set_err(err, "unexpected answer");
		return NULL;
	}
	*root = r;
	return d;
}

bool pbs_store_ok(const char *s)
{
	if (!s || !s[0]) return false;
	size_t n = strlen(s);
	if (n > 32) return false;
	for (size_t i = 0; i < n; i++) {
		char c = s[i];
		bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
		if (!alnum && (i == 0 || (c != '.' && c != '-'))) return false;
	}
	return true;
}



static void gc_from(const json_t *o, PbsGc *g)
{
	memset(g, 0, sizeof *g);
	if (!json_is_object(o)) return;
	g->known = true;
	const char *u = jstr(o, "last-run-upid");
	if (!u[0]) u = jstr(o, "upid");
	if (pbs_upid_parse(u, NULL)) snprintf(g->upid, sizeof g->upid, "%s", u);
	copy_utf8(g->lastState, sizeof g->lastState, jstr(o, "last-run-state"));
	copy_utf8(g->schedule, sizeof g->schedule, jstr(o, "schedule"));
	g->lastEnd = ju32(o, "last-run-endtime");
	g->nextRun = ju32(o, "next-run");
	g->removedBytes = ju64(o, "removed-bytes");
	g->pendingBytes = ju64(o, "pending-bytes");
	g->diskBytes = ju64(o, "disk-bytes");
	g->indexBytes = ju64(o, "index-data-bytes");
	g->removedChunks = ju32(o, "removed-chunks");
	g->diskChunks = ju32(o, "disk-chunks");
	g->indexFiles = ju32(o, "index-file-count");
}

bool pbs_parse_gc(const char *json, size_t len, PbsGc *out, PvError *err)
{
	if (!out) return false;
	memset(out, 0, sizeof *out);
	json_t *root;
	json_t *d = load_data(json, len, false, &root, err);
	if (!d) return false;
	gc_from(d, out);
	json_decref(root);
	return true;
}





static void history_from(const json_t *h, PbsStore *s)
{
	s->nHist = 0;
	if (!json_is_array(h)) return;
	size_t n = json_array_size(h);
	if (!n) return;
	size_t per = (n + PBS_HIST - 1) / PBS_HIST;
	float prev = -1.f;
	for (size_t b = 0; b * per < n && s->nHist < PBS_HIST; b++) {
		double sum = 0;
		int cnt = 0;
		for (size_t i = b * per; i < (b + 1) * per && i < n; i++) {
			const json_t *v = json_array_get(h, i);
			if (!json_is_number(v)) continue;
			double x = json_number_value(v);
			if (x < 0) x = 0;
			if (x > 1) x = 1;
			sum += x;
			cnt++;
		}
		if (cnt) prev = (float)(sum / cnt);
		if (prev < 0.f) continue;
		s->hist[s->nHist++] = prev;
	}
}

bool pbs_parse_usage(const char *json, size_t len, PbsSite *out, PvError *err)
{
	if (!out) return false;
	json_t *root;
	json_t *d = load_data(json, len, true, &root, err);
	if (!d) return false;
	out->nStores = 0;
	size_t i;
	json_t *it;
	json_array_foreach(d, i, it) {
		if (out->nStores >= PBS_MAX_STORES) break;
		if (!json_is_object(it) || !pbs_store_ok(jstr(it, "store"))) continue;
		PbsStore *s = &out->stores[out->nStores++];
		memset(s, 0, sizeof *s);
		snprintf(s->store, sizeof s->store, "%s", jstr(it, "store"));
		copy_utf8(s->mount, sizeof s->mount, jstr(it, "mount-status"));
		s->error = json_object_get(it, "error") != NULL && !json_is_null(json_object_get(it, "error"));
		s->total = ju64(it, "total");
		s->used = ju64(it, "used");
		s->avail = ju64(it, "avail");
		const json_t *fd = json_object_get(it, "estimated-full-date");
		s->fullDate = json_is_integer(fd) ? (int64_t)json_integer_value(fd) : 0;
		gc_from(json_object_get(it, "gc-status"), &s->gc);
		history_from(json_object_get(it, "history"), s);
	}
	json_decref(root);
	return true;
}

float pbs_store_frac(const PbsStore *s)
{
	if (!s || s->error || !s->total) return -1.f;
	double f = (double)s->used / (double)s->total;
	return f > 1.0 ? 1.f : (float)f;
}

void pbs_totals(const PbsSite *s, uint64_t *used, uint64_t *total, float *frac)
{
	uint64_t u = 0, t = 0;
	for (int i = 0; s && i < s->nStores; i++) {
		if (s->stores[i].error || !s->stores[i].total) continue;
		u += s->stores[i].used;
		t += s->stores[i].total;
	}
	if (used) *used = u;
	if (total) *total = t;
	if (frac) *frac = t ? (float)((double)u / (double)t) : -1.f;
}



int pbs_parse_datastores(const char *json, size_t len, PbsStoreCfg *out, int max, PvError *err)
{
	json_t *root;
	json_t *d = load_data(json, len, true, &root, err);
	if (!d) return -1;
	int n = 0;
	size_t i;
	json_t *it;
	json_array_foreach(d, i, it) {
		if (!out || n >= max) break;
		if (!json_is_object(it) || !pbs_store_ok(jstr(it, "store"))) continue;
		PbsStoreCfg *c = &out[n++];
		memset(c, 0, sizeof *c);
		snprintf(c->store, sizeof c->store, "%s", jstr(it, "store"));
		copy_utf8(c->comment, sizeof c->comment, jstr(it, "comment"));
		copy_utf8(c->maintenance, sizeof c->maintenance, jstr(it, "maintenance-mode"));
	}
	json_decref(root);
	return n;
}

void pbs_merge_cfg(PbsSite *s, const PbsStoreCfg *cfg, int n)
{
	if (!s || !cfg) return;
	for (int i = 0; i < s->nStores; i++)
		for (int k = 0; k < n; k++)
			if (!strcmp(s->stores[i].store, cfg[k].store)) {
				snprintf(s->stores[i].comment, sizeof s->stores[i].comment, "%s", cfg[k].comment);
				snprintf(s->stores[i].maintenance, sizeof s->stores[i].maintenance, "%s", cfg[k].maintenance);
			}
}



bool pbs_parse_tasks(const char *json, size_t len, PbsSite *out, PvError *err)
{
	if (!out) return false;
	json_t *root;
	json_t *d = load_data(json, len, true, &root, err);
	if (!d) return false;
	out->nTasks = 0;
	size_t i;
	json_t *it;
	json_array_foreach(d, i, it) {
		if (out->nTasks >= PBS_MAX_TASKS) break;
		if (!json_is_object(it)) continue;
		const char *u = jstr(it, "upid");
		PvUpid pu;
		if (!pbs_upid_parse(u, &pu)) continue;
		PbsTask t;
		memset(&t, 0, sizeof t);
		snprintf(t.upid, sizeof t.upid, "%s", u);
		const char *ty = jstr(it, "worker_type");
		copy_utf8(t.type, sizeof t.type, ty[0] ? ty : pu.type);
		const char *id = json_is_string(json_object_get(it, "worker_id")) ? jstr(it, "worker_id") : NULL;
		if (id) copy_utf8(t.id, sizeof t.id, id);
		else pbs_unescape(pu.id, t.id, sizeof t.id);
		copy_utf8(t.user, sizeof t.user, jstr(it, "user")[0] ? jstr(it, "user") : pu.user);
		copy_utf8(t.status, sizeof t.status, jstr(it, "status"));
		t.start = ju32(it, "starttime");
		if (!t.start) t.start = pu.start;
		t.end = ju32(it, "endtime");
		t.state = pv_task_state(t.status, json_object_get(it, "endtime") != NULL);

		int k = out->nTasks++;
		while (k > 0 && out->tasks[k - 1].start < t.start) { out->tasks[k] = out->tasks[k - 1]; k--; }
		out->tasks[k] = t;
	}
	json_decref(root);
	return true;
}

static bool kind_has(PbsTaskKind k, const char *type)
{
	static const char *const verify[] = { "verify", "verificationjob", "verify_group", "verify_snapshot", NULL };
	static const char *const gc[] = { "garbage_collection", NULL };
	static const char *const prune[] = { "prune", "prunejob", NULL };
	static const char *const backup[] = { "backup", NULL };
	const char *const *l = k == PBS_K_VERIFY ? verify : k == PBS_K_GC ? gc : k == PBS_K_PRUNE ? prune : backup;
	for (; *l; l++) if (!strcmp(*l, type)) return true;
	return false;
}

int pbs_last_task(const PbsSite *s, const char *store, PbsTaskKind k)
{
	if (!s || !store || !store[0]) return -1;
	size_t sl = strlen(store);
	for (int i = 0; i < s->nTasks; i++) {
		const PbsTask *t = &s->tasks[i];
		if (!kind_has(k, t->type)) continue;
		if (strncmp(t->id, store, sl) || (t->id[sl] != 0 && t->id[sl] != ':')) continue;
		return i;
	}
	return -1;
}

int pbs_failed_tasks(const PbsSite *s)
{
	int n = 0;
	for (int i = 0; s && i < s->nTasks; i++) n += s->tasks[i].state == PVT_ERROR;
	return n;
}



static bool group_type_ok(const char *t) { return !strcmp(t, "vm") || !strcmp(t, "ct") || !strcmp(t, "host"); }


static bool group_id_ok(const char *s)
{
	size_t n = strlen(s);
	if (n == 0 || n >= 64) return false;
	for (size_t i = 0; i < n; i++) {
		char c = s[i];
		bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
		if (!alnum && (i == 0 || (c != '.' && c != '-'))) return false;
	}
	return true;
}

static int group_cmp(const void *a, const void *b)
{
	const PbsGroup *x = a, *y = b;
	int c = strcmp(x->type, y->type);
	if (c) return c;

	char *ex, *ey;
	long nx = strtol(x->id, &ex, 10), ny = strtol(y->id, &ey, 10);
	if (!*ex && !*ey && nx != ny) return nx < ny ? -1 : 1;
	return strcmp(x->id, y->id);
}

int pbs_parse_groups(const char *json, size_t len, PbsGroup *out, int max, PvError *err)
{
	json_t *root;
	json_t *d = load_data(json, len, true, &root, err);
	if (!d) return -1;
	int n = 0;
	size_t i;
	json_t *it;
	json_array_foreach(d, i, it) {
		if (!out || n >= max) break;
		if (!json_is_object(it)) continue;
		const char *t = jstr(it, "backup-type"), *id = jstr(it, "backup-id");
		if (!group_type_ok(t) || !group_id_ok(id)) continue;
		PbsGroup *g = &out[n++];
		memset(g, 0, sizeof *g);
		snprintf(g->type, sizeof g->type, "%s", t);
		snprintf(g->id, sizeof g->id, "%s", id);
		copy_utf8(g->owner, sizeof g->owner, jstr(it, "owner"));
		copy_utf8(g->comment, sizeof g->comment, jstr(it, "comment"));
		g->count = (int)(ju32(it, "backup-count") > 1000000 ? 1000000 : ju32(it, "backup-count"));
		g->last = ju32(it, "last-backup");
	}
	if (n > 1) qsort(out, (size_t)n, sizeof out[0], group_cmp);
	json_decref(root);
	return n;
}

bool pbs_apply_snapshots(const char *json, size_t len, PbsGroup *g, int n, PvError *err)
{
	json_t *root;
	json_t *d = load_data(json, len, true, &root, err);
	if (!d) return false;
	uint32_t newest[PBS_MAX_GROUPS];
	int lim = n > PBS_MAX_GROUPS ? PBS_MAX_GROUPS : n;
	for (int k = 0; k < lim; k++) {
		newest[k] = 0;
		g[k].lastVerify = PBS_VERIFY_NONE;
		g[k].verifyOk = g[k].verifyFailed = g[k].verifyNone = 0;
		g[k].size = 0;
	}
	size_t i;
	json_t *it;
	json_array_foreach(d, i, it) {
		if (!json_is_object(it)) continue;
		const char *t = jstr(it, "backup-type"), *id = jstr(it, "backup-id");
		int k = -1;
		for (int j = 0; j < lim && k < 0; j++)
			if (!strcmp(g[j].type, t) && !strcmp(g[j].id, id)) k = j;
		if (k < 0) continue;
		const json_t *v = json_object_get(it, "verification");
		const char *st = json_is_object(v) ? jstr(v, "state") : "";
		PbsVerify pv = !strcmp(st, "ok") ? PBS_VERIFY_OK : st[0] ? PBS_VERIFY_FAILED : PBS_VERIFY_NONE;
		if (pv == PBS_VERIFY_OK) g[k].verifyOk++;
		else if (pv == PBS_VERIFY_FAILED) g[k].verifyFailed++;
		else g[k].verifyNone++;
		g[k].size += ju64(it, "size");
		uint32_t when = ju32(it, "backup-time");
		if (when >= newest[k]) { newest[k] = when; g[k].lastVerify = pv; }
		if (when > g[k].last) g[k].last = when;
	}
	for (int k = 0; k < lim; k++) {
		int seen = g[k].verifyOk + g[k].verifyFailed + g[k].verifyNone;
		if (seen > g[k].count) g[k].count = seen;
	}
	json_decref(root);
	return true;
}



static bool hexval(const char *s, size_t len, uint32_t *v)
{
	uint64_t x = 0;
	for (size_t i = 0; i < len; i++) {
		char c = s[i];
		int d = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
		if (d < 0) return false;
		x = x * 16u + (uint64_t)d;
	}
	*v = x > UINT32_MAX ? UINT32_MAX : (uint32_t)x;
	return true;
}

static bool node_name_ok(const char *s, size_t len)
{
	if (len == 0 || len > 31 || s[0] == '-' || s[len - 1] == '-') return false;
	for (size_t i = 0; i < len; i++) {
		char c = s[i];
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-')) return false;
	}
	return true;
}

bool pbs_upid_parse(const char *s, PvUpid *out)
{
	if (!s || strncmp(s, "UPID:", 5)) return false;
	size_t total = strlen(s);
	if (total >= PV_UPID_MAX) return false;
	for (size_t i = 0; i < total; i++)
		if ((unsigned char)s[i] <= 0x20 || (unsigned char)s[i] >= 0x7f || s[i] == '/') return false;
	const char *f[8];
	size_t fl[8];
	const char *p = s + 5;
	for (int k = 0; k < 8; k++) {
		const char *e = strchr(p, ':');
		if (!e) return false;
		f[k] = p;
		fl[k] = (size_t)(e - p);
		p = e + 1;
	}
	if (*p) return false;
	PvUpid u;
	memset(&u, 0, sizeof u);
	uint32_t taskId;
	if (!node_name_ok(f[0], fl[0])) return false;
	if (fl[1] != 8 || !hexval(f[1], 8, &u.pid)) return false;
	if ((fl[2] != 8 && fl[2] != 9) || !hexval(f[2], fl[2], &u.pstart)) return false;
	if (fl[3] != 8 || !hexval(f[3], 8, &taskId)) return false;
	if (fl[4] != 8 || !hexval(f[4], 8, &u.start)) return false;
	if (fl[5] == 0 || fl[5] >= sizeof u.type) return false;
	if (fl[6] >= sizeof u.id) return false;
	if (fl[7] == 0 || fl[7] >= sizeof u.user) return false;
	if (!out) return true;
	memcpy(u.node, f[0], fl[0]);
	memcpy(u.type, f[5], fl[5]);
	memcpy(u.id, f[6], fl[6]);
	memcpy(u.user, f[7], fl[7]);
	*out = u;
	return true;
}

void pbs_unescape(const char *in, char *out, size_t n)
{
	if (!out || n == 0) return;
	size_t o = 0;
	for (const char *c = in ? in : ""; *c && o + 1 < n;) {
		uint32_t v;
		if (c[0] == '\\' && c[1] == 'x' && c[2] && c[3] && hexval(c + 2, 2, &v) && v >= 0x20 && v < 0x7f) {
			out[o++] = (char)v;
			c += 4;
		} else {
			out[o++] = *c++;
		}
	}
	out[o] = 0;
}



bool pbs_path_store(char *out, size_t n, const char *store, const char *suffix)
{
	static const char *const ok[] = { "", "groups", "snapshots", "gc", "verify", "status", NULL };
	if (!out || n == 0 || !pbs_store_ok(store) || !suffix) return false;
	bool known = false;
	for (const char *const *s = ok; *s && !known; s++) known = !strcmp(*s, suffix);
	if (!known) return false;
	int w = snprintf(out, n, "/api2/json/admin/datastore/%s%s%s", store, suffix[0] ? "/" : "", suffix);
	return w > 0 && (size_t)w < n;
}

bool pbs_path_task(char *out, size_t n, const char *upid, const char *suffix, const char *query)
{
	if (!out || n == 0 || !pbs_upid_parse(upid, NULL)) return false;
	if (!suffix || (strcmp(suffix, "status") && strcmp(suffix, "log"))) return false;
	if (query && (query[0] != '?' || strpbrk(query, " /#\\"))) return false;
	char enc[PV_UPID_MAX * 3];
	if (!pv_url_enc(upid, enc, sizeof enc)) return false;
	int w = snprintf(out, n, "/api2/json/nodes/localhost/tasks/%s/%s%s", enc, suffix, query ? query : "");
	return w > 0 && (size_t)w < n;
}
