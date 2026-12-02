// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "seal.h"
#include <3ds.h>
#include <mbedtls/base64.h>
#include <mbedtls/gcm.h>
#include <mbedtls/sha256.h>
#include <string.h>
#include "profile.h"

#define CONSOLE_SALT 0x7A3E5u
#define IV_LEN       12
#define TAG_LEN      16
#define MAX_PLAIN    255
#define PREFIX       "v2:"
#define PREFIX_LEN   3
#define AAD_MAX      400

static const char LABEL[] = "POCKETVE-KEK-v1";
static const char AAD_V2[] = "POCKETVE-SECRET-v2";


static size_t make_aad(const char *ctx, unsigned char out[AAD_MAX])
{
	if (!ctx || !ctx[0]) return 0;
	size_t cl = strlen(ctx), ll = sizeof AAD_V2 - 1;
	if (ll + 1 + cl > AAD_MAX) return 0;
	memcpy(out, AAD_V2, ll);
	out[ll] = 0x1F;
	memcpy(out + ll + 1, ctx, cl);
	return ll + 1 + cl;
}

static unsigned char s_key[32];
static bool s_ready;

bool seal_ready(void) { return s_ready; }


static bool self_test(void)
{
	static const char t[] = "pocketve-self-test";
	char a[96], b[96], back[32];
	bool ok = seal_seal(t, "ctx-a", a, sizeof a) && seal_seal(t, "ctx-a", b, sizeof b) && strcmp(a, b) != 0 &&
	          seal_open(a, "ctx-a", back, sizeof back) && strcmp(back, t) == 0 &&
	          seal_open(b, "ctx-a", back, sizeof back) && strcmp(back, t) == 0 &&
	          !seal_open(a, "ctx-b", back, sizeof back) && back[0] == 0;
	if (ok) {

		a[PREFIX_LEN + 24] = (char)(a[PREFIX_LEN + 24] == 'A' ? 'B' : 'A');
		ok = !seal_open(a, "ctx-a", back, sizeof back) && back[0] == 0;
	}
	pv_wipe(a, sizeof a);
	pv_wipe(b, sizeof b);
	pv_wipe(back, sizeof back);
	return ok;
}

bool seal_init(void)
{
	if (s_ready) return true;
	u64 hash = 0;
	u32 dev = 0;
	bool ok = false;


	unsigned char probe[16];
	if (R_FAILED(sslcGenerateRandomData(probe, sizeof probe))) return false;
	pv_wipe(probe, sizeof probe);

	if (R_FAILED(cfguInit())) return false;
	Result rh = CFGU_GenHashConsoleUnique(CONSOLE_SALT, &hash);
	cfguExit();
	if (R_FAILED(rh) || hash == 0) goto done;
	if (R_FAILED(psInit())) goto done;
	Result rd = PS_GetDeviceId(&dev);
	psExit();
	if (R_FAILED(rd) || dev == 0) goto done;

	mbedtls_sha256_context c;
	mbedtls_sha256_init(&c);
	ok = mbedtls_sha256_starts_ret(&c, 0) == 0 &&
	     mbedtls_sha256_update_ret(&c, (const unsigned char *)LABEL, sizeof LABEL - 1) == 0 &&
	     mbedtls_sha256_update_ret(&c, (const unsigned char *)&hash, sizeof hash) == 0 &&
	     mbedtls_sha256_update_ret(&c, (const unsigned char *)&dev, sizeof dev) == 0 &&
	     mbedtls_sha256_finish_ret(&c, s_key) == 0;
	mbedtls_sha256_free(&c);

done:
	pv_wipe(&hash, sizeof hash);
	pv_wipe(&dev, sizeof dev);
	s_ready = ok;
	if (ok) ok = self_test();
	if (!ok) { pv_wipe(s_key, sizeof s_key); s_ready = false; }
	return ok;
}

void seal_exit(void)
{
	pv_wipe(s_key, sizeof s_key);
	s_ready = false;
}

bool seal_seal(const char *plain, const char *ctx, char *outB64, size_t n)
{
	if (!s_ready || !plain || !outB64 || n == 0) return false;
	outB64[0] = 0;
	size_t len = strlen(plain);
	if (len == 0 || len > MAX_PLAIN) return false;
	size_t raw = IV_LEN + TAG_LEN + len;
	if (n < PREFIX_LEN + 4 * ((raw + 2) / 3) + 1) return false;

	unsigned char aad[AAD_MAX];
	size_t aadLen = make_aad(ctx, aad);
	if (!aadLen) return false;
	unsigned char buf[IV_LEN + TAG_LEN + MAX_PLAIN];
	if (R_FAILED(sslcGenerateRandomData(buf, IV_LEN))) return false;

	mbedtls_gcm_context g;
	mbedtls_gcm_init(&g);
	int rc = mbedtls_gcm_setkey(&g, MBEDTLS_CIPHER_ID_AES, s_key, 256);
	if (rc == 0)
		rc = mbedtls_gcm_crypt_and_tag(&g, MBEDTLS_GCM_ENCRYPT, len, buf, IV_LEN,
		                               aad, aadLen,
		                               (const unsigned char *)plain, buf + IV_LEN + TAG_LEN, TAG_LEN, buf + IV_LEN);
	mbedtls_gcm_free(&g);

	size_t olen = 0;
	if (rc == 0) {
		memcpy(outB64, PREFIX, PREFIX_LEN);
		rc = mbedtls_base64_encode((unsigned char *)outB64 + PREFIX_LEN, n - PREFIX_LEN, &olen, buf, raw);
	}
	pv_wipe(buf, sizeof buf);
	if (rc != 0) { pv_wipe(outB64, n); return false; }
	return true;
}

bool seal_open(const char *b64, const char *ctx, char *plain, size_t n)
{
	if (!plain || n == 0) return false;
	plain[0] = 0;
	if (!s_ready || !b64) return false;


	if (strncmp(b64, PREFIX, PREFIX_LEN) != 0) return false;
	unsigned char aad[AAD_MAX];
	size_t aadLen = make_aad(ctx, aad);
	if (!aadLen) return false;

	unsigned char raw[IV_LEN + TAG_LEN + MAX_PLAIN], out[MAX_PLAIN];
	size_t len = 0, bl = strlen(b64 + PREFIX_LEN);
	if (bl > 4 * ((sizeof raw + 2) / 3)) return false;
	if (mbedtls_base64_decode(raw, sizeof raw, &len, (const unsigned char *)b64 + PREFIX_LEN, bl) != 0 ||
	    len <= IV_LEN + TAG_LEN)
		return false;
	size_t ct = len - IV_LEN - TAG_LEN;
	if (ct >= n) return false;

	mbedtls_gcm_context g;
	mbedtls_gcm_init(&g);
	int rc = mbedtls_gcm_setkey(&g, MBEDTLS_CIPHER_ID_AES, s_key, 256);
	if (rc == 0)

		rc = mbedtls_gcm_auth_decrypt(&g, ct, raw, IV_LEN, aad, aadLen,
		                              raw + IV_LEN, TAG_LEN, raw + IV_LEN + TAG_LEN, out);
	mbedtls_gcm_free(&g);

	bool ok = rc == 0 && memchr(out, 0, ct) == NULL;
	if (ok) {
		memcpy(plain, out, ct);
		plain[ct] = 0;
	}
	pv_wipe(out, sizeof out);
	pv_wipe(raw, sizeof raw);
	return ok;
}

bool seal_random(void *buf, size_t n, void *ctx)
{
	(void)ctx;
	if (!buf || !n || n > 0xFFFFFFFFu) return false;
	return R_SUCCEEDED(sslcGenerateRandomData(buf, (u32)n));
}
