// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#ifndef PV_PROFILE_H
#define PV_PROFILE_H

#include <stdbool.h>
#include <stddef.h>

#define PV_MAX_PROFILES 16

typedef struct {
	char name[32], host[64];
	int  port;
	char tokenId[96];
	char secret[64];
	char pin[45];
	char user[64];
	bool askPassword;
	bool pbs;
} PvProfile;






typedef bool (*SealFn)(const char *plain, const char *ctx, char *outB64, size_t n);
typedef bool (*OpenFn)(const char *b64, const char *ctx, char *plain, size_t n);

bool profile_seal_ctx(const PvProfile *p, char *out, size_t n);


bool profile_qr_repins(const PvProfile *stored, const PvProfile *qr);

bool profile_same_server(const PvProfile *a, const PvProfile *b);


int  profile_qr_pin_conflict(const PvProfile *arr, int n, const PvProfile *qr);





bool profiles_save(const char *path, const PvProfile *p, int n, SealFn seal);



int  profiles_load(const char *path, PvProfile *p, int max, OpenFn open);



int  profiles_load_ex(const char *path, PvProfile *p, int max, OpenFn open, bool *upgrade);




bool profiles_quarantine(const char *path, long stamp, char *movedTo, size_t n);




bool profile_from_qr(const char *text, PvProfile *out);


bool profile_token_id_ok(const char *s);
bool profile_secret_ok(const char *s);
bool profile_name_ok(const char *s);

bool profile_valid(const PvProfile *p);


bool profile_auth_header(const PvProfile *p, char *out, size_t n);


void pv_wipe(void *p, size_t n);

#endif
