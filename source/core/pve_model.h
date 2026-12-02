// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z

#ifndef PVE_MODEL_H
#define PVE_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PV_MAX_GUESTS 512
#define PV_MAX_NODES 32
#define PV_MAX_STORES 64

typedef enum { PV_QEMU, PV_LXC } PvType;

typedef struct {
	char node[32];
	bool online;
	float cpu;
	int maxcpu;
	uint64_t mem, maxmem, disk, maxdisk;
	uint32_t uptime;
} PvNode;

typedef struct {
	int vmid;
	PvType type;
	char name[64], node[32], status[16], lock[16];
	bool template_;
	float cpu;
	int maxcpu;
	uint64_t mem, maxmem, disk, maxdisk, netin, netout, diskread, diskwrite;
	uint32_t uptime;
	char tags[64];
} PvGuest;

typedef struct {
	char id[48], node[32], type[16], content[64];
	bool shared, active;
	uint64_t used, total;
} PvStore;

typedef struct {
	PvNode nodes[PV_MAX_NODES];
	int nNodes;
	PvGuest guests[PV_MAX_GUESTS];
	int nGuests;
	PvStore stores[PV_MAX_STORES];
	int nStores;
	uint64_t fetchedMs;
} PvCluster;


typedef struct {
	int http;
	char code[24];
	char text[160];
} PvError;




bool pv_parse_resources(const char *json, size_t len, PvCluster *out, PvError *err);


bool pv_parse_error(int http, const char *body, PvError *err);

#endif
