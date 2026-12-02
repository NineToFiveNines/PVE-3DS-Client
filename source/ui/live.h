// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z








#pragma once
#include <3ds.h>
#include <stdbool.h>
#include <stddef.h>
#include "pbs_model.h"
#include "profile.h"
#include "pve_model.h"
#include "ring.h"
#include "worker.h"

void live_tick(void);


const PvProfile *live_profile(void);
int  live_profile_index(void);
void live_select(int profileIndex);


bool             live_have(void);
bool             live_is_pbs(void);
const PbsSite   *live_pbs(void);
const PvCluster *live_cluster(void);
uint32_t         live_gen(void);
const Ring      *live_guest_cpu(int i);
const Ring      *live_guest_mem(int i);
const Ring      *live_node_cpu(int i);
const Ring      *live_node_mem(int i);
const Ring      *live_cluster_cpu(void);
int              live_find_guest(int vmid);
int              live_find_node(const char *name);

typedef struct {
	float    cpu, mem, disk;
	uint64_t memUsed, memTotal, diskUsed, diskTotal;
	int      guests, running, nodes, nodesOnline;
} LiveTotals;
const LiveTotals *live_totals(void);


typedef struct {
	int      online;
	bool     running;
	bool     halted, auth, stale, loading;
	uint64_t ageMs;
	int      periodMs;
} LiveState;
void live_state(LiveState *s);

uint32_t live_epoch(void);

void live_chip(const char **label, u32 *dot);

bool live_age_text(char *out, size_t n);

void live_ago(uint64_t ms, char *out, size_t n);

float live_fade(void);


enum { LIVE_NETIN, LIVE_NETOUT, LIVE_DISKR, LIVE_DISKW, LIVE_RATES };
void        live_focus(int vmid);
const Ring *live_focus_ring(int which);


typedef void (*LiveCb)(int seq, long status, const char *err, const char *body, size_t len);

int  live_get(JobKind kind, const char *path, LiveCb cb);



int  live_request(JobKind kind, const char *method, const char *path, const char *form, LiveCb cb);


bool live_server_time(uint32_t *nowSrv, int *tzOffset);


typedef struct {
	bool     known, live;
	int      online;
	int      nodes, nodesOnline, guests, running;
	float    cpu, mem;
	bool     pbs;
	int      stores, failed;
	float    usage;
	uint64_t used, total;
	uint64_t seenAgoMs;
} LiveSeen;
void live_seen(const PvProfile *p, LiveSeen *out);
