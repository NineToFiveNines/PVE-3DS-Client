// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "json_safe.h"
#include "pve_config.h"
#include <ctype.h>
#include <jansson.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pve_paths.h"
#include "pve_view.h"


static const char *const OS_QEMU[] = { "l26", "l24", "win11", "win10", "win8", "win7", "wvista", "w2k8", "w2k3", "w2k",
                                       "wxp", "solaris", "other", NULL };
static const char *const OS_LXC[] = { "debian", "ubuntu", "alpine", "archlinux", "centos", "fedora", "opensuse", "gentoo",
                                      "devuan", "nixos", "unmanaged", NULL };



const CfField CF_FIELDS[] = {

	{ "name",       "name",       "hostname",   "cfg.name",         CFS_GENERAL, CF_TEXT,  1,   63,      0, NULL, NULL, false, 63 },
	{ "cores",      "cores",      "cores",      "cfg.cores",        CFS_GENERAL, CF_INT,   1,   512,     1, NULL, NULL, true, 0 },
	{ "sockets",    "sockets",    NULL,         "cfg.sockets",      CFS_GENERAL, CF_INT,   1,   16,      1, NULL, NULL, true, 0 },
	{ "memory",     "memory",     "memory",     "ov.memory",        CFS_GENERAL, CF_MEM,   16,  4194304, 128, NULL, NULL, true, 0 },
	{ "balloon",    "balloon",    NULL,         "cfg.balloon",      CFS_GENERAL, CF_MEM,   0,   4194304, 128, NULL, NULL, true, 0 },
	{ "ostype",     "ostype",     "ostype",     "cfg.os",           CFS_GENERAL, CF_ENUM,  0,   0,       0, OS_QEMU, OS_LXC, true, 0 },
	{ "onboot",     "onboot",     "onboot",     "cfg.onboot",       CFS_GENERAL, CF_BOOL,  0,   1,       1, NULL, NULL, false, 0 },
	{ "order",      "startup",    "startup",    "cfg.order",        CFS_GENERAL, CF_ORDER, 0,   9999,    1, NULL, NULL, false, 0 },
	{ "description","description","description","cfg.description",  CFS_GENERAL, CF_TEXT,  0,   1000,    0, NULL, NULL, false, 1000 },
	{ "tags",       "tags",       "tags",       "cfg.tags",         CFS_GENERAL, CF_TAGS,  0,   0,       0, NULL, NULL, false, 120 },
};
const int CF_FIELD_COUNT = (int)(sizeof CF_FIELDS / sizeof CF_FIELDS[0]);

const CfField *cf_field(const CfEdit *e, int i) { return i >= 0 && i < e->n ? &CF_FIELDS[e->idx[i]] : NULL; }

const char *cf_key(const CfEdit *e, int i)
{
	const CfField *f = cf_field(e, i);
	if (!f) return NULL;
	return e->type == PV_LXC ? f->keyLxc : f->keyQemu;
}



static void jtext(const json_t *v, char *out, size_t n)
{
	out[0] = 0;
	if (json_is_string(v)) snprintf(out, n, "%s", json_string_value(v));
	else if (json_is_integer(v)) snprintf(out, n, "%lld", (long long)json_integer_value(v));
	else if (json_is_real(v)) snprintf(out, n, "%.0f", json_real_value(v));
	else if (json_is_boolean(v)) snprintf(out, n, "%d", json_is_true(v) ? 1 : 0);
}


static void startup_order(const char *s, char *out, size_t n)
{
	out[0] = 0;
	const char *p = s;
	while (p && *p) {
		while (*p == ',' || *p == ' ') p++;
		if (!strncmp(p, "order=", 6)) {
			size_t k = 0;
			p += 6;
			while (isdigit((unsigned char)*p) && k + 1 < n) out[k++] = *p++;
			out[k] = 0;
			return;
		}
		p = strchr(p, ',');
	}
}


static const char *default_of(const CfField *f, PvType t)
{
	if (!strcmp(f->id, "cores") || !strcmp(f->id, "sockets")) return "1";
	if (!strcmp(f->id, "memory")) return "512";
	if (!strcmp(f->id, "onboot")) return "0";
	if (!strcmp(f->id, "ostype")) return t == PV_LXC ? "unmanaged" : "other";
	return "";
}

bool cf_load(CfEdit *e, PvType t, const char *json, size_t len, PvError *err)
{
	memset(e, 0, sizeof *e);
	e->type = t;
	json_t *root = json && len ? pv_json_loadb(json, len, NULL) : NULL;
	json_t *d = json_is_object(root) ? json_object_get(root, "data") : NULL;
	if (!json_is_object(d)) {
		if (err) { err->http = 0; snprintf(err->code, sizeof err->code, "server"); snprintf(err->text, sizeof err->text, "unexpected answer"); }
		json_decref(root);
		return false;
	}
	for (int k = 0; k < CF_FIELD_COUNT && e->n < CF_MAX; k++) {
		const CfField *f = &CF_FIELDS[k];
		const char *key = t == PV_LXC ? f->keyLxc : f->keyQemu;
		if (!key) continue;
		int i = e->n++;
		e->idx[i] = k;
		CfValue *v = &e->v[i];
		json_t *jv = json_object_get(d, key);
		v->present = jv != NULL;
		char raw[CF_VAL_MAX];
		jtext(jv, raw, sizeof raw);
		if (f->type == CF_ORDER) {
			snprintf(e->startup, sizeof e->startup, "%s", raw);
			startup_order(raw, v->orig, sizeof v->orig);
		} else if (f->type == CF_TEXT && !strcmp(f->id, "description")) {

			size_t full = jv && json_is_string(jv) ? strlen(json_string_value(jv)) : 0;
			if (full > f->maxLen) v->locked = true;
			size_t o = 0;
			for (const char *p = raw; *p && o + 1 < sizeof v->orig; p++)
				if (*p != '\r') v->orig[o++] = *p;
			v->orig[o] = 0;
		} else if (!v->present) {
			snprintf(v->orig, sizeof v->orig, "%s", default_of(f, t));
		} else snprintf(v->orig, sizeof v->orig, "%s", raw);
		memcpy(v->val, v->orig, sizeof v->val);
	}
	const char *dg = json_string_value(json_object_get(d, "digest"));
	if (dg && pv_safe_id(dg, sizeof e->digest - 1)) snprintf(e->digest, sizeof e->digest, "%s", dg);
	json_decref(root);
	return true;
}



static bool parse_long(const char *s, long *out)
{
	if (!*s) return false;
	char *end;
	long v = strtol(s, &end, 10);
	if (*end || end == s) return false;
	*out = v;
	return true;
}

static void trim(char *s)
{
	size_t l = strlen(s), a = 0;
	while (a < l && s[a] == ' ') a++;
	while (l > a && s[l - 1] == ' ') l--;
	memmove(s, s + a, l - a);
	s[l - a] = 0;
}


static bool dns_name(const char *s)
{
	size_t l = strlen(s);
	if (!l || l > 63) return false;
	if (!isalnum((unsigned char)s[0]) || !isalnum((unsigned char)s[l - 1])) return false;
	for (size_t i = 0; i < l; i++)
		if (!isalnum((unsigned char)s[i]) && s[i] != '-' && s[i] != '.') return false;
	return true;
}

static bool tag_char(char c) { return isalnum((unsigned char)c) || c == '-' || c == '_' || c == '+' || c == '.'; }


static bool norm_tags(char *s, size_t cap)
{
	char tags[16][48];
	int n = 0;
	const char *p = s;
	while (*p) {
		while (*p == ';' || *p == ',' || *p == ' ') p++;
		if (!*p) break;
		char t[48];
		size_t k = 0;
		while (*p && *p != ';' && *p != ',' && *p != ' ') {
			if (!tag_char(*p) || k + 1 >= sizeof t) return false;
			t[k++] = (char)tolower((unsigned char)*p++);
		}
		t[k] = 0;
		if (!isalnum((unsigned char)t[0])) return false;
		bool dup = false;
		for (int i = 0; i < n; i++) dup |= !strcmp(tags[i], t);
		if (dup) continue;
		if (n >= 16) return false;
		int at = n;
		while (at > 0 && strcmp(tags[at - 1], t) > 0) { memcpy(tags[at], tags[at - 1], sizeof tags[0]); at--; }
		memcpy(tags[at], t, sizeof t);
		n++;
	}
	size_t o = 0;
	char out[CF_VAL_MAX];
	out[0] = 0;
	for (int i = 0; i < n; i++) {
		int w = snprintf(out + o, sizeof out - o, "%s%s", i ? ";" : "", tags[i]);
		if (w < 0 || (size_t)w >= sizeof out - o) return false;
		o += (size_t)w;
	}
	if (o >= cap) return false;
	memcpy(s, out, o + 1);
	return true;
}


static bool printable_utf8(const char *s, bool lines)
{
	for (const unsigned char *p = (const unsigned char *)s; *p; p++)
		if ((*p < 0x20 && !(lines && *p == '\n')) || *p == 0x7F) return false;
	return true;
}

static int field_index(const CfEdit *e, const char *id)
{
	for (int k = 0; k < e->n; k++)
		if (!strcmp(CF_FIELDS[e->idx[k]].id, id)) return k;
	return -1;
}

static int choice_index(const char *const *c, const char *v)
{
	for (int i = 0; c && c[i]; i++)
		if (!strcmp(c[i], v)) return i;
	return -1;
}

static const char *const *choices_of(const CfEdit *e, const CfField *f)
{
	return e->type == PV_LXC ? f->choicesLxc : f->choices;
}

const char *cf_check(const CfEdit *e, int i, char *val, size_t cap)
{
	const CfField *f = cf_field(e, i);
	if (!f || !val) return "cfe.err.value";
	if (e->v[i].locked) return "cfe.err.locked";
	if (strcmp(f->id, "description")) trim(val);
	long n;
	switch (f->type) {
	case CF_TEXT:
		if (strlen(val) > f->maxLen) return "cfe.err.long";
		if (!strcmp(f->id, "name")) return dns_name(val) ? NULL : "cfe.err.name";
		return printable_utf8(val, !strcmp(f->id, "description")) ? NULL : "cfe.err.value";
	case CF_INT:
	case CF_ORDER:
		if (f->type == CF_ORDER && !*val) return NULL;
		if (!parse_long(val, &n)) return "cfe.err.number";
		return n < f->min || n > f->max ? "cfe.err.range" : NULL;
	case CF_MEM: {
		if (!parse_long(val, &n)) return "cfe.err.number";
		if (!strcmp(f->id, "balloon") && n != 0) {

			long mem = 0;
			int m = field_index(e, "memory");
			if (m >= 0) parse_long(e->v[m].val, &mem);
			if (n < 16 || (mem && n > mem)) return "cfe.err.balloon";
			return NULL;
		}
		if (n < f->min || n > f->max) return "cfe.err.range";
		if (!strcmp(f->id, "memory")) {

			long bal = 0;
			int b = field_index(e, "balloon");
			if (b >= 0 && parse_long(e->v[b].val, &bal) && bal > 0 && n < bal) return "cfe.err.mem_balloon";
		}
		return NULL;
	}
	case CF_ENUM:
		return choice_index(choices_of(e, f), val) >= 0 ? NULL : "cfe.err.value";
	case CF_BOOL:
		return !strcmp(val, "0") || !strcmp(val, "1") ? NULL : "cfe.err.value";
	case CF_TAGS:
		if (strlen(val) > f->maxLen) return "cfe.err.long";
		return norm_tags(val, cap) ? NULL : "cfe.err.tags";
	case CF_DEVICE:
		return "cfe.err.value";
	}
	return "cfe.err.value";
}

bool cf_set(CfEdit *e, int i, const char *val, const char **err)
{
	if (!cf_field(e, i) || !val) { if (err) *err = "cfe.err.value"; return false; }
	if (e->v[i].locked) { if (err) *err = "cfe.err.locked"; return false; }
	char tmp[CF_VAL_MAX];
	snprintf(tmp, sizeof tmp, "%s", val);
	const char *why = cf_check(e, i, tmp, sizeof tmp);
	if (err) *err = why;
	if (why) return false;
	memcpy(e->v[i].val, tmp, sizeof tmp);
	return true;
}

bool cf_step(CfEdit *e, int i, int dir)
{
	const CfField *f = cf_field(e, i);
	if (!f || !dir || e->v[i].locked) return false;
	char buf[32];
	long n = 0;
	switch (f->type) {
	case CF_INT:
	case CF_ORDER:
	case CF_MEM:
		if (!parse_long(e->v[i].val, &n)) n = f->type == CF_MEM ? 0 : f->min - (dir > 0 ? f->step : 0);
		if (f->type == CF_MEM && n % f->step) n = dir > 0 ? (n / f->step + 1) * f->step : (n / f->step) * f->step;
		else n += dir * f->step;
		if (!strcmp(f->id, "balloon") && n > 0 && n < 16) n = dir > 0 ? 16 : 0;
		if (n < f->min) n = f->min;
		if (n > f->max) n = f->max;
		snprintf(buf, sizeof buf, "%ld", n);
		return cf_set(e, i, buf, NULL);
	case CF_BOOL:
		return cf_set(e, i, strcmp(e->v[i].val, "1") ? "1" : "0", NULL);
	case CF_ENUM: {
		const char *const *c = choices_of(e, f);
		int k = choice_index(c, e->v[i].val), cnt = 0;
		while (c && c[cnt]) cnt++;
		if (!cnt) return false;
		k = k < 0 ? 0 : (k + dir + cnt) % cnt;
		return cf_set(e, i, c[k], NULL);
	}
	default:
		return false;
	}
}

bool cf_dirty(const CfEdit *e, int i) { return cf_field(e, i) && strcmp(e->v[i].val, e->v[i].orig) != 0; }

int cf_changes(const CfEdit *e)
{
	int n = 0;
	for (int i = 0; i < e->n; i++) n += cf_dirty(e, i);
	return n;
}

void cf_revert(CfEdit *e, int i)
{
	if (!cf_field(e, i)) return;
	memcpy(e->v[i].val, e->v[i].orig, sizeof e->v[i].val);
	e->v[i].conflict = false;
}

int cf_conflicts(const CfEdit *e)
{
	int n = 0;
	for (int i = 0; i < e->n; i++) n += e->v[i].conflict;
	return n;
}

void cf_resolve(CfEdit *e, int i, bool keepMine)
{
	if (!cf_field(e, i) || !e->v[i].conflict) return;
	if (!keepMine) memcpy(e->v[i].val, e->v[i].orig, sizeof e->v[i].val);
	e->v[i].conflict = false;
}

void cf_rebase(CfEdit *mine, const CfEdit *fresh)
{
	static CfEdit out;
	out = *fresh;
	for (int i = 0; i < out.n && i < mine->n; i++) {
		if (out.idx[i] != mine->idx[i]) continue;
		const CfValue *m = &mine->v[i];
		CfValue *o = &out.v[i];
		bool edited = strcmp(m->val, m->orig) != 0 || m->conflict;
		if (!edited || o->locked) continue;
		memcpy(o->val, m->val, sizeof o->val);
		if (!strcmp(o->orig, o->val)) continue;
		const char *base = m->conflict ? m->theirs : m->orig;
		if (strcmp(base, o->orig) || m->conflict) {
			o->conflict = true;
			memcpy(o->theirs, o->orig, sizeof o->theirs);
		}
	}
	*mine = out;
}

void cf_revert_all(CfEdit *e)
{
	for (int i = 0; i < e->n; i++) cf_revert(e, i);
}

void cf_display(const CfEdit *e, int i, const char *val, char *out, size_t n)
{
	const CfField *f = cf_field(e, i);
	long v;
	if (f && f->type == CF_MEM && parse_long(val, &v)) {
		if (v == 0 && !strcmp(f->id, "balloon")) { snprintf(out, n, "0"); return; }
		char b[16];
		pv_fmt_bytes((uint64_t)v * 1024u * 1024u, b, sizeof b);
		snprintf(out, n, "%s (%ld MiB)", b, v);
		return;
	}
	snprintf(out, n, "%s", val);
}



static bool append(char *out, size_t n, size_t *o, const char *s)
{
	size_t l = strlen(s);
	if (*o + l >= n) return false;
	memcpy(out + *o, s, l + 1);
	*o += l;
	return true;
}


static void startup_with(const char *full, const char *order, char *out, size_t n)
{
	size_t o = 0;
	out[0] = 0;
	if (*order) o += (size_t)snprintf(out, n, "order=%s", order);
	const char *p = full;
	while (p && *p) {
		while (*p == ',' || *p == ' ') p++;
		const char *end = strchr(p, ',');
		size_t l = end ? (size_t)(end - p) : strlen(p);
		if (l && strncmp(p, "order=", 6) && o + l + 2 < n) {
			if (o) out[o++] = ',';
			memcpy(out + o, p, l);
			o += l;
			out[o] = 0;
		}
		p = end;
	}
}

bool cf_form(const CfEdit *e, char *out, size_t n)
{
	if (!out || !n) return false;
	out[0] = 0;
	if (!e->digest[0] || cf_conflicts(e)) return false;
	size_t o = 0;
	char del[160] = "";
	int changes = 0;
	char enc[CF_VAL_MAX * 3 + 1], v[CF_VAL_MAX], kv[CF_VAL_MAX * 3 + 48];
	for (int i = 0; i < e->n; i++) {
		if (!cf_dirty(e, i) || e->v[i].locked) continue;
		const CfField *f = cf_field(e, i);
		const char *key = cf_key(e, i);
		snprintf(v, sizeof v, "%s", e->v[i].val);
		if (f->type == CF_ORDER) {
			startup_with(e->startup, e->v[i].val, v, sizeof v);
		}
		changes++;

		if (!*v && (f->type == CF_TEXT || f->type == CF_TAGS || f->type == CF_ORDER)) {
			size_t dl = strlen(del);
			snprintf(del + dl, sizeof del - dl, "%s%s", dl ? "," : "", key);
			continue;
		}
		if (!pv_url_enc(v, enc, sizeof enc)) return false;
		snprintf(kv, sizeof kv, "%s%s=%s", o ? "&" : "", key, enc);
		if (!append(out, n, &o, kv)) return false;
	}
	if (!changes) return false;
	if (*del) {
		if (!pv_url_enc(del, enc, sizeof enc)) return false;
		snprintf(kv, sizeof kv, "%sdelete=%s", o ? "&" : "", enc);
		if (!append(out, n, &o, kv)) return false;
	}
	if (e->digest[0]) {
		snprintf(kv, sizeof kv, "%sdigest=%s", o ? "&" : "", e->digest);
		if (!append(out, n, &o, kv)) return false;
	}
	return true;
}



int cf_pending(const char *cfgJson, size_t cfgLen, const char *curJson, size_t curLen, char keys[][24], int max)
{
	json_t *a = cfgJson && cfgLen ? pv_json_loadb(cfgJson, cfgLen, NULL) : NULL;
	json_t *b = curJson && curLen ? pv_json_loadb(curJson, curLen, NULL) : NULL;
	json_t *da = json_is_object(a) ? json_object_get(a, "data") : NULL;
	json_t *db = json_is_object(b) ? json_object_get(b, "data") : NULL;
	int n = -1;
	if (json_is_object(da) && json_is_object(db)) {
		n = 0;
		for (int k = 0; k < CF_FIELD_COUNT; k++) {
			const char *names[2] = { CF_FIELDS[k].keyQemu, CF_FIELDS[k].keyLxc };
			for (int t = 0; t < 2; t++) {
				const char *key = names[t];
				if (!key || (t == 1 && names[0] && !strcmp(names[0], key))) continue;
				json_t *x = json_object_get(da, key), *y = json_object_get(db, key);
				if (!x && !y) continue;
				char vx[CF_VAL_MAX], vy[CF_VAL_MAX];
				jtext(x, vx, sizeof vx);
				jtext(y, vy, sizeof vy);
				if (!strcmp(vx, vy)) continue;
				bool seen = false;
				for (int i = 0; i < n; i++) seen |= !strcmp(keys[i], key);
				if (!seen && n < max) snprintf(keys[n++], 24, "%s", key);
			}
		}
	}
	json_decref(a);
	json_decref(b);
	return n;
}
