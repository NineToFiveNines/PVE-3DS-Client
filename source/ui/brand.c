// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "brand.h"
#include "anim.h"
#include "render.h"
#include "config.h"
#include "i18n.h"
#include <math.h>
#include <stdio.h>


#define TILE_PX  112.f
#define BAR_X    0.19f
#define BAR_DY   {0.35f, 0.52f, 0.69f}

#define DEPTH_PX 7.f
#define CX       200.f
#define CY       86.f
#define BASE_SC  0.9f


#define DOCK_CX  20.f
#define DOCK_CY  12.f
#define DOCK_SC  (20.f / TILE_PX)

static float ox(float eye, float slider, float layer) { return eye * slider * layer * DEPTH_PX; }

float brand_dock(float t) { return an_in_out_cubic(an_span(t, BRAND_DOCK_AT, BRAND_DOCK_LEN)); }

static void particles(float t, float eye, float slider, float a)
{
	float fade = an_span(t, 0.15f, 0.6f) * a;
	for (int i = 0; i < 18; i++) {
		float d = (float)((i * 7919) % 200) / 100.f - 1.f;
		float x = (float)((i * 131) % 400) + ox(eye, slider, d * 0.9f);
		float spd = 5.f + (float)((i * 29) % 12);
		float y = 250.f - fmodf((float)i * 47.f + t * spd, 260.f);
		float sc = 0.06f + (float)(i % 4) * 0.03f;
		float al = (0.22f + (float)(i % 3) * 0.1f) * fade;
		r_sprite_c((i & 1) ? SPR_HALO : SPR_GLOW, x, y, sc, sc, al);
	}
}


static void logo_at(float cx, float cy, float sc, float ta, const float u[3], float barDx)
{
	r_sprite_c(SPR_LOGO_TILE, cx, cy, sc, sc, ta);
	const float by[3] = BAR_DY;
	float bx0 = cx + barDx - TILE_PX * sc / 2.f + BAR_X * TILE_PX * sc;
	float by0 = cy - TILE_PX * sc / 2.f;
	for (int i = 0; i < 3; i++)
		r_sprite(SPR_LOGO_BAR, bx0 - (1.f - u[i]) * 30.f * sc, by0 + by[i] * TILE_PX * sc, sc, sc, u[i] * ta);
}

void brand_draw_logo(float cx, float cy, float sc, float a)
{
	const float u[3] = { 1.f, 1.f, 1.f };
	logo_at(cx, cy, sc, a, u, 0.f);
}

#define HDR_X  36.f
#define HDR_PX 18.f

float brand_bar_right(void) { return HDR_X + r_text_width(F_BRAND, "PocketVE", HDR_PX); }

static void header(float d)
{
	r_rect(0.f, 0.f, 400.f, 24.f, r_alpha(COL_PANEL, d));
	r_rect(0.f, 24.f, 400.f, 1.f, r_alpha(COL_BORDER, d));
	float x = HDR_X;

	x += r_text(F_BRAND, "Pocket", x, 4.f, HDR_PX, r_alpha(COL_TXT, d), AL_LEFT);
	r_text(F_BRAND, "VE", x, 4.f, HDR_PX, r_alpha(COL_ACCENT_HI, d), AL_LEFT);
}

void brand_draw_top(float t, float eye, float slider)
{
	r_grad_v(0, 0, 400, 240, COL_BG, COL_BG2);
	float d = brand_dock(t), big = 1.f - d;
	particles(t, eye, slider, 1.f - 0.65f * d);

	float idle = an_span(t, 0.9f, 0.5f);
	float fy = sinf(t * 1.6f) * 2.f * idle * big;


	float ga = an_out_cubic(an_span(t, 0.0f, 0.6f)) * (0.34f + 0.06f * sinf(t * 2.f)) * big;
	if (ga > 0.f) r_sprite_c(SPR_GLOW, CX + ox(eye, slider, -0.4f), CY + fy, 2.6f, 2.6f, ga);


	float tp = an_span(t, 0.38f, 0.7f);
	if (tp > 0.f && tp < 1.f) {
		float rad = an_lerp(48.f, 150.f, an_out_cubic(tp));
		r_ring(CX + ox(eye, slider, 0.6f), CY, rad - 1.5f, rad, 0, 2.f * (float)M_PI, r_alpha(COL_ACCENT, (1.f - tp) * 0.45f));
	}

	if (d > 0.f) header(d);


	float e = an_out_back(an_span(t, 0.05f, 0.5f));
	float sc = an_lerp(BASE_SC * an_lerp(0.55f, 1.f, e), DOCK_SC, d);
	float ta = an_out_cubic(an_span(t, 0.05f, 0.3f));
	float tx = an_lerp(CX + ox(eye, slider, 1.0f), DOCK_CX, d), ty = an_lerp(CY + fy, DOCK_CY, d);
	float u[3];
	for (int i = 0; i < 3; i++) u[i] = an_out_cubic(an_span(t, 0.22f + 0.1f * (float)i, 0.28f));

	logo_at(tx, ty, sc, ta, u, ox(eye, slider, 0.35f) * big);

	if (big <= 0.f) return;

	static const char *WORD = "PocketVE";
	const float px = 38.f;
	float w = 0, gw[8];
	for (int i = 0; i < 8; i++) { gw[i] = r_glyph_w(F_BRAND, (u32)WORD[i], px); w += gw[i]; }
	float x = CX + ox(eye, slider, 1.7f) - w / 2.f;
	float lift = d * 24.f;
	for (int i = 0; i < 8; i++) {
		char s[2] = { WORD[i], 0 };
		float uu = an_out_cubic(an_span(t, 0.5f + 0.045f * (float)i, 0.32f)) * big;
		r_text(F_BRAND, s, x, 152.f + (1.f - uu) * 14.f - lift, px, r_alpha(i < 6 ? COL_TXT : COL_ACCENT, uu), AL_LEFT);
		x += gw[i];
	}


	float lu = an_out_cubic(an_span(t, 0.85f, 0.3f));
	r_rect(CX + ox(eye, slider, 1.4f) - 22.f * lu, 196.f - lift, 44.f * lu, 2.f, r_alpha(COL_ACCENT_HI, lu * big));
	float su = an_out_cubic(an_span(t, 0.8f, 0.35f));
	r_ui("brand.by", "brand", CX + ox(eye, slider, 1.2f), 204.f + (1.f - su) * 5.f - lift, r_alpha(COL_MUT, su * big), AL_CENTER);

	char v[24];
	snprintf(v, sizeof v, "v%s", APP_VERSION);
	r_text_fit(F_BODY, v, 392.f, 222.f, TS_MIN, r_alpha(COL_MUT, an_span(t, 1.0f, 0.4f) * big), AL_RIGHT, 80.f);
}
