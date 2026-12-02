// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#ifndef PVE_DETAIL_H
#define PVE_DETAIL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "pve_model.h"



#define PV_RRD_MAX 80

typedef struct {
	int      n;
	uint32_t tFirst, tLast;
	bool     hasData;
	float    cpu[PV_RRD_MAX];
	float    mem[PV_RRD_MAX];
	float    netin[PV_RRD_MAX], netout[PV_RRD_MAX];
	float    diskread[PV_RRD_MAX], diskwrite[PV_RRD_MAX];
} PvRrd;


bool pv_parse_rrd(const char *json, size_t len, PvRrd *out, PvError *err);



typedef enum {
	PVC_NAME, PVC_OS, PVC_CORES, PVC_SOCKETS, PVC_MEMORY, PVC_SWAP, PVC_DISK, PVC_NET, PVC_BOOT,
	PVC_ONBOOT, PVC_UNPRIV, PVC_ARCH, PVC_OTHER
} PvCfgKind;

#define PV_CFG_MAX 16

typedef struct {
	PvCfgKind kind;
	char key[16];
	char val[96];
} PvCfgItem;

typedef struct {
	PvCfgItem item[PV_CFG_MAX];
	int  n;
	int  cores, sockets;
	uint64_t memMiB, swapMiB;
	int  serial;
} PvConfig;




bool pv_parse_config(const char *json, size_t len, PvConfig *out, PvError *err);



typedef struct {
	char name[41], parent[41], desc[64];
	uint32_t time;
	bool vmstate;
} PvSnap;



int pv_parse_snapshots(const char *json, size_t len, PvSnap *out, int max, PvError *err);



typedef enum { PVT_RUNNING, PVT_OK, PVT_WARN, PVT_ERROR } PvTaskState;

typedef struct {
	char upid[128], node[32], type[24], id[48], user[64], status[96];
	uint32_t start, end;
	PvTaskState state;
} PvTask;


int pv_parse_tasks(const char *json, size_t len, PvTask *out, int max, PvError *err);

PvTaskState pv_task_state(const char *status, bool hasEnd);



typedef struct {
	float load[3];
	int   cpus, sockets;
	char  cpuModel[64], pveVersion[32], kernel[48];
	uint64_t swapUsed, swapTotal, rootUsed, rootTotal, memUsed, memTotal;
	uint32_t uptime;
} PvNodeStatus;

bool pv_parse_node_status(const char *json, size_t len, PvNodeStatus *out, PvError *err);



bool pv_parse_node_time(const char *json, size_t len, uint32_t *now, int *tzOffset, PvError *err);

#endif
