// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "ring.h"
#include <math.h>
#include <string.h>

void ring_reset(Ring *r)
{
	r->head = 0;
	r->n = 0;
}

void ring_push(Ring *r, float x)
{
	if (!isfinite(x)) x = 0.f;
	if (r->head < 0 || r->head >= RING_N) r->head = 0;
	r->v[r->head] = x;
	r->head = (r->head + 1) % RING_N;
	if (r->n < RING_N) r->n++;
}

int ring_copy(const Ring *r, float *out, int max)
{
	if (!r || !out || max <= 0) return 0;
	int n = r->n < 0 ? 0 : (r->n > RING_N ? RING_N : r->n);
	if (n > max) n = max;
	int start = r->head - n;
	if (start < 0) start += RING_N;
	for (int i = 0; i < n; i++) out[i] = r->v[(start + i) % RING_N];
	return n;
}



#define MAP_N 1024

static unsigned map_hash(int vmid) { return ((unsigned)vmid * 2654435761u) & (MAP_N - 1); }

void ringset_init(RingSet *s)
{
	for (int k = 0; k < PV_MAX_GUESTS; k++) {
		ring_reset(&s->cpu[k]);
		ring_reset(&s->mem[k]);
		s->slotVmid[k] = 0;
		s->guestSlot[k] = -1;
	}
	s->n = 0;
}

static void slot_clear(RingSet *s, int k)
{
	s->slotVmid[k] = 0;
	ring_reset(&s->cpu[k]);
	ring_reset(&s->mem[k]);
}

void ringset_update(RingSet *s, const PvCluster *c)
{
	short map[MAP_N];
	bool claimed[PV_MAX_GUESTS];
	memset(map, 0, sizeof map);
	memset(claimed, 0, sizeof claimed);

	for (int k = 0; k < PV_MAX_GUESTS; k++) {
		if (!s->slotVmid[k]) continue;
		unsigned h = map_hash(s->slotVmid[k]);
		while (map[h]) h = (h + 1) & (MAP_N - 1);
		map[h] = (short)(k + 1);
	}

	int n = c->nGuests < 0 ? 0 : (c->nGuests > PV_MAX_GUESTS ? PV_MAX_GUESTS : c->nGuests);


	for (int i = 0; i < n; i++) {
		int vmid = c->guests[i].vmid;
		s->guestSlot[i] = -1;
		if (vmid <= 0) continue;
		for (unsigned h = map_hash(vmid); map[h]; h = (h + 1) & (MAP_N - 1)) {
			int k = map[h] - 1;
			if (s->slotVmid[k] == vmid && !claimed[k]) {
				claimed[k] = true;
				s->guestSlot[i] = (short)k;
				break;
			}
		}
	}

	for (int k = 0; k < PV_MAX_GUESTS; k++)
		if (s->slotVmid[k] && !claimed[k]) slot_clear(s, k);

	int next = 0;
	for (int i = 0; i < n; i++) {
		if (s->guestSlot[i] >= 0) continue;
		while (next < PV_MAX_GUESTS && claimed[next]) next++;
		if (next >= PV_MAX_GUESTS) break;
		slot_clear(s, next);
		s->slotVmid[next] = c->guests[i].vmid > 0 ? c->guests[i].vmid : -1;
		claimed[next] = true;
		s->guestSlot[i] = (short)next;
	}

	for (int i = 0; i < n; i++) {
		int k = s->guestSlot[i];
		if (k < 0) continue;
		const PvGuest *g = &c->guests[i];
		float cpu = g->cpu < 0.f ? 0.f : g->cpu;
		float mem = g->maxmem ? (float)((double)g->mem / (double)g->maxmem) : 0.f;
		ring_push(&s->cpu[k], cpu);
		ring_push(&s->mem[k], mem);
	}
	for (int i = n; i < PV_MAX_GUESTS; i++) s->guestSlot[i] = -1;
	s->n = n;
}

int ringset_slot(const RingSet *s, int i)
{
	if (!s || i < 0 || i >= s->n) return -1;
	return s->guestSlot[i];
}
