// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "json_safe.h"
#include "pve_create.h"

#include <ctype.h>
#include <jansson.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "profile.h"
#include "pve_paths.h"

const char PV_PASS_ALPHABET[] = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnpqrstuvwxyz23456789";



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

static uint64_t ju64(const json_t *o, const char *k)
{
	const json_t *v = json_object_get(o, k);
	double d = 0.0;
	if (json_is_number(v)) d = json_number_value(v);
	else if (json_is_string(v)) d = strtod(json_string_value(v), NULL);
	return !(d > 0.0) ? 0 : (d >= 1.8e19 ? UINT64_MAX : (uint64_t)d);
}


static json_t *data_array(const char *json, size_t len, json_t **root, PvError *err)
{
	*root = NULL;
	if (!json || !len) { set_err(err, "empty answer"); return NULL; }
	json_t *r = pv_json_loadb(json, len, NULL);
	if (!r) { set_err(err, "invalid JSON"); return NULL; }
	json_t *d = json_is_object(r) ? json_object_get(r, "data") : NULL;
	if (!json_is_array(d)) { json_decref(r); set_err(err, "unexpected answer"); return NULL; }
	*root = r;
	return d;
}

static bool safe_seg(const char *s, size_t max)
{
	return s && pv_safe_id(s, max) && strcmp(s, ".") && strcmp(s, "..");
}


static int natcmp(const char *a, const char *b)
{
	while (*a && *b) {
		if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
			unsigned long long x = 0, y = 0;
			while (isdigit((unsigned char)*a)) x = x * 10u + (unsigned)(*a++ - '0');
			while (isdigit((unsigned char)*b)) y = y * 10u + (unsigned)(*b++ - '0');
			if (x != y) return x < y ? -1 : 1;
			continue;
		}
		if (*a != *b) return (unsigned char)*a < (unsigned char)*b ? -1 : 1;
		a++;
		b++;
	}
	return *a ? 1 : *b ? -1 : 0;
}



bool pv_tmpl_name_ok(const char *s)
{
	if (!s || !*s || *s == '.') return false;
	size_t l = strlen(s);
	if (l > 95) return false;
	for (size_t i = 0; i < l; i++) {
		char c = s[i];
		if (!(isalnum((unsigned char)c) || c == '.' || c == '_' || c == '+' || c == '-')) return false;
	}
	return strstr(s, "..") == NULL;
}

int pv_parse_aplinfo(const char *json, size_t len, PvTmpl *out, int max, PvError *err)
{
	json_t *root;
	json_t *d = data_array(json, len, &root, err);
	if (!d) return -1;
	int n = 0;
	size_t i;
	json_t *e;
	json_array_foreach(d, i, e) {
		if (n >= max) break;
		if (!json_is_object(e)) continue;
		const char *type = jstr(e, "type");
		const char *t = jstr(e, "template");
		if ((type[0] && strcmp(type, "lxc")) || !pv_tmpl_name_ok(t)) continue;
		PvTmpl *o = &out[n++];
		memset(o, 0, sizeof *o);
		snprintf(o->template_, sizeof o->template_, "%s", t);
		copy_utf8(o->package, sizeof o->package, jstr(e, "package"));
		copy_utf8(o->version, sizeof o->version, jstr(e, "version"));
		copy_utf8(o->os, sizeof o->os, jstr(e, "os"));
		copy_utf8(o->section, sizeof o->section, jstr(e, "section"));
		copy_utf8(o->arch, sizeof o->arch, jstr(e, "architecture"));
		copy_utf8(o->headline, sizeof o->headline, jstr(e, "headline"));
	}
	json_decref(root);
	return n;
}


static bool ubuntu_lts(const char *t)
{
	const char *p = t + 7;
	if (!isdigit((unsigned char)p[0]) || !isdigit((unsigned char)p[1])) return false;
	return ((p[1] - '0') % 2 == 0) && !strncmp(p + 2, ".04", 3);
}

int pv_aplinfo_curated(const PvTmpl *t, int n, int idx[PV_CURATED])
{
	static const char *const DISTRO[PV_CURATED] = { "alpine-", "debian-", "ubuntu-" };
	int found = 0;
	for (int k = 0; k < PV_CURATED; k++) {
		idx[k] = -1;
		size_t dl = strlen(DISTRO[k]);
		for (int i = 0; i < n; i++) {
			const PvTmpl *c = &t[i];
			if (strncmp(c->template_, DISTRO[k], dl) || !isdigit((unsigned char)c->template_[dl])) continue;
			if (strcmp(c->section, "system") || (c->arch[0] && strcmp(c->arch, "amd64"))) continue;
			if (idx[k] < 0) { idx[k] = i; continue; }
			const PvTmpl *b = &t[idx[k]];
			if (k == 2 && ubuntu_lts(c->template_) != ubuntu_lts(b->template_)) {
				if (ubuntu_lts(c->template_)) idx[k] = i;
				continue;
			}
			if (natcmp(c->template_, b->template_) > 0) idx[k] = i;
		}
		if (idx[k] >= 0) found++;
	}
	return found;
}

void pv_tmpl_pretty(const char *name, char *out, size_t n)
{
	if (!out || !n) return;
	out[0] = 0;
	if (!name) return;
	const char *s = strrchr(name, '/');
	s = s ? s + 1 : name;
	char b[96];
	size_t l = strcspn(s, "_");
	if (l >= sizeof b) l = sizeof b - 1;
	memcpy(b, s, l);
	b[l] = 0;
	static const char *const SUFFIX[] = { "-default", "-standard" };
	for (size_t k = 0; k < sizeof SUFFIX / sizeof SUFFIX[0]; k++) {
		size_t sl = strlen(SUFFIX[k]), bl = strlen(b);
		if (bl > sl && !strcmp(b + bl - sl, SUFFIX[k])) b[bl - sl] = 0;
	}
	char *dash = strchr(b, '-');
	if (dash) *dash = ' ';
	if (b[0] >= 'a' && b[0] <= 'z') b[0] = (char)(b[0] - 'a' + 'A');
	copy_utf8(out, n, b);
}



bool pv_volid_ok(const char *v)
{
	if (!v) return false;
	size_t l = strlen(v);
	if (l < 3 || l > 127) return false;
	const char *colon = strchr(v, ':');
	if (!colon || colon == v || !colon[1]) return false;
	char st[48];
	size_t sl = (size_t)(colon - v);
	if (sl >= sizeof st) return false;
	memcpy(st, v, sl);
	st[sl] = 0;
	if (!safe_seg(st, 47)) return false;
	for (const char *p = colon + 1; *p; p++) {
		char c = *p;
		if (!(isalnum((unsigned char)c) || c == '.' || c == '_' || c == '+' || c == '-' || c == '/')) return false;
	}
	return strstr(colon + 1, "..") == NULL && colon[1] != '/';
}

static int vol_cmp(const void *a, const void *b)
{
	return natcmp(((const PvVol *)a)->file, ((const PvVol *)b)->file);
}

int pv_parse_volumes(const char *json, size_t len, const char *what, PvVol *out, int max, PvError *err)
{
	json_t *root;
	json_t *d = data_array(json, len, &root, err);
	if (!d) return -1;
	int n = 0;
	size_t i;
	json_t *e;
	json_array_foreach(d, i, e) {
		if (n >= max) break;
		if (!json_is_object(e)) continue;
		const char *content = jstr(e, "content");
		const char *v = jstr(e, "volid");
		if ((what && content[0] && strcmp(content, what)) || !pv_volid_ok(v)) continue;
		if (what && !content[0]) {
			char dir[24];
			snprintf(dir, sizeof dir, ":%s/", what);
			if (!strstr(v, dir)) continue;
		}
		PvVol *o = &out[n++];
		memset(o, 0, sizeof *o);
		snprintf(o->volid, sizeof o->volid, "%s", v);
		const char *f = strrchr(v, '/');
		if (!f) f = strchr(v, ':');
		copy_utf8(o->file, sizeof o->file, f + 1);
		o->size = ju64(e, "size");
	}
	json_decref(root);
	if (n > 1) qsort(out, (size_t)n, sizeof *out, vol_cmp);
	return n;
}

bool pv_content_has(const char *list, const char *what)
{
	if (!list || !what || !*what) return false;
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

const PvStore *pv_first_store(const PvCluster *c, const char *node, const char *what)
{
	if (!c || !node) return NULL;
	int n = c->nStores < 0 ? 0 : (c->nStores > PV_MAX_STORES ? PV_MAX_STORES : c->nStores);
	for (int i = 0; i < n; i++) {
		const PvStore *s = &c->stores[i];
		if (!strcmp(s->node, node) && s->active && pv_content_has(s->content, what) && safe_seg(s->id, 47)) return s;
	}
	return NULL;
}



bool pv_vmid_ok(int vmid) { return vmid >= 100 && vmid <= 999999999; }

bool pv_parse_nextid(const char *json, size_t len, int *vmid)
{
	if (!json || !len || !vmid) return false;
	json_t *r = pv_json_loadb(json, len, NULL);
	if (!r) return false;
	json_t *d = json_is_object(r) ? json_object_get(r, "data") : NULL;
	long long v = -1;
	if (json_is_integer(d)) v = json_integer_value(d);
	else if (json_is_string(d)) {
		const char *s = json_string_value(d);
		char *end = NULL;
		if (*s && strlen(s) <= 10) {
			v = strtoll(s, &end, 10);
			if (!end || *end) v = -1;
		}
	}
	json_decref(r);
	if (v < 100 || v > 999999999) return false;
	*vmid = (int)v;
	return true;
}

bool pv_vmid_free(const PvCluster *c, int vmid)
{
	if (!c) return false;
	int n = c->nGuests < 0 ? 0 : (c->nGuests > PV_MAX_GUESTS ? PV_MAX_GUESTS : c->nGuests);
	for (int i = 0; i < n; i++)
		if (c->guests[i].vmid == vmid) return false;
	return true;
}

int pv_vmid_guess(const PvCluster *c)
{
	for (int id = 100; id < 100 + PV_MAX_GUESTS + 1; id++)
		if (pv_vmid_free(c, id)) return id;
	return 100 + PV_MAX_GUESTS + 1;
}

bool pv_hostname_ok(const char *s)
{
	if (!s || !*s) return false;
	size_t l = strlen(s);
	if (l > 63) return false;
	size_t lab = 0;
	char prev = '.';
	for (size_t i = 0; i < l; i++) {
		char c = s[i];
		if (c == '.') {
			if (lab == 0 || prev == '-') return false;
			lab = 0;
		} else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
			lab++;
		} else if (c == '-') {
			if (lab == 0) return false;
			lab++;
		} else {
			return false;
		}
		prev = c;
	}
	return lab > 0 && prev != '-';
}

bool pv_password_ok(const char *s)
{
	if (!s) return false;
	size_t l = strlen(s);
	if (l < PV_PASS_MIN || l > PV_PASS_MAX) return false;
	for (size_t i = 0; i < l; i++)
		if ((unsigned char)s[i] < 0x20 || (unsigned char)s[i] > 0x7E) return false;
	return true;
}

bool pv_parse_param_error(const char *json, size_t len, char *out, size_t n)
{
	if (!json || !len || !out || !n) return false;
	json_t *r = pv_json_loadb(json, len, NULL);
	if (!r) return false;
	json_t *e = json_is_object(r) ? json_object_get(r, "errors") : NULL;
	bool ok = false;
	if (json_is_object(e)) {
		const char *k;
		json_t *v;
		json_object_foreach(e, k, v) {
			if (!json_is_string(v)) continue;
			char line[192];
			snprintf(line, sizeof line, "%s: %s", k, json_string_value(v));
			char *nl = strchr(line, '\n');
			if (nl) *nl = 0;
			copy_utf8(out, n, line);
			ok = true;
			break;
		}
	}
	json_decref(r);
	return ok;
}



typedef struct { char *buf; size_t cap, len; bool over; } Form;

static void f_raw(Form *f, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void f_raw(Form *f, const char *fmt, ...)
{
	if (f->over) return;
	va_list ap;
	va_start(ap, fmt);
	int w = vsnprintf(f->buf + f->len, f->cap - f->len, fmt, ap);
	va_end(ap);
	if (w < 0 || (size_t)w >= f->cap - f->len) { f->over = true; return; }
	f->len += (size_t)w;
}


static void f_enc(Form *f, const char *key, const char *val)
{
	if (f->over) return;
	f_raw(f, "%s%s=", f->len ? "&" : "", key);
	if (f->over || !pv_url_enc(val, f->buf + f->len, f->cap - f->len)) { f->over = true; return; }
	f->len += strlen(f->buf + f->len);
}

static bool node_path(PvCreateCall *o, const char *node, const char *what)
{
	if (!safe_seg(node, 31)) return false;
	int w = snprintf(o->path, sizeof o->path, "/api2/json/nodes/%s/%s", node, what);
	return w > 0 && (size_t)w < sizeof o->path;
}

static bool sizes_ok(int vmid, int cores, int mem, int disk)
{
	return pv_vmid_ok(vmid) && cores >= 1 && cores <= 512 && mem >= 16 && mem <= 4194304 && disk >= 1 && disk <= 131072;
}


static bool vol_in(const char *v, const char *dir)
{
	if (!pv_volid_ok(v)) return false;
	const char *c = strchr(v, ':');
	size_t dl = strlen(dir);
	return !strncmp(c + 1, dir, dl) && c[1 + dl] == '/' && c[2 + dl];
}

static bool finish(PvCreateCall *o, Form *f)
{
	if (f->over) { pv_wipe(o, sizeof *o); return false; }
	return true;
}

bool pv_form_lxc(const PvCtSpec *s, PvCreateCall *o)
{
	if (!s || !o) return false;
	memset(o, 0, sizeof *o);
	if (!sizes_ok(s->vmid, s->cores, s->memMiB, s->diskGB) || !pv_hostname_ok(s->hostname) || !safe_seg(s->storage, 47) ||
	    !safe_seg(s->bridge, 15) || !vol_in(s->ostemplate, "vztmpl") || !pv_password_ok(s->password))
		return false;
	if (!node_path(o, s->node, "lxc")) return false;
	snprintf(o->method, sizeof o->method, "POST");
	Form f = { o->form, sizeof o->form, 0, false };
	char v[96];
	f_enc(&f, "ostemplate", s->ostemplate);
	f_raw(&f, "&vmid=%d&hostname=%s&cores=%d&memory=%d", s->vmid, s->hostname, s->cores, s->memMiB);
	snprintf(v, sizeof v, "%s:%d", s->storage, s->diskGB);
	f_enc(&f, "rootfs", v);
	snprintf(v, sizeof v, "name=eth0,bridge=%s,ip=dhcp", s->bridge);
	f_enc(&f, "net0", v);
	if (s->unprivileged) f_raw(&f, "&unprivileged=1");
	if (s->start) f_raw(&f, "&start=1");
	f_enc(&f, "password", s->password);
	return finish(o, &f);
}

bool pv_form_qemu(const PvVmSpec *s, PvCreateCall *o)
{
	if (!s || !o) return false;
	memset(o, 0, sizeof *o);
	if (!sizes_ok(s->vmid, s->cores, s->memMiB, s->diskGB) || !pv_hostname_ok(s->name) || !safe_seg(s->storage, 47) ||
	    !safe_seg(s->bridge, 15) || !vol_in(s->iso, "iso"))
		return false;
	if (!node_path(o, s->node, "qemu")) return false;
	snprintf(o->method, sizeof o->method, "POST");
	Form f = { o->form, sizeof o->form, 0, false };
	char v[160];
	f_raw(&f, "vmid=%d&name=%s&cores=%d&memory=%d&ostype=l26&scsihw=virtio-scsi-single", s->vmid, s->name, s->cores, s->memMiB);
	snprintf(v, sizeof v, "%s:%d", s->storage, s->diskGB);
	f_enc(&f, "scsi0", v);
	snprintf(v, sizeof v, "%s,media=cdrom", s->iso);
	f_enc(&f, "ide2", v);
	snprintf(v, sizeof v, "virtio,bridge=%s", s->bridge);
	f_enc(&f, "net0", v);
	if (s->start) f_raw(&f, "&start=1");
	return finish(o, &f);
}

bool pv_form_aplinfo(const char *node, const char *storage, const char *tmpl, PvCreateCall *o)
{
	if (!o) return false;
	memset(o, 0, sizeof *o);
	if (!safe_seg(storage, 47) || !pv_tmpl_name_ok(tmpl) || !node_path(o, node, "aplinfo")) return false;
	snprintf(o->method, sizeof o->method, "POST");
	Form f = { o->form, sizeof o->form, 0, false };
	f_raw(&f, "storage=%s", storage);
	f_enc(&f, "template", tmpl);
	return finish(o, &f);
}



bool pv_gen_password(char *out, size_t n, PvRandFn rng, void *ctx)
{
	if (!out || n == 0) return false;
	memset(out, 0, n);
	if (!rng || n <= PV_PASS_LEN) return false;
	const unsigned alpha = (unsigned)(sizeof PV_PASS_ALPHABET - 1);
	const unsigned limit = 256u - 256u % alpha;
	unsigned char b[PV_PASS_LEN];
	int got = 0;
	for (int round = 0; round < 8 && got < PV_PASS_LEN; round++) {
		if (!rng(b, sizeof b, ctx)) break;
		for (size_t i = 0; i < sizeof b && got < PV_PASS_LEN; i++)
			if (b[i] < limit) out[got++] = PV_PASS_ALPHABET[b[i] % alpha];
	}
	pv_wipe(b, sizeof b);
	if (got < PV_PASS_LEN) { pv_wipe(out, n); return false; }
	out[PV_PASS_LEN] = 0;
	return true;
}
