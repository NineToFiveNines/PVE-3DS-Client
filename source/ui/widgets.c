// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "widgets.h"
#include "help.h"
#include "holdb.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "anim.h"
#include "audio.h"
#include "brand.h"
#include "i18n.h"
#include "live.h"
#include "sys3ds.h"
#include "worker.h"



static float s_now;
static u32   s_down, s_virtNext, s_virtNow;
static touchPosition s_touch, s_touchHeld;
static bool  s_touched, s_held;
static float s_repAt[32];
static float s_prevNow = -1.f;

static bool s_cpadScroll;
void w_set_cpad_scroll(bool on) { s_cpadScroll = on; }
bool w_cpad_scroll(void) { return s_cpadScroll; }
static u32 s_rawDown, s_rawHeld;

void w_frame(float now, u32 down, u32 held)
{
	s_rawDown = down;
	s_rawHeld = held;
	s_prevNow = s_now;
	s_now = now;
	s_down = down;
	s_touched = (down & KEY_TOUCH) != 0;
	s_held = (held & KEY_TOUCH) != 0;
	if (s_touched || s_held) hidTouchRead(&s_touchHeld);
	if (s_touched) s_touch = s_touchHeld;
	s_virtNow = s_virtNext;
	s_virtNext = 0;
}

float w_now(void) { return s_now; }

u32 w_take_keys(void)
{
	u32 k = s_virtNow;
	s_virtNow = 0;
	return k;
}



static float  s_eye, s_slider;
static C3D_Mtx s_saved[4];
static int    s_depthN;
static float  s_alpha = 1.f;

void w_eye(float eye, float slider)
{
	s_eye = eye;
	s_slider = slider < 0.f ? 0.f : (slider > 1.f ? 1.f : slider);
	s_depthN = 0;
	s_alpha = 1.f;
	C2D_ViewReset();
}

float w_dx(float depth) { return s_eye * s_slider * depth * W_DEPTH_PX; }

void w_alpha(float a) { s_alpha = a < 0.f ? 0.f : (a > 1.f ? 1.f : a); }
#define A(c) r_alpha((c), s_alpha)

void w_depth_push(float depth)
{
	if (s_depthN >= 4) return;
	C2D_ViewSave(&s_saved[s_depthN++]);
	C2D_ViewTranslate(w_dx(depth), 0.f);
}

void w_depth_pop(void)
{
	if (s_depthN > 0) C2D_ViewRestore(&s_saved[--s_depthN]);
}



#define SHADOW C2D_Color32(0x00, 0x00, 0x00, 0x60)

void w_card(float x, float y, float w, float h, float depth)
{

	if (depth > 0.f) r_round(x + 2.f, y + 3.f, w, h, 7.f, A(SHADOW));
	float cx = x + w_dx(depth);
	r_round(cx, y, w, h, 6.f, A(COL_BORDER));
	r_round(cx + 1.f, y + 1.f, w - 2.f, h - 2.f, 5.f, A(COL_PANEL));
	r_rect(cx + 6.f, y + 1.f, w - 12.f, 1.f, A(COL_PANEL_HI));
}


static void grad_clip(float x0, float x1, float a0, float a1, float lo, float hi, float y, float h, u32 c)
{
	if (x1 <= lo || x0 >= hi || x1 <= x0) return;
	float cx0 = x0 < lo ? lo : x0, cx1 = x1 > hi ? hi : x1;
	float t0 = (cx0 - x0) / (x1 - x0), t1 = (cx1 - x0) / (x1 - x0);
	r_grad_h(cx0, y, cx1 - cx0, h, r_alpha(c, an_lerp(a0, a1, t0)), r_alpha(c, an_lerp(a0, a1, t1)));
}

void w_skeleton(float x, float y, float w, float h)
{
	float rad = h / 2.f > 4.f ? 4.f : h / 2.f;
	r_round(x, y, w, h, rad, A(COL_PANEL_HI));
	const float period = 1.3f;
	float bw = w * 0.45f + 24.f;
	float p = fmodf(s_now, period) / period;
	float bx = x - bw + (w + bw) * an_in_out_cubic(p);
	u32 hi = A(C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF));
	grad_clip(bx, bx + bw / 2.f, 0.f, 0.07f, x + rad, x + w - rad, y, h, hi);
	grad_clip(bx + bw / 2.f, bx + bw, 0.07f, 0.f, x + rad, x + w - rad, y, h, hi);
}

void w_gauge(float x, float y, float w, float frac, const char *label, const char *value)
{

	float lw = r_text_fit(F_BODY, label, x, y, WG_GAUGE_PX, A(COL_MUT), AL_LEFT, WG_GAUGE_TEXT_W(w));
	if (value) {

		char tight[48];
		const float room = w - lw - 8.f;
		if (r_text_width(F_BODY, value, WG_GAUGE_PX) > room && strlen(value) < sizeof tight) {
			size_t o = 0;
			for (const char *p = value; *p; p++) {
				if (*p == ' ' && (p[1] == '/' || (p > value && p[-1] == '/'))) continue;
				tight[o++] = *p;
			}
			tight[o] = 0;
			value = tight;
		}
		r_text_fit(F_BODY, value, x + w, y, WG_GAUGE_PX, A(COL_TXT), AL_RIGHT, room);
	}
	r_round(x, y + 19.f, w, 7.f, 2.f, A(COL_PANEL_HI));
	if (frac < 0.f) return;
	if (frac > 1.f) frac = 1.f;
	u32 c = frac >= 0.9f ? COL_DOWN : (frac >= 0.8f ? COL_WARN : COL_ACCENT);
	float fw = w * frac;
	if (fw >= 1.f) r_round(x, y + 19.f, fw, 7.f, fw < 4.f ? 0.f : 2.f, A(c));
}


#define SPARK_CACHE 16
typedef struct { const void *src; int n, m; float w; u32 used; float out[RING_N]; } SparkEntry;
static SparkEntry s_spark[SPARK_CACHE];
static u32 s_sparkTick;

void w_spark_invalidate(void) { for (int i = 0; i < SPARK_CACHE; i++) s_spark[i].src = NULL; }

static int spark_points(float w)
{
	int m = (int)(w / 2.f) + 1;
	return m < 2 ? 2 : (m > RING_N ? RING_N : m);
}


static int downsample(const float *v, int n, int maxPts, float *o)
{
	if (n <= maxPts) { memcpy(o, v, sizeof(float) * (size_t)n); return n; }
	for (int i = 0; i < maxPts; i++) {
		int a0 = (int)((long)i * n / maxPts), a1 = (int)((long)(i + 1) * n / maxPts);
		if (a1 <= a0) a1 = a0 + 1;
		float s = 0.f;
		for (int k = a0; k < a1 && k < n; k++) s += v[k];
		o[i] = s / (float)(a1 - a0);
	}
	return maxPts;
}


static SparkEntry *spark_find(const void *src, float w, int n, SparkEntry **slot)
{
	SparkEntry *old = &s_spark[0];
	for (int i = 0; i < SPARK_CACHE; i++) {
		SparkEntry *e = &s_spark[i];
		if (e->src == src && e->w == w && (n < 0 || e->n == n)) { e->used = ++s_sparkTick; return e; }
		if (!e->src || e->used < old->used) old = e;
		if (!e->src) { old = e; break; }
	}
	*slot = old;
	return NULL;
}

void w_spark_v(float x, float y, float w, float h, const float *v, int n, u32 c)
{
	r_rect(x, y + h, w, 1.f, A(COL_BORDER));
	if (!v || n < 2) return;
	SparkEntry *slot, *e = spark_find(v, w, n, &slot);
	if (!e) {
		e = slot;
		e->src = v;
		e->w = w;
		e->n = n;
		e->used = ++s_sparkTick;
		e->m = downsample(v, n > RING_N * 4 ? RING_N * 4 : n, spark_points(w), e->out);
	}
	r_spark(x, y, w, h, e->out, e->m, c);
}

void w_spark(float x, float y, float w, float h, const Ring *r, u32 c)
{
	r_rect(x, y + h, w, 1.f, A(COL_BORDER));
	if (!r) return;
	SparkEntry *slot, *e = spark_find(r, w, -1, &slot);
	if (!e) {
		float v[RING_N];
		int n = ring_copy(r, v, RING_N);
		e = slot;
		e->src = r;
		e->w = w;
		e->n = n;
		e->used = ++s_sparkTick;
		e->m = n < 2 ? n : downsample(v, n, spark_points(w), e->out);
	}
	if (e->m >= 2) r_spark(x, y, w, h, e->out, e->m, c);
}

void w_meter(float x, float y, float w, float labelW, float valueW, float frac, const char *label, const char *value)
{
	r_text_fit(F_BODY, label, x, y + 2.f, WG_METER_PX, A(COL_MUT), AL_LEFT, labelW - 4.f);
	if (value) r_text_fit(F_BODY, value, x + w, y + 2.f, WG_METER_PX, A(COL_TXT), AL_RIGHT, valueW - 4.f);
	float bx = x + labelW, bw = w - labelW - valueW;
	if (bw < 4.f) return;
	r_round(bx, y + 6.f, bw, 6.f, 2.f, A(COL_PANEL_HI));
	if (frac < 0.f) return;
	if (frac > 1.f) frac = 1.f;
	u32 c = frac >= 0.9f ? COL_DOWN : (frac >= 0.8f ? COL_WARN : COL_ACCENT);
	float fw = bw * frac;
	if (fw >= 1.f) r_round(bx, y + 6.f, fw, 6.f, fw < 4.f ? 0.f : 2.f, A(c));
}

int w_tabs(float x, float y, float w, const char *const *labels, int n, int sel, float a)
{
	if (n <= 0) return -1;
	float tw = w / (float)n;
	int hit = -1;
	r_rect(x, y + WG_TAB_H - 1.f, w, 1.f, r_alpha(COL_BORDER, a));
	for (int i = 0; i < n; i++) {
		float tx = x + tw * (float)i;
		bool on = i == sel;
		if (on) {
			r_rect(tx, y, tw, WG_TAB_H - 1.f, r_alpha(COL_PANEL_HI, a));
			r_rect(tx + 4.f, y + WG_TAB_H - 4.f, tw - 8.f, 3.f, r_alpha(COL_ACCENT, a));
		}
		r_text_fit(F_BODY, labels[i], tx + tw / 2.f, y + 5.f, WG_TAB_PX, r_alpha(on ? COL_TXT : COL_MUT, a), AL_CENTER,
		           WG_TAB_TEXT_W(w, n));
		if (w_hit(tx, y - 2.f, tw, WG_TAB_H + 4.f, a)) hit = i;
	}
	return hit;
}

void w_badge(float x, float y, const char *txt, u32 c)
{
	r_round(x, y, WG_BADGE_W, WG_BADGE_H, 4.f, A(r_alpha(c, 0.22f)));
	r_text_fit(F_BODY, txt, x + WG_BADGE_W / 2.f, y + 4.f, WG_BADGE_PX, A(c), AL_CENTER, WG_BADGE_W - 2.f);
}

float w_chip(float x, float y, const char *label, u32 dot, Align al, float maxW)
{
	const float h = WG_CHIP_H;
	float tw = r_text_width(F_BODY, label, WG_CHIP_PX);
	float w = tw + 26.f;
	if (w > maxW) w = maxW;
	if (al == AL_RIGHT) x -= w;
	else if (al == AL_CENTER) x -= w / 2.f;
	r_round(x, y, w, h, h / 2.f, A(COL_PANEL_HI));
	r_circle(x + 11.f, y + h / 2.f, 3.5f, dot);
	r_text_fit(F_BODY, label, x + 18.f, y + 5.f, WG_CHIP_PX, A(COL_TXT), AL_LEFT, WG_CHIP_TEXT_W(w));
	return w;
}

u32 w_state_color(int online)
{
	switch (online) {
	case WORKER_OK:       return COL_OK;
	case WORKER_RETRYING: return COL_WARN;
	case WORKER_AUTH:     return COL_DOWN;
	default:              return COL_DIM;
	}
}



static char  s_toast[96];
static int   s_toastKind;
static float s_toastAt = -100.f;
#define TOAST_S 2.4f

void w_toast(const char *msg, int kind)
{
	snprintf(s_toast, sizeof s_toast, "%s", msg ? msg : "");
	s_toastKind = kind;
	s_toastAt = s_now;
}

void w_toast_hold(const char *msg, int kind)
{
	if (!msg) msg = "";
	float age = s_now - s_toastAt;
	bool shown = s_toast[0] && age >= 0.f && age <= TOAST_S;
	if (shown && strcmp(s_toast, msg)) return;
	if (shown) { if (age > W_SLIDE_S) s_toastAt = s_now - W_SLIDE_S; return; }
	w_toast(msg, kind);
}

static void toast_draw(float a)
{
	float age = s_now - s_toastAt;
	if (age < 0.f || age > TOAST_S || !s_toast[0]) return;
	float t = an_out_cubic(an_span(age, 0.f, W_SLIDE_S)) * an_out_cubic(an_clamp((TOAST_S - age) / 0.25f)) * a;
	u32 c = s_toastKind == W_OK ? COL_OK : s_toastKind == W_WARN ? COL_WARN : s_toastKind == W_ERROR ? COL_DOWN : COL_ACCENT;
	const float w = WG_W, x = WG_M;
	float tw = r_text_width(F_BODY, s_toast, WG_TOAST_PX);
	float h = tw > 2.f * WG_TOAST_TEXT_W - 24.f ? 68.f : tw > WG_TOAST_TEXT_W ? 50.f : 30.f;
	float y = 8.f - (1.f - t) * 16.f;
	r_round(x + 1.f, y + 2.f, w, h, 6.f, r_alpha(SHADOW, t));
	r_round(x, y, w, h, 6.f, r_alpha(COL_BORDER, t));
	r_round(x + 1.f, y + 1.f, w - 2.f, h - 2.f, 5.f, r_alpha(COL_PANEL_HI, t));
	r_rect(x + 1.f, y + 5.f, 3.f, h - 10.f, r_alpha(c, t));
	r_text_box(F_BODY, s_toast, x + 16.f, y + 8.f, WG_TOAST_PX, r_alpha(COL_TXT, t), AL_LEFT, WG_TOAST_TEXT_W, WG_TOAST_LINES);
}



static void battery(float x, float y, float a)
{
	int lvl = 0;
	bool chg = false;
	bool known = sys_battery(&lvl, &chg);

	r_round(x, y, 24.f, 14.f, 3.f, r_alpha(COL_TXT, a));
	r_rect(x + 2.f, y + 2.f, 20.f, 10.f, r_alpha(COL_PANEL, a));
	r_rect(x + 24.f, y + 4.f, 3.f, 6.f, r_alpha(COL_TXT, a));
	if (!known) return;
	u32 c = chg ? COL_OK : (lvl <= 1 ? COL_DOWN : COL_TXT);
	float fw = 18.f * (float)lvl / 5.f;
	if (chg && lvl < 5) fw = 18.f * (float)lvl / 5.f + 3.6f * (0.5f + 0.5f * sinf(s_now * 4.f));
	if (fw > 18.f) fw = 18.f;
	if (fw > 0.f) r_rect(x + 3.f, y + 3.f, fw, 8.f, r_alpha(c, a));
}

static void wifi(float x, float y, float a)
{
	int bars = sys_wifi_bars();
	for (int i = 0; i < 3; i++) {
		float h = 6.f + 4.f * (float)i;
		r_rect(x + 6.f * (float)i, y + 14.f - h, 4.f, h, r_alpha(i < bars ? COL_TXT : COL_BORDER, a));
	}
}

void w_statusbar(float a)
{
	float x = 400.f - W_G - 27.f;
	battery(x, 5.f, a);
	x -= W_G + 16.f;
	wifi(x, 5.f, a);
	x -= W_G;

	time_t now = time(NULL);
	struct tm tmv;
	char clk[8] = "--:--";
	if (gmtime_r(&now, &tmv)) snprintf(clk, sizeof clk, "%02d:%02d", tmv.tm_hour, tmv.tm_min);
	float cw = r_text_fit(F_BODY, clk, x, 6.f, TS_MIN, r_alpha(COL_TXT, a), AL_RIGHT, 48.f);
	x -= cw + W_G;
	float xHelp = x;

	if (worker_running()) {
		WorkerStatus st;
		worker_status(&st);


		const char *label = NULL;
		u32 c;
		if (st.halted) { c = COL_WARN; label = T("st.key_changed"); }
		else if (st.authFailed) { c = COL_DOWN; label = T("st.auth"); }
		else c = w_state_color(st.online);
		if (label) {
			float lw = r_text_width(F_BODY, label, TS_MIN);
			if (lw > WG_CHIP_TEXT_W(WG_CHIP_MAX)) lw = WG_CHIP_TEXT_W(WG_CHIP_MAX);
			float cx = x - lw - 26.f;
			r_rect(cx - 6.f, 1.f, x - cx + 6.f, 23.f, r_alpha(COL_PANEL, a));
			r_round(cx, 2.f, lw + 26.f, 20.f, 10.f, r_alpha(c, 0.25f * a));
			r_circle(cx + 10.f, 12.f, 3.5f, r_alpha(c, a));
			r_text_fit(F_BODY, label, cx + 18.f, 6.f, WG_CHIP_PX, r_alpha(COL_TXT, a), AL_LEFT, WG_CHIP_TEXT_W(WG_CHIP_MAX));
			xHelp = cx - W_G;
		} else {
			float pulse = st.online == WORKER_RETRYING ? 0.55f + 0.45f * sinf(s_now * 5.f) : 1.f;
			r_circle(x - 4.f, 12.f, 6.f, r_alpha(c, 0.22f * a * pulse));
			r_circle(x - 4.f, 12.f, 3.5f, r_alpha(c, a * pulse));
			xHelp = x - 16.f;

			LiveState ls;
			live_state(&ls);
			if (ls.stale && ls.ageMs != WORKER_AGE_NEVER) {
				char age[48];
				live_ago(ls.ageMs, age, sizeof age);
				float aw = r_text_fit(F_BODY, age, xHelp, 6.f, TS_MIN, r_alpha(COL_WARN, a), AL_RIGHT, 110.f);
				xHelp -= aw + W_G;
			}
		}
	}

	const Screen *top = ui_top();
	const CtlMap *m = ui_ctl(top);
	if (m && !m->terminal && top != &HELP_SCREEN) {

		const float minX = brand_bar_right() + W_G;
		float bw = r_text_width(F_BODY, "SELECT", TS_MIN) + 10.f;
		float lw = r_text_width(F_BODY, T("btn.help"), TS_MIN), lmax = r_ui_w("btn.help", "status");
		if (lmax > 0.f && lw > lmax) lw = lmax;
		bool word = xHelp - lw - 6.f - bw >= minX;
		if (word || xHelp - bw >= minX) {
			if (word) r_ui("btn.help", "status", xHelp, 6.f, r_alpha(COL_MUT, a), AL_RIGHT);
			float bx = xHelp - (word ? lw + 6.f : 0.f) - bw;
			r_round(bx, 3.f, bw, 18.f, 5.f, r_alpha(COL_PANEL_HI, a));
			r_text_fit(F_BODY, "SELECT", bx + bw / 2.f, 6.f, TS_MIN, r_alpha(COL_TXT, a), AL_CENTER, bw);
		}
	}
}



bool w_button(float x, float y, float w, float h, const char *label, bool focused, u32 key, float a)
{
	r_round(x, y, w, h, h / 2.f, r_alpha(focused ? COL_ACCENT : COL_BORDER, a));
	if (!focused) r_round(x + 1.f, y + 1.f, w - 2.f, h - 2.f, h / 2.f - 1.f, r_alpha(COL_PANEL_HI, a));
	float px = WG_BUTTON_PX(h);
	r_text_fit(F_BODY, label, x + w / 2.f, y + (h - r_px(F_BODY, px)) / 2.f + 1.f, px,
	           r_alpha(focused ? COL_ON_ACCENT : COL_TXT, a), AL_CENTER, WG_BUTTON_TEXT_W(w));
	bool hit = w_hit(x, y, w, h, a);
	if (hit) s_virtNext |= key;
	return hit;
}

bool w_hit(float x, float y, float w, float h, float a)
{
	return s_touched && a > 0.5f && !ui_transition() &&
	       s_touch.px >= x && s_touch.px < x + w && s_touch.py >= y && s_touch.py < y + h;
}

void w_press(u32 key) { s_virtNext |= key; }

bool w_touch_held(float *x, float *y)
{
	if (!s_held) return false;
	if (x) *x = s_touchHeld.px;
	if (y) *y = s_touchHeld.py;
	return true;
}

bool w_repeat(u32 down, u32 held, u32 key)
{
	if (!key) return false;
	int b = __builtin_ctz(key);
	if (down & key) { s_repAt[b] = s_now + 0.35f; return true; }
	if ((held & key) && s_now >= s_repAt[b]) { s_repAt[b] = s_now + 0.07f; return true; }
	return false;
}



static void wl_clamp(WList *l, int rows)
{
	if (l->n <= 0) { l->sel = l->top = 0; return; }
	if (l->sel >= l->n) l->sel = l->n - 1;
	if (l->sel < 0) l->sel = 0;
	int maxTop = l->n > rows ? l->n - rows : 0;
	if (l->top > maxTop) l->top = maxTop;
	if (l->top < 0) l->top = 0;
}

void wl_set_count(WList *l, int n, int rows)
{
	l->n = n < 0 ? 0 : n;
	wl_clamp(l, rows);
}

bool wl_keys(WList *l, u32 down, u32 held, int rows)
{
	int before = l->sel;
	if (s_cpadScroll) {

		u32 cd = s_rawDown & (KEY_CPAD_UP | KEY_CPAD_DOWN), ch = s_rawHeld & (KEY_CPAD_UP | KEY_CPAD_DOWN);
		int maxTop = l->n > rows ? l->n - rows : 0;
		if (w_repeat(cd, ch, KEY_CPAD_DOWN) && l->top < maxTop) l->top++;
		if (w_repeat(cd, ch, KEY_CPAD_UP) && l->top > 0) l->top--;
		if (l->sel < l->top) l->sel = l->top;
		if (l->sel >= l->top + rows) l->sel = l->top + rows - 1;
		down &= ~(u32)(KEY_CPAD_UP | KEY_CPAD_DOWN | KEY_CPAD_LEFT | KEY_CPAD_RIGHT);
		held &= ~(u32)(KEY_CPAD_UP | KEY_CPAD_DOWN | KEY_CPAD_LEFT | KEY_CPAD_RIGHT);
	}
	if (w_repeat(down, held, KEY_DOWN)) l->sel++;
	if (w_repeat(down, held, KEY_UP)) l->sel--;
	if (l->sel >= l->n) l->sel = l->n - 1;
	if (l->sel < 0) l->sel = 0;
	if (l->sel != before) {
		if (l->sel < l->top) l->top = l->sel;
		if (l->sel >= l->top + rows) l->top = l->sel - rows + 1;
	}
	wl_clamp(l, rows);
	return l->sel != before;
}

bool wl_touch(WList *l, float x, float y, float w, float rowH, int rows, float a)
{
	float tx, ty;
	bool held = w_touch_held(&tx, &ty);
	bool open = false;
	if (l->drag && l->last != s_prevNow && l->last != s_now) l->drag = false;
	l->last = s_now;
	if (w_hit(x, y, w, rowH * (float)rows, a)) {
		l->drag = true;
		l->moved = false;
		l->dragY = s_touch.py;
		l->dragTop = l->top;
		l->downRow = l->top + (int)(((float)s_touch.py - y) / rowH);
	} else if (l->drag && held) {
		float dy = ty - l->dragY;
		if (dy > 6.f || dy < -6.f) l->moved = true;
		if (l->moved) {
			l->top = l->dragTop - (int)(dy / rowH);
			wl_clamp(l, rows);
		}
	} else if (l->drag && !held) {
		l->drag = false;
		if (!l->moved && l->downRow >= 0 && l->downRow < l->n && !ui_transition()) {
			if (l->downRow == l->sel) open = true;
			else l->sel = l->downRow;
		}
	}
	return open;
}

void wl_scrollbar(const WList *l, float x, float y, float h, int rows, float a)
{
	if (l->n <= rows || l->n <= 0) return;
	float bh = h * (float)rows / (float)l->n, by = y + h * (float)l->top / (float)l->n;
	if (bh < 8.f) bh = 8.f;
	if (by + bh > y + h) by = y + h - bh;
	r_round(x, by, 3.f, bh, 1.5f, r_alpha(COL_BORDER, a));
}


static float hint_cap_w(const CtlRow *r)
{
	float cw = r_text_width(F_BODY, ctl_glyph(r->btn), WG_HINT_PX) + 10.f;
	return cw < WG_HINT_CAP ? WG_HINT_CAP : cw;
}

static float hint_draw(const CtlRow *r, float x, float a)
{
	const char *g = ctl_glyph(r->btn);
	float cw = hint_cap_w(r);
	float cy = WG_HINT_Y + (WG_HINT_H - WG_HINT_CAP) / 2.f;
	r_round(x, cy, cw, WG_HINT_CAP, WG_HINT_CAP / 2.f, r_alpha(COL_PANEL_HI, a));
	r_text(F_BODY, g, x + cw / 2.f, cy + 4.f, WG_HINT_PX, r_alpha(COL_TXT, a), AL_CENTER);
	const char *lab = T(r->label);
	float lw = r_text_width(F_BODY, lab, WG_HINT_PX);
	r_text(F_BODY, lab, x + cw + 4.f, cy + 4.f, WG_HINT_PX, r_alpha(COL_TXT, a), AL_LEFT);
	float w = cw + 4.f + lw;
	if (w_hit(x - 4.f, WG_HINT_Y, w + 8.f, WG_HINT_H, a)) {
		u32 k = ctl_keys(r->btn);
		if (r->btn == CB_START) w_press(KEY_START);
		else if (k && r->btn <= CB_SELECT) s_virtNext |= k;
	}
	return w;
}



void w_hints_ctl(const CtlMap *m, uint32_t hideMask, float a)
{
	r_rect(0.f, WG_HINT_Y - 1.f, 320.f, 1.f, r_alpha(COL_BORDER, a));
	r_rect(0.f, WG_HINT_Y, 320.f, WG_HINT_H, r_alpha(COL_BG2, a));
	const CtlRow *h[3];
	int n = ctl_hints(m, hideMask, h);
	float x = WG_M, end = WG_M + WG_W;
	for (int i = 0; i < n; i++) {
		float need = hint_cap_w(h[i]) + 4.f + r_text_width(F_BODY, T(h[i]->label), WG_HINT_PX);
		if (x + need > end) continue;
		x += hint_draw(h[i], x, a) + WG_HINT_GAP;
	}
}



#define STACK_MAX 8
static const Screen *s_stack[STACK_MAX];
static int   s_n;
static const Screen *s_prev;
static int   s_dir;
static float s_t0 = -100.f;

static float trans_k(void) { return an_out_cubic(an_span(s_now - s_t0, 0.f, W_SLIDE_S)); }

void ui_push(const Screen *s)
{
	if (!s || s_n >= STACK_MAX) return;
	s_prev = s_n ? s_stack[s_n - 1] : NULL;
	s_stack[s_n++] = s;
	s_dir = 1;
	s_t0 = s_now;
	if (s->enter) s->enter();
}

void ui_push_quiet(const Screen *s)
{
	if (!s || s_n >= STACK_MAX) return;
	s_stack[s_n++] = s;
	s_prev = NULL;
	if (s->enter) s->enter();
}

void ui_pop_all(void)
{
	if (s_n > 1) s_n = 1;
	s_prev = NULL;
}

void ui_pop(void)
{
	if (s_n <= 1) return;
	s_prev = s_stack[--s_n];
	s_dir = -1;
	s_t0 = s_now;
}

const Screen *ui_top(void) { return s_n ? s_stack[s_n - 1] : NULL; }
const Screen *ui_under(void) { return s_n > 1 ? s_stack[s_n - 2] : NULL; }
const CtlMap *ui_ctl(const Screen *s) { return !s ? NULL : s->ctl_now ? s->ctl_now() : s->ctl; }
bool ui_transition(void) { return s_prev && trans_k() < 1.f; }

static bool home_allowed(const Screen *s)
{
	const CtlMap *m = ui_ctl(s);
	return s && s_n > 1 && m && !m->terminal && strncmp(m->id, "setup", 5) != 0;
}

void ui_home(void)
{
	if (s_n <= 1) return;
	audio_play(SFX_BACK);
	s_prev = s_stack[s_n - 1];
	s_n = 1;
	s_dir = -1;
	s_t0 = s_now;
}

static bool s_quit;
void ui_request_quit(void) { s_quit = true; }
bool ui_quit_requested(void) { return s_quit; }

static HoldB s_hb;

void ui_input(u32 down, u32 held, float now)
{
	const Screen *s = ui_top();
	if (!s || !s->input) return;


	if (home_allowed(s)) {
		bool physical = (held & KEY_B) != 0;
		if (physical) down &= ~(u32)KEY_B;
		HbEvent ev = hb_step(&s_hb, physical, now);
		if (ev == HB_HOME) { ui_home(); return; }
		if (ev == HB_BACK) down |= KEY_B;
	} else hb_reset(&s_hb);
	if (ui_transition()) down = 0;
	const CtlMap *m = ui_ctl(s);
	if (m && !m->terminal && s != &HELP_SCREEN && (down & KEY_SELECT)) {
		help_open(m);
		return;
	}
	s->input(down, held, now);
}

static void draw_shifted(const Screen *s, float dx, float a)
{
	if (!s || !s->draw_bottom || a <= 0.f) return;
	C3D_Mtx m;
	C2D_ViewSave(&m);
	C2D_ViewTranslate(dx, 0.f);
	s->draw_bottom(s_now, a);
	C2D_ViewRestore(&m);
}

void ui_draw_bottom(float a)
{
	float k = trans_k();
	if (s_prev && k < 1.f) {
		draw_shifted(s_prev, -(float)s_dir * k * 64.f, a * (1.f - k));
		draw_shifted(ui_top(), (float)s_dir * (1.f - k) * 96.f, a * k);
	} else {
		s_prev = NULL;
		draw_shifted(ui_top(), 0.f, a);

		if (home_allowed(ui_top()) && a > 0.f) {
			const float x = 6.f, y = 8.f;
			u32 c = r_alpha(COL_MUT, a);
			C2D_DrawTriangle(x + 11.f, y, c, x, y + 9.f, c, x + 22.f, y + 9.f, c, 0.5f);
			r_rect(x + 3.f, y + 9.f, 16.f, 10.f, c);
			r_rect(x + 9.f, y + 12.f, 4.f, 7.f, r_alpha(COL_BG, a));
			if (w_hit(0.f, 0.f, WG_HOME_W + 6.f, 34.f, a)) ui_home();
		}
	}
	toast_draw(a);
}

bool ui_draw_top(float a)
{
	const Screen *s = ui_top();
	if (!s || !s->draw_top) return false;
	float k = s_prev ? trans_k() : 1.f;
	s->draw_top(s_now, a * k);
	return true;
}
