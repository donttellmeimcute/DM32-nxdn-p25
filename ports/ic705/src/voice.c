// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
#include "dv.h"
#include <string.h>
static imbe_enc_mem_t encode_state(dv_imbe *v)
{
    return (imbe_enc_mem_t){ &v->encoder, &v->estimator, &v->params, v->work };
}
static imbe_mem_t decode_state(dv_imbe *v)
{
    return (imbe_mem_t){ &v->decoder, &v->params, { &v->synth, &v->prev, &v->cur, v->work } };
}
void dv_imbe_init(dv_imbe *v)
{
    memset(v, 0, sizeof *v);
    imbe_enc_mem_t e = encode_state(v);
    imbe_mem_t d = decode_state(v);
    imbe_enc_init(&e);
    imbe_dec_init(&d);
}
void dv_imbe_encode(dv_imbe *v, const int16_t pcm[160], uint8_t word[11])
{
    imbe_enc_mem_t e = encode_state(v);
    imbe_enc_frame(&e, pcm, word);
}
int dv_imbe_decode(dv_imbe *v, const uint8_t word[11], uint8_t errors, int16_t pcm[160])
{
    imbe_mem_t d = decode_state(v);
    return imbe_dec_frame(&d, word, errors, pcm);
}
