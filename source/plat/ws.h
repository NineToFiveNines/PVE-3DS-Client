// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z




#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "http.h"

typedef struct PvWs PvWs;

#define WS_CLOSED  (-1)


PvWs *ws_open(PvConn *base, const char *path);

PvWs *ws_open_ex(PvConn *base, const char *path, char *err, size_t en);


int   ws_recv(PvWs *w, uint8_t *buf, size_t cap, int timeoutMs);

bool  ws_send(PvWs *w, int op, const void *p, size_t n);

void  ws_close(PvWs *w, int code);



int         ws_close_code(const PvWs *w);
const char *ws_close_reason(const PvWs *w);
