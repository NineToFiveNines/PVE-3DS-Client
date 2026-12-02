// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "cfgedit.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "actions.h"
#include "anim.h"
#include "audio.h"
#include "dashkit.h"
#include "i18n.h"
#include "kbd.h"
#include "live.h"
#include "pve_action.h"
#include "pve_config.h"
#include "pve_hw.h"
#include "pve_paths.h"
#include "pve_task.h"
#include "render.h"
#include "sheet.h"

#define ROW_H 30.f
#define ROWS  4
#define BODY_MAX 16384
#define SLOTS 4



typedef struct {
	bool       used;
	int        vmid;
	PvType     type;
	char       node[32];
	CfEdit     e;
	PvGuestRef ref;
	bool       haveRef;
	uint32_t   stamp;
} Slot;

static Slot     s_slots[SLOTS];
static Slot    *s_cur;
static uint32_t s_clock;
static bool     s_have;
static char    *s_cfgBody, *s_curBody;
static size_t   s_cfgLen, s_curLen;
static char     s_pending[CF_MAX][24];
static int      s_nPending;
static HwDev    s_dev[HW_MAX];
static int      s_nDev;
static WList    s_l;
static int      s_vmid;
static int      s_seq;
static bool     s_reload;
static bool     s_putConfig;
static bool     s_putResize;
static uint32_t s_waitGen;

static CfEdit *E(void) { return &s_cur->e; }



static void keep(char **dst, size_t *dlen, const char *body, size_t len)
{
	free(*dst);
	*dst = NULL;
	*dlen = 0;
	if (!body || !len || len > BODY_MAX) return;
	*dst = malloc(len + 1);
	if (!*dst) return;
	memcpy(*dst, body, len);
	(*dst)[len] = 0;
	*dlen = len;
}

static void compute_pending(void)
{
	s_nPending = 0;
	if (!s_cfgBody || !s_curBody) return;
	int n = cf_pending(s_cfgBody, s_cfgLen, s_curBody, s_curLen, s_pending, CF_MAX);
	s_nPending = n < 0 ? 0 : n;
}

static bool slot_busy(const Slot *s) { return s->used && (cf_changes(&s->e) || cf_conflicts(&s->e)); }

void cfgedit_reset(const char *node, PvType t, int vmid)
{
	s_have = false;
	s_nPending = 0;
	s_nDev = 0;
	s_seq = 0;
	s_reload = false;
	s_vmid = vmid;
	keep(&s_cfgBody, &s_cfgLen, NULL, 0);
	keep(&s_curBody, &s_curLen, NULL, 0);
	memset(&s_l, 0, sizeof s_l);

	Slot *pick = NULL;
	for (int i = 0; i < SLOTS; i++)
		if (s_slots[i].used && s_slots[i].vmid == vmid) pick = &s_slots[i];
	if (!pick)
		for (int i = 0; i < SLOTS && !pick; i++)
			if (!s_slots[i].used) pick = &s_slots[i];
	if (!pick)
		for (int i = 0; i < SLOTS; i++)
			if (!slot_busy(&s_slots[i]) && (!pick || s_slots[i].stamp < pick->stamp)) pick = &s_slots[i];
	s_cur = pick;
	if (!s_cur) return;
	if (!s_cur->used || s_cur->vmid != vmid) memset(s_cur, 0, sizeof *s_cur);
	s_cur->used = true;
	s_cur->vmid = vmid;
	s_cur->stamp = ++s_clock;
	if (node && node[0]) {
		if (s_cur->node[0] && s_cur->type != t && slot_busy(s_cur)) {
			memset(&s_cur->e, 0, sizeof s_cur->e);
			s_cur->haveRef = false;
		}
		snprintf(s_cur->node, sizeof s_cur->node, "%s", node);
		s_cur->type = t;
	}
}

void cfgedit_on_config(const char *body, size_t len)
{
	if (!s_cur) return;
	static CfEdit fresh;
	if (!cf_load(&fresh, s_cur->type, body, len, NULL)) return;
	if (slot_busy(s_cur)) cf_rebase(&s_cur->e, &fresh);
	else s_cur->e = fresh;
	s_have = true;
	keep(&s_cfgBody, &s_cfgLen, body, len);
	compute_pending();
	int n = hw_list(body, len, s_cur->type, s_dev, HW_MAX);
	s_nDev = n < 0 ? 0 : n;

	int gi = live_find_guest(s_vmid);
	if (gi >= 0 && (!s_cur->haveRef || !slot_busy(s_cur))) {
		const PvGuest *g = &live_cluster()->guests[gi];
		memset(&s_cur->ref, 0, sizeof s_cur->ref);
		s_cur->ref.vmid = s_vmid;
		s_cur->ref.type = s_cur->type;
		snprintf(s_cur->ref.node, sizeof s_cur->ref.node, "%s", g->node);
		snprintf(s_cur->ref.name, sizeof s_cur->ref.name, "%s", g->name);
		s_cur->ref.running = !strcmp(g->status, "running");
		s_cur->haveRef = true;
	}
}

void cfgedit_on_current(const char *body, size_t len)
{
	keep(&s_curBody, &s_curLen, body, len);
	compute_pending();
}

bool cfgedit_ready(void) { return s_cur && s_have; }
int  cfgedit_unsent(void) { return s_cur && s_have ? cf_changes(E()) + cf_conflicts(E()) : 0; }

int cfgedit_pending(char *keys, size_t n)
{
	if (keys && n) {
		keys[0] = 0;
		for (int i = 0; i < s_nPending; i++) {
			size_t l = strlen(keys);
			snprintf(keys + l, n - l, "%s%s", i ? ", " : "", s_pending[i]);
		}
	}
	return s_nPending;
}

bool cfgedit_take_reload(void)
{
	bool r = s_reload;
	s_reload = false;
	if (s_waitGen && actions_done_gen() != s_waitGen) { s_waitGen = 0; r = true; }
	return r;
}

static bool is_pending(int i)
{
	const char *k = cf_key(E(), i);
	for (int p = 0; k && p < s_nPending; p++)
		if (!strcmp(s_pending[p], k)) return true;
	return false;
}


static void shown(int i, const char *val, char *out, size_t n)
{
	const CfField *f = cf_field(E(), i);
	if (!f) { snprintf(out, n, "-"); return; }
	if (f->type == CF_BOOL) { snprintf(out, n, "%s", T(strcmp(val, "0") ? "set.on" : "set.off")); return; }
	if (!*val) { snprintf(out, n, "-"); return; }
	if (f->type == CF_MEM && !strcmp(f->id, "balloon") && !strcmp(val, "0")) { snprintf(out, n, "%s", T("set.off")); return; }
	static char tmp[CF_VAL_MAX * 2];
	cf_display(E(), i, val, tmp, sizeof tmp);
	size_t o = 0;
	for (const char *p = tmp; *p && o + 4 < n; p++) {
		if (*p == '\n') { memcpy(out + o, " / ", 3); o += 3; }
		else out[o++] = *p;
	}
	out[o] = 0;
}


static void dev_text(const HwDev *d, char *out, size_t n)
{
	switch (d->kind) {
	case HW_CDROM:  snprintf(out, n, "%s", T("hwe.cdrom")); break;
	case HW_UNUSED: snprintf(out, n, "%s \xC2\xB7 %s", T("hwe.unused"), d->vol); break;
	case HW_DISK:
		if (d->size) snprintf(out, n, "%d GiB \xC2\xB7 %s%s%s", hw_gib(d->size), d->storage, d->mount[0] ? " \xC2\xB7 " : "", d->mount);
		else snprintf(out, n, "%s", d->vol);
		break;
	case HW_NIC:
		if (d->tag) snprintf(out, n, "%s \xC2\xB7 %s \xC2\xB7 VLAN %d", d->model, d->bridge, d->tag);
		else snprintf(out, n, "%s \xC2\xB7 %s", d->model, d->bridge);
		break;
	}
}


static int rows_total(void) { return s_cur && s_have ? E()->n + s_nDev + 2 : 0; }



static bool identity_ok(void)
{
	PvRecheck rc = pv_guest_recheck(live_cluster(), &s_cur->ref, PVA_SNAPSHOT);
	if (rc == PV_RECHECK_GONE || rc == PV_RECHECK_CHANGED) { w_toast(T("cfe.gone"), W_ERROR); audio_play(SFX_ALERT); return false; }
	return true;
}

static void on_put(int seq, long status, const char *err, const char *body, size_t len)
{
	(void)err;
	(void)len;
	if (seq != s_seq) return;
	s_seq = 0;
	char upid[PV_UPID_MAX];
	if (status == 200 && s_putResize && pv_parse_upid_answer(body, len, upid, NULL)) {

		s_waitGen = actions_done_gen();
		actions_follow(PVA_RESIZE, s_vmid, s_cur ? s_cur->ref.name : "", upid);
		s_reload = true;
		if (ui_top() == &HW_FORM_SCREEN) ui_pop();
		return;
	}
	if (status == 200) {
		if (s_putConfig && s_cur) cf_revert_all(E());
		s_reload = true;
		w_toast(T("cfe.saved"), W_OK);
		audio_play(SFX_OK);
		if (ui_top() == &CFG_REVIEW_SCREEN || ui_top() == &HW_FORM_SCREEN) ui_pop();
		return;
	}
	PvError e;
	memset(&e, 0, sizeof e);
	pv_parse_error((int)status, body, &e);
	if (strstr(e.text, "modified") || strstr(e.text, "digest")) {

		s_reload = true;
		w_toast(T("cfe.changed"), W_WARN);
	} else if (status == 403) {
		w_toast(T("cfe.denied"), W_ERROR);
	} else {
		char m[200];
		snprintf(m, sizeof m, T("cfe.failed"), e.text[0] ? e.text : (status ? "HTTP" : "network"));
		w_toast(m, W_ERROR);
	}
	audio_play(SFX_ALERT);
}


static void send_put(const char *suffix, const char *form, bool general)
{
	if (s_seq || !s_cur) return;
	if (!strstr(form, "digest=")) { w_toast(T("cfe.no_digest"), W_ERROR); audio_play(SFX_ALERT); return; }
	if (!identity_ok()) return;
	char path[160];
	if (!pv_path_guest(path, sizeof path, s_cur->ref.node[0] ? s_cur->ref.node : s_cur->node, s_cur->type, s_vmid, suffix)) {
		w_toast(T("act.invalid"), W_ERROR);
		return;
	}
	s_putConfig = general;
	s_putResize = !strcmp(suffix, "resize");
	s_seq = live_request(JOB_ACTION, "PUT", path, form, on_put);
	if (!s_seq) { w_toast(T("act.busy"), W_WARN); audio_play(SFX_ALERT); return; }
	audio_play(SFX_SELECT);
}


static void send_hw(const char *suffix, char *form, size_t cap)
{
	if (!E()->digest[0] || !hw_with_digest(form, cap, E()->digest)) { w_toast(T("cfe.no_digest"), W_ERROR); audio_play(SFX_ALERT); return; }
	send_put(suffix, form, false);
}



static int  s_field;
static char s_before[CF_VAL_MAX];
static int  s_devSel;
static HwDev s_pin;



static const HwDev *pinned(void)
{
	int i = hw_find(s_dev, s_nDev, &s_pin);
	if (i < 0) { w_toast(T("hwe.changed"), W_WARN); audio_play(SFX_ALERT); return NULL; }
	s_devSel = i;
	return &s_dev[i];
}

typedef enum { HF_ADD_DISK, HF_RESIZE, HF_NIC_ADD, HF_NIC_EDIT } HwMode;
static HwMode s_hwMode;
static void hw_open(HwMode m);

static void open_field(int i)
{
	const CfField *f = cf_field(E(), i);
	if (!f) return;
	if (E()->v[i].locked) { w_toast(T("cfe.err.locked"), W_INFO); audio_play(SFX_ALERT); return; }
	s_field = i;
	memcpy(s_before, E()->v[i].val, sizeof s_before);
	audio_play(SFX_SELECT);
	ui_push(&CFG_FIELD_SCREEN);
}



enum { DV_RESIZE, DV_DETACH, DV_REMOVE, DV_NIC_EDIT, DV_NIC_REMOVE, DV_SURE, DV_SURE2, DV_NO };

static void dev_send_delete(void)
{
	const HwDev *d = pinned();
	if (!d) return;
	static char form[256];
	const char *err = NULL;
	if (!hw_detach(d, form, sizeof form, &err)) { w_toast(T(err), W_ERROR); audio_play(SFX_ALERT); return; }
	send_hw("config", form, sizeof form);
}

static void dev_pick(int id)
{
	if (id == DV_NO) return;
	const HwDev *d = pinned();
	if (!d) return;
	switch (id) {
	case DV_RESIZE:   hw_open(HF_RESIZE); return;
	case DV_NIC_EDIT: hw_open(HF_NIC_EDIT); return;
	case DV_DETACH:
	case DV_REMOVE:
	case DV_NIC_REMOVE: {

		SheetItem q[2] = { { id == DV_DETACH ? "hwe.detach_q" : id == DV_REMOVE ? "hwe.remove_q" : "hwe.remove_nic", DV_SURE, true, true },
		                   { "btn.cancel", DV_NO, true, false } };
		sheet_open(d->key, q, 2, dev_pick);
		return;
	}
	case DV_SURE: {

		SheetItem q[2] = { { "act.sure", DV_SURE2, true, true }, { "btn.cancel", DV_NO, true, false } };
		sheet_open(d->key, q, 2, dev_pick);
		return;
	}
	case DV_SURE2: {

		char hint[64], typed[12], want[12];
		snprintf(hint, sizeof hint, T("act.type_vmid"), s_vmid);
		snprintf(want, sizeof want, "%d", s_vmid);
		KbdResult r = kbd_edit(hint, NULL, typed, sizeof typed, KBD_NUMBER);
		if (r == KBD_RES_CANCEL) return;
		if (r != KBD_RES_OK || strcmp(typed, want)) { w_toast(T("act.vmid_wrong"), W_WARN); audio_play(SFX_ALERT); return; }
		dev_send_delete();
		return;
	}
	default: return;
	}
}

static void dev_menu(int d)
{
	s_devSel = d;
	s_pin = s_dev[d];
	const HwDev *dv = &s_dev[d];
	SheetItem it[3];
	int n = 0;
	switch (dv->kind) {
	case HW_DISK:
		it[n++] = (SheetItem){ "hwe.resize", DV_RESIZE, true, false };
		if (strcmp(dv->key, "rootfs")) it[n++] = (SheetItem){ "hwe.detach", DV_DETACH, true, true };
		break;
	case HW_UNUSED: it[n++] = (SheetItem){ "hwe.remove", DV_REMOVE, true, true }; break;
	case HW_NIC:
		it[n++] = (SheetItem){ "btn.edit", DV_NIC_EDIT, true, false };
		it[n++] = (SheetItem){ "hwe.remove_nic", DV_NIC_REMOVE, true, true };
		break;
	case HW_CDROM: w_toast(T("hwe.cdrom_note"), W_INFO); audio_play(SFX_ALERT); return;
	}
	audio_play(SFX_SELECT);
	sheet_open(dv->key, it, n, dev_pick);
}

void cfgedit_input(u32 down, u32 held)
{
	if (!s_cur) { if (down & (KEY_DUP | KEY_DDOWN)) w_toast(T("cfe.slots_full"), W_WARN); return; }
	if (!s_have) return;
	int total = rows_total();
	wl_set_count(&s_l, total, ROWS);
	if (wl_keys(&s_l, down, held, ROWS)) audio_play(SFX_MOVE);
	if (ctl_down(&CTL_GUEST_CONFIG, CB_A, down)) {
		int i = s_l.sel, n = E()->n;
		if (i < n) open_field(i);
		else if (i < n + s_nDev) dev_menu(i - n);
		else if (i == n + s_nDev) { audio_play(SFX_SELECT); hw_open(HF_ADD_DISK); }
		else { audio_play(SFX_SELECT); hw_open(HF_NIC_ADD); }
	}
	if (ctl_down(&CTL_GUEST_CONFIG, CB_X, down)) {
		if (!cfgedit_unsent()) { w_toast(T("cfe.none"), W_INFO); audio_play(SFX_ALERT); return; }
		audio_play(SFX_SELECT);
		ui_push(&CFG_REVIEW_SCREEN);
	}
}

void cfgedit_draw(float y0, float a)
{
	if (!s_cur) { dk_empty(T("cfe.slots_full"), 100.f, a); return; }
	if (!s_have) return;
	float y = y0;
	if (s_nPending) {

		r_round(WG_M, y, WG_W, 40.f, 6.f, r_alpha(COL_PANEL, a));
		r_rect(WG_M, y + 6.f, 3.f, 28.f, r_alpha(COL_WARN, a));
		r_ui("cfe.pending_short", NULL, WG_M + 10.f, y + 3.f, r_alpha(COL_WARN, a), AL_LEFT);
		y += 44.f;
	}
	int rows = (int)((WG_HINT_Y - 4.f - y) / ROW_H);
	if (rows > ROWS) rows = ROWS;
	int total = rows_total(), n = E()->n;
	wl_set_count(&s_l, total, rows);
	static char v[CF_VAL_MAX * 2];
	for (int r = 0; r < rows; r++) {
		int i = s_l.top + r;
		if (i >= total) break;
		float ry = y + ROW_H * (float)r;
		bool sel = i == s_l.sel;
		if (sel) {
			r_round(WG_M, ry, WG_W, ROW_H - 3.f, 5.f, r_alpha(COL_PANEL_HI, a));
			r_rect(WG_M, ry + 6.f, 3.f, ROW_H - 15.f, r_alpha(COL_ACCENT, a));
		}
		if (i == n) r_rect(WG_M + 8.f, ry - 2.f, WG_W - 16.f, 1.f, r_alpha(COL_BORDER, a));
		if (i < n) {
			const CfField *f = cf_field(E(), i);
			r_ui(f->label, "cfg", WG_M + 10.f, ry + 8.f, r_alpha(COL_MUT, a), AL_LEFT);
			shown(i, E()->v[i].val, v, sizeof v);
			bool dirty = cf_dirty(E(), i), conflict = E()->v[i].conflict;
			float vx = WG_M + 152.f, vw = WG_W - 152.f - 22.f;
			r_text_data(F_BODY, v, vx, ry + 8.f, TS_MIN, r_alpha(conflict ? COL_DOWN : dirty ? COL_ACCENT_HI : COL_TXT, a), AL_LEFT,
			            vw, sel);

			if (conflict) r_text(F_BODY, "!", WG_M + WG_W - 10.f, ry + 8.f, TS_MIN, r_alpha(COL_DOWN, a), AL_CENTER);
			else if (dirty) r_circle(WG_M + WG_W - 10.f, ry + 14.f, 4.f, r_alpha(COL_ACCENT, a));
			else if (is_pending(i)) r_ring(WG_M + WG_W - 10.f, ry + 14.f, 3.f, 5.f, 0.f, 6.2832f, r_alpha(COL_WARN, a));
		} else if (i < n + s_nDev) {
			const HwDev *d = &s_dev[i - n];
			r_text_data(F_BODY, d->key, WG_M + 10.f, ry + 8.f, TS_MIN, r_alpha(COL_MUT, a), AL_LEFT, 136.f, sel);
			dev_text(d, v, sizeof v);
			r_text_data(F_BODY, v, WG_M + 152.f, ry + 8.f, TS_MIN, r_alpha(COL_TXT, a), AL_LEFT, WG_W - 160.f, sel);
		} else {
			r_ui(i == n + s_nDev ? "hwe.add_disk" : "hwe.add_nic", "row", WG_M + 10.f, ry + 7.f, r_alpha(COL_ACCENT_HI, a), AL_LEFT);
		}
		if (w_hit(WG_M, ry, WG_W, ROW_H - 3.f, a)) {
			if (sel) w_press(KEY_A);
			else { s_l.sel = i; audio_play(SFX_MOVE); }
		}
	}
	wl_scrollbar(&s_l, 320.f - 6.f, y, ROW_H * (float)rows, rows, a);
}

void cfgedit_draw_top(float x, float y, float w, float a)
{
	if (!cfgedit_ready() || s_l.sel >= rows_total()) return;
	int i = s_l.sel, n = E()->n;
	if (i >= n) {
		if (i < n + s_nDev) {
			const HwDev *d = &s_dev[i - n];
			r_text_data(F_BODY, d->key, x, y, TS_MIN, r_alpha(COL_MUT, a), AL_LEFT, w, true);
			r_text_box(F_BODY, d->raw, x, y + 22.f, TS_MIN, r_alpha(COL_TXT, a), AL_LEFT, w, 4);
		} else r_ui(i == n + s_nDev ? "hwe.add_disk_d" : "hwe.add_nic_d", NULL, x, y, r_alpha(COL_MUT, a), AL_LEFT);
		return;
	}
	const CfField *f = cf_field(E(), i);
	r_ui(f->label, "top", x, y, r_alpha(COL_MUT, a), AL_LEFT);
	static char v[CF_VAL_MAX * 2], o[CF_VAL_MAX * 2], line[CF_VAL_MAX * 2 + 64];
	const char *val = E()->v[i].val;
	if (!strcmp(f->id, "description")) r_text_box(F_BODY, val[0] ? val : "-", x, y + 22.f, TS_MIN, r_alpha(COL_TXT, a), AL_LEFT, w, 4);
	else {
		shown(i, val, v, sizeof v);
		r_text_box(F_BODY, v, x, y + 22.f, TS_BODY, r_alpha(COL_TXT, a), AL_LEFT, w, 2);
	}
	if (E()->v[i].locked) r_ui("cfe.err.locked", NULL, x, y + 98.f, r_alpha(COL_WARN, a), AL_LEFT);
	else if (E()->v[i].conflict) {
		shown(i, E()->v[i].theirs, o, sizeof o);
		snprintf(line, sizeof line, T("cfe.server_now"), o);
		r_ui_str("cfe.server_now", NULL, line, x, y + 98.f, r_alpha(COL_DOWN, a), AL_LEFT);
	} else if (cf_dirty(E(), i)) {
		shown(i, E()->v[i].orig, o, sizeof o);
		snprintf(line, sizeof line, T("cfe.was"), o);
		r_ui_str("cfe.was", NULL, line, x, y + 98.f, r_alpha(COL_ACCENT_HI, a), AL_LEFT);
	} else if (is_pending(i)) r_ui("cfe.pending_field", NULL, x, y + 98.f, r_alpha(COL_WARN, a), AL_LEFT);
}



static float s_at;
static const char *s_err;

static bool is_text(const CfField *f) { return f->type == CF_TEXT || f->type == CF_TAGS; }

static void keyboard(void)
{
	const CfField *f = cf_field(E(), s_field);
	if (!f) return;
	static char out[CF_VAL_MAX];
	KbdMode m = !is_text(f) ? KBD_NUMBER : !strcmp(f->id, "description") ? KBD_MULTILINE : KBD_TEXT;
	KbdResult r = kbd_edit(T(f->label), E()->v[s_field].val, out, sizeof out, m);
	if (r == KBD_RES_CANCEL) return;
	if (r == KBD_RES_TOO_LONG) { s_err = "cfe.err.long"; audio_play(SFX_ALERT); return; }
	if (r == KBD_RES_EMPTY && !(is_text(f) && f->min == 0)) { s_err = "cfe.err.value"; audio_play(SFX_ALERT); return; }
	const char *err = NULL;
	if (!cf_set(E(), s_field, r == KBD_RES_EMPTY ? "" : out, &err)) { s_err = err; audio_play(SFX_ALERT); }
	else { s_err = NULL; audio_play(SFX_SELECT); }
}

static void field_enter(void)
{
	s_at = w_now();
	s_err = NULL;
	const CfField *f = cf_field(E(), s_field);
	if (f && is_text(f) && !E()->v[s_field].conflict) keyboard();
}


enum { CF_KEEP, CF_THEIRS };
static void conflict_pick(int id)
{
	if (id == CF_KEEP) cf_resolve(E(), s_field, true);
	else if (id == CF_THEIRS) cf_resolve(E(), s_field, false);
}

static void field_input(u32 down, u32 held, float now)
{
	(void)now;
	const CfField *f = cf_field(E(), s_field);
	if (!f) { ui_pop(); return; }
	bool conflict = E()->v[s_field].conflict;
	if (ctl_down(&CTL_CFG_FIELD, CB_B, down)) {
		memcpy(E()->v[s_field].val, s_before, sizeof s_before);
		audio_play(SFX_BACK);
		ui_pop();
		return;
	}
	if (ctl_down(&CTL_CFG_FIELD, CB_START, down) && conflict) {
		SheetItem it[2] = { { "cfe.keep_mine", CF_KEEP, true, false }, { "cfe.use_server", CF_THEIRS, true, false } };
		sheet_open(T(f->label), it, 2, conflict_pick);
		return;
	}
	if (ctl_down(&CTL_CFG_FIELD, CB_A, down)) {
		if (conflict) { w_toast(T("cfe.choose"), W_WARN); audio_play(SFX_ALERT); return; }
		audio_play(SFX_OK);
		ui_pop();
		return;
	}
	if (ctl_down(&CTL_CFG_FIELD, CB_X, down) && !conflict) { keyboard(); return; }
	int dir = 0, times = 1;
	if (w_repeat(down, held, KEY_DRIGHT) || w_repeat(down, held, KEY_CPAD_RIGHT)) dir = 1;
	if (w_repeat(down, held, KEY_DLEFT) || w_repeat(down, held, KEY_CPAD_LEFT)) dir = -1;
	if (w_repeat(down, held, KEY_DUP)) { dir = 1; times = 8; }
	if (w_repeat(down, held, KEY_DDOWN)) { dir = -1; times = 8; }
	if (dir && !is_text(f) && !conflict) {
		bool moved = false;
		for (int k = 0; k < (f->type == CF_ENUM || f->type == CF_BOOL ? 1 : times); k++) moved |= cf_step(E(), s_field, dir);
		s_err = NULL;
		audio_play(moved ? SFX_MOVE : SFX_ALERT);
	}
}

static void field_draw(float now, float a)
{
	float u = an_out_cubic(an_span(now - s_at, 0.f, W_SLIDE_S + 0.1f)) * a;
	const CfField *f = cf_field(E(), s_field);
	if (!f) return;
	r_ui(f->label, "title", WG_TITLE_X, 10.f, r_alpha(COL_TXT, u), AL_LEFT);
	static char v[CF_VAL_MAX * 2], o[CF_VAL_MAX * 2], line[CF_VAL_MAX * 2 + 64];
	bool text = is_text(f), note = !strcmp(f->id, "description"), conflict = E()->v[s_field].conflict;
	float bx = text ? WG_M : WG_M + 44.f, bw = text ? WG_W : WG_W - 88.f;
	float bh = note ? 96.f : 44.f;
	r_round(bx, 42.f, bw, bh, 8.f, r_alpha(COL_PANEL_HI, u));
	if (note) r_text_box(F_BODY, E()->v[s_field].val[0] ? E()->v[s_field].val : "-", bx + 8.f, 48.f, TS_MIN, r_alpha(COL_TXT, u),
	                     AL_LEFT, bw - 16.f, 4);
	else {
		shown(s_field, E()->v[s_field].val, v, sizeof v);
		r_text_data(F_TITLE, v, bx + bw / 2.f, 54.f, TS_TITLE, r_alpha(COL_TXT, u), AL_CENTER, bw - 16.f, true);
	}
	if (w_hit(bx, 42.f, bw, bh, u)) w_press(KEY_X);
	if (!text) {
		w_button(WG_M, 42.f, 38.f, 44.f, "-", false, KEY_DLEFT, u);
		w_button(WG_M + WG_W - 38.f, 42.f, 38.f, 44.f, "+", false, KEY_DRIGHT, u);
	}
	float y = 42.f + bh + 8.f;
	if (conflict) {
		shown(s_field, E()->v[s_field].theirs, o, sizeof o);
		snprintf(line, sizeof line, T("cfe.server_now"), o);
		r_ui_str("cfe.server_now", NULL, line, WG_M, y, r_alpha(COL_DOWN, u), AL_LEFT);
		r_ui("cfe.choose", NULL, WG_M, y + 20.f, r_alpha(COL_MUT, u), AL_LEFT);
	} else {

		char lim[96] = "";
		if (f->type == CF_INT || f->type == CF_ORDER) snprintf(lim, sizeof lim, T("cfe.range"), f->min, f->max);
		else if (f->type == CF_MEM) snprintf(lim, sizeof lim, T("cfe.range_mib"), f->min, f->max);
		if (lim[0]) r_ui_str(f->type == CF_MEM ? "cfe.range_mib" : "cfe.range", NULL, lim, WG_M, y, r_alpha(COL_MUT, u), AL_LEFT);
		if (f->restart) r_ui("cfe.restart_note", NULL, WG_M, y + 20.f, r_alpha(COL_MUT, u), AL_LEFT);
	}
	if (s_err) r_ui(s_err, NULL, WG_M, 168.f, r_alpha(COL_DOWN, u), AL_LEFT);
	w_hints_ctl(&CTL_CFG_FIELD, conflict ? CTL_BIT(CB_X) : CTL_BIT(CB_START), a);
}

static void field_top(float now, float a)
{
	const Screen *g = ui_under();
	if (g && g->draw_top) g->draw_top(now, a);
}

const Screen CFG_FIELD_SCREEN = { field_enter, field_input, field_draw, field_top, &CTL_CFG_FIELD, NULL };



static WList s_rl;
static float s_rAt;

static void send_changes(void)
{
	if (s_seq) return;
	if (cf_conflicts(E())) { w_toast(T("cfe.conflicts"), W_WARN); audio_play(SFX_ALERT); return; }
	if (!E()->digest[0]) { w_toast(T("cfe.no_digest"), W_ERROR); audio_play(SFX_ALERT); return; }
	static char form[4096];
	if (!cf_form(E(), form, sizeof form)) { w_toast(T("cfe.too_long"), W_ERROR); audio_play(SFX_ALERT); return; }
	send_put("config", form, true);
}

static int changed_rows(int out[CF_MAX])
{
	int n = 0;
	for (int i = 0; i < E()->n; i++)
		if (cf_dirty(E(), i) || E()->v[i].conflict) out[n++] = i;
	return n;
}

static void review_enter(void) { s_rAt = w_now(); memset(&s_rl, 0, sizeof s_rl); }

enum { RV_DISCARD, RV_KEEP };
static void discard_pick(int id)
{
	if (id != RV_DISCARD) return;
	cf_revert_all(E());
	w_toast(T("cfe.discarded"), W_INFO);
	if (ui_top() == &CFG_REVIEW_SCREEN) ui_pop();
}

static void review_input(u32 down, u32 held, float now)
{
	(void)now;
	int idx[CF_MAX], n = changed_rows(idx);
	wl_set_count(&s_rl, n, 2);
	wl_keys(&s_rl, down, held, 2);
	if (s_seq) return;
	if (ctl_down(&CTL_CFG_REVIEW, CB_B, down)) { audio_play(SFX_BACK); ui_pop(); return; }
	if (ctl_down(&CTL_CFG_REVIEW, CB_X, down)) {

		SheetItem it[2] = { { "cfe.discard_yes", RV_DISCARD, true, true }, { "btn.cancel", RV_KEEP, true, false } };
		sheet_open(T("cfe.discard_q"), it, 2, discard_pick);
		return;
	}
	if (ctl_down(&CTL_CFG_REVIEW, CB_A, down) && n) send_changes();
}

static void review_draw(float now, float a)
{
	float u = an_out_cubic(an_span(now - s_rAt, 0.f, W_SLIDE_S + 0.1f)) * a;
	r_ui("cfe.review_title", NULL, WG_TITLE_X, 10.f, r_alpha(COL_TXT, u), AL_LEFT);
	int idx[CF_MAX], n = changed_rows(idx);
	wl_set_count(&s_rl, n, 2);
	const float y0 = 44.f, rh = 44.f;
	static char o[CF_VAL_MAX * 2], v[CF_VAL_MAX * 2], line[CF_VAL_MAX * 4 + 8];
	for (int r = 0; r < 2 && s_rl.top + r < n; r++) {
		int i = idx[s_rl.top + r];
		float y = y0 + rh * (float)r;
		bool conflict = E()->v[i].conflict;
		r_round(WG_M, y, WG_W, rh - 4.f, 6.f, r_alpha(COL_PANEL, u));
		if (conflict) r_rect(WG_M, y + 6.f, 3.f, rh - 16.f, r_alpha(COL_DOWN, u));
		r_ui(cf_field(E(), i)->label, "cfg", WG_M + 10.f, y + 5.f, r_alpha(COL_MUT, u), AL_LEFT);
		shown(i, conflict ? E()->v[i].theirs : E()->v[i].orig, o, sizeof o);
		shown(i, E()->v[i].val, v, sizeof v);
		snprintf(line, sizeof line, "%s \xE2\x86\x92 %s", o, v);
		r_text_data(F_BODY, line, WG_M + 10.f, y + 22.f, TS_MIN, r_alpha(conflict ? COL_DOWN : COL_TXT, u), AL_LEFT, WG_W - 20.f,
		            r == s_rl.sel - s_rl.top);
	}
	wl_scrollbar(&s_rl, 320.f - 6.f, y0, rh * 2.f, 2, u);
	if (cf_conflicts(E())) r_ui("cfe.conflicts", NULL, WG_M, 138.f, r_alpha(COL_DOWN, u), AL_LEFT);
	else if (s_cur->ref.running) r_ui("cfe.running_note", NULL, WG_M, 138.f, r_alpha(COL_WARN, u), AL_LEFT);
	if (s_seq) r_ui("cfe.saving", NULL, 160.f, 182.f, r_alpha(COL_ACCENT_HI, u), AL_CENTER);
	u32 hide = s_seq ? (CTL_BIT(CB_A) | CTL_BIT(CB_X) | CTL_BIT(CB_B)) : cf_conflicts(E()) ? CTL_BIT(CB_A) : 0;
	w_hints_ctl(&CTL_CFG_REVIEW, hide, a);
}

const Screen CFG_REVIEW_SCREEN = { review_enter, review_input, review_draw, field_top, &CTL_CFG_REVIEW, NULL };



typedef enum { HF_BUS, HF_STORE, HF_SIZE, HF_MOUNT, HF_MODEL, HF_BRIDGE, HF_TAG, HF_FW, HF_NEWMAC, HF_COUNT } HfField;
static const char *const HF_KEY[HF_COUNT] = { "hwe.f.bus", "hwe.f.storage", "hwe.f.size", "hwe.f.mount", "hwe.f.model",
                                              "hwe.f.bridge", "hwe.f.tag", "hwe.f.firewall", "hwe.f.newmac" };
static HfField s_hf[HF_COUNT];
static int     s_nhf;
static WList   s_hl;
static int     s_bus, s_store, s_sizeGiB, s_minGiB, s_model, s_tag;
static bool    s_fw, s_newMac;
static char    s_mount[64], s_bridge[32];
static char    s_stores[16][48];
static int     s_nStores;

static void hw_err(const char *key)
{
	if (!key) return;
	w_toast(T(key), W_ERROR);
	audio_play(SFX_ALERT);
}

static void load_stores(void)
{
	s_nStores = 0;
	const PvCluster *c = live_cluster();
	const char *want = s_cur->type == PV_LXC ? "rootdir" : "images";
	const char *node = s_cur->ref.node[0] ? s_cur->ref.node : s_cur->node;
	for (int i = 0; i < c->nStores && s_nStores < 16; i++) {
		const PvStore *st = &c->stores[i];
		if (!st->active || strcmp(st->node, node) || !strstr(st->content, want)) continue;
		snprintf(s_stores[s_nStores++], sizeof s_stores[0], "%s", st->id);
	}
}

static void hw_open(HwMode m)
{
	if (!s_cur || !s_have) return;
	s_hwMode = m;
	s_nhf = 0;
	memset(&s_hl, 0, sizeof s_hl);
	bool vm = s_cur->type == PV_QEMU;
	const HwDev *d = NULL;
	if (m == HF_RESIZE || m == HF_NIC_EDIT) {
		if (!(d = pinned())) return;
		if (m == HF_RESIZE && !d->size) { w_toast(T("hwe.err.size_unknown"), W_WARN); audio_play(SFX_ALERT); return; }
		if (m == HF_NIC_EDIT && d->tooLong) { w_toast(T("hwe.err.long"), W_WARN); audio_play(SFX_ALERT); return; }
	}
	switch (m) {
	case HF_ADD_DISK:
		load_stores();
		if (!s_nStores) { w_toast(T("hwe.no_store"), W_WARN); audio_play(SFX_ALERT); return; }
		if (vm) s_hf[s_nhf++] = HF_BUS;
		s_hf[s_nhf++] = HF_STORE;
		s_hf[s_nhf++] = HF_SIZE;
		if (!vm) s_hf[s_nhf++] = HF_MOUNT;
		s_bus = 0;
		s_store = 0;
		s_sizeGiB = 8;
		s_minGiB = 1;
		snprintf(s_mount, sizeof s_mount, "/mnt/data");
		break;
	case HF_RESIZE:
		s_hf[s_nhf++] = HF_SIZE;
		s_minGiB = hw_gib(d->size) + 1;
		s_sizeGiB = s_minGiB;
		break;
	case HF_NIC_ADD:
	case HF_NIC_EDIT:
		if (vm) s_hf[s_nhf++] = HF_MODEL;
		s_hf[s_nhf++] = HF_BRIDGE;
		s_hf[s_nhf++] = HF_TAG;
		s_hf[s_nhf++] = HF_FW;
		if (d) s_hf[s_nhf++] = HF_NEWMAC;
		s_model = 0;
		for (int i = 0; d && HW_NIC_MODELS[i]; i++)
			if (!strcmp(d->model, HW_NIC_MODELS[i])) s_model = i;
		snprintf(s_bridge, sizeof s_bridge, "%s", d && d->bridge[0] ? d->bridge : "vmbr0");
		s_tag = d ? d->tag : 0;
		s_fw = d ? d->firewall : false;
		s_newMac = false;
		break;
	}
	ui_push(&HW_FORM_SCREEN);
}

static int count_of(const char *const *list)
{
	int n = 0;
	while (list[n]) n++;
	return n;
}

static void hf_value(HfField f, char *out, size_t n)
{
	switch (f) {
	case HF_BUS:    snprintf(out, n, "%s", HW_BUSES[s_bus]); break;
	case HF_STORE:  snprintf(out, n, "%s", s_nStores ? s_stores[s_store] : "-"); break;
	case HF_SIZE:   snprintf(out, n, "%d GiB", s_sizeGiB); break;
	case HF_MOUNT:  snprintf(out, n, "%s", s_mount); break;
	case HF_MODEL:  snprintf(out, n, "%s", HW_NIC_MODELS[s_model]); break;
	case HF_BRIDGE: snprintf(out, n, "%s", s_bridge); break;
	case HF_TAG:    if (s_tag) snprintf(out, n, "%d", s_tag); else snprintf(out, n, "%s", T("hwe.none")); break;
	case HF_FW:     snprintf(out, n, "%s", T(s_fw ? "set.on" : "set.off")); break;
	case HF_NEWMAC: snprintf(out, n, "%s", T(s_newMac ? "set.on" : "set.off")); break;
	default:        out[0] = 0; break;
	}
}

static void hf_step(HfField f, int dir)
{
	switch (f) {
	case HF_BUS:   s_bus = (s_bus + dir + count_of(HW_BUSES)) % count_of(HW_BUSES); break;
	case HF_STORE: if (s_nStores) s_store = (s_store + dir + s_nStores) % s_nStores; break;
	case HF_SIZE:
		s_sizeGiB += dir;
		if (s_sizeGiB < s_minGiB) s_sizeGiB = s_minGiB;
		if (s_sizeGiB > 65536) s_sizeGiB = 65536;
		break;
	case HF_MODEL: s_model = (s_model + dir + count_of(HW_NIC_MODELS)) % count_of(HW_NIC_MODELS); break;
	case HF_TAG:
		s_tag += dir;
		if (s_tag < 0) s_tag = 0;
		if (s_tag > 4094) s_tag = 4094;
		break;
	case HF_FW:     s_fw = !s_fw; break;
	case HF_NEWMAC: s_newMac = !s_newMac; break;
	default: break;
	}
}

static void hf_keyboard(HfField f)
{
	char out[64];
	KbdResult r;
	switch (f) {
	case HF_SIZE: case HF_TAG: {
		char init[16];
		snprintf(init, sizeof init, "%d", f == HF_SIZE ? s_sizeGiB : s_tag);
		r = kbd_edit(T(HF_KEY[f]), init, out, 12, KBD_NUMBER);
		if (r == KBD_RES_CANCEL) return;
		if (r != KBD_RES_OK) { hw_err("cfe.err.number"); return; }
		int v = atoi(out);
		if (f == HF_SIZE) {
			if (v < s_minGiB) { hw_err(s_hwMode == HF_RESIZE ? "hwe.err.shrink" : "hwe.err.size"); return; }
			s_sizeGiB = v > 65536 ? 65536 : v;
		} else {
			if (v < 0 || v > 4094) { hw_err("hwe.err.tag"); return; }
			s_tag = v;
		}
		break;
	}
	case HF_MOUNT:
		r = kbd_edit(T(HF_KEY[f]), s_mount, out, sizeof s_mount, KBD_TEXT);
		if (r == KBD_RES_CANCEL) return;
		if (r != KBD_RES_OK || hw_check_mount(out)) { hw_err("hwe.err.mount"); return; }
		snprintf(s_mount, sizeof s_mount, "%s", out);
		break;
	case HF_BRIDGE:
		r = kbd_edit(T(HF_KEY[f]), s_bridge, out, sizeof s_bridge, KBD_TEXT);
		if (r == KBD_RES_CANCEL) return;
		if (r != KBD_RES_OK || hw_check_bridge(out)) { hw_err("hwe.err.bridge"); return; }
		memcpy(s_bridge, out, sizeof s_bridge - 1);
		s_bridge[sizeof s_bridge - 1] = 0;
		break;
	default:
		hf_step(f, 1);
		return;
	}
}


static bool hw_body(char *form, size_t cap, const char **err, const char **suffix)
{
	*suffix = "config";
	switch (s_hwMode) {
	case HF_ADD_DISK:
		return hw_add_disk(s_cur->type, s_dev, s_nDev, HW_BUSES[s_bus], s_stores[s_store], s_sizeGiB, s_mount, form, cap, err);
	case HF_RESIZE:
		*suffix = "resize";
		if (!pinned()) { *err = NULL; return false; }
		return hw_resize(&s_dev[s_devSel], s_sizeGiB, form, cap, err);
	case HF_NIC_ADD:
	case HF_NIC_EDIT: {
		HwNic n;
		memset(&n, 0, sizeof n);
		snprintf(n.model, sizeof n.model, "%s", HW_NIC_MODELS[s_model]);
		snprintf(n.bridge, sizeof n.bridge, "%s", s_bridge);
		n.tag = s_tag;
		n.firewall = s_fw;
		n.newMac = s_newMac;
		if (s_hwMode == HF_NIC_EDIT && !pinned()) { *err = NULL; return false; }
		return hw_nic(s_cur->type, s_hwMode == HF_NIC_EDIT ? &s_dev[s_devSel] : NULL, s_dev, s_nDev, &n, form, cap, err);
	}
	}
	return false;
}

enum { HA_GO, HA_NO };
static void hw_apply_pick(int id)
{
	if (id != HA_GO) return;
	static char form[2048];
	const char *err = NULL, *suffix;
	if (!hw_body(form, sizeof form, &err, &suffix)) { hw_err(err); return; }
	send_hw(suffix, form, sizeof form);
}

static void hw_input(u32 down, u32 held, float now)
{
	(void)now;
	wl_set_count(&s_hl, s_nhf, 5);
	if (wl_keys(&s_hl, down, held, 5)) audio_play(SFX_MOVE);
	if (s_seq) return;
	if (ctl_down(&CTL_HW_FORM, CB_B, down)) { audio_play(SFX_BACK); ui_pop(); return; }
	HfField f = s_hf[s_hl.sel];
	if (w_repeat(down, held, KEY_DRIGHT)) { hf_step(f, 1); audio_play(SFX_MOVE); }
	if (w_repeat(down, held, KEY_DLEFT)) { hf_step(f, -1); audio_play(SFX_MOVE); }
	if (ctl_down(&CTL_HW_FORM, CB_A, down)) { audio_play(SFX_SELECT); hf_keyboard(f); }
	if (ctl_down(&CTL_HW_FORM, CB_X, down)) {

		static char form[2048];
		const char *err = NULL, *suffix;
		if (!hw_body(form, sizeof form, &err, &suffix)) { hw_err(err); return; }
		SheetItem it[2] = { { "btn.apply", HA_GO, true, false }, { "btn.cancel", HA_NO, true, false } };
		static const char *const Q[] = { "hwe.q_add_disk", "hwe.q_resize", "hwe.q_add_nic", "hwe.q_edit_nic" };
		sheet_open(T(Q[s_hwMode]), it, 2, hw_apply_pick);
	}
}

static void hw_draw(float now, float a)
{
	(void)now;
	static const char *const TITLE[] = { "hwe.add_disk", "hwe.resize", "hwe.add_nic", "hwe.edit_nic" };
	r_ui(TITLE[s_hwMode], "title", WG_TITLE_X, 10.f, r_alpha(COL_TXT, a), AL_LEFT);
	const float y0 = 42.f, rh = s_nhf >= 5 ? 26.f : 30.f;
	wl_set_count(&s_hl, s_nhf, 5);
	for (int r = 0; r < 5 && r < s_nhf; r++) {
		HfField f = s_hf[r];
		float y = y0 + rh * (float)r;
		bool sel = r == s_hl.sel;
		r_round(WG_M, y, WG_W, rh - 3.f, 6.f, r_alpha(sel ? COL_PANEL_HI : COL_PANEL, a));
		if (sel) r_rect(WG_M, y + 6.f, 3.f, rh - 15.f, r_alpha(COL_ACCENT, a));
		const float ty = rh >= 30.f ? 7.f : 5.f;
		r_ui(HF_KEY[f], NULL, WG_M + 12.f, y + ty, r_alpha(COL_MUT, a), AL_LEFT);
		char v[96];
		hf_value(f, v, sizeof v);
		r_text_data(F_BODY, v, WG_M + WG_W - 10.f, y + ty, TS_MIN, r_alpha(COL_TXT, a), AL_RIGHT, 116.f, sel);
		if (w_hit(WG_M, y, WG_W, rh - 3.f, a)) {
			if (sel) w_press(KEY_A);
			else { s_hl.sel = r; audio_play(SFX_MOVE); }
		}
	}
	float y = y0 + rh * (float)(s_nhf < 5 ? s_nhf : 5) + 6.f;
	if (s_hwMode == HF_RESIZE) r_ui("hwe.grow_only", NULL, WG_M, y, r_alpha(COL_MUT, a), AL_LEFT);
	if (s_seq) r_ui("cfe.saving", NULL, 160.f, 182.f, r_alpha(COL_ACCENT_HI, a), AL_CENTER);
	w_hints_ctl(&CTL_HW_FORM, s_seq ? (CTL_BIT(CB_A) | CTL_BIT(CB_X) | CTL_BIT(CB_B)) : 0, a);
}

const Screen HW_FORM_SCREEN = { NULL, hw_input, hw_draw, field_top, &CTL_HW_FORM, NULL };
