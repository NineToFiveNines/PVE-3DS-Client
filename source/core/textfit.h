// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z






#ifndef PV_TEXTFIT_H
#define PV_TEXTFIT_H

#include <stdbool.h>
#include <stdint.h>

#define TF_MAX_LINES 16


typedef float (*TfAdvance)(void *ctx, uint32_t cp, float px);

typedef struct {
	int   start[TF_MAX_LINES];
	int   len[TF_MAX_LINES];
	float w[TF_MAX_LINES];
	int   n;
	float px;
	float width;
	bool  fits;
} TfLayout;


int   tf_utf8(const char *s, uint32_t *cp);


void  tf_utf8_clip(char *s);

float tf_width(const char *s, int len, float px, TfAdvance adv, void *ctx);


int   tf_wrap(const char *s, float maxW, int maxLines, float px, TfAdvance adv, void *ctx, TfLayout *out);

bool  tf_fit(const char *s, float maxW, int maxLines, float px, TfAdvance adv, void *ctx, TfLayout *out);


bool  tf_fit_to(const char *s, float maxW, int maxLines, float px, float pxDown, TfAdvance adv, void *ctx, TfLayout *out);

float tf_line_h(const char *s, float px);
bool  tf_is_cjk(uint32_t cp);

#endif
