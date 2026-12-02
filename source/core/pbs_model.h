// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#ifndef PBS_MODEL_H
#define PBS_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "pve_detail.h"
#include "pve_model.h"
#include "pve_task.h"

#define PBS_PORT        8007
#define PBS_MAX_STORES  16
#define PBS_MAX_TASKS   50
#define PBS_MAX_GROUPS  128
#define PBS_HIST        48


typedef struct {
	bool     known;
	char     upid[PV_UPID_MAX];
	char     lastState[24];
	char     schedule[32];
	uint32_t lastEnd, nextRun;
	uint64_t removedBytes, pendingBytes, diskBytes, indexBytes;
	uint32_t removedChunks, diskChunks, indexFiles;
} PbsGc;

typedef struct {
	char     store[32], comment[64], mount[16], maintenance[32];
	bool     error;
	uint64_t total, used, avail;
	int64_t  fullDate;
	PbsGc    gc;
	float    hist[PBS_HIST];
	int      nHist;
} PbsStore;

typedef struct {
	char        upid[PV_UPID_MAX];
	char        type[24], id[64], user[64];
	char        status[96];
	uint32_t    start, end;
	PvTaskState state;
} PbsTask;

typedef struct {
	PbsStore stores[PBS_MAX_STORES];
	int      nStores;
	PbsTask  tasks[PBS_MAX_TASKS];
	int      nTasks;
	uint64_t fetchedMs;
} PbsSite;


typedef struct { char store[32], comment[64], maintenance[32]; } PbsStoreCfg;

typedef enum { PBS_VERIFY_NONE, PBS_VERIFY_OK, PBS_VERIFY_FAILED } PbsVerify;

typedef struct {
	char      type[8], id[64], owner[64], comment[64];
	int       count;
	uint32_t  last;
	PbsVerify lastVerify;
	int       verifyOk, verifyFailed, verifyNone;
	uint64_t  size;
} PbsGroup;


bool pbs_parse_usage(const char *json, size_t len, PbsSite *out, PvError *err);

int  pbs_parse_datastores(const char *json, size_t len, PbsStoreCfg *out, int max, PvError *err);

void pbs_merge_cfg(PbsSite *s, const PbsStoreCfg *cfg, int n);

bool pbs_parse_tasks(const char *json, size_t len, PbsSite *out, PvError *err);

bool pbs_parse_gc(const char *json, size_t len, PbsGc *out, PvError *err);

int  pbs_parse_groups(const char *json, size_t len, PbsGroup *out, int max, PvError *err);


bool pbs_apply_snapshots(const char *json, size_t len, PbsGroup *g, int n, PvError *err);


typedef enum { PBS_K_VERIFY, PBS_K_GC, PBS_K_PRUNE, PBS_K_BACKUP } PbsTaskKind;
int  pbs_last_task(const PbsSite *s, const char *store, PbsTaskKind k);

int  pbs_failed_tasks(const PbsSite *s);

void pbs_totals(const PbsSite *s, uint64_t *used, uint64_t *total, float *frac);
float pbs_store_frac(const PbsStore *s);



bool pbs_upid_parse(const char *s, PvUpid *out);

void pbs_unescape(const char *in, char *out, size_t n);


bool pbs_store_ok(const char *s);

bool pbs_path_store(char *out, size_t n, const char *store, const char *suffix);

bool pbs_path_task(char *out, size_t n, const char *upid, const char *suffix, const char *query);

#endif
