// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "controls.h"
#include <stddef.h>

#define H CTLF_HINT
#define N CTLF_NEW


#define R_BACK         { CB_B, "btn.back", 0 }
#define R_BACK_H       { CB_B, "btn.back", H }
#define R_CHOOSE       { CB_UPDOWN, "help.k.choose", 0 }
#define R_REFRESH      { CB_R, "btn.refresh", 0 }
#define R_TABS         { CB_L, "help.k.tabs", 0 }
#define R_SCROLL       { CB_CPAD, "help.k.scroll", 0 }
#define R_TOPSCROLL    { CB_CSTICK, "help.k.top_scroll", N }


const CtlMap CTL_SERVERS = { "servers", "servers", false, {
	R_CHOOSE, { CB_A, "btn.open", H }, { CB_X, "btn.add", H }, { CB_START, "btn.menu", H },
	{ CB_R, "help.k.check", 0 }, R_SCROLL } };
const CtlMap CTL_SERVERS_EMPTY = { "servers-empty", "servers", false, {
	{ CB_A, "btn.add", H }, { CB_X, "btn.settings", H }, { CB_START, "btn.menu", H } } };
const CtlMap CTL_SERVERS_BROKEN = { "servers-unreadable", "servers", false, {
	{ CB_A, "btn.open", H }, { CB_R, "btn.retry", H }, { CB_START, "btn.menu", H } } };
const CtlMap CTL_SRV_ADD = { "servers-add", "servers", false, {
	R_CHOOSE, { CB_A, "btn.select", H }, R_BACK_H } };
const CtlMap CTL_SRV_FORM = { "servers-form", "servers", false, {
	R_CHOOSE, { CB_A, "btn.edit", H }, R_BACK_H } };
const CtlMap CTL_SRV_BUSY = { "servers-busy", NULL, false, { { CB_B, "btn.cancel", H } } };
const CtlMap CTL_SRV_FINGER = { "servers-key", NULL, false, {
	{ CB_A, "btn.trust", H }, R_BACK_H } };
const CtlMap CTL_SRV_CHANGED = { "servers-key_changed", NULL, false, {
	{ CB_X, "btn.trust_new", H }, { CB_B, "btn.keep_old", H } } };
const CtlMap CTL_SRV_CONFIRM = { "servers-key_confirm", NULL, false, {
	{ CB_A, "btn.confirm_repin", H }, R_BACK_H } };
const CtlMap CTL_SRV_MSG = { "servers-message", NULL, false, {
	{ CB_A, "btn.ok", H }, R_BACK_H } };
const CtlMap CTL_SRV_CORRUPT = { "servers-unreadable_file", NULL, false, {
	{ CB_A, "btn.move_aside", H }, R_BACK_H } };
const CtlMap CTL_SRV_DELETE = { "servers-delete", NULL, false, {
	{ CB_A, "btn.delete", H }, { CB_B, "btn.cancel", H } } };


const CtlMap CTL_SETTINGS = { "settings", "settings", false, {
	R_CHOOSE, { CB_A, "btn.change", H }, { CB_LEFTRIGHT, "help.k.adjust", 0 }, R_BACK_H, R_SCROLL } };
const CtlMap CTL_ABOUT = { "about", NULL, false, { R_BACK_H, R_SCROLL } };
const CtlMap CTL_HELP = { "help", NULL, false, { R_CHOOSE, { CB_B, "btn.close", H }, { CB_SELECT, "btn.close", 0 } } };

const CtlMap CTL_MENU = { "menu", NULL, false, {
	R_CHOOSE, { CB_A, "btn.select", H }, { CB_B, "btn.close", H } } };


const CtlMap CTL_ONBOARD_LANG = { "setup-language", NULL, false, {
	R_CHOOSE, { CB_LEFTRIGHT, "help.k.column", 0 }, { CB_A, "btn.continue", H } } };
const CtlMap CTL_ONBOARD_REC = { "setup-settings", NULL, false, {
	{ CB_A, "btn.continue", H }, { CB_X, "btn.customize", H }, R_BACK_H } };
const CtlMap CTL_ONBOARD_ADD = { "setup-server", NULL, false, {
	{ CB_LEFTRIGHT, "help.k.choose", 0 }, R_CHOOSE, { CB_A, "btn.select", H }, R_BACK_H } };


const CtlMap CTL_DASH_GUESTS = { "dash-guests", "dash", false, {
	R_CHOOSE, { CB_LEFTRIGHT, "help.k.filter", 0 }, { CB_A, "btn.open", H }, { CB_START, "btn.actions", H },
	{ CB_X, "btn.new", H }, { CB_Y, "btn.search", 0 }, R_TABS, R_REFRESH, { CB_B, "btn.servers", 0 }, R_SCROLL,
	R_TOPSCROLL } };
const CtlMap CTL_DASH_NODES = { "dash-nodes", "dash", false, {
	R_CHOOSE, { CB_A, "btn.open", H }, R_TABS, R_REFRESH, { CB_B, "btn.servers", H }, R_SCROLL } };
const CtlMap CTL_DASH_STORAGE = { "dash-storage", "dash", false, {
	R_CHOOSE, { CB_A, "btn.open", H }, R_TABS, R_REFRESH, { CB_B, "btn.servers", H }, R_SCROLL } };
const CtlMap CTL_DASH_TASKS = { "dash-tasks", "dash", false, {
	R_CHOOSE, { CB_A, "btn.open", H }, R_TABS, R_REFRESH, { CB_B, "btn.servers", H }, R_SCROLL } };
const CtlMap CTL_NODE = { "node", "node", false, {
	R_CHOOSE, { CB_A, "btn.open", H }, { CB_START, "btn.menu", H }, { CB_X, "btn.new", 0 },
	{ CB_LEFTRIGHT, "help.k.history", 0 }, R_TABS, R_REFRESH, R_BACK_H, R_SCROLL } };


const CtlMap CTL_GUEST_SUMMARY = { "guest-summary", "guest", false, {
	{ CB_START, "btn.actions", H }, { CB_X, "btn.console", H }, { CB_LEFTRIGHT, "help.k.history", 0 }, R_TABS,
	R_REFRESH, R_BACK_H, R_TOPSCROLL } };
const CtlMap CTL_GUEST_CONFIG = { "guest-config", "guest", false, {
	R_CHOOSE, { CB_A, "btn.edit", H }, { CB_X, "btn.review", H }, { CB_START, "btn.actions", H }, R_TABS, R_REFRESH,
	R_BACK, R_SCROLL } };
const CtlMap CTL_GUEST_SNAPS = { "guest-snapshots", "guest", false, {
	R_CHOOSE, { CB_A, "btn.options", H }, { CB_X, "btn.snapshot", H }, { CB_START, "btn.actions", H }, R_TABS,
	R_REFRESH, R_BACK, R_SCROLL } };

const CtlMap CTL_CFG_FIELD = { "guest-config-field", "cfgedit", false, {
	{ CB_LEFTRIGHT, "help.k.adjust", 0 }, { CB_UPDOWN, "help.k.step", 0 }, { CB_A, "btn.done", H },
	{ CB_X, "btn.keyboard", H }, { CB_START, "btn.menu", 0 }, { CB_B, "btn.cancel", H } } };

const CtlMap CTL_HW_FORM = { "guest-hardware", "cfgedit", false, {
	R_CHOOSE, { CB_LEFTRIGHT, "help.k.adjust", 0 }, { CB_A, "btn.edit", H }, { CB_X, "btn.apply", H },
	{ CB_B, "btn.cancel", H } } };
const CtlMap CTL_CFG_REVIEW = { "guest-config-review", "cfgedit", false, {
	R_SCROLL, { CB_A, "btn.apply", H }, { CB_X, "btn.discard", H }, R_BACK_H } };


const CtlMap CTL_STORAGE = { "storage", NULL, false, { R_CHOOSE, R_REFRESH, R_BACK_H, R_SCROLL } };
const CtlMap CTL_TASK = { "task", NULL, false, { { CB_A, "act.log", H }, R_REFRESH, R_BACK_H } };


const CtlMap CTL_ACT_MENU = { "actions-menu", "actions", false, {
	R_CHOOSE, { CB_A, "btn.select", H }, { CB_X, "btn.activity", H }, R_BACK_H, R_SCROLL } };
const CtlMap CTL_ACT_PICK = { "actions-pick", "actions", false, {
	R_CHOOSE, { CB_A, "btn.select", H }, R_REFRESH, R_BACK_H } };
const CtlMap CTL_ACT_CONFIRM = { "actions-confirm", "actions", false, {
	{ CB_A, "btn.confirm", H }, { CB_X, "act.rename", 0 }, { CB_B, "btn.cancel", H } } };
const CtlMap CTL_ACT_ACTIVITY = { "actions-activity", "actions", false, {
	R_CHOOSE, { CB_A, "act.log", H }, R_BACK_H, R_SCROLL } };
const CtlMap CTL_ACT_LOG = { "actions-log", "actions", false, {
	R_SCROLL, { CB_LEFTRIGHT, "help.k.pages", H }, R_REFRESH, R_BACK_H } };


const CtlMap CTL_WZ_SOURCE = { "wizard-source", "wizard", false, {
	R_CHOOSE, { CB_A, "btn.select", H }, { CB_L, "help.k.type", H }, { CB_LEFTRIGHT, "help.k.storage", 0 }, R_REFRESH,
	{ CB_B, "btn.cancel", H }, R_SCROLL } };
const CtlMap CTL_WZ_SETTINGS = { "wizard-settings", "wizard", false, {
	R_CHOOSE, { CB_LEFTRIGHT, "help.k.adjust", 0 }, { CB_A, "btn.edit", H }, { CB_X, "btn.next", H }, R_BACK_H } };
const CtlMap CTL_WZ_SUMMARY = { "wizard-summary", "wizard", false, {
	{ CB_A, "act.create", H }, R_BACK_H, R_SCROLL } };


const CtlMap CTL_PBS_LIST = { "pbs", "pbs", false, {
	R_CHOOSE, { CB_A, "btn.open", H }, { CB_X, "btn.activity", H }, R_TABS, R_REFRESH, { CB_B, "btn.servers", H },
	R_SCROLL } };
const CtlMap CTL_PBS_STORE = { "pbs-store", "pbs", false, {
	R_CHOOSE, { CB_START, "btn.menu", H }, { CB_X, "btn.verify", H }, R_REFRESH, R_BACK_H, R_SCROLL } };
const CtlMap CTL_PBS_CONFIRM = { "pbs-confirm", "pbs", false, {
	{ CB_A, "pbs.start", H }, { CB_B, "btn.cancel", H } } };


const CtlMap CTL_CONSOLE = { "console", NULL, true, {
	{ CB_UPDOWN, "con.k.arrows", 0 }, { CB_A, "con.k.enter", 0 }, { CB_B, "con.k.bksp", 0 }, { CB_X, "con.k.tab", 0 },
	{ CB_Y, "con.k.esc", 0 }, { CB_L, "con.k.page", 0 }, { CB_R, "con.k.page", 0 }, { CB_CPAD, "con.k.scroll", 0 },
	{ CB_SELECT, "con.k.help", 0 }, { CB_START, "con.k.menu", 0 } } };

const CtlMap *const CTL_ALL[] = {
	&CTL_SERVERS, &CTL_SERVERS_EMPTY, &CTL_SERVERS_BROKEN, &CTL_SRV_ADD, &CTL_SRV_FORM, &CTL_SRV_BUSY, &CTL_SRV_FINGER,
	&CTL_SRV_CHANGED, &CTL_SRV_CONFIRM, &CTL_SRV_MSG, &CTL_SRV_CORRUPT, &CTL_SRV_DELETE, &CTL_SETTINGS, &CTL_ABOUT,
	&CTL_HELP, &CTL_MENU, &CTL_ONBOARD_LANG, &CTL_ONBOARD_REC, &CTL_ONBOARD_ADD, &CTL_DASH_GUESTS, &CTL_DASH_NODES,
	&CTL_DASH_STORAGE, &CTL_DASH_TASKS, &CTL_NODE, &CTL_GUEST_SUMMARY, &CTL_GUEST_CONFIG, &CTL_GUEST_SNAPS,
	&CTL_CFG_FIELD, &CTL_CFG_REVIEW, &CTL_HW_FORM, &CTL_STORAGE, &CTL_TASK, &CTL_ACT_MENU, &CTL_ACT_PICK, &CTL_ACT_CONFIRM,
	&CTL_ACT_ACTIVITY, &CTL_ACT_LOG, &CTL_WZ_SOURCE, &CTL_WZ_SETTINGS, &CTL_WZ_SUMMARY, &CTL_PBS_LIST,
	&CTL_PBS_STORE, &CTL_PBS_CONFIRM, &CTL_CONSOLE, NULL,
};

static const struct { CtlRole role; uint32_t keys; const char *glyph; } BTN[CB_COUNT] = {
	[CB_A]         = { CR_SELECT,    CK_A,      "A" },
	[CB_B]         = { CR_BACK,      CK_B,      "B" },
	[CB_X]         = { CR_SECONDARY, CK_X,      "X" },
	[CB_Y]         = { CR_SEARCH,    CK_Y,      "Y" },
	[CB_L]         = { CR_TAB,       CK_L,      "L" },
	[CB_R]         = { CR_REFRESH,   CK_R,      "R" },
	[CB_START]     = { CR_MENU,      CK_START,  "START" },
	[CB_SELECT]    = { CR_HELP,      CK_SELECT, "SELECT" },
	[CB_UPDOWN]    = { CR_FOCUS,     CK_DUP | CK_DDOWN, "\xE2\x86\x91\xE2\x86\x93" },
	[CB_LEFTRIGHT] = { CR_ADJUST,    CK_DLEFT | CK_DRIGHT, "\xE2\x86\x90\xE2\x86\x92" },
	[CB_CPAD]      = { CR_SCROLL,    CK_CPAD,   "@con.b.cpad" },
	[CB_CSTICK]    = { CR_SCROLL,    CK_CSTICK, "@ctl.cstick" },
	[CB_ZLZR]      = { CR_OTHER,     CK_ZL | CK_ZR, "ZL ZR" },
	[CB_TOUCH]     = { CR_OTHER,     CK_TOUCH,  "@ctl.touch" },
};

CtlRole ctl_role(CtlButton b) { return b < CB_COUNT ? BTN[b].role : CR_OTHER; }
uint32_t ctl_keys(CtlButton b) { return b < CB_COUNT ? BTN[b].keys : 0; }
const char *ctl_glyph(CtlButton b) { return b < CB_COUNT ? BTN[b].glyph : "?"; }

const CtlRow *ctl_row(const CtlMap *m, CtlButton b)
{
	if (!m) return NULL;
	for (int i = 0; i < CTL_MAX_ROWS && m->rows[i].label; i++)
		if (m->rows[i].btn == b) return &m->rows[i];
	return NULL;
}

bool ctl_has(const CtlMap *m, CtlButton b) { return ctl_row(m, b) != NULL; }

bool ctl_down(const CtlMap *m, CtlButton b, uint32_t down)
{
	return (down & ctl_keys(b)) && ctl_has(m, b);
}

int ctl_hints(const CtlMap *m, uint32_t hideMask, const CtlRow *out[3])
{
	int n = 0;
	for (int i = 0; m && i < CTL_MAX_ROWS && m->rows[i].label && n < 3; i++) {
		const CtlRow *r = &m->rows[i];
		if ((r->flags & CTLF_HINT) && !(hideMask & CTL_BIT(r->btn))) out[n++] = r;
	}
	return n;
}
