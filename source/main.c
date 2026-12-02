// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z

#include <3ds.h>
#include <citro2d.h>
#include <stdio.h>
#include <math.h>
#include "config.h"
#include "audio.h"
#include "render.h"
#include "flavor.h"
#include "http.h"
#include "i18n.h"
#include "sys3ds.h"
#include "worker.h"
#include "ui/actions.h"
#include "ui/anim.h"
#include "ui/brand.h"
#include "ui/console.h"
#include "ui/live.h"
#include "ui/onboarding.h"
#include "ui/overview.h"
#include "ui/prefs.h"
#include "ui/preloader.h"
#include "ui/servers.h"
#include "ui/widgets.h"


u32 __stacksize__ = 0x40000;




static u64 s_workerRetryAt;

static void worker_sync(void)
{
	const PvProfile *p = live_profile();
	bool want = p && p->secret[0];
	if (want && worker_is_for(p)) return;
	if (!worker_stop_async()) return;
	u64 now = osGetTime();
	if (!want || now < s_workerRetryAt) return;
	if (!worker_start(p)) s_workerRetryAt = now + 5000;
}


static void on_apt(APT_HookType hook, void *param)
{
	(void)param;
	if (hook == APTHOOK_ONSUSPEND || hook == APTHOOK_ONSLEEP) worker_pause(true);
	else if (hook == APTHOOK_ONRESTORE || hook == APTHOOK_ONWAKEUP) worker_pause(false);
}




static void boot_step(int stage)
{
	if (stage == 1) servers_boot_load();
	else if (stage == 2) worker_sync();
}

static void fatal(const char *msg)
{
	consoleInit(GFX_BOTTOM, NULL);
	printf("\x1b[1;1HPocketVE\n\n%s\n\nPress HOME, then Close.\n", msg);
	while (aptMainLoop()) {
		hidScanInput();
		gfxFlushBuffers();
		gfxSwapBuffers();
		gspWaitForVBlank();
	}
}

int main(void)
{
	gfxInitDefault();
	gfxSet3D(false);
	C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
	C2D_Init(C2D_DEFAULT_MAX_OBJECTS * 2);
	C2D_Prepare();
	romfsInit();
	sys_init();

	prefs_boot();
	dev_init();

	if (!r_init()) {
		C2D_Fini();
		C3D_Fini();
		fatal("Could not load fonts or graphics.");
		romfsExit();
		gfxExit();
		return 0;
	}
	audio_init();

	C3D_RenderTarget *topL = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
	C3D_RenderTarget *topR = C2D_CreateScreenTarget(GFX_TOP, GFX_RIGHT);
	C3D_RenderTarget *bot  = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
	r_set_targets(topL, bot);

	aptHookCookie aptCookie;
	aptHook(&aptCookie, on_apt, NULL);

	float t = 0.f;
	u64 last = osGetTime();
	int stage_done = -1;
	bool jingle = false, rootPushed = false;
	bool on3d = false;

	while (aptMainLoop()) {
		hidScanInput();
		u32 down = hidKeysDown(), held = hidKeysHeld();


		if (ui_quit_requested()) break;

		u64 nowms = osGetTime();
		float dt = (float)(nowms - last) / 1000.f;
		last = nowms;
		t += dt > 0.05f ? 0.05f : dt;
		w_frame(t, down, held);
		down |= w_take_keys();

		int st = pre_stage(t);
		while (stage_done < st) boot_step(++stage_done);
		if (!jingle && t > 0.3f) { jingle = true; audio_play(SFX_TUDUM); }

		float fade = an_in_out_cubic(an_span(t, PRE_FADE_AT, PRE_FADE_LEN));
		if (!rootPushed && t >= PRE_FADE_AT) {
			ui_push(&SERVERS_SCREEN);
			if (prefs_first_run()) ui_push_quiet(&ONBOARD_SCREEN);
			rootPushed = true;
		}
		bool devOwns = dev_frame(down, held);
		if (stage_done >= 1) { live_tick(); actions_tick(); }
		if (t >= PRE_TOTAL && !devOwns) ui_input(down, held, t);
		if (stage_done >= 2) worker_sync();

		bool want3d = g_cfg.effect3d && sys_has_3d();
		if (on3d != want3d) { on3d = want3d; gfxSet3D(on3d); }

		float slider = on3d && !console_active() ? osGet3DSliderState() : 0.f;

		C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
		r_frame_begin();


		float dock = brand_dock(t);
		for (int e = 0; e < (slider > 0.01f ? 2 : 1); e++) {
			float eye = e ? -1.f : 1.f;
			C3D_RenderTarget *tg = e ? topR : topL;
			C2D_TargetClear(tg, COL_BG);
			r_scene_begin(tg);
			w_eye(eye, slider);
			brand_draw_top(t, eye, slider);
			if (dock > 0.f && !ui_draw_top(dock)) overview_draw_top(t, dock);
		}

		C2D_TargetClear(bot, COL_BG);
		r_scene_begin(bot);
		w_eye(0.f, 0.f);
		r_grad_v(0, 0, 320, 240, COL_BG, COL_BG2);
		if (fade < 1.f) pre_draw_bottom(t, 1.f - fade);
		if (fade > 0.f) ui_draw_bottom(fade);
		dev_draw_bottom();

		C3D_FrameEnd(0);
	}



	console_exit();
	worker_stop();
	aptUnhook(&aptCookie);
	dev_exit();
	servers_exit();
	http_exit();
	audio_exit();
	r_exit();
	i18n_exit();
	sys_exit();
	C2D_Fini();
	C3D_Fini();
	romfsExit();
	gfxExit();
	return 0;
}
