/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "p2_clock.h"

enum { PERIOD_TOLERANCE_US = 250 };

uint64_t p2_slot_header(uint8_t slot, bool flag)
{
    unsigned physical = slot % P2_SUPERFRAME_BURSTS;
    if (p2_burst_has_sync(physical))
        return P2_S_ISCH;
    return p2_isch_encode(p2_isch_value((uint8_t)(physical & 1u), (uint8_t)(physical / 4u), flag,
                                       (uint8_t)(slot / P2_SUPERFRAME_BURSTS)));
}

static bool expected_header(p2_slot_clock *clock, unsigned slot, uint64_t header)
{
    unsigned physical = slot % P2_SUPERFRAME_BURSTS;
    if (p2_burst_has_sync(physical))
        return header == P2_S_ISCH;

    uint8_t vch = (uint8_t)(physical & 1u);
    uint8_t base = p2_isch_value(vch, (uint8_t)(physical / 4u), false,
                                 (uint8_t)(slot / P2_SUPERFRAME_BURSTS));
    uint64_t clear = p2_slot_header((uint8_t)slot, false);
    uint64_t flag = p2_slot_header((uint8_t)slot, true);
    unsigned bit = 1u << vch;
    if (header == clear || header == flag) {
        clock->voice_channels |= bit;
        clock->control_channels &= ~bit;
        return true;
    }
    // BBAC-A table 15. Apply the high-bit rows for the DCH and LCCH cosets.
    uint64_t dch = p2_isch_encode(base | 0x80u);
    uint64_t lcch = dch ^ UINT64_C(0x8816ce36d7);
    bool dual = header == (lcch ^ clear ^ flag);
    if (header != dch && header != lcch && !dual)
        return false;
    clock->voice_channels &= ~bit;
    if (header == dch)
        clock->control_channels &= ~bit;
    else if (dual)
        clock->control_channels |= bit;
    else
        clock->control_channels = bit;
    return true;
}

void p2_slot_clock_isch(p2_slot_clock *clock, uint64_t header, uint32_t slot_us)
{
    clock->resumed = false;
    if (clock->streak) {
        unsigned next = (clock->slot + 1u) % P2_CLOCK_SLOTS;
        uint32_t elapsed = slot_us - clock->start_us;
        if (elapsed >= P2_SLOT_US - PERIOD_TOLERANCE_US &&
            elapsed <= P2_SLOT_US + PERIOD_TOLERANCE_US &&
            expected_header(clock, next, header)) {
            clock->start_us = slot_us;
            clock->slot = (uint8_t)next;
            clock->streak = 2;
            return;
        }
    }

    clock->streak = clock->voice_channels = clock->control_channels = 0;
    uint8_t errors;
    int fields = p2_isch_decode(header, &errors);
    if (fields < 0 || errors != 0)
        return;
    unsigned type = (unsigned)fields >> 7;
    unsigned lch = ((unsigned)fields >> 5) & 3u;
    unsigned loc = ((unsigned)fields >> 3) & 3u;
    if (lch >= 2 || loc >= 3 || (type != 0 && type != 3))
        return;
    clock->start_us = slot_us;
    clock->slot = (uint8_t)(((unsigned)fields & 3u) * P2_SUPERFRAME_BURSTS + 4u * loc + lch);
    if (type == 0)
        clock->voice_channels = 1u << lch;
    else
        clock->control_channels = 1u << lch;
    clock->streak = 1;
}

static bool project(const p2_slot_clock *clock, uint8_t vch, uint32_t age, uint32_t lead,
                    uint8_t *slot, uint32_t *start_us)
{
    if (vch >= 2 || !(clock->voice_channels & (1u << vch)))
        return false;
    uint32_t steps = (age + lead) / P2_SLOT_US + 1u;
    *slot = (uint8_t)((clock->slot + steps) % P2_CLOCK_SLOTS);
    *start_us = clock->start_us + steps * P2_SLOT_US;
    return true;
}

bool p2_slot_clock_next(const p2_slot_clock *clock, uint8_t vch, uint32_t now,
                        uint32_t lead_us, uint8_t *slot, uint32_t *start_us)
{
    uint32_t age = now - clock->start_us;
    return clock->streak >= 2 && age < P2_CLOCK_FRESH_US && lead_us < P2_CLOCK_FRESH_US &&
           project(clock, vch, age, lead_us, slot, start_us);
}

bool p2_slot_clock_next_lcch(const p2_slot_clock *clock, uint32_t now, uint32_t lead_us,
                             uint8_t *slot, uint32_t *start_us)
{
    uint32_t age = now - clock->start_us;
    if (clock->streak < 2 || !clock->control_channels || age >= P2_CLOCK_FRESH_US || lead_us >= P2_CLOCK_FRESH_US)
        return false;
    unsigned step = (age + lead_us) / P2_SLOT_US + 1u;
    for (unsigned i = 0; i < 3; i++, step++) {
        unsigned next = (clock->slot + step) % P2_CLOCK_SLOTS;
        // BBAC-A Figure 1 swaps the inbound channel at every physical slot.
        unsigned channel = p2_burst_channel(next % P2_SUPERFRAME_BURSTS) ^ 1u;
        if (clock->control_channels & (1u << channel)) {
            *slot = (uint8_t)next;
            *start_us = clock->start_us + step * P2_SLOT_US;
            return true;
        }
    }
    return false;
}

bool p2_slot_clock_hold(const p2_slot_clock *clock, uint8_t vch, uint32_t now,
                        uint8_t *slot, uint32_t *start_us)
{
    uint32_t age = now - clock->start_us;
    return (clock->streak >= 2 || clock->resumed) && age < P2_CLOCK_HOLD_US &&
           project(clock, vch, age, 0, slot, start_us);
}
