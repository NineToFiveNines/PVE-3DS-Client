// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "i18n.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>



typedef struct { const char *k, *v; int line; } Entry;

static int cmp_entry(const void *a, const void *b)
{
	const Entry *x = a, *y = b;
	int c = strcmp(x->k, y->k);
	return c ? c : (x->line > y->line) - (x->line < y->line);
}

static bool key_ok(const char *k)
{
	if (!*k) return false;
	for (; *k; k++)
		if (!((*k >= 'a' && *k <= 'z') || (*k >= '0' && *k <= '9') || *k == '_' || *k == '.')) return false;
	return true;
}


static bool utf8_ok(const char *s)
{
	const unsigned char *u = (const unsigned char *)s;
	while (*u) {
		unsigned c = *u;
		int len;
		unsigned cp;
		if (c < 0x80) {
			if (c < 0x20 && c != '\n') return false;
			u++;
			continue;
		}
		if ((c & 0xE0) == 0xC0) { len = 2; cp = c & 0x1F; }
		else if ((c & 0xF0) == 0xE0) { len = 3; cp = c & 0x0F; }
		else if ((c & 0xF8) == 0xF0) { len = 4; cp = c & 0x07; }
		else return false;
		for (int i = 1; i < len; i++) {
			if ((u[i] & 0xC0) != 0x80) return false;
			cp = (cp << 6) | (u[i] & 0x3F);
		}
		if ((len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) || (len == 4 && (cp < 0x10000 || cp > 0x10FFFF))) return false;
		if (cp >= 0xD800 && cp <= 0xDFFF) return false;
		u += len;
	}
	return true;
}

static char *trim(char *s, char *end)
{
	while (s < end && (*s == ' ' || *s == '\t')) s++;
	while (end > s && (end[-1] == ' ' || end[-1] == '\t')) end--;
	*end = 0;
	return s;
}

static void unescape(char *s)
{
	char *o = s;
	for (; *s; s++) {
		if (*s == '\\' && s[1] == 'n') { *o++ = '\n'; s++; }
		else if (*s == '\\' && s[1] == '\\') { *o++ = '\\'; s++; }
		else *o++ = *s;
	}
	*o = 0;
}

bool i18n_table_load(I18nTable *t, const char *path)
{
	memset(t, 0, sizeof *t);
	FILE *f = path ? fopen(path, "rb") : NULL;
	if (!f) return false;
	char *blob = malloc(I18N_MAX_FILE + 1);
	size_t len = blob ? fread(blob, 1, I18N_MAX_FILE + 1, f) : 0;
	bool tooBig = len > I18N_MAX_FILE, err = ferror(f) != 0;
	fclose(f);
	if (!blob || tooBig || err) { free(blob); return false; }
	blob[len] = 0;

	Entry *e = malloc(sizeof *e * I18N_MAX_KEYS);
	if (!e) { free(blob); return false; }
	int n = 0, line = 0;
	char *p = blob;
	if (len >= 3 && !memcmp(p, "\xEF\xBB\xBF", 3)) p += 3;
	while (*p && n < I18N_MAX_KEYS) {
		char *nl = strchr(p, '\n');
		char *end = nl ? nl : p + strlen(p);
		char *next = nl ? nl + 1 : end;
		if (end > p && end[-1] == '\r') end--;
		*end = 0;
		line++;
		char *s = p;
		p = next;
		while (*s == ' ' || *s == '\t') s++;
		if (!*s || *s == '#') continue;
		char *eq = strchr(s, '=');
		if (!eq) continue;
		char *k = trim(s, eq);
		char *v = trim(eq + 1, eq + 1 + strlen(eq + 1));
		if (!key_ok(k)) continue;
		unescape(v);
		if (!utf8_ok(v)) continue;
		e[n].k = k;
		e[n].v = v;
		e[n].line = line;
		n++;
	}
	qsort(e, (size_t)n, sizeof *e, cmp_entry);
	int u = 0;
	for (int i = 0; i < n; i++) {
		if (u > 0 && !strcmp(e[u - 1].k, e[i].k)) e[u - 1] = e[i];
		else e[u++] = e[i];
	}
	t->key = malloc(sizeof *t->key * (size_t)(u ? u : 1));
	t->val = malloc(sizeof *t->val * (size_t)(u ? u : 1));
	if (!t->key || !t->val) {
		free(e);
		free(blob);
		i18n_table_free(t);
		return false;
	}
	for (int i = 0; i < u; i++) { t->key[i] = e[i].k; t->val[i] = e[i].v; }
	free(e);
	t->blob = blob;
	t->n = u;
	return true;
}

void i18n_table_free(I18nTable *t)
{
	if (!t) return;
	free(t->blob);
	free((void *)t->key);
	free((void *)t->val);
	memset(t, 0, sizeof *t);
}

static int find(const I18nTable *t, const char *key)
{
	int lo = 0, hi = t->n - 1;
	while (lo <= hi) {
		int mid = (lo + hi) / 2, c = strcmp(t->key[mid], key);
		if (!c) return mid;
		if (c < 0) lo = mid + 1; else hi = mid - 1;
	}
	return -1;
}

const char *i18n_table_get(const I18nTable *t, const char *key)
{
	if (!t || !key || !t->n) return NULL;
	int i = find(t, key);
	return i < 0 ? NULL : t->val[i];
}

int i18n_table_count(const I18nTable *t) { return t ? t->n : 0; }
const char *i18n_table_key(const I18nTable *t, int i) { return t && i >= 0 && i < t->n ? t->key[i] : NULL; }





static bool signature(const char *s, char *sig, size_t cap)
{
	size_t o = 0;
	for (; *s; s++) {
		if (*s != '%') continue;
		s++;
		if (*s == '%') continue;
		while (*s && strchr("-+ #0'", *s)) s++;
		while (*s >= '0' && *s <= '9') s++;
		if (*s == '*') return false;
		if (*s == '.') {
			s++;
			if (*s == '*') return false;
			while (*s >= '0' && *s <= '9') s++;
		}
		char lenmod = 0;
		if (*s == 'h' || *s == 'l') {
			lenmod = *s;
			if (s[1] == *s) { lenmod = (char)(*s == 'l' ? 'q' : 'H'); s++; }
			s++;
		} else if (*s == 'z' || *s == 'j' || *s == 't' || *s == 'L') {
			lenmod = *s++;
		}
		char c = *s;
		if (!c || !strchr("diouxXeEfgGcsp", c)) return false;
		if (c == 'i') c = 'd';
		if (c == 'X' || c == 'o') c = 'x';
		if (c == 'E' || c == 'g' || c == 'G') c = 'f';
		if (c == 'u') c = 'x';
		if (o + 3 > cap) return false;
		if (lenmod) sig[o++] = lenmod;
		sig[o++] = c;
	}
	sig[o] = 0;
	return true;
}

bool i18n_same_format(const char *ref, const char *other)
{
	char a[64], b[64];
	if (!ref || !other) return false;
	return signature(ref, a, sizeof a) && signature(other, b, sizeof b) && !strcmp(a, b);
}



static I18nTable s_en, s_cur;
static char s_lang[8] = "en";


typedef struct { const char *v, *k; } Rev;
static Rev *s_rev;
static int  s_nRev;

static int cmp_rev(const void *a, const void *b)
{
	uintptr_t x = (uintptr_t)((const Rev *)a)->v, y = (uintptr_t)((const Rev *)b)->v;
	return (x > y) - (x < y);
}

static void rev_build(void)
{
	free(s_rev);
	s_nRev = 0;
	s_rev = malloc(sizeof *s_rev * (size_t)(s_en.n + s_cur.n + 1));
	if (!s_rev) return;
	for (int i = 0; i < s_en.n; i++) s_rev[s_nRev++] = (Rev){ s_en.val[i], s_en.key[i] };
	for (int i = 0; i < s_cur.n; i++)
		if (s_cur.val[i]) s_rev[s_nRev++] = (Rev){ s_cur.val[i], s_cur.key[i] };
	qsort(s_rev, (size_t)s_nRev, sizeof *s_rev, cmp_rev);
}

const char *i18n_key_of(const char *s)
{
	if (!s || !s_nRev) return NULL;
	Rev q = { s, NULL };
	const Rev *r = bsearch(&q, s_rev, (size_t)s_nRev, sizeof *s_rev, cmp_rev);
	return r ? r->k : NULL;
}

static bool lang_ok(const char *l)
{
	size_t n = l ? strlen(l) : 0;
	if (n < 2 || n > 3) return false;
	for (size_t i = 0; i < n; i++) if (l[i] < 'a' || l[i] > 'z') return false;
	return true;
}

bool i18n_init(const char *dir, const char *lang)
{
	char p[256];
	i18n_exit();
	if (!dir) return false;
	snprintf(p, sizeof p, "%s/en.txt", dir);
	bool en = i18n_table_load(&s_en, p);
	rev_build();
	if (!lang_ok(lang)) return false;
	if (!strcmp(lang, "en")) return en;
	snprintf(p, sizeof p, "%s/%s.txt", dir, lang);
	if (!i18n_table_load(&s_cur, p)) return false;

	for (int i = 0; i < s_cur.n; i++) {
		const char *ref = i18n_table_get(&s_en, s_cur.key[i]);
		if (ref && !i18n_same_format(ref, s_cur.val[i])) s_cur.val[i] = NULL;
		else if (!ref && !i18n_same_format("", s_cur.val[i])) s_cur.val[i] = NULL;
	}
	snprintf(s_lang, sizeof s_lang, "%s", lang);
	rev_build();
	return true;
}

void i18n_exit(void)
{
	free(s_rev);
	s_rev = NULL;
	s_nRev = 0;
	i18n_table_free(&s_cur);
	i18n_table_free(&s_en);
	snprintf(s_lang, sizeof s_lang, "en");
}

const char *i18n_lang(void) { return s_lang; }

const char *T(const char *key)
{
	if (!key) return "";
	const char *v = i18n_table_get(&s_cur, key);
	if (!v) v = i18n_table_get(&s_en, key);
	return v ? v : key;
}
