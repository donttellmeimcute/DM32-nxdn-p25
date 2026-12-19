// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
#include "xe_tx.h"
#include "ambe.h"
#include "imbe.h"
#include <string.h>

_Static_assert(IMBE_ENC_DELAY == 1 && AMBE_ENC_DELAY == 1, "recheck flush");
_Static_assert(IMBE_N == 160 && AMBE_N == 160, "microphone rate");
static union { imbe_encoder i; ambe_encoder a; } enc;
static int full_rate;

void xe_encoder_init(int full)
{
    full_rate = full;
    if (full) imbe_enc_init(&enc.i);
    else ambe_enc_init(&enc.a);
}

int xe_encode(const int16_t *mic, uint8_t *bits)
{
    if (!full_rate) return ambe_enc_frame(&enc.a, mic, bits) ? 9 : 0;
    uint8_t u[88];
    if (!imbe_enc_frame(&enc.i, mic, u)) return 0;
    memset(bits,0,11);
    for (int i=0;i<88;i++) bits[i/8] |= (u[i]&1u) << (7-i%8);
    return 11;
}
