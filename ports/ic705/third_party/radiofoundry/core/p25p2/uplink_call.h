/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef P2_UPLINK_CALL_H
#define P2_UPLINK_CALL_H
#include "p2_call.h"
#include "uplink_voice.h"

/* The radio is receive-only until its PHY provides a valid slot clock and grant.
 * The bank calls one step for every physical slot starting from a known ultraframe.
 * The mask is kept by the caller and must outlive the call. */
typedef struct {
    p2_tx tx;
    const uint8_t *mask;
    uint8_t channel, next_slot, unanswered;
    bool saw_talker;
} p2_uplink_call;

typedef enum {
    P2_UPLINK_QUIET,
    P2_UPLINK_VOICE,
    P2_UPLINK_SIGNALLING,
} p2_uplink_result;

bool p2_uplink_begin(p2_uplink_call *call, uint16_t nac, uint8_t logical_channel, uint8_t first_slot,
                     uint32_t source, uint16_t group, const uint8_t mask[P2_MASK_BYTES]);
bool p2_uplink_queue(p2_uplink_call *call, const uint8_t voice[P2_VCW_BYTES]);
void p2_uplink_release(p2_uplink_call *call);
/* A verified outbound talker SACCH. A different nonzero talker revokes the call. */
void p2_uplink_talker(p2_uplink_call *call, uint32_t source);
/* Whether this physical turn needs space in the transmitter. */
bool p2_uplink_slot_emits(const p2_uplink_call *call, uint8_t slot);
p2_uplink_result p2_uplink_slot(p2_uplink_call *call, uint8_t slot, bool timing_valid,
                                uint8_t out[P2_UPLINK_USEFUL_DIBITS]);
#endif
