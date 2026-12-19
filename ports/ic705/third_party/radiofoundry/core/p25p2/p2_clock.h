/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef P2_CLOCK_H
#define P2_CLOCK_H

#include "p2.h"

enum {
    P2_SLOT_US = 1000000 * P2_BURST_DIBITS / P2_SYMBOL_RATE,
    P2_CLOCK_SLOTS = 4 * P2_SUPERFRAME_BURSTS,
    P2_CLOCK_FRESH_US = 2 * P2_SLOT_US,
    P2_CLOCK_HOLD_US = (P2_SUPERFRAME_BURSTS + 2) * P2_SLOT_US,
};

typedef struct {
    uint32_t start_us;
    uint8_t slot, streak;
    uint8_t voice_channels : 2, control_channels : 2;
    bool resumed;
} p2_slot_clock;

uint64_t p2_slot_header(uint8_t slot, bool flag);
/* slot_us is the midpoint of the received ISCH field, in the radio's ADC clock. */
void p2_slot_clock_isch(p2_slot_clock *clock, uint64_t header, uint32_t slot_us);
/* Predict the first physical slot strictly beyond the lead time for this VCH. */
bool p2_slot_clock_next(const p2_slot_clock *clock, uint8_t vch, uint32_t now,
                        uint32_t lead_us, uint8_t *slot, uint32_t *start_us);
/* Predict inbound LCCH timing. The access procedure still determines whether transmission is allowed. */
bool p2_slot_clock_next_lcch(const p2_slot_clock *clock, uint32_t now, uint32_t lead_us,
                             uint8_t *slot, uint32_t *start_us);
/* Only for a running call with a preexisting lock and a local receive interruption. */
bool p2_slot_clock_hold(const p2_slot_clock *clock, uint8_t vch, uint32_t now,
                        uint8_t *slot, uint32_t *start_us);

#endif
