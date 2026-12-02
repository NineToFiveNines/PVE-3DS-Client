// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "preloader.h"
#include "anim.h"
#include "render.h"
#include "i18n.h"
#include <stdio.h>

static const char *const STAGE[3] = { "boot.fonts", "boot.servers", "boot.connect" };
static const float STAGE_AT[3] = { 0.f, 0.34f, 0.72f };

float pre_progress(float t) { return an_in_out_cubic(t / PRE_BAR_END); }

int pre_stage(float t)
{
	float p = pre_progress(t);
	return p < STAGE_AT[1] ? 0 : (p < STAGE_AT[2] ? 1 : 2);
}

void pre_draw_bottom(float t, float a)
{
	float p = pre_progress(t);
	int st = pre_stage(t);
	float intro = an_out_cubic(an_span(t, 0.f, 0.35f)) * a;

	r_sprite_c(SPR_GLOW, 160.f, 140.f, 2.2f, 2.2f, 0.16f * intro);
	r_ui("app.subtitle", "boot", 160.f, 66.f, r_alpha(COL_MUT, intro), AL_CENTER);


	float q = st == 0 ? an_out_cubic(an_span(t, 0.05f, 0.25f)) : an_out_cubic((p - STAGE_AT[st]) / 0.1f);
	r_ui(STAGE[st], NULL, 160.f, 110.f + (1.f - q) * 8.f, r_alpha(COL_TXT, q * a), AL_CENTER);
	char pc[8];
	snprintf(pc, sizeof pc, "%d%%", (int)(p * 100.f + 0.5f));
	r_text_fit(F_BODY, pc, 160.f, 152.f, TS_MIN, r_alpha(COL_MUT, intro), AL_CENTER, 50.f);


	const float bx = 60.f, by = 138.f, bw = 200.f, bh = 6.f;
	r_round(bx, by, bw, bh, 3.f, r_alpha(COL_PANEL_HI, intro));
	float fw = bw * p;
	if (fw > bh) {
		r_round(bx, by, fw, bh, 3.f, r_alpha(COL_ACCENT_DK, intro));
		r_round(bx + fw * 0.35f, by, fw * 0.65f, bh, 3.f, r_alpha(COL_ACCENT, intro));
	}
	r_sprite_c(SPR_GLOW, bx + fw, by + bh / 2.f, 0.45f, 0.45f, 0.7f * intro);
}
