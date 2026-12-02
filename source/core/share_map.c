// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "share_map.h"
#include <stdio.h>
#include <string.h>

static bool make_key(char *out, size_t n, const char *host, int port, const char *pin)
{
	if (!host || !pin || !pin[0]) return false;
	int w = snprintf(out, n, "%s:%d|%s", host, port, pin);
	return w > 0 && (size_t)w < n;
}

int pvs_find(const PvShareMap *m, const char *host, int port, const char *pin)
{
	char key[320];
	if (!make_key(key, sizeof key, host, port, pin)) return -1;
	for (int i = 0; i < PVS_SLOTS; i++)
		if (m->s[i].used && !m->s[i].doomed && !strcmp(m->s[i].key, key)) return i;
	return -1;
}

int pvs_acquire(PvShareMap *m, const char *host, int port, const char *pin, bool *create)
{
	char key[320];
	*create = false;
	if (!make_key(key, sizeof key, host, port, pin)) return -1;
	int i = pvs_find(m, host, port, pin);
	if (i < 0) {
		int free_i = -1, idle = -1;
		for (int k = 0; k < PVS_SLOTS; k++) {
			if (!m->s[k].used) { free_i = k; break; }
			if (m->s[k].refs == 0 && (idle < 0 || m->s[k].stamp < m->s[idle].stamp)) idle = k;
		}
		i = free_i >= 0 ? free_i : idle;
		if (i < 0) return -1;
		memset(&m->s[i], 0, sizeof m->s[i]);
		memcpy(m->s[i].key, key, strlen(key) + 1);
		m->s[i].used = true;
		*create = true;
	}
	m->s[i].refs++;
	m->s[i].stamp = ++m->clock;
	return i;
}

void pvs_ref(PvShareMap *m, int slot)
{
	if (slot >= 0 && slot < PVS_SLOTS && m->s[slot].used) m->s[slot].refs++;
}

bool pvs_release(PvShareMap *m, int slot)
{
	if (slot < 0 || slot >= PVS_SLOTS || !m->s[slot].used || m->s[slot].refs <= 0) return false;
	if (--m->s[slot].refs == 0 && m->s[slot].doomed) {
		memset(&m->s[slot], 0, sizeof m->s[slot]);
		return true;
	}
	return false;
}

int pvs_forget(PvShareMap *m, const char *host, int port, const char *pin)
{
	int i = pvs_find(m, host, port, pin);
	if (i < 0) return -1;
	if (m->s[i].refs == 0) { memset(&m->s[i], 0, sizeof m->s[i]); return i; }
	m->s[i].doomed = true;
	return -1;
}
