// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "json_safe.h"
#include "pve_term.h"
#include "pve_paths.h"
#include <jansson.h>
#include <stdio.h>
#include <string.h>

static bool base_path(const PvTermTarget *t, char *out, size_t n)
{
	if (!t || !out || !pv_safe_id(t->node, 63)) return false;
	if (t->nodeShell) {
		int k = snprintf(out, n, "/api2/json/nodes/%s", t->node);
		return k > 0 && (size_t)k < n;
	}
	return pv_path_guest(out, n, t->node, t->type, t->vmid, NULL);
}

static bool append(char *out, size_t n, const char *s)
{
	size_t l = strlen(out), k = strlen(s);
	if (l + k + 1 > n) return false;
	memcpy(out + l, s, k + 1);
	return true;
}

bool pvt_path_termproxy(const PvTermTarget *t, char *path, size_t pn, char *form, size_t fn)
{
	if (!form || !fn) return false;
	form[0] = 0;
	if (!base_path(t, path, pn) || !append(path, pn, "/termproxy")) return false;
	if (!t->nodeShell && t->type == PV_QEMU) {
		if (t->serial < 0 || t->serial > 3) return false;
		int k = snprintf(form, fn, "serial=serial%d", t->serial);
		if (k < 0 || (size_t)k >= fn) return false;
	}
	return true;
}

bool pvt_path_websocket(const PvTermTarget *t, const PvTermTicket *tk, char *out, size_t n)
{
	if (!tk || tk->port <= 0 || tk->port > 65535 || !tk->ticket[0]) return false;
	char enc[PVT_TICKET_MAX * 3 + 1];
	if (!pv_url_enc(tk->ticket, enc, sizeof enc)) return false;
	if (!base_path(t, out, n)) return false;
	char q[64];
	snprintf(q, sizeof q, "/vncwebsocket?port=%d&vncticket=", tk->port);
	if (!append(out, n, q) || !append(out, n, enc)) {
		out[0] = 0;
		return false;
	}
	return true;
}


static bool printable(const char *s, size_t max)
{
	size_t l = strlen(s);
	if (!l || l > max) return false;
	for (size_t i = 0; i < l; i++)
		if ((unsigned char)s[i] <= 0x20 || (unsigned char)s[i] >= 0x7F) return false;
	return true;
}

bool pvt_parse_ticket(const char *json, size_t len, PvTermTicket *out)
{
	if (!json || !out) return false;
	memset(out, 0, sizeof *out);
	json_t *root = pv_json_loadb(json, len, NULL);
	if (!root) return false;
	bool ok = false;
	json_t *d = json_object_get(root, "data");
	json_t *port = json_object_get(d, "port");
	const char *ticket = json_string_value(json_object_get(d, "ticket"));
	const char *user = json_string_value(json_object_get(d, "user"));
	long p = 0;
	if (json_is_integer(port)) {
		p = (long)json_integer_value(port);
	} else if (json_is_string(port)) {
		const char *s = json_string_value(port);
		if (!*s || strlen(s) > 5) goto done;
		for (; *s; s++) {
			if (*s < '0' || *s > '9') goto done;
			p = p * 10 + (*s - '0');
		}
	}
	if (p <= 0 || p > 65535 || !ticket || !user) goto done;
	if (!printable(ticket, sizeof out->ticket - 1) || !printable(user, sizeof out->user - 1)) goto done;
	out->port = (int)p;
	snprintf(out->ticket, sizeof out->ticket, "%s", ticket);
	snprintf(out->user, sizeof out->user, "%s", user);
	ok = true;
done:
	json_decref(root);
	if (!ok) memset(out, 0, sizeof *out);
	return ok;
}

size_t pvt_login(char *out, size_t cap, const char *user, const char *ticket)
{
	if (!out || !user || !ticket || !*user || !*ticket) return 0;
	int k = snprintf(out, cap, "%s:%s\n", user, ticket);
	if (k < 0 || (size_t)k >= cap) {
		if (cap) out[0] = 0;
		return 0;
	}
	return (size_t)k;
}

size_t pvt_input(uint8_t *out, size_t cap, const void *data, size_t n)
{
	if (!out || (n && !data)) return 0;
	char h[24];
	int k = snprintf(h, sizeof h, "0:%zu:", n);
	if (k < 0 || (size_t)k > cap || n > cap - (size_t)k) return 0;
	memcpy(out, h, (size_t)k);
	if (n) memcpy(out + k, data, n);
	return (size_t)k + n;
}

size_t pvt_resize(char *out, size_t cap, int cols, int rows)
{
	if (!out || cols < 1 || cols > 999 || rows < 1 || rows > 999) return 0;
	int k = snprintf(out, cap, "1:%d:%d:", cols, rows);
	return k > 0 && (size_t)k < cap ? (size_t)k : 0;
}

size_t pvt_keepalive(char *out, size_t cap)
{
	if (!out || cap < 2) return 0;
	out[0] = '2';
	out[1] = 0;
	return 1;
}

bool pvt_login_ok(const uint8_t *p, size_t n)
{
	return p && n >= 2 && p[0] == 'O' && p[1] == 'K';
}
