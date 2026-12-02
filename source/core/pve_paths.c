// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "pve_paths.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

bool pv_safe_id(const char *s, size_t max)
{
	if (!s || !*s) return false;
	for (size_t i = 0; s[i]; i++) {
		char c = s[i];
		bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
		          c == '_' || c == '.' || c == '-';
		if (!ok || i >= max) return false;
	}
	return true;
}

bool pv_url_enc(const char *in, char *out, size_t n)
{
	static const char hex[] = "0123456789ABCDEF";
	size_t o = 0;
	if (!in || !out || n == 0) return false;
	for (; *in; in++) {
		unsigned char c = (unsigned char)*in;
		bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
		             c == '-' || c == '_' || c == '.' || c == '~';
		if (plain) {
			if (o + 1 >= n) return false;
			out[o++] = (char)c;
		} else {
			if (o + 3 >= n) return false;
			out[o++] = '%';
			out[o++] = hex[c >> 4];
			out[o++] = hex[c & 15];
		}
	}
	out[o] = 0;
	return true;
}


static bool seg_ok(const char *s, size_t len)
{
	if (len == 0 || len > 64) return false;
	char b[65];
	memcpy(b, s, len);
	b[len] = 0;
	return pv_safe_id(b, 64) && strcmp(b, ".") != 0 && strcmp(b, "..") != 0;
}

bool pv_path_guest(char *out, size_t n, const char *node, PvType t, int vmid, const char *suffix)
{
	if (!out || n == 0) return false;
	if (!node || strlen(node) > 31 || !seg_ok(node, strlen(node))) return false;
	if (vmid < 1 || vmid > 999999999) return false;
	if (suffix) {
		const char *p = suffix;
		for (;;) {
			const char *e = strchr(p, '/');
			size_t l = e ? (size_t)(e - p) : strlen(p);
			if (!seg_ok(p, l)) return false;
			if (!e) break;
			p = e + 1;
		}
	}
	int w = snprintf(out, n, "/api2/json/nodes/%s/%s/%d%s%s", node, t == PV_LXC ? "lxc" : "qemu", vmid,
	                 suffix ? "/" : "", suffix ? suffix : "");
	return w > 0 && (size_t)w < n;
}



bool pv_snap_name_ok(const char *s)
{
	if (!s) return false;
	size_t l = strlen(s);
	if (l < 2 || l > 40) return false;
	if (!((s[0] >= 'a' && s[0] <= 'z') || (s[0] >= 'A' && s[0] <= 'Z'))) return false;
	for (size_t i = 1; i < l; i++) {
		char c = s[i];
		bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
		if (!ok) return false;
	}
	return strcmp(s, "current") != 0 && strcmp(s, "vzdump") != 0;
}

bool pv_snap_autoname(uint32_t t, char *out, size_t n)
{
	if (!out || n == 0) return false;

	long z = (long)(t / 86400u) + 719468L;
	long era = z / 146097L;
	long doe = z - era * 146097L;
	long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	long y = yoe + era * 400;
	long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	long mp = (5 * doy + 2) / 153;
	long d = doy - (153 * mp + 2) / 5 + 1;
	long m = mp < 10 ? mp + 3 : mp - 9;
	if (m <= 2) y++;
	uint32_t s = t % 86400u;
	int w = snprintf(out, n, "pocketve-%04ld%02ld%02ld-%02u%02u%02u", y, m, d, (unsigned)(s / 3600u), (unsigned)(s / 60u % 60u),
	                 (unsigned)(s % 60u));
	return w > 0 && (size_t)w < n;
}

static bool form_set(PvCall *o, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static bool form_set(PvCall *o, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int w = vsnprintf(o->form, sizeof o->form, fmt, ap);
	va_end(ap);
	return w > 0 && (size_t)w < sizeof o->form;
}

bool pv_path_action(PvAction a, const PvActArgs *x, PvCall *o)
{
	if (!x || !o) return false;
	memset(o, 0, sizeof *o);
	snprintf(o->method, sizeof o->method, "POST");
	static const char *const VERB[] = { "start", "shutdown", "reboot", "stop", "suspend", "resume" };
	char suffix[64];
	switch (a) {
	case PVA_START: case PVA_SHUTDOWN: case PVA_REBOOT: case PVA_STOP: case PVA_SUSPEND: case PVA_RESUME:
		if ((a == PVA_SUSPEND || a == PVA_RESUME) && x->type != PV_QEMU) return false;
		snprintf(suffix, sizeof suffix, "status/%s", VERB[a]);
		return pv_path_guest(o->path, sizeof o->path, x->node, x->type, x->vmid, suffix);
	case PVA_SNAPSHOT:
		if (!pv_snap_name_ok(x->snap)) return false;
		return pv_path_guest(o->path, sizeof o->path, x->node, x->type, x->vmid, "snapshot") &&
		       form_set(o, "snapname=%s", x->snap);
	case PVA_ROLLBACK:
		if (!pv_snap_name_ok(x->snap)) return false;
		snprintf(suffix, sizeof suffix, "snapshot/%s/rollback", x->snap);
		return pv_path_guest(o->path, sizeof o->path, x->node, x->type, x->vmid, suffix);
	case PVA_SNAPDEL:
		if (!pv_snap_name_ok(x->snap)) return false;
		snprintf(o->method, sizeof o->method, "DELETE");
		snprintf(suffix, sizeof suffix, "snapshot/%s", x->snap);
		return pv_path_guest(o->path, sizeof o->path, x->node, x->type, x->vmid, suffix);
	case PVA_BACKUP: {
		if (!x->storage || strlen(x->storage) > 47 || !seg_ok(x->storage, strlen(x->storage))) return false;
		if (!x->node || strlen(x->node) > 31 || !seg_ok(x->node, strlen(x->node))) return false;
		if (x->vmid < 1 || x->vmid > 999999999) return false;
		int w = snprintf(o->path, sizeof o->path, "/api2/json/nodes/%s/vzdump", x->node);
		if (w <= 0 || (size_t)w >= sizeof o->path) return false;
		return form_set(o, "vmid=%d&storage=%s&mode=snapshot%s", x->vmid, x->storage, x->storagePbs ? "" : "&compress=zstd");
	}
	case PVA_MIGRATE:
		if (!x->target || !x->node || strlen(x->target) > 31 || !seg_ok(x->target, strlen(x->target))) return false;
		if (!strcmp(x->target, x->node)) return false;
		if (!pv_path_guest(o->path, sizeof o->path, x->node, x->type, x->vmid, "migrate")) return false;
		if (!x->running) return form_set(o, "target=%s", x->target);
		if (x->type == PV_QEMU) return form_set(o, "target=%s&online=1&with-local-disks=1", x->target);
		return form_set(o, "target=%s&restart=1", x->target);
	case PVA_DELETE:
		snprintf(o->method, sizeof o->method, "DELETE");
		if (!pv_path_guest(o->path, sizeof o->path, x->node, x->type, x->vmid, NULL)) return false;
		{
			size_t l = strlen(o->path);
			int w = snprintf(o->path + l, sizeof o->path - l, "?purge=1&destroy-unreferenced-disks=1");
			return w > 0 && (size_t)w < sizeof o->path - l;
		}
	default:
		return false;
	}
}



static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static int b64_val(char c)
{
	if (c >= 'A' && c <= 'Z') return c - 'A';
	if (c >= 'a' && c <= 'z') return c - 'a' + 26;
	if (c >= '0' && c <= '9') return c - '0' + 52;
	if (c == '+') return 62;
	if (c == '/') return 63;
	return -1;
}

bool pv_pin_format(const uint8_t sha[32], char out[PV_PIN_B64_LEN + 1])
{
	if (!sha || !out) return false;
	size_t o = 0;
	for (size_t i = 0; i < 32; i += 3) {
		uint32_t v = (uint32_t)sha[i] << 16;
		if (i + 1 < 32) v |= (uint32_t)sha[i + 1] << 8;
		if (i + 2 < 32) v |= sha[i + 2];
		out[o++] = B64[(v >> 18) & 63];
		out[o++] = B64[(v >> 12) & 63];
		out[o++] = i + 1 < 32 ? B64[(v >> 6) & 63] : '=';
		out[o++] = i + 2 < 32 ? B64[v & 63] : '=';
	}
	out[o] = 0;
	return o == PV_PIN_B64_LEN;
}

bool pv_pin_decode(const char *b64, uint8_t sha[32])
{
	if (!b64 || !sha) return false;
	for (size_t i = 0; i < PV_PIN_B64_LEN; i++)
		if (!b64[i]) return false;
	if (b64[PV_PIN_B64_LEN] != 0 || b64[43] != '=') return false;
	size_t o = 0;
	for (size_t i = 0; i < PV_PIN_B64_LEN; i += 4) {
		int a = b64_val(b64[i]), b = b64_val(b64[i + 1]), c = b64_val(b64[i + 2]);
		int d = i + 4 < PV_PIN_B64_LEN ? b64_val(b64[i + 3]) : 0;
		if (a < 0 || b < 0 || c < 0 || d < 0) return false;
		uint32_t v = (uint32_t)a << 18 | (uint32_t)b << 12 | (uint32_t)c << 6 | (uint32_t)d;
		sha[o++] = (uint8_t)(v >> 16);
		sha[o++] = (uint8_t)(v >> 8);
		if (i + 4 < PV_PIN_B64_LEN) sha[o++] = (uint8_t)v;
		else if (v & 0xFF) return false;
	}
	return o == 32;
}

bool pv_pin_valid(const char *b64)
{
	uint8_t tmp[32];
	return pv_pin_decode(b64, tmp);
}

bool pv_pin_curl(const char *b64, char *out, size_t n)
{
	if (!out || n == 0 || !pv_pin_valid(b64)) return false;
	int w = snprintf(out, n, "sha256//%s", b64);
	return w > 0 && (size_t)w < n;
}

static bool is_digit(char c) { return c >= '0' && c <= '9'; }
static bool is_hex(char c) { return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

static bool ipv4_ok(const char *h)
{
	int parts = 0;
	const char *p = h;
	for (;;) {
		int len = 0, v = 0;
		while (is_digit(p[len])) {
			v = v * 10 + (p[len] - '0');
			if (++len > 3) return false;
		}
		if (len == 0 || v > 255 || (len > 1 && p[0] == '0')) return false;
		parts++;
		p += len;
		if (*p == 0) break;
		if (*p != '.') return false;
		p++;
	}
	return parts == 4;
}

static bool ipv6_ok(const char *h, size_t len)
{

	if (len < 4 || len > 47 || h[0] != '[' || h[len - 1] != ']') return false;
	int colons = 0, dbl = 0;
	for (size_t i = 1; i + 1 < len; i++) {
		char c = h[i];
		if (c == ':') {
			colons++;
			if (h[i + 1] == ':') {
				dbl++;
				if (i + 2 < len && h[i + 2] == ':') return false;
			}
		} else if (!is_hex(c) && c != '.') {
			return false;
		}
	}
	return colons >= 2 && dbl <= 1;
}

bool pv_host_ok(const char *host)
{
	if (!host || !*host) return false;
	size_t len = 0;
	while (host[len] && len <= 253) len++;
	if (len > 253) return false;
	if (host[0] == '[') return ipv6_ok(host, len);

	bool numeric = true;
	for (size_t i = 0; i < len; i++)
		if (!is_digit(host[i]) && host[i] != '.') numeric = false;
	if (numeric) return ipv4_ok(host);

	size_t lab = 0;
	for (size_t i = 0; i < len; i++) {
		char c = host[i];
		if (c == '.') {
			if (lab == 0 || host[i - 1] == '-') return false;
			lab = 0;
			continue;
		}
		bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || is_digit(c) || c == '-';
		if (!ok) return false;
		if (c == '-' && lab == 0) return false;
		if (++lab > 63) return false;
	}
	return lab > 0 && host[len - 1] != '-';
}

bool pv_port_ok(int port) { return port >= 1 && port <= 65535; }

bool pv_req_path_ok(const char *path)
{
	if (!path || path[0] != '/' || path[1] == '/') return false;
	size_t i = 0;
	for (; path[i]; i++) {
		unsigned char c = (unsigned char)path[i];
		if (i >= 2048) return false;
		if (c <= 0x20 || c >= 0x7f || c == '#' || c == '\\') return false;
	}

	const char *q = strchr(path, '?');
	size_t end = q ? (size_t)(q - path) : i;
	for (size_t s = 0; s < end; s++) {
		if (path[s] != '/') continue;
		size_t l = 0;
		while (s + 1 + l < end && path[s + 1 + l] != '/') l++;
		if ((l == 1 && path[s + 1] == '.') || (l == 2 && path[s + 1] == '.' && path[s + 2] == '.')) return false;
	}
	return true;
}

bool pv_hdr_value_ok(const char *v, size_t max)
{
	if (!v || !*v) return false;
	for (size_t i = 0; v[i]; i++) {
		unsigned char c = (unsigned char)v[i];
		if (i >= max || c < 0x20 || c >= 0x7f) return false;
	}
	return true;
}

bool pv_https_url(char *out, size_t n, const char *host, int port, const char *path)
{
	if (!out || n == 0 || !pv_host_ok(host) || !pv_port_ok(port) || !pv_req_path_ok(path)) return false;
	int w = snprintf(out, n, "https://%s:%d%s", host, port, path);
	return w > 0 && (size_t)w < n;
}
