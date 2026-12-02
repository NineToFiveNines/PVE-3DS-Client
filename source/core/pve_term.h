// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z






#ifndef PV_PVE_TERM_H
#define PV_PVE_TERM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "pve_model.h"

#define PVT_TICKET_MAX 1024
#define PVT_KEEPALIVE_MS 30000

typedef struct {
	int  port;
	char ticket[PVT_TICKET_MAX];
	char user[96];
} PvTermTicket;


typedef struct {
	const char *node;
	bool        nodeShell;
	PvType      type;
	int         vmid;
	int         serial;
} PvTermTarget;



bool pvt_path_termproxy(const PvTermTarget *t, char *path, size_t pn, char *form, size_t fn);

bool pvt_path_websocket(const PvTermTarget *t, const PvTermTicket *tk, char *out, size_t n);

bool pvt_parse_ticket(const char *json, size_t len, PvTermTicket *out);


size_t pvt_login(char *out, size_t cap, const char *user, const char *ticket);
size_t pvt_input(uint8_t *out, size_t cap, const void *data, size_t n);
size_t pvt_resize(char *out, size_t cap, int cols, int rows);
size_t pvt_keepalive(char *out, size_t cap);

bool   pvt_login_ok(const uint8_t *p, size_t n);

#endif
