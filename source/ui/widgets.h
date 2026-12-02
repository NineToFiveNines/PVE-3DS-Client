// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z








#pragma once
#include <3ds.h>
#include <stdbool.h>
#include "render.h"
#include "ring.h"
#include "controls.h"
#include "widget_geom.h"

#define W_G          8.f
#define W_SLIDE_S    0.18f
#define W_DEPTH_PX   4.f


void w_frame(float now, u32 down, u32 held);
float w_now(void);

u32  w_take_keys(void);




void  w_eye(float eye, float slider);
float w_dx(float depth);
void  w_depth_push(float depth);
void  w_depth_pop(void);


void  w_alpha(float a);



void w_card(float x, float y, float w, float h, float depth);

void w_skeleton(float x, float y, float w, float h);


void w_gauge(float x, float y, float w, float frac, const char *label, const char *value);

void w_spark(float x, float y, float w, float h, const Ring *r, u32 c);



void w_spark_v(float x, float y, float w, float h, const float *v, int n, u32 c);
void w_spark_invalidate(void);

void w_meter(float x, float y, float w, float labelW, float valueW, float frac, const char *label, const char *value);


int  w_tabs(float x, float y, float w, const char *const *labels, int n, int sel, float a);

void w_badge(float x, float y, const char *txt, u32 c);

float w_chip(float x, float y, const char *label, u32 dot, Align al, float maxW);

u32  w_state_color(int online);


typedef enum { W_INFO, W_OK, W_WARN, W_ERROR } WKind;
void w_toast(const char *msg, int kind);


void w_toast_hold(const char *msg, int kind);



void w_statusbar(float a);



bool w_button(float x, float y, float w, float h, const char *label, bool focused, u32 key, float a);



bool w_hit(float x, float y, float w, float h, float a);
void w_press(u32 key);

bool w_touch_held(float *x, float *y);

bool w_repeat(u32 down, u32 held, u32 key);



typedef struct {
	int   sel, top, n;
	bool  drag, moved;
	float dragY;
	int   dragTop, downRow;
	float last;
} WList;
void wl_set_count(WList *l, int n, int rows);

bool wl_keys(WList *l, u32 down, u32 held, int rows);


bool wl_touch(WList *l, float x, float y, float w, float rowH, int rows, float a);
void wl_scrollbar(const WList *l, float x, float y, float h, int rows, float a);




void w_hints_ctl(const CtlMap *m, uint32_t hideMask, float a);

void w_set_cpad_scroll(bool on);
bool w_cpad_scroll(void);



typedef struct Screen {
	void (*enter)(void);
	void (*input)(u32 down, u32 held, float now);
	void (*draw_bottom)(float now, float a);
	void (*draw_top)(float now, float a);
	const CtlMap *ctl;

	const CtlMap *(*ctl_now)(void);
} Screen;


const CtlMap *ui_ctl(const Screen *s);

void ui_push(const Screen *s);
void ui_pop(void);
void ui_push_quiet(const Screen *s);
void ui_pop_all(void);


void ui_home(void);


void ui_request_quit(void);
bool ui_quit_requested(void);
const Screen *ui_top(void);
const Screen *ui_under(void);
bool ui_transition(void);
void ui_input(u32 down, u32 held, float now);
void ui_draw_bottom(float a);
bool ui_draw_top(float a);
