// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z








#ifndef PV_I18N_H
#define PV_I18N_H

#include <stdbool.h>

#define I18N_MAX_FILE  (96 * 1024)
#define I18N_MAX_KEYS  1024

typedef struct {
	char *blob;
	const char **key, **val;
	int n;
} I18nTable;


bool i18n_table_load(I18nTable *t, const char *path);
void i18n_table_free(I18nTable *t);
const char *i18n_table_get(const I18nTable *t, const char *key);
int i18n_table_count(const I18nTable *t);
const char *i18n_table_key(const I18nTable *t, int i);



bool i18n_same_format(const char *ref, const char *other);




bool i18n_init(const char *dir, const char *lang);
void i18n_exit(void);
const char *i18n_lang(void);


const char *i18n_key_of(const char *s);


const char *T(const char *key);

#endif
