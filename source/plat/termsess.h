// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z



#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "profile.h"
#include "pve_term.h"

typedef enum { TS_OFF, TS_TICKET, TS_CONNECT, TS_LOGIN, TS_LIVE, TS_ENDED } TsState;


typedef enum {
	TSE_NONE, TSE_CLOSED,
	TSE_LOST,
	TSE_PERM,
	TSE_TICKET,
	TSE_CONNECT,
	TSE_LOGIN,
	TSE_PIN,
	TSE_NOMEM
} TsEnd;


bool    ts_start(const PvProfile *p, const PvTermTarget *t, int cols, int rows);
TsState ts_state(void);

size_t  ts_read(void *out, size_t cap);

bool    ts_write(const void *d, size_t n);
void    ts_resize(int cols, int rows);

TsEnd   ts_end(int *code, char *detail, size_t n);

bool    ts_stop_async(void);

void    ts_stop(void);

int     ts_echo_ms(void);
