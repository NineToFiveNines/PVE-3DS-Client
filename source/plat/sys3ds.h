// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#pragma once
#include <stdbool.h>


typedef enum { SYS_O3DS, SYS_O3DSXL, SYS_2DS, SYS_N3DS, SYS_N3DSXL, SYS_N2DSXL, SYS_MODEL_COUNT } SysModel;
typedef struct {
	const char *name;
	bool isNew;
	bool has3D;
	bool hasCStick;
} SysModelInfo;

void sys_init(void);
void sys_exit(void);
SysModel sys_model(void);
const SysModelInfo *sys_model_info(void);
const SysModelInfo *sys_model_table(SysModel m);
bool sys_is_new3ds(void);
bool sys_has_3d(void);
bool sys_has_cstick(void);
const char *sys_model_name(void);
const char *sys_region_name(void);


int  sys_wifi_bars(void);
bool sys_battery(int *level, bool *charging);



const char *sys_language(void);

const char *sys_language_code(int cfgLanguage);
