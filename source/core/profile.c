// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#include "json_safe.h"
#include "profile.h"
#include "pve_paths.h"
#include <jansson.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_FILE   (64 * 1024)
#define SEALED_MAX 256
#define QR_MAX     512

void pv_wipe(void *p, size_t n)
{
	volatile unsigned char *v = p;
	while (n--) *v++ = 0;
}



static bool printable_ascii(char c) { return c > 0x20 && c < 0x7f; }

bool profile_token_id_ok(const char *s)
{
	if (!s) return false;
	size_t n = strlen(s);
	if (n == 0 || n >= sizeof ((PvProfile *)0)->tokenId) return false;
	const char *at = NULL, *bang = NULL;
	for (const char *c = s; *c; c++) {
		bool plain = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') ||
		             strchr("._-+~", *c);
		if (!plain && *c != '@' && *c != '!') return false;
		if (*c == '@') { if (at || bang) return false; at = c; }
		if (*c == '!') { if (bang || !at) return false; bang = c; }
	}
	return at && bang && at > s && bang > at + 1 && bang[1] != 0;
}

bool profile_secret_ok(const char *s)
{
	if (!s) return false;
	size_t n = strlen(s);
	if (n == 0 || n >= sizeof ((PvProfile *)0)->secret) return false;
	for (; *s; s++)
		if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '-')) return false;
	return true;
}

bool profile_name_ok(const char *s)
{
	if (!s) return false;
	size_t n = strlen(s);
	if (n == 0 || n >= sizeof ((PvProfile *)0)->name) return false;
	for (; *s; s++)
		if ((unsigned char)*s < 0x20 || *s == 0x7f) return false;
	return true;
}

static bool user_ok(const char *s)
{
	size_t n = strlen(s);
	if (n >= sizeof ((PvProfile *)0)->user) return false;
	for (; *s; s++)
		if (!printable_ascii(*s)) return false;
	return true;
}

static bool bounded(const char *s, size_t cap) { return memchr(s, 0, cap) != NULL; }

bool profile_valid(const PvProfile *p)
{
	if (!p) return false;

	if (!bounded(p->name, sizeof p->name) || !bounded(p->host, sizeof p->host) ||
	    !bounded(p->tokenId, sizeof p->tokenId) || !bounded(p->secret, sizeof p->secret) ||
	    !bounded(p->pin, sizeof p->pin) || !bounded(p->user, sizeof p->user))
		return false;
	return profile_name_ok(p->name) && pv_host_ok(p->host) && pv_port_ok(p->port) &&
	       profile_token_id_ok(p->tokenId) && pv_pin_valid(p->pin) && user_ok(p->user) &&
	       (p->secret[0] == 0 || profile_secret_ok(p->secret));
}

bool profile_auth_header(const PvProfile *p, char *out, size_t n)
{
	if (!p || !out || n == 0) return false;
	out[0] = 0;
	if (!profile_token_id_ok(p->tokenId) || !profile_secret_ok(p->secret)) return false;

	int w = p->pbs ? snprintf(out, n, "PBSAPIToken=%s:%s", p->tokenId, p->secret)
	               : snprintf(out, n, "PVEAPIToken=%s=%s", p->tokenId, p->secret);
	if (w < 0 || (size_t)w >= n) { pv_wipe(out, n); return false; }
	return true;
}


static bool copy_str(char *dst, size_t cap, const char *src)
{
	size_t l = strlen(src);
	if (l >= cap) { dst[0] = 0; return false; }
	memcpy(dst, src, l + 1);
	return true;
}


static void user_from_token(PvProfile *p)
{
	const char *bang = strchr(p->tokenId, '!');
	size_t l = bang ? (size_t)(bang - p->tokenId) : 0;
	if (l >= sizeof p->user) l = 0;
	memcpy(p->user, p->tokenId, l);
	p->user[l] = 0;
}


static void name_from_host(PvProfile *p)
{
	size_t l = strlen(p->host);
	if (l >= sizeof p->name) l = sizeof p->name - 1;
	memcpy(p->name, p->host, l);
	p->name[l] = 0;
}



static bool store_readable(const char *path);

static bool write_all(const char *path, const char *data, size_t len)
{
	FILE *f = fopen(path, "wb");
	if (!f) return false;
	bool ok = fwrite(data, 1, len, f) == len;
	if (fflush(f) != 0) ok = false;
	if (fclose(f) != 0) ok = false;
	return ok;
}



static bool replace_file(const char *tmp, const char *path)
{
	if (rename(tmp, path) == 0) return true;
	char bak[512];
	int w = snprintf(bak, sizeof bak, "%s.bak", path);
	if (w < 0 || (size_t)w >= sizeof bak) return false;
	remove(bak);
	if (rename(path, bak) != 0) return false;
	if (rename(tmp, path) != 0) {
		rename(bak, path);
		return false;
	}
	remove(bak);
	return true;
}

bool profile_seal_ctx(const PvProfile *p, char *out, size_t n)
{
	int w = snprintf(out, n, "%s\x1f%s\x1f%d\x1f%s\x1f%s", p->pbs ? "pbs" : "pve", p->host, p->port, p->tokenId, p->pin);
	return w > 0 && (size_t)w < n;
}

bool profile_qr_repins(const PvProfile *stored, const PvProfile *qr)
{
	return stored && qr && strcmp(stored->pin, qr->pin) != 0;
}


static void norm_host(const char *h, char *out, size_t n)
{
	size_t o = 0;
	for (; *h && o + 1 < n; h++) {
		if (*h == '[' || *h == ']') continue;
		out[o++] = (*h >= 'A' && *h <= 'Z') ? (char)(*h + 32) : *h;
	}
	while (o > 0 && out[o - 1] == '.') o--;
	out[o] = 0;
}

bool profile_same_server(const PvProfile *a, const PvProfile *b)
{
	char x[80], y[80];
	if (!a || !b || a->port != b->port) return false;
	norm_host(a->host, x, sizeof x);
	norm_host(b->host, y, sizeof y);
	return x[0] && !strcmp(x, y);
}

int profile_qr_pin_conflict(const PvProfile *arr, int n, const PvProfile *qr)
{
	if (!arr || !qr) return -1;
	for (int i = 0; i < n; i++)
		if (profile_same_server(&arr[i], qr) && strcmp(arr[i].pin, qr->pin) != 0) return i;
	return -1;
}

bool profiles_save(const char *path, const PvProfile *p, int n, SealFn seal)
{
	if (!path || !seal || n < 0 || n > PV_MAX_PROFILES || (n > 0 && !p)) return false;
	for (int i = 0; i < n; i++)
		if (!profile_valid(&p[i])) return false;

	if (!store_readable(path)) return false;

	char tmp[512];
	int w = snprintf(tmp, sizeof tmp, "%s.tmp", path);
	if (w < 0 || (size_t)w >= sizeof tmp) return false;

	bool ok = false;
	char sealed[SEALED_MAX];
	char *text = NULL;
	json_t *root = json_object(), *arr = json_array();
	if (!root || !arr || json_object_set_new(root, "v", json_integer(1)) != 0 ||
	    json_object_set(root, "profiles", arr) != 0)
		goto done;

	for (int i = 0; i < n; i++) {
		sealed[0] = 0;
		char ctx[320];
		if (!profile_seal_ctx(&p[i], ctx, sizeof ctx)) goto done;
		if (p[i].secret[0] && (!seal(p[i].secret, ctx, sealed, sizeof sealed) || !bounded(sealed, sizeof sealed) ||
		                       !sealed[0] || strstr(sealed, p[i].secret)))
			goto done;
		json_t *o = json_object();
		if (!o || json_array_append_new(arr, o) != 0) { json_decref(o); goto done; }
		if (json_object_set_new(o, "name", json_string(p[i].name)) ||
		    json_object_set_new(o, "host", json_string(p[i].host)) ||
		    json_object_set_new(o, "port", json_integer(p[i].port)) ||
		    json_object_set_new(o, "tokenId", json_string(p[i].tokenId)) ||
		    json_object_set_new(o, "secret", json_string(sealed)) ||
		    json_object_set_new(o, "pin", json_string(p[i].pin)) ||
		    json_object_set_new(o, "user", json_string(p[i].user)) ||
		    json_object_set_new(o, "askPassword", json_boolean(p[i].askPassword)) ||
		    json_object_set_new(o, "kind", json_string(p[i].pbs ? "pbs" : "pve")))
			goto done;
	}

	text = json_dumps(root, JSON_INDENT(1) | JSON_PRESERVE_ORDER);
	if (!text) goto done;
	if (!write_all(tmp, text, strlen(text))) { remove(tmp); goto done; }
	if (!replace_file(tmp, path)) { remove(tmp); goto done; }
	ok = true;

done:
	pv_wipe(sealed, sizeof sealed);
	if (text) { pv_wipe(text, strlen(text)); free(text); }
	json_decref(arr);
	json_decref(root);
	return ok;
}



static void get_str(json_t *o, const char *k, char *dst, size_t cap)
{
	const char *s = json_string_value(json_object_get(o, k));
	if (!s || !copy_str(dst, cap, s)) dst[0] = 0;
}

static char *read_file(const char *path, size_t *len, bool *missing)
{
	*missing = false;
	FILE *f = fopen(path, "rb");
	if (!f) { *missing = true; return NULL; }
	char *buf = malloc(MAX_FILE + 1);
	size_t n = buf ? fread(buf, 1, MAX_FILE + 1, f) : 0;
	bool err = ferror(f) != 0;
	fclose(f);
	if (!buf || err || n > MAX_FILE) { free(buf); return NULL; }
	buf[n] = 0;
	*len = n;
	return buf;
}

#define LOAD_MISSING (-2)
#define LOAD_BAD     (-1)



static int load_one(const char *file, PvProfile *p, int max, OpenFn open, bool *upgrade)
{
	size_t len = 0;
	bool missing = false;
	char *buf = read_file(file, &len, &missing);
	if (!buf) return missing ? LOAD_MISSING : LOAD_BAD;

	json_error_t je;
	json_t *root = pv_json_loadb(buf, len, &je);
	pv_wipe(buf, len);
	free(buf);
	json_t *arr = json_object_get(root, "profiles");
	if (!root || !json_is_object(root) || !json_is_array(arr)) { json_decref(root); return LOAD_BAD; }
	if (!p) { json_decref(root); return 0; }

	int count = 0;
	size_t i;
	json_t *o;
	json_array_foreach(arr, i, o) {
		if (count >= max) break;
		if (!json_is_object(o)) continue;
		PvProfile *d = &p[count];
		memset(d, 0, sizeof *d);
		get_str(o, "name", d->name, sizeof d->name);
		get_str(o, "host", d->host, sizeof d->host);
		get_str(o, "tokenId", d->tokenId, sizeof d->tokenId);
		get_str(o, "pin", d->pin, sizeof d->pin);
		get_str(o, "user", d->user, sizeof d->user);
		json_t *port = json_object_get(o, "port");
		d->port = json_is_integer(port) && json_integer_value(port) > 0 && json_integer_value(port) < 65536
		          ? (int)json_integer_value(port) : 0;
		d->askPassword = json_is_true(json_object_get(o, "askPassword"));

		const char *kind = json_string_value(json_object_get(o, "kind"));
		d->pbs = kind && !strcmp(kind, "pbs");
		if (!d->name[0]) name_from_host(d);

		const char *sealed = json_string_value(json_object_get(o, "secret"));
		if (sealed && sealed[0] && open && strlen(sealed) < SEALED_MAX) {
			char ctx[320];
			bool legacy = !strncmp(sealed, "v1:", 3);
			if (legacy && upgrade) *upgrade = true;
			if (legacy || !profile_seal_ctx(d, ctx, sizeof ctx) || !open(sealed, ctx, d->secret, sizeof d->secret) || !bounded(d->secret, sizeof d->secret) ||
			    !profile_secret_ok(d->secret))
				pv_wipe(d->secret, sizeof d->secret);
		}
		if (!profile_valid(d)) { pv_wipe(d, sizeof *d); continue; }
		count++;
	}
	json_decref(root);
	return count;
}

static bool bak_name(const char *path, char *out, size_t n)
{
	int w = snprintf(out, n, "%s.bak", path);
	return w > 0 && (size_t)w < n;
}


static int load_store(const char *path, PvProfile *p, int max, OpenFn open, bool *upgrade)
{
	int r = load_one(path, p, max, open, upgrade);
	if (r >= 0) return r;
	char bak[512];
	int b = bak_name(path, bak, sizeof bak) ? load_one(bak, p, max, open, upgrade) : LOAD_BAD;
	if (b >= 0) return b;
	return r == LOAD_MISSING && b == LOAD_MISSING ? 0 : -1;
}

int profiles_load_ex(const char *path, PvProfile *p, int max, OpenFn open, bool *upgrade)
{
	if (upgrade) *upgrade = false;
	if (!path || !p || max < 0) return -1;
	if (max > PV_MAX_PROFILES) max = PV_MAX_PROFILES;
	return load_store(path, p, max, open, upgrade);
}

int profiles_load(const char *path, PvProfile *p, int max, OpenFn open)
{
	return profiles_load_ex(path, p, max, open, NULL);
}

static bool store_readable(const char *path) { return load_store(path, NULL, 0, NULL, NULL) >= 0; }

bool profiles_quarantine(const char *path, long stamp, char *movedTo, size_t n)
{
	if (!path || !movedTo || n == 0) return false;
	movedTo[0] = 0;
	if (store_readable(path)) return false;
	char bak[512], dst[560];
	if (!bak_name(path, bak, sizeof bak)) return false;
	bool moved = false, ok = true;
	const char *src[2] = { bak, path };
	for (int i = 0; i < 2; i++) {
		FILE *f = fopen(src[i], "rb");
		if (!f) continue;
		fclose(f);
		int w = snprintf(dst, sizeof dst, "%s.corrupt-%ld", src[i], stamp);
		if (w < 0 || (size_t)w >= sizeof dst || rename(src[i], dst) != 0) { ok = false; continue; }
		moved = true;
		snprintf(movedTo, n, "%s", dst);
	}
	return moved && ok;
}



static int hexval(char c)
{
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}


static bool pct_decode(const char *s, const char *e, char *dst, size_t cap)
{
	size_t o = 0;
	while (s < e) {
		char c = *s;
		if (c == '%') {
			if (e - s < 3) return false;
			int h = hexval(s[1]), l = hexval(s[2]);
			if (h < 0 || l < 0) return false;
			c = (char)(h * 16 + l);
			s += 3;
		} else {
			s++;
		}
		if (!printable_ascii(c) || o + 1 >= cap) return false;
		dst[o++] = c;
	}
	dst[o] = 0;
	return true;
}

static bool parse_port(const char *s, int *out)
{
	size_t n = strlen(s);
	if (n == 0 || n > 5) return false;
	int v = 0;
	for (; *s; s++) {
		if (*s < '0' || *s > '9') return false;
		v = v * 10 + (*s - '0');
	}
	if (!pv_port_ok(v)) return false;
	*out = v;
	return true;
}

bool profile_from_qr(const char *text, PvProfile *out)
{
	static const char prefix[] = "pocketve://v1?";
	if (!out) return false;
	memset(out, 0, sizeof *out);
	if (!text || strncmp(text, prefix, sizeof prefix - 1) != 0) return false;
	size_t tl = strlen(text);
	if (tl > QR_MAX) return false;

	char port[8] = "", val[128];
	unsigned seen = 0;
	bool ok = true;
	const char *s = text + sizeof prefix - 1, *end = text + tl;
	while (ok && s < end) {
		const char *amp = memchr(s, '&', (size_t)(end - s));
		const char *pe = amp ? amp : end;
		const char *eq = memchr(s, '=', (size_t)(pe - s));
		if (!eq || eq == s) { ok = false; break; }
		size_t kl = (size_t)(eq - s);
		const char *keys = "hptsfk", *k = (kl == 1) ? strchr(keys, *s) : NULL;
		if (k && *k) {
			unsigned bit = 1u << (k - keys);
			if (seen & bit) { ok = false; break; }
			seen |= bit;
			if (!pct_decode(eq + 1, pe, val, sizeof val)) { ok = false; break; }
			switch (*k) {
			case 'h': ok = copy_str(out->host, sizeof out->host, val); break;
			case 'p': ok = copy_str(port, sizeof port, val); break;
			case 't': ok = copy_str(out->tokenId, sizeof out->tokenId, val); break;
			case 's': ok = copy_str(out->secret, sizeof out->secret, val); break;
			case 'f': ok = copy_str(out->pin, sizeof out->pin, val); break;
			case 'k':
				out->pbs = !strcmp(val, "pbs");
				ok = out->pbs || !strcmp(val, "pve");
				break;
			}
		} else {

			for (const char *c = s; c < pe; c++)
				if (!printable_ascii(*c) || *c == '#') { ok = false; break; }
		}
		if (!amp) break;
		s = amp + 1;
		if (s == end) ok = false;
	}
	pv_wipe(val, sizeof val);

	ok = ok && (seen & 0x1Fu) == 0x1Fu && parse_port(port, &out->port) && pv_host_ok(out->host) &&
	     profile_token_id_ok(out->tokenId) && profile_secret_ok(out->secret) && pv_pin_valid(out->pin);
	if (!ok) { pv_wipe(out, sizeof *out); return false; }
	user_from_token(out);
	name_from_host(out);
	return profile_valid(out) || (pv_wipe(out, sizeof *out), false);
}
