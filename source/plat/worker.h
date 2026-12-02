// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z







#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "pbs_model.h"
#include "pve_model.h"
#include "profile.h"
#include "ring.h"

typedef enum { JOB_ACTION, JOB_FETCH, JOB_TASKLOG, JOB_RRD } JobKind;

#define WORKER_OFF      0
#define WORKER_OK       1
#define WORKER_RETRYING 2
#define WORKER_AUTH     3


#define WORKER_AGE_NEVER UINT64_MAX



bool worker_start(const PvProfile *p);


void worker_stop(void);


bool worker_stop_async(void);
bool worker_running(void);


bool worker_is_for(const PvProfile *p);




bool worker_submit(JobKind k, const char *method, const char *path, const char *form, int tag);

typedef struct {
	int     tag;
	JobKind kind;
	long    status;
	char    err[96];
	char   *body;
	size_t  len;
} WorkerResult;


bool worker_take_result(WorkerResult *out);
void worker_result_free(WorkerResult *r);






void worker_snapshot(PvCluster *out, Ring cpu[], Ring mem[], int *online               , uint64_t *ageMs);


void worker_pbs_snapshot(PbsSite *out, int *online, uint64_t *ageMs);

uint32_t worker_generation(void);

typedef struct {
	int      online;
	int      nGuests, nNodes;
	bool     pbs;
	int      nStores;
	uint64_t ageMs;
	int      nextMs;
	int      fails;
	bool     halted;
	bool     authFailed;
	bool     paused;
	char     err[96];
} WorkerStatus;


void worker_status(WorkerStatus *st);



void worker_pause(bool on);



void worker_set_refresh(int sec);


void worker_refresh_now(void);


void worker_retry(void);
