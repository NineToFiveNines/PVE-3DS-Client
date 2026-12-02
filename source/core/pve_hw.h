// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z









#ifndef PVE_HW_H
#define PVE_HW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "pve_model.h"

typedef enum { HW_DISK, HW_UNUSED, HW_CDROM, HW_NIC } HwKind;

#define HW_MAX 24

typedef struct {
	HwKind   kind;
	char     key[16];
	char     vol[96];
	char     storage[48];
	uint64_t size;
	char     mount[64];
	char     model[16];
	char     mac[24];
	char     bridge[32];
	int      tag;
	bool     firewall;
	char     raw[512];
	bool     tooLong;
} HwDev;



int hw_list(const char *json, size_t len, PvType t, HwDev *out, int max);




int hw_find(const HwDev *devs, int n, const HwDev *pin);


extern const char *const HW_BUSES[];
extern const char *const HW_NIC_MODELS[];
bool hw_free_key(const HwDev *devs, int n, const char *prefix, char *out, size_t cap);


const char *hw_check_storage(const char *id);
const char *hw_check_bridge(const char *name);
const char *hw_check_mount(const char *path);


bool hw_add_disk(PvType t, const HwDev *devs, int n, const char *bus, const char *storage, int sizeGiB,
                 const char *mount, char *out, size_t cap, const char **err);


bool hw_resize(const HwDev *d, int newGiB, char *out, size_t cap, const char **err);


bool hw_detach(const HwDev *d, char *out, size_t cap, const char **err);

typedef struct {
	char model[16];
	char bridge[32];
	int  tag;
	bool firewall;
	bool newMac;
} HwNic;




bool hw_nic(PvType t, const HwDev *existing, const HwDev *devs, int n, const HwNic *s, char *out, size_t cap,
            const char **err);


bool hw_with_digest(char *out, size_t cap, const char *digest);


int  hw_gib(uint64_t bytes);

#endif
