// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "kbd.h"
#include <3ds.h>
#include <string.h>
#include "profile.h"

KbdResult kbd_edit(const char *hint, const char *init, char *out, size_t cap, KbdMode mode)
{
	SwkbdState k;
	static char buf[1024];
	if (!out || cap < 2) return KBD_RES_CANCEL;
	int maxLen = (int)cap - 1;
	if (maxLen > (int)sizeof buf - 1) maxLen = (int)sizeof buf - 1;
	swkbdInit(&k, mode == KBD_NUMBER ? SWKBD_TYPE_NUMPAD : SWKBD_TYPE_WESTERN, 2, maxLen);
	if (hint) swkbdSetHintText(&k, hint);
	if (init && init[0]) swkbdSetInitialText(&k, init);
	swkbdSetValidation(&k, SWKBD_ANYTHING, 0, 0);

	if (mode == KBD_MULTILINE) swkbdSetFeatures(&k, SWKBD_DEFAULT_QWERTY | SWKBD_MULTILINE);
	else if (mode != KBD_NUMBER) swkbdSetFeatures(&k, SWKBD_DEFAULT_QWERTY);
	memset(buf, 0, sizeof buf);
	SwkbdButton b = swkbdInputText(&k, buf, sizeof buf);
	KbdResult r;
	size_t l = strlen(buf);
	if (b != SWKBD_BUTTON_CONFIRM) r = KBD_RES_CANCEL;
	else if (l >= cap) r = KBD_RES_TOO_LONG;
	else {
		memcpy(out, buf, l + 1);
		r = l ? KBD_RES_OK : KBD_RES_EMPTY;
	}
	pv_wipe(buf, sizeof buf);
	return r;
}

bool kbd_input(const char *hint, const char *init, char *out, size_t cap, KbdMode mode)
{
	SwkbdState k;
	char buf[128];
	if (!out || cap < 2) return false;
	int maxLen = (int)cap - 1;
	if (maxLen > (int)sizeof buf - 1) maxLen = (int)sizeof buf - 1;
	swkbdInit(&k, mode == KBD_NUMBER ? SWKBD_TYPE_NUMPAD : SWKBD_TYPE_WESTERN, 2, maxLen);
	if (hint) swkbdSetHintText(&k, hint);
	if (init && init[0] && mode != KBD_PASSWORD) swkbdSetInitialText(&k, init);
	if (mode == KBD_PASSWORD) swkbdSetPasswordMode(&k, SWKBD_PASSWORD_HIDE_DELAY);
	swkbdSetValidation(&k, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);

	if (mode != KBD_NUMBER) swkbdSetFeatures(&k, SWKBD_DEFAULT_QWERTY);
	memset(buf, 0, sizeof buf);
	bool ok = swkbdInputText(&k, buf, sizeof buf) == SWKBD_BUTTON_CONFIRM;
	size_t l = strlen(buf);
	ok = ok && l > 0 && l < cap;
	if (ok) memcpy(out, buf, l + 1);
	pv_wipe(buf, sizeof buf);
	return ok;
}
