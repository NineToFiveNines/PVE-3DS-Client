// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z





#ifndef PV_TERM_H
#define PV_TERM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define T_MAXC 80
#define T_MAXR 32
#define T_HIST 500


typedef struct { uint32_t ch; int8_t fg, bg; uint8_t attr; } Cell;
enum { A_BOLD = 1, A_UNDER = 2, A_INV = 4 };

typedef struct {
	int cols, rows;
	Cell scr[T_MAXR][T_MAXC], alt[T_MAXR][T_MAXC];
	uint8_t smap[T_MAXR], amap[T_MAXR];
	Cell hist[T_HIST][T_MAXC]; int histN, histHead;
	int cx, cy, scx, scy, top, bot;
	bool altOn, cursorOn, appCursor, wrapNext, lineDraw, autowrap;
	int8_t fg, bg; uint8_t attr;

	int st; int par[16], np; bool priv; char inter; uint32_t utf; int utfLeft;
	char title[96];
	char osc[96]; int oscN;
	char reply[64]; int replyN;
	uint32_t gen;
	int view;

	bool bell;
} Term;

void term_init(Term *t, int cols, int rows);
void term_resize(Term *t, int cols, int rows);
void term_feed(Term *t, const char *data, size_t n);
void term_reset(Term *t);
void term_clear_history(Term *t);

const Cell *term_line(const Term *t, int y);

int  term_line_text(const Term *t, int y, char *out, size_t n);





#define TG_SCREEN_W  400
#define TG_SCREEN_H  240
#define TG_ROWS      24
#define TG_CELL_H    10
#define TG_CELL_W    6
#define TG_BASELINE  8
#define TG_COLS_STD  66
#define TG_COLS_WIDE 80


#define TG_C2D_CELL 30.f

typedef struct { float x, y, w, h; } TgRect;
typedef struct { int cols, rows; float cellW, cellH, x0, y0; } TermGeom;
typedef struct { float sx, sy, dy; } TgFit;

TermGeom tg_geom(bool wide);
TgRect   tg_cell(const TermGeom *g, int col, int row);
TgRect   tg_span(const TermGeom *g, int col, int len, int row);


TgFit    tg_fit(const TermGeom *g, float adv, float fontCellH, float baseline);



#define TRC_SLOTS (T_MAXR + 8)
typedef struct {
	Cell line[T_MAXC];
	int  cols;
	uint32_t hash;
	bool valid, claimed;
} TrcSlot;
typedef struct {
	TrcSlot slot[TRC_SLOTS];
	int map[T_MAXR];
} TermRowCache;


void trc_invalidate(TermRowCache *c);


int  trc_sync(TermRowCache *c, const Term *t, int rebuilt[T_MAXR]);

#endif
