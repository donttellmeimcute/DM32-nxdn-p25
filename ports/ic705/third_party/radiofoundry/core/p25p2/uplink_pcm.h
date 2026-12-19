/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef P2_UPLINK_PCM_H
#define P2_UPLINK_PCM_H

#include "uplink_voice.h"

enum { P2_UPLINK_SAMPLE_HZ = 8000, P2_UPLINK_SLOT_SAMPLES = 240 };
typedef struct {
    int16_t deviation[P2_UPLINK_SLOT_SAMPLES];     /* Frequency in 0.25 Hz units. */
    uint16_t envelope[P2_UPLINK_SLOT_SAMPLES];     /* Nominal amplitude, 0..65535. */
} p2_uplink_pcm;

/* Produces a complete 30 ms slot including guards, in memory. */
bool p2_uplink_render_deviation(const uint8_t dibits[P2_UPLINK_USEFUL_DIBITS],
                                int16_t out[P2_UPLINK_SLOT_SAMPLES]);
bool p2_uplink_render(const uint8_t dibits[P2_UPLINK_USEFUL_DIBITS], p2_uplink_pcm *out);

#endif
