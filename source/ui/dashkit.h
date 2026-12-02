// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#pragma once
#include <3ds.h>
#include <stdbool.h>
#include <stddef.h>
#include "pve_model.h"
#include "pve_view.h"
#include "widgets.h"

#define DK_M    16.f
#define DK_W    288.f
#define DK_ROWH 24.f
#define DK_HEAD_H 20.f
#define DK_TOP  40.f
#define DK_TABS_Y 38.f
#define DK_BODY_Y 66.f

#define COL_VM  COL_VM_C
#define COL_CT  COL_ACCENT_HI



void dk_header(const char *title, float a);


void dk_pct(float frac, char *out, size_t n);

void dk_used(uint64_t used, uint64_t total, char *out, size_t n);

const char *dk_guest_status(const PvGuest *g);
u32         dk_guest_color(const PvGuest *g);
const char *dk_type_badge(PvType t);


void dk_skeleton_rows(float y, int rows, float a);

void dk_empty(const char *msg, float y, float a);



typedef struct {
	WList    l;
	PvFilter f;
	char     q[PV_QUERY_MAX];
	char     node[32];
	short    ix[PV_MAX_GUESTS];
	uint32_t gen;
	int      selVmid;
	bool     dirty;
	bool     headRight;
} GuestList;

void gl_init(GuestList *g, const char *node);
void gl_set_filter(GuestList *g, PvFilter f);
void gl_set_query(GuestList *g, const char *q);

void gl_refresh(GuestList *g, int rows);
int  gl_selected_vmid(const GuestList *g);
void gl_keys(GuestList *g, u32 down, u32 held, int rows);

bool gl_draw(GuestList *g, float y, int rows, float a);
