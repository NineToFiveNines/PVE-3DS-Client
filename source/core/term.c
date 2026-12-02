// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z

#include "term.h"
#include <string.h>
#include <stdio.h>

static Cell blank(const Term *t) { Cell c = { ' ', -1, t ? t->bg : -1, 0 }; return c; }
static uint8_t *rmap(Term *t) { return t->altOn ? t->amap : t->smap; }
static Cell *row(Term *t, int y) { return t->altOn ? t->alt[t->amap[y]] : t->scr[t->smap[y]]; }

static void clear_rect(Term *t, int y0, int x0, int y1, int x1)
{
	Cell b = blank(t);
	for (int y = y0; y <= y1; y++)
		for (int x = x0; x <= x1 && x < t->cols; x++)
			if (y >= 0 && y < t->rows && x >= 0) row(t, y)[x] = b;
}

void term_init(Term *t, int cols, int rows)
{
	memset(t, 0, sizeof *t);
	if (cols < 1) cols = 1;
	if (rows < 1) rows = 1;
	t->cols = cols > T_MAXC ? T_MAXC : cols;
	t->rows = rows > T_MAXR ? T_MAXR : rows;
	t->fg = t->bg = -1;
	t->cursorOn = true;
	t->autowrap = true;
	t->top = 0;
	t->bot = t->rows - 1;
	for (int y = 0; y < T_MAXR; y++) t->smap[y] = t->amap[y] = (uint8_t)y;
	clear_rect(t, 0, 0, t->rows - 1, t->cols - 1);
	t->altOn = true;
	clear_rect(t, 0, 0, t->rows - 1, t->cols - 1);
	t->altOn = false;
}

void term_reset(Term *t)
{
	int c = t->cols, r = t->rows;
	uint32_t g = t->gen;
	term_init(t, c, r);
	t->gen = g + 1;
}

void term_clear_history(Term *t) { t->histN = 0; t->histHead = 0; t->view = 0; t->gen++; }

void term_resize(Term *t, int cols, int rows)
{
	if (cols > T_MAXC) cols = T_MAXC;
	if (rows > T_MAXR) rows = T_MAXR;
	if (cols < 1) cols = 1;
	if (rows < 1) rows = 1;
	if (cols == t->cols && rows == t->rows) return;
	int oc = t->cols;
	t->cols = cols;
	t->rows = rows;
	if (cols > oc)
		for (int y = 0; y < T_MAXR; y++)
			for (int x = oc; x < cols; x++) { t->scr[y][x] = blank(t); t->alt[y][x] = blank(t); }
	t->top = 0;
	t->bot = rows - 1;
	if (t->cx >= cols) t->cx = cols - 1;
	if (t->cy >= rows) t->cy = rows - 1;
	t->wrapNext = false;
	t->gen++;
}

static void push_hist(Term *t, const Cell *line)
{
	if (t->altOn) return;
	int i = (t->histHead + t->histN) % T_HIST;
	if (t->histN == T_HIST) { t->histHead = (t->histHead + 1) % T_HIST; i = (t->histHead + t->histN - 1) % T_HIST; }
	else t->histN++;
	memcpy(t->hist[i], line, sizeof(Cell) * T_MAXC);

	if (t->view > 0 && t->view < t->histN) t->view++;
}


static void rotate_up(Term *t, bool hist)
{
	uint8_t *m = rmap(t);
	if (hist && t->top == 0) push_hist(t, row(t, 0));
	uint8_t f = m[t->top];
	memmove(m + t->top, m + t->top + 1, (size_t)(t->bot - t->top));
	m[t->bot] = f;
	clear_rect(t, t->bot, 0, t->bot, t->cols - 1);
}

static void scroll_up(Term *t, int n) { for (int k = 0; k < n; k++) rotate_up(t, true); }

static void scroll_down(Term *t, int n)
{
	uint8_t *m = rmap(t);
	for (int k = 0; k < n; k++) {
		uint8_t f = m[t->bot];
		memmove(m + t->top + 1, m + t->top, (size_t)(t->bot - t->top));
		m[t->top] = f;
		clear_rect(t, t->top, 0, t->top, t->cols - 1);
	}
}

static void newline(Term *t) { if (t->cy == t->bot) scroll_up(t, 1); else if (t->cy < t->rows - 1) t->cy++; }


static uint32_t line_draw(uint32_t c)
{
	switch (c) {
	case 'j': return 0x2518; case 'k': return 0x2510; case 'l': return 0x250C; case 'm': return 0x2514; case 'n': return 0x253C;
	case 'q': return 0x2500; case 't': return 0x251C; case 'u': return 0x2524; case 'v': return 0x2534; case 'w': return 0x252C;
	case 'x': return 0x2502; case 'a': return 0x2592; case '`': return 0x25C6; case 'f': return 0xB0; case 'g': return 0xB1;
	case '~': return 0xB7;
	default: return c;
	}
}

static void put(Term *t, uint32_t c)
{
	if (t->lineDraw && c < 128) c = line_draw(c);
	if (t->wrapNext && t->autowrap) { t->cx = 0; newline(t); t->wrapNext = false; }
	Cell *cell = &row(t, t->cy)[t->cx];
	cell->ch = c;
	cell->fg = t->fg;
	cell->bg = t->bg;
	cell->attr = t->attr;
	if (t->cx < t->cols - 1) t->cx++; else t->wrapNext = true;
}

static int P(const Term *t, int i, int d) { return i < t->np && t->par[i] > 0 ? t->par[i] : d; }

static void reply(Term *t, const char *s)
{
	size_t n = strlen(s);
	if (t->replyN + n < sizeof t->reply) { memcpy(t->reply + t->replyN, s, n); t->replyN += (int)n; }
}


static int8_t c256(int v)
{
	if (v < 16) return (int8_t)v;
	if (v >= 232) return v < 244 ? 8 : 7;
	v -= 16;
	int r = v / 36, g = (v / 6) % 6, b = v % 6;
	int bright = (r > 3 || g > 3 || b > 3) ? 8 : 0;
	return (int8_t)(((r > 1) ? 1 : 0) | ((g > 1) ? 2 : 0) | ((b > 1) ? 4 : 0) | bright);
}

static void sgr(Term *t)
{
	if (!t->np) { t->fg = t->bg = -1; t->attr = 0; return; }
	for (int i = 0; i < t->np; i++) {
		int p = t->par[i];
		if (p == 0) { t->fg = t->bg = -1; t->attr = 0; }
		else if (p == 1) t->attr |= A_BOLD;
		else if (p == 4) t->attr |= A_UNDER;
		else if (p == 7) t->attr |= A_INV;
		else if (p == 22) t->attr &= ~A_BOLD;
		else if (p == 24) t->attr &= ~A_UNDER;
		else if (p == 27) t->attr &= ~A_INV;
		else if (p >= 30 && p <= 37) t->fg = (int8_t)(p - 30);
		else if (p == 39) t->fg = -1;
		else if (p >= 40 && p <= 47) t->bg = (int8_t)(p - 40);
		else if (p == 49) t->bg = -1;
		else if (p >= 90 && p <= 97) t->fg = (int8_t)(p - 90 + 8);
		else if (p >= 100 && p <= 107) t->bg = (int8_t)(p - 100 + 8);
		else if ((p == 38 || p == 48) && i + 2 < t->np && t->par[i + 1] == 5) {
			int8_t c = c256(t->par[i + 2]);
			if (p == 38) t->fg = c; else t->bg = c;
			i += 2;
		} else if ((p == 38 || p == 48) && i + 4 < t->np && t->par[i + 1] == 2) {
			int r = t->par[i + 2], g = t->par[i + 3], b = t->par[i + 4];
			int8_t c = (int8_t)(((r > 127) ? 1 : 0) | ((g > 127) ? 2 : 0) | ((b > 127) ? 4 : 0) | ((r + g + b > 500) ? 8 : 0));
			if (p == 38) t->fg = c; else t->bg = c;
			i += 4;
		}
	}
}

static void csi(Term *t, char f)
{
	int n = P(t, 0, 1);

	if ((f == 'L' || f == 'M' || f == 'S' || f == 'T') && n > t->rows) n = t->rows;
	if ((f == 'P' || f == '@' || f == 'X') && n > t->cols) n = t->cols;
	switch (f) {
	case 'A': t->cy -= n; if (t->cy < 0) t->cy = 0; break;
	case 'B': case 'e': t->cy += n; if (t->cy >= t->rows) t->cy = t->rows - 1; break;
	case 'C': case 'a': t->cx += n; if (t->cx >= t->cols) t->cx = t->cols - 1; break;
	case 'D': t->cx -= n; if (t->cx < 0) t->cx = 0; break;
	case 'E': t->cy += n; t->cx = 0; if (t->cy >= t->rows) t->cy = t->rows - 1; break;
	case 'F': t->cy -= n; t->cx = 0; if (t->cy < 0) t->cy = 0; break;
	case 'G': case '`': t->cx = n - 1; break;
	case 'd': t->cy = n - 1; break;
	case 'H': case 'f': t->cy = P(t, 0, 1) - 1; t->cx = P(t, 1, 1) - 1; break;
	case 'J': {
		int m = t->np ? t->par[0] : 0;
		if (m == 0) { clear_rect(t, t->cy, t->cx, t->cy, t->cols - 1); clear_rect(t, t->cy + 1, 0, t->rows - 1, t->cols - 1); }
		else if (m == 1) { clear_rect(t, 0, 0, t->cy - 1, t->cols - 1); clear_rect(t, t->cy, 0, t->cy, t->cx); }
		else clear_rect(t, 0, 0, t->rows - 1, t->cols - 1);
		break;
	}
	case 'K': {
		int m = t->np ? t->par[0] : 0;
		if (m == 0) clear_rect(t, t->cy, t->cx, t->cy, t->cols - 1);
		else if (m == 1) clear_rect(t, t->cy, 0, t->cy, t->cx);
		else clear_rect(t, t->cy, 0, t->cy, t->cols - 1);
		break;
	}
	case 'L':
		if (t->cy >= t->top && t->cy <= t->bot) { int s = t->top; t->top = t->cy; scroll_down(t, n); t->top = s; }
		break;
	case 'M':
		if (t->cy >= t->top && t->cy <= t->bot) {
			int s = t->top;
			t->top = t->cy;
			for (int k = 0; k < n; k++) rotate_up(t, false);
			t->top = s;
		}
		break;
	case 'P': { Cell *l = row(t, t->cy); for (int x = t->cx; x < t->cols; x++) l[x] = x + n < t->cols ? l[x + n] : blank(t); break; }
	case '@': { Cell *l = row(t, t->cy); for (int x = t->cols - 1; x >= t->cx; x--) l[x] = x - n >= t->cx ? l[x - n] : blank(t); break; }
	case 'X': clear_rect(t, t->cy, t->cx, t->cy, t->cx + n - 1); break;
	case 'S': scroll_up(t, n); break;
	case 'T': scroll_down(t, n); break;
	case 'm': if (!t->priv) sgr(t); break;
	case 'r':
		t->top = P(t, 0, 1) - 1;
		t->bot = P(t, 1, t->rows) - 1;
		if (t->top < 0 || t->bot >= t->rows || t->top >= t->bot) { t->top = 0; t->bot = t->rows - 1; }
		t->cx = 0;
		t->cy = 0;
		break;
	case 's': t->scx = t->cx; t->scy = t->cy; break;
	case 'u': t->cx = t->scx; t->cy = t->scy; break;
	case 'n':
		if (P(t, 0, 0) == 6) { char b[32]; snprintf(b, sizeof b, "\x1b[%d;%dR", t->cy + 1, t->cx + 1); reply(t, b); }
		else if (P(t, 0, 0) == 5) reply(t, "\x1b[0n");
		break;
	case 'c': if (!t->priv) reply(t, "\x1b[?62;22c"); break;
	case 'h': case 'l': {
		bool on = f == 'h';
		for (int i = 0; i < t->np; i++) {
			int p = t->par[i];
			if (!t->priv) continue;
			if (p == 1) t->appCursor = on;
			else if (p == 7) t->autowrap = on;
			else if (p == 25) t->cursorOn = on;
			else if (p == 47 || p == 1047 || p == 1049) {
				if (on && !t->altOn) {
					if (p == 1049) { t->scx = t->cx; t->scy = t->cy; }
					t->altOn = true;
					clear_rect(t, 0, 0, t->rows - 1, t->cols - 1);
				} else if (!on && t->altOn) {
					t->altOn = false;
					if (p == 1049) { t->cx = t->scx; t->cy = t->scy; }
				}
			}
		}
		break;
	}
	default: break;
	}
	if (t->cx < 0) t->cx = 0;
	if (t->cx >= t->cols) t->cx = t->cols - 1;
	if (t->cy < 0) t->cy = 0;
	if (t->cy >= t->rows) t->cy = t->rows - 1;
	t->wrapNext = false;
}

enum { S_GROUND, S_ESC, S_CSI, S_OSC, S_OSCESC, S_CHARSET, S_SKIP1 };


static void osc_end(Term *t)
{
	t->osc[t->oscN] = 0;
	if ((t->osc[0] == '0' || t->osc[0] == '2') && t->osc[1] == ';') snprintf(t->title, sizeof t->title, "%s", t->osc + 2);
	t->oscN = 0;
}

void term_feed(Term *t, const char *data, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		unsigned char c = (unsigned char)data[i];
		switch (t->st) {
		case S_GROUND:
			if (t->utfLeft) {
				if ((c & 0xC0) == 0x80) { t->utf = (t->utf << 6) | (c & 0x3F); if (!--t->utfLeft) put(t, t->utf); continue; }
				t->utfLeft = 0;
			}
			if (c == 0x1B) { t->st = S_ESC; continue; }
			if (c == '\r') { t->cx = 0; t->wrapNext = false; }
			else if (c == '\n' || c == 0x0B || c == 0x0C) { newline(t); t->wrapNext = false; }
			else if (c == '\b') { if (t->cx > 0) t->cx--; t->wrapNext = false; }
			else if (c == '\t') { t->cx = (t->cx / 8 + 1) * 8; if (t->cx >= t->cols) t->cx = t->cols - 1; }
			else if (c == 0x07) t->bell = true;
			else if (c == 0x0E) t->lineDraw = true;
			else if (c == 0x0F) t->lineDraw = false;
			else if (c >= 0xC0 && c < 0xE0) { t->utf = c & 0x1F; t->utfLeft = 1; }
			else if (c >= 0xE0 && c < 0xF0) { t->utf = c & 0x0F; t->utfLeft = 2; }
			else if (c >= 0xF0 && c < 0xF8) { t->utf = c & 0x07; t->utfLeft = 3; }
			else if (c >= 0x20 && c != 0x7F && c < 0x80) put(t, c);
			break;
		case S_ESC:
			t->st = S_GROUND;
			if (c == '[') { t->st = S_CSI; t->np = 0; t->priv = false; t->inter = 0; memset(t->par, 0, sizeof t->par); }
			else if (c == ']') { t->st = S_OSC; t->oscN = 0; }
			else if (c == '(' || c == ')') { t->inter = (char)c; t->st = S_CHARSET; }
			else if (c == '#' || c == '%' || c == '*' || c == '+') t->st = S_SKIP1;
			else if (c == '7') { t->scx = t->cx; t->scy = t->cy; }
			else if (c == '8') {
				t->cx = t->scx < t->cols ? t->scx : t->cols - 1;
				t->cy = t->scy < t->rows ? t->scy : t->rows - 1;
				t->wrapNext = false;
			}
			else if (c == 'D') newline(t);
			else if (c == 'E') { t->cx = 0; newline(t); }
			else if (c == 'M') { if (t->cy == t->top) scroll_down(t, 1); else if (t->cy > 0) t->cy--; }
			else if (c == 'c') term_reset(t);
			break;
		case S_CHARSET: if (t->inter == '(') t->lineDraw = c == '0'; t->st = S_GROUND; break;
		case S_SKIP1: t->st = S_GROUND; break;
		case S_CSI:
			if (c == '?' || c == '>' || c == '=') t->priv = true;
			else if (c >= '0' && c <= '9') {
				if (!t->np) t->np = 1;
				if (t->par[t->np - 1] < 100000) t->par[t->np - 1] = t->par[t->np - 1] * 10 + (c - '0');
			}
			else if (c == ';' || c == ':') { if (!t->np) t->np = 1; if (t->np < 16) t->np++; }
			else if (c >= 0x40 && c <= 0x7E) { csi(t, (char)c); t->st = S_GROUND; }
			else if (c == 0x1B) t->st = S_ESC;
			break;
		case S_OSC:
			if (c == 0x07) { osc_end(t); t->st = S_GROUND; }
			else if (c == 0x1B) t->st = S_OSCESC;
			else if (c >= 0x20 && t->oscN + 1 < (int)sizeof t->osc) t->osc[t->oscN++] = (char)c;
			break;
		case S_OSCESC: osc_end(t); t->st = S_GROUND; break;
		}
	}
	t->gen++;
}

const Cell *term_line(const Term *t, int y)
{
	int back = t->view;
	if (back > 0 && !t->altOn) {
		int hy = t->histN - back + y;
		if (hy < 0) return NULL;
		if (hy < t->histN) return t->hist[(t->histHead + hy) % T_HIST];
		y = hy - t->histN;
	}
	return y >= 0 && y < t->rows ? (t->altOn ? t->alt[t->amap[y]] : t->scr[t->smap[y]]) : NULL;
}

int term_line_text(const Term *t, int y, char *out, size_t n)
{
	const Cell *l = term_line(t, y);
	size_t o = 0;
	if (!n) return 0;
	if (!l) { out[0] = 0; return 0; }
	int last = t->cols - 1;
	while (last >= 0 && (l[last].ch == ' ' || !l[last].ch)) last--;
	for (int x = 0; x <= last && o + 5 < n; x++) {
		uint32_t c = l[x].ch ? l[x].ch : ' ';
		if (c < 0x80) out[o++] = (char)c;
		else if (c < 0x800) { out[o++] = (char)(0xC0 | (c >> 6)); out[o++] = (char)(0x80 | (c & 0x3F)); }
		else if (c < 0x10000) { out[o++] = (char)(0xE0 | (c >> 12)); out[o++] = (char)(0x80 | ((c >> 6) & 0x3F)); out[o++] = (char)(0x80 | (c & 0x3F)); }
		else {
			out[o++] = (char)(0xF0 | (c >> 18)); out[o++] = (char)(0x80 | ((c >> 12) & 0x3F));
			out[o++] = (char)(0x80 | ((c >> 6) & 0x3F)); out[o++] = (char)(0x80 | (c & 0x3F));
		}
	}
	out[o] = 0;
	return (int)o;
}



TermGeom tg_geom(bool wide)
{
	TermGeom g;
	g.cols = wide ? TG_COLS_WIDE : TG_COLS_STD;
	g.rows = TG_ROWS;
	g.cellW = wide ? 5.f : (float)TG_CELL_W;
	g.cellH = (float)TG_CELL_H;
	g.x0 = (float)(int)(((float)TG_SCREEN_W - g.cellW * (float)g.cols) / 2.f);
	g.y0 = 0.f;
	return g;
}

TgRect tg_span(const TermGeom *g, int col, int len, int row)
{
	TgRect r = { g->x0 + g->cellW * (float)col, g->y0 + g->cellH * (float)row, g->cellW * (float)len, g->cellH };
	return r;
}

TgRect tg_cell(const TermGeom *g, int col, int row) { return tg_span(g, col, 1, row); }

TgFit tg_fit(const TermGeom *g, float adv, float fontCellH, float baseline)
{
	TgFit f = { 1.f, 1.f, 0.f };
	if (adv <= 0.f || fontCellH <= 0.f) return f;
	float kx = g->cellW / adv;
	float ky = (float)TG_CELL_W / adv;
	float c2d = fontCellH / TG_C2D_CELL;
	f.sx = kx * c2d;
	f.sy = ky * c2d;
	f.dy = (float)TG_BASELINE - baseline * ky;
	return f;
}



static bool cell_eq(const Cell *a, const Cell *b)
{
	return a->ch == b->ch && a->fg == b->fg && a->bg == b->bg && a->attr == b->attr;
}

static uint32_t line_hash(const Cell *l, int n)
{
	uint32_t h = 2166136261u;
	for (int x = 0; x < n; x++) {
		h = (h ^ l[x].ch) * 16777619u;
		h = (h ^ (uint32_t)(uint8_t)l[x].fg ^ ((uint32_t)(uint8_t)l[x].bg << 8) ^ ((uint32_t)l[x].attr << 16)) * 16777619u;
	}
	return h;
}

static bool slot_matches(const TrcSlot *e, const Cell *l, int n, uint32_t h)
{
	if (!e->valid || e->claimed || e->cols != n || e->hash != h) return false;
	for (int x = 0; x < n; x++) if (!cell_eq(&e->line[x], &l[x])) return false;
	return true;
}

void trc_invalidate(TermRowCache *c)
{
	for (int i = 0; i < TRC_SLOTS; i++) c->slot[i].valid = c->slot[i].claimed = false;
	for (int y = 0; y < T_MAXR; y++) c->map[y] = -1;
}

int trc_sync(TermRowCache *c, const Term *t, int rebuilt[T_MAXR])
{
	static Cell empty[T_MAXC];
	if (!empty[0].ch)
		for (int x = 0; x < T_MAXC; x++) empty[x] = (Cell){ ' ', -1, -1, 0 };
	int n = t->cols, rows = t->rows, nb = 0;
	const Cell *line[T_MAXR];
	uint32_t h[T_MAXR];
	for (int i = 0; i < TRC_SLOTS; i++) c->slot[i].claimed = false;
	for (int y = 0; y < rows; y++) {
		line[y] = term_line(t, y);
		if (!line[y]) line[y] = empty;
		h[y] = line_hash(line[y], n);
		int m = c->map[y];
		if (m >= 0 && slot_matches(&c->slot[m], line[y], n, h[y])) { c->slot[m].claimed = true; continue; }
		c->map[y] = -1;
		for (int i = 0; i < TRC_SLOTS; i++)
			if (slot_matches(&c->slot[i], line[y], n, h[y])) { c->slot[i].claimed = true; c->map[y] = i; break; }
	}
	for (int y = rows; y < T_MAXR; y++) c->map[y] = -1;
	for (int y = 0; y < rows; y++) {
		if (c->map[y] >= 0) continue;
		int pick = -1;
		for (int i = 0; i < TRC_SLOTS && pick < 0; i++) if (!c->slot[i].claimed && !c->slot[i].valid) pick = i;
		for (int i = 0; i < TRC_SLOTS && pick < 0; i++) if (!c->slot[i].claimed) pick = i;
		if (pick < 0) continue;
		TrcSlot *e = &c->slot[pick];
		memcpy(e->line, line[y], sizeof(Cell) * (size_t)n);
		e->cols = n;
		e->hash = h[y];
		e->valid = e->claimed = true;
		c->map[y] = pick;
		rebuilt[nb++] = pick;
	}
	return nb;
}
