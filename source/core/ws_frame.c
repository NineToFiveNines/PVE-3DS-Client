// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "ws_frame.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

static bool known_op(int op)
{
	return op == WS_OP_CONT || op == WS_OP_TEXT || op == WS_OP_BIN || op == WS_OP_CLOSE || op == WS_OP_PING ||
	       op == WS_OP_PONG;
}

static bool is_control(int op) { return op >= 8; }

size_t ws_encode(uint8_t *out, size_t cap, int opcode, const uint8_t *p, size_t n, const uint8_t mask[4])
{
	if (!out || !mask || !known_op(opcode) || opcode == WS_OP_CONT || (n && !p)) return 0;
	if (is_control(opcode) && n > WS_MAX_CONTROL) return 0;
	size_t hdr = n < 126 ? 2 : n <= 0xFFFF ? 4 : 10;
	if (n > cap || hdr + 4 > cap - n) return 0;
	out[0] = (uint8_t)(0x80 | opcode);
	if (n < 126) {
		out[1] = (uint8_t)(0x80 | n);
	} else if (n <= 0xFFFF) {
		out[1] = 0x80 | 126;
		out[2] = (uint8_t)(n >> 8);
		out[3] = (uint8_t)n;
	} else {
		out[1] = 0x80 | 127;
		uint64_t v = (uint64_t)n;
		for (int i = 0; i < 8; i++) out[2 + i] = (uint8_t)(v >> (56 - 8 * i));
	}
	memcpy(out + hdr, mask, 4);
	uint8_t *d = out + hdr + 4;
	for (size_t i = 0; i < n; i++) d[i] = p[i] ^ mask[i & 3];
	return hdr + 4 + n;
}

int ws_decode_hdr(const uint8_t *in, size_t n, WsHdr *h)
{
	if (!in || !h) return -1;
	if (n < 2) return 0;
	int op = in[0] & 0x0F;
	if ((in[0] & 0x70) || !known_op(op)) return -1;
	if (in[1] & 0x80) return -1;
	bool fin = (in[0] & 0x80) != 0;
	uint64_t len = in[1] & 0x7F;
	size_t hdr = 2;
	if (len == 126) {
		if (n < 4) return 0;
		len = ((uint64_t)in[2] << 8) | in[3];
		hdr = 4;
	} else if (len == 127) {
		if (n < 10) return 0;
		if (in[2] & 0x80) return -1;
		len = 0;
		for (int i = 0; i < 8; i++) len = (len << 8) | in[2 + i];
		hdr = 10;
	}
	if (is_control(op) && (!fin || len > WS_MAX_CONTROL)) return -1;
	if (len > (uint64_t)SIZE_MAX / 2) return -1;
	h->opcode = op;
	h->fin = fin;
	h->hdr = hdr;
	h->len = (size_t)len;
	return 1;
}


static size_t utf8_cut(const char *s, size_t max)
{
	size_t l = strlen(s);
	if (l <= max) return l;
	while (max > 0 && ((unsigned char)s[max] & 0xC0) == 0x80) max--;
	return max;
}

size_t ws_close_payload(uint8_t out[WS_MAX_CONTROL], int code, const char *reason)
{
	out[0] = (uint8_t)(code >> 8);
	out[1] = (uint8_t)code;
	size_t r = reason ? utf8_cut(reason, WS_MAX_CONTROL - 2) : 0;
	if (r) memcpy(out + 2, reason, r);
	return 2 + r;
}

static bool wire_code_ok(int c)
{
	if (c >= 1000 && c <= 1003) return true;
	if (c >= 1007 && c <= 1014) return true;
	return c >= 3000 && c <= 4999;
}

bool ws_close_parse(const uint8_t *p, size_t n, int *code, char *reason, size_t rn)
{
	if (!code || !reason || !rn) return false;
	reason[0] = 0;
	if (n == 0) { *code = WS_CLOSE_NO_STATUS; return true; }
	if (n == 1 || !p) return false;
	int c = (p[0] << 8) | p[1];
	if (!wire_code_ok(c)) return false;
	*code = c;
	size_t k = 0;
	for (size_t i = 2; i < n && k + 1 < rn; i++) {
		unsigned char ch = p[i];
		reason[k++] = (char)(ch < 0x20 || ch == 0x7F ? '?' : ch);
	}
	reason[k] = 0;
	return true;
}



void ws_rx_init(WsRx *r, uint8_t *buf, size_t cap, uint8_t *msg, size_t msgCap)
{
	memset(r, 0, sizeof *r);
	r->buf = buf;
	r->cap = cap;
	r->msg = msg;
	r->msgCap = msgCap;
}

static void compact(WsRx *r)
{
	if (!r->off) return;
	memmove(r->buf, r->buf + r->off, r->len - r->off);
	r->len -= r->off;
	r->off = 0;
}

uint8_t *ws_rx_space(WsRx *r, size_t *room)
{
	compact(r);
	*room = r->cap - r->len;
	return r->buf + r->len;
}

void ws_rx_commit(WsRx *r, size_t n)
{
	if (n > r->cap - r->len) n = r->cap - r->len;
	r->len += n;
}

static int fail(WsEvent *ev, int code)
{
	ev->code = code;
	return -1;
}

int ws_rx_next(WsRx *r, WsEvent *ev)
{
	memset(ev, 0, sizeof *ev);
	for (;;) {
		const uint8_t *in = r->buf + r->off;
		size_t avail = r->len - r->off;
		WsHdr h;
		int d = ws_decode_hdr(in, avail, &h);
		if (d < 0) return fail(ev, WS_CLOSE_PROTOCOL);
		if (d == 0) return 0;
		if (h.len > r->cap - h.hdr) return fail(ev, WS_CLOSE_TOO_BIG);
		if (avail < h.hdr + h.len) return 0;
		const uint8_t *p = in + h.hdr;
		r->off += h.hdr + h.len;

		switch (h.opcode) {
		case WS_OP_PING:
		case WS_OP_PONG:
			ev->type = h.opcode == WS_OP_PING ? WSE_PING : WSE_PONG;
			ev->p = p;
			ev->n = h.len;
			return 1;
		case WS_OP_CLOSE:
			ev->type = WSE_CLOSE;
			if (!ws_close_parse(p, h.len, &ev->code, ev->reason, sizeof ev->reason)) return fail(ev, WS_CLOSE_PROTOCOL);
			return 1;
		case WS_OP_CONT:
			if (!r->inMsg) return fail(ev, WS_CLOSE_PROTOCOL);
			if (h.len > r->msgCap - r->msgLen) return fail(ev, WS_CLOSE_TOO_BIG);
			memcpy(r->msg + r->msgLen, p, h.len);
			r->msgLen += h.len;
			if (!h.fin) continue;
			r->inMsg = false;
			ev->type = WSE_DATA;
			ev->opcode = r->msgOp;
			ev->p = r->msg;
			ev->n = r->msgLen;
			return 1;
		default:
			if (r->inMsg) return fail(ev, WS_CLOSE_PROTOCOL);
			if (h.fin) {
				ev->type = WSE_DATA;
				ev->opcode = h.opcode;
				ev->p = p;
				ev->n = h.len;
				return 1;
			}
			if (h.len > r->msgCap) return fail(ev, WS_CLOSE_TOO_BIG);
			memcpy(r->msg, p, h.len);
			r->msgLen = h.len;
			r->msgOp = h.opcode;
			r->inMsg = true;
			continue;
		}
	}
}



static bool line_ok(const char *s)
{
	for (; *s; s++) {
		unsigned char c = (unsigned char)*s;
		if (c < 0x20 || c >= 0x7F) return false;
	}
	return true;
}

static bool token_ok(const char *s)
{
	if (!*s) return false;
	for (; *s; s++) {
		unsigned char c = (unsigned char)*s;
		if (c <= 0x20 || c >= 0x7F) return false;
	}
	return true;
}

size_t ws_upgrade_request(char *out, size_t cap, const char *host, int port, const char *path, const char *key,
                          const char *extraHeader)
{
	if (!out || !host || !path || !key || !token_ok(host) || !token_ok(path) || path[0] != '/' || !token_ok(key)) return 0;
	if (port <= 0 || port > 65535) return 0;
	if (extraHeader && (!line_ok(extraHeader) || !strchr(extraHeader, ':'))) return 0;
	int n = snprintf(out, cap,
	                 "GET %s HTTP/1.1\r\nHost: %s:%d\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
	                 "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Protocol: binary\r\n%s%s\r\n",
	                 path, host, port, key, extraHeader ? extraHeader : "", extraHeader ? "\r\n" : "");
	if (n < 0 || (size_t)n >= cap) {
		if (cap) out[0] = 0;
		return 0;
	}
	return (size_t)n;
}

bool ws_accept_input(const char *key, char *out, size_t n)
{
	if (!key || !out) return false;
	int k = snprintf(out, n, "%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", key);
	return k > 0 && (size_t)k < n;
}

static bool ieq_prefix(const char *a, const char *pfx, size_t al)
{
	size_t l = strlen(pfx);
	if (al < l) return false;
	for (size_t i = 0; i < l; i++)
		if (tolower((unsigned char)a[i]) != tolower((unsigned char)pfx[i])) return false;
	return true;
}


static bool icontains(const char *s, size_t n, const char *w)
{
	size_t l = strlen(w);
	for (size_t i = 0; i + l <= n; i++)
		if (ieq_prefix(s + i, w, n - i)) return true;
	return false;
}

int ws_upgrade_check(const char *resp, size_t n, const char *accept, size_t *hdrLen, int *status)
{
	if (status) *status = 0;
	if (!resp || !accept || !hdrLen) return -1;
	size_t end = 0;
	for (size_t i = 0; i + 3 < n; i++)
		if (resp[i] == '\r' && resp[i + 1] == '\n' && resp[i + 2] == '\r' && resp[i + 3] == '\n') { end = i + 4; break; }
	if (!end) return n > 8192 ? -1 : 0;

	if (end < 13 || strncmp(resp, "HTTP/1.1 ", 9)) return -1;
	int st = 0;
	for (int i = 9; i < 12; i++) {
		if (resp[i] < '0' || resp[i] > '9') return -1;
		st = st * 10 + (resp[i] - '0');
	}
	if (resp[12] != ' ' && resp[12] != '\r') return -1;
	if (status) *status = st;
	if (st != 101) return -1;
	bool up = false, conn = false, acc = false;
	size_t i = 0;
	while (i < end) {
		size_t j = i;
		while (j + 1 < end && !(resp[j] == '\r' && resp[j + 1] == '\n')) j++;
		const char *l = resp + i;
		size_t ll = j - i;
		const char *colon = memchr(l, ':', ll);
		if (colon) {
			const char *v = colon + 1;
			while (v < l + ll && *v == ' ') v++;
			size_t vl = (size_t)(l + ll - v);
			while (vl && v[vl - 1] == ' ') vl--;
			if (ieq_prefix(l, "upgrade:", ll)) up = vl == 9 && ieq_prefix(v, "websocket", vl);
			else if (ieq_prefix(l, "connection:", ll)) conn = icontains(v, vl, "upgrade");
			else if (ieq_prefix(l, "sec-websocket-accept:", ll)) acc = vl == strlen(accept) && !memcmp(v, accept, vl);
		}
		i = j + 2;
	}
	if (!up || !conn || !acc) return -1;
	*hdrLen = end;
	return 1;
}
