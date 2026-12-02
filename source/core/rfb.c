// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#include "rfb.h"
#include "d3des.h"
#include <stdlib.h>
#include <string.h>

enum {
	ST_VERSION, ST_SECCOUNT, ST_CHALLENGE, ST_SECRESULT, ST_REASON, ST_SERVERINIT, ST_MSG, ST_RECT,
	ST_RAW, ST_COPY, ST_HEX, ST_ZLEN, ST_ZRLE, ST_SKIP, ST_ERR
};

#define MAX_TEXT   1024u
#define MAX_CUT    (16u << 20)

typedef struct { uint8_t *p; size_t cap, n; } Out;

static void *(*fb_alloc)(size_t, size_t) = calloc;
static void (*fb_release)(void *) = free;

void rfb_set_allocator(void *(*alloc)(size_t n, size_t size), void (*release)(void *p))
{
	fb_alloc = alloc ? alloc : calloc;
	fb_release = release ? release : free;
}

static int fail(Rfb *r, const char *why)
{
	r->st = ST_ERR;
	if (!r->err) r->err = why;
	return -1;
}

static size_t avail(const Rfb *r) { return r->blen - r->boff; }
static const uint8_t *cur(const Rfb *r) { return r->buf + r->boff; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static size_t put16(uint8_t *o, unsigned v) { o[0] = (uint8_t)(v >> 8); o[1] = (uint8_t)v; return 2; }
static size_t put32(uint8_t *o, uint32_t v) { put16(o, v >> 16); put16(o + 2, v & 0xFFFFu); return 4; }
static unsigned clamp16(int v) { return v < 0 ? 0u : v > 0xFFFF ? 0xFFFFu : (unsigned)v; }

static bool emit(Out *o, const void *p, size_t n)
{
	if (!o->p || o->cap - o->n < n) return false;
	memcpy(o->p + o->n, p, n);
	o->n += n;
	return true;
}

static uint16_t pixel(const Rfb *r, const uint8_t *p) { return r->bpp == 1 ? r->lut[p[0]] : (uint16_t)(p[0] | p[1] << 8); }

static void dirty_add(Rfb *r, int x, int y, int w, int h)
{
	if (w <= 0 || h <= 0) return;
	if (r->dirtyX1 <= r->dirtyX0) {
		r->dirtyX0 = x; r->dirtyY0 = y; r->dirtyX1 = x + w; r->dirtyY1 = y + h;
		return;
	}
	if (x < r->dirtyX0) r->dirtyX0 = x;
	if (y < r->dirtyY0) r->dirtyY0 = y;
	if (x + w > r->dirtyX1) r->dirtyX1 = x + w;
	if (y + h > r->dirtyY1) r->dirtyY1 = y + h;
}

void rfb_dirty_clear(Rfb *r) { r->dirtyX0 = r->dirtyY0 = r->dirtyX1 = r->dirtyY1 = 0; }

static void copy_text(char *dst, size_t cap, const uint8_t *s, size_t n)
{
	size_t k = n < cap - 1 ? n : cap - 1;
	for (size_t i = 0; i < k; i++) dst[i] = (s[i] >= 0x20 && s[i] < 0x7f) ? (char)s[i] : '?';
	dst[k] = 0;
}

bool rfb_init(Rfb *r, const char *password)
{
	memset(r, 0, sizeof *r);
	if (inflateInit(&r->zs) != Z_OK) return false;
	r->zinit = true;
	for (int i = 0; i < 256; i++) {
		int R = i & 7, G = (i >> 3) & 7, B = (i >> 6) & 3;
		r->lut[i] = (uint16_t)(((R * 31 + 3) / 7) << 11 | ((G * 63 + 3) / 7) << 5 | ((B * 31 + 1) / 3));
	}
	if (password) {
		r->has_pw = true;
		for (int i = 0; i < 8 && password[i]; i++) r->pw[i] = (uint8_t)password[i];
	}
	r->allow_none = true;
	r->st = ST_VERSION;
	return true;
}

void rfb_free(Rfb *r)
{
	if (r->fb) fb_release(r->fb);
	r->fb = NULL;
	r->w = r->h = 0;
	r->st = ST_ERR;
	r->err = "closed";
	if (r->zinit) inflateEnd(&r->zs);
	r->zinit = false;
	volatile uint8_t *w = r->pw;
	for (int i = 0; i < 8; i++) w[i] = 0;
}

size_t rfb_pixel_format(uint8_t *out, bool eco)
{
	memset(out, 0, RFB_PIXFMT_LEN);
	uint8_t *p = out + 4;
	if (eco) {
		p[0] = 8; p[1] = 8; p[2] = 0; p[3] = 1;
		put16(p + 4, 7); put16(p + 6, 7); put16(p + 8, 3);
		p[10] = 0; p[11] = 3; p[12] = 6;
	} else {
		p[0] = 16; p[1] = 16; p[2] = 0; p[3] = 1;
		put16(p + 4, 31); put16(p + 6, 63); put16(p + 8, 31);
		p[10] = 11; p[11] = 5; p[12] = 0;
	}
	return RFB_PIXFMT_LEN;
}

size_t rfb_encodings(uint8_t *out, size_t cap)
{
	static const int32_t enc[] = { RFB_ENC_ZRLE, RFB_ENC_HEXTILE, RFB_ENC_COPYRECT, RFB_ENC_RAW, RFB_ENC_DESKTOPSIZE };
	const size_t n = sizeof enc / sizeof enc[0];
	if (cap < 4 + 4 * n) return 0;
	out[0] = 2; out[1] = 0;
	put16(out + 2, (unsigned)n);
	for (size_t i = 0; i < n; i++) put32(out + 4 + 4 * i, (uint32_t)enc[i]);
	return 4 + 4 * n;
}

size_t rfb_update_request(uint8_t *out, bool incremental, int x, int y, int w, int h)
{
	out[0] = 3; out[1] = incremental ? 1 : 0;
	put16(out + 2, clamp16(x)); put16(out + 4, clamp16(y)); put16(out + 6, clamp16(w)); put16(out + 8, clamp16(h));
	return RFB_UPDATE_LEN;
}

size_t rfb_key(uint8_t *out, uint32_t keysym, bool down)
{
	out[0] = 4; out[1] = down ? 1 : 0; out[2] = out[3] = 0;
	put32(out + 4, keysym);
	return RFB_KEY_LEN;
}

size_t rfb_pointer(uint8_t *out, int x, int y, uint8_t buttons)
{
	out[0] = 5; out[1] = buttons;
	put16(out + 2, clamp16(x)); put16(out + 4, clamp16(y));
	return RFB_POINTER_LEN;
}

bool rfb_can_set_format(const Rfb *r)
{
	return r->st == ST_MSG && r->pending == 0 && r->blen == r->boff;
}

bool rfb_set_format(Rfb *r, bool eco, uint8_t *out)
{
	if (!rfb_can_set_format(r)) return false;
	r->eco = eco;
	r->bpp = eco ? 1 : 2;
	rfb_pixel_format(out, eco);
	return true;
}

size_t rfb_request(Rfb *r, uint8_t *out, bool incremental, int x, int y, int w, int h)
{
	r->pending++;
	return rfb_update_request(out, incremental, x, y, w, h);
}

static bool alloc_fb(Rfb *r, int w, int h)
{
	if (r->fb) fb_release(r->fb);
	r->fb = NULL; r->w = r->h = 0;
	if (w < 1 || h < 1 || w > RFB_MAX_W || h > RFB_MAX_H || (long)w * h > RFB_MAX_PIXELS) return false;
	uint16_t *fb = fb_alloc((size_t)w * (size_t)h, sizeof *fb);
	if (!fb) return false;
	r->fb = fb; r->w = w; r->h = h;
	rfb_dirty_clear(r);
	dirty_add(r, 0, 0, w, h);
	return true;
}

static int rect_done(Rfb *r)
{
	if (--r->nrects <= 0) { r->frames++; if (r->pending > 0) r->pending--; r->st = ST_MSG; }
	else r->st = ST_RECT;
	return 1;
}



static int st_version(Rfb *r, Out *o)
{
	if (avail(r) < 12) return 0;
	const uint8_t *p = cur(r);
	if (memcmp(p, "RFB ", 4) || p[7] != '.' || p[11] != '\n') return fail(r, "not an RFB server");
	int maj = 0, min = 0;
	for (int i = 4; i < 7; i++) { if (p[i] < '0' || p[i] > '9') return fail(r, "not an RFB server"); maj = maj * 10 + p[i] - '0'; }
	for (int i = 8; i < 11; i++) { if (p[i] < '0' || p[i] > '9') return fail(r, "not an RFB server"); min = min * 10 + p[i] - '0'; }
	if (maj < 3 || (maj == 3 && min < 8)) return fail(r, "RFB version older than 3.8");
	if (!emit(o, "RFB 003.008\n", 12)) return fail(r, "reply buffer too small");
	r->boff += 12;
	r->st = ST_SECCOUNT;
	return 1;
}

static int st_seccount(Rfb *r, Out *o)
{
	if (avail(r) < 1) return 0;
	const uint8_t *p = cur(r);
	size_t n = p[0];
	if (n == 0) { r->boff += 1; r->err = "server refused the connection"; r->st = ST_REASON; return 1; }
	if (avail(r) < 1 + n) return 0;
	bool none = false, vnc = false;
	for (size_t i = 0; i < n; i++) { none |= p[1 + i] == 1; vnc |= p[1 + i] == 2; }
	uint8_t pick = (vnc && r->has_pw) ? 2 : (none && (r->allow_none || !r->has_pw)) ? 1 : 0;
	if (!pick) return fail(r, "no supported security type");
	if (!emit(o, &pick, 1)) return fail(r, "reply buffer too small");
	r->boff += 1 + n;
	r->st = pick == 2 ? ST_CHALLENGE : ST_SECRESULT;
	return 1;
}

static int st_challenge(Rfb *r, Out *o)
{
	if (avail(r) < 16) return 0;
	uint8_t resp[16];
	vnc_auth_response(r->pw, cur(r), resp);
	if (!emit(o, resp, 16)) return fail(r, "reply buffer too small");
	r->boff += 16;
	r->st = ST_SECRESULT;
	return 1;
}

static int st_secresult(Rfb *r, Out *o)
{
	if (avail(r) < 4) return 0;
	uint32_t v = be32(cur(r));
	r->boff += 4;
	if (v) { r->err = "authentication failed"; r->st = ST_REASON; return 1; }
	static const uint8_t shared = 1;
	if (!emit(o, &shared, 1)) return fail(r, "reply buffer too small");
	r->st = ST_SERVERINIT;
	return 1;
}

static int st_reason(Rfb *r)
{
	if (avail(r) < 4) return 0;
	uint32_t n = be32(cur(r));
	if (n > MAX_TEXT) return fail(r, r->err);
	if (avail(r) < 4 + n) return 0;
	copy_text(r->reason, sizeof r->reason, cur(r) + 4, n);
	r->boff += 4 + n;
	return fail(r, r->err);
}

static int st_serverinit(Rfb *r, Out *o)
{
	if (avail(r) < 24) return 0;
	const uint8_t *p = cur(r);
	uint32_t nl = be32(p + 20);
	if (nl > MAX_TEXT) return fail(r, "bad ServerInit");
	if (avail(r) < 24 + nl) return 0;
	if (!alloc_fb(r, be16(p), be16(p + 2))) return fail(r, "desktop too big or out of memory");
	copy_text(r->name, sizeof r->name, p + 24, nl);
	r->boff += 24 + nl;
	r->bpp = r->eco ? 1 : 2;
	uint8_t m[RFB_PIXFMT_LEN + 64 + RFB_UPDATE_LEN];
	size_t k = rfb_pixel_format(m, r->eco);
	k += rfb_encodings(m + k, 64);
	k += rfb_request(r, m + k, false, 0, 0, r->w, r->h);
	if (!emit(o, m, k)) return fail(r, "reply buffer too small");
	r->st = ST_MSG;
	return 1;
}



static int st_msg(Rfb *r)
{
	if (avail(r) < 1) return 0;
	const uint8_t *p = cur(r);
	switch (p[0]) {
	case 0:
		if (avail(r) < 4) return 0;
		r->nrects = be16(p + 2);
		r->boff += 4;
		if (!r->nrects) { r->frames++; if (r->pending > 0) r->pending--; }
		else r->st = ST_RECT;
		return 1;
	case 1:
		if (avail(r) < 6) return 0;
		r->skip = 6u * be16(p + 4);
		r->boff += 6;
		if (r->skip) r->st = ST_SKIP;
		return 1;
	case 2:
		r->boff += 1;
		r->bells++;
		return 1;
	case 3:
		if (avail(r) < 8) return 0;
		r->skip = be32(p + 4);
		if (r->skip > MAX_CUT) return fail(r, "clipboard text too long");
		r->boff += 8;
		if (r->skip) r->st = ST_SKIP;
		return 1;
	default:
		return fail(r, "unknown server message");
	}
}

static int st_skip(Rfb *r)
{
	size_t k = avail(r) < r->skip ? avail(r) : r->skip;
	if (!k) return 0;
	r->boff += k;
	r->skip -= (uint32_t)k;
	if (!r->skip) r->st = ST_MSG;
	return 1;
}

static int st_rect(Rfb *r)
{
	if (avail(r) < 12) return 0;
	const uint8_t *p = cur(r);
	int x = be16(p), y = be16(p + 2), w = be16(p + 4), h = be16(p + 6);
	int32_t enc = (int32_t)be32(p + 8);
	r->boff += 12;
	if (enc == RFB_ENC_DESKTOPSIZE) {
		if (!alloc_fb(r, w, h)) return fail(r, "desktop too big or out of memory");
		r->resized = true;
		return rect_done(r);
	}
	if (x + w > r->w || y + h > r->h) return fail(r, "rectangle outside the framebuffer");
	r->rx = x; r->ry = y; r->rw = w; r->rh = h; r->enc = enc; r->cur = 0;
	switch (enc) {
	case RFB_ENC_RAW:
		dirty_add(r, x, y, w, h);
		if (!w || !h) return rect_done(r);
		r->st = ST_RAW;
		return 1;
	case RFB_ENC_COPYRECT: r->st = ST_COPY; return 1;
	case RFB_ENC_HEXTILE:
		dirty_add(r, x, y, w, h);
		r->bg = r->fg = 0;
		if (!w || !h) return rect_done(r);
		r->st = ST_HEX;
		return 1;
	case RFB_ENC_ZRLE: r->st = ST_ZLEN; return 1;
	default: return fail(r, "unsupported encoding");
	}
}

static int st_raw(Rfb *r)
{
	int total = r->rw * r->rh, k = (int)(avail(r) / (size_t)r->bpp);
	if (k > total - r->cur) k = total - r->cur;
	if (!k) return 0;
	const uint8_t *p = cur(r);
	for (int i = 0; i < k; i++, p += r->bpp) {
		int idx = r->cur + i;
		r->fb[(size_t)(r->ry + idx / r->rw) * (size_t)r->w + (size_t)(r->rx + idx % r->rw)] = pixel(r, p);
	}
	r->boff += (size_t)k * (size_t)r->bpp;
	r->cur += k;
	return r->cur == total ? rect_done(r) : 1;
}

static int st_copy(Rfb *r)
{
	if (avail(r) < 4) return 0;
	int sx = be16(cur(r)), sy = be16(cur(r) + 2);
	r->boff += 4;
	if (sx + r->rw > r->w || sy + r->rh > r->h) return fail(r, "CopyRect source outside the framebuffer");
	size_t row = (size_t)r->rw * sizeof *r->fb;
	if (sy < r->ry)
		for (int j = r->rh - 1; j >= 0; j--)
			memmove(&r->fb[(size_t)(r->ry + j) * r->w + r->rx], &r->fb[(size_t)(sy + j) * r->w + sx], row);
	else
		for (int j = 0; j < r->rh; j++)
			memmove(&r->fb[(size_t)(r->ry + j) * r->w + r->rx], &r->fb[(size_t)(sy + j) * r->w + sx], row);
	dirty_add(r, r->rx, r->ry, r->rw, r->rh);
	return rect_done(r);
}

static void fill(Rfb *r, int x, int y, int w, int h, uint16_t c)
{
	for (int j = 0; j < h; j++) {
		uint16_t *d = &r->fb[(size_t)(y + j) * r->w + x];
		for (int i = 0; i < w; i++) d[i] = c;
	}
}

static int st_hex(Rfb *r)
{
	int across = (r->rw + 15) / 16, total = across * ((r->rh + 15) / 16);
	int tx = r->rx + (r->cur % across) * 16, ty = r->ry + (r->cur / across) * 16;
	int tw = r->rx + r->rw - tx < 16 ? r->rx + r->rw - tx : 16, th = r->ry + r->rh - ty < 16 ? r->ry + r->rh - ty : 16;
	const uint8_t *p = cur(r);
	size_t a = avail(r), bpp = (size_t)r->bpp;
	if (a < 1) return 0;
	uint8_t se = p[0];
	if (se & 1) {
		size_t need = 1 + (size_t)tw * (size_t)th * bpp;
		if (a < need) return 0;
		const uint8_t *q = p + 1;
		for (int j = 0; j < th; j++)
			for (int i = 0; i < tw; i++, q += bpp) r->fb[(size_t)(ty + j) * r->w + tx + i] = pixel(r, q);
		r->boff += need;
	} else {
		if (se & 0xE0) return fail(r, "bad hextile subencoding");
		size_t off = 1 + ((se & 2) ? bpp : 0) + ((se & 4) ? bpp : 0), ns = 0, each = (se & 16) ? bpp + 2 : 2;
		if (se & 8) {
			if (a < off + 1) return 0;
			ns = p[off++];
		}
		if (a < off + ns * each) return 0;
		const uint8_t *q = p + 1;
		if (se & 2) { r->bg = pixel(r, q); q += bpp; }
		if (se & 4) { r->fg = pixel(r, q); q += bpp; }
		if (se & 8) q++;
		fill(r, tx, ty, tw, th, r->bg);
		for (size_t s = 0; s < ns; s++) {
			uint16_t c = r->fg;
			if (se & 16) { c = pixel(r, q); q += bpp; }
			int sx = q[0] >> 4, sy = q[0] & 15, sw = (q[1] >> 4) + 1, sh = (q[1] & 15) + 1;
			q += 2;
			if (sx + sw > tw || sy + sh > th) return fail(r, "hextile subrect outside its tile");
			fill(r, tx + sx, ty + sy, sw, sh, c);
		}
		r->boff += off + ns * each;
	}
	return ++r->cur == total ? rect_done(r) : 1;
}



static int st_zlen(Rfb *r)
{
	if (avail(r) < 4) return 0;
	uint32_t n = be32(cur(r));

	if ((uint64_t)n > (uint64_t)r->rw * (uint64_t)r->rh * 4u + 65536u) return fail(r, "ZRLE data too long");
	r->boff += 4;
	r->zleft = n;
	r->ztlen = 0;
	r->cur = 0;
	dirty_add(r, r->rx, r->ry, r->rw, r->rh);
	r->st = ST_ZRLE;
	return 1;
}


static int zrle_tile(Rfb *r)
{
	int across = (r->rw + 63) / 64;
	int tx = r->rx + (r->cur % across) * 64, ty = r->ry + (r->cur / across) * 64;
	int tw = r->rx + r->rw - tx < 64 ? r->rx + r->rw - tx : 64, th = r->ry + r->rh - ty < 64 ? r->ry + r->rh - ty : 64;
	const uint8_t *z = r->zt;
	size_t n = r->ztlen, pos = 1, bpp = (size_t)r->bpp;
	int np = tw * th;
	uint16_t pal[128], *t = r->tile;
#define NEED(k) do { if (pos + (size_t)(k) > n) return 0; } while (0)
	if (n < 1) return 0;
	int rle = z[0] & 128, ps = z[0] & 127;
	if (!rle && ps > 16) return -1;
	if (rle && ps == 1) return -1;
	NEED((size_t)ps * bpp);
	for (int i = 0; i < ps; i++, pos += bpp) pal[i] = pixel(r, z + pos);
	if (!rle && ps == 0) {
		NEED((size_t)np * bpp);
		for (int i = 0; i < np; i++, pos += bpp) t[i] = pixel(r, z + pos);
	} else if (!rle && ps == 1) {
		for (int i = 0; i < np; i++) t[i] = pal[0];
	} else if (!rle) {
		int bits = ps <= 2 ? 1 : ps <= 4 ? 2 : 4, rowb = (tw * bits + 7) / 8;
		NEED((size_t)rowb * (size_t)th);
		for (int j = 0; j < th; j++, pos += (size_t)rowb)
			for (int i = 0; i < tw; i++) {
				int bit = i * bits, v = (z[pos + (size_t)(bit / 8)] >> (8 - bits - bit % 8)) & ((1 << bits) - 1);
				if (v >= ps) return -1;
				t[j * tw + i] = pal[v];
			}
	} else {
		int i = 0;
		while (i < np) {
			uint16_t c;
			int len = 1;
			bool run = true;
			if (ps == 0) {
				NEED(bpp);
				c = pixel(r, z + pos);
				pos += bpp;
			} else {
				NEED(1);
				int v = z[pos++];
				if ((v & 127) >= ps) return -1;
				c = pal[v & 127];
				run = v & 128;
			}
			if (run)
				for (;;) {
					NEED(1);
					int b = z[pos++];
					len += b;
					if (len > np - i) return -1;
					if (b != 255) break;
				}
			if (len > np - i) return -1;
			for (int k = 0; k < len; k++) t[i++] = c;
		}
	}
#undef NEED
	for (int j = 0; j < th; j++) memcpy(&r->fb[(size_t)(ty + j) * r->w + tx], &t[j * tw], (size_t)tw * sizeof *t);
	return (int)pos;
}


static int zinflate(Rfb *r, size_t *made, size_t *used)
{
	size_t in = avail(r) < r->zleft ? avail(r) : r->zleft;
	r->zs.next_in = (Bytef *)(uintptr_t)cur(r);
	r->zs.avail_in = (uInt)in;
	r->zs.next_out = r->zt + r->ztlen;
	r->zs.avail_out = (uInt)(RFB_ZTILE - r->ztlen);
	int z = inflate(&r->zs, Z_SYNC_FLUSH);
	if (z != Z_OK && z != Z_BUF_ERROR) return fail(r, "bad ZRLE zlib data");
	*used = in - r->zs.avail_in;
	*made = RFB_ZTILE - r->ztlen - r->zs.avail_out;
	r->boff += *used;
	r->zleft -= (uint32_t)*used;
	return 0;
}

static int st_zrle(Rfb *r)
{
	int total = ((r->rw + 63) / 64) * ((r->rh + 63) / 64), progress = 0;
	size_t made, used;
	while (r->cur < total) {
		int v = r->ztlen ? zrle_tile(r) : 0;
		if (v < 0) return fail(r, "bad ZRLE tile");
		if (v > 0) {
			memmove(r->zt, r->zt + v, r->ztlen - (size_t)v);
			r->ztlen -= (size_t)v;
			r->cur++;
			progress = 1;
			continue;
		}
		if (r->ztlen == RFB_ZTILE) return fail(r, "ZRLE tile too large");
		if (zinflate(r, &made, &used) < 0) return -1;
		r->ztlen += made;
		if (made || used) { progress = 1; continue; }
		if (r->zleft && !avail(r)) return progress;
		return fail(r, "ZRLE data truncated");
	}
	if (r->ztlen) return fail(r, "ZRLE data after the last tile");

	for (;;) {
		if (zinflate(r, &made, &used) < 0) return -1;
		if (made) return fail(r, "ZRLE data after the last tile");
		if (!r->zleft) break;
		if (!used) return progress;
		progress = 1;
	}
	return rect_done(r);
}



static int step(Rfb *r, Out *o)
{
	switch (r->st) {
	case ST_VERSION: return st_version(r, o);
	case ST_SECCOUNT: return st_seccount(r, o);
	case ST_CHALLENGE: return st_challenge(r, o);
	case ST_SECRESULT: return st_secresult(r, o);
	case ST_REASON: return st_reason(r);
	case ST_SERVERINIT: return st_serverinit(r, o);
	case ST_MSG: return st_msg(r);
	case ST_RECT: return st_rect(r);
	case ST_RAW: return st_raw(r);
	case ST_COPY: return st_copy(r);
	case ST_HEX: return st_hex(r);
	case ST_ZLEN: return st_zlen(r);
	case ST_ZRLE: return st_zrle(r);
	case ST_SKIP: return st_skip(r);
	default: return -1;
	}
}

int rfb_feed(Rfb *r, const uint8_t *in, size_t n, uint8_t *reply, size_t cap, size_t *replyN)
{
	Out o = { reply, reply ? cap : 0, 0 };
	if (replyN) *replyN = 0;
	if (r->st == ST_ERR) return -1;
	int any = 0;
	for (;;) {
		if (r->boff) {
			memmove(r->buf, r->buf + r->boff, r->blen - r->boff);
			r->blen -= r->boff;
			r->boff = 0;
		}
		size_t k = RFB_BUF - r->blen < n ? RFB_BUF - r->blen : n;
		if (k) memcpy(r->buf + r->blen, in, k);
		r->blen += k; in += k; n -= k;
		int v;
		while ((v = step(r, &o)) > 0) any = 1;
		if (replyN) *replyN = o.n;
		if (v < 0) return -1;
		if (!n) break;
		if (!r->boff && r->blen == RFB_BUF) return fail(r, "server message too large");
	}
	return any;
}

int rfb_eof(Rfb *r)
{
	if (r->st == ST_MSG && avail(r) == 0) return 0;
	return fail(r, "connection closed mid-message");
}
