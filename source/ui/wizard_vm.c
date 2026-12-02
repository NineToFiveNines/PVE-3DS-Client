// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#include <stdio.h>
#include <string.h>
#include "i18n.h"
#include "live.h"
#include "pve_create.h"
#include "pve_paths.h"
#include "widgets.h"
#include "wizard_int.h"

#define ISO_MAX 48

typedef struct { PvVol v; char storage[48]; } VmIso;

static VmIso s_iso[ISO_MAX];
static int   s_nIso;
static struct { int seq; char storage[48]; } s_isoReq[WZ_REQ_MAX];

void wzvm_reset(void)
{
	s_nIso = 0;
	memset(s_isoReq, 0, sizeof s_isoReq);
}

static void on_isos(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	if (!wz_req_take(seq)) return;
	const char *storage = "";
	for (int i = 0; i < WZ_REQ_MAX; i++)
		if (s_isoReq[i].seq == seq) { storage = s_isoReq[i].storage; s_isoReq[i].seq = 0; }
	static PvVol tmp[ISO_MAX];
	int n = status == 200 ? pv_parse_volumes(body, len, "iso", tmp, ISO_MAX, NULL) : -1;
	if (n < 0) { g_wz.failed = true; wz_rebuild(); return; }
	for (int i = 0; i < n && s_nIso < ISO_MAX; i++) {
		s_iso[s_nIso].v = tmp[i];
		snprintf(s_iso[s_nIso].storage, sizeof s_iso[s_nIso].storage, "%s", storage);
		s_nIso++;
	}
	wz_rebuild();
}

void wzvm_load(void)
{
	s_nIso = 0;
	memset(s_isoReq, 0, sizeof s_isoReq);
	const PvCluster *c = live_cluster();
	for (int i = 0; i < c->nStores; i++) {
		const PvStore *s = &c->stores[i];
		if (strcmp(s->node, g_wz.node) || !s->active || !pv_content_has(s->content, "iso") || !pv_safe_id(s->id, 47)) continue;
		char p[192];
		if (snprintf(p, sizeof p, "/api2/json/nodes/%s/storage/%s/content?content=iso", g_wz.node, s->id) >= (int)sizeof p) continue;
		int seq = live_get(JOB_FETCH, p, on_isos);
		int slot = wz_req_add(seq);
		if (slot < 0) { g_wz.failed = true; continue; }
		s_isoReq[slot].seq = seq;
		snprintf(s_isoReq[slot].storage, sizeof s_isoReq[slot].storage, "%s", s->id);
	}
}

void wzvm_build(void)
{
	g_wz.nSrc = 0;
	for (int i = 0; i < s_nIso && g_wz.nSrc < WZ_SRC_MAX; i++) {
		WzSrc *s = &g_wz.src[g_wz.nSrc++];
		memset(s, 0, sizeof *s);
		s->kind = WS_INSTALLED;
		memcpy(s->value, s_iso[i].v.volid, sizeof s->value);
		snprintf(s->label, sizeof s->label, "%s", s_iso[i].v.file);
		char sz[24];
		wz_size_text(s_iso[i].v.size, sz, sizeof sz);
		snprintf(s->sub, sizeof s->sub, T("wz.iso_fmt"), s_iso[i].storage, sz);
	}
}

void wzvm_pick(int i)
{
	if (i < 0 || i >= g_wz.nSrc) return;
	wz_chosen(g_wz.src[i].value, g_wz.src[i].label);
}

bool wzvm_call(PvCreateCall *out)
{
	PvVmSpec s = { .node = g_wz.node, .iso = g_wz.volid, .name = g_wz.name, .storage = g_wz.storage, .bridge = g_wz.bridge,
	               .vmid = g_wz.vmid, .cores = g_wz.cores, .memMiB = g_wz.memMiB, .diskGB = g_wz.diskGB, .start = g_wz.start };
	return pv_form_qemu(&s, out);
}
