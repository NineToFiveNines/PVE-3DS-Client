// SPDX-License-Identifier: MIT
// Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z


#ifndef PV_D3DES_H
#define PV_D3DES_H

#include <stdint.h>


void des_encrypt_block(const uint8_t key[8], const uint8_t in[8], uint8_t out[8]);



void vnc_auth_response(const uint8_t pw[8], const uint8_t challenge[16], uint8_t out[16]);

#endif
