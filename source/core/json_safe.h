// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z




#ifndef PV_JSON_SAFE_H
#define PV_JSON_SAFE_H

#include <jansson.h>
#include <stdbool.h>
#include <stddef.h>

#define PV_JSON_MAX_DEPTH 64
#define PV_JSON_MAX_FILE  (1024 * 1024)


bool    pv_json_depth_ok(const char *buf, size_t len, int max);
json_t *pv_json_loadb(const char *buf, size_t len, json_error_t *err);
json_t *pv_json_loads(const char *s, json_error_t *err);
json_t *pv_json_load_file(const char *path, json_error_t *err);

#endif
