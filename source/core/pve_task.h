// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z

#ifndef PVE_TASK_H
#define PVE_TASK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "pve_detail.h"
#include "pve_model.h"

#define PV_UPID_MAX 128


typedef struct {
	char     node[32], type[24], id[96], user[64];
	uint32_t pid, pstart, start;
} PvUpid;



bool pv_upid_parse(const char *s, PvUpid *out);


bool pv_upid_parse_any(const char *s, PvUpid *out, bool *isPbs);


bool pv_parse_upid_answer(const char *json, size_t len, char out[PV_UPID_MAX], PvError *err);




bool pv_path_task(char *out, size_t n, const char *upid, const char *suffix, const char *query);


typedef struct {
	bool        running;
	PvTaskState state;
	char        exitstatus[96];
	char        type[24], id[48];
	uint32_t    start;
} PvTaskStatus;

bool pv_parse_task_status(const char *json, size_t len, PvTaskStatus *out, PvError *err);


#define PV_LOG_LINE 112
typedef struct {
	int  n;
	char t[PV_LOG_LINE];
} PvLogLine;



int pv_parse_task_log(const char *json, size_t len, PvLogLine *out, int max, int *total, PvError *err);


int pv_log_window_start(int total, int limit, int back);



bool pv_perm_missing(const char *msg, char *priv, size_t pn, char *path, size_t ppn);




int pv_parse_migrate_allowed(const char *json, size_t len, char names[][32], int max, PvError *err);


bool pv_migrate_reason(const char *json, size_t len, const char *node, char *out, size_t n);



bool pv_parse_qmpstatus(const char *json, size_t len, char *out, size_t n);

#endif
