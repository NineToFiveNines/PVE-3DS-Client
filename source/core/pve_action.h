// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#ifndef PVE_ACTION_H
#define PVE_ACTION_H

#include <stdbool.h>
#include <stdint.h>
#include "pve_model.h"
#include "pve_paths.h"
#include "pve_task.h"


int  pv_action_confirm_level(PvAction a);

bool pv_action_needs_vmid(PvAction a);


bool pv_action_offered(PvAction a, PvType t, const char *status, bool isTemplate, int nNodes);



bool pv_pause_offered(PvAction a, const char *qmpstatus);


typedef struct {
	int    vmid;
	PvType type;
	char   node[32], name[64];
	bool   running;
} PvGuestRef;

typedef enum { PV_RECHECK_OK, PV_RECHECK_GONE, PV_RECHECK_CHANGED, PV_RECHECK_NOT_OFFERED } PvRecheck;




PvRecheck pv_guest_recheck(const PvCluster *c, const PvGuestRef *ref, PvAction a);



#define PV_TRACK_MAX     8
#define PV_TRACK_POLL_MS 1000
#define PV_TRACK_WAIT_MS 15000
#define PV_TRACK_GIVEUP  30

typedef struct {
	bool        used, done;
	char        upid[PV_UPID_MAX];
	char        name[64];
	PvAction    act;
	int         vmid;
	PvTaskState state;
	char        exitstatus[96];
	uint64_t    addedMs, doneMs, nextMs, askedMs;
	int         seq;
	int         fails;
	bool        lost;
} PvTrack;

typedef struct { PvTrack t[PV_TRACK_MAX]; } PvTracker;

void tt_init(PvTracker *k);


int  tt_add(PvTracker *k, const char *upid, PvAction a, int vmid, const char *name, uint64_t now);


int  tt_due(PvTracker *k, uint64_t now);
void tt_sent(PvTracker *k, int i, int seq, uint64_t now);
int  tt_find_seq(const PvTracker *k, int seq);


bool tt_on_status(PvTracker *k, int i, const PvTaskStatus *st, uint64_t now);
int  tt_running(const PvTracker *k);

int  tt_order(const PvTracker *k, int idx[PV_TRACK_MAX]);

#endif
