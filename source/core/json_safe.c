// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "json_safe.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool pv_json_depth_ok(const char *buf, size_t len, int max)
{
	int depth = 0;
	bool inStr = false;
	for (size_t i = 0; i < len; i++) {
		char c = buf[i];
		if (inStr) {
			if (c == '\\') i++;
			else if (c == '"') inStr = false;
		} else if (c == '"') inStr = true;
		else if (c == '[' || c == '{') { if (++depth > max) return false; }
		else if ((c == ']' || c == '}') && depth > 0) depth--;
	}
	return true;
}

static void depth_error(json_error_t *err)
{
	if (!err) return;
	memset(err, 0, sizeof *err);
	snprintf(err->text, sizeof err->text, "nesting too deep");
}

json_t *pv_json_loadb(const char *buf, size_t len, json_error_t *err)
{
	if (!buf || !pv_json_depth_ok(buf, len, PV_JSON_MAX_DEPTH)) { depth_error(err); return NULL; }
	return json_loadb(buf, len, 0, err);
}

json_t *pv_json_loads(const char *s, json_error_t *err)
{
	return s ? pv_json_loadb(s, strlen(s), err) : NULL;
}

json_t *pv_json_load_file(const char *path, json_error_t *err)
{
	FILE *f = path ? fopen(path, "rb") : NULL;
	if (!f) return NULL;
	char *buf = malloc(PV_JSON_MAX_FILE + 1);
	size_t n = buf ? fread(buf, 1, PV_JSON_MAX_FILE + 1, f) : 0;
	bool bad = ferror(f) != 0 || n > PV_JSON_MAX_FILE;
	fclose(f);
	json_t *r = (buf && !bad) ? pv_json_loadb(buf, n, err) : NULL;
	free(buf);
	return r;
}
