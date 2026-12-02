// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z



#ifndef PVE_VIEW_H
#define PVE_VIEW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "pve_model.h"

typedef enum { PVF_ALL, PVF_RUNNING, PVF_STOPPED, PVF_CT, PVF_VM, PVF_COUNT } PvFilter;

#define PV_QUERY_MAX 32




bool pv_guest_match(const PvGuest *g, PvFilter f, const char *query, const char *node);



int  pv_guest_index(const PvCluster *c, PvFilter f, const char *query, const char *node, short *out, int max);


void pv_guest_counts(const PvCluster *c, const char *node, int *total, int *running);


int  pv_store_index(const PvCluster *c, const char *node, short *out, int max);

int  pv_store_index_unique(const PvCluster *c, short *out, int max);



void pv_fmt_bytes(uint64_t b, char *out, size_t n);

void pv_fmt_rate(double bytesPerSec, char *out, size_t n);

int  pv_pct(float frac);

void pv_fmt_uptime(uint32_t sec, char *out, size_t n);



void pv_fmt_clock(uint32_t t, int tzOffsetSec, uint32_t nowSrv, char *out, size_t n);


typedef enum { PV_AGE_NONE, PV_AGE_SEC, PV_AGE_MIN, PV_AGE_HOUR } PvAgeUnit;

PvAgeUnit pv_age_split(uint64_t ageMs, unsigned *value);

bool pv_is_stale(uint64_t ageMs, int periodMs);



double pv_counter_rate(uint64_t prev, uint64_t cur, uint64_t dtMs);

#endif
