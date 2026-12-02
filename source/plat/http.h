// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z










#pragma once
#include <stdbool.h>
#include <stddef.h>

typedef struct PvConn PvConn;

typedef struct {
	long   status;
	char  *body;
	size_t len;
	float  ms;
	float  tlsMs;
	bool   reused;
	float  dnsMs, connectMs, ttfbMs;
	char   err[96];
} PvResp;

#define HTTP_MAX_BODY (8u * 1024u * 1024u)



bool    http_init(void);
void    http_exit(void);


extern const char HTTP_FIRST_CONTACT[45];


PvConn *http_open(const char *host, int port, const char *authHeader                                ,
                  const char pinSha256B64[45]                         );


bool    http_req(PvConn *c, const char *method, const char *path, const char *formBody, PvResp *r);


bool    http_peer_pin(PvConn *c, char out[45]);


bool    http_peer_cert_sha256(const PvConn *c, unsigned char out[32]);

const char *http_peer_err(const PvConn *c);
void    http_close(PvConn *c);
void    http_free(PvResp *r);



bool    http_random(void *out, size_t n);







void   *http_tunnel_open(PvConn *c, char *err, size_t en);

void    http_tunnel_close(void *h);

void    http_forget_profile(const char *host, int port, const char *pinSha256B64);

bool    http_auth_line(const PvConn *c, char *out, size_t n);
bool    http_endpoint(const PvConn *c, char *host, size_t hn, int *port);
