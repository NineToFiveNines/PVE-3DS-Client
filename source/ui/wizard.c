// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z









#include "wizard.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "actions.h"
#include "audio.h"
#include "dashkit.h"
#include "flavor.h"
#include "i18n.h"
#include "kbd.h"
#include "live.h"
#include "profile.h"
#include "pve_paths.h"
#include "render.h"
#include "seal.h"
#include "wizard_int.h"

#define SRC_ROWS   3
#define SRC_ROWH   40.f
#define SET_ROWS   5
#define SET_ROWH   31.f
#define GUARD_S    0.6f

Wizard g_wz;

static WList s_sl, s_fl;
static int   s_depth;
static float s_sumAt;

extern const Screen WZ_SRC_SCREEN, WZ_SET_SCREEN, WZ_SUM_SCREEN;



int wz_req_add(int seq)
{
	if (seq <= 0) return -1;
	for (int i = 0; i < WZ_REQ_MAX; i++)
		if (!g_wz.req[i].seq) { g_wz.req[i].seq = seq; g_wz.req[i].at = osGetTime(); return i; }
	return -1;
}

bool wz_req_take(int seq)
{
	for (int i = 0; i < WZ_REQ_MAX; i++)
		if (seq > 0 && g_wz.req[i].seq == seq) { g_wz.req[i].seq = 0; return true; }
	return false;
}

bool wz_req_busy(void)
{
	for (int i = 0; i < WZ_REQ_MAX; i++)
		if (g_wz.req[i].seq) return true;
	return false;
}

void wz_req_tick(void)
{
	u64 now = osGetTime();
	for (int i = 0; i < WZ_REQ_MAX; i++)
		if (g_wz.req[i].seq && now - g_wz.req[i].at > WZ_WAIT_MS) { g_wz.req[i].seq = 0; g_wz.failed = true; }
	if (g_wz.nextSeq && now - g_wz.nextAt > WZ_WAIT_MS) g_wz.nextSeq = 0;
}

void wz_rebuild(void)
{
	if (g_wz.type == PV_LXC) wzct_build();
	else wzvm_build();
	wl_set_count(&s_sl, g_wz.nSrc, SRC_ROWS);
}

static void load(void)
{
	memset(g_wz.req, 0, sizeof g_wz.req);
	g_wz.failed = false;
	g_wz.doneSeen = actions_done_gen();
	if (g_wz.type == PV_LXC) wzct_load();
	else wzvm_load();
	wz_rebuild();
}

void wz_size_text(uint64_t bytes, char *out, size_t n)
{
	if (!bytes) snprintf(out, n, "-");
	else pv_fmt_bytes(bytes, out, n);
}



static int online_nodes(int idx[PV_MAX_NODES])
{
	const PvCluster *c = live_cluster();
	int n = 0;
	for (int i = 0; i < c->nNodes && i < PV_MAX_NODES; i++)
		if (c->nodes[i].online && pv_safe_id(c->nodes[i].node, 31)) idx[n++] = i;
	return n;
}

static int node_cpus(void)
{
	int i = live_find_node(g_wz.node);
	int m = i >= 0 ? live_cluster()->nodes[i].maxcpu : 0;
	return m > 0 ? (m > 64 ? 64 : m) : 16;
}


static void default_name(void)
{
	if (g_wz.nameEdited) return;
	char base[24] = "";
	const char *s = strrchr(g_wz.volid, '/');
	s = s ? s + 1 : "";
	size_t k = 0;
	while (k < 12 && ((s[k] >= 'a' && s[k] <= 'z') || (s[k] >= 'A' && s[k] <= 'Z'))) {
		char c = s[k];
		base[k++] = (char)(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
	}
	base[k] = 0;
	if (!base[0]) snprintf(base, sizeof base, "%s", g_wz.type == PV_LXC ? "ct" : "vm");
	snprintf(g_wz.name, sizeof g_wz.name, "%s-%d", base, g_wz.vmid);
}

static void pick_store(void)
{
	const PvStore *s = pv_first_store(live_cluster(), g_wz.node, g_wz.type == PV_LXC ? "rootdir" : "images");
	snprintf(g_wz.storage, sizeof g_wz.storage, "%s", s ? s->id : "");
}

static void on_next(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	if (seq != g_wz.nextSeq) return;
	g_wz.nextSeq = 0;
	int id;
	if (status != 200 || !pv_parse_nextid(body, len, &id) || g_wz.vmidEdited || !pv_vmid_free(live_cluster(), id)) return;
	g_wz.vmid = id;
	default_name();
}

static void ask_next(void)
{
	if (g_wz.vmidEdited || g_wz.nextSeq) return;
	g_wz.nextSeq = live_get(JOB_FETCH, "/api2/json/cluster/nextid", on_next);
	g_wz.nextAt = osGetTime();
}

static void set_defaults(void)
{
	bool ct = g_wz.type == PV_LXC;
	g_wz.cores = ct ? PV_CT_CORES : PV_VM_CORES;
	g_wz.memMiB = ct ? PV_CT_MEM_MIB : PV_VM_MEM_MIB;
	g_wz.diskGB = ct ? PV_CT_DISK_GB : PV_VM_DISK_GB;
	snprintf(g_wz.bridge, sizeof g_wz.bridge, "%s", PV_BRIDGE);
	g_wz.genPass = ct;
	pv_wipe(g_wz.pass, sizeof g_wz.pass);
	g_wz.start = true;
	g_wz.unpriv = true;
	g_wz.nameEdited = false;
	pick_store();
	if (!g_wz.vmidEdited && !pv_vmid_free(live_cluster(), g_wz.vmid)) g_wz.vmid = pv_vmid_guess(live_cluster());
	default_name();
}



static void wz_close(void)
{
	pv_wipe(g_wz.pass, sizeof g_wz.pass);
	g_wz.nextSeq = 0;
	memset(g_wz.req, 0, sizeof g_wz.req);
	while (s_depth > 0) { s_depth--; ui_pop(); }
}

static void wz_push(const Screen *s)
{
	s_depth++;
	ui_push(s);
}

static void wz_back(void)
{
	if (s_depth > 1) { s_depth--; ui_pop(); }
	else wz_close();
}

static void set_type(PvType t)
{
	if (g_wz.type == t) return;
	g_wz.type = t;
	g_wz.volid[0] = g_wz.srcLabel[0] = 0;
	memset(&s_sl, 0, sizeof s_sl);
	load();
	audio_play(SFX_TAB);
}

static void set_node(const char *node)
{
	snprintf(g_wz.node, sizeof g_wz.node, "%s", node);
	g_wz.volid[0] = g_wz.srcLabel[0] = 0;
	memset(&s_sl, 0, sizeof s_sl);
	pick_store();
	load();
}

void wizard_open(const char *node)
{
	if (!live_have()) { w_toast(T("dash.why_off"), W_WARN); audio_play(SFX_ALERT); return; }
	int idx[PV_MAX_NODES];
	int n = online_nodes(idx);
	const char *pick = NULL;
	if (node && live_find_node(node) >= 0 && live_cluster()->nodes[live_find_node(node)].online) pick = node;
	if (!pick && n) pick = live_cluster()->nodes[idx[0]].node;
	if (!pick || !pv_safe_id(pick, 31)) { w_toast(T("act.node_offline"), W_WARN); audio_play(SFX_ALERT); return; }
	pv_wipe(&g_wz, sizeof g_wz);
	wzct_reset();
	wzvm_reset();
	g_wz.type = PV_LXC;
	g_wz.epoch = live_epoch();
	snprintf(g_wz.node, sizeof g_wz.node, "%s", pick);
	g_wz.vmid = pv_vmid_guess(live_cluster());
	set_defaults();
	memset(&s_sl, 0, sizeof s_sl);
	memset(&s_fl, 0, sizeof s_fl);
	s_depth = 0;
	load();
	ask_next();
	audio_play(SFX_SELECT);
	wz_push(&WZ_SRC_SCREEN);
}

void wz_chosen(const char *volid, const char *label)
{
	snprintf(g_wz.volid, sizeof g_wz.volid, "%s", volid);
	snprintf(g_wz.srcLabel, sizeof g_wz.srcLabel, "%s", label);
	set_defaults();
	ask_next();
	memset(&s_fl, 0, sizeof s_fl);
	audio_play(SFX_SELECT);
	wz_push(&WZ_SET_SCREEN);
}


static bool still_valid(void)
{
	if (g_wz.epoch == live_epoch()) return true;
	w_toast(T("wz.server_changed"), W_WARN);
	wz_close();
	return false;
}



static const char *title(void) { return T(g_wz.type == PV_LXC ? "wz.title_ct" : "wz.title_vm"); }

static void header(int step, float a)
{
	char t[96], s[32];
	snprintf(s, sizeof s, T("wz.step_fmt"), step);
	snprintf(t, sizeof t, "%s \xC2\xB7 %s", title(), s);
	dk_header(t, a);
}


static void draw_top(float now, float a)
{
	(void)now;
	if (a <= 0.f) return;
	w_statusbar(a);
	w_alpha(a);
	w_card(16.f, 32.f, 368.f, 192.f, 1.f);
	w_depth_push(1.f);
	r_text_data(F_TITLE, title(), 28.f, 40.f, TS_TITLE, r_alpha(COL_TXT, a), AL_LEFT, 340.f, true);
	char id[16], res[48], disk[80], net[48];
	snprintf(id, sizeof id, "%d", g_wz.vmid);
	snprintf(res, sizeof res, T("wz.s.res_fmt"), g_wz.cores, g_wz.memMiB);
	snprintf(disk, sizeof disk, T("wz.s.disk_fmt"), g_wz.diskGB, g_wz.storage[0] ? g_wz.storage : "-");
	snprintf(net, sizeof net, "%s \xC2\xB7 %s", g_wz.bridge, T("wz.s.dhcp"));
	struct { const char *k, *v; } rows[] = {
		{ T("col.node"), g_wz.node },
		{ T("wz.s.source"), g_wz.srcLabel[0] ? g_wz.srcLabel : "-" },
		{ T("wz.f.name"), g_wz.volid[0] ? g_wz.name : "-" },
		{ T("wz.f.vmid"), id },
		{ T("wz.s.res"), res },
		{ T("wz.f.disk"), disk },
		{ T("wz.s.net"), net },
		{ T("wz.f.start"), T(g_wz.start ? "wz.yes" : "wz.no") },
	};
	for (int i = 0; i < (int)(sizeof rows / sizeof rows[0]); i++) {
		float ry = 66.f + 19.f * (float)i;
		r_text_fit(F_BODY, rows[i].k, 28.f, ry, TS_MIN, r_alpha(COL_MUT, a), AL_LEFT, 120.f);
		r_text_data(F_BODY, rows[i].v, 156.f, ry, TS_MIN, r_alpha(COL_TXT, a), AL_LEFT, 216.f, true);
	}
	w_depth_pop();
	w_alpha(1.f);
}



static void src_input(u32 down, u32 held, float now)
{
	(void)now;
	if (!still_valid()) return;
	wz_req_tick();
	if (actions_done_gen() != g_wz.doneSeen && !wz_req_busy()) load();
	if (ctl_down(&CTL_WZ_SOURCE, CB_B, down)) { audio_play(SFX_BACK); wz_close(); return; }
	if (ctl_down(&CTL_WZ_SOURCE, CB_L, down)) set_type(g_wz.type == PV_LXC ? PV_QEMU : PV_LXC);
	if (ctl_down(&CTL_WZ_SOURCE, CB_LEFTRIGHT, down)) {
		int idx[PV_MAX_NODES];
		int n = online_nodes(idx);
		if (n > 1) {
			int cur = 0;
			for (int i = 0; i < n; i++)
				if (!strcmp(live_cluster()->nodes[idx[i]].node, g_wz.node)) cur = i;
			cur = (cur + ((down & KEY_RIGHT) ? 1 : n - 1)) % n;
			set_node(live_cluster()->nodes[idx[cur]].node);
			audio_play(SFX_MOVE);
		}
	}
	if (ctl_down(&CTL_WZ_SOURCE, CB_R, down)) { audio_play(SFX_SELECT); load(); return; }
	if (wl_keys(&s_sl, down, held, SRC_ROWS)) audio_play(SFX_MOVE);
	if (ctl_down(&CTL_WZ_SOURCE, CB_A, down) && g_wz.nSrc) {
		if (g_wz.type == PV_LXC) wzct_pick(s_sl.sel);
		else wzvm_pick(s_sl.sel);
	}
}

static void src_draw(float now, float a)
{
	(void)now;
	header(1, a);
	const char *tabs[2] = { T("wz.ct"), T("wz.vm") };
	int hit = w_tabs(DK_M, DK_TABS_Y, DK_W, tabs, 2, g_wz.type == PV_LXC ? 0 : 1, a);
	if (hit >= 0) set_type(hit == 0 ? PV_LXC : PV_QEMU);

	int idx[PV_MAX_NODES];
	bool many = online_nodes(idx) > 1;
	char nl[64];
	snprintf(nl, sizeof nl, many ? "%s: \xE2\x86\x90 %s \xE2\x86\x92" : "%s: %s", T("col.node"), g_wz.node);
	r_text_data(F_BODY, nl, DK_M, DK_BODY_Y + 2.f, TS_MIN, r_alpha(many ? COL_TXT : COL_MUT, a), AL_LEFT, DK_W, true);
	if (many) {
		if (w_hit(DK_M, DK_BODY_Y - 2.f, DK_W / 2.f, 22.f, a)) w_press(KEY_LEFT);
		else if (w_hit(DK_M + DK_W / 2.f, DK_BODY_Y - 2.f, DK_W / 2.f, 22.f, a)) w_press(KEY_RIGHT);
	}
	const float y0 = DK_BODY_Y + 20.f;
	if (!g_wz.nSrc) {
		if (wz_req_busy()) dk_skeleton_rows(y0 + 4.f, 3, a);
		else if (g_wz.failed) dk_empty(T("guest.failed"), y0 + 40.f, a);
		else dk_empty(T(g_wz.type == PV_LXC ? "wz.no_tmpl" : "wz.no_iso"), y0 + 40.f, a);
	} else {
		wl_set_count(&s_sl, g_wz.nSrc, SRC_ROWS);
		for (int r = 0; r < SRC_ROWS; r++) {
			int i = s_sl.top + r;
			if (i >= g_wz.nSrc) break;
			const WzSrc *s = &g_wz.src[i];
			float ry = y0 + SRC_ROWH * (float)r;
			if (i == s_sl.sel) {
				r_round(DK_M, ry, DK_W, SRC_ROWH - 3.f, 6.f, r_alpha(COL_PANEL_HI, a));
				r_rect(DK_M, ry + 6.f, 3.f, SRC_ROWH - 15.f, r_alpha(COL_ACCENT, a));
			}
			u32 lc = s->kind == WS_MORE ? COL_ACCENT_HI : (s->busy ? COL_DIM : COL_TXT);
			u32 sc = s->kind == WS_DOWNLOAD ? COL_ACCENT : COL_MUT;
			r_text_data(F_BODY, s->label, DK_M + 12.f, ry + 3.f, TS_BODY, r_alpha(lc, a), AL_LEFT, DK_W - 24.f, i == s_sl.sel);
			r_text_data(F_BODY, s->sub, DK_M + 12.f, ry + 22.f, TS_MIN, r_alpha(s->busy ? COL_WARN : sc, a), AL_LEFT, DK_W - 24.f,
			            i == s_sl.sel);
		}
		wl_scrollbar(&s_sl, 320.f - 6.f, y0, SRC_ROWH * SRC_ROWS, SRC_ROWS, a);
		int before = s_sl.sel;
		if (wl_touch(&s_sl, DK_M, y0, DK_W, SRC_ROWH, SRC_ROWS, a)) w_press(KEY_A);
		if (s_sl.sel != before) audio_play(SFX_MOVE);
	}
	w_hints_ctl(&CTL_WZ_SOURCE, g_wz.nSrc ? 0 : CTL_BIT(CB_A), a);
}

const Screen WZ_SRC_SCREEN = { NULL, src_input, src_draw, draw_top, &CTL_WZ_SOURCE, NULL };



typedef enum { FD_NAME, FD_VMID, FD_CORES, FD_MEM, FD_DISK, FD_PASS, FD_START, FD_STORE, FD_BRIDGE, FD_UNPRIV, FD_COUNT } Field;

static const int MEM_STEPS[] = { 128, 256, 512, 768, 1024, 1536, 2048, 3072, 4096, 6144, 8192, 12288, 16384, 32768, 65536 };
static const int DISK_STEPS[] = { 1, 2, 4, 8, 12, 16, 24, 32, 48, 64, 100, 128, 256, 512 };

static int fields(Field out[FD_COUNT])
{
	int n = 0;
	bool ct = g_wz.type == PV_LXC;
	out[n++] = FD_NAME;
	out[n++] = FD_VMID;
	out[n++] = FD_CORES;
	out[n++] = FD_MEM;
	out[n++] = FD_DISK;
	if (ct) out[n++] = FD_PASS;
	out[n++] = FD_START;
	if (PV_HAS_DEV_OPTIONS) {
		out[n++] = FD_STORE;
		out[n++] = FD_BRIDGE;
		if (ct) out[n++] = FD_UNPRIV;
	}
	return n;
}

static const char *const FIELD_KEY[FD_COUNT] = {
	"wz.f.name", "wz.f.vmid", "wz.f.cores", "wz.f.mem", "wz.f.disk", "wz.f.pass", "wz.f.start", "wz.f.storage",
	"wz.f.bridge", "wz.f.unpriv",
};

static int step_list(const int *steps, int n, int cur, int dir)
{
	if (dir > 0) {
		for (int i = 0; i < n; i++)
			if (steps[i] > cur) return steps[i];
		return steps[n - 1];
	}
	for (int i = n - 1; i >= 0; i--)
		if (steps[i] < cur) return steps[i];
	return steps[0];
}


static void cycle_store(int dir)
{
	const PvCluster *c = live_cluster();
	const char *what = g_wz.type == PV_LXC ? "rootdir" : "images";
	int list[PV_MAX_STORES], n = 0, cur = -1;
	for (int i = 0; i < c->nStores && i < PV_MAX_STORES; i++) {
		const PvStore *s = &c->stores[i];
		if (strcmp(s->node, g_wz.node) || !s->active || !pv_content_has(s->content, what) || !pv_safe_id(s->id, 47)) continue;
		if (!strcmp(s->id, g_wz.storage)) cur = n;
		list[n++] = i;
	}
	if (!n) return;
	cur = cur < 0 ? 0 : (cur + (dir > 0 ? 1 : n - 1)) % n;
	snprintf(g_wz.storage, sizeof g_wz.storage, "%s", c->stores[list[cur]].id);
}

static void adjust(Field f, int dir)
{
	switch (f) {
	case FD_CORES:
		g_wz.cores += dir;
		if (g_wz.cores < 1) g_wz.cores = 1;
		if (g_wz.cores > node_cpus()) g_wz.cores = node_cpus();
		break;
	case FD_MEM:  g_wz.memMiB = step_list(MEM_STEPS, (int)(sizeof MEM_STEPS / sizeof MEM_STEPS[0]), g_wz.memMiB, dir); break;
	case FD_DISK: g_wz.diskGB = step_list(DISK_STEPS, (int)(sizeof DISK_STEPS / sizeof DISK_STEPS[0]), g_wz.diskGB, dir); break;
	case FD_PASS:
		g_wz.genPass = !g_wz.genPass;
		pv_wipe(g_wz.pass, sizeof g_wz.pass);
		break;
	case FD_START:  g_wz.start = !g_wz.start; break;
	case FD_UNPRIV: g_wz.unpriv = !g_wz.unpriv; break;
	case FD_STORE:  cycle_store(dir); break;
	default: return;
	}
	audio_play(SFX_MOVE);
}

static bool ask_number(const char *hint, int *v, int lo, int hi)
{
	char init[16], out[16];
	snprintf(init, sizeof init, "%d", *v);
	if (!kbd_input(hint, init, out, sizeof out, KBD_NUMBER)) return false;
	char *end = NULL;
	long x = strtol(out, &end, 10);
	if (!end || *end || x < lo || x > hi) { w_toast(T("wz.bad_number"), W_WARN); audio_play(SFX_ALERT); return false; }
	*v = (int)x;
	return true;
}

static void edit(Field f)
{
	audio_play(SFX_SELECT);
	switch (f) {
	case FD_NAME: {
		char n[64];
		if (!kbd_input(T("wz.name_hint"), g_wz.name, n, sizeof n, KBD_TEXT)) return;
		if (!pv_hostname_ok(n)) { w_toast(T("wz.bad_name"), W_WARN); audio_play(SFX_ALERT); return; }
		snprintf(g_wz.name, sizeof g_wz.name, "%s", n);
		g_wz.nameEdited = true;
		return;
	}
	case FD_VMID: {
		int v = g_wz.vmid;
		if (!ask_number(T("wz.vmid_hint"), &v, 100, 999999999)) return;
		if (!pv_vmid_free(live_cluster(), v)) { w_toast(T("wz.bad_vmid"), W_WARN); audio_play(SFX_ALERT); return; }
		g_wz.vmid = v;
		g_wz.vmidEdited = true;
		g_wz.nextSeq = 0;
		default_name();
		return;
	}
	case FD_CORES: ask_number(T("wz.f.cores"), &g_wz.cores, 1, node_cpus()); return;
	case FD_MEM:   ask_number(T("wz.mem_hint"), &g_wz.memMiB, 16, 4194304); return;
	case FD_DISK:  ask_number(T("wz.disk_hint"), &g_wz.diskGB, 1, 131072); return;
	case FD_PASS: {
		char p[PV_PASS_MAX + 1];
		if (!kbd_input(T("wz.pass_hint"), NULL, p, sizeof p, KBD_PASSWORD)) { pv_wipe(p, sizeof p); return; }
		if (!pv_password_ok(p)) { pv_wipe(p, sizeof p); w_toast(T("wz.bad_pass"), W_WARN); audio_play(SFX_ALERT); return; }
		memcpy(g_wz.pass, p, sizeof p);
		pv_wipe(p, sizeof p);
		g_wz.genPass = false;
		return;
	}
	case FD_BRIDGE: {
		char b[16];
		if (!kbd_input(T("wz.bridge_hint"), g_wz.bridge, b, sizeof b, KBD_TEXT)) return;
		if (!pv_safe_id(b, 15)) { w_toast(T("wz.bad_bridge"), W_WARN); audio_play(SFX_ALERT); return; }
		snprintf(g_wz.bridge, sizeof g_wz.bridge, "%s", b);
		return;
	}
	case FD_START: case FD_UNPRIV: case FD_STORE:
		adjust(f, 1);
		return;
	default: return;
	}
}

static void value_text(Field f, char *out, size_t n, u32 *col)
{
	*col = COL_TXT;
	switch (f) {
	case FD_NAME:  snprintf(out, n, "%s", g_wz.name); break;
	case FD_VMID:
		snprintf(out, n, "%d", g_wz.vmid);
		if (!pv_vmid_free(live_cluster(), g_wz.vmid)) *col = COL_DOWN;
		break;
	case FD_CORES: snprintf(out, n, "\xE2\x80\xB9 %d \xE2\x80\xBA", g_wz.cores); break;
	case FD_MEM:   snprintf(out, n, "\xE2\x80\xB9 %d MiB \xE2\x80\xBA", g_wz.memMiB); break;
	case FD_DISK:  snprintf(out, n, "\xE2\x80\xB9 %d GiB \xE2\x80\xBA", g_wz.diskGB); break;
	case FD_PASS:  snprintf(out, n, "%s", T(g_wz.genPass ? "wz.pass_gen" : (g_wz.pass[0] ? "wz.pass_typed" : "wz.pass_type")));
		if (!g_wz.genPass && !g_wz.pass[0]) *col = COL_WARN;
		break;
	case FD_START: case FD_UNPRIV: {
		bool on = f == FD_START ? g_wz.start : g_wz.unpriv;
		snprintf(out, n, "%s", on ? "\xE2\x9C\x93" : "-");
		*col = on ? COL_OK : COL_MUT;
		break;
	}
	case FD_STORE:
		snprintf(out, n, "\xE2\x80\xB9 %s \xE2\x80\xBA", g_wz.storage[0] ? g_wz.storage : "-");
		if (!g_wz.storage[0]) *col = COL_DOWN;
		break;
	case FD_BRIDGE: snprintf(out, n, "%s", g_wz.bridge); break;
	default: out[0] = 0; break;
	}
}


static bool settings_ok(void)
{
	const char *why = NULL;
	if (!pv_hostname_ok(g_wz.name)) why = "wz.bad_name";
	else if (!pv_vmid_ok(g_wz.vmid) || !pv_vmid_free(live_cluster(), g_wz.vmid)) why = "wz.bad_vmid";
	else if (!g_wz.storage[0]) why = "wz.no_disk_store";
	else if (g_wz.type == PV_LXC && !g_wz.genPass && !pv_password_ok(g_wz.pass)) why = "wz.bad_pass";
	if (!why) return true;
	w_toast(T(why), W_WARN);
	audio_play(SFX_ALERT);
	return false;
}

static void set_next(void)
{
	if (!settings_ok()) return;
	if (g_wz.type == PV_LXC && g_wz.genPass && !g_wz.pass[0] &&
	    !pv_gen_password(g_wz.pass, sizeof g_wz.pass, seal_random, NULL)) {
		g_wz.genPass = false;
		w_toast(T("wz.no_rng"), W_WARN);
		audio_play(SFX_ALERT);
		return;
	}
	audio_play(SFX_SELECT);
	s_sumAt = w_now();
	wz_push(&WZ_SUM_SCREEN);
}

static void set_input(u32 down, u32 held, float now)
{
	(void)now;
	if (!still_valid()) return;
	wz_req_tick();
	Field fl[FD_COUNT];
	int n = fields(fl);
	wl_set_count(&s_fl, n, SET_ROWS);
	if (ctl_down(&CTL_WZ_SETTINGS, CB_B, down)) { audio_play(SFX_BACK); wz_back(); return; }
	if (ctl_down(&CTL_WZ_SETTINGS, CB_X, down)) { set_next(); return; }
	if (wl_keys(&s_fl, down, held, SET_ROWS)) audio_play(SFX_MOVE);
	Field f = fl[s_fl.sel];
	bool num = f == FD_CORES || f == FD_MEM || f == FD_DISK;
	if (num ? w_repeat(down, held, KEY_LEFT) : (down & KEY_LEFT) != 0) adjust(f, -1);
	else if (num ? w_repeat(down, held, KEY_RIGHT) : (down & KEY_RIGHT) != 0) adjust(f, 1);
	if (ctl_down(&CTL_WZ_SETTINGS, CB_A, down)) edit(f);
}

static void set_draw(float now, float a)
{
	(void)now;
	header(2, a);
	Field fl[FD_COUNT];
	int n = fields(fl);
	wl_set_count(&s_fl, n, SET_ROWS);
	const float y0 = DK_TOP + 2.f;
	for (int r = 0; r < SET_ROWS; r++) {
		int i = s_fl.top + r;
		if (i >= n) break;
		float ry = y0 + SET_ROWH * (float)r;
		if (i == s_fl.sel) {
			r_round(DK_M, ry, DK_W, SET_ROWH - 3.f, 6.f, r_alpha(COL_PANEL_HI, a));
			r_rect(DK_M, ry + 5.f, 3.f, SET_ROWH - 13.f, r_alpha(COL_ACCENT, a));
		}
		char v[80];
		u32 c;
		value_text(fl[i], v, sizeof v, &c);
		float vw = r_text_data(F_BODY, v, DK_M + DK_W - 10.f, ry + 8.f, TS_MIN, r_alpha(c, a), AL_RIGHT, 130.f, i == s_fl.sel);
		(void)vw;
		r_ui(FIELD_KEY[fl[i]], NULL, DK_M + 12.f, ry + 8.f, r_alpha(COL_TXT, a), AL_LEFT);
	}
	wl_scrollbar(&s_fl, 320.f - 6.f, y0, SET_ROWH * SET_ROWS, SET_ROWS, a);
	int before = s_fl.sel;
	if (wl_touch(&s_fl, DK_M, y0, DK_W, SET_ROWH, SET_ROWS, a)) w_press(KEY_A);
	if (s_fl.sel != before) audio_play(SFX_MOVE);
	w_hints_ctl(&CTL_WZ_SETTINGS, 0, a);
}

const Screen WZ_SET_SCREEN = { NULL, set_input, set_draw, draw_top, &CTL_WZ_SETTINGS, NULL };



static void create(void)
{
	if (!settings_ok()) return;
	PvCreateCall c;
	bool ok = g_wz.type == PV_LXC ? wzct_call(&c) : wzvm_call(&c);
	if (!ok) { pv_wipe(&c, sizeof c); w_toast(T("act.invalid"), W_ERROR); audio_play(SFX_ALERT); return; }
	bool sent = actions_send(PVA_CREATE, g_wz.vmid, g_wz.name, c.method, c.path, c.form);
	pv_wipe(&c, sizeof c);
	if (sent) wz_close();
}

static void sum_input(u32 down, u32 held, float now)
{
	(void)held;
	if (!still_valid()) return;
	if (ctl_down(&CTL_WZ_SUMMARY, CB_B, down)) { audio_play(SFX_BACK); wz_back(); return; }
	if (ctl_down(&CTL_WZ_SUMMARY, CB_A, down) && now - s_sumAt >= GUARD_S) create();
}

static void big_button(float x, float y, float w, float h, const char *label, u32 fill, u32 fg, u32 key, float a)
{
	r_round(x, y, w, h, 8.f, r_alpha(fill, a));
	r_text_fit(F_BODY, label, x + w / 2.f, y + (h - TS_BODY) / 2.f + 2.f, TS_BODY, r_alpha(fg, a), AL_CENTER, w - 16.f);
	if (w_hit(x, y, w, h, a)) w_press(key);
}

static void sum_draw(float now, float a)
{
	(void)now;
	header(3, a);
	char l1[96], l2[128];
	snprintf(l1, sizeof l1, "%d \xC2\xB7 %s", g_wz.vmid, g_wz.name);
	r_text_data(F_BODY, l1, DK_M, 42.f, TS_BODY, r_alpha(COL_TXT, a), AL_LEFT, DK_W, true);
	snprintf(l2, sizeof l2, "%s \xC2\xB7 %s", g_wz.node, g_wz.srcLabel);
	r_text_data(F_BODY, l2, DK_M, 62.f, TS_MIN, r_alpha(COL_MUT, a), AL_LEFT, DK_W, true);
	if (g_wz.type == PV_LXC) {

		r_round(DK_M, 82.f, DK_W, 82.f, 6.f, r_alpha(COL_PANEL_HI, a));
		r_ui("wz.f.pass", NULL, DK_M + 10.f, 87.f, r_alpha(COL_MUT, a), AL_LEFT);
		if (g_wz.genPass) {
			r_text_fit(F_TITLE, g_wz.pass, DK_M + DK_W / 2.f, 108.f, TS_TITLE, r_alpha(COL_ACCENT_HI, a), AL_CENTER, DK_W - 20.f);
			r_ui("wz.s.pass_note", NULL, DK_M + 10.f, 136.f, r_alpha(COL_WARN, a), AL_LEFT);
		} else {
			r_ui("wz.s.pass_typed", NULL, DK_M + 10.f, 112.f, r_alpha(COL_TXT, a), AL_LEFT);
		}
	} else {
		char d[96];
		snprintf(d, sizeof d, T("wz.s.disk_fmt"), g_wz.diskGB, g_wz.storage);
		r_ui_str("wz.s.disk_fmt", "sum", d, DK_M, 88.f, r_alpha(COL_TXT, a), AL_LEFT);
		r_ui("wz.s.vm_note", NULL, DK_M, 110.f, r_alpha(COL_MUT, a), AL_LEFT);
	}
	const float by = 168.f, bh = 34.f;
	big_button(DK_M, by, 104.f, bh, T("btn.back"), COL_PANEL_HI, COL_TXT, KEY_B, a);
	big_button(DK_M + 112.f, by, DK_W - 112.f, bh, T("act.create"), COL_ACCENT, COL_ON_ACCENT, KEY_A, a);
	w_hints_ctl(&CTL_WZ_SUMMARY, 0, a);
}

const Screen WZ_SUM_SCREEN = { NULL, sum_input, sum_draw, draw_top, &CTL_WZ_SUMMARY, NULL };
