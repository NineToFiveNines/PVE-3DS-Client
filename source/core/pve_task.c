// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "json_safe.h"
#include "pve_task.h"

#include <jansson.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pbs_model.h"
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

static uint32_t ju32(const json_t *o, const char *k)
{
	const json_t *v = json_object_get(o, k);
	double d = 0.0;
	if (json_is_number(v)) d = json_number_value(v);
	else if (json_is_string(v)) d = strtod(json_string_value(v), NULL);
	return !(d > 0.0) ? 0 : (d >= 4294967295.0 ? UINT32_MAX : (uint32_t)d);
}

static json_t *load_root(const char *json, size_t len, PvError *err)
{
	if (!json || !len) { set_err(err, "empty answer"); return NULL; }
	json_t *root = pv_json_loadb(json, len, NULL);
	if (!root) { set_err(err, "invalid JSON"); return NULL; }
	if (!json_is_object(root)) { json_decref(root); set_err(err, "unexpected answer"); return NULL; }
	return root;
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

bool pv_upid_parse(const char *s, PvUpid *out)
{
	if (!s || strncmp(s, "UPID:", 5)) return false;
	size_t total = strlen(s);
	if (total >= PV_UPID_MAX) return false;
	for (size_t i = 0; i < total; i++)
		if ((unsigned char)s[i] <= 0x20 || (unsigned char)s[i] >= 0x7f) return false;

	const char *f[7];
	size_t fl[7];
	const char *p = s + 5;
	for (int k = 0; k < 7; k++) {
		const char *e = strchr(p, ':');
		if (!e) return false;
		f[k] = p;
		fl[k] = (size_t)(e - p);
		p = e + 1;
	}
	if (*p) return false;
	PvUpid u;
	memset(&u, 0, sizeof u);
	if (!node_name_ok(f[0], fl[0])) return false;
	if (fl[1] != 8 || !hexval(f[1], 8, &u.pid)) return false;
	if ((fl[2] != 8 && fl[2] != 9) || !hexval(f[2], fl[2], &u.pstart)) return false;
	if (fl[3] != 8 || !hexval(f[3], 8, &u.start)) return false;
	if (fl[4] == 0 || fl[4] >= sizeof u.type) return false;
	if (fl[5] >= sizeof u.id) return false;
	if (fl[6] == 0 || fl[6] >= sizeof u.user) return false;
	if (!out) return true;
	memcpy(u.node, f[0], fl[0]);
	memcpy(u.type, f[4], fl[4]);
	memcpy(u.id, f[5], fl[5]);
	memcpy(u.user, f[6], fl[6]);
	*out = u;
	return true;
}

bool pv_upid_parse_any(const char *s, PvUpid *out, bool *isPbs)
{
	if (isPbs) *isPbs = false;
	if (pv_upid_parse(s, out)) return true;
	if (!pbs_upid_parse(s, out)) return false;
	if (isPbs) *isPbs = true;
	return true;
}

bool pv_parse_upid_answer(const char *json, size_t len, char out[PV_UPID_MAX], PvError *err)
{
	if (!out) return false;
	out[0] = 0;
	json_t *root = load_root(json, len, err);
	if (!root) return false;
	const json_t *d = json_object_get(root, "data");
	bool ok = json_is_string(d) && pv_upid_parse_any(json_string_value(d), NULL, NULL);
	if (ok) snprintf(out, PV_UPID_MAX, "%s", json_string_value(d));
	else set_err(err, "no task id in the answer");
	json_decref(root);
	return ok;
}

bool pv_path_task(char *out, size_t n, const char *upid, const char *suffix, const char *query)
{
	PvUpid u;
	if (out && n && !pv_upid_parse(upid, NULL)) return pbs_path_task(out, n, upid, suffix, query);
	if (!out || n == 0 || !pv_upid_parse(upid, &u)) return false;
	if (!suffix || (strcmp(suffix, "status") && strcmp(suffix, "log"))) return false;
	if (query && (query[0] != '?' || strpbrk(query, " /#\\"))) return false;
	char enc[PV_UPID_MAX * 3];
	if (!pv_url_enc(upid, enc, sizeof enc)) return false;
	int w = snprintf(out, n, "/api2/json/nodes/%s/tasks/%s/%s%s", u.node, enc, suffix, query ? query : "");
	return w > 0 && (size_t)w < n;
}



bool pv_parse_task_status(const char *json, size_t len, PvTaskStatus *out, PvError *err)
{
	if (!out) return false;
	memset(out, 0, sizeof *out);
	json_t *root = load_root(json, len, err);
	if (!root) return false;
	const json_t *d = json_object_get(root, "data");
	if (!json_is_object(d)) { json_decref(root); set_err(err, "unexpected answer"); return false; }
	const char *st = jstr(d, "status");
	const json_t *ex = json_object_get(d, "exitstatus");

	bool done = !strcmp(st, "stopped") || json_is_string(ex);
	if (json_is_string(ex)) copy_utf8(out->exitstatus, sizeof out->exitstatus, json_string_value(ex));
	size_t l = strlen(out->exitstatus);
	while (l > 0 && (out->exitstatus[l - 1] == '\n' || out->exitstatus[l - 1] == ' ')) out->exitstatus[--l] = 0;
	out->running = !done;
	out->state = done ? pv_task_state(out->exitstatus, true) : PVT_RUNNING;
	copy_utf8(out->type, sizeof out->type, jstr(d, "type"));
	copy_utf8(out->id, sizeof out->id, jstr(d, "id"));
	out->start = ju32(d, "starttime");
	json_decref(root);
	return true;
}

int pv_parse_task_log(const char *json, size_t len, PvLogLine *out, int max, int *total, PvError *err)
{
	if (total) *total = 0;
	json_t *root = load_root(json, len, err);
	if (!root) return -1;
	const json_t *d = json_object_get(root, "data");
	if (!json_is_array(d)) { json_decref(root); set_err(err, "unexpected answer"); return -1; }
	int n = 0;
	size_t i;
	const json_t *it;
	json_array_foreach(d, i, it) {
		if (!out || n >= max) break;
		if (!json_is_object(it)) continue;
		PvLogLine *o = &out[n++];
		o->n = (int)ju32(it, "n");
		copy_utf8(o->t, sizeof o->t, jstr(it, "t"));
		for (char *c = o->t; *c; c++)
			if ((unsigned char)*c < 0x20 || *c == 0x7f) *c = ' ';
	}
	if (total) {
		const json_t *t = json_object_get(root, "total");
		*total = json_is_integer(t) && json_integer_value(t) >= 0 && json_integer_value(t) < 100000000 ? (int)json_integer_value(t) : n;
	}
	json_decref(root);
	return n;
}

int pv_log_window_start(int total, int limit, int back)
{
	if (total <= 0 || limit <= 0) return 0;
	if (back < 0) back = 0;
	long s = (long)total - (long)limit * (long)(back + 1);
	return s < 0 ? 0 : (int)s;
}



bool pv_perm_missing(const char *msg, char *priv, size_t pn, char *path, size_t ppn)
{
	if (priv && pn) priv[0] = 0;
	if (path && ppn) path[0] = 0;
	if (!msg || !priv || !pn || !path || !ppn) return false;
	const char *p = strstr(msg, "Permission check failed");
	if (!p) return false;
	const char *o = strchr(p, '(');
	const char *c = o ? strchr(o, ')') : NULL;
	if (!o || !c || c - o < 2) return false;
	char in[160];
	size_t l = (size_t)(c - o - 1);
	if (l >= sizeof in) l = sizeof in - 1;
	memcpy(in, o + 1, l);
	in[l] = 0;
	char *comma = in[0] == '/' ? strstr(in, ", ") : NULL;
	if (comma) {
		*comma = 0;
		copy_utf8(path, ppn, in);
		copy_utf8(priv, pn, comma + 2);
	} else {
		copy_utf8(priv, pn, in);
	}
	return priv[0] != 0;
}

bool pv_parse_qmpstatus(const char *json, size_t len, char *out, size_t n)
{
	if (!out || n == 0) return false;
	out[0] = 0;
	json_t *root = load_root(json, len, NULL);
	if (!root) return false;
	const json_t *d = json_object_get(root, "data");
	const char *q = json_is_object(d) ? jstr(d, "qmpstatus") : "";
	bool ok = q[0] && strlen(q) < n;
	for (const char *c = q; ok && *c; c++) ok = (*c >= 'a' && *c <= 'z') || *c == '-' || *c == '_';
	if (ok) snprintf(out, n, "%s", q);
	json_decref(root);
	return ok;
}



static const json_t *either(const json_t *o, const char *a, const char *b)
{
	const json_t *v = json_object_get(o, a);
	return v ? v : json_object_get(o, b);
}

int pv_parse_migrate_allowed(const char *json, size_t len, char names[][32], int max, PvError *err)
{
	json_t *root = load_root(json, len, err);
	if (!root) return -1;
	const json_t *d = json_object_get(root, "data");
	const json_t *a = json_is_object(d) ? either(d, "allowed_nodes", "allowed-nodes") : NULL;
	if (!json_is_array(a)) { json_decref(root); return -1; }
	int n = 0;
	size_t i;
	const json_t *it;
	json_array_foreach(a, i, it) {
		if (!names || n >= max) break;
		if (!json_is_string(it)) continue;
		const char *s = json_string_value(it);
		if (!node_name_ok(s, strlen(s))) continue;
		snprintf(names[n++], 32, "%s", s);
	}
	json_decref(root);
	return n;
}

bool pv_migrate_reason(const char *json, size_t len, const char *node, char *out, size_t n)
{
	if (!out || n == 0) return false;
	out[0] = 0;
	if (!node) return false;
	json_t *root = load_root(json, len, NULL);
	if (!root) return false;
	const json_t *d = json_object_get(root, "data");
	const json_t *na = json_is_object(d) ? either(d, "not_allowed_nodes", "not-allowed-nodes") : NULL;
	const json_t *r = json_is_object(na) ? json_object_get(na, node) : NULL;
	bool got = false;
	if (json_is_object(r) && json_object_size(r)) {
		const char *k;
		const json_t *v;
		json_object_foreach((json_t *)r, k, v) {
			const char *need = json_is_object(v) ? jstr(v, "required-version") : "";
			if (need[0]) snprintf(out, n, "%s (needs %s)", k, need);
			else snprintf(out, n, "%s", k);
			got = true;
			break;
		}
	}
	json_decref(root);
	return got;
}
