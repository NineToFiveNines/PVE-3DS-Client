// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "ws.h"
#include "ws_frame.h"

#include <3ds.h>
#include <curl/curl.h>
#include <mbedtls/base64.h>
#include <mbedtls/sha1.h>

#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RX_CAP       (WS_MAX_HDR + WS_MAX_FRAME)
#define MSG_CAP      WS_MAX_FRAME
#define TX_MAX       16384
#define OPEN_MS      10000
#define SEND_MS      5000
#define CLOSE_WAIT_MS 1000

struct PvWs {
	CURL         *h;
	curl_socket_t fd;
	WsRx          rx;
	uint8_t      *rbuf, *mbuf, *tbuf;
	const uint8_t *pend;
	size_t        pendN;
	bool          ended, sentClose;
	int           code;
	char          why[124];
};

static void wipe(void *p, size_t n)
{
	volatile unsigned char *v = p;
	while (n--) *v++ = 0;
}

static void end(PvWs *w, int code, const char *why)
{
	if (w->ended) return;
	w->ended = true;
	w->code = code;
	snprintf(w->why, sizeof w->why, "%s", why ? why : "");
}

static int wait_fd(PvWs *w, short ev, int ms)
{
	if (ms < 0) ms = 0;
	struct pollfd p = { .fd = (int)w->fd, .events = ev, .revents = 0 };
	int n = poll(&p, 1, ms);
	if (n < 0) return errno == EINTR ? 0 : -1;
	return n;
}


static bool send_all(PvWs *w, const uint8_t *p, size_t n, int ms)
{
	u64 deadline = osGetTime() + (u64)ms;
	while (n) {
		size_t sent = 0;
		CURLcode rc = curl_easy_send(w->h, p, n, &sent);
		if (rc == CURLE_OK) {
			p += sent;
			n -= sent;
			continue;
		}
		if (rc != CURLE_AGAIN) { end(w, WS_CLOSE_ABNORMAL, curl_easy_strerror(rc)); return false; }
		u64 now = osGetTime();
		if (now >= deadline || wait_fd(w, POLLOUT, (int)(deadline - now)) < 0) {
			end(w, WS_CLOSE_ABNORMAL, "send timeout");
			return false;
		}
	}
	return true;
}


static int fill(PvWs *w, int ms)
{
	size_t room;
	uint8_t *dst = ws_rx_space(&w->rx, &room);
	if (!room) { end(w, WS_CLOSE_TOO_BIG, "frame too large"); return -1; }
	u64 deadline = osGetTime() + (u64)(ms < 0 ? 0 : ms);
	for (;;) {
		size_t got = 0;

		CURLcode rc = curl_easy_recv(w->h, dst, room, &got);
		if (rc == CURLE_OK) {
			if (!got) { end(w, WS_CLOSE_ABNORMAL, "connection closed"); return -1; }
			ws_rx_commit(&w->rx, got);
			return 1;
		}
		if (rc != CURLE_AGAIN) { end(w, WS_CLOSE_ABNORMAL, curl_easy_strerror(rc)); return -1; }
		u64 now = osGetTime();
		if (now >= deadline) return 0;
		int p = wait_fd(w, POLLIN, (int)(deadline - now));
		if (p < 0) { end(w, WS_CLOSE_ABNORMAL, "poll failed"); return -1; }
		if (p == 0) return 0;
	}
}

static bool send_frame(PvWs *w, int op, const void *p, size_t n)
{
	if (w->ended && op != WS_OP_CLOSE) return false;
	if (n > TX_MAX) return false;
	uint8_t mask[4];
	if (!http_random(mask, sizeof mask)) {
		end(w, WS_CLOSE_ABNORMAL, "rng");
		return false;
	}
	size_t len = ws_encode(w->tbuf, TX_MAX + WS_MAX_HDR, op, p, n, mask);
	if (!len) return false;
	bool ok = send_all(w, w->tbuf, len, SEND_MS);
	wipe(w->tbuf, len);
	return ok;
}

static void free_ws(PvWs *w)
{
	if (!w) return;
	if (w->h) http_tunnel_close(w->h);
	if (w->rbuf) { wipe(w->rbuf, RX_CAP); free(w->rbuf); }
	if (w->mbuf) { wipe(w->mbuf, MSG_CAP); free(w->mbuf); }
	if (w->tbuf) free(w->tbuf);
	wipe(w, sizeof *w);
	free(w);
}


static bool expected_accept(const char *key, char out[40])
{
	char in[96];
	unsigned char dig[20];
	size_t ol = 0;
	if (!ws_accept_input(key, in, sizeof in)) return false;
	if (mbedtls_sha1_ret((const unsigned char *)in, strlen(in), dig) != 0) return false;
	if (mbedtls_base64_encode((unsigned char *)out, 40, &ol, dig, sizeof dig) != 0) return false;
	out[ol] = 0;
	return true;
}

PvWs *ws_open_ex(PvConn *base, const char *path, char *err, size_t en)
{
	char dummy[8];
	if (!err || !en) { err = dummy; en = sizeof dummy; }
	err[0] = 0;
	if (!base || !path) { snprintf(err, en, "ws:args"); return NULL; }
	PvWs *w = calloc(1, sizeof *w);
	if (!w) { snprintf(err, en, "net:nomem"); return NULL; }
	w->rbuf = malloc(RX_CAP);
	w->mbuf = malloc(MSG_CAP);
	w->tbuf = malloc(TX_MAX + WS_MAX_HDR);
	if (!w->rbuf || !w->mbuf || !w->tbuf) { snprintf(err, en, "net:nomem"); goto fail; }
	ws_rx_init(&w->rx, w->rbuf, RX_CAP, w->mbuf, MSG_CAP);

	w->h = http_tunnel_open(base, err, en);
	if (!w->h) goto fail;
	curl_socket_t fd = CURL_SOCKET_BAD;
	if (curl_easy_getinfo(w->h, CURLINFO_ACTIVESOCKET, &fd) != CURLE_OK || fd == CURL_SOCKET_BAD) {
		snprintf(err, en, "net:socket");
		goto fail;
	}
	w->fd = fd;


	unsigned char raw[16];
	char key[32], accept[40], host[256], auth[600];
	size_t kl = 0;
	int port = 0;
	if (!http_random(raw, sizeof raw) || mbedtls_base64_encode((unsigned char *)key, sizeof key, &kl, raw, sizeof raw) != 0) {
		snprintf(err, en, "tls:rng");
		goto fail;
	}
	key[kl] = 0;
	if (!expected_accept(key, accept) || !http_endpoint(base, host, sizeof host, &port)) {
		snprintf(err, en, "ws:setup");
		goto fail;
	}
	bool haveAuth = http_auth_line(base, auth, sizeof auth);
	char *req = malloc(4096);
	size_t rl = req ? ws_upgrade_request(req, 4096, host, port, path, key, haveAuth ? auth : NULL) : 0;
	wipe(auth, sizeof auth);
	if (!rl) {
		if (req) free(req);
		snprintf(err, en, "ws:request");
		goto fail;
	}
	bool sent = send_all(w, (const uint8_t *)req, rl, SEND_MS);
	wipe(req, 4096);
	free(req);
	if (!sent) { snprintf(err, en, "net:send %s", w->why); goto fail; }


	u64 deadline = osGetTime() + OPEN_MS;
	for (;;) {
		size_t hl = 0;
		int st = 0;
		int c = ws_upgrade_check((const char *)w->rx.buf, w->rx.len, accept, &hl, &st);
		if (c == 1) { w->rx.off = hl; break; }
		if (c < 0) {
			if (st == 401 || st == 403) snprintf(err, en, "ws:auth %d", st);
			else if (st) snprintf(err, en, "ws:http %d", st);
			else snprintf(err, en, "ws:handshake");
			goto fail;
		}
		u64 now = osGetTime();
		if (now >= deadline) { snprintf(err, en, "net:timeout"); goto fail; }
		int f = fill(w, (int)(deadline - now));
		if (f < 0) { snprintf(err, en, "net:closed %s", w->why); goto fail; }
	}
	return w;

fail:
	free_ws(w);
	return NULL;
}

PvWs *ws_open(PvConn *base, const char *path) { return ws_open_ex(base, path, NULL, 0); }

int ws_recv(PvWs *w, uint8_t *buf, size_t cap, int timeoutMs)
{
	if (!w || !buf || !cap) return WS_CLOSED;
	u64 deadline = osGetTime() + (u64)(timeoutMs < 0 ? 0 : timeoutMs);
	for (;;) {
		if (w->pendN) {
			size_t k = w->pendN < cap ? w->pendN : cap;
			if (k > 0x7FFFFFFF) k = 0x7FFFFFFF;
			memcpy(buf, w->pend, k);
			w->pend += k;
			w->pendN -= k;
			return (int)k;
		}
		if (w->ended) return WS_CLOSED;
		WsEvent ev;
		int r = ws_rx_next(&w->rx, &ev);
		if (r < 0) {
			uint8_t pl[WS_MAX_CONTROL];
			size_t n = ws_close_payload(pl, ev.code, "");
			send_frame(w, WS_OP_CLOSE, pl, n);
			w->sentClose = true;
			end(w, ev.code, ev.code == WS_CLOSE_TOO_BIG ? "message too large" : "protocol error");
			return WS_CLOSED;
		}
		if (r == 1) {
			switch (ev.type) {
			case WSE_DATA:
				w->pend = ev.p;
				w->pendN = ev.n;
				continue;
			case WSE_PING:
				send_frame(w, WS_OP_PONG, ev.p, ev.n);
				continue;
			case WSE_PONG:
				continue;
			case WSE_CLOSE: {
				if (!w->sentClose) {
					uint8_t pl[WS_MAX_CONTROL];
					size_t n = ev.code == WS_CLOSE_NO_STATUS ? 0 : ws_close_payload(pl, ev.code, "");
					send_frame(w, WS_OP_CLOSE, pl, n);
					w->sentClose = true;
				}
				end(w, ev.code, ev.reason);
				return WS_CLOSED;
			}
			}
			continue;
		}
		u64 now = osGetTime();
		int left = now >= deadline ? 0 : (int)(deadline - now);
		int f = fill(w, left);
		if (f < 0) return WS_CLOSED;
		if (f == 0) return 0;
	}
}

bool ws_send(PvWs *w, int op, const void *p, size_t n)
{
	if (!w || (op != WS_OP_TEXT && op != WS_OP_BIN && op != WS_OP_PING)) return false;
	return send_frame(w, op, p, n);
}

void ws_close(PvWs *w, int code)
{
	if (!w) return;
	if (!w->ended && !w->sentClose) {
		uint8_t pl[WS_MAX_CONTROL];
		size_t n = ws_close_payload(pl, code, "");
		if (send_frame(w, WS_OP_CLOSE, pl, n)) {
			w->sentClose = true;

			u64 deadline = osGetTime() + CLOSE_WAIT_MS;
			uint8_t sink[512];
			while (!w->ended && osGetTime() < deadline) {
				w->pendN = 0;
				if (ws_recv(w, sink, sizeof sink, 50) == WS_CLOSED) break;
			}
		}
	}
	free_ws(w);
}

int ws_close_code(const PvWs *w) { return w ? w->code : WS_CLOSE_ABNORMAL; }
const char *ws_close_reason(const PvWs *w) { return w ? w->why : ""; }
