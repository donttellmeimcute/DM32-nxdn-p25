/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 lyra XE1POC (changes) */
#ifndef P2_PCM_H
#define P2_PCM_H
#include "p2_call.h"
#include "p2_clock.h"

typedef struct {
    int16_t history[20];
    uint16_t last;
    uint16_t score;
    uint8_t matches;
    bool inverted : 1;
    bool next_short : 1;
    bool spacing_known : 1;
} p2_pcm_phase;

/* A receiver can enter on either S-ISCH in a pair. Only the first
 * consecutive match determines which spacing must come next. A missed
 * header preserves that position, but cannot qualify for fast lock. */
static inline bool p2_pcm_candidate(p2_pcm_phase *phase, uint16_t now, bool inverted, uint16_t score)
{
    uint16_t span = (uint16_t)(now - phase->last);
    bool one = span == P2_BURST_DIBITS;
    bool three = span == 3u * P2_BURST_DIBITS;
    bool consecutive = (one || three) && (!phase->spacing_known || one == phase->next_short);
    bool missed = span == 4u * P2_BURST_DIBITS;
    if (phase->matches && phase->inverted == inverted && (consecutive || missed)) {
        if (phase->matches < 4) {
            phase->matches++;
            phase->score += score;
        }
        if (consecutive) {
            phase->spacing_known = true;
            phase->next_short = three;
        }
    } else {
        phase->matches = 1;
        phase->score = score;
        phase->spacing_known = false;
    }
    phase->last = now;
    phase->inverted = inverted;
    // Fast acquisition still passes the hard sync check and the normal
    // slot, group and clear voice gates. Retain four hits for weaker fits.
    return phase->matches == 4 ||
           (consecutive && phase->matches >= 2 && phase->score >= 900u * phase->matches);
}

typedef struct {
    p2_rx rx;
    p2_pcm_phase search[16];
    int16_t input[32];
    uint32_t samples;
    uint32_t track_sample;
    uint32_t samples_epoch_us;
    p2_slot_clock clock;
    uint32_t resume_us;
    int32_t bias;
    int32_t gain;
    int16_t previous[3];
    int8_t eq[5];  /* Q7 corrections: one back, one ahead, two back, three back, center */
    uint16_t symbols;
    uint8_t track_tick;
    uint8_t head;
    uint8_t resume_slot, resume_voice;
    uint32_t acquisitions;
} p2_pcm;

void p2_pcm_reset(p2_pcm *p);
/* Try the predicted header after a discontinuity. One header alone cannot authorize a TX slot. */
void p2_pcm_resume(p2_pcm *p, uint32_t first_us);
void p2_pcm_resume_from(p2_pcm *p, uint32_t first_us, p2_slot_clock anchor);
void p2_pcm_push(p2_pcm *p, const int16_t *pcm, unsigned n, uint32_t first_us);
#endif
