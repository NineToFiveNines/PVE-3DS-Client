// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "home.h"
#include "anim.h"
#include "i18n.h"
#include "render.h"
#include "widgets.h"
#include <math.h>


static float rise(float th, int k) { return an_out_cubic(an_span(th, 0.05f + 0.07f * (float)k, 0.35f)); }

void home_draw_bottom(float th, float now, float a)
{
	float u0 = rise(th, 0) * a, u1 = rise(th, 1) * a, u2 = rise(th, 2) * a, u3 = rise(th, 3) * a;


	float cy = 52.f + (1.f - rise(th, 0)) * 12.f;
	r_circle(160.f, cy, 34.f, r_alpha(COL_ACCENT, 0.12f * u0));
	r_ring(160.f, cy, 32.f, 34.f, 0, 2.f * (float)M_PI, r_alpha(COL_ACCENT, 0.55f * u0));
	float s = 1.25f;
	r_sprite_tint(SPR_IC_SERVER, 160.f - 16.f * s, cy - 16.f * s, s, r_alpha(COL_ACCENT, u0));

	r_ui("home.title", NULL, 160.f, 94.f + (1.f - rise(th, 1)) * 8.f, r_alpha(COL_TXT, u1), AL_CENTER);
	r_ui("home.line1", NULL, 160.f, 122.f + (1.f - rise(th, 2)) * 8.f, r_alpha(COL_MUT, u2), AL_CENTER);


	float pulse = 1.f + 0.018f * sinf(now * 3.f);
	float bw = 200.f * pulse, bh = 34.f * pulse, by = 164.f + (1.f - rise(th, 3)) * 8.f - (bh - 34.f) / 2.f;
	w_button(160.f - bw / 2.f, by, bw, bh, T("home.button"), true, KEY_A, u3);
	w_hints_ctl(&CTL_SERVERS_EMPTY, 0, rise(th, 4) * a);
}
