// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
#include "keepawake.h"

#include <3ds.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define KA_STACK (8 * 1024)

typedef struct { struct sockaddr_in sa; int gen; } KaArg;

static volatile int s_gen;
static volatile bool s_on;
static volatile int  s_threads;

static bool resolve(const char *host, struct sockaddr_in *sa)
{
	memset(sa, 0, sizeof *sa);
	sa->sin_family = AF_INET;
	sa->sin_port = htons(KEEPAWAKE_PORT);
	if (inet_aton(host, &sa->sin_addr)) return true;
	struct addrinfo hint, *res = NULL;
	memset(&hint, 0, sizeof hint);
	hint.ai_family = AF_INET;
	hint.ai_socktype = SOCK_DGRAM;
	if (getaddrinfo(host, NULL, &hint, &res) != 0 || !res) return false;
	sa->sin_addr = ((struct sockaddr_in *)res->ai_addr)->sin_addr;
	freeaddrinfo(res);
	return true;
}

static void run(void *p)
{
	KaArg *a = p;
	struct sockaddr_in sa = a->sa;
	int fd = socket(AF_INET, SOCK_DGRAM, 0);
	if (fd >= 0) {
		const char byte = 0;
		while (s_on && a->gen == s_gen) {

			if (aptIsActive()) sendto(fd, &byte, 1, 0, (struct sockaddr *)&sa, sizeof sa);

			for (int i = 0; i < KEEPAWAKE_EVERY_MS / 10 && s_on && a->gen == s_gen; i++) svcSleepThread(10 * 1000000LL);
		}
		closesocket(fd);
	}
	free(a);
	__atomic_sub_fetch(&s_threads, 1, __ATOMIC_SEQ_CST);
}

bool keepawake_start(const char *host)
{
	if (!host || !host[0]) return false;
	KaArg *a = calloc(1, sizeof *a);
	if (!a) return false;
	if (!resolve(host, &a->sa)) { free(a); return false; }
	a->gen = ++s_gen;
	s_on = true;
	__atomic_add_fetch(&s_threads, 1, __ATOMIC_SEQ_CST);
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	if (prio < 0x3F) prio++;
	if (!threadCreate(run, a, KA_STACK, prio, -2, true)) {
		s_on = false;
		__atomic_sub_fetch(&s_threads, 1, __ATOMIC_SEQ_CST);
		free(a);
		return false;
	}
	return true;
}

void keepawake_stop(void)
{
	s_on = false;
	s_gen++;
}

bool keepawake_active(void) { return s_on; }

bool keepawake_wait(int ms)
{
	for (int waited = 0; __atomic_load_n(&s_threads, __ATOMIC_SEQ_CST) > 0 && waited < ms; waited += 5)
		svcSleepThread(5 * 1000000LL);
	return __atomic_load_n(&s_threads, __ATOMIC_SEQ_CST) == 0;
}

bool keepawake_stop_wait(void)
{
	keepawake_stop();
	return keepawake_wait(100);
}
