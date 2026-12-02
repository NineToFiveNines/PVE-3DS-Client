// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z

#ifndef PVE_PATHS_H
#define PVE_PATHS_H

#include "pve_model.h"


bool pv_safe_id(const char *s, size_t max);


bool pv_url_enc(const char *in, char *out, size_t n);



bool pv_path_guest(char *out, size_t n, const char *node, PvType t, int vmid, const char *suffix);



typedef enum {
	PVA_START, PVA_SHUTDOWN, PVA_REBOOT, PVA_STOP, PVA_SUSPEND, PVA_RESUME,
	PVA_SNAPSHOT, PVA_ROLLBACK, PVA_BACKUP, PVA_MIGRATE, PVA_DELETE,
	PVA_CREATE, PVA_DOWNLOAD,
	PVA_VERIFY, PVA_GC,
	PVA_SNAPDEL,
	PVA_RESIZE,
	PVA_COUNT
} PvAction;

typedef struct {
	const char *node;
	PvType      type;
	int         vmid;
	const char *snap;
	const char *storage;
	bool        storagePbs;
	const char *target;
	bool        running;
} PvActArgs;

typedef struct {
	char method[8];
	char path[192];
	char form[256];
} PvCall;



bool pv_path_action(PvAction a, const PvActArgs *x, PvCall *out);



bool pv_snap_name_ok(const char *s);

bool pv_snap_autoname(uint32_t localTime, char *out, size_t n);



#define PV_PIN_B64_LEN 44


bool pv_pin_format(const uint8_t sha[32], char out[PV_PIN_B64_LEN + 1]);

bool pv_pin_valid(const char *b64);
bool pv_pin_decode(const char *b64, uint8_t sha[32]);

bool pv_pin_curl(const char *b64, char *out, size_t n);



bool pv_host_ok(const char *host);
bool pv_port_ok(int port);

bool pv_req_path_ok(const char *path);

bool pv_hdr_value_ok(const char *v, size_t max);

bool pv_https_url(char *out, size_t n, const char *host, int port, const char *path);

#endif
