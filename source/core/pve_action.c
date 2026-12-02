// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "pve_action.h"

#include <stdio.h>
#include <string.h>

int pv_action_confirm_level(PvAction a)
{
	return a == PVA_STOP || a == PVA_ROLLBACK || a == PVA_DELETE || a == PVA_SNAPDEL ? 2 : 1;
}

bool pv_action_needs_vmid(PvAction a) { return a == PVA_DELETE; }

bool pv_action_offered(PvAction a, PvType t, const char *status, bool isTemplate, int nNodes)
{
	bool run = status && !strcmp(status, "running");
	if (isTemplate) return a == PVA_BACKUP || a == PVA_DELETE || (a == PVA_MIGRATE && nNodes >= 2);
	switch (a) {
	case PVA_START:    return !run;
	case PVA_SHUTDOWN: case PVA_REBOOT: case PVA_STOP: return run;
	case PVA_SUSPEND:  case PVA_RESUME: return run && t == PV_QEMU;
	case PVA_SNAPSHOT: case PVA_ROLLBACK: case PVA_BACKUP: case PVA_SNAPDEL: return true;
	case PVA_MIGRATE:  return nNodes >= 2;
	case PVA_DELETE:   return !run;
	default:           return false;
	}
}

bool pv_pause_offered(PvAction a, const char *q)
{
	if (a != PVA_SUSPEND && a != PVA_RESUME) return true;
	if (!q || !*q) return true;
	bool paused = !strcmp(q, "paused");
	return a == PVA_RESUME ? paused : !paused;
}

PvRecheck pv_guest_recheck(const PvCluster *c, const PvGuestRef *ref, PvAction a)
{
	if (!c || !ref) return PV_RECHECK_GONE;
	int n = c->nGuests < 0 ? 0 : (c->nGuests > PV_MAX_GUESTS ? PV_MAX_GUESTS : c->nGuests);
	const PvGuest *g = NULL;
	for (int i = 0; i < n && !g; i++)
		if (c->guests[i].vmid == ref->vmid) g = &c->guests[i];
	if (!g) return PV_RECHECK_GONE;
	if (g->type != ref->type || strcmp(g->node, ref->node) || strcmp(g->name, ref->name)) return PV_RECHECK_CHANGED;
	bool run = !strcmp(g->status, "running");
	if (a == PVA_MIGRATE && run != ref->running) return PV_RECHECK_CHANGED;
	if (!pv_action_offered(a, g->type, g->status, g->template_, c->nNodes)) return PV_RECHECK_NOT_OFFERED;
	return PV_RECHECK_OK;
}



void tt_init(PvTracker *k)
{
	if (k) memset(k, 0, sizeof *k);
}

int tt_add(PvTracker *k, const char *upid, PvAction a, int vmid, const char *name, uint64_t now)
{
	if (!k || !pv_upid_parse_any(upid, NULL, NULL)) return -1;
	int slot = -1;
	for (int i = 0; i < PV_TRACK_MAX; i++)
		if (k->t[i].used && !strcmp(k->t[i].upid, upid)) return i;
	for (int i = 0; i < PV_TRACK_MAX && slot < 0; i++)
		if (!k->t[i].used) slot = i;
	if (slot < 0)
		for (int i = 0; i < PV_TRACK_MAX; i++)
			if (k->t[i].done && (slot < 0 || k->t[i].doneMs < k->t[slot].doneMs)) slot = i;
	if (slot < 0) return -1;
	PvTrack *t = &k->t[slot];
	memset(t, 0, sizeof *t);
	t->used = true;
	snprintf(t->upid, sizeof t->upid, "%s", upid);
	snprintf(t->name, sizeof t->name, "%s", name ? name : "");
	t->act = a;
	t->vmid = vmid;
	t->state = PVT_RUNNING;
	t->addedMs = now;
	t->nextMs = now;
	return slot;
}

int tt_due(PvTracker *k, uint64_t now)
{
	if (!k) return -1;
	for (int i = 0; i < PV_TRACK_MAX; i++) {
		PvTrack *t = &k->t[i];
		if (!t->used || t->done) continue;
		if (t->seq && now - t->askedMs > PV_TRACK_WAIT_MS) tt_on_status(k, i, NULL, now);
	}
	int best = -1;
	for (int i = 0; i < PV_TRACK_MAX; i++) {
		const PvTrack *t = &k->t[i];
		if (!t->used || t->done || t->seq || now < t->nextMs) continue;
		if (best < 0 || t->nextMs < k->t[best].nextMs) best = i;
	}
	return best;
}

void tt_sent(PvTracker *k, int i, int seq, uint64_t now)
{
	if (!k || i < 0 || i >= PV_TRACK_MAX || !k->t[i].used) return;
	k->t[i].seq = seq;
	k->t[i].askedMs = now;
	if (!seq) k->t[i].nextMs = now + PV_TRACK_POLL_MS;
}

int tt_find_seq(const PvTracker *k, int seq)
{
	if (!k || seq <= 0) return -1;
	for (int i = 0; i < PV_TRACK_MAX; i++)
		if (k->t[i].used && !k->t[i].done && k->t[i].seq == seq) return i;
	return -1;
}

bool tt_on_status(PvTracker *k, int i, const PvTaskStatus *st, uint64_t now)
{
	if (!k || i < 0 || i >= PV_TRACK_MAX) return false;
	PvTrack *t = &k->t[i];
	if (!t->used || t->done) return false;
	t->seq = 0;
	if (!st) {
		t->fails++;
		if (t->fails >= PV_TRACK_GIVEUP) {
			t->done = t->lost = true;
			t->doneMs = now;
			t->state = PVT_ERROR;
			t->exitstatus[0] = 0;
			return true;
		}
		int f = t->fails > 5 ? 5 : t->fails;
		t->nextMs = now + (uint64_t)PV_TRACK_POLL_MS * (uint64_t)f;
		return false;
	}
	t->fails = 0;
	if (st->running) {
		t->nextMs = now + PV_TRACK_POLL_MS;
		return false;
	}
	t->done = true;
	t->doneMs = now;
	t->state = st->state == PVT_RUNNING ? PVT_ERROR : st->state;
	snprintf(t->exitstatus, sizeof t->exitstatus, "%s", st->exitstatus);
	return true;
}

int tt_running(const PvTracker *k)
{
	int n = 0;
	if (k)
		for (int i = 0; i < PV_TRACK_MAX; i++) n += k->t[i].used && !k->t[i].done;
	return n;
}

int tt_order(const PvTracker *k, int idx[PV_TRACK_MAX])
{
	int n = 0;
	if (!k || !idx) return 0;
	for (int i = 0; i < PV_TRACK_MAX; i++) {
		if (!k->t[i].used) continue;
		int j = n++;
		while (j > 0 && k->t[idx[j - 1]].addedMs < k->t[i].addedMs) { idx[j] = idx[j - 1]; j--; }
		idx[j] = i;
	}
	return n;
}
