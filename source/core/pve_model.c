// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "json_safe.h"
#include "pve_model.h"

#include <ctype.h>
#include <jansson.h>
#include <string.h>


static void copy_utf8(char *dst, size_t n, const char *src)
{
	if (!src) src = "";
	size_t l = strlen(src);
	if (l >= n) {
		l = n - 1;
		while (l > 0 && ((unsigned char)src[l] & 0xC0) == 0x80) l--;
	}
	memcpy(dst, src, l);
	dst[l] = 0;
}


static bool copy_id(char *dst, size_t n, const char *src)
{
	if (!src) src = "";
	size_t l = strlen(src);
	if (l >= n) { dst[0] = 0; return false; }
	memcpy(dst, src, l + 1);
	return true;
}

static const char *jstr(const json_t *o, const char *k)
{
	const json_t *v = json_object_get(o, k);
	return json_is_string(v) ? json_string_value(v) : "";
}

static double jnum(const json_t *o, const char *k)
{
	const json_t *v = json_object_get(o, k);
	if (json_is_number(v)) return json_number_value(v);
	if (json_is_boolean(v)) return json_is_true(v) ? 1.0 : 0.0;
	return 0.0;
}

static uint64_t ju64(const json_t *o, const char *k)
{
	double d = jnum(o, k);
	return d <= 0.0 ? 0 : (d >= 1.8e19 ? UINT64_MAX : (uint64_t)d);
}


static float jcpu(const json_t *o)
{
	double d = jnum(o, "cpu");
	return d < 0.0 ? 0.f : (d > 1000.0 ? 1000.f : (float)d);
}

static int jint(const json_t *o, const char *k)
{
	double d = jnum(o, k);
	return d < -2e9 ? -2000000000 : (d > 2e9 ? 2000000000 : (int)d);
}

static void set_err(PvError *e, int http, const char *code, const char *text)
{
	if (!e) return;
	e->http = http;
	copy_utf8(e->code, sizeof e->code, code);
	copy_utf8(e->text, sizeof e->text, text);
}

static void add_node(PvCluster *c, const json_t *o)
{
	if (c->nNodes >= PV_MAX_NODES || !*jstr(o, "node")) return;
	PvNode *n = &c->nodes[c->nNodes];
	memset(n, 0, sizeof *n);
	if (!copy_id(n->node, sizeof n->node, jstr(o, "node"))) return;
	c->nNodes++;
	n->online = !strcmp(jstr(o, "status"), "online");
	n->cpu = jcpu(o);
	n->maxcpu = jint(o, "maxcpu");
	n->mem = ju64(o, "mem");
	n->maxmem = ju64(o, "maxmem");
	n->disk = ju64(o, "disk");
	n->maxdisk = ju64(o, "maxdisk");
	n->uptime = (uint32_t)ju64(o, "uptime");
}

static void add_guest(PvCluster *c, const json_t *o, PvType t)
{
	int vmid = jint(o, "vmid");
	if (vmid < 1 || c->nGuests >= PV_MAX_GUESTS) return;
	PvGuest *g = &c->guests[c->nGuests];
	memset(g, 0, sizeof *g);

	if (!copy_id(g->node, sizeof g->node, jstr(o, "node")) ||
	    !copy_id(g->status, sizeof g->status, jstr(o, "status")) ||
	    !copy_id(g->lock, sizeof g->lock, jstr(o, "lock")))
		return;
	c->nGuests++;
	g->vmid = vmid;
	g->type = t;
	copy_utf8(g->name, sizeof g->name, jstr(o, "name"));
	copy_utf8(g->tags, sizeof g->tags, jstr(o, "tags"));
	g->template_ = jnum(o, "template") != 0.0;
	g->cpu = jcpu(o);
	g->maxcpu = jint(o, "maxcpu");
	g->mem = ju64(o, "mem");
	g->maxmem = ju64(o, "maxmem");
	g->disk = ju64(o, "disk");
	g->maxdisk = ju64(o, "maxdisk");
	g->netin = ju64(o, "netin");
	g->netout = ju64(o, "netout");
	g->diskread = ju64(o, "diskread");
	g->diskwrite = ju64(o, "diskwrite");
	g->uptime = (uint32_t)ju64(o, "uptime");
}

static void add_store(PvCluster *c, const json_t *o)
{
	if (c->nStores >= PV_MAX_STORES || !*jstr(o, "storage")) return;
	PvStore *s = &c->stores[c->nStores];
	memset(s, 0, sizeof *s);
	if (!copy_id(s->id, sizeof s->id, jstr(o, "storage")) ||
	    !copy_id(s->node, sizeof s->node, jstr(o, "node")) ||
	    !copy_id(s->type, sizeof s->type, jstr(o, "plugintype")))
		return;
	c->nStores++;
	copy_utf8(s->content, sizeof s->content, jstr(o, "content"));
	s->shared = jnum(o, "shared") != 0.0;
	s->active = !strcmp(jstr(o, "status"), "available");
	s->used = ju64(o, "disk");
	s->total = ju64(o, "maxdisk");
}

bool pv_parse_resources(const char *json, size_t len, PvCluster *out, PvError *err)
{
	if (!out) return false;
	memset(out, 0, sizeof *out);
	if (!json || len == 0) {
		set_err(err, 0, "server", "empty answer");
		return false;
	}
	json_t *root = pv_json_loadb(json, len, NULL);
	if (!root) {
		set_err(err, 0, "server", "invalid JSON");
		return false;
	}
	const json_t *data = json_is_object(root) ? json_object_get(root, "data") : NULL;
	if (!json_is_array(data)) {
		json_decref(root);
		set_err(err, 0, "server", "unexpected answer");
		return false;
	}
	size_t i;
	json_t *it;
	json_array_foreach(data, i, it) {
		if (!json_is_object(it)) continue;
		const char *ty = jstr(it, "type");
		if (!strcmp(ty, "qemu")) add_guest(out, it, PV_QEMU);
		else if (!strcmp(ty, "lxc")) add_guest(out, it, PV_LXC);
		else if (!strcmp(ty, "node")) add_node(out, it);
		else if (!strcmp(ty, "storage")) add_store(out, it);
	}
	json_decref(root);
	return true;
}

static bool has_lock_word(const char *s)
{
	for (; *s; s++) {
		if (strlen(s) >= 4 && tolower((unsigned char)s[0]) == 'l' && tolower((unsigned char)s[1]) == 'o' &&
		    tolower((unsigned char)s[2]) == 'c' && tolower((unsigned char)s[3]) == 'k')
			return true;
	}
	return false;
}

bool pv_parse_error(int http, const char *body, PvError *err)
{
	if (!err) return false;
	char msg[160] = "";
	bool got = false;
	if (body && *body) {
		json_t *root = pv_json_loads(body, NULL);
		if (root) {
			const json_t *m = json_is_object(root) ? json_object_get(root, "message") : NULL;
			if (json_is_string(m)) {
				copy_utf8(msg, sizeof msg, json_string_value(m));
				got = true;
			}
			json_decref(root);
		}
	}

	size_t l = strlen(msg);
	while (l > 0 && (msg[l - 1] == '\n' || msg[l - 1] == '\r' || msg[l - 1] == ' ')) msg[--l] = 0;
	const char *code = "server";
	if (http == 401) code = "auth";
	else if (http == 403) code = "permission";
	else if (has_lock_word(msg)) code = "locked";
	else if (http == 404) code = "not_found";
	set_err(err, http, code, msg);
	return got;
}
