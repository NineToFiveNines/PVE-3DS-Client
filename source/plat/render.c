// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "render.h"
#include "sprites_t3x.h"
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdint.h>
#include "i18n.h"
#include "text_boxes.h"
#include "textfit.h"

static C2D_Font        s_tier[2][TS_TIERS];
static C2D_Font        s_brand;
static float           s_brandLf;
static C2D_TextBuf     s_buf;
static C2D_TextBuf     s_measure;
static C2D_SpriteSheet s_sheet;
static float           s_pxOffset;

u32 g_col[TC_COUNT];

void r_set_theme(bool highContrast)
{
	const PvTheme *t = highContrast ? &PV_THEME_HIGH_CONTRAST : &PV_THEME_DARK;
	for (int i = 0; i < TC_COUNT; i++)
		g_col[i] = C2D_Color32((t->c[i] >> 16) & 0xFF, (t->c[i] >> 8) & 0xFF, t->c[i] & 0xFF, 0xFF);
}

bool r_init(void)
{
	static const char *const FAM[2] = { "body", "title" };
	char path[48];
	if (!g_col[TC_TXT]) r_set_theme(false);
	for (int f = 0; f < 2; f++)
		for (int i = 0; i < TS_TIERS; i++) {
			snprintf(path, sizeof path, "romfs:/fonts/%s%d.bcfnt", FAM[f], (int)TS_TIER_PX[f][i]);
			s_tier[f][i] = C2D_FontLoad(path);
			if (!s_tier[f][i]) return false;
		}
	s_brand = C2D_FontLoad("romfs:/fonts/bebas.bcfnt");
	if (!s_brand) return false;
	s_brandLf = C2D_FontGetInfo(s_brand)->lineFeed;
	s_buf = C2D_TextBufNew(6144);
	s_measure = C2D_TextBufNew(512);
	s_sheet = C2D_SpriteSheetLoadFromMem(sprites_t3x, sprites_t3x_size);
	return s_buf && s_sheet;
}

void r_exit(void)
{
	C2D_TextBufDelete(s_buf);
	C2D_TextBufDelete(s_measure);
	for (int f = 0; f < 2; f++)
		for (int i = 0; i < TS_TIERS; i++) if (s_tier[f][i]) C2D_FontFree(s_tier[f][i]);
	if (s_brand) C2D_FontFree(s_brand);
	if (s_sheet) C2D_SpriteSheetFree(s_sheet);
}

void r_frame_begin(void) { C2D_TextBufClear(s_buf); }

static C3D_RenderTarget *s_top, *s_bot;
void r_set_targets(C3D_RenderTarget *top, C3D_RenderTarget *bottom) { s_top = top; s_bot = bottom; }
C3D_RenderTarget *r_target_top(void) { return s_top; }
C3D_RenderTarget *r_target_bottom(void) { return s_bot; }

u32 r_alpha(u32 c, float a)
{
	if (a < 0) a = 0;
	if (a > 1) a = 1;
	u32 al = (u32)(((c >> 24) & 0xFF) * a);
	return (c & 0x00FFFFFF) | (al << 24);
}

u32 r_mix(u32 a, u32 b, float t)
{
	u32 out = 0;
	for (int s = 0; s < 32; s += 8) {
		float x = ((a >> s) & 0xFF) * (1 - t) + ((b >> s) & 0xFF) * t;
		out |= ((u32)x & 0xFF) << s;
	}
	return out;
}



void  r_set_text_offset(float dpx) { s_pxOffset = dpx; }
float r_text_offset(void) { return s_pxOffset; }

static bool scaled(FontId f) { return f == F_BRAND; }
static int  fam_of(FontId f) { return f == F_TITLE ? TS_FAM_TITLE : TS_FAM_BODY; }

float r_px(FontId f, float px)
{
	if (scaled(f)) return px;
	return ts_px(fam_of(f), px, s_pxOffset);
}





static float c2d_k(C2D_Font f) { return 30.f / (float)C2D_FontGetInfo(f)->tglp->cellHeight; }


static C2D_Font font_at(FontId f, float px, float *sc)
{
	if (f == F_BRAND) { *sc = px / (s_brandLf * 0.80f); return s_brand; }
	int fam = fam_of(f);
	int i = ts_tier(fam, px);
	if (i < 0) i = ts_tier(fam, ts_px(fam, px, 0.f));
	*sc = 1.f;
	return s_tier[fam][i < 0 ? 0 : i];
}



C2D_Font r_font(FontId f) { return f == F_BRAND ? s_brand : s_tier[TS_FAM_BODY][0]; }
float r_font_scale(FontId f, float px)
{
	C2D_Font font = r_font(f);
	float sc = f == F_BRAND ? px / (s_brandLf * 0.80f) : px / TS_TIER_PX[TS_FAM_BODY][0];
	return sc / c2d_k(font);
}



static float width_native(FontId f, const char *s, float px);
float r_text_width(FontId f, const char *s, float px)
{
	return width_native(f, s, r_px(f, px));
}

static float width_native(FontId f, const char *s, float px)
{
	if (!s || !*s) return 0;
	float w = 0.f, line = 0.f;
	while (*s) {
		u32 cp;
		s += r_utf8(s, &cp);
		if (cp == '\n') { if (line > w) w = line; line = 0.f; continue; }
		line += r_glyph_w(f, cp, px);
	}
	return line > w ? line : w;
}


static float text_scaled(FontId f, const char *s, float x, float y, float px, float sxk, u32 color, Align al)
{
	if (!s || !*s) return 0;
	float sc;
	C2D_Font font = font_at(f, px, &sc);
	C2D_Text t;
	C2D_TextFontParse(&t, font, s_buf, s);
	C2D_TextOptimize(&t);
	float w = 0, h = 0, dsc = sc / c2d_k(font);
	C2D_TextGetDimensions(&t, dsc * sxk, dsc, &w, &h);
	if (al == AL_CENTER) x -= w / 2; else if (al == AL_RIGHT) x -= w;

	float ty = y - px * 0.18f;
	if (sc == 1.f) ty = y - ((float)C2D_FontGetInfo(font)->ascent - 0.73f * px);
	if (sc == 1.f) { x = floorf(x + 0.5f); ty = floorf(ty + 0.5f); }
	C2D_DrawText(&t, C2D_WithColor, x, ty, 0.5f, dsc * sxk, dsc, color);
	return w;
}

float r_text(FontId f, const char *s, float x, float y, float px, u32 color, Align al)
{
	return text_scaled(f, s, x, y, r_px(f, px), 1.f, color, al);
}



static bool s_showBoxes;
static int  s_overflows;
void r_show_boxes(bool on) { s_showBoxes = on; }
bool r_boxes_shown(void) { return s_showBoxes; }
int  r_overflow_count(void) { return s_overflows; }

static float adv_cb(void *ctx, uint32_t cp, float px) { return r_glyph_w((FontId)(intptr_t)ctx, cp, px); }

static void box_outline(float x, float y, float w, float h, Align al, bool over)
{
	if (!s_showBoxes) return;
	float l = al == AL_CENTER ? x - w / 2.f : al == AL_RIGHT ? x - w : x;
	u32 c = over ? C2D_Color32(0xFF, 0x30, 0x30, 0xE0) : C2D_Color32(0x30, 0xC8, 0xFF, 0x90);
	r_rect(l, y - 1.f, w, 1.f, c);
	r_rect(l, y + h, w, 1.f, c);
	r_rect(l, y - 1.f, 1.f, h + 1.f, c);
	r_rect(l + w - 1.f, y - 1.f, 1.f, h + 1.f, c);
}



float r_text_box(FontId f, const char *s, float x, float y, float px, u32 color, Align al, float maxW, int maxLines)
{
	if (!s || !*s) return 0;
	if (maxLines < 1) maxLines = 1;
	if (maxLines > TF_MAX_LINES) maxLines = TF_MAX_LINES;
	px = r_px(f, px);
	TfLayout L;
	float down = scaled(f) ? px - 1.f : ts_down(fam_of(f), px);
	bool fits = tf_fit_to(s, maxW, maxLines, px, down, adv_cb, (void *)(intptr_t)f, &L);
	float lh = tf_line_h(s, L.px);
	if (!fits) {
		s_overflows++;
		if (L.n > maxLines) {
			L.len[maxLines - 1] = (int)strlen(s) - L.start[maxLines - 1];
			L.w[maxLines - 1] = tf_width(s + L.start[maxLines - 1], L.len[maxLines - 1], L.px, adv_cb, (void *)(intptr_t)f);
			L.n = maxLines;
		}
	}
	box_outline(x, y, maxW, lh * (float)maxLines - (lh - L.px), al, !fits);
	float widest = 0.f;
	char line[256];
	for (int i = 0; i < L.n; i++) {
		int n = L.len[i] < (int)sizeof line - 1 ? L.len[i] : (int)sizeof line - 1;
		memcpy(line, s + L.start[i], (size_t)n);
		line[n] = 0;
		for (int c = 0; c < n; c++) if (line[c] == '\n') line[c] = ' ';
		float k = L.w[i] > maxW && L.w[i] > 0.f ? maxW / L.w[i] : 1.f;
		float w = text_scaled(f, line, x, y + lh * (float)i, L.px, k, color, al);
		if (w > widest) widest = w;
	}
	return widest;
}


float r_text_fit(FontId f, const char *s, float x, float y, float px, u32 color, Align al, float maxW)
{
	if (!s) return 0;
	const char *key = i18n_key_of(s);
	if (!key && r_text_width(f, s, px) <= maxW) {
		box_outline(x, y, maxW, r_px(f, px), al, false);
		return r_text(f, s, x, y, px, color, al);
	}
	return r_text_box(f, s, x, y, px, color, al, maxW, key ? tbox_lines(key) : 1);
}


static float s_marquee = 20.f;
void r_set_marquee_speed(float pxPerS) { s_marquee = pxPerS > 1.f ? pxPerS : 1.f; }


#define WCACHE 32
static struct { uint32_t h; float px; FontId f; float w; } s_wc[WCACHE];
static int s_wcNext;

static float data_width(FontId f, const char *s, float px)
{
	uint32_t h = 2166136261u;
	for (const unsigned char *u = (const unsigned char *)s; *u; u++) h = (h ^ *u) * 16777619u;
	for (int i = 0; i < WCACHE; i++)
		if (s_wc[i].h == h && s_wc[i].px == px && s_wc[i].f == f && s_wc[i].w > 0.f) return s_wc[i].w;
	float w = width_native(f, s, px);
	s_wc[s_wcNext].h = h;
	s_wc[s_wcNext].px = px;
	s_wc[s_wcNext].f = f;
	s_wc[s_wcNext].w = w;
	s_wcNext = (s_wcNext + 1) % WCACHE;
	return w;
}

static float s_sceneW = 400.f;

void r_scene_begin(C3D_RenderTarget *t)
{
	C2D_SceneBegin(t);
	s_sceneW = t == s_bot ? 320.f : 400.f;
}



static void clip(float x, float y, float w, float h)
{
	C2D_Flush();
	if (w <= 0.f) { C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0); return; }
	C3D_Mtx m;
	C2D_ViewSave(&m);
	float l = x + m.r[0].w, t = y + m.r[1].w, r = l + w, b = t + h;
	if (l < 0.f) l = 0.f;
	if (t < 0.f) t = 0.f;
	if (r > s_sceneW) r = s_sceneW;
	if (b > 240.f) b = 240.f;
	if (r <= l || b <= t) { l = r = t = b = 0.f; }
	C3D_SetScissor(GPU_SCISSOR_NORMAL, (u32)(240.f - b), (u32)(s_sceneW - r), (u32)(240.f - t), (u32)(s_sceneW - l));
}



float r_text_data(FontId f, const char *s, float x, float y, float px, u32 color, Align al, float maxW, bool focused)
{
	if (!s || !*s) return 0;
	px = r_px(f, px);
	float w = data_width(f, s, px);
	box_outline(x, y, maxW, px, al, false);
	if (w <= maxW) return text_scaled(f, s, x, y, px, 1.f, color, al);
	float left = al == AL_CENTER ? x - maxW / 2.f : al == AL_RIGHT ? x - maxW : x;
	if (focused) {

		const float speed = s_marquee;
		float over = w - maxW, period = 2.f + over / speed;
		float t = fmodf((float)(osGetTime() % 600000ULL) / 1000.f, period);
		float off = t < 1.f ? 0.f : (t < 1.f + over / speed ? (t - 1.f) * speed : over);
		clip(left, y - px * 0.4f, maxW, px * 1.8f);
		text_scaled(f, s, left - off, y, px, 1.f, color, AL_LEFT);
		clip(0.f, 0.f, 0.f, 0.f);
		return maxW;
	}

	char buf[256];
	size_t n = 0;
	float acc = 0.f;
	int ends[256], ne = 0;
	while (s[n] && n < sizeof buf - 5) {
		u32 cp;
		int k = r_utf8(s + n, &cp);
		float gw = r_glyph_w(f, cp, px);
		if (acc + gw > maxW) break;
		acc += gw;
		n += (size_t)k;
		if (ne < 256) ends[ne++] = (int)n;
	}
	int fade = ne >= 6 ? 3 : 0;
	int solid = fade ? ends[ne - 1 - fade] : (int)n;
	memcpy(buf, s, (size_t)solid);
	buf[solid] = 0;
	float dx = text_scaled(f, buf, left, y, px, 1.f, color, AL_LEFT);
	for (int i = 0; i < fade; i++) {
		int a0 = ends[ne - 1 - fade + i], a1 = ends[ne - fade + i];
		memcpy(buf, s + a0, (size_t)(a1 - a0));
		buf[a1 - a0] = 0;
		dx += text_scaled(f, buf, left + dx, y, px, 1.f, r_alpha(color, 0.65f - 0.22f * (float)i), AL_LEFT);
	}
	return maxW;
}


static int s_noBox;
int r_missing_boxes(void) { return s_noBox; }

float r_ui_str(const char *key, const char *ctx, const char *s, float x, float y, u32 color, Align al)
{
	const TBox *b = tbox_get(key, ctx);
	if (!b) b = tbox_get(key, NULL);
	if (!b) { s_noBox++; return r_text_box(F_BODY, s, x, y, TS_MIN, color, al, 288.f, 1); }
	return r_text_box(b->font == TB_TITLE ? F_TITLE : F_BODY, s, x, y, b->px, color, al, b->maxW, b->maxLines);
}

float r_ui(const char *key, const char *ctx, float x, float y, u32 color, Align al)
{
	return r_ui_str(key, ctx, T(key), x, y, color, al);
}

float r_ui_w(const char *key, const char *ctx)
{
	const TBox *b = tbox_get(key, ctx);
	return b ? b->maxW : 0.f;
}


void r_rect(float x, float y, float w, float h, u32 c) { C2D_DrawRectSolid(x, y, 0.5f, w, h, c); }
void r_grad_v(float x, float y, float w, float h, u32 t, u32 b) { C2D_DrawRectangle(x, y, 0.5f, w, h, t, t, b, b); }
void r_grad_h(float x, float y, float w, float h, u32 l, u32 r) { C2D_DrawRectangle(x, y, 0.5f, w, h, l, r, l, r); }
void r_circle(float x, float y, float rad, u32 c) { C2D_DrawCircleSolid(x, y, 0.5f, rad, c); }
void r_line(float x0, float y0, float x1, float y1, float th, u32 c) { C2D_DrawLine(x0, y0, c, x1, y1, c, th, 0.5f); }

void r_round(float x, float y, float w, float h, float r, u32 c)
{
	if (r * 2 > h) r = h / 2;
	if (r * 2 > w) r = w / 2;
	if (r < 1) { r_rect(x, y, w, h, c); return; }
	r_rect(x + r, y, w - 2 * r, h, c);
	r_rect(x, y + r, r, h - 2 * r, c);
	r_rect(x + w - r, y + r, r, h - 2 * r, c);
	r_circle(x + r, y + r, r, c);
	r_circle(x + w - r, y + r, r, c);
	r_circle(x + r, y + h - r, r, c);
	r_circle(x + w - r, y + h - r, r, c);
}

void r_ring(float cx, float cy, float r0, float r1, float from, float to, u32 c)
{
	const int seg = 48;
	float a0 = from;
	float step = (to - from) / seg;
	for (int i = 0; i < seg; i++) {
		float a1 = a0 + step;
		float s0 = sinf(a0), c0 = cosf(a0), s1 = sinf(a1), c1 = cosf(a1);
		float ax = cx + c0 * r0, ay = cy + s0 * r0, bx = cx + c0 * r1, by = cy + s0 * r1;
		float dx = cx + c1 * r0, dy = cy + s1 * r0, ex = cx + c1 * r1, ey = cy + s1 * r1;
		C2D_DrawTriangle(ax, ay, c, bx, by, c, ex, ey, c, 0.5f);
		C2D_DrawTriangle(ax, ay, c, ex, ey, c, dx, dy, c, 0.5f);
		a0 = a1;
	}
}

void r_round_outline(float x, float y, float w, float h, float r, float th, u32 c)
{
	r_rect(x + r, y, w - 2 * r, th, c);
	r_rect(x + r, y + h - th, w - 2 * r, th, c);
	r_rect(x, y + r, th, h - 2 * r, c);
	r_rect(x + w - th, y + r, th, h - 2 * r, c);
	r_ring(x + r, y + r, r - th, r, (float)M_PI, (float)M_PI * 1.5f, c);
	r_ring(x + w - r, y + r, r - th, r, (float)M_PI * 1.5f, (float)M_PI * 2.f, c);
	r_ring(x + r, y + h - r, r - th, r, (float)M_PI * .5f, (float)M_PI, c);
	r_ring(x + w - r, y + h - r, r - th, r, 0, (float)M_PI * .5f, c);
}

void r_pill(float x, float y, const char *label, u32 bg, u32 fg, float px)
{
	float w = r_text_width(F_BODY, label, px) + px * 1.4f;
	float h = px * 1.7f;
	r_round(x, y, w, h, h / 2, bg);
	r_text(F_BODY, label, x + w / 2, y + (h - px) / 2 + 0.5f, px, fg, AL_CENTER);
}

void r_spark(float x, float y, float w, float h, const float *v, int n, u32 c)
{
	if (n < 2) return;
	float mx = 1;
	for (int i = 0; i < n; i++) if (v[i] > mx) mx = v[i];
	mx *= 1.15f;
	float dx = w / (float)(n - 1);
	float ox = x;
	for (int i = 1; i < n; i++) {
		float x0 = ox + dx * (i - 1), x1 = ox + dx * i;
		if (v[i - 1] < 0 || v[i] < 0) {
			if (v[i] < 0) r_rect(x1 - 1.5f, y, 3, h, r_alpha(COL_DOWN, 0.8f));
			continue;
		}
		float y0 = y + h - v[i - 1] / mx * h, y1 = y + h - v[i] / mx * h;

		C2D_DrawTriangle(x0, y0, r_alpha(c, .25f), x1, y1, r_alpha(c, .25f), x0, y + h, r_alpha(c, 0), 0.5f);
		C2D_DrawTriangle(x1, y1, r_alpha(c, .25f), x1, y + h, r_alpha(c, 0), x0, y + h, r_alpha(c, 0), 0.5f);
		r_line(x0, y0, x1, y1, 1.6f, c);
	}
}


static C2D_Image img(int id) { return C2D_SpriteSheetGetImage(s_sheet, id); }
float r_sprite_w(int id) { return img(id).subtex->width; }
float r_sprite_h(int id) { return img(id).subtex->height; }

void r_sprite(int id, float x, float y, float sx, float sy, float a)
{
	C2D_ImageTint t;
	C2D_AlphaImageTint(&t, a);
	C2D_DrawImageAt(img(id), x, y, 0.5f, &t, sx, sy);
}

void r_sprite_c(int id, float cx, float cy, float sx, float sy, float a)
{
	r_sprite(id, cx - r_sprite_w(id) * sx / 2, cy - r_sprite_h(id) * sy / 2, sx, sy, a);
}

void r_sprite_tint(int id, float x, float y, float s, u32 color)
{
	C2D_ImageTint t;
	C2D_PlainImageTint(&t, color, 1.0f);
	C2D_DrawImageAt(img(id), x, y, 0.5f, &t, s, s);
}


float r_glyph_w(FontId f, u32 cp, float px)
{
	float sc;
	C2D_Font font = font_at(f, px, &sc);
	int gi = C2D_FontGlyphIndexFromCodePoint(font, cp);
	charWidthInfo_s *cw = C2D_FontGetCharWidthInfo(font, gi);
	return cw ? cw->charWidth * sc : px * 0.5f;
}


int r_utf8(const char *s, u32 *cp)
{
	const unsigned char *u = (const unsigned char *)s;
	if (u[0] < 0x80) { *cp = u[0]; return 1; }
	if ((u[0] & 0xE0) == 0xC0 && u[1]) { *cp = ((u[0] & 0x1F) << 6) | (u[1] & 0x3F); return 2; }
	if ((u[0] & 0xF0) == 0xE0 && u[1] && u[2]) { *cp = ((u[0] & 0x0F) << 12) | ((u[1] & 0x3F) << 6) | (u[2] & 0x3F); return 3; }
	if ((u[0] & 0xF8) == 0xF0 && u[1] && u[2] && u[3]) { *cp = ((u[0] & 0x07) << 18) | ((u[1] & 0x3F) << 12) | ((u[2] & 0x3F) << 6) | (u[3] & 0x3F); return 4; }
	*cp = '?'; return 1;
}
