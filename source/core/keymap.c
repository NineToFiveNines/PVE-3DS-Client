// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "keymap.h"
#include <stdio.h>
#include <string.h>


static int xmod(int mods)
{
	return 1 + ((mods & PKM_SHIFT) ? 1 : 0) + ((mods & PKM_ALT) ? 2 : 0) + ((mods & PKM_CTRL) ? 4 : 0);
}

static size_t put(char out[16], const char *s)
{
	size_t n = strlen(s);
	if (n > 15) n = 15;
	memcpy(out, s, n);
	out[n] = 0;
	return n;
}


static size_t cursor_key(char fin, int mods, bool app, char out[16])
{
	int m = xmod(mods);
	if (m > 1) return (size_t)snprintf(out, 16, "\x1b[1;%d%c", m, fin);
	return (size_t)snprintf(out, 16, app ? "\x1bO%c" : "\x1b[%c", fin);
}


static size_t tilde_key(int n, int mods, char out[16])
{
	int m = xmod(mods);
	if (m > 1) return (size_t)snprintf(out, 16, "\x1b[%d;%d~", n, m);
	return (size_t)snprintf(out, 16, "\x1b[%d~", n);
}


static int ctrl_code(unsigned char c)
{
	if (c >= 'a' && c <= 'z') return c - 'a' + 1;
	if (c >= 'A' && c <= 'Z') return c - 'A' + 1;
	switch (c) {
	case '@': case ' ': case '2': return 0;
	case '[': case '3': return 0x1B;
	case '\\': case '4': return 0x1C;
	case ']': case '5': return 0x1D;
	case '^': case '6': return 0x1E;
	case '_': case '7': case '-': return 0x1F;
	case '?': case '8': return 0x7F;
	default: return -1;
	}
}

size_t pvk_bytes(PvKeyCode k, const char *text, int mods, bool appCursor, char out[16])
{
	out[0] = 0;
	bool alt = (mods & PKM_ALT) != 0, ctrl = (mods & PKM_CTRL) != 0;
	size_t n = 0;
	char b[16];
	switch (k) {
	case PK_CHAR:
		if (!text || !text[0]) return 0;
		if (ctrl && !text[1] && ctrl_code((unsigned char)text[0]) >= 0) {
			b[0] = (char)ctrl_code((unsigned char)text[0]);
			n = 1;
		} else {
			n = strlen(text);
			if (n > 8) return 0;
			memcpy(b, text, n);
		}
		break;
	case PK_SPACE:
		b[0] = ctrl ? 0 : ' ';
		n = 1;
		break;
	case PK_ENTER: b[0] = '\r'; n = 1; break;
	case PK_BKSP:  b[0] = ctrl ? 0x08 : 0x7F; n = 1; break;
	case PK_ESC:   b[0] = 0x1B; n = 1; break;
	case PK_TAB:
		if (mods & PKM_SHIFT) return put(out, "\x1b[Z");
		b[0] = '\t';
		n = 1;
		break;
	case PK_UP:    return cursor_key('A', mods, appCursor, out);
	case PK_DOWN:  return cursor_key('B', mods, appCursor, out);
	case PK_RIGHT: return cursor_key('C', mods, appCursor, out);
	case PK_LEFT:  return cursor_key('D', mods, appCursor, out);
	case PK_HOME:  return cursor_key('H', mods, appCursor, out);
	case PK_END:   return cursor_key('F', mods, appCursor, out);
	case PK_INS:   return tilde_key(2, mods, out);
	case PK_DEL:   return tilde_key(3, mods, out);
	case PK_PGUP:  return tilde_key(5, mods, out);
	case PK_PGDN:  return tilde_key(6, mods, out);
	case PK_F1: case PK_F2: case PK_F3: case PK_F4: {
		char fin = (char)('P' + (k - PK_F1));
		int m = xmod(mods);
		if (m > 1) return (size_t)snprintf(out, 16, "\x1b[1;%d%c", m, fin);
		return (size_t)snprintf(out, 16, "\x1bO%c", fin);
	}
	case PK_F5: case PK_F6: case PK_F7: case PK_F8: case PK_F9: case PK_F10: case PK_F11: case PK_F12: {
		static const int code[8] = { 15, 17, 18, 19, 20, 21, 23, 24 };
		return tilde_key(code[k - PK_F5], mods, out);
	}
	default:
		return 0;
	}

	size_t o = 0;
	if (alt) out[o++] = 0x1B;
	memcpy(out + o, b, n);
	o += n;
	out[o] = 0;
	return o;
}



#define C(b, s, a)   { PK_CHAR, b, s, a, 1.f }
#define K(code, l, w) { code, l, NULL, NULL, w }

static const PvKey FN_ROW[] = {
	K(PK_ESC, "Esc", 1.2f),
	K(PK_F1, "F1", 1.15f), K(PK_F2, "F2", 1.15f), K(PK_F3, "F3", 1.15f), K(PK_F4, "F4", 1.15f),
	K(PK_F5, "F5", 1.15f), K(PK_F6, "F6", 1.15f), K(PK_F7, "F7", 1.15f), K(PK_F8, "F8", 1.15f),
	K(PK_F9, "F9", 1.15f), K(PK_F10, "F10", 1.15f), K(PK_F11, "F11", 1.15f), K(PK_F12, "F12", 1.15f),
};

#define ARROWS_ROW4 K(PK_PGUP, "PgUp", 1.f), K(PK_UP, "\xE2\x86\x91", 1.f), K(PK_PGDN, "PgDn", 1.f)
#define NAV_ROW5 K(PK_HOLD, "Hold", 1.5f), K(PK_SPACE, "", 3.75f), K(PK_HOME, "Home", 1.f), K(PK_LEFT, "\xE2\x86\x90", 1.f), \
	K(PK_DOWN, "\xE2\x86\x93", 1.f), K(PK_RIGHT, "\xE2\x86\x92", 1.f), K(PK_END, "End", 1.f), K(PK_DEL, "Del", 1.25f)


static const PvKey QW1[] = {
	C("`", "~", NULL), C("1", "!", NULL), C("2", "@", NULL), C("3", "#", NULL), C("4", "$", NULL), C("5", "%", NULL),
	C("6", "^", NULL), C("7", "&", NULL), C("8", "*", NULL), C("9", "(", NULL), C("0", ")", NULL), C("-", "_", NULL),
	C("=", "+", NULL), K(PK_BKSP, "Bksp", 2.f),
};
static const PvKey QW2[] = {
	K(PK_TAB, "Tab", 1.5f), C("q", NULL, NULL), C("w", NULL, NULL), C("e", NULL, NULL), C("r", NULL, NULL),
	C("t", NULL, NULL), C("y", NULL, NULL), C("u", NULL, NULL), C("i", NULL, NULL), C("o", NULL, NULL),
	C("p", NULL, NULL), C("[", "{", NULL), C("]", "}", NULL), { PK_CHAR, "\\", "|", NULL, 1.5f },
};
static const PvKey QW3[] = {
	K(PK_CTRL, "Ctrl", 1.75f), C("a", NULL, NULL), C("s", NULL, NULL), C("d", NULL, NULL), C("f", NULL, NULL),
	C("g", NULL, NULL), C("h", NULL, NULL), C("j", NULL, NULL), C("k", NULL, NULL), C("l", NULL, NULL),
	C(";", ":", NULL), C("'", "\"", NULL), K(PK_ENTER, "Enter", 2.25f),
};
static const PvKey QW4[] = {
	K(PK_SHIFT, "Shift", 2.f), C("z", NULL, NULL), C("x", NULL, NULL), C("c", NULL, NULL), C("v", NULL, NULL),
	C("b", NULL, NULL), C("n", NULL, NULL), C("m", NULL, NULL), C(",", "<", NULL), C(".", ">", NULL),
	C("/", "?", NULL), ARROWS_ROW4,
};
static const PvKey QW5[] = { K(PK_ALT, "Alt", 1.5f), K(PK_INS, "Ins", 2.f), NAV_ROW5 };


static const PvKey AZ1[] = {
	C("<", ">", NULL), C("&", "1", NULL), C("\xC3\xA9", "2", "~"), C("\"", "3", "#"), C("'", "4", "{"),
	C("(", "5", "["), C("-", "6", "|"), C("\xC3\xA8", "7", "`"), C("_", "8", "\\"), C("\xC3\xA7", "9", "^"),
	C("\xC3\xA0", "0", "@"), C(")", "\xC2\xB0", "]"), C("=", "+", "}"), K(PK_BKSP, "Bksp", 2.f),
};
static const PvKey AZ2[] = {
	K(PK_TAB, "Tab", 1.5f), C("a", NULL, NULL), C("z", NULL, NULL), C("e", NULL, "\xE2\x82\xAC"), C("r", NULL, NULL),
	C("t", NULL, NULL), C("y", NULL, NULL), C("u", NULL, NULL), C("i", NULL, NULL), C("o", NULL, NULL),
	C("p", NULL, NULL), C("^", "\xC2\xA8", NULL), C("$", "\xC2\xA3", "\xC2\xA4"), { PK_CHAR, "*", "\xC2\xB5", NULL, 1.5f },
};
static const PvKey AZ3[] = {
	K(PK_CTRL, "Ctrl", 1.75f), C("q", NULL, NULL), C("s", NULL, NULL), C("d", NULL, NULL), C("f", NULL, NULL),
	C("g", NULL, NULL), C("h", NULL, NULL), C("j", NULL, NULL), C("k", NULL, NULL), C("l", NULL, NULL),
	C("m", NULL, NULL), C("\xC3\xB9", "%", NULL), K(PK_ENTER, "Entr\xC3\xA9" "e", 2.25f),
};
static const PvKey AZ4[] = {
	K(PK_SHIFT, "Maj", 2.f), C("w", NULL, NULL), C("x", NULL, NULL), C("c", NULL, NULL), C("v", NULL, NULL),
	C("b", NULL, NULL), C("n", NULL, NULL), C(",", "?", NULL), C(";", ".", NULL), C(":", "/", NULL),
	C("!", "\xC2\xA7", NULL), ARROWS_ROW4,
};
static const PvKey AZ5[] = { K(PK_ALT, "Alt", 1.5f), K(PK_ALTGR, "AltGr", 2.f), NAV_ROW5 };


static const PvKey QZ1[] = {
	C("^", "\xC2\xB0", NULL), C("1", "!", NULL), C("2", "\"", "\xC2\xB2"), C("3", "\xC2\xA7", "\xC2\xB3"), C("4", "$", NULL),
	C("5", "%", NULL), C("6", "&", NULL), C("7", "/", "{"), C("8", "(", "["), C("9", ")", "]"), C("0", "=", "}"),
	C("\xC3\x9F", "?", "\\"), C("\xC2\xB4", "`", NULL), K(PK_BKSP, "Bksp", 2.f),
};
static const PvKey QZ2[] = {
	K(PK_TAB, "Tab", 1.5f), C("q", NULL, "@"), C("w", NULL, NULL), C("e", NULL, "\xE2\x82\xAC"), C("r", NULL, NULL),
	C("t", NULL, NULL), C("z", NULL, NULL), C("u", NULL, NULL), C("i", NULL, NULL), C("o", NULL, NULL),
	C("p", NULL, NULL), C("\xC3\xBC", "\xC3\x9C", NULL), C("+", "*", "~"), { PK_CHAR, "#", "'", NULL, 1.5f },
};
static const PvKey QZ3[] = {
	K(PK_CTRL, "Strg", 1.75f), C("a", NULL, NULL), C("s", NULL, NULL), C("d", NULL, NULL), C("f", NULL, NULL),
	C("g", NULL, NULL), C("h", NULL, NULL), C("j", NULL, NULL), C("k", NULL, NULL), C("l", NULL, NULL),
	C("\xC3\xB6", "\xC3\x96", NULL), C("\xC3\xA4", "\xC3\x84", NULL), K(PK_ENTER, "Enter", 2.25f),
};
static const PvKey QZ4[] = {
	K(PK_SHIFT, "\xE2\x86\x91", 1.f), C("<", ">", "|"), C("y", NULL, NULL), C("x", NULL, NULL), C("c", NULL, NULL),
	C("v", NULL, NULL), C("b", NULL, NULL), C("n", NULL, NULL), C("m", NULL, NULL), C(",", ";", NULL),
	C(".", ":", NULL), C("-", "_", NULL), ARROWS_ROW4,
};
static const PvKey QZ5[] = { K(PK_ALT, "Alt", 1.5f), K(PK_ALTGR, "AltGr", 2.f), NAV_ROW5 };

#define N(a) ((int)(sizeof a / sizeof a[0]))
static const PvLayout LAYOUTS[PKL_COUNT] = {
	{ "QWERTY", { N(FN_ROW), N(QW1), N(QW2), N(QW3), N(QW4), N(QW5) }, { FN_ROW, QW1, QW2, QW3, QW4, QW5 } },
	{ "AZERTY", { N(FN_ROW), N(AZ1), N(AZ2), N(AZ3), N(AZ4), N(AZ5) }, { FN_ROW, AZ1, AZ2, AZ3, AZ4, AZ5 } },
	{ "QWERTZ", { N(FN_ROW), N(QZ1), N(QZ2), N(QZ3), N(QZ4), N(QZ5) }, { FN_ROW, QZ1, QZ2, QZ3, QZ4, QZ5 } },
};

PvLayoutId pvk_layout_for_lang(const char *lang)
{
	if (lang && !strcmp(lang, "fr")) return PKL_AZERTY;
	if (lang && !strcmp(lang, "de")) return PKL_QWERTZ;
	return PKL_QWERTY;
}

const PvLayout *pvk_layout(PvLayoutId id)
{
	return (unsigned)id < (unsigned)PKL_COUNT ? &LAYOUTS[id] : NULL;
}

const char *pvk_key_text(const PvKey *k, int mods)
{
	static const char upper[26][2] = {
		"A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
		"N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z",
	};
	if (!k || k->code != PK_CHAR) return NULL;
	if (mods & PKM_ALTGR) return k->alt;
	if (mods & PKM_SHIFT) {
		if (k->shift) return k->shift;
		if (k->base && k->base[0] >= 'a' && k->base[0] <= 'z' && !k->base[1]) return upper[k->base[0] - 'a'];
		return k->base;
	}
	return k->base;
}

float pvk_row_units(const PvLayout *l, int row)
{
	if (!l || row < 0 || row >= PK_ROWS) return 0.f;
	float u = 0.f;
	for (int i = 0; i < l->nKeys[row]; i++) u += l->row[row][i].w;
	return u;
}

int pvk_mod_bit(PvKeyCode k)
{
	return k == PK_SHIFT ? PKM_SHIFT : k == PK_CTRL ? PKM_CTRL : k == PK_ALT ? PKM_ALT : k == PK_ALTGR ? PKM_ALTGR : 0;
}



static int mod_index(int bit) { return bit == PKM_SHIFT ? 0 : bit == PKM_CTRL ? 1 : bit == PKM_ALT ? 2 : 3; }

void pvk_kbd_reset(PvKbd *k)
{
	memset(k, 0, sizeof *k);
	k->down = -1;
}

const PvKey *pvk_key_by_id(const PvLayout *l, int id)
{
	if (!l || id < 0) return NULL;
	int r = id / 32, i = id % 32;
	if (r >= PK_ROWS || i >= l->nKeys[r]) return NULL;
	return &l->row[r][i];
}

int pvk_key_at(const PvLayout *l, const float rowY[PK_ROWS], const float rowH[PK_ROWS], float width, float px, float py)
{
	if (!l) return -1;
	const float unit = width / 15.f;
	for (int r = 0; r < PK_ROWS; r++) {
		if (py < rowY[r] || py >= rowY[r] + rowH[r]) continue;
		float x = 0.f;
		for (int i = 0; i < l->nKeys[r] && i < 32; i++) {
			float w = l->row[r][i].w * unit;
			if (px >= x && px < x + w) return PVK_ID(r, i);
			x += w;
		}
	}
	return -1;
}

static bool repeats(const PvKey *k) { return k && !pvk_mod_bit(k->code) && k->code != PK_HOLD; }

int pvk_kbd_touch(PvKbd *k, const PvLayout *l, int key, bool touching, uint32_t now)
{
	if (!touching) {
		k->down = -1;
		k->waitLift = false;
		return -1;
	}
	if (k->waitLift) return -1;
	if (key < 0 || !pvk_key_by_id(l, key)) {
		if (k->down >= 0) k->waitLift = true;
		k->down = -1;
		return -1;
	}
	if (k->down < 0) {
		k->down = key;
		k->downAt = now;
		k->nextAt = now + PVK_REPEAT_DELAY;
		return key;
	}
	if (key != k->down) {
		k->down = -1;
		k->waitLift = true;
		return -1;
	}
	if (repeats(pvk_key_by_id(l, key)) && (int32_t)(now - k->nextAt) >= 0) {
		k->nextAt += PVK_REPEAT_EVERY;
		if ((int32_t)(now - k->nextAt) > 0) k->nextAt = now + PVK_REPEAT_EVERY;
		return key;
	}
	return -1;
}

int pvk_kbd_mods(const PvKbd *k) { return k->oneShot | k->locked | k->held | k->phys; }

bool pvk_scroll_chord(bool l, bool r) { return l && r; }

bool pvk_ytap_frame(PvYTap *t, bool yHeld, bool other)
{
	bool fire = false;
	if (yHeld && !t->held) t->used = false;
	if (other) t->used = true;
	if (!yHeld && t->held) fire = !t->used;
	t->held = yHeld;
	return fire;
}

int pvk_phys_mods(bool l, bool r, bool zl, bool zr, bool y)
{
	int m = 0;
	if (l && !r) m |= PKM_CTRL;
	if (r && !l) m |= PKM_SHIFT;
	if (zl || y) m |= PKM_ALT;
	if (zr) m |= PKM_ALTGR;
	return m;
}

void pvk_kbd_set_phys(PvKbd *k, int mods) { k->phys = mods & (PKM_SHIFT | PKM_CTRL | PKM_ALT | PKM_ALTGR); }

bool pvk_kbd_latched(const PvKbd *k, int key)
{
	for (int i = 0; i < k->nLatched; i++) if (k->latched[i] == key) return true;
	return false;
}

size_t pvk_kbd_press(PvKbd *k, const PvLayout *l, int key, bool appCursor, uint32_t now, char out[16])
{
	out[0] = 0;
	const PvKey *p = pvk_key_by_id(l, key);
	if (!p) return 0;
	if (p->code == PK_HOLD) {
		k->hold = !k->hold;
		if (!k->hold) { k->held = 0; k->nLatched = 0; }
		return 0;
	}
	int m = pvk_mod_bit(p->code);
	if (m) {
		int mi = mod_index(m);
		if (k->hold) k->held ^= m;
		else if (k->locked & m) k->locked &= ~m;
		else if ((k->oneShot & m) && k->tapValid[mi] && now - k->tapAt[mi] <= PVK_DOUBLE_TAP) { k->oneShot &= ~m; k->locked |= m; }
		else k->oneShot ^= m;
		k->tapAt[mi] = now;
		k->tapValid[mi] = true;
		return 0;
	}
	int mods = pvk_kbd_mods(k);
	size_t n = pvk_bytes(p->code, p->code == PK_CHAR ? pvk_key_text(p, mods) : NULL, mods, appCursor, out);
	k->oneShot = 0;
	if (k->hold && !pvk_kbd_latched(k, key) && k->nLatched < PVK_MAX_LATCHED) k->latched[k->nLatched++] = key;
	return n;
}
