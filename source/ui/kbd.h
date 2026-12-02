// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#pragma once
#include <stdbool.h>
#include <stddef.h>

typedef enum { KBD_TEXT, KBD_PASSWORD, KBD_NUMBER, KBD_MULTILINE } KbdMode;



bool kbd_input(const char *hint, const char *init, char *out, size_t cap, KbdMode mode);





typedef enum { KBD_RES_OK, KBD_RES_EMPTY, KBD_RES_CANCEL, KBD_RES_TOO_LONG } KbdResult;
KbdResult kbd_edit(const char *hint, const char *init, char *out, size_t cap, KbdMode mode);
