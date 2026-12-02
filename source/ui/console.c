// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z

















#include "console.h"
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "audio.h"
#include "config.h"
#include "i18n.h"
#include "keymap.h"
#include "live.h"
#include "pve_term.h"
#include "render.h"
#include "term.h"
#include "termsess.h"

#define TOP_W     400.f
#define FEED_MAX  (12 * 1024)



static Term     s_t;
static char     s_node[64], s_title[96];
static PvTermTarget s_tgt;
static bool     s_wide, s_leaving, s_restart, s_started;
static bool     s_newBelow;
static bool     s_help;
static int      s_helpPage;
static PvYTap   s_ytap;
static int      s_menu = -1;
static bool     s_grid;
static int      s_layoutId = -1;
static PvKbd    s_kb;
static uint8_t *s_feed;

static TermGeom geom(void) { return tg_geom(s_wide); }




#define RGB(r, g, b) (0xFF000000u | ((u32)(b) << 16) | ((u32)(g) << 8) | (u32)(r))

static const u32 PAL[16] = {
	RGB(0x1E, 0x1E, 0x1E), RGB(0xCD, 0x31, 0x31), RGB(0x0D, 0xBC, 0x79),
	RGB(0xE5, 0xE5, 0x10), RGB(0x24, 0x72, 0xC8), RGB(0xBC, 0x3F, 0xBC),
	RGB(0x11, 0xA8, 0xCD), RGB(0xCC, 0xCC, 0xCC), RGB(0x66, 0x66, 0x66),
	RGB(0xF1, 0x4C, 0x4C), RGB(0x23, 0xD1, 0x8B), RGB(0xF5, 0xF5, 0x43),
	RGB(0x3B, 0x8E, 0xEA), RGB(0xD6, 0x70, 0xD6), RGB(0x29, 0xB8, 0xDB),
	RGB(0xFF, 0xFF, 0xFF),
};
#define FG_DEF  RGB(0xD4, 0xD4, 0xD4)
#define FG_BOLD RGB(0xFF, 0xFF, 0xFF)
#define BG_DEF  RGB(0x10, 0x12, 0x14)

static void cell_colors(const Cell *c, u32 *fg, u32 *bg, bool *hasBg)
{
	int f = c->fg, b = c->bg;
	if ((c->attr & A_BOLD) && f >= 0 && f < 8) f += 8;
	u32 F = f >= 0 && f < 16 ? PAL[f] : ((c->attr & A_BOLD) ? FG_BOLD : FG_DEF);
	u32 B = b >= 0 && b < 16 ? PAL[b] : BG_DEF;
	bool hb = b >= 0 && b < 16;
	if (c->attr & A_INV) {
		u32 t = F;
		F = B;
		B = t;
		hb = true;
	}
	*fg = F;
	*bg = B;
	*hasBg = hb;
}



static C2D_Font s_mono;
static float    s_adv = 6.f, s_fontCellH = 14.f, s_baseline = 11.f;

typedef struct { C2D_Text t; uint16_t col; u32 color; float sx; } Run;
typedef struct { uint16_t col, len; u32 color; } Span;
typedef struct { uint16_t col; uint32_t ch; u32 color; } Box;


typedef struct {
	C2D_TextBuf buf;
	Run  run[T_MAXC];  int nRun;
	Span bg[T_MAXC];   int nBg;
	Span ul[T_MAXC];   int nUl;
	Box  box[T_MAXC];  int nBox;
} RowGfx;

static RowGfx      *s_gfx;
static TermRowCache s_trc;
static C2D_TextBuf  s_kbBuf;
static int          s_rebuilt, s_rebuiltPerSec;
static u64          s_statAt;

static bool is_box(uint32_t ch) { return ch >= 0x2500 && ch <= 0x259F; }

static int enc_utf8(uint32_t c, char *o)
{
	if (c < 0x80) { o[0] = (char)c; return 1; }
	if (c < 0x800) { o[0] = (char)(0xC0 | (c >> 6)); o[1] = (char)(0x80 | (c & 0x3F)); return 2; }
	if (c < 0x10000) {
		o[0] = (char)(0xE0 | (c >> 12)); o[1] = (char)(0x80 | ((c >> 6) & 0x3F)); o[2] = (char)(0x80 | (c & 0x3F));
		return 3;
	}
	o[0] = '?';
	return 1;
}

static float glyph_adv(uint32_t ch)
{
	int gi = C2D_FontGlyphIndexFromCodePoint(s_mono, ch);
	charWidthInfo_s *cw = C2D_FontGetCharWidthInfo(s_mono, gi);
	return cw ? (float)cw->charWidth : s_adv;
}


static void rebuild(RowGfx *e, const Cell *l, int n)
{
	e->nRun = e->nBg = e->nUl = e->nBox = 0;
	C2D_TextBufClear(e->buf);
	char tmp[T_MAXC * 4 + 1];
	int tl = 0, runCol = 0;
	u32 runColor = 0;
	bool open = false;
#define CLOSE_RUN() do { if (open && tl) { tmp[tl] = 0; Run *r = &e->run[e->nRun++]; \
		C2D_TextFontParse(&r->t, s_mono, e->buf, tmp); C2D_TextOptimize(&r->t); r->col = (uint16_t)runCol; \
		r->color = runColor; r->sx = 1.f; } open = false; tl = 0; } while (0)
	for (int x = 0; x < n; x++) {
		const Cell *c = &l[x];
		uint32_t ch = c->ch ? c->ch : ' ';
		u32 fg, bg;
		bool hb;
		cell_colors(c, &fg, &bg, &hb);
		if (hb) {
			if (e->nBg && e->bg[e->nBg - 1].col + e->bg[e->nBg - 1].len == x && e->bg[e->nBg - 1].color == bg) e->bg[e->nBg - 1].len++;
			else e->bg[e->nBg++] = (Span){ (uint16_t)x, 1, bg };
		}
		if ((c->attr & A_UNDER) && ch != ' ') {
			if (e->nUl && e->ul[e->nUl - 1].col + e->ul[e->nUl - 1].len == x && e->ul[e->nUl - 1].color == fg) e->ul[e->nUl - 1].len++;
			else e->ul[e->nUl++] = (Span){ (uint16_t)x, 1, fg };
		}
		if (ch == ' ') { CLOSE_RUN(); continue; }
		if (is_box(ch)) { CLOSE_RUN(); e->box[e->nBox++] = (Box){ (uint16_t)x, ch, fg }; continue; }
		float adv = glyph_adv(ch);
		if (adv != s_adv) {

			CLOSE_RUN();
			tl = enc_utf8(ch, tmp);
			open = true;
			runCol = x;
			runColor = fg;
			CLOSE_RUN();
			if (adv > s_adv && e->nRun) e->run[e->nRun - 1].sx = s_adv / adv;
			continue;
		}
		if (open && runColor != fg) CLOSE_RUN();
		if (!open) { open = true; runCol = x; runColor = fg; }
		tl += enc_utf8(ch, tmp + tl);
	}
	CLOSE_RUN();
#undef CLOSE_RUN
	s_rebuilt++;
}

static bool pool_init(void)
{
	if (s_gfx) return true;
	s_gfx = calloc(TRC_SLOTS, sizeof *s_gfx);
	if (!s_gfx) return false;
	for (int i = 0; i < TRC_SLOTS; i++) {
		s_gfx[i].buf = C2D_TextBufNew(T_MAXC + 8);
		if (!s_gfx[i].buf) {
			for (int k = 0; k < i; k++) C2D_TextBufDelete(s_gfx[k].buf);
			free(s_gfx);
			s_gfx = NULL;
			return false;
		}
	}
	return true;
}

static void pool_free(void)
{
	if (!s_gfx) return;
	for (int i = 0; i < TRC_SLOTS; i++) if (s_gfx[i].buf) C2D_TextBufDelete(s_gfx[i].buf);
	free(s_gfx);
	s_gfx = NULL;
}

static void sync_rows(void)
{
	int rebuilt[T_MAXR];
	int n = trc_sync(&s_trc, &s_t, rebuilt);
	for (int i = 0; i < n; i++) rebuild(&s_gfx[rebuilt[i]], s_trc.slot[rebuilt[i]].line, s_trc.slot[rebuilt[i]].cols);
}


static void draw_box(float x, float y, float w, uint32_t ch, u32 col)
{
	const float h = (float)TG_CELL_H;
	if (ch >= 0x2580) {
		if (ch == 0x2580) { r_rect(x, y, w, h / 2, col); return; }
		if (ch >= 0x2581 && ch <= 0x2588) { float f = (float)(ch - 0x2580) / 8.f; r_rect(x, y + h * (1 - f), w, h * f, col); return; }
		if (ch >= 0x2589 && ch <= 0x258F) { float f = (float)(0x2590 - ch) / 8.f; r_rect(x, y, w * f, h, col); return; }
		if (ch == 0x2590) { r_rect(x + w / 2, y, w / 2, h, col); return; }
		if (ch >= 0x2591 && ch <= 0x2593) { r_rect(x, y, w, h, r_alpha(col, 0.25f * (float)(ch - 0x2590))); return; }
		if (ch == 0x2594) { r_rect(x, y, w, h / 8, col); return; }
		if (ch == 0x2595) { r_rect(x + w * 7 / 8, y, w / 8, h, col); return; }
		r_rect(x, y, w, h, r_alpha(col, 0.5f));
		return;
	}
	int u = 0, d = 0, l = 0, r = 0;
	switch (ch) {
	case 0x2500: case 0x2504: case 0x2508: case 0x254C: l = r = 1; break;
	case 0x2501: case 0x2505: case 0x2509: case 0x254D: l = r = 2; break;
	case 0x2502: case 0x2506: case 0x250A: case 0x254E: u = d = 1; break;
	case 0x2503: case 0x2507: case 0x250B: case 0x254F: u = d = 2; break;
	case 0x250C: case 0x256D: d = r = 1; break;
	case 0x2510: case 0x256E: d = l = 1; break;
	case 0x2514: case 0x2570: u = r = 1; break;
	case 0x2518: case 0x256F: u = l = 1; break;
	case 0x251C: u = d = r = 1; break;
	case 0x2524: u = d = l = 1; break;
	case 0x252C: d = l = r = 1; break;
	case 0x2534: u = l = r = 1; break;
	case 0x253C: u = d = l = r = 1; break;
	case 0x250F: d = r = 2; break;
	case 0x2513: d = l = 2; break;
	case 0x2517: u = r = 2; break;
	case 0x251B: u = l = 2; break;
	case 0x2523: u = d = r = 2; break;
	case 0x252B: u = d = l = 2; break;
	case 0x2533: d = l = r = 2; break;
	case 0x253B: u = l = r = 2; break;
	case 0x254B: u = d = l = r = 2; break;
	case 0x2550: l = r = 3; break;
	case 0x2551: u = d = 3; break;
	case 0x2554: d = r = 3; break;
	case 0x2557: d = l = 3; break;
	case 0x255A: u = r = 3; break;
	case 0x255D: u = l = 3; break;
	case 0x2560: u = d = r = 3; break;
	case 0x2563: u = d = l = 3; break;
	case 0x2566: d = l = r = 3; break;
	case 0x2569: u = l = r = 3; break;
	case 0x256C: u = d = l = r = 3; break;
	case 0x2574: l = 1; break;
	case 0x2575: u = 1; break;
	case 0x2576: r = 1; break;
	case 0x2577: d = 1; break;
	default:
		if (ch < 0x2550) {                                                       u = d = l = r = 1; }
		else { u = d = l = r = 3; }
		break;
	}
	float cx = x + (float)(int)(w / 2), cy = y + 4.f;
	for (int arm = 0; arm < 4; arm++) {
		int wt = arm == 0 ? u : arm == 1 ? d : arm == 2 ? l : r;
		if (!wt) continue;
		float th = wt == 2 ? 2.f : 1.f;
		for (int k = 0; k < (wt == 3 ? 2 : 1); k++) {
			float off = wt == 3 ? (k ? 1.f : -1.f) : 0.f;
			if (arm == 0) r_rect(cx + off, y, th, cy - y + th, col);
			else if (arm == 1) r_rect(cx + off, cy, th, y + h - cy, col);
			else if (arm == 2) r_rect(x, cy + off, cx - x + th, th, col);
			else r_rect(cx, cy + off, x + w - cx, th, col);
		}
	}
}

static void draw_terminal(void)
{
	TermGeom g = geom();

	r_rect(0, 0, TOP_W, (float)TG_SCREEN_H, BG_DEF);
	if (!s_gfx || !s_mono) return;
	sync_rows();
	int rows = s_t.rows;

	for (int y = 0; y < rows; y++) {
		if (s_trc.map[y] < 0) continue;
		const RowGfx *e = &s_gfx[s_trc.map[y]];
		for (int i = 0; i < e->nBg; i++) {
			TgRect b = tg_span(&g, e->bg[i].col, e->bg[i].len, y);
			r_rect(b.x, b.y, b.w, b.h, e->bg[i].color);
		}
	}

	if (s_t.cursorOn && s_t.view == 0 && ts_state() == TS_LIVE && ((osGetTime() / 530) & 1) == 0) {
		TgRect c = tg_cell(&g, s_t.cx, s_t.cy);
		r_rect(c.x, c.y, c.w, c.h, r_alpha(COL_ACCENT, 0.85f));
	}

	TgFit fit = tg_fit(&g, s_adv, s_fontCellH, s_baseline);
	for (int y = 0; y < rows; y++) {
		if (s_trc.map[y] < 0) continue;
		const RowGfx *e = &s_gfx[s_trc.map[y]];
		TgRect row = tg_span(&g, 0, 0, y);
		for (int i = 0; i < e->nRun; i++) {
			const Run *r = &e->run[i];
			C2D_DrawText(&r->t, C2D_WithColor, g.x0 + g.cellW * r->col, row.y + fit.dy, 0.5f, fit.sx * r->sx, fit.sy, r->color);
		}
		for (int i = 0; i < e->nUl; i++) {
			TgRect u = tg_span(&g, e->ul[i].col, e->ul[i].len, y);
			r_rect(u.x, u.y + u.h - 1.f, u.w, 1.f, e->ul[i].color);
		}
		for (int i = 0; i < e->nBox; i++) {
			TgRect b = tg_cell(&g, e->box[i].col, y);
			draw_box(b.x, b.y, b.w, e->box[i].ch, e->box[i].color);
		}
	}
	if (s_grid) {
		u32 gc = r_alpha(COL_ACCENT, 0.35f);
		for (int x = 0; x <= g.cols; x++) r_rect(g.x0 + g.cellW * (float)x, 0, 1.f / 2.f, g.cellH * (float)g.rows, gc);
		for (int y = 0; y <= g.rows; y++) r_rect(g.x0, g.cellH * (float)y, g.cellW * (float)g.cols, 1.f / 2.f, gc);
	}
}



static void start_session(void)
{
	const PvProfile *p = live_profile();
	if (!p || !p->secret[0]) return;
	s_started = ts_start(p, &s_tgt, geom().cols, TG_ROWS);
}

static void open_common(const char *node, const char *title)
{
	snprintf(s_node, sizeof s_node, "%s", node ? node : "");
	snprintf(s_title, sizeof s_title, "%s", title);
	s_tgt.node = s_node;
	s_leaving = s_restart = s_started = s_help = false;
	s_helpPage = 0;
	s_ytap = (PvYTap){ false, false };
	s_menu = -1;
	pvk_kbd_reset(&s_kb);
}

void console_open_guest(const char *node, PvType type, int vmid, const char *name, int serial)
{
	char t[96];
	snprintf(t, sizeof t, "%s %d \xC2\xB7 %s", type == PV_LXC ? "CT" : "VM", vmid, name && name[0] ? name : "-");
	open_common(node, t);
	s_tgt.nodeShell = false;
	s_tgt.type = type;
	s_tgt.vmid = vmid;
	s_tgt.serial = serial < 0 ? 0 : serial;
}

void console_open_node(const char *node)
{
	char t[96];
	snprintf(t, sizeof t, "%s \xC2\xB7 %s", T("act.shell"), node ? node : "");
	open_common(node, t);
	s_tgt.nodeShell = true;
}

static void enter(void)
{
	if (!s_mono) {
		s_mono = C2D_FontLoad("romfs:/fonts/mono.bcfnt");
		if (s_mono) {
			s_adv = glyph_adv('M');
			if (s_adv < 1.f) s_adv = 6.f;
			const TGLP_s *tg = C2D_FontGetInfo(s_mono)->tglp;
			s_fontCellH = (float)tg->cellHeight;
			s_baseline = (float)tg->baselinePos;
			C2D_FontSetFilter(s_mono, GPU_LINEAR, GPU_LINEAR);
		}
	}
	if (!s_feed) s_feed = malloc(FEED_MAX);
	pool_init();
	trc_invalidate(&s_trc);
	term_init(&s_t, geom().cols, TG_ROWS);
	start_session();
}

bool console_active(void) { return ui_top() == &CONSOLE_SCREEN; }

void console_exit(void)
{
	ts_stop();
	pool_free();
	if (s_kbBuf) { C2D_TextBufDelete(s_kbBuf); s_kbBuf = NULL; }
	if (s_mono) { C2D_FontFree(s_mono); s_mono = NULL; }
	free(s_feed);
	s_feed = NULL;
}

void console_stats(char *out, size_t n)
{
	snprintf(out, n, "term %dx%d  rows rebuilt %d/s  echo %d ms  state %d", s_t.cols, s_t.rows, s_rebuiltPerSec, ts_echo_ms(),
	         (int)ts_state());
}


static void pump(void)
{
	if (!s_feed) return;
	size_t n = ts_read(s_feed, FEED_MAX);
	if (n) {
		term_feed(&s_t, (const char *)s_feed, n);
		if (s_t.view > 0) s_newBelow = true;
	}
	if (s_t.view == 0) s_newBelow = false;
	if (s_t.replyN) {
		ts_write(s_t.reply, (size_t)s_t.replyN);
		s_t.replyN = 0;
	}
	s_t.bell = false;
	u64 now = osGetTime();
	if (now - s_statAt >= 1000) { s_rebuiltPerSec = s_rebuilt; s_rebuilt = 0; s_statAt = now; }
}

static void write_bytes(const char *b, size_t n)
{
	if (n && ts_write(b, n)) s_t.view = 0;
}


static void send_key(PvKeyCode k)
{
	char b[16];
	size_t n = pvk_bytes(k, NULL, pvk_kbd_mods(&s_kb), s_t.appCursor, b);
	s_kb.oneShot = 0;
	write_bytes(b, n);
}

static void set_wide(bool w)
{
	if (s_wide == w) return;
	s_wide = w;
	term_resize(&s_t, geom().cols, TG_ROWS);
	trc_invalidate(&s_trc);
	ts_resize(geom().cols, TG_ROWS);
	audio_play(SFX_TAB);
}



#define KB_Y0   20.f
#define KB_FN_H 28.f
#define KB_H    38.f
#define KB_W    320.f

static PvLayoutId layout_id(void) { return s_layoutId >= 0 ? (PvLayoutId)s_layoutId : pvk_layout_for_lang(g_cfg.lang); }
static const PvLayout *layout(void) { return pvk_layout(layout_id()); }

static float row_y(int r) { return r == 0 ? KB_Y0 : KB_Y0 + KB_FN_H + KB_H * (float)(r - 1); }
static float row_h(int r) { return r == 0 ? KB_FN_H : KB_H; }

static int key_at(float px, float py)
{
	float ry[PK_ROWS], rh[PK_ROWS];
	for (int r = 0; r < PK_ROWS; r++) { ry[r] = row_y(r); rh[r] = row_h(r); }
	return pvk_key_at(layout(), ry, rh, KB_W, px, py);
}

static bool is_arrow(PvKeyCode c) { return c == PK_UP || c == PK_DOWN || c == PK_LEFT || c == PK_RIGHT; }

static bool is_nav(PvKeyCode c) { return c == PK_PGUP || c == PK_PGDN || c == PK_HOME || c == PK_END; }


static C2D_Text    s_kbTxt[PK_ROWS][32];
static bool        s_kbHave[PK_ROWS][32];
static const PvLayout *s_kbFor;
static int         s_kbLevel = -1;

static void kb_labels(void)
{
	const PvLayout *l = layout();
	int mods = pvk_kbd_mods(&s_kb);
	int level = (mods & PKM_ALTGR) ? 2 : (mods & PKM_SHIFT) ? 1 : 0;
	if (l == s_kbFor && level == s_kbLevel) return;
	if (!s_kbBuf) s_kbBuf = C2D_TextBufNew(1024);
	if (!s_kbBuf) return;
	C2D_TextBufClear(s_kbBuf);
	for (int r = 0; r < PK_ROWS; r++)
		for (int i = 0; i < l->nKeys[r] && i < 32; i++) {
			const PvKey *k = &l->row[r][i];

			const char *t = is_arrow(k->code) ? NULL : k->code == PK_CHAR ? pvk_key_text(k, mods) : (k->code == PK_SPACE ? "" : k->base);
			s_kbHave[r][i] = t && t[0];
			if (s_kbHave[r][i]) {
				C2D_TextFontParse(&s_kbTxt[r][i], r_font(F_BODY), s_kbBuf, t);
				C2D_TextOptimize(&s_kbTxt[r][i]);
			}
		}
	s_kbFor = l;
	s_kbLevel = level;
}


static void draw_arrow(float cx, float cy, int dir, u32 c)
{
	const float L = 6.f, H = 4.5f, T = 1.f;
	float dx = dir == 2 ? -1.f : dir == 3 ? 1.f : 0.f, dy = dir == 0 ? -1.f : dir == 1 ? 1.f : 0.f;
	float tipx = cx + dx * L, tipy = cy + dy * L;
	float bx = tipx - dx * H * 1.6f, by = tipy - dy * H * 1.6f;
	float px = -dy, py = dx;
	C2D_DrawTriangle(tipx, tipy, c, bx + px * H, by + py * H, c, bx - px * H, by - py * H, c, 0.5f);
	float sx0 = cx - dx * L, sy0 = cy - dy * L;
	if (dx != 0.f) r_rect(dx > 0 ? sx0 : bx, cy - T, (dx > 0 ? bx - sx0 : sx0 - bx), 2.f * T, c);
	else r_rect(cx - T, dy > 0 ? sy0 : by, 2.f * T, (dy > 0 ? by - sy0 : sy0 - by), c);
}


static void draw_nav(float cx, float cy, PvKeyCode k, u32 c)
{
	const float H = 4.5f;
	if (k == PK_PGUP || k == PK_PGDN) {
		float d = k == PK_PGUP ? -1.f : 1.f;
		for (int i = 0; i < 2; i++) {
			float ty = cy + d * (6.f - 6.f * (float)i);
			C2D_DrawTriangle(cx, ty, c, cx - H * 1.3f, ty - d * H * 1.4f, c, cx + H * 1.3f, ty - d * H * 1.4f, c, 0.5f);
		}
		return;
	}
	float d = k == PK_HOME ? -1.f : 1.f;
	draw_arrow(cx - d * 1.5f, cy, k == PK_HOME ? 2 : 3, c);
	r_rect(d < 0.f ? cx - 9.f : cx + 7.f, cy - 6.f, 2.f, 12.f, c);
}

static void draw_keyboard(float a)
{
	const PvLayout *l = layout();
	kb_labels();
	const float unit = KB_W / 15.f;
	for (int r = 0; r < PK_ROWS; r++) {
		float x = 0.f, y = row_y(r), h = row_h(r);
		for (int i = 0; i < l->nKeys[r]; i++) {
			const PvKey *k = &l->row[r][i];
			float w = k->w * unit;
			int id = PVK_ID(r, i), m = pvk_mod_bit(k->code);
			bool pressed = s_kb.down == id;
			bool locked = (m && (s_kb.locked & m)) || (k->code == PK_HOLD && s_kb.hold);
			bool on = locked || (m && ((s_kb.held | s_kb.phys) & m));
			bool once = m && (s_kb.oneShot & m);
			bool latched = pvk_kbd_latched(&s_kb, id);
			u32 fill = k->code == PK_CHAR || k->code == PK_SPACE ? COL_PANEL_HI : COL_PANEL;
			if (on) fill = COL_ACCENT;
			else if (once || latched) fill = COL_ACCENT_DK;
			if (pressed) fill = COL_ACCENT_HI;
			r_round(x + 1.f, y + 1.f, w - 2.f, h - 2.f, 4.f, r_alpha(fill, a));
			if (locked) r_rect(x + w / 2.f - 5.f, y + h - 5.f, 10.f, 2.f, r_alpha(COL_ON_ACCENT, a));
			if (latched) r_round_outline(x + 1.f, y + 1.f, w - 2.f, h - 2.f, 4.f, 1.f, r_alpha(COL_ACCENT_HI, a));
			bool lit = on || pressed;
			u32 tc = lit ? COL_ON_ACCENT : (k->code == PK_CHAR ? COL_TXT : COL_MUT);
			if (is_arrow(k->code)) {
				draw_arrow(x + w / 2.f, y + h / 2.f, k->code == PK_UP ? 0 : k->code == PK_DOWN ? 1 : k->code == PK_LEFT ? 2 : 3,
				           r_alpha(lit ? COL_ON_ACCENT : COL_TXT, a));
			} else if (is_nav(k->code)) {
				draw_nav(x + w / 2.f, y + h / 2.f, k->code, r_alpha(lit ? COL_ON_ACCENT : COL_TXT, a));
			} else if (s_kbHave[r][i] && s_kbFor == l) {
				bool dim = k->code == PK_CHAR && !pvk_key_text(k, pvk_kbd_mods(&s_kb));
				const float px = TS_MIN;
				float sc = r_font_scale(F_BODY, px), tw = 0.f, th = 0.f;
				C2D_TextGetDimensions(&s_kbTxt[r][i], sc, sc, &tw, &th);
				float sx = sc;
				if (tw > w - 4.f) { sx *= (w - 4.f) / tw; tw = w - 4.f; }
				C2D_DrawText(&s_kbTxt[r][i], C2D_WithColor, x + (w - tw) / 2.f, y + (h - px) / 2.f - px * 0.18f, 0.5f, sx, sc,
				             r_alpha(dim ? COL_DIM : tc, a));
			}
			x += w;
		}
	}
}



enum { MI_COLS, MI_LAYOUT, MI_GRID, MI_DISCONNECT, MI_BACK, MI_COUNT };

static bool menu_has(int i)
{
#ifdef POCKETVE_DEV
	return i >= 0 && i < MI_COUNT;
#else
	return i >= 0 && i < MI_COUNT && i != MI_GRID;
#endif
}

static void leave(void)
{
	s_leaving = true;
	s_menu = -1;
}

static void menu_change(int item, int dir)
{
	if (item == MI_COLS) set_wide(!s_wide);
	else if (item == MI_LAYOUT) {
		int id = ((int)layout_id() + (dir < 0 ? PKL_COUNT - 1 : 1)) % PKL_COUNT;
		s_layoutId = id;
		s_kbFor = NULL;
		pvk_kbd_reset(&s_kb);
		audio_play(SFX_TAB);
	} else if (item == MI_GRID) {
		s_grid = !s_grid;
		audio_play(SFX_TAB);
	}
}

static void menu_input(u32 down, u32 held)
{
	if (down & (KEY_B | KEY_START)) { s_menu = -1; audio_play(SFX_BACK); return; }
	int dir = w_repeat(down, held, KEY_DDOWN) ? 1 : w_repeat(down, held, KEY_DUP) ? -1 : 0;
	if (dir) {
		int i = s_menu;
		do i = (i + dir + MI_COUNT) % MI_COUNT; while (!menu_has(i));
		s_menu = i;
		audio_play(SFX_MOVE);
	}
	if (down & (KEY_DLEFT | KEY_DRIGHT)) menu_change(s_menu, (down & KEY_DLEFT) ? -1 : 1);
	if (down & KEY_A) {
		if (s_menu == MI_DISCONNECT) { audio_play(SFX_SELECT); leave(); }
		else if (s_menu == MI_BACK) { s_menu = -1; audio_play(SFX_BACK); }
		else menu_change(s_menu, 1);
	}
}

static void draw_menu(float a)
{
	static const char *const KEYS[MI_COUNT] = { "con.menu.cols", "con.menu.layout", "con.menu.grid", "con.menu.disconnect",
	                                            "con.menu.back" };
	int n = 0;
	for (int i = 0; i < MI_COUNT; i++) n += menu_has(i);
	const float x = 20.f, w = 360.f, ih = r_px(F_BODY, TS_MIN) + 10.f, top = 34.f;
	float h = top + ih * (float)n + 24.f, y = (240.f - h) / 2.f;
	r_round(x, y, w, h, 6.f, r_alpha(C2D_Color32(0x16, 0x18, 0x1B, 0xF2), a));
	r_rect(x, y, w, 2.f, r_alpha(COL_ACCENT, a));
	r_ui("con.menu_title", NULL, x + w / 2.f, y + 8.f, r_alpha(COL_TXT, a), AL_CENTER);
	float iy = y + top;
	char num[12], v[48];
	for (int i = 0; i < MI_COUNT; i++) {
		if (!menu_has(i)) continue;
		bool sel = i == s_menu;
		if (sel) r_round(x + 6.f, iy, w - 12.f, ih - 2.f, 4.f, r_alpha(COL_ACCENT, a));
		u32 tc = r_alpha(sel ? COL_ON_ACCENT : COL_TXT, a);
		r_ui(KEYS[i], NULL, x + 14.f, iy + 5.f, tc, AL_LEFT);
		const char *val = NULL;
		if (i == MI_COLS) { snprintf(num, sizeof num, "%d", geom().cols); val = num; }
		else if (i == MI_LAYOUT) val = layout()->name;
		else if (i == MI_GRID) val = s_grid ? "ON" : "OFF";
		if (val) {
			snprintf(v, sizeof v, "\xE2\x86\x90 %.16s \xE2\x86\x92", val);
			r_text_fit(F_BODY, v, x + w - 14.f, iy + 5.f, TS_MIN, tc, AL_RIGHT, 116.f);
		}
		iy += ih;
	}
	r_ui("con.menu.hint", NULL, x + w / 2.f, y + h - 19.f, r_alpha(COL_DIM, a), AL_CENTER);
}






#define HELP_PAGES 3
#define HELP_ROWS  6

static void help_frame(int rows, float *x, float *y, float *lh, float a)
{
	*lh = r_px(F_BODY, TS_MIN) + 6.f;
	float h = 30.f + *lh * (float)rows + 26.f;
	*x = 0.f;
	*y = (240.f - h) / 2.f;
	r_round(0.f, *y, 400.f, h, 6.f, r_alpha(C2D_Color32(0x16, 0x18, 0x1B, 0xF4), a));
	r_rect(0.f, *y, 400.f, 2.f, r_alpha(COL_ACCENT, a));
	char pg[24];
	snprintf(pg, sizeof pg, "%d/%d", s_helpPage + 1, HELP_PAGES);
	r_text_fit(F_BODY, pg, 388.f, *y + 8.f, TS_MIN, r_alpha(COL_MUT, a), AL_RIGHT, 40.f);
	r_ui("con.k.next", NULL, 200.f, *y + h - 20.f, r_alpha(COL_DIM, a), AL_CENTER);
}

static void draw_chords(float a)
{
	static const struct { const char *btn, *txt; } C[] = {
		{ "L", "Ctrl while held" }, { "R", "Shift while held" }, { "ZL", "Alt while held (New 3DS)" },
		{ "ZR", "AltGr while held (New 3DS)" }, { "Y", "Alt while held; tap = Esc" },
		{ "+", "with held buttons: L + Up = Ctrl+Up" }, { "L+R", "+ Circle Pad: scrollback, one page" },
	};
	const int n = (int)(sizeof C / sizeof C[0]);
	float x, y, lh;
	help_frame(n, &x, &y, &lh, a);
	r_text_fit(F_BODY, "Held buttons = modifiers", 12.f, y + 8.f, TS_MIN, r_alpha(COL_TXT, a), AL_LEFT, 320.f);
	float ly = y + 30.f;
	for (int i = 0; i < n; i++) {
		r_text_fit(F_BODY, C[i].btn, x + 128.f, ly, TS_MIN, r_alpha(COL_ACCENT_HI, a), AL_RIGHT, 116.f);
		r_text_fit(F_BODY, C[i].txt, x + 136.f, ly, TS_MIN, r_alpha(COL_TXT, a), AL_LEFT, 256.f);
		ly += lh;
	}
}

static void draw_help(float a)
{
	if (s_helpPage >= 2) { draw_chords(a); return; }
	static const struct { const char *btn, *key; } L[2 * HELP_ROWS] = {
		{ "+", "con.k.arrows" }, { "A", "con.k.enter" }, { "B", "con.k.bksp" }, { "X", "con.k.tab" },
		{ "Y", "con.k.esc" }, { "SELECT", "con.k.help" },
		{ "START", "con.k.menu" }, { "L+R+CPad", "con.k.page" }, { "con.b.cpad", "con.k.scroll" },
		{ "Ctrl Alt", "con.k.mods" }, { "Hold", "con.k.hold" }, { "con.b.long", "con.k.repeat" },
	};
	float x, y, lh;
	help_frame(HELP_ROWS, &x, &y, &lh, a);
	r_ui("con.help_title", NULL, 12.f, y + 8.f, r_alpha(COL_TXT, a), AL_LEFT);
	float ly = y + 30.f;
	for (int r = 0; r < HELP_ROWS; r++) {
		const int i = s_helpPage * HELP_ROWS + r;
		if (strncmp(L[i].btn, "con.", 4)) r_text_fit(F_BODY, L[i].btn, x + 128.f, ly, TS_MIN, r_alpha(COL_ACCENT_HI, a), AL_RIGHT, 116.f);
		else r_ui(L[i].btn, NULL, x + 128.f, ly, r_alpha(COL_ACCENT_HI, a), AL_RIGHT);
		r_ui(L[i].key, NULL, x + 136.f, ly, r_alpha(COL_TXT, a), AL_LEFT);
		ly += lh;
	}
}



static void touch_keyboard(u32 held, bool active)
{
	uint32_t now = (uint32_t)osGetTime();
	bool touching = (held & KEY_TOUCH) != 0;
	int key = -1;
	if (touching) {
		touchPosition tp;
		hidTouchRead(&tp);
		key = key_at(tp.px, tp.py);
	}

	int fire = pvk_kbd_touch(&s_kb, layout(), active ? key : -1, touching && active, now);
	if (fire < 0) return;
	char b[16];
	const PvKey *k = pvk_key_by_id(layout(), fire);
	size_t n = pvk_kbd_press(&s_kb, layout(), fire, s_t.appCursor, now, b);
	if (k && (pvk_mod_bit(k->code) || k->code == PK_HOLD)) audio_play(SFX_MOVE);
	write_bytes(b, n);
}

static void input(u32 down, u32 held, float now)
{
	(void)now;
	pump();
	TsState st = ts_state();
	bool overlay = s_help || s_menu >= 0;

	bool lr = pvk_scroll_chord((held & KEY_L) != 0, (held & KEY_R) != 0);
	int phys = pvk_phys_mods((held & KEY_L) != 0, (held & KEY_R) != 0, (held & KEY_ZL) != 0, (held & KEY_ZR) != 0, (held & KEY_Y) != 0);
	pvk_kbd_set_phys(&s_kb, (overlay || s_leaving || s_restart || st != TS_LIVE) ? 0 : phys);


	const u32 others = KEY_TOUCH | KEY_A | KEY_B | KEY_X | KEY_L | KEY_R | KEY_ZL | KEY_ZR | KEY_DUP | KEY_DDOWN |
	                   KEY_DLEFT | KEY_DRIGHT | KEY_START | KEY_SELECT | KEY_CPAD_UP | KEY_CPAD_DOWN | KEY_CPAD_LEFT |
	                   KEY_CPAD_RIGHT | KEY_CSTICK_UP | KEY_CSTICK_DOWN | KEY_CSTICK_LEFT | KEY_CSTICK_RIGHT;
	bool yTap = pvk_ytap_frame(&s_ytap, (held & KEY_Y) != 0, overlay || s_leaving || s_restart || (held & others) != 0);
	touch_keyboard(held, st == TS_LIVE && !overlay && !s_leaving && !s_restart);

	if (s_leaving || s_restart) {
		if (!ts_stop_async()) return;
		if (s_leaving) { s_leaving = false; audio_play(SFX_BACK); ui_pop(); return; }
		s_restart = false;
		term_feed(&s_t, "\r\n", 2);
		start_session();
		return;
	}
	if (s_help) {
		if ((down & KEY_SELECT) && s_helpPage < HELP_PAGES - 1) { s_helpPage++; audio_play(SFX_TAB); return; }
		if (down & (KEY_SELECT | KEY_B | KEY_A | KEY_START | KEY_X | KEY_Y)) { s_help = false; s_helpPage = 0; audio_play(SFX_BACK); }
		return;
	}
	if (s_menu >= 0) { menu_input(down, held); return; }
	if (down & KEY_SELECT) { s_help = true; s_helpPage = 0; audio_play(SFX_TAB); return; }
	if (down & KEY_START) { s_menu = MI_COLS; audio_play(SFX_SELECT); return; }
	if (st == TS_ENDED || !s_started) {
		if ((down & KEY_A) && s_started) { s_restart = true; audio_play(SFX_SELECT); return; }
		if (down & KEY_B) { leave(); return; }
	}



	int histMax = s_t.altOn ? 0 : s_t.histN;
	int step = lr ? s_t.rows : 1;
	if (w_repeat(down, held, KEY_CPAD_UP) || w_repeat(down, held, KEY_CSTICK_UP)) s_t.view += step;
	if (w_repeat(down, held, KEY_CPAD_DOWN) || w_repeat(down, held, KEY_CSTICK_DOWN)) s_t.view = s_t.view > step ? s_t.view - step : 0;
	if (s_t.view > histMax) s_t.view = histMax;

	if (st != TS_LIVE) return;
	if (w_repeat(down, held, KEY_DUP)) send_key(PK_UP);
	if (w_repeat(down, held, KEY_DDOWN)) send_key(PK_DOWN);
	if (w_repeat(down, held, KEY_DLEFT)) send_key(PK_LEFT);
	if (w_repeat(down, held, KEY_DRIGHT)) send_key(PK_RIGHT);
	if (down & KEY_A) send_key(PK_ENTER);
	if (w_repeat(down, held, KEY_B)) send_key(PK_BKSP);
	if (down & KEY_X) send_key(PK_TAB);
	if (yTap) {
		char b[16];
		write_bytes(b, pvk_bytes(PK_ESC, NULL, 0, s_t.appCursor, b));
	}
}



static const char *end_text(char *buf, size_t n)
{
	int code = 0;
	char det[96];
	TsEnd e = ts_end(&code, det, sizeof det);
	switch (e) {
	case TSE_PERM:    return T("con.perm");
	case TSE_PIN:     return T("con.pin");
	case TSE_TICKET:  return T("con.ticket_fail");
	case TSE_LOGIN:   return T("con.login_fail");
	case TSE_NOMEM:   return T("con.nomem");
	case TSE_CONNECT: snprintf(buf, n, "%s (%s)", T("con.connect_fail"), det); return buf;
	case TSE_CLOSED:
		if (det[0]) snprintf(buf, n, T("con.code_why"), code, det);
		else snprintf(buf, n, T("con.code"), code);
		return buf;
	default:          return T("con.lost");
	}
}

static void banner(const char *title, const char *line, u32 col, float a)
{
	r_rect(30.f, 76.f, 340.f, 112.f, r_alpha(C2D_Color32(0x16, 0x18, 0x1B, 0xF0), a));
	r_rect(30.f, 76.f, 340.f, 2.f, r_alpha(col, a));
	r_text_fit(F_BODY, title, 200.f, 86.f, TS_BODY, r_alpha(COL_TXT, a), AL_CENTER, 320.f);
	if (line) r_text_box(F_BODY, line, 200.f, 108.f, TS_MIN, r_alpha(COL_MUT, a), AL_CENTER, 320.f, 3);
}

static void draw_top(float now, float a)
{
	(void)now;
	if (a <= 0.f) return;
	draw_terminal();
	TsState st = ts_state();
	char b[160];
	if (!s_started) banner(T("con.connect_fail"), T("con.no_secret"), COL_DOWN, a);
	else if (s_leaving) banner(T("con.closing"), NULL, COL_ACCENT, a);
	else if (st == TS_ENDED) {
		banner(T("con.ended"), end_text(b, sizeof b), COL_DOWN, a);
		r_ui("con.ended_hint", NULL, 200.f, 166.f, r_alpha(COL_DIM, a), AL_CENTER);
	} else if (st != TS_LIVE) {
		const char *k = st == TS_TICKET ? "con.ticket" : st == TS_LOGIN ? "con.login" : "con.connecting";
		banner(T(k), s_title, COL_ACCENT, a);
	}
	if (s_t.view > 0) {
		snprintf(b, sizeof b, T("con.scroll"), s_t.view);
		r_round(TOP_W - 146.f, 2.f, 142.f, 22.f, 4.f, r_alpha(COL_ACCENT_DK, 0.9f * a));
		r_ui_str("con.scroll", NULL, b, TOP_W - 75.f, 6.f, r_alpha(COL_ON_ACCENT, a), AL_CENTER);
		if (s_newBelow) {
			r_round(TOP_W - 146.f, 216.f, 142.f, 22.f, 4.f, r_alpha(COL_ACCENT, 0.9f * a));
			r_ui("con.new_output", NULL, TOP_W - 75.f, 220.f, r_alpha(COL_ON_ACCENT, a), AL_CENTER);
		}
	}
	if ((s_menu >= 0 && !s_leaving) || s_help) r_rect(0.f, 0.f, 400.f, 240.f, r_alpha(C2D_Color32(0, 0, 0, 0xA0), a));
	if (s_menu >= 0 && !s_leaving) draw_menu(a);
	else if (s_help) draw_help(a);
}

static void draw_bottom(float now, float a)
{
	(void)now;
	r_rect(0, 0, 320, 240, r_alpha(COL_BG2, a));

	TsState st = ts_state();
	u32 dot = st == TS_LIVE ? COL_OK : st == TS_ENDED ? COL_DOWN : COL_WARN;
	r_circle(8.f, 9.f, 3.5f, r_alpha(dot, a));
	char sz[24];
	snprintf(sz, sizeof sz, "%dx%d", s_t.cols, s_t.rows);
	float sw = r_text_fit(F_BODY, sz, 316.f, 4.f, TS_MIN, r_alpha(COL_MUT, a), AL_RIGHT, 50.f);
	const char *title = s_t.title[0] ? s_t.title : s_title;
	r_text_data(F_BODY, title, 16.f, 4.f, TS_MIN, r_alpha(COL_TXT, a), AL_LEFT, 300.f - sw - 16.f, true);
	draw_keyboard(a);
}


const Screen CONSOLE_SCREEN = { enter, input, draw_bottom, draw_top, NULL, 0 };
