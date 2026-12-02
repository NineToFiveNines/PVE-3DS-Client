// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z



#include <stdio.h>
#include <string.h>
#include "actions.h"
#include "audio.h"
#include "i18n.h"
#include "live.h"
#include "pve_create.h"
#include "pve_paths.h"
#include "widgets.h"
#include "wizard_int.h"

#define VOL_MAX  32
#define TMPL_MAX 96

typedef struct { PvVol v; char storage[48]; } CtVol;

static CtVol  s_vol[VOL_MAX];
static int    s_nVol;
static struct { int seq; char storage[48]; } s_volReq[WZ_REQ_MAX];

static PvTmpl s_tmpl[TMPL_MAX];
static int    s_nTmpl;
static char   s_catNode[32];
static int    s_catSeq;
static int    s_cur[PV_CURATED];

static char   s_dl[96];
static char   s_dlNode[32];
static u64    s_dlAt;

#define DL_FORGET_MS (15u * 60u * 1000u)

void wzct_reset(void)
{
	s_nVol = s_nTmpl = 0;
	s_catNode[0] = s_dl[0] = s_dlNode[0] = 0;
	s_catSeq = 0;
	memset(s_volReq, 0, sizeof s_volReq);
}

static bool installed(const char *tmpl)
{
	size_t tl = strlen(tmpl);
	for (int i = 0; i < s_nVol; i++) {
		size_t vl = strlen(s_vol[i].v.volid);
		if (vl > tl && s_vol[i].v.volid[vl - tl - 1] == '/' && !strcmp(s_vol[i].v.volid + vl - tl, tmpl)) return true;
	}
	return false;
}

static void on_vols(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	if (!wz_req_take(seq)) return;
	const char *storage = "";
	for (int i = 0; i < WZ_REQ_MAX; i++)
		if (s_volReq[i].seq == seq) { storage = s_volReq[i].storage; s_volReq[i].seq = 0; }
	static PvVol tmp[VOL_MAX];
	int n = status == 200 ? pv_parse_volumes(body, len, "vztmpl", tmp, VOL_MAX, NULL) : -1;
	if (n < 0) { g_wz.failed = true; wz_rebuild(); return; }
	for (int i = 0; i < n && s_nVol < VOL_MAX; i++) {
		s_vol[s_nVol].v = tmp[i];
		snprintf(s_vol[s_nVol].storage, sizeof s_vol[s_nVol].storage, "%s", storage);
		s_nVol++;
	}
	wz_rebuild();
}

static void on_catalogue(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	if (!wz_req_take(seq) || seq != s_catSeq) return;
	s_catSeq = 0;
	int n = status == 200 ? pv_parse_aplinfo(body, len, s_tmpl, TMPL_MAX, NULL) : -1;
	if (n < 0) { s_nTmpl = 0; s_catNode[0] = 0; g_wz.failed = true; wz_rebuild(); return; }
	s_nTmpl = n;
	pv_aplinfo_curated(s_tmpl, s_nTmpl, s_cur);
	wz_rebuild();
}

void wzct_load(void)
{
	if (s_catSeq) { s_catSeq = 0; s_catNode[0] = 0; }
	s_nVol = 0;
	memset(s_volReq, 0, sizeof s_volReq);
	const PvCluster *c = live_cluster();
	for (int i = 0; i < c->nStores; i++) {
		const PvStore *s = &c->stores[i];
		if (strcmp(s->node, g_wz.node) || !s->active || !pv_content_has(s->content, "vztmpl") || !pv_safe_id(s->id, 47)) continue;
		char p[192];
		if (snprintf(p, sizeof p, "/api2/json/nodes/%s/storage/%s/content?content=vztmpl", g_wz.node, s->id) >= (int)sizeof p) continue;
		int seq = live_get(JOB_FETCH, p, on_vols);
		int slot = wz_req_add(seq);
		if (slot < 0) { g_wz.failed = true; continue; }
		s_volReq[slot].seq = seq;
		snprintf(s_volReq[slot].storage, sizeof s_volReq[slot].storage, "%s", s->id);
	}
	if (strcmp(s_catNode, g_wz.node)) {
		s_nTmpl = 0;
		snprintf(s_catNode, sizeof s_catNode, "%s", g_wz.node);
		char p[96];
		snprintf(p, sizeof p, "/api2/json/nodes/%s/aplinfo", g_wz.node);
		s_catSeq = live_get(JOB_FETCH, p, on_catalogue);
		if (wz_req_add(s_catSeq) < 0) { s_catSeq = 0; s_catNode[0] = 0; g_wz.failed = true; }
	}
}

static bool downloading(const char *tmpl)
{
	if (!s_dl[0] || strcmp(s_dlNode, g_wz.node) || strcmp(s_dl, tmpl)) return false;
	if (installed(tmpl) || osGetTime() - s_dlAt > DL_FORGET_MS) { s_dl[0] = 0; return false; }
	return true;
}

static void add_download(int i)
{
	if (g_wz.nSrc >= WZ_SRC_MAX) return;
	const PvTmpl *t = &s_tmpl[i];
	if (installed(t->template_)) return;
	WzSrc *s = &g_wz.src[g_wz.nSrc++];
	memset(s, 0, sizeof *s);
	s->kind = WS_DOWNLOAD;
	snprintf(s->value, sizeof s->value, "%s", t->template_);
	pv_tmpl_pretty(t->template_, s->label, sizeof s->label);
	s->busy = downloading(t->template_);
	snprintf(s->sub, sizeof s->sub, "%s", T(s->busy ? "wz.downloading" : "wz.download"));
}

void wzct_build(void)
{
	g_wz.nSrc = 0;
	for (int i = 0; i < s_nVol && g_wz.nSrc < WZ_SRC_MAX; i++) {
		WzSrc *s = &g_wz.src[g_wz.nSrc++];
		memset(s, 0, sizeof *s);
		s->kind = WS_INSTALLED;
		memcpy(s->value, s_vol[i].v.volid, sizeof s->value);
		pv_tmpl_pretty(s_vol[i].v.file, s->label, sizeof s->label);
		char sz[24];
		wz_size_text(s_vol[i].v.size, sz, sizeof sz);
		snprintf(s->sub, sizeof s->sub, T("wz.installed_fmt"), s_vol[i].storage, sz);
	}
	if (!s_nTmpl) return;
	bool cur[TMPL_MAX] = { false };
	for (int k = 0; k < PV_CURATED; k++)
		if (s_cur[k] >= 0 && s_cur[k] < s_nTmpl) { cur[s_cur[k]] = true; add_download(s_cur[k]); }
	int extra = 0;
	for (int i = 0; i < s_nTmpl; i++)
		if (!cur[i] && !installed(s_tmpl[i].template_) && (!s_tmpl[i].arch[0] || !strcmp(s_tmpl[i].arch, "amd64"))) {
			extra++;
			if (g_wz.more) add_download(i);
		}
	if (extra && g_wz.nSrc < WZ_SRC_MAX) {
		WzSrc *s = &g_wz.src[g_wz.nSrc++];
		memset(s, 0, sizeof *s);
		s->kind = WS_MORE;
		snprintf(s->label, sizeof s->label, "%s", T(g_wz.more ? "wz.less" : "wz.more"));
		snprintf(s->sub, sizeof s->sub, T("wz.more_fmt"), extra);
	}
}

void wzct_pick(int i)
{
	if (i < 0 || i >= g_wz.nSrc) return;
	const WzSrc *s = &g_wz.src[i];
	if (s->kind == WS_MORE) { g_wz.more = !g_wz.more; audio_play(SFX_SELECT); wz_rebuild(); return; }
	if (s->kind == WS_INSTALLED) { wz_chosen(s->value, s->label); return; }
	if (s->busy) { w_toast(T("wz.downloading"), W_INFO); return; }
	const PvStore *st = pv_first_store(live_cluster(), g_wz.node, "vztmpl");
	PvCreateCall c;
	if (!st) { w_toast(T("wz.no_tmpl_store"), W_WARN); audio_play(SFX_ALERT); return; }
	if (!pv_form_aplinfo(g_wz.node, st->id, s->value, &c)) { w_toast(T("act.invalid"), W_ERROR); audio_play(SFX_ALERT); return; }
	if (!actions_send(PVA_DOWNLOAD, 0, s->label, c.method, c.path, c.form)) return;
	snprintf(s_dl, sizeof s_dl, "%s", s->value);
	snprintf(s_dlNode, sizeof s_dlNode, "%s", g_wz.node);
	s_dlAt = osGetTime();
	wz_rebuild();
}

bool wzct_call(PvCreateCall *out)
{
	PvCtSpec s = { .node = g_wz.node, .ostemplate = g_wz.volid, .hostname = g_wz.name, .storage = g_wz.storage,
	               .bridge = g_wz.bridge, .password = g_wz.pass, .vmid = g_wz.vmid, .cores = g_wz.cores,
	               .memMiB = g_wz.memMiB, .diskGB = g_wz.diskGB, .unprivileged = g_wz.unpriv, .start = g_wz.start };
	return pv_form_lxc(&s, out);
}
