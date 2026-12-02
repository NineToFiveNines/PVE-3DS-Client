// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "audio.h"
#include "config.h"
#include <3ds.h>
#include <stdio.h>
#include <string.h>

#define CHANNELS 4

static const char *s_files[SFX_COUNT] = { "move", "select", "back", "tab", "ok", "alert", "tudum" };
static s16  *s_pcm[SFX_COUNT];
static u32   s_samples[SFX_COUNT];
static u32   s_rate = 32728;
static ndspWaveBuf s_wb[CHANNELS];
static int   s_next;
static bool  s_ok;

static bool load(int i)
{
	char path[64];
	snprintf(path, sizeof path, "romfs:/sfx/%s.wav", s_files[i]);
	FILE *f = fopen(path, "rb");
	if (!f) return false;
	u8 hdr[44];
	if (fread(hdr, 1, 44, f) != 44) { fclose(f); return false; }
	u32 bytes = hdr[40] | hdr[41] << 8 | hdr[42] << 16 | (u32)hdr[43] << 24;
	s_rate = hdr[24] | hdr[25] << 8 | hdr[26] << 16 | (u32)hdr[27] << 24;
	s_pcm[i] = linearAlloc(bytes);
	if (!s_pcm[i]) { fclose(f); return false; }
	fread(s_pcm[i], 1, bytes, f);
	fclose(f);
	s_samples[i] = bytes / 2;
	DSP_FlushDataCache(s_pcm[i], bytes);
	return true;
}

bool audio_init(void)
{
	if (R_FAILED(ndspInit())) return false;
	ndspSetOutputMode(NDSP_OUTPUT_STEREO);
	for (int c = 0; c < CHANNELS; c++) {
		ndspChnReset(c);
		ndspChnSetInterp(c, NDSP_INTERP_LINEAR);
		ndspChnSetRate(c, (float)s_rate);
		ndspChnSetFormat(c, NDSP_FORMAT_MONO_PCM16);
		float mix[12] = { 0.9f, 0.9f };
		ndspChnSetMix(c, mix);
	}
	for (int i = 0; i < SFX_COUNT; i++) load(i);
	s_ok = true;
	return true;
}

void audio_exit(void)
{
	if (!s_ok) return;
	ndspExit();
	for (int i = 0; i < SFX_COUNT; i++) if (s_pcm[i]) linearFree(s_pcm[i]);
}

void audio_play(Sfx s)
{
	if (!s_ok || !g_cfg.sound || !s_pcm[s]) return;
	int c = (s == SFX_TUDUM || s == SFX_ALERT) ? 0 : 1 + (s_next++ % (CHANNELS - 1));
	ndspChnWaveBufClear(c);
	memset(&s_wb[c], 0, sizeof s_wb[c]);
	s_wb[c].data_vaddr = s_pcm[s];
	s_wb[c].nsamples = s_samples[s];
	ndspChnWaveBufAdd(c, &s_wb[c]);
}
