/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "uplink_pcm.h"
#include "hcpm8.h"
#include <string.h>

bool p2_uplink_render_deviation(const uint8_t dibits[P2_UPLINK_USEFUL_DIBITS],
                                int16_t out[P2_UPLINK_SLOT_SAMPLES])
{
    static const int8_t levels[] = { 1, 3, -1, -3 };
    hcpm8_state mod = { 0 };
    unsigned n = 0;

    for (unsigned i = 0; i < P2_UPLINK_USEFUL_DIBITS; i++)
        if (dibits[i] > 3)
            return false;

    // The centered pulse is implemented causally, with a delay of two symbols.
    for (unsigned i = 0; i < 4; i++) n += hcpm8_guard(&mod, out + n);
    for (unsigned i = 0; i < P2_UPLINK_USEFUL_DIBITS; i++)
        n += hcpm8_push(&mod, levels[dibits[i]], out + n);
    for (unsigned i = 0; i < 8; i++) n += hcpm8_guard(&mod, out + n);
    return n == P2_UPLINK_SLOT_SAMPLES;
}

bool p2_uplink_render(const uint8_t dibits[P2_UPLINK_USEFUL_DIBITS], p2_uplink_pcm *out)
{
    static const uint16_t ramp[] = { 0, 9597, 32768, 55938 };
    enum { GUARD_SAMPLES = 8, RAMP_SAMPLES = 4, n = P2_UPLINK_SLOT_SAMPLES };
    if (!p2_uplink_render_deviation(dibits, out->deviation))
        return false;

    memset(out->envelope, 0, sizeof out->envelope);
    for (unsigned i = 0; i < RAMP_SAMPLES; i++) {
        out->envelope[GUARD_SAMPLES - RAMP_SAMPLES + i] = ramp[i];
        out->envelope[n - GUARD_SAMPLES + i] = i == 0 ? UINT16_MAX : ramp[RAMP_SAMPLES - i];
    }
    for (unsigned i = GUARD_SAMPLES; i < n - GUARD_SAMPLES; i++)
        out->envelope[i] = UINT16_MAX;
    return true;
}
