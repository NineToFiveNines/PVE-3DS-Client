// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z




#include "onboarding.h"
#include <math.h>
#include <stdio.h>
#include "anim.h"
#include "audio.h"
#include "config.h"
#include "i18n.h"
#include "prefs.h"
#include "render.h"
#include "servers.h"
#include "sys3ds.h"

#define M     16.f
#define W     288.f
#define STEPS 3

static int   s_step, s_lang;
static int   s_tapLang = -1;
static float s_stepAt;
static int   s_dir = 1;

static void go(int step)
{
	if (step == 0) {
		s_lang = settings_lang_index(g_cfg.lang);
		if (s_lang < 0) s_lang = 0;
	}
	s_dir = step < s_step ? -1 : 1;
	s_step = step;
	s_stepAt = w_now();
}

static void enter(void)
{
	s_step = 0;
	s_stepAt = w_now();
	s_lang = settings_lang_index(g_cfg.lang);
	if (s_lang < 0) s_lang = 0;
}

static void finish(int how)
{
	ui_pop();
	if (how) servers_start_add(how == 1);
}

static int s_addSel;

static const CtlMap *onboard_ctl(void)
{
	return s_step == 0 ? &CTL_ONBOARD_LANG : s_step == 1 ? &CTL_ONBOARD_REC : &CTL_ONBOARD_ADD;
}

static void input(u32 down, u32 held, float now)
{
	(void)held;
	(void)now;
	switch (s_step) {
	case 0: {
		int l = s_lang;
		if (s_tapLang >= 0) l = s_tapLang;
		s_tapLang = -1;

		if (down & KEY_DOWN && l < PV_LANG_COUNT - 1) l++;
		if (down & KEY_UP && l > 0) l--;
		if (down & KEY_RIGHT && l + 5 < PV_LANG_COUNT) l += 5;
		if (down & KEY_LEFT && l >= 5) l -= 5;
		if (l != s_lang) {
			s_lang = l;
			prefs_set_lang(PV_LANGS[l]);
			audio_play(SFX_MOVE);
		}
		if (ctl_down(&CTL_ONBOARD_LANG, CB_A, down)) { audio_play(SFX_SELECT); go(1); }
		break;
	}
	case 1:
		if (ctl_down(&CTL_ONBOARD_REC, CB_A, down)) {
			audio_play(SFX_SELECT);
			prefs_finish_setup();
			s_addSel = 0;
			go(2);
		}
		if (ctl_down(&CTL_ONBOARD_REC, CB_X, down)) { audio_play(SFX_TAB); ui_push(&PREFS_SCREEN); }
		if (ctl_down(&CTL_ONBOARD_REC, CB_B, down)) { audio_play(SFX_BACK); go(0); }
		break;
	default:
		if (down & (KEY_RIGHT | KEY_DOWN)) { s_addSel = (s_addSel + 1) % 3; audio_play(SFX_MOVE); }
		if (down & (KEY_LEFT | KEY_UP)) { s_addSel = (s_addSel + 2) % 3; audio_play(SFX_MOVE); }
		if (ctl_down(&CTL_ONBOARD_ADD, CB_A, down)) {
			audio_play(s_addSel == 2 ? SFX_BACK : SFX_SELECT);
			finish(s_addSel == 0 ? 1 : s_addSel == 1 ? 2 : 0);
			break;
		}
		if (ctl_down(&CTL_ONBOARD_ADD, CB_B, down)) { audio_play(SFX_BACK); go(1); }
		break;
	}
}



static void title(const char *key, const char *subKey, float a)
{
	r_ui(key, NULL, M, 12.f, r_alpha(COL_TXT, a), AL_LEFT);
	if (subKey) r_ui(subKey, NULL, M, 40.f, r_alpha(COL_MUT, a), AL_LEFT);
}

static void draw_lang(float a)
{
	title("ob.lang.title", "ob.lang.sub", a);

	const float cw = (W - 8.f) / 2.f, rh = 24.f;
	for (int i = 0; i < PV_LANG_COUNT; i++) {
		float x = M + (i / 5) * (cw + 8.f), y = 78.f + rh * (float)(i % 5);
		bool sel = i == s_lang;
		r_round(x, y, cw, rh - 2.f, 6.f, r_alpha(sel ? COL_ACCENT : COL_BORDER, a));
		r_round(x + 1.f, y + 1.f, cw - 2.f, rh - 4.f, 5.f, r_alpha(sel ? COL_PANEL_HI : COL_PANEL, a));
		r_text_fit(F_BODY, PV_LANG_NAMES[i], x + 12.f, y + 4.f, TS_MIN, r_alpha(COL_TXT, a), AL_LEFT, cw - 40.f);
		if (sel) r_sprite_tint(SPR_IC_OK, x + cw - 24.f, y + 3.f, 0.5f, r_alpha(COL_ACCENT, a));
		if (w_hit(x, y, cw, rh - 2.f, a)) {
			if (sel) w_press(KEY_A);
			else s_tapLang = i;
		}
	}
	w_hints_ctl(&CTL_ONBOARD_LANG, 0, a);
}

static void setting_row(float y, const char *key, const char *value, bool on, float a)
{
	r_sprite_tint(SPR_IC_OK, M + 10.f, y + 1.f, 0.375f, r_alpha(on ? COL_OK : COL_FAINT, a));
	r_ui(key, "setup", M + 28.f, y + 1.f, r_alpha(COL_MUT, a), AL_LEFT);
	r_text_fit(F_BODY, value, 320.f - M - 12.f, y + 1.f, TS_MIN, r_alpha(COL_TXT, a), AL_RIGHT, 108.f);
}

static void draw_recommended(float now, float a)
{
	title("ob.rec.title", "ob.rec.sub", a);
	r_round(M, 74.f, W, 90.f, 6.f, r_alpha(COL_BORDER, a));
	r_round(M + 1.f, 75.f, W - 2.f, 88.f, 5.f, r_alpha(COL_PANEL, a));
	char rf[32];
	if (g_cfg.refresh == 0) snprintf(rf, sizeof rf, "%s", T("set.refresh_auto"));
	else snprintf(rf, sizeof rf, T("set.refresh_s"), g_cfg.refresh);
	float ry = 79.f;
	setting_row(ry, "set.refresh", rf, true, a);
	ry += 17.f;
	setting_row(ry, "set.sound", T(g_cfg.sound ? "set.on" : "set.off"), g_cfg.sound, a);
	ry += 17.f;
	if (sys_has_3d()) {
		setting_row(ry, "set.effect3d", T(g_cfg.effect3d ? "set.on" : "set.off"), g_cfg.effect3d, a);
		ry += 17.f;
	}
	setting_row(ry, "set.led", T(g_cfg.led ? "set.on" : "set.off"), g_cfg.led, a);
	setting_row(ry + 17.f, "set.home", T(g_cfg.homeAlerts ? "set.on" : "set.off"), g_cfg.homeAlerts, a);

	float pulse = 1.f + 0.015f * sinf(now * 3.f);
	float bw = 200.f * pulse, bh = 32.f * pulse;
	w_button(160.f - bw / 2.f, 184.f - bh / 2.f, bw, bh, T("btn.continue"), true, KEY_A, a);
	w_hints_ctl(&CTL_ONBOARD_REC, 0, a);
}

static void draw_first_server(float now, float a)
{
	float cy = 30.f;
	r_circle(160.f, cy, 20.f, r_alpha(COL_ACCENT, 0.12f * a));
	r_ring(160.f, cy, 19.f, 20.5f, 0.f, 2.f * (float)M_PI, r_alpha(COL_ACCENT, 0.55f * a));
	r_sprite_tint(SPR_IC_SERVER, 160.f - 12.f, cy - 12.f, 0.75f, r_alpha(COL_ACCENT, a));
	r_ui("ob.add.title", NULL, 160.f, 52.f, r_alpha(COL_TXT, a), AL_CENTER);
	r_ui("ob.add.line1", NULL, 160.f, 74.f, r_alpha(COL_MUT, a), AL_CENTER);


	float pulse = 1.f + 0.015f * sinf(now * 3.f);
	float bw = 220.f, bh = 34.f;
	if (w_button(160.f - bw * pulse / 2.f, 132.f, bw * pulse, bh, T("add.qr"), s_addSel == 0, KEY_A, a)) s_addSel = 0;
	if (w_button(M, 170.f, 140.f, 32.f, T("add.manual"), s_addSel == 1, KEY_A, a)) s_addSel = 1;
	if (w_button(320.f - M - 140.f, 170.f, 140.f, 32.f, T("btn.later"), s_addSel == 2, KEY_A, a)) s_addSel = 2;
	w_hints_ctl(&CTL_ONBOARD_ADD, 0, a);
}

static void draw_bottom(float now, float a)
{
	float k = an_out_cubic(an_span(now - s_stepAt, 0.f, W_SLIDE_S));
	float va = a * k;
	C3D_Mtx m;
	C2D_ViewSave(&m);
	if (k < 1.f) C2D_ViewTranslate((float)s_dir * (1.f - k) * 24.f, 0.f);
	switch (s_step) {
	case 0:  draw_lang(va); break;
	case 1:  draw_recommended(now, va); break;
	default: draw_first_server(now, va); break;
	}
	C2D_ViewRestore(&m);
}


static void draw_top(float now, float a)
{
	(void)now;
	if (a <= 0.f) return;
	w_statusbar(a);
	w_alpha(a);
	const float x = 56.f, y = 64.f, w = 288.f, h = 112.f;
	w_card(x, y, w, h, 1.f);
	w_depth_push(1.f);
	r_ui("ob.welcome", NULL, 200.f, y + 22.f, r_alpha(COL_TXT, a), AL_CENTER);
	char st[48];
	snprintf(st, sizeof st, T("ob.step"), s_step + 1, STEPS);
	r_ui_str("ob.step", NULL, st, 200.f, y + 56.f, r_alpha(COL_MUT, a), AL_CENTER);
	for (int i = 0; i < STEPS; i++) {
		float bx = 200.f - 84.f + 60.f * (float)i;
		r_round(bx, y + 80.f, 48.f, 6.f, 3.f, r_alpha(i <= s_step ? COL_ACCENT : COL_PANEL_HI, a));
	}
	w_depth_pop();
	w_alpha(1.f);
}

const Screen ONBOARD_SCREEN = { enter, input, draw_bottom, draw_top, &CTL_ONBOARD_LANG, onboard_ctl };
