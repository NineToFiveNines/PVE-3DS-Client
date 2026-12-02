// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z

#include "about.h"
#include <stdio.h>
#include "anim.h"
#include "audio.h"
#include "brand.h"
#include "config.h"
#include "i18n.h"
#include "render.h"
#include "sys3ds.h"

#define M 16.f
#define W 288.f

static float s_at;

static void enter(void) { s_at = w_now(); }

static void input(u32 down, u32 held, float now)
{
	(void)held;
	(void)now;
	if (ctl_down(&CTL_ABOUT, CB_B, down)) { audio_play(SFX_BACK); ui_pop(); }
}


static float rise(float th, int k) { return an_out_cubic(an_span(th, 0.04f * (float)k, W_SLIDE_S + 0.1f)); }

static void draw(float now, float a)
{
	float th = now - s_at;
	float u = rise(th, 0) * a;
	brand_draw_logo(WG_TITLE_X + 20.f, 26.f, 0.36f, u);
	r_text(F_BRAND, "PocketVE", WG_TITLE_X + 48.f, 10.f, 28.f, r_alpha(COL_TXT, u), AL_LEFT);
	char v[32];
	snprintf(v, sizeof v, T("about.version"), APP_VERSION);
	r_ui_str("about.version", NULL, v, 320.f - M, 14.f, r_alpha(COL_MUT, u), AL_RIGHT);
	r_ui("brand.by", NULL, WG_TITLE_X + 48.f, 40.f, r_alpha(COL_ACCENT_HI, u), AL_LEFT);

	u = rise(th, 1) * a;
	r_rect(M, 62.f, W, 1.f, r_alpha(COL_BORDER, u));
	r_ui("app.subtitle", NULL, M, 70.f, r_alpha(COL_TXT, u), AL_LEFT);

	u = rise(th, 2) * a;
	r_ui("about.disc", NULL, M, 94.f, r_alpha(COL_MUT, u), AL_LEFT);

	w_hints_ctl(&CTL_ABOUT, 0, a);
}


static void draw_top(float now, float a)
{
	float u = rise(now - s_at, 1) * a;
	if (u <= 0.f) return;
	w_statusbar(u);
	w_alpha(u);
	const float x = 40.f, y = 30.f, w = 320.f, h = 136.f;
	w_card(x, y, w, h, 1.f);
	w_depth_push(1.f);
	r_ui("about.hw.title", NULL, x + 16.f, y + 10.f, r_alpha(COL_TXT, u), AL_LEFT);
	const SysModelInfo *mi = sys_model_info();
	const char *yes = T("wz.yes"), *no = T("wz.no");
	struct { const char *k, *v; bool on; } rows[5] = {
		{ T("about.hw.model"), mi->name, true },
		{ T("about.hw.region"), sys_region_name(), true },
		{ T("about.hw.3d"), mi->has3D ? yes : no, mi->has3D },
		{ T("about.hw.cstick"), mi->hasCStick ? yes : no, mi->hasCStick },
		{ T("about.hw.cpu"), mi->isNew ? yes : no, mi->isNew },
	};
	for (int i = 0; i < 5; i++) {
		float ry = y + 38.f + 19.f * (float)i;
		r_text_fit(F_BODY, rows[i].k, x + 16.f, ry, TS_MIN, r_alpha(COL_MUT, u), AL_LEFT, 170.f);
		r_text_fit(F_BODY, rows[i].v, x + w - 16.f, ry, TS_MIN, r_alpha(rows[i].on ? COL_TXT : COL_MUT, u), AL_RIGHT, 110.f);
	}
	w_depth_pop();

	w_card(x, 172.f, w, 56.f, 0.5f);
	w_depth_push(0.5f);
	r_ui("about.licence", NULL, x + 16.f, 177.f, r_alpha(COL_MUT, u), AL_LEFT);
	char lang[64];
	snprintf(lang, sizeof lang, T("about.language"), T("lang.name"));
	r_ui_str("about.language", NULL, lang, x + 16.f, 212.f, r_alpha(COL_MUT, u), AL_LEFT);
	w_depth_pop();
	w_alpha(1.f);
}

const Screen ABOUT_SCREEN = { enter, input, draw, draw_top, &CTL_ABOUT, NULL };
