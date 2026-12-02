// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "qr.h"
#include <3ds.h>
#include <citro2d.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "audio.h"
#include "i18n.h"
#include "profile.h"
#include "render.h"
#include "third_party/quirc/quirc.h"

#define CW 400
#define CH 240
#define TW 512
#define TH 256
#define FRAME_BYTES (CW * CH * 2)

static char s_err[96];

const char *qr_error(void) { return s_err; }


static inline u32 tile_ofs(int x, int y)
{
	return (u32)((((y >> 3) * (TW >> 3) + (x >> 3)) << 6) +
	             ((x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2) | ((x & 4) << 2) | ((y & 4) << 3)));
}


static void convert(const u16 *cam, u16 *tex, uint8_t *gray)
{
	for (int y = 0; y < CH; y++) {
		const u16 *row = cam + y * CW;
		uint8_t *g = gray ? gray + y * CW : NULL;
		for (int x = 0; x < CW; x++) {
			u16 p = row[x];
			tex[tile_ofs(x, y)] = p;
			if (!g) continue;
			unsigned r = (p >> 11) & 0x1F, gg = (p >> 5) & 0x3F, b = p & 0x1F;
			g[x] = (uint8_t)((r * 8 * 77 + gg * 4 * 150 + b * 8 * 29) >> 8);
		}
	}
}


static bool decode(struct quirc *q, char *out, size_t n)
{
	bool ok = false;
	int count = quirc_count(q);
	struct quirc_code *code = malloc(sizeof *code);
	struct quirc_data *data = malloc(sizeof *data);
	if (!code || !data) goto done;
	for (int i = 0; i < count && !ok; i++) {
		quirc_extract(q, i, code);
		quirc_decode_error_t e = quirc_decode(code, data);
		if (e == QUIRC_ERROR_DATA_ECC) {
			quirc_flip(code);
			e = quirc_decode(code, data);
		}
		if (e != QUIRC_SUCCESS || data->payload_len <= 0 || (size_t)data->payload_len >= n) continue;
		bool printable = true;
		for (int k = 0; k < data->payload_len; k++)
			if (data->payload[k] < 0x20 || data->payload[k] > 0x7e) { printable = false; break; }
		if (!printable) continue;
		memcpy(out, data->payload, (size_t)data->payload_len);
		out[data->payload_len] = 0;
		ok = true;
	}
done:
	if (code) { pv_wipe(code, sizeof *code); free(code); }
	if (data) { pv_wipe(data, sizeof *data); free(data); }
	return ok;
}

static bool cam_start(u32 *unit)
{
	if (R_FAILED(camInit())) return false;
	if (R_FAILED(CAMU_SetSize(SELECT_OUT1, SIZE_CTR_TOP_LCD, CONTEXT_A)) ||
	    R_FAILED(CAMU_SetOutputFormat(SELECT_OUT1, OUTPUT_RGB_565, CONTEXT_A)) ||
	    R_FAILED(CAMU_SetFrameRate(SELECT_OUT1, FRAME_RATE_15)) ||
	    R_FAILED(CAMU_SetNoiseFilter(SELECT_OUT1, true)) ||
	    R_FAILED(CAMU_SetAutoExposure(SELECT_OUT1, true)) ||
	    R_FAILED(CAMU_SetAutoWhiteBalance(SELECT_OUT1, true)) ||
	    R_FAILED(CAMU_SetTrimming(PORT_CAM1, false)) ||
	    R_FAILED(CAMU_GetMaxBytes(unit, CW, CH)) ||
	    R_FAILED(CAMU_SetTransferBytes(PORT_CAM1, *unit, CW, CH)) ||
	    R_FAILED(CAMU_Activate(SELECT_OUT1)) ||
	    R_FAILED(CAMU_ClearBuffer(PORT_CAM1)) ||
	    R_FAILED(CAMU_StartCapture(PORT_CAM1))) {
		CAMU_Activate(SELECT_NONE);
		camExit();
		return false;
	}
	return true;
}



static void cam_stop(Handle *recv)
{
	CAMU_StopCapture(PORT_CAM1);
	CAMU_ClearBuffer(PORT_CAM1);
	if (*recv) {
		svcWaitSynchronization(*recv, 50000000LL);
		svcCloseHandle(*recv);
		*recv = 0;
	}
	CAMU_Activate(SELECT_NONE);
	camExit();
}

static void draw_bottom(float t)
{
	r_grad_v(0, 0, 320, 240, COL_BG, COL_BG2);
	r_ui("qr.title", NULL, 160.f, 56.f, COL_TXT, AL_CENTER);
	r_ui("qr.aim", NULL, 160.f, 92.f, COL_MUT, AL_CENTER);
	float a = 0.5f + 0.5f * sinf(t * 4.f);
	r_circle(150.f, 156.f, 3.f, r_alpha(COL_ACCENT, a));
	r_ui("qr.searching", NULL, 160.f, 150.f, COL_DIM, AL_LEFT);
	char hint[48];
	snprintf(hint, sizeof hint, "B  %s", T("btn.cancel"));
	r_text_fit(F_BODY, hint, 16.f, 214.f, TS_MIN, COL_MUT, AL_LEFT, 288.f);
}

static void draw_top(C2D_Image *img)
{
	C2D_DrawImageAt(*img, 0.f, 0.f, 0.5f, NULL, 1.f, 1.f);

	const float s = 180.f, x = 200.f - s / 2.f, y = 120.f - s / 2.f, l = 26.f, th = 3.f;
	r_rect(x, y, l, th, COL_ACCENT);          r_rect(x, y, th, l, COL_ACCENT);
	r_rect(x + s - l, y, l, th, COL_ACCENT);  r_rect(x + s - th, y, th, l, COL_ACCENT);
	r_rect(x, y + s - th, l, th, COL_ACCENT); r_rect(x, y + s - l, th, l, COL_ACCENT);
	r_rect(x + s - l, y + s - th, l, th, COL_ACCENT); r_rect(x + s - th, y + s - l, th, l, COL_ACCENT);
}



typedef struct {
	struct quirc *q;
	LightEvent go;
	bool busy, quit, found;
	char *out;
	size_t n;
} Decoder;

static void dec_main(void *arg)
{
	Decoder *d = arg;
	for (;;) {
		LightEvent_Wait(&d->go);
		if (__atomic_load_n(&d->quit, __ATOMIC_ACQUIRE)) break;
		quirc_end(d->q);
		if (decode(d->q, d->out, d->n)) __atomic_store_n(&d->found, true, __ATOMIC_RELEASE);
		__atomic_store_n(&d->busy, false, __ATOMIC_RELEASE);
	}
}

bool qr_scan(char *out, size_t n)
{
	s_err[0] = 0;
	if (!out || n == 0) return false;
	out[0] = 0;
	C3D_RenderTarget *top = r_target_top(), *bot = r_target_bottom();
	if (!top || !bot) { snprintf(s_err, sizeof s_err, "%s", T("qr.err.render")); return false; }

	bool found = false, camOn = false;
	u32 unit = 0;
	u16 *buf[2] = { linearAlloc(FRAME_BYTES), linearAlloc(FRAME_BYTES) };
	char *decOut = malloc(n);
	Decoder dec = { .q = quirc_new(), .out = decOut, .n = n };
	Thread th = NULL;
	Handle ev[2] = { 0, 0 };
	C3D_Tex tex;
	bool texOk = C3D_TexInit(&tex, TW, TH, GPU_RGB565);
	bool was3d = gfxIs3D();
	if (!buf[0] || !buf[1] || !decOut || !dec.q || !texOk || quirc_resize(dec.q, CW, CH) < 0) {
		snprintf(s_err, sizeof s_err, "%s", T("qr.err.mem"));
		goto out;
	}
	C3D_TexSetFilter(&tex, GPU_LINEAR, GPU_LINEAR);
	memset(tex.data, 0, tex.size);
	Tex3DS_SubTexture sub = { CW, CH, 0.f, 1.f, (float)CW / TW, 1.f - (float)CH / TH };
	C2D_Image img = { &tex, &sub };

	LightEvent_Init(&dec.go, RESET_ONESHOT);
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	th = threadCreate(dec_main, &dec, 64 * 1024, prio + 1, -2, false);
	if (!th) { snprintf(s_err, sizeof s_err, "%s", T("qr.err.decoder")); goto out; }

	if (!cam_start(&unit)) { snprintf(s_err, sizeof s_err, "%s", T("qr.err.camera")); goto out; }
	camOn = true;
	if (R_FAILED(CAMU_GetBufferErrorInterruptEvent(&ev[0], PORT_CAM1))) {
		ev[0] = 0;
		snprintf(s_err, sizeof s_err, "%s", T("qr.err.camera"));
		goto out;
	}
	gfxSet3D(false);

	int cur = 0;
	u64 lastFrame = osGetTime();
	unsigned frames = 0;
	float t = 0.f;
	u64 prev = osGetTime();
	while (aptMainLoop()) {
		hidScanInput();
		if (hidKeysDown() & KEY_B) { audio_play(SFX_BACK); break; }

		if (ev[1] == 0 && R_FAILED(CAMU_SetReceiving(&ev[1], buf[cur], PORT_CAM1, FRAME_BYTES, (s16)unit))) ev[1] = 0;


		s32 idx = -1;
		bool fresh = false;
		if (ev[1] && svcWaitSynchronizationN(&idx, ev, 2, false, 0) == 0) {
			if (idx == 0) {
				svcCloseHandle(ev[1]);
				ev[1] = 0;
				CAMU_StopCapture(PORT_CAM1);
				CAMU_ClearBuffer(PORT_CAM1);
				CAMU_StartCapture(PORT_CAM1);
			} else if (idx == 1) {
				svcCloseHandle(ev[1]);
				ev[1] = 0;
				int done = cur;
				cur ^= 1;

				if (R_FAILED(CAMU_SetReceiving(&ev[1], buf[cur], PORT_CAM1, FRAME_BYTES, (s16)unit))) ev[1] = 0;
				GSPGPU_InvalidateDataCache(buf[done], FRAME_BYTES);
				bool feed = !__atomic_load_n(&dec.busy, __ATOMIC_ACQUIRE) && (frames++ % 2) == 0;
				int w = 0, h = 0;
				convert(buf[done], tex.data, feed ? quirc_begin(dec.q, &w, &h) : NULL);
				C3D_TexFlush(&tex);
				if (feed) {
					__atomic_store_n(&dec.busy, true, __ATOMIC_RELEASE);
					LightEvent_Signal(&dec.go);
				}
				fresh = true;
			}
		}
		u64 now = osGetTime();

		if (now - prev > 500) lastFrame = now;
		if (fresh) lastFrame = now;
		else if (now - lastFrame > 3000) {
			snprintf(s_err, sizeof s_err, "%s", T("qr.err.stopped"));
			break;
		}
		t += (float)(now - prev) / 1000.f;
		prev = now;

		C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
		r_frame_begin();
		C2D_TargetClear(top, COL_BG);
		r_scene_begin(top);
		C2D_ViewReset();
		draw_top(&img);
		C2D_TargetClear(bot, COL_BG);
		r_scene_begin(bot);
		C2D_ViewReset();
		draw_bottom(t);
		C3D_FrameEnd(0);

		if (__atomic_load_n(&dec.found, __ATOMIC_ACQUIRE)) {
			found = true;
			audio_play(SFX_OK);
			break;
		}
	}

out:
	if (th) {
		__atomic_store_n(&dec.quit, true, __ATOMIC_RELEASE);
		LightEvent_Signal(&dec.go);
		threadJoin(th, U64_MAX);
		threadFree(th);
	}
	if (camOn) cam_stop(&ev[1]);
	if (ev[1]) svcCloseHandle(ev[1]);
	if (ev[0]) svcCloseHandle(ev[0]);
	gfxSet3D(was3d);
	if (found) snprintf(out, n, "%s", decOut);

	for (int i = 0; i < 2; i++)
		if (buf[i]) { pv_wipe(buf[i], FRAME_BYTES); linearFree(buf[i]); }
	if (decOut) { pv_wipe(decOut, n); free(decOut); }
	if (texOk) { pv_wipe(tex.data, tex.size); C3D_TexDelete(&tex); }
	if (dec.q) {
		int w = 0, h = 0;
		uint8_t *gray = quirc_begin(dec.q, &w, &h);
		if (gray) pv_wipe(gray, (size_t)w * (size_t)h);
		quirc_destroy(dec.q);
	}
	if (!found) out[0] = 0;
	return found;
}
