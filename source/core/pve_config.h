// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z








#ifndef PVE_CONFIG_H
#define PVE_CONFIG_H

#include <stdbool.h>
#include <stddef.h>
#include "pve_model.h"

typedef enum {
	CF_TEXT,
	CF_INT,
	CF_MEM,
	CF_ENUM,
	CF_BOOL,
	CF_TAGS,
	CF_ORDER,
	CF_DEVICE
} CfType;

typedef enum { CFS_GENERAL, CFS_HARDWARE, CFS_COUNT } CfSection;

#define CF_FOR_QEMU 1u
#define CF_FOR_LXC  2u

typedef struct {
	const char *id;
	const char *keyQemu;
	const char *keyLxc;
	const char *label;
	CfSection   section;
	CfType      type;
	long        min, max, step;
	const char *const *choices;
	const char *const *choicesLxc;
	bool        restart;
	size_t      maxLen;
} CfField;

extern const CfField CF_FIELDS[];
extern const int     CF_FIELD_COUNT;

#define CF_MAX      16
#define CF_VAL_MAX  1024

typedef struct {
	char val[CF_VAL_MAX];
	char orig[CF_VAL_MAX];
	bool present;
	bool locked;
	bool conflict;
	char theirs[CF_VAL_MAX];
} CfValue;

typedef struct {
	PvType  type;
	int     idx[CF_MAX];
	int     n;
	CfValue v[CF_MAX];
	char    digest[64];
	char    startup[CF_VAL_MAX];
} CfEdit;


bool cf_load(CfEdit *e, PvType t, const char *json, size_t len, PvError *err);
const CfField *cf_field(const CfEdit *e, int i);
const char    *cf_key(const CfEdit *e, int i);



const char *cf_check(const CfEdit *e, int i, char *val, size_t cap);

bool cf_set(CfEdit *e, int i, const char *val, const char **err);

bool cf_step(CfEdit *e, int i, int dir);
bool cf_dirty(const CfEdit *e, int i);
int  cf_changes(const CfEdit *e);
void cf_revert(CfEdit *e, int i);
void cf_revert_all(CfEdit *e);


void cf_display(const CfEdit *e, int i, const char *val, char *out, size_t n);




bool cf_form(const CfEdit *e, char *out, size_t n);




void cf_rebase(CfEdit *mine, const CfEdit *fresh);
int  cf_conflicts(const CfEdit *e);

void cf_resolve(CfEdit *e, int i, bool keepMine);




int cf_pending(const char *cfgJson, size_t cfgLen, const char *curJson, size_t curLen, char keys[][24], int max);

#endif
