// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#pragma once
#include <citro2d.h>
#include <stdbool.h>
#include "gfx_ids.h"
#include "theme.h"
#include "typescale.h"




extern u32 g_col[TC_COUNT];
#define COL_BG        g_col[TC_BG]
#define COL_BG2       g_col[TC_BG2]
#define COL_PANEL     g_col[TC_PANEL]
#define COL_PANEL_HI  g_col[TC_PANEL_HI]
#define COL_BORDER    g_col[TC_BORDER]
#define COL_ACCENT    g_col[TC_ACCENT]
#define COL_ACCENT_HI g_col[TC_ACCENT_TXT]
#define COL_ACCENT_DK g_col[TC_ACCENT_DK]
#define COL_ON_ACCENT g_col[TC_ON_ACCENT]
#define COL_TXT       g_col[TC_TXT]
#define COL_MUT       g_col[TC_MUT]
#define COL_DIM       g_col[TC_MUT]
#define COL_FAINT     g_col[TC_DIM]
#define COL_OK        g_col[TC_OK_TXT]
#define COL_WARN      g_col[TC_WARN_TXT]
#define COL_DOWN      g_col[TC_DOWN_TXT]
#define COL_VM_C      g_col[TC_VM_TXT]

void  r_set_theme(bool highContrast);



typedef enum { F_BODY, F_TITLE, F_BRAND } FontId;
typedef enum { AL_LEFT, AL_CENTER, AL_RIGHT } Align;

bool  r_init(void);

void  r_set_targets(C3D_RenderTarget *top, C3D_RenderTarget *bottom);
C3D_RenderTarget *r_target_top(void);
C3D_RenderTarget *r_target_bottom(void);
void  r_exit(void);
void  r_frame_begin(void);

u32   r_alpha(u32 color, float a);
u32   r_mix(u32 a, u32 b, float t);


float r_text(FontId f, const char *s, float x, float y, float px, u32 color, Align al);




float r_text_fit(FontId f, const char *s, float x, float y, float px, u32 color, Align al, float maxW);
float r_text_box(FontId f, const char *s, float x, float y, float px, u32 color, Align al, float maxW, int maxLines);
float r_text_data(FontId f, const char *s, float x, float y, float px, u32 color, Align al, float maxW, bool focused);



float r_ui(const char *key, const char *ctx, float x, float y, u32 color, Align al);
float r_ui_str(const char *key, const char *ctx, const char *s, float x, float y, u32 color, Align al);
float r_ui_w(const char *key, const char *ctx);
int   r_missing_boxes(void);


void  r_set_text_offset(float dpx);
void  r_set_marquee_speed(float pxPerS);
float r_text_offset(void);

float r_px(FontId f, float px);

void  r_scene_begin(C3D_RenderTarget *t);

void  r_show_boxes(bool on);
bool  r_boxes_shown(void);
int   r_overflow_count(void);
float r_text_width(FontId f, const char *s, float px);
float r_glyph_w(FontId f, u32 cp, float px);


C2D_Font r_font(FontId f);
float r_font_scale(FontId f, float px);
int   r_utf8(const char *s, u32 *cp);

void  r_rect(float x, float y, float w, float h, u32 c);
void  r_grad_v(float x, float y, float w, float h, u32 top, u32 bottom);
void  r_grad_h(float x, float y, float w, float h, u32 left, u32 right);
void  r_round(float x, float y, float w, float h, float rad, u32 c);
void  r_round_outline(float x, float y, float w, float h, float rad, float th, u32 c);
void  r_circle(float x, float y, float rad, u32 c);
void  r_ring(float cx, float cy, float r0, float r1, float from, float to, u32 c);
void  r_line(float x0, float y0, float x1, float y1, float th, u32 c);
void  r_pill(float x, float y, const char *label, u32 bg, u32 fg, float px);
void  r_spark(float x, float y, float w, float h, const float *v, int n, u32 c);

void  r_sprite(int id, float x, float y, float sx, float sy, float alpha);
void  r_sprite_c(int id, float cx, float cy, float sx, float sy, float alpha);
void  r_sprite_tint(int id, float x, float y, float s, u32 color);
float r_sprite_w(int id);
float r_sprite_h(int id);
