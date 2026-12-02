// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#ifndef PV_KEYMAP_H
#define PV_KEYMAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
	PK_CHAR = 0,
	PK_ENTER, PK_BKSP, PK_TAB, PK_ESC, PK_SPACE,
	PK_UP, PK_DOWN, PK_RIGHT, PK_LEFT, PK_HOME, PK_END, PK_PGUP, PK_PGDN, PK_INS, PK_DEL,
	PK_F1, PK_F2, PK_F3, PK_F4, PK_F5, PK_F6, PK_F7, PK_F8, PK_F9, PK_F10, PK_F11, PK_F12,
	PK_SHIFT, PK_CTRL, PK_ALT, PK_ALTGR,
	PK_HOLD,
	PK_COUNT
} PvKeyCode;

enum { PKM_SHIFT = 1, PKM_CTRL = 2, PKM_ALT = 4, PKM_ALTGR = 8 };




size_t pvk_bytes(PvKeyCode k, const char *text, int mods, bool appCursor, char out[16]);



typedef struct {
	PvKeyCode   code;
	const char *base, *shift, *alt;
	float       w;
} PvKey;

typedef enum { PKL_QWERTY, PKL_AZERTY, PKL_QWERTZ, PKL_COUNT } PvLayoutId;

#define PK_ROWS 6
typedef struct {
	const char *name;
	int         nKeys[PK_ROWS];
	const PvKey *row[PK_ROWS];
} PvLayout;


PvLayoutId      pvk_layout_for_lang(const char *lang);
const PvLayout *pvk_layout(PvLayoutId id);


const char     *pvk_key_text(const PvKey *k, int mods);

float           pvk_row_units(const PvLayout *l, int row);

int             pvk_mod_bit(PvKeyCode k);













#define PVK_DOUBLE_TAP   400u
#define PVK_REPEAT_DELAY 400u
#define PVK_REPEAT_EVERY 33u
#define PVK_MAX_LATCHED  16
#define PVK_ID(row, i)   ((row) * 32 + (i))

typedef struct {
	int      oneShot, locked, held;
	int      phys;
	uint32_t tapAt[4];
	bool     tapValid[4];
	bool     hold;
	int      latched[PVK_MAX_LATCHED], nLatched;
	int      down;
	bool     waitLift;
	uint32_t downAt, nextAt;
} PvKbd;

void        pvk_kbd_reset(PvKbd *k);
const PvKey *pvk_key_by_id(const PvLayout *l, int id);


int         pvk_key_at(const PvLayout *l, const float rowY[PK_ROWS], const float rowH[PK_ROWS], float width,
                       float px, float py);



int         pvk_kbd_touch(PvKbd *k, const PvLayout *l, int key, bool touching, uint32_t now);


size_t      pvk_kbd_press(PvKbd *k, const PvLayout *l, int key, bool appCursor, uint32_t now, char out[16]);




int         pvk_phys_mods(bool l, bool r, bool zl, bool zr, bool y);
bool        pvk_scroll_chord(bool l, bool r);




typedef struct { bool held, used; } PvYTap;
bool        pvk_ytap_frame(PvYTap *t, bool yHeld, bool other);
void        pvk_kbd_set_phys(PvKbd *k, int mods);
int         pvk_kbd_mods(const PvKbd *k);
bool        pvk_kbd_latched(const PvKbd *k, int key);

#endif
