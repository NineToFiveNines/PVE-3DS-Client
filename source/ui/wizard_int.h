// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#pragma once
#include <3ds.h>
#include <stdbool.h>
#include <stdint.h>
#include "pve_create.h"
#include "pve_model.h"

#define WZ_SRC_MAX  64
#define WZ_REQ_MAX  6
#define WZ_WAIT_MS  20000

typedef enum { WS_INSTALLED, WS_DOWNLOAD, WS_MORE } WzSrcKind;

typedef struct {
	WzSrcKind kind;
	char      value[128];
	char      label[64];
	char      sub[80];
	bool      busy;
} WzSrc;

typedef struct {
	int seq;
	u64 at;
} WzReq;

typedef struct {
	PvType   type;
	char     node[32];
	uint32_t epoch;


	WzSrc    src[WZ_SRC_MAX];
	int      nSrc;
	WzReq    req[WZ_REQ_MAX];
	bool     failed;
	bool     more;
	uint32_t doneSeen;


	char     volid[128];
	char     srcLabel[64];


	char     name[64];
	bool     nameEdited;
	int      vmid;
	bool     vmidEdited;
	int      nextSeq;
	u64      nextAt;
	int      cores, memMiB, diskGB;
	char     storage[48];
	char     bridge[16];
	bool     genPass;
	char     pass[PV_PASS_MAX + 1];
	bool     start;
	bool     unpriv;
} Wizard;

extern Wizard g_wz;

_Static_assert(sizeof ((WzSrc *)0)->value == sizeof ((PvVol *)0)->volid, "volume ids are copied whole");


int  wz_req_add(int seq);
bool wz_req_take(int seq);
bool wz_req_busy(void);
void wz_req_tick(void);
void wz_rebuild(void);


void wzct_load(void);
void wzct_build(void);
void wzct_pick(int i);
bool wzct_call(PvCreateCall *out);
void wzct_reset(void);


void wzvm_load(void);
void wzvm_build(void);
void wzvm_pick(int i);
bool wzvm_call(PvCreateCall *out);
void wzvm_reset(void);


void wz_chosen(const char *volid, const char *label);
void wz_size_text(uint64_t bytes, char *out, size_t n);
