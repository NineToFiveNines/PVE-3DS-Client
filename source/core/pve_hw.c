// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "pve_hw.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "json_safe.h"
#include "pve_paths.h"

const char *const HW_BUSES[] = { "scsi", "virtio", "sata", "ide", NULL };
const char *const HW_NIC_MODELS[] = { "virtio", "e1000", "rtl8139", "vmxnet3", NULL };

static const struct { const char *prefix; int max; } BUS_MAX[] = {
	{ "scsi", 30 }, { "virtio", 15 }, { "sata", 5 }, { "ide", 3 }, { "mp", 255 }, { "net", 31 }, { "unused", 255 },
};

#define GIB (1024ull * 1024ull * 1024ull)




static void opt_get(const char *list, const char *k, char *out, size_t cap)
{
	size_t kl = strlen(k);
	out[0] = 0;
	const char *p = list;
	while (p && *p) {
		const char *end = strchr(p, ',');
		size_t l = end ? (size_t)(end - p) : strlen(p);
		if (l > kl && !strncmp(p, k, kl) && p[kl] == '=') {
			size_t vl = l - kl - 1;
			if (vl >= cap) vl = cap - 1;
			memcpy(out, p + kl + 1, vl);
			out[vl] = 0;
			return;
		}
		p = end ? end + 1 : NULL;
	}
}

static uint64_t parse_size(const char *s)
{
	char *end;
	double v = strtod(s, &end);
	if (end == s || v < 0) return 0;
	switch (toupper((unsigned char)*end)) {
	case 'T': return (uint64_t)(v * 1024.0 * (double)GIB);
	case 'G': return (uint64_t)(v * (double)GIB);
	case 'M': return (uint64_t)(v * 1024.0 * 1024.0);
	case 'K': return (uint64_t)(v * 1024.0);
	default:  return (uint64_t)v;
	}
}

int hw_gib(uint64_t bytes) { return (int)((bytes + GIB / 2) / GIB); }

static bool has_prefix_index(const char *key, const char *prefix)
{
	size_t l = strlen(prefix);
	if (strncmp(key, prefix, l) || !key[l]) return false;
	for (const char *p = key + l; *p; p++)
		if (!isdigit((unsigned char)*p)) return false;
	return true;
}

static void fill_disk(HwDev *d, const char *raw)
{

	const char *comma = strchr(raw, ',');
	size_t vl = comma ? (size_t)(comma - raw) : strlen(raw);
	if (vl >= sizeof d->vol) { vl = sizeof d->vol - 1; d->tooLong = true; }
	memcpy(d->vol, raw, vl);
	d->vol[vl] = 0;
	const char *colon = strchr(d->vol, ':');
	if (colon) snprintf(d->storage, sizeof d->storage, "%.*s", (int)(colon - d->vol), d->vol);
	char v[32];
	opt_get(raw, "size", v, sizeof v);
	d->size = v[0] ? parse_size(v) : 0;
	opt_get(raw, "mp", d->mount, sizeof d->mount);
	char media[16];
	opt_get(raw, "media", media, sizeof media);
	if (!strcmp(media, "cdrom") || !strcmp(d->vol, "cdrom") || !strcmp(d->vol, "none")) d->kind = HW_CDROM;
}

static void fill_nic(HwDev *d, PvType t, const char *raw)
{
	d->kind = HW_NIC;
	char v[32];
	opt_get(raw, "bridge", d->bridge, sizeof d->bridge);
	opt_get(raw, "tag", v, sizeof v);
	d->tag = atoi(v);
	opt_get(raw, "firewall", v, sizeof v);
	d->firewall = !strcmp(v, "1");
	if (t == PV_LXC) {
		opt_get(raw, "type", d->model, sizeof d->model);
		opt_get(raw, "hwaddr", d->mac, sizeof d->mac);
		return;
	}

	for (int i = 0; HW_NIC_MODELS[i]; i++) {
		char m[24];
		opt_get(raw, HW_NIC_MODELS[i], m, sizeof m);
		size_t ml = strlen(HW_NIC_MODELS[i]);
		if (m[0] || (!strncmp(raw, HW_NIC_MODELS[i], ml) && (raw[ml] == ',' || !raw[ml]))) {
			snprintf(d->model, sizeof d->model, "%s", HW_NIC_MODELS[i]);
			snprintf(d->mac, sizeof d->mac, "%s", m);
			return;
		}
	}
	const char *eq = strchr(raw, '='), *comma = strchr(raw, ',');
	if (eq && (!comma || eq < comma)) snprintf(d->model, sizeof d->model, "%.*s", (int)(eq - raw), raw);
}

static int kind_rank(HwKind k) { return k == HW_DISK || k == HW_CDROM ? 0 : k == HW_UNUSED ? 1 : 2; }

static int cmp_dev(const void *a, const void *b)
{
	const HwDev *x = a, *y = b;
	int r = kind_rank(x->kind) - kind_rank(y->kind);
	if (r) return r;
	if (!strcmp(x->key, "rootfs")) return -1;
	if (!strcmp(y->key, "rootfs")) return 1;

	size_t px = strcspn(x->key, "0123456789"), py = strcspn(y->key, "0123456789");
	int c = strncmp(x->key, y->key, px < py ? px : py);
	if (c || px != py) return c ? c : (int)px - (int)py;
	return atoi(x->key + px) - atoi(y->key + py);
}

int hw_list(const char *json, size_t len, PvType t, HwDev *out, int max)
{
	json_t *root = json && len ? pv_json_loadb(json, len, NULL) : NULL;
	json_t *d = json_is_object(root) ? json_object_get(root, "data") : NULL;
	if (!json_is_object(d)) { json_decref(root); return -1; }
	int n = 0;
	const char *k;
	json_t *v;
	json_object_foreach(d, k, v) {
		if (n >= max || !json_is_string(v) || strlen(k) >= sizeof out[0].key) continue;
		const char *raw = json_string_value(v);
		HwDev dev;
		memset(&dev, 0, sizeof dev);
		snprintf(dev.key, sizeof dev.key, "%s", k);
		snprintf(dev.raw, sizeof dev.raw, "%s", raw);
		dev.tooLong = strlen(raw) >= sizeof dev.raw;
		bool disk = t == PV_LXC ? (!strcmp(k, "rootfs") || has_prefix_index(k, "mp"))
		                        : (has_prefix_index(k, "scsi") || has_prefix_index(k, "virtio") ||
		                           has_prefix_index(k, "sata") || has_prefix_index(k, "ide"));
		if (disk) { dev.kind = HW_DISK; fill_disk(&dev, raw); }
		else if (has_prefix_index(k, "unused")) { dev.kind = HW_UNUSED; fill_disk(&dev, raw); }
		else if (has_prefix_index(k, "net")) fill_nic(&dev, t, raw);
		else continue;
		out[n++] = dev;
	}
	json_decref(root);
	qsort(out, (size_t)n, sizeof out[0], cmp_dev);
	return n;
}

int hw_find(const HwDev *devs, int n, const HwDev *pin)
{
	if (!devs || !pin || !pin->key[0]) return -1;
	for (int i = 0; i < n; i++) {
		const HwDev *d = &devs[i];
		if (d->kind != pin->kind || strcmp(d->key, pin->key) || strcmp(d->vol, pin->vol) || d->tooLong != pin->tooLong) continue;
		if (d->kind == HW_NIC && strcmp(d->raw, pin->raw)) continue;
		return i;
	}
	return -1;
}

bool hw_free_key(const HwDev *devs, int n, const char *prefix, char *out, size_t cap)
{
	int max = 0;
	for (size_t i = 0; i < sizeof BUS_MAX / sizeof BUS_MAX[0]; i++)
		if (!strcmp(BUS_MAX[i].prefix, prefix)) max = BUS_MAX[i].max;
	for (int idx = 0; idx <= max; idx++) {
		char k[16];
		snprintf(k, sizeof k, "%s%d", prefix, idx);
		bool used = false;
		for (int i = 0; i < n && !used; i++) used = !strcmp(devs[i].key, k);
		if (!used) {
			if ((size_t)snprintf(out, cap, "%s", k) >= cap) return false;
			return true;
		}
	}
	return false;
}



const char *hw_check_storage(const char *id)
{
	return id && pv_safe_id(id, 47) ? NULL : "hwe.err.storage";
}

const char *hw_check_bridge(const char *name)
{
	if (!name || !*name || strlen(name) > 15) return "hwe.err.bridge";
	for (const char *p = name; *p; p++)
		if (!isalnum((unsigned char)*p) && *p != '_' && *p != '.' && *p != '-') return "hwe.err.bridge";
	return NULL;
}

const char *hw_check_mount(const char *path)
{
	if (!path || path[0] != '/' || strlen(path) > 60 || !strcmp(path, "/")) return "hwe.err.mount";
	for (const char *p = path; *p; p++)
		if (*p == ',' || *p == '=' || *p == ' ' || *p == ';' || (unsigned char)*p < 0x21) return "hwe.err.mount";
	if (strstr(path, "/..")) return "hwe.err.mount";
	return NULL;
}

static bool appendf(char *out, size_t cap, const char *fmt, const char *a, const char *b)
{
	size_t l = strlen(out);
	int w = snprintf(out + l, cap - l, fmt, a, b);
	return w >= 0 && (size_t)w < cap - l;
}


static bool kv_body(char *out, size_t cap, const char *key, const char *value)
{
	char enc[768];
	if (!pv_url_enc(value, enc, sizeof enc)) return false;
	out[0] = 0;
	return appendf(out, cap, "%s=%s", key, enc);
}



bool hw_add_disk(PvType t, const HwDev *devs, int n, const char *bus, const char *storage, int sizeGiB,
                 const char *mount, char *out, size_t cap, const char **err)
{
	const char *e = NULL;
	if (!out || cap < 2) e = "hwe.err.value";
	else if ((e = hw_check_storage(storage))) {}
	else if (sizeGiB < 1 || sizeGiB > 65536) e = "hwe.err.size";
	else if (t == PV_LXC && (e = hw_check_mount(mount))) {}
	if (!e && t != PV_LXC) {
		bool ok = false;
		for (int i = 0; bus && HW_BUSES[i]; i++) ok |= !strcmp(bus, HW_BUSES[i]);
		if (!ok) e = "hwe.err.value";
	}
	char key[16], val[160];
	if (!e && !hw_free_key(devs, n, t == PV_LXC ? "mp" : bus, key, sizeof key)) e = "hwe.err.full";
	if (!e) {
		int w = t == PV_LXC ? snprintf(val, sizeof val, "%s:%d,mp=%s", storage, sizeGiB, mount)
		                    : snprintf(val, sizeof val, "%s:%d", storage, sizeGiB);
		if (w < 0 || (size_t)w >= sizeof val || !kv_body(out, cap, key, val)) e = "hwe.err.value";
	}
	if (err) *err = e;
	return !e;
}

bool hw_resize(const HwDev *d, int newGiB, char *out, size_t cap, const char **err)
{
	const char *e = NULL;
	if (!d || d->kind != HW_DISK || !out) e = "hwe.err.value";
	else if (!d->size) e = "hwe.err.size_unknown";
	else if (newGiB < 1 || newGiB > 65536) e = "hwe.err.size";
	else if ((uint64_t)newGiB * GIB <= d->size) e = "hwe.err.shrink";
	if (!e) {
		char sz[16];
		snprintf(sz, sizeof sz, "%dG", newGiB);
		out[0] = 0;
		if (!appendf(out, cap, "disk=%s&size=%s", d->key, sz)) e = "hwe.err.value";
	}
	if (err) *err = e;
	return !e;
}

bool hw_detach(const HwDev *d, char *out, size_t cap, const char **err)
{
	const char *e = NULL;
	if (!d || !out) e = "hwe.err.value";
	else if (!strcmp(d->key, "rootfs")) e = "hwe.err.rootfs";
	if (!e) {
		out[0] = 0;
		if (!appendf(out, cap, "delete=%s%s", d->key, "")) e = "hwe.err.value";
	}
	if (err) *err = e;
	return !e;
}



static bool keep_other(const char *raw, PvType t, char *out, size_t cap)
{
	static const char *const SET_VM[] = { "bridge", "tag", "firewall", NULL };
	static const char *const SET_CT[] = { "bridge", "tag", "firewall", "hwaddr", NULL };
	const char *const *set = t == PV_LXC ? SET_CT : SET_VM;
	out[0] = 0;
	const char *p = raw;
	bool first = true;
	while (p && *p) {
		const char *end = strchr(p, ',');
		size_t l = end ? (size_t)(end - p) : strlen(p);
		bool drop = false;
		if (first && t != PV_LXC) drop = true;
		for (int i = 0; set[i] && !drop; i++) {
			size_t kl = strlen(set[i]);
			drop = l > kl && !strncmp(p, set[i], kl) && p[kl] == '=';
		}
		size_t o = strlen(out);
		if (!drop) {
			if (o + l + 2 >= cap) return false;
			if (o) out[o++] = ',';
			memcpy(out + o, p, l);
			out[o + l] = 0;
		}
		first = false;
		p = end ? end + 1 : NULL;
	}
	return true;
}

bool hw_nic(PvType t, const HwDev *existing, const HwDev *devs, int n, const HwNic *s, char *out, size_t cap,
            const char **err)
{
	const char *e = NULL;
	if (!s || !out || cap < 2) e = "hwe.err.value";
	else if ((e = hw_check_bridge(s->bridge))) {}
	else if (s->tag < 0 || s->tag > 4094) e = "hwe.err.tag";
	if (!e && t != PV_LXC) {
		bool ok = false;
		for (int i = 0; HW_NIC_MODELS[i]; i++) ok |= !strcmp(s->model, HW_NIC_MODELS[i]);
		if (!ok) e = "hwe.err.value";
	}
	char key[16];
	if (!e) {
		if (existing) snprintf(key, sizeof key, "%s", existing->key);
		else if (!hw_free_key(devs, n, "net", key, sizeof key)) e = "hwe.err.full";
	}
	if (!e && existing && existing->tooLong) e = "hwe.err.long";
	char val[640], other[sizeof existing->raw] = "", tail[64] = "";
	if (!e && existing && !keep_other(existing->raw, t, other, sizeof other)) e = "hwe.err.long";
	if (!e) {
		if (s->tag) snprintf(tail, sizeof tail, ",tag=%d", s->tag);
		if (s->firewall) strncat(tail, ",firewall=1", sizeof tail - strlen(tail) - 1);
		int w;
		if (t == PV_LXC) {
			char mac[40] = "";
			if (existing && existing->mac[0] && !s->newMac) snprintf(mac, sizeof mac, ",hwaddr=%s", existing->mac);
			if (existing)
				w = snprintf(val, sizeof val, "%s,bridge=%s%s%s", other, s->bridge, mac, tail);
			else
				w = snprintf(val, sizeof val, "name=eth%s,bridge=%s,ip=dhcp,type=veth%s", key + 3, s->bridge, tail);
		} else {
			char model[48];
			if (existing && existing->mac[0] && !s->newMac) snprintf(model, sizeof model, "%s=%s", s->model, existing->mac);
			else snprintf(model, sizeof model, "%s", s->model);
			w = snprintf(val, sizeof val, "%s,bridge=%s%s%s%s", model, s->bridge, tail, other[0] ? "," : "", other);
		}
		if (w < 0 || (size_t)w >= sizeof val || !kv_body(out, cap, key, val)) e = "hwe.err.value";
	}
	if (err) *err = e;
	return !e;
}

bool hw_with_digest(char *out, size_t cap, const char *digest)
{
	if (!out || !digest || !*digest || !pv_safe_id(digest, 63)) return false;
	return appendf(out, cap, "&digest=%s%s", digest, "");
}
