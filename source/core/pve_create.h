// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z



#ifndef PVE_CREATE_H
#define PVE_CREATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "pve_model.h"


#define PV_CT_CORES   1
#define PV_CT_MEM_MIB 512
#define PV_CT_DISK_GB 8
#define PV_VM_CORES   1
#define PV_VM_MEM_MIB 1024
#define PV_VM_DISK_GB 16
#define PV_BRIDGE     "vmbr0"

#define PV_PASS_LEN   16
#define PV_PASS_MIN   5
#define PV_PASS_MAX   64



typedef struct {
	char template_[96];
	char package[64], version[32], os[32], section[24], arch[16];
	char headline[80];
} PvTmpl;



int pv_parse_aplinfo(const char *json, size_t len, PvTmpl *out, int max, PvError *err);

#define PV_CURATED 3



int pv_aplinfo_curated(const PvTmpl *t, int n, int idx[PV_CURATED]);



void pv_tmpl_pretty(const char *name, char *out, size_t n);


bool pv_tmpl_name_ok(const char *s);



typedef struct {
	char     volid[128];
	char     file[96];
	uint64_t size;
} PvVol;


bool pv_volid_ok(const char *v);



int pv_parse_volumes(const char *json, size_t len, const char *what, PvVol *out, int max, PvError *err);


bool pv_content_has(const char *list, const char *what);


const PvStore *pv_first_store(const PvCluster *c, const char *node, const char *what);




bool pv_parse_nextid(const char *json, size_t len, int *vmid);

bool pv_vmid_ok(int vmid);

bool pv_vmid_free(const PvCluster *c, int vmid);

int  pv_vmid_guess(const PvCluster *c);



bool pv_hostname_ok(const char *s);


bool pv_password_ok(const char *s);



bool pv_parse_param_error(const char *json, size_t len, char *out, size_t n);



typedef struct {
	char method[8];
	char path[96];
	char form[512];
} PvCreateCall;

typedef struct {
	const char *node;
	const char *ostemplate;
	const char *hostname;
	const char *storage;
	const char *bridge;
	const char *password;
	int  vmid, cores, memMiB, diskGB;
	bool unprivileged, start;
} PvCtSpec;

typedef struct {
	const char *node;
	const char *iso;
	const char *name;
	const char *storage;
	const char *bridge;
	int  vmid, cores, memMiB, diskGB;
	bool start;
} PvVmSpec;



bool pv_form_lxc(const PvCtSpec *s, PvCreateCall *out);

bool pv_form_qemu(const PvVmSpec *s, PvCreateCall *out);

bool pv_form_aplinfo(const char *node, const char *storage, const char *tmpl, PvCreateCall *out);




typedef bool (*PvRandFn)(void *buf, size_t n, void *ctx);


extern const char PV_PASS_ALPHABET[];



bool pv_gen_password(char *out, size_t n, PvRandFn rng, void *ctx);

#endif
