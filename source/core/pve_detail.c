// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "json_safe.h"
#include "pve_detail.h"

#include <jansson.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>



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
}

static void trim_end(char *s)
{
	size_t l = strlen(s);
	while (l > 0 && (s[l - 1] == '\n' || s[l - 1] == '\r' || s[l - 1] == ' ')) s[--l] = 0;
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


static double jnum(const json_t *o, const char *k)
{
	const json_t *v = json_object_get(o, k);
	if (json_is_number(v)) return json_number_value(v);
	if (json_is_boolean(v)) return json_is_true(v) ? 1.0 : 0.0;
	if (json_is_string(v)) {
		char *end;
		double d = strtod(json_string_value(v), &end);
		if (end != json_string_value(v) && isfinite(d)) return d;
	}
	return 0.0;
}

static bool jhas(const json_t *o, const char *k) { return json_object_get(o, k) != NULL; }

static uint64_t ju64(const json_t *o, const char *k)
{
	double d = jnum(o, k);
	return !(d > 0.0) ? 0 : (d >= 1.8e19 ? UINT64_MAX : (uint64_t)d);
}

static uint32_t ju32(const json_t *o, const char *k)
{
	double d = jnum(o, k);
	return !(d > 0.0) ? 0 : (d >= 4294967295.0 ? UINT32_MAX : (uint32_t)d);
}

static float clamp01(double d) { return !(d > 0.0) ? 0.f : (d > 1.0 ? 1.f : (float)d); }
static float nonneg(double d) { return !(d > 0.0) ? 0.f : (d > 1e15 ? 1e15f : (float)d); }


static json_t *load_data(const char *json, size_t len, bool wantArray, json_t **root, PvError *err)
{
	*root = NULL;
	if (!json || !len) { set_err(err, "empty answer"); return NULL; }
	*root = pv_json_loadb(json, len, NULL);
	if (!*root) { set_err(err, "invalid JSON"); return NULL; }
	json_t *d = json_is_object(*root) ? json_object_get(*root, "data") : NULL;
	if (wantArray ? !json_is_array(d) : !json_is_object(d)) {
		json_decref(*root);
		*root = NULL;
		set_err(err, "unexpected answer");
		return NULL;
	}
	return d;
}



typedef struct { uint32_t t; const json_t *o; } RrdPt;

static int cmp_rrd(const void *a, const void *b)
{
	uint32_t x = ((const RrdPt *)a)->t, y = ((const RrdPt *)b)->t;
	return x < y ? -1 : x > y;
}

bool pv_parse_rrd(const char *json, size_t len, PvRrd *out, PvError *err)
{
	if (!out) return false;
	memset(out, 0, sizeof *out);
	json_t *root;
	json_t *d = load_data(json, len, true, &root, err);
	if (!d) return false;

	enum { CAP = 512 };
	static RrdPt pts[CAP];
	int np = 0;
	size_t i;
	json_t *it;
	json_array_foreach(d, i, it) {
		if (!json_is_object(it) || !jhas(it, "time") || np >= CAP) continue;
		pts[np].t = ju32(it, "time");
		pts[np].o = it;
		np++;
	}
	qsort(pts, (size_t)np, sizeof pts[0], cmp_rrd);
	int from = np > PV_RRD_MAX ? np - PV_RRD_MAX : 0;
	for (int k = from; k < np; k++) {
		const json_t *o = pts[k].o;
		int j = out->n++;
		bool hasCpu = jhas(o, "cpu"), hasMem = jhas(o, "mem") || jhas(o, "memused");
		out->cpu[j] = clamp01(jnum(o, "cpu"));
		double maxmem = jhas(o, "maxmem") ? jnum(o, "maxmem") : jnum(o, "memtotal");
		double mem = jhas(o, "mem") ? jnum(o, "mem") : jnum(o, "memused");
		out->mem[j] = maxmem > 0.0 ? clamp01(mem / maxmem) : 0.f;
		out->netin[j] = nonneg(jnum(o, "netin"));
		out->netout[j] = nonneg(jnum(o, "netout"));
		out->diskread[j] = nonneg(jnum(o, "diskread"));
		out->diskwrite[j] = nonneg(jnum(o, "diskwrite"));
		if (hasCpu || hasMem) out->hasData = true;
	}
	if (out->n) {
		out->tFirst = pts[from].t;
		out->tLast = pts[np - 1].t;
	}
	json_decref(root);
	return true;
}




static int key_index(const char *key, const char *prefix)
{
	size_t l = strlen(prefix);
	if (strncmp(key, prefix, l) || !key[l]) return -1;
	int v = 0;
	for (const char *p = key + l; *p; p++) {
		if (*p < '0' || *p > '9' || v > 999) return -1;
		v = v * 10 + (*p - '0');
	}
	return v;
}

static void add_item(PvConfig *c, PvCfgKind k, const char *key, const char *val)
{
	if (c->n >= PV_CFG_MAX) return;
	PvCfgItem *it = &c->item[c->n++];
	it->kind = k;
	copy_utf8(it->key, sizeof it->key, key);
	copy_utf8(it->val, sizeof it->val, val);
}

static void add_num(PvConfig *c, PvCfgKind k, const char *key, double v)
{
	char b[32];
	snprintf(b, sizeof b, "%.0f", v);
	add_item(c, k, key, b);
}


static void val_text(const json_t *v, char *b, size_t n)
{
	if (json_is_string(v)) copy_utf8(b, n, json_string_value(v));
	else if (json_is_integer(v)) snprintf(b, n, "%lld", (long long)json_integer_value(v));
	else if (json_is_real(v)) snprintf(b, n, "%g", json_real_value(v));
	else if (json_is_boolean(v)) snprintf(b, n, "%d", json_is_true(v) ? 1 : 0);
	else b[0] = 0;
}


static void add_indexed(PvConfig *c, const json_t *d, const char *prefix, PvCfgKind k, bool skipCdrom)
{
	for (int want = 0; want < 32 && c->n < PV_CFG_MAX; want++) {
		const char *key;
		json_t *v;
		json_object_foreach((json_t *)d, key, v) {
			if (key_index(key, prefix) != want) continue;
			char b[96];
			val_text(v, b, sizeof b);
			if (skipCdrom && strstr(b, "media=cdrom")) continue;
			add_item(c, k, key, b);
		}
	}
}

bool pv_parse_config(const char *json, size_t len, PvConfig *out, PvError *err)
{
	if (!out) return false;
	memset(out, 0, sizeof *out);
	json_t *root;
	json_t *d = load_data(json, len, false, &root, err);
	if (!d) return false;
	char b[96];

	const char *name = *jstr(d, "name") ? jstr(d, "name") : jstr(d, "hostname");
	if (*name) add_item(out, PVC_NAME, *jstr(d, "name") ? "name" : "hostname", name);
	if (*jstr(d, "ostype")) add_item(out, PVC_OS, "ostype", jstr(d, "ostype"));
	out->cores = (int)jnum(d, "cores");
	out->sockets = (int)jnum(d, "sockets");
	if (jhas(d, "cores")) add_num(out, PVC_CORES, "cores", out->cores);
	if (jhas(d, "sockets")) add_num(out, PVC_SOCKETS, "sockets", out->sockets);
	out->memMiB = ju64(d, "memory");
	out->swapMiB = ju64(d, "swap");
	if (jhas(d, "memory")) add_num(out, PVC_MEMORY, "memory", (double)out->memMiB);
	if (jhas(d, "swap")) add_num(out, PVC_SWAP, "swap", (double)out->swapMiB);

	if (*jstr(d, "rootfs")) add_item(out, PVC_DISK, "rootfs", jstr(d, "rootfs"));
	static const char *const disks[] = { "mp", "scsi", "virtio", "sata", "ide", "efidisk", "tpmstate" };
	for (size_t k = 0; k < sizeof disks / sizeof disks[0]; k++) add_indexed(out, d, disks[k], PVC_DISK, true);
	add_indexed(out, d, "net", PVC_NET, false);

	if (*jstr(d, "boot")) add_item(out, PVC_BOOT, "boot", jstr(d, "boot"));
	if (jhas(d, "onboot")) { val_text(json_object_get(d, "onboot"), b, sizeof b); add_item(out, PVC_ONBOOT, "onboot", b); }
	if (jhas(d, "unprivileged")) { val_text(json_object_get(d, "unprivileged"), b, sizeof b); add_item(out, PVC_UNPRIV, "unprivileged", b); }
	if (*jstr(d, "arch")) add_item(out, PVC_ARCH, "arch", jstr(d, "arch"));
	out->serial = -1;
	static const char *const serials[4] = { "serial0", "serial1", "serial2", "serial3" };
	for (int i = 3; i >= 0; i--)
		if (jhas(d, serials[i])) out->serial = i;
	json_decref(root);
	return true;
}



static void snap_insert(PvSnap *out, int *n, int max, const PvSnap *s)
{
	int k = *n < max ? *n : max - 1;
	if (*n >= max && s->time <= out[k].time) return;
	while (k > 0 && out[k - 1].time < s->time) { out[k] = out[k - 1]; k--; }
	out[k] = *s;
	if (*n < max) (*n)++;
}

int pv_parse_snapshots(const char *json, size_t len, PvSnap *out, int max, PvError *err)
{
	json_t *root;
	json_t *d = load_data(json, len, true, &root, err);
	if (!d) return -1;
	int n = 0;
	size_t i;
	json_t *it;
	json_array_foreach(d, i, it) {
		if (!out || max <= 0) break;
		if (!json_is_object(it)) continue;
		const char *name = jstr(it, "name");
		if (!*name || !strcmp(name, "current")) continue;
		PvSnap s;
		memset(&s, 0, sizeof s);
		copy_utf8(s.name, sizeof s.name, name);
		copy_utf8(s.parent, sizeof s.parent, jstr(it, "parent"));
		copy_utf8(s.desc, sizeof s.desc, jstr(it, "description"));
		trim_end(s.desc);
		s.time = ju32(it, "snaptime");
		s.vmstate = jnum(it, "vmstate") != 0.0;
		snap_insert(out, &n, max, &s);
	}
	json_decref(root);
	return n;
}



PvTaskState pv_task_state(const char *status, bool hasEnd)
{
	if (!status) status = "";
	if (!*status) return hasEnd ? PVT_ERROR : PVT_RUNNING;
	if (!strcmp(status, "OK")) return PVT_OK;
	if (!strncmp(status, "WARNINGS", 8)) return PVT_WARN;
	return PVT_ERROR;
}


static bool task_before(const PvTask *a, const PvTask *b)
{
	bool ra = a->state == PVT_RUNNING, rb = b->state == PVT_RUNNING;
	if (ra != rb) return ra;
	return a->start > b->start;
}

int pv_parse_tasks(const char *json, size_t len, PvTask *out, int max, PvError *err)
{
	json_t *root;
	json_t *d = load_data(json, len, true, &root, err);
	if (!d) return -1;
	int n = 0;
	size_t i;
	json_t *it;
	json_array_foreach(d, i, it) {
		if (!out || max <= 0) break;
		if (!json_is_object(it) || !*jstr(it, "upid")) continue;
		PvTask t;
		memset(&t, 0, sizeof t);
		copy_utf8(t.upid, sizeof t.upid, jstr(it, "upid"));
		copy_utf8(t.node, sizeof t.node, jstr(it, "node"));
		copy_utf8(t.type, sizeof t.type, jstr(it, "type"));
		copy_utf8(t.id, sizeof t.id, jstr(it, "id"));
		copy_utf8(t.user, sizeof t.user, jstr(it, "user"));
		copy_utf8(t.status, sizeof t.status, jstr(it, "status"));
		t.start = ju32(it, "starttime");
		t.end = ju32(it, "endtime");
		t.state = pv_task_state(t.status, jhas(it, "endtime"));
		int k = n < max ? n : max - 1;
		if (n >= max && !task_before(&t, &out[k])) continue;
		while (k > 0 && task_before(&t, &out[k - 1])) { out[k] = out[k - 1]; k--; }
		out[k] = t;
		if (n < max) n++;
	}
	json_decref(root);
	return n;
}



bool pv_parse_node_status(const char *json, size_t len, PvNodeStatus *out, PvError *err)
{
	if (!out) return false;
	memset(out, 0, sizeof *out);
	json_t *root;
	json_t *d = load_data(json, len, false, &root, err);
	if (!d) return false;
	const json_t *la = json_object_get(d, "loadavg");
	for (int k = 0; k < 3 && json_is_array(la); k++) {
		const json_t *v = json_array_get(la, (size_t)k);
		double x = json_is_string(v) ? strtod(json_string_value(v), NULL) : (json_is_number(v) ? json_number_value(v) : 0.0);
		out->load[k] = nonneg(x);
	}
	const json_t *ci = json_object_get(d, "cpuinfo");
	if (json_is_object(ci)) {
		out->cpus = (int)jnum(ci, "cpus");
		out->sockets = (int)jnum(ci, "sockets");
		copy_utf8(out->cpuModel, sizeof out->cpuModel, jstr(ci, "model"));
	}

	const char *pv = jstr(d, "pveversion"), *sl = strchr(pv, '/');
	if (sl) {
		const char *e = strchr(sl + 1, '/');
		size_t l = e ? (size_t)(e - sl - 1) : strlen(sl + 1);
		if (l >= sizeof out->pveVersion) l = sizeof out->pveVersion - 1;
		memcpy(out->pveVersion, sl + 1, l);
		out->pveVersion[l] = 0;
	} else copy_utf8(out->pveVersion, sizeof out->pveVersion, pv);
	const json_t *ck = json_object_get(d, "current-kernel");
	if (json_is_object(ck) && *jstr(ck, "release")) copy_utf8(out->kernel, sizeof out->kernel, jstr(ck, "release"));
	else copy_utf8(out->kernel, sizeof out->kernel, jstr(d, "kversion"));
	const json_t *o;
	if (json_is_object(o = json_object_get(d, "swap"))) { out->swapUsed = ju64(o, "used"); out->swapTotal = ju64(o, "total"); }
	if (json_is_object(o = json_object_get(d, "rootfs"))) { out->rootUsed = ju64(o, "used"); out->rootTotal = ju64(o, "total"); }
	if (json_is_object(o = json_object_get(d, "memory"))) { out->memUsed = ju64(o, "used"); out->memTotal = ju64(o, "total"); }
	out->uptime = ju32(d, "uptime");
	json_decref(root);
	return true;
}

bool pv_parse_node_time(const char *json, size_t len, uint32_t *now, int *tzOffset, PvError *err)
{
	json_t *root;
	json_t *d = load_data(json, len, false, &root, err);
	if (!d) return false;
	bool ok = jhas(d, "time") && jhas(d, "localtime");
	double t = jnum(d, "time"), lt = jnum(d, "localtime"), off = lt - t;
	ok = ok && t > 0.0 && t < 4294967295.0 && off > -93600.0 && off < 93600.0;
	if (ok) {
		if (now) *now = (uint32_t)t;
		if (tzOffset) *tzOffset = (int)off;
	} else set_err(err, "unexpected answer");
	json_decref(root);
	return ok;
}
