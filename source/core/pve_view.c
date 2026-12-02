// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "pve_view.h"

#include <math.h>
#include <stdio.h>
#include <string.h>


static char fold(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }

static bool contains_ci(const char *hay, const char *needle)
{
	size_t nl = strlen(needle);
	if (!nl) return true;
	for (const char *h = hay; *h; h++) {
		size_t i = 0;
		while (i < nl && h[i] && fold(h[i]) == fold(needle[i])) i++;
		if (i == nl) return true;
	}
	return false;
}

static bool vmid_prefix(int vmid, const char *q)
{
	char b[16];
	snprintf(b, sizeof b, "%d", vmid);
	size_t l = strlen(q);
	return l <= strlen(b) && !strncmp(b, q, l);
}

static bool is_running(const PvGuest *g) { return !strcmp(g->status, "running"); }

bool pv_guest_match(const PvGuest *g, PvFilter f, const char *query, const char *node)
{
	if (!g) return false;
	if (node && node[0] && strcmp(g->node, node)) return false;
	switch (f) {
	case PVF_RUNNING: if (g->template_ || !is_running(g)) return false; break;
	case PVF_STOPPED: if (g->template_ || is_running(g)) return false; break;
	case PVF_CT:      if (g->type != PV_LXC) return false; break;
	case PVF_VM:      if (g->type != PV_QEMU) return false; break;
	default: break;
	}
	if (!query || !query[0]) return true;
	return contains_ci(g->name, query) || contains_ci(g->tags, query) || vmid_prefix(g->vmid, query);
}

int pv_guest_index(const PvCluster *c, PvFilter f, const char *query, const char *node, short *out, int max)
{
	if (!c || !out || max <= 0) return 0;
	int n = 0;
	int ng = c->nGuests > PV_MAX_GUESTS ? PV_MAX_GUESTS : c->nGuests;
	for (int i = 0; i < ng; i++) {
		const PvGuest *g = &c->guests[i];
		if (!pv_guest_match(g, f, query, node)) continue;

		int k = n < max ? n : max - 1;
		if (n >= max && g->vmid >= c->guests[out[k]].vmid) continue;
		while (k > 0 && c->guests[out[k - 1]].vmid > g->vmid) { out[k] = out[k - 1]; k--; }
		out[k] = (short)i;
		if (n < max) n++;
	}
	return n;
}

void pv_guest_counts(const PvCluster *c, const char *node, int *total, int *running)
{
	int t = 0, r = 0;
	if (c) {
		int ng = c->nGuests > PV_MAX_GUESTS ? PV_MAX_GUESTS : c->nGuests;
		for (int i = 0; i < ng; i++) {
			const PvGuest *g = &c->guests[i];
			if (g->template_ || (node && node[0] && strcmp(g->node, node))) continue;
			t++;
			if (is_running(g)) r++;
		}
	}
	if (total) *total = t;
	if (running) *running = r;
}

int pv_store_index(const PvCluster *c, const char *node, short *out, int max)
{
	if (!c || !out) return 0;
	int n = 0, ns = c->nStores > PV_MAX_STORES ? PV_MAX_STORES : c->nStores;
	for (int i = 0; i < ns && n < max; i++)
		if (!node || !node[0] || !strcmp(c->stores[i].node, node)) out[n++] = (short)i;
	return n;
}

int pv_store_index_unique(const PvCluster *c, short *out, int max)
{
	if (!c || !out) return 0;
	int n = 0, ns = c->nStores > PV_MAX_STORES ? PV_MAX_STORES : c->nStores;
	for (int i = 0; i < ns && n < max; i++) {
		const PvStore *s = &c->stores[i];
		bool dup = false;
		if (s->shared)
			for (int j = 0; j < i && !dup; j++) dup = c->stores[j].shared && !strcmp(c->stores[j].id, s->id);
		if (!dup) out[n++] = (short)i;
	}
	return n;
}



static void fmt_scaled(double v, const char *suffix, char *out, size_t n)
{
	static const char *const unit[] = { "B", "KiB", "MiB", "GiB", "TiB", "PiB", "EiB" };
	if (!out || !n) return;
	int u = 0;
	while (v >= 1024.0 && u < 6) { v /= 1024.0; u++; }
	if (u == 0) snprintf(out, n, "%.0f %s%s", v, unit[0], suffix);
	else if (v < 100.0) {

		double r = floor(v * 10.0 + 0.5) / 10.0;
		if (r == floor(r) && r >= 10.0) snprintf(out, n, "%.0f %s%s", r, unit[u], suffix);
		else snprintf(out, n, "%.1f %s%s", r, unit[u], suffix);
	} else snprintf(out, n, "%.0f %s%s", v, unit[u], suffix);
}

void pv_fmt_bytes(uint64_t b, char *out, size_t n) { fmt_scaled((double)b, "", out, n); }

void pv_fmt_rate(double bps, char *out, size_t n)
{
	if (!isfinite(bps) || bps < 0.0) bps = 0.0;
	fmt_scaled(bps, "/s", out, n);
}

int pv_pct(float frac)
{
	if (!isfinite(frac) || frac <= 0.f) return 0;
	float p = frac * 100.f + 0.5f;
	return p >= 999.f ? 999 : (int)p;
}

void pv_fmt_uptime(uint32_t s, char *out, size_t n)
{
	if (!out || !n) return;
	unsigned d = s / 86400u, h = (s / 3600u) % 24u, m = (s / 60u) % 60u, sec = s % 60u;
	if (!s) snprintf(out, n, "-");
	else if (d) snprintf(out, n, "%ud %02uh", d, h);
	else if (h) snprintf(out, n, "%uh %02um", h, m);
	else if (m) snprintf(out, n, "%um %02us", m, sec);
	else snprintf(out, n, "%us", sec);
}


static void civil(int64_t z, unsigned *m, unsigned *d)
{
	z += 719468;
	int64_t era = (z >= 0 ? z : z - 146096) / 146097;
	unsigned doe = (unsigned)(z - era * 146097);
	unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	unsigned mp = (5 * doy + 2) / 153;
	*d = doy - (153 * mp + 2) / 5 + 1;
	*m = mp < 10 ? mp + 3 : mp - 9;
}

void pv_fmt_clock(uint32_t t, int tz, uint32_t nowSrv, char *out, size_t n)
{
	if (!out || !n) return;
	if (!t) { snprintf(out, n, "-"); return; }
	int64_t lt = (int64_t)t + tz, ln = (int64_t)nowSrv + tz;
	int64_t day = lt >= 0 ? lt / 86400 : (lt - 86399) / 86400;
	int64_t nday = ln >= 0 ? ln / 86400 : (ln - 86399) / 86400;
	unsigned sod = (unsigned)(lt - day * 86400), hh = sod / 3600u, mm = (sod / 60u) % 60u;
	if (day == nday) { snprintf(out, n, "%02u:%02u", hh, mm); return; }
	unsigned mo, d;
	civil(day, &mo, &d);
	snprintf(out, n, "%02u-%02u %02u:%02u", mo, d, hh, mm);
}

PvAgeUnit pv_age_split(uint64_t ageMs, unsigned *value)
{
	unsigned v = 0;
	PvAgeUnit u;
	if (ageMs == UINT64_MAX) u = PV_AGE_NONE;
	else if (ageMs < 120000u) { u = PV_AGE_SEC; v = (unsigned)(ageMs / 1000u); }
	else if (ageMs < 7200000u) { u = PV_AGE_MIN; v = (unsigned)(ageMs / 60000u); }
	else {
		u = PV_AGE_HOUR;
		uint64_t h = ageMs / 3600000u;
		v = h > 999999u ? 999999u : (unsigned)h;
	}
	if (value) *value = v;
	return u;
}

bool pv_is_stale(uint64_t ageMs, int periodMs)
{
	if (ageMs == UINT64_MAX) return false;
	uint64_t lim = periodMs > 0 ? 2u * (uint64_t)periodMs + 2000u : 4000u;
	if (lim < 4000u) lim = 4000u;
	return ageMs > lim;
}

double pv_counter_rate(uint64_t prev, uint64_t cur, uint64_t dtMs)
{
	if (!dtMs || cur < prev) return 0.0;
	return (double)(cur - prev) * 1000.0 / (double)dtMs;
}
