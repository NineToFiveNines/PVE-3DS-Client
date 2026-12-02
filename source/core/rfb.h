// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z






#ifndef PV_RFB_H
#define PV_RFB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <zlib.h>

enum { RFB_ENC_RAW = 0, RFB_ENC_COPYRECT = 1, RFB_ENC_HEXTILE = 5, RFB_ENC_ZRLE = 16, RFB_ENC_DESKTOPSIZE = -223 };

#define RFB_MAX_W      2048
#define RFB_MAX_H      2048
#define RFB_MAX_PIXELS 1310720
#define RFB_BUF        4096
#define RFB_ZTILE      16384
#define RFB_REPLY_MIN  128
#define RFB_UPDATE_LEN 10
#define RFB_KEY_LEN    8
#define RFB_POINTER_LEN 6
#define RFB_PIXFMT_LEN 20

typedef struct {
	int w, h;
	uint16_t *fb;
	int st;
	z_stream zs;
	int dirtyX0, dirtyY0, dirtyX1, dirtyY1;
	bool eco;
	bool resized;
	bool allow_none;

	int pending;
	uint32_t frames, bells;
	char name[64];
	char reason[128];
	const char *err;

	uint8_t pw[8];
	bool has_pw, zinit;
	uint8_t buf[RFB_BUF];
	size_t blen, boff;
	int bpp;
	int nrects, rx, ry, rw, rh, enc;
	int cur;
	uint16_t bg, fg;
	uint32_t skip, zleft;
	uint8_t zt[RFB_ZTILE];
	size_t ztlen;
	uint16_t tile[64 * 64];
	uint16_t lut[256];
} Rfb;



bool rfb_init(Rfb *r, const char *password);

void rfb_free(Rfb *r);




int  rfb_feed(Rfb *r, const uint8_t *in, size_t n, uint8_t *reply, size_t cap, size_t *replyN);

int  rfb_eof(Rfb *r);

bool rfb_can_set_format(const Rfb *r);


bool rfb_set_format(Rfb *r, bool eco, uint8_t *out);

size_t rfb_request(Rfb *r, uint8_t *out, bool incremental, int x, int y, int w, int h);

void rfb_set_allocator(void *(*alloc)(size_t n, size_t size), void (*release)(void *p));
void rfb_dirty_clear(Rfb *r);

size_t rfb_pixel_format(uint8_t *out, bool eco);
size_t rfb_encodings(uint8_t *out, size_t cap);
size_t rfb_update_request(uint8_t *out, bool incremental, int x, int y, int w, int h);
size_t rfb_key(uint8_t *out, uint32_t keysym, bool down);
size_t rfb_pointer(uint8_t *out, int x, int y, uint8_t buttons);

#endif
