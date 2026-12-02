// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "textfit.h"
#include <string.h>

void tf_utf8_clip(char *s)
{
	size_t n = strlen(s), i = n;
	while (i > 0 && ((unsigned char)s[i - 1] & 0xC0) == 0x80) i--;
	if (i == 0) { s[0] = 0; return; }
	unsigned char lead = (unsigned char)s[i - 1];
	size_t need = lead < 0x80 ? 1 : (lead & 0xE0) == 0xC0 ? 2 : (lead & 0xF0) == 0xE0 ? 3 : (lead & 0xF8) == 0xF0 ? 4 : 1;
	if (n - (i - 1) < need) s[i - 1] = 0;
}

int tf_utf8(const char *s, uint32_t *cp)
{
	const unsigned char *u = (const unsigned char *)s;
	if (u[0] < 0x80) { *cp = u[0]; return 1; }
	if ((u[0] & 0xE0) == 0xC0 && (u[1] & 0xC0) == 0x80) { *cp = ((u[0] & 0x1Fu) << 6) | (u[1] & 0x3Fu); return 2; }
	if ((u[0] & 0xF0) == 0xE0 && (u[1] & 0xC0) == 0x80 && (u[2] & 0xC0) == 0x80) {
		*cp = ((u[0] & 0x0Fu) << 12) | ((u[1] & 0x3Fu) << 6) | (u[2] & 0x3Fu);
		return 3;
	}
	if ((u[0] & 0xF8) == 0xF0 && (u[1] & 0xC0) == 0x80 && (u[2] & 0xC0) == 0x80 && (u[3] & 0xC0) == 0x80) {
		*cp = ((u[0] & 0x07u) << 18) | ((u[1] & 0x3Fu) << 12) | ((u[2] & 0x3Fu) << 6) | (u[3] & 0x3Fu);
		return 4;
	}
	*cp = '?';
	return 1;
}

bool tf_is_cjk(uint32_t cp)
{
	return (cp >= 0x2E80 && cp <= 0x9FFF) || (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFF00 && cp <= 0xFFEF);
}


static bool no_start(uint32_t cp)
{
	switch (cp) {
	case 0x3001: case 0x3002: case 0xFF0C: case 0xFF0E: case 0xFF09: case 0x300D: case 0x300F:
	case 0x3011: case 0xFF01: case 0xFF1F: case 0xFF1A: case 0x30FC: case 0x30FB:
	case ')': case ',': case '.': case ':': case '!': case '?': case ';':
		return true;
	default:
		return false;
	}
}


static bool no_end(uint32_t cp) { return cp == 0x300C || cp == 0x300E || cp == 0x3010 || cp == 0xFF08 || cp == '('; }

float tf_width(const char *s, int len, float px, TfAdvance adv, void *ctx)
{
	float w = 0.f;
	int i = 0;
	while (i < len && s[i]) {
		uint32_t cp;
		i += tf_utf8(s + i, &cp);
		if (cp != '\n') w += adv(ctx, cp, px);
	}
	return w;
}

float tf_line_h(const char *s, float px)
{
	if (s) {
		for (int i = 0; s[i];) {
			uint32_t cp;
			i += tf_utf8(s + i, &cp);
			if (tf_is_cjk(cp)) return px * 1.4f;
		}
	}
	return px * 1.3f;
}



static int line_end(const char *s, int start, float maxW, float px, TfAdvance adv, void *ctx, int *len)
{
	float w = 0.f;
	int i = start, brEnd = -1, brNext = -1;
	while (s[i]) {
		uint32_t cp;
		int k = tf_utf8(s + i, &cp);
		if (cp == '\n') { *len = i - start; return i + 1; }
		float cw = adv(ctx, cp, px);
		if (w + cw > maxW && i > start) {
			if (brEnd > start) { *len = brEnd - start; return brNext; }
			*len = i - start;
			return i;
		}
		w += cw;
		uint32_t nx = 0;
		if (s[i + k]) tf_utf8(s + i + k, &nx);
		if (cp == ' ') { brEnd = i; brNext = i + k; }
		else if ((cp == '-' || cp == '/') && nx && nx != ' ') { brEnd = i + k; brNext = i + k; }
		else if (nx && (tf_is_cjk(cp) || tf_is_cjk(nx)) && nx != ' ' && !no_start(nx) && !no_end(cp)) {
			brEnd = i + k;
			brNext = i + k;
		}
		i += k;
	}
	*len = i - start;
	return i;
}

int tf_wrap(const char *s, float maxW, int maxLines, float px, TfAdvance adv, void *ctx, TfLayout *out)
{
	memset(out, 0, sizeof *out);
	out->px = px;
	if (!s) s = "";
	int pos = 0, n = 0;
	bool tooWide = false;
	if (maxW < 1.f) maxW = 1.f;
	while (s[pos] || n == 0) {
		int len = 0;
		int next = line_end(s, pos, maxW, px, adv, ctx, &len);
		while (len > 0 && s[pos + len - 1] == ' ') len--;
		if (n < TF_MAX_LINES) {
			out->start[n] = pos;
			out->len[n] = len;
		} else {
			out->len[TF_MAX_LINES - 1] = (pos + len) - out->start[TF_MAX_LINES - 1];
		}
		n++;
		bool forced = next > 0 && s[next - 1] == '\n';
		pos = next;
		if (!forced) while (s[pos] == ' ') pos++;
		if (!s[pos] && !forced) break;
		if (!s[pos] && forced) {
			break;
		}
	}
	out->n = n < TF_MAX_LINES ? n : TF_MAX_LINES;
	for (int i = 0; i < out->n; i++) {
		out->w[i] = tf_width(s + out->start[i], out->len[i], px, adv, ctx);
		if (out->w[i] > maxW + 0.01f) tooWide = true;
		if (out->w[i] > out->width) out->width = out->w[i];
	}
	out->fits = n <= maxLines && !tooWide;
	return n;
}

bool tf_fit_to(const char *s, float maxW, int maxLines, float px, float pxDown, TfAdvance adv, void *ctx, TfLayout *out)
{
	tf_wrap(s, maxW, maxLines, px, adv, ctx, out);
	if (out->fits || pxDown <= 0.f || pxDown >= px) return out->fits;
	TfLayout big = *out;
	tf_wrap(s, maxW, maxLines, pxDown, adv, ctx, out);
	if (!out->fits) *out = big;
	return out->fits;
}

bool tf_fit(const char *s, float maxW, int maxLines, float px, TfAdvance adv, void *ctx, TfLayout *out)
{
	tf_wrap(s, maxW, maxLines, px, adv, ctx, out);
	if (out->fits || px <= 2.f) return out->fits;
	tf_wrap(s, maxW, maxLines, px - 1.f, adv, ctx, out);
	return out->fits;
}
