// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#include "http.h"
#include "keepawake.h"
#include "pve_paths.h"
#include "share_map.h"

#include <3ds.h>
#include <curl/curl.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define SOC_ALIGN       0x1000
#define SOC_BUFSZ       0x100000
#define CONNECT_MS      5000L
#define TOTAL_MS        15000L
#define MAX_AUTH        512
#define MAX_FORM        65536
#define URL_MAX         2400

struct PvConn {
	CURL *h;
	struct curl_slist *hdr;
	char host[256];
	int  port;
	char pin[PV_PIN_B64_LEN + 1];
	char pinOpt[64];
	bool pinnedOk;
	char peerErr[64];
	unsigned char certSha[32];
	bool certOk;
	int  slot;
};

const char HTTP_FIRST_CONTACT[45] = "";



static u32 *s_socBuf;
static bool s_soc, s_sslc, s_curl;





static CURLSH *s_shares[PVS_SLOTS];
static PvShareMap s_map;
static LightLock s_shLock;
static LightLock s_mapLock;
static bool s_mapInit;


typedef struct { CURL *h; int slot; } Live;
static Live s_live[32];

static void sh_lock(CURL *h, curl_lock_data d, curl_lock_access a, void *u)
{
	(void)h; (void)d; (void)a; (void)u;
	LightLock_Lock(&s_shLock);
}

static void sh_unlock(CURL *h, curl_lock_data d, void *u)
{
	(void)h; (void)d; (void)u;
	LightLock_Unlock(&s_shLock);
}

bool http_init(void)
{
	if (s_soc && s_sslc && s_curl) return true;
	if (!s_soc) {
		if (!s_socBuf) s_socBuf = memalign(SOC_ALIGN, SOC_BUFSZ);
		if (!s_socBuf) return false;
		if (R_FAILED(socInit(s_socBuf, SOC_BUFSZ))) return false;
		s_soc = true;
	}
	if (!s_sslc) {


		if (R_FAILED(sslcInit(0))) return false;
		s_sslc = true;
		u8 probe[16];
		if (R_FAILED(sslcGenerateRandomData(probe, sizeof probe))) {
			sslcExit();
			s_sslc = false;
			return false;
		}
	}
	if (!s_curl) {
		if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) return false;
		s_curl = true;
	}
	if (!s_mapInit) {
		LightLock_Init(&s_shLock);
		LightLock_Init(&s_mapLock);
		s_mapInit = true;
	}
	return true;
}

void http_exit(void)
{


	bool kaGone = keepawake_stop_wait() || keepawake_wait(500);
	if (s_mapInit) {


		LightLock_Lock(&s_mapLock);
		for (size_t i = 0; i < sizeof s_live / sizeof s_live[0]; i++)
			if (s_live[i].h) { curl_easy_setopt(s_live[i].h, CURLOPT_SHARE, NULL); s_live[i].h = NULL; }
		for (int i = 0; i < PVS_SLOTS; i++)
			if (s_shares[i]) {
				if (curl_share_cleanup(s_shares[i]) != CURLSHE_OK) {                                                                 }
				s_shares[i] = NULL;
			}
		memset(&s_map, 0, sizeof s_map);
		LightLock_Unlock(&s_mapLock);
	}
	if (s_curl) curl_global_cleanup();
	if (s_sslc) sslcExit();
	if (!kaGone) {
		svcOutputDebugString("keepawake thread still alive: socExit skipped", 45);
		s_curl = s_sslc = false;
		return;
	}
	if (s_soc) socExit();
	free(s_socBuf);
	s_socBuf = NULL;
	s_curl = s_sslc = s_soc = false;
}



static void wipe(void *p, size_t n)
{
	volatile unsigned char *v = p;
	while (n--) *v++ = 0;
}

static void wipe_slist(struct curl_slist *l)
{
	for (; l; l = l->next)
		if (l->data) wipe(l->data, strlen(l->data));
}

static bool slist_add(struct curl_slist **l, const char *s)
{
	struct curl_slist *t = curl_slist_append(*l, s);
	if (!t) return false;
	*l = t;
	return true;
}

static bool is_ipv4_literal(const char *h)
{
	for (; *h; h++)
		if (!((*h >= '0' && *h <= '9') || *h == '.')) return false;
	return true;
}



static CURLSH *new_share(void)
{

	CURLSH *sh = curl_share_init();
	if (!sh) return NULL;
	if (curl_share_setopt(sh, CURLSHOPT_LOCKFUNC, sh_lock) != CURLSHE_OK ||
	    curl_share_setopt(sh, CURLSHOPT_UNLOCKFUNC, sh_unlock) != CURLSHE_OK ||
	    curl_share_setopt(sh, CURLSHOPT_SHARE, CURL_LOCK_DATA_SSL_SESSION) != CURLSHE_OK) {
		curl_share_cleanup(sh);
		return NULL;
	}
	return sh;
}


static int share_acquire(const PvConn *c)
{
	LightLock_Lock(&s_mapLock);
	bool create = false;
	int slot = pvs_acquire(&s_map, c->host, c->port, c->pin, &create);
	if (slot >= 0 && create) {
		if (s_shares[slot]) curl_share_cleanup(s_shares[slot]);
		s_shares[slot] = new_share();
	}
	if (slot >= 0 && !s_shares[slot]) {
		if (pvs_release(&s_map, slot) && s_shares[slot]) { curl_share_cleanup(s_shares[slot]); s_shares[slot] = NULL; }
		slot = -1;
	}
	LightLock_Unlock(&s_mapLock);
	return slot;
}

static CURLSH *share_of(int slot)
{
	if (slot < 0 || slot >= PVS_SLOTS) return NULL;
	LightLock_Lock(&s_mapLock);
	CURLSH *sh = s_shares[slot];
	LightLock_Unlock(&s_mapLock);
	return sh;
}


static bool live_add(CURL *h, int slot)
{
	if (slot < 0) return true;
	bool ok = false;
	LightLock_Lock(&s_mapLock);
	for (size_t i = 0; i < sizeof s_live / sizeof s_live[0]; i++)
		if (!s_live[i].h) { s_live[i].h = h; s_live[i].slot = slot; ok = true; break; }
	LightLock_Unlock(&s_mapLock);
	return ok;
}


static void slot_drop(int slot)
{
	if (slot < 0) return;
	LightLock_Lock(&s_mapLock);
	if (pvs_release(&s_map, slot) && s_shares[slot]) {
		curl_share_cleanup(s_shares[slot]);
		s_shares[slot] = NULL;
	}
	LightLock_Unlock(&s_mapLock);
}



static void easy_close(CURL *h)
{
	curl_easy_cleanup(h);
	LightLock_Lock(&s_mapLock);
	int slot = -1;
	for (size_t i = 0; i < sizeof s_live / sizeof s_live[0]; i++)
		if (s_live[i].h == h) { slot = s_live[i].slot; s_live[i].h = NULL; break; }
	if (slot >= 0 && pvs_release(&s_map, slot) && s_shares[slot]) {
		curl_share_cleanup(s_shares[slot]);
		s_shares[slot] = NULL;
	}
	LightLock_Unlock(&s_mapLock);
}

PvConn *http_open(const char *host, int port, const char *authHeader, const char pinSha256B64[45])
{
	if (!pv_host_ok(host) || !pv_port_ok(port) || !pinSha256B64) return NULL;
	bool first = pinSha256B64[0] == 0;
	if (!first && !pv_pin_valid(pinSha256B64)) return NULL;

	if (authHeader && (first || !pv_hdr_value_ok(authHeader, MAX_AUTH))) return NULL;
	if (!http_init()) return NULL;

	PvConn *c = calloc(1, sizeof *c);
	if (!c) return NULL;
	snprintf(c->host, sizeof c->host, "%s", host);
	c->port = port;
	c->slot = -1;
	if (first) return c;

	memcpy(c->pin, pinSha256B64, PV_PIN_B64_LEN + 1);
	if (!pv_pin_curl(c->pin, c->pinOpt, sizeof c->pinOpt)) goto fail;
	c->h = curl_easy_init();
	if (!c->h) goto fail;
	c->slot = share_acquire(c);
	if (!live_add(c->h, c->slot)) {
		slot_drop(c->slot);
		c->slot = -1;
		goto fail;
	}

	if (!slist_add(&c->hdr, "Accept: application/json") || !slist_add(&c->hdr, "Expect:")) goto fail;
	if (authHeader) {
		size_t n = strlen(authHeader) + sizeof "Authorization: ";
		char *line = malloc(n);
		if (!line) goto fail;
		snprintf(line, n, "Authorization: %s", authHeader);
		bool ok = slist_add(&c->hdr, line);
		wipe(line, n);
		free(line);
		if (!ok) goto fail;
	}
	return c;

fail:
	http_close(c);
	return NULL;
}

void http_close(PvConn *c)
{
	if (!c) return;
	if (c->h) easy_close(c->h);
	wipe_slist(c->hdr);
	curl_slist_free_all(c->hdr);
	wipe(c, sizeof *c);
	free(c);
}

void http_free(PvResp *r)
{
	if (!r) return;
	free(r->body);
	r->body = NULL;
	r->len = 0;
}

const char *http_peer_err(const PvConn *c) { return c ? c->peerErr : ""; }



typedef struct { char *buf; size_t len, cap; bool over; } Sink;

static size_t on_data(char *ptr, size_t size, size_t nmemb, void *ud)
{
	Sink *s = ud;
	size_t n = size * nmemb;
	if (n > HTTP_MAX_BODY || s->len + n > HTTP_MAX_BODY) { s->over = true; return 0; }
	if (s->len + n + 1 > s->cap) {
		size_t nc = s->cap ? s->cap : 4096;
		while (nc < s->len + n + 1) nc *= 2;
		if (nc > HTTP_MAX_BODY + 1) nc = HTTP_MAX_BODY + 1;
		char *nb = realloc(s->buf, nc);
		if (!nb) return 0;
		s->buf = nb;
		s->cap = nc;
	}
	memcpy(s->buf + s->len, ptr, n);
	s->len += n;
	s->buf[s->len] = 0;
	return n;
}

static void map_err(CURLcode rc, bool over, char *err, size_t n)
{
	if (over || rc == CURLE_FILESIZE_EXCEEDED) { snprintf(err, n, "net:too_large"); return; }
	switch (rc) {
	case CURLE_SSL_PINNEDPUBKEYNOTMATCH:
		snprintf(err, n, "tls:pin server key does not match the stored fingerprint");
		return;
	case CURLE_COULDNT_RESOLVE_HOST: snprintf(err, n, "net:dns"); return;
	case CURLE_COULDNT_CONNECT:      snprintf(err, n, "net:connect"); return;
	case CURLE_OPERATION_TIMEDOUT:   snprintf(err, n, "net:timeout"); return;
	case CURLE_SSL_CONNECT_ERROR:
	case CURLE_PEER_FAILED_VERIFICATION:
	case CURLE_SSL_CERTPROBLEM:
	case CURLE_SSL_CIPHER:
	case CURLE_SSL_CACERT_BADFILE:
	case CURLE_SSL_SHUTDOWN_FAILED:
	case CURLE_SSL_ISSUER_ERROR:
	case CURLE_SSL_ENGINE_INITFAILED:
	case CURLE_USE_SSL_FAILED:
		snprintf(err, n, "tls:%d %s", (int)rc, curl_easy_strerror(rc));
		return;
	default:
		snprintf(err, n, "net:%d %s", (int)rc, curl_easy_strerror(rc));
		return;
	}
}

static bool form_ok(const char *b)
{
	size_t i = 0;
	for (; b[i]; i++) {
		unsigned char ch = (unsigned char)b[i];
		if (i >= MAX_FORM || ch <= 0x20 || ch >= 0x7f) return false;
	}
	return true;
}


static bool opt_ok(CURLcode rc, const char **why, const char *msg)
{
	if (rc == CURLE_OK) return true;
	if (!*why) *why = msg;
	return false;
}






static bool apply_tls(PvConn *c, CURL *h, const char *url, const char **why)
{
	bool ok = true;
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_URL, url), why, "net:opt url");
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_PROTOCOLS_STR, "https"), why, "tls:opt protocol");
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_REDIR_PROTOCOLS_STR, "https"), why, "tls:opt protocol");
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 0L), why, "net:opt redirect");
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_PROXY, ""), why, "net:opt proxy");

	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_SSL_VERIFYPEER, 0L), why, "tls:opt verify");
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_SSL_VERIFYHOST, 0L), why, "tls:opt verify");
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_PINNEDPUBLICKEY, c->pinOpt), why, "tls:pin option rejected");
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_SSLVERSION, (long)CURL_SSLVERSION_TLSv1_2), why, "tls:opt version");

	CURLSH *sh = share_of(c->slot);
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_SSL_SESSIONID_CACHE, sh ? 1L : 0L), why, "tls:opt session");
	if (sh) ok &= opt_ok(curl_easy_setopt(h, CURLOPT_SHARE, sh), why, "tls:opt share");

	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_IPRESOLVE, (long)CURL_IPRESOLVE_V4), why, "net:opt ipresolve");
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_TCP_NODELAY, 1L), why, "net:opt nodelay");
	return ok;
}

static bool apply_opts(PvConn *c, const char *url, const char *method, const char *body, Sink *sink,
                       const char **why)
{
	CURL *h = c->h;
	*why = NULL;
	if (!apply_tls(c, h, url, why)) return false;

	bool ok = true;
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L), why, "net:opt nosignal");
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT_MS, CONNECT_MS), why, "net:opt timeout");
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_TIMEOUT_MS, TOTAL_MS), why, "net:opt timeout");
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_TCP_KEEPALIVE, 1L), why, "net:opt keepalive");
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_ACCEPT_ENCODING, ""), why, "net:opt encoding");
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)HTTP_MAX_BODY), why, "net:opt maxsize");
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_BUFFERSIZE, 32768L), why, "net:opt buffer");
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_HTTPHEADER, c->hdr), why, "net:opt headers");
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, on_data), why, "net:opt sink");
	ok &= opt_ok(curl_easy_setopt(h, CURLOPT_WRITEDATA, sink), why, "net:opt sink");

	if (!strcmp(method, "GET")) {
		ok &= opt_ok(curl_easy_setopt(h, CURLOPT_HTTPGET, 1L), why, "net:opt method");
	} else if (!strcmp(method, "DELETE")) {
		ok &= opt_ok(curl_easy_setopt(h, CURLOPT_CUSTOMREQUEST, "DELETE"), why, "net:opt method");
	} else {

		const char *b = body ? body : "";
		ok &= opt_ok(curl_easy_setopt(h, CURLOPT_POSTFIELDSIZE, (long)strlen(b)), why, "net:opt body");


		ok &= opt_ok(curl_easy_setopt(h, CURLOPT_POSTFIELDS, b), why, "net:opt body");
		if (!strcmp(method, "PUT"))
			ok &= opt_ok(curl_easy_setopt(h, CURLOPT_CUSTOMREQUEST, "PUT"), why, "net:opt method");
	}
	return ok;
}

bool http_req(PvConn *c, const char *method, const char *path, const char *formBody, PvResp *r)
{
	if (!r) return false;
	memset(r, 0, sizeof *r);
	if (!c) { snprintf(r->err, sizeof r->err, "net:closed"); return false; }
	if (!c->h || !c->pinOpt[0]) { snprintf(r->err, sizeof r->err, "tls:nopin"); return false; }
	if (!method || !(!strcmp(method, "GET") || !strcmp(method, "POST") || !strcmp(method, "PUT") ||
	                 !strcmp(method, "DELETE"))) {
		snprintf(r->err, sizeof r->err, "net:bad_method");
		return false;
	}
	bool hasBody = !strcmp(method, "POST") || !strcmp(method, "PUT");
	if (formBody && (!hasBody || !form_ok(formBody))) {
		snprintf(r->err, sizeof r->err, "net:bad_body");
		return false;
	}
	char *url = malloc(URL_MAX);
	if (!url) { snprintf(r->err, sizeof r->err, "net:nomem"); return false; }
	if (!pv_https_url(url, URL_MAX, c->host, c->port, path)) {
		free(url);
		snprintf(r->err, sizeof r->err, "net:bad_url");
		return false;
	}

	Sink sink = {0};
	curl_easy_reset(c->h);
	const char *why = NULL;
	if (!apply_opts(c, url, method, formBody, &sink, &why)) {
		free(url);
		curl_easy_reset(c->h);
		c->pinnedOk = false;
		snprintf(r->err, sizeof r->err, "%s", why ? why : "net:opt rejected");
		return false;
	}

	CURLcode rc = curl_easy_perform(c->h);

	double tt = 0, tc = 0, ta = 0, tn = 0, tf = 0;
	long st = 0, nconn = 0;
	curl_easy_getinfo(c->h, CURLINFO_RESPONSE_CODE, &st);
	curl_easy_getinfo(c->h, CURLINFO_TOTAL_TIME, &tt);
	curl_easy_getinfo(c->h, CURLINFO_CONNECT_TIME, &tc);
	curl_easy_getinfo(c->h, CURLINFO_APPCONNECT_TIME, &ta);
	curl_easy_getinfo(c->h, CURLINFO_NUM_CONNECTS, &nconn);
	curl_easy_getinfo(c->h, CURLINFO_NAMELOOKUP_TIME, &tn);
	curl_easy_getinfo(c->h, CURLINFO_STARTTRANSFER_TIME, &tf);

	curl_easy_reset(c->h);
	free(url);

	r->ms = (float)(tt * 1000.0);
	r->tlsMs = ta > tc ? (float)((ta - tc) * 1000.0) : 0.f;
	r->reused = nconn == 0;
	r->dnsMs = (float)(tn * 1000.0);
	r->connectMs = (float)(tc * 1000.0);
	r->ttfbMs = nconn ? (float)((tf - (ta > tc ? ta : tc)) * 1000.0) : 0.f;

	if (rc != CURLE_OK) {
		map_err(rc, sink.over, r->err, sizeof r->err);
		free(sink.buf);
		c->pinnedOk = false;
		return false;
	}
	if (!sink.buf) {
		sink.buf = calloc(1, 1);
		if (!sink.buf) { snprintf(r->err, sizeof r->err, "net:nomem"); return false; }
	}
	r->status = st;
	r->body = sink.buf;
	r->len = sink.len;
	c->pinnedOk = true;
	return true;
}



bool http_random(void *out, size_t n)
{
	if (!out || !n || !s_sslc) return false;
	return R_SUCCEEDED(sslcGenerateRandomData(out, (u32)n));
}

void *http_tunnel_open(PvConn *c, char *err, size_t en)
{
	if (!c || !c->h || !c->pinOpt[0]) { snprintf(err, en, "tls:nopin"); return NULL; }
	char url[URL_MAX];
	if (!pv_https_url(url, sizeof url, c->host, c->port, "/")) { snprintf(err, en, "net:bad_url"); return NULL; }
	CURL *h = curl_easy_init();
	if (!h) { snprintf(err, en, "net:nomem"); return NULL; }
	LightLock_Lock(&s_mapLock);
	pvs_ref(&s_map, c->slot);
	LightLock_Unlock(&s_mapLock);
	if (!live_add(h, c->slot)) {
		slot_drop(c->slot);
		curl_easy_cleanup(h);
		snprintf(err, en, "net:busy");
		return NULL;
	}
	const char *why = NULL;
	bool ok = apply_tls(c, h, url, &why);
	if (ok) {
		ok &= opt_ok(curl_easy_setopt(h, CURLOPT_CONNECT_ONLY, 1L), &why, "net:opt connect_only");
		ok &= opt_ok(curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L), &why, "net:opt nosignal");
		ok &= opt_ok(curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT_MS, CONNECT_MS), &why, "net:opt timeout");
		ok &= opt_ok(curl_easy_setopt(h, CURLOPT_TIMEOUT_MS, TOTAL_MS), &why, "net:opt timeout");
		ok &= opt_ok(curl_easy_setopt(h, CURLOPT_TCP_KEEPALIVE, 1L), &why, "net:opt keepalive");

		ok &= opt_ok(curl_easy_setopt(h, CURLOPT_TCP_NODELAY, 1L), &why, "net:opt nodelay");
	}
	if (!ok) {
		easy_close(h);
		snprintf(err, en, "%s", why ? why : "net:opt rejected");
		return NULL;
	}
	CURLcode rc = curl_easy_perform(h);
	if (rc != CURLE_OK) {
		map_err(rc, false, err, en);
		easy_close(h);
		return NULL;
	}
	return h;
}

void http_tunnel_close(void *h)
{
	if (h) easy_close((CURL *)h);
}

void http_forget_profile(const char *host, int port, const char *pinSha256B64)
{
	if (!s_mapInit) return;
	LightLock_Lock(&s_mapLock);
	int slot = pvs_forget(&s_map, host, port, pinSha256B64);
	if (slot >= 0 && s_shares[slot]) {
		curl_share_cleanup(s_shares[slot]);
		s_shares[slot] = NULL;
	}
	LightLock_Unlock(&s_mapLock);
}

bool http_auth_line(const PvConn *c, char *out, size_t n)
{
	static const char pfx[] = "Authorization: ";
	if (!c || !out || !n) return false;
	out[0] = 0;
	for (const struct curl_slist *l = c->hdr; l; l = l->next) {
		if (!l->data || strncmp(l->data, pfx, sizeof pfx - 1)) continue;
		size_t k = strlen(l->data);
		if (k + 1 > n) return false;
		memcpy(out, l->data, k + 1);
		return true;
	}
	return false;
}

bool http_endpoint(const PvConn *c, char *host, size_t hn, int *port)
{
	if (!c || !host || !port) return false;
	int k = snprintf(host, hn, "%s", c->host);
	*port = c->port;
	return k > 0 && (size_t)k < hn;
}



typedef struct { int fd; u64 deadline; } Bio;

static int remaining_ms(const Bio *b)
{
	u64 now = osGetTime();
	return now >= b->deadline ? 0 : (int)(b->deadline - now);
}



static int wait_fd(const Bio *b, int ev)
{
	for (;;) {
		int left = remaining_ms(b);
		if (left <= 0) return 0;
		struct pollfd p = { .fd = b->fd, .events = ev, .revents = 0 };
		int n = poll(&p, 1, left);
		if (n < 0) {
			if (errno == EINTR) continue;
			return -1;
		}
		if (n == 0) return 0;
		if (p.revents) return p.revents;
	}
}




static int bio_send(void *ctx, const unsigned char *buf, size_t len)
{
	Bio *b = ctx;
	int w = wait_fd(b, POLLOUT);
	if (w == 0) return MBEDTLS_ERR_SSL_TIMEOUT;
	if (w < 0) return MBEDTLS_ERR_NET_SEND_FAILED;
	ssize_t n = send(b->fd, buf, len, 0);
	if (n < 0) return (errno == EAGAIN || errno == EWOULDBLOCK) ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_NET_SEND_FAILED;
	return (int)n;
}

static int bio_recv(void *ctx, unsigned char *buf, size_t len)
{
	Bio *b = ctx;
	int w = wait_fd(b, POLLIN);
	if (w == 0) return MBEDTLS_ERR_SSL_TIMEOUT;
	if (w < 0) return MBEDTLS_ERR_NET_RECV_FAILED;
	ssize_t n = recv(b->fd, buf, len, 0);
	if (n == 0) return MBEDTLS_ERR_NET_CONN_RESET;
	if (n < 0) return (errno == EAGAIN || errno == EWOULDBLOCK) ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_NET_RECV_FAILED;
	return (int)n;
}


static int rng_poll(void *data, unsigned char *out, size_t len, size_t *olen)
{
	(void)data;
	if (R_FAILED(sslcGenerateRandomData(out, (u32)len))) return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
	*olen = len;
	return 0;
}

static int tcp_connect(const char *host, int port, Bio *b, char *err, size_t en)
{
	if (host[0] == '[') { snprintf(err, en, "net:ipv6 not supported"); return -1; }
	struct addrinfo hints, *res = NULL;
	memset(&hints, 0, sizeof hints);
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	if (getaddrinfo(host, NULL, &hints, &res) != 0 || !res) { snprintf(err, en, "net:dns"); return -1; }
	struct sockaddr_in sa;
	memcpy(&sa, res->ai_addr, sizeof sa);
	freeaddrinfo(res);
	sa.sin_port = htons((u16)port);

	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0) { snprintf(err, en, "net:socket errno=%d", errno); return -1; }
	int fl = fcntl(fd, F_GETFL, 0);
	if (fl < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) != 0) {
		close(fd);
		snprintf(err, en, "net:connect errno=%d stage=fcntl", errno);
		return -1;
	}
	b->fd = fd;
	b->deadline = osGetTime() + CONNECT_MS;





	const char *stage = "connect";
	int e = 0;
	if (connect(fd, (struct sockaddr *)&sa, sizeof sa) != 0) {
		e = errno ? errno : EIO;
		while (e == EINPROGRESS || e == EALREADY || e == EWOULDBLOCK) {
			stage = "poll";
			int w = wait_fd(b, POLLOUT);
			if (w == 0) { close(fd); snprintf(err, en, "net:timeout stage=connect"); return -1; }
			if (w < 0) { e = errno ? errno : EIO; break; }
			if (w & (POLLERR | POLLHUP | POLLNVAL)) { e = ECONNREFUSED; stage = "revents"; break; }
			if (!(w & POLLOUT)) continue;
			stage = "reconnect";
			e = connect(fd, (struct sockaddr *)&sa, sizeof sa) == 0 ? 0 : errno;
			if (e == EISCONN) e = 0;
			else if (e == EINPROGRESS || e == EALREADY || e == EWOULDBLOCK) continue;
			else if (e != 0 && e != ECONNREFUSED && e != ECONNRESET && e != ECONNABORTED &&
			         e != ETIMEDOUT && e != EHOSTUNREACH && e != ENETUNREACH && e != ENETDOWN)
				e = 0;
			break;
		}
	}
	if (e != 0) {
		close(fd);
		snprintf(err, en, "net:connect errno=%d stage=%s", e, stage);
		return -1;
	}
	return fd;
}

typedef struct {
	mbedtls_ssl_context ssl;
	mbedtls_ssl_config conf;
	mbedtls_entropy_context ent;
	mbedtls_ctr_drbg_context drbg;
	unsigned char der[2048];
} Tls;



static bool tls_peer_pin(const char *host, int port, char out[45], unsigned char certSha[32], char *err, size_t en)
{
	static const char pers[] = "pocketve-first-contact";
	bool ok = false;
	Bio bio = { .fd = -1 };
	Tls *t = calloc(1, sizeof *t);
	if (!t) { snprintf(err, en, "net:nomem"); return false; }
	mbedtls_ssl_init(&t->ssl);
	mbedtls_ssl_config_init(&t->conf);
	mbedtls_entropy_init(&t->ent);
	mbedtls_ctr_drbg_init(&t->drbg);

	int rc;
	if (mbedtls_entropy_add_source(&t->ent, rng_poll, NULL, 32, MBEDTLS_ENTROPY_SOURCE_STRONG) != 0 ||
	    mbedtls_ctr_drbg_seed(&t->drbg, mbedtls_entropy_func, &t->ent, (const unsigned char *)pers, sizeof pers - 1) != 0) {
		snprintf(err, en, "tls:rng");
		goto done;
	}
	if (mbedtls_ssl_config_defaults(&t->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
	                                MBEDTLS_SSL_PRESET_DEFAULT) != 0) {
		snprintf(err, en, "tls:config");
		goto done;
	}

	mbedtls_ssl_conf_authmode(&t->conf, MBEDTLS_SSL_VERIFY_OPTIONAL);
	mbedtls_ssl_conf_rng(&t->conf, mbedtls_ctr_drbg_random, &t->drbg);
	mbedtls_ssl_conf_min_version(&t->conf, MBEDTLS_SSL_MAJOR_VERSION_3, MBEDTLS_SSL_MINOR_VERSION_3);
	if (mbedtls_ssl_setup(&t->ssl, &t->conf) != 0) { snprintf(err, en, "tls:setup"); goto done; }

	if (!is_ipv4_literal(host) && host[0] != '[' && mbedtls_ssl_set_hostname(&t->ssl, host) != 0) {
		snprintf(err, en, "tls:sni");
		goto done;
	}

	if (tcp_connect(host, port, &bio, err, en) < 0) { bio.fd = -1; goto done; }
	bio.deadline = osGetTime() + TOTAL_MS;
	mbedtls_ssl_set_bio(&t->ssl, &bio, bio_send, bio_recv, NULL);

	while ((rc = mbedtls_ssl_handshake(&t->ssl)) != 0) {
		if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
		if (rc == MBEDTLS_ERR_SSL_TIMEOUT) snprintf(err, en, "net:timeout");
		else snprintf(err, en, "tls:handshake -0x%04x", (unsigned)-rc);
		goto done;
	}

	const mbedtls_x509_crt *crt = mbedtls_ssl_get_peer_cert(&t->ssl);
	if (!crt) { snprintf(err, en, "tls:no certificate"); goto done; }
	int n = mbedtls_pk_write_pubkey_der((mbedtls_pk_context *)&crt->pk, t->der, sizeof t->der);
	if (n <= 0) { snprintf(err, en, "tls:key -0x%04x", (unsigned)-n); goto done; }
	unsigned char dig[32];
	if (mbedtls_sha256_ret(t->der + sizeof t->der - (size_t)n, (size_t)n, dig, 0) != 0 || !pv_pin_format(dig, out)) {
		snprintf(err, en, "tls:hash");
		goto done;
	}

	if (mbedtls_sha256_ret(crt->raw.p, crt->raw.len, certSha, 0) != 0) {
		snprintf(err, en, "tls:hash");
		goto done;
	}
	mbedtls_ssl_close_notify(&t->ssl);
	ok = true;

done:
	if (bio.fd >= 0) close(bio.fd);
	mbedtls_ssl_free(&t->ssl);
	mbedtls_ssl_config_free(&t->conf);
	mbedtls_ctr_drbg_free(&t->drbg);
	mbedtls_entropy_free(&t->ent);
	wipe(t, sizeof *t);
	free(t);
	if (!ok) out[0] = 0;
	return ok;
}

bool http_peer_pin(PvConn *c, char out[45])
{
	if (!out) return false;
	out[0] = 0;
	if (!c) return false;
	c->peerErr[0] = 0;
	if (c->pinnedOk && c->pin[0]) {
		memcpy(out, c->pin, PV_PIN_B64_LEN + 1);
		return true;
	}
	c->certOk = false;
	if (!http_init()) { snprintf(c->peerErr, sizeof c->peerErr, "net:init"); return false; }
	c->certOk = tls_peer_pin(c->host, c->port, out, c->certSha, c->peerErr, sizeof c->peerErr);
	return c->certOk;
}

bool http_peer_cert_sha256(const PvConn *c, unsigned char out[32])
{
	if (!c || !out || !c->certOk) return false;
	memcpy(out, c->certSha, 32);
	return true;
}
