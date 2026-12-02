// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z



#ifndef PV_WS_FRAME_H
#define PV_WS_FRAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { WS_OP_CONT = 0, WS_OP_TEXT = 1, WS_OP_BIN = 2, WS_OP_CLOSE = 8, WS_OP_PING = 9, WS_OP_PONG = 10 };


enum {
	WS_CLOSE_NORMAL = 1000, WS_CLOSE_AWAY = 1001, WS_CLOSE_PROTOCOL = 1002, WS_CLOSE_NO_STATUS = 1005,
	WS_CLOSE_ABNORMAL = 1006, WS_CLOSE_TOO_BIG = 1009
};

#define WS_MAX_HDR      14u
#define WS_MAX_FRAME    (256u * 1024u)
#define WS_MAX_CONTROL  125u




size_t ws_encode(uint8_t *out, size_t cap, int opcode, const uint8_t *p, size_t n, const uint8_t mask[4]);

typedef struct { int opcode; bool fin; size_t hdr, len; } WsHdr;



int  ws_decode_hdr(const uint8_t *in, size_t n, WsHdr *h);


size_t ws_close_payload(uint8_t out[WS_MAX_CONTROL], int code, const char *reason);


bool ws_close_parse(const uint8_t *p, size_t n, int *code, char *reason, size_t rn);



typedef enum { WSE_DATA = 1, WSE_PING, WSE_PONG, WSE_CLOSE } WsEvType;

typedef struct {
	WsEvType type;
	int      opcode;
	const uint8_t *p;
	size_t   n;
	int      code;
	char     reason[124];
} WsEvent;

typedef struct {
	uint8_t *buf; size_t cap, len, off;
	uint8_t *msg; size_t msgCap, msgLen;
	int      msgOp;
	bool     inMsg;
} WsRx;

void ws_rx_init(WsRx *r, uint8_t *buf, size_t cap, uint8_t *msg, size_t msgCap);

uint8_t *ws_rx_space(WsRx *r, size_t *room);
void ws_rx_commit(WsRx *r, size_t n);

int  ws_rx_next(WsRx *r, WsEvent *ev);






size_t ws_upgrade_request(char *out, size_t cap, const char *host, int port, const char *path, const char *key,
                          const char *extraHeader);




int  ws_upgrade_check(const char *resp, size_t n, const char *accept, size_t *hdrLen, int *status);

bool ws_accept_input(const char *key, char *out, size_t n);

#endif
