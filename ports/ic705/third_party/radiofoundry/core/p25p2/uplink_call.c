/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "uplink_call.h"

enum { ULTRA_SLOTS = 4 * P2_SUPERFRAME_BURSTS, NOT_SENT = UINT8_MAX };

bool p2_uplink_begin(p2_uplink_call *call, uint16_t nac, uint8_t logical_channel, uint8_t first_slot,
                     uint32_t source, uint16_t group, const uint8_t mask[P2_MASK_BYTES])
{
    p2_tx_init(&call->tx, nac);
    if (!mask || nac > 0xFFFu || logical_channel > 1 || first_slot >= ULTRA_SLOTS ||
        !source || source >= 0xFFFFFFu || !group)
        return false;
    p2_tx_begin(&call->tx, group, source);
    call->channel = logical_channel;
    call->mask = mask;
    call->next_slot = first_slot;
    call->unanswered = NOT_SENT;
    call->saw_talker = false;
    return true;
}

bool p2_uplink_queue(p2_uplink_call *call, const uint8_t voice[P2_VCW_BYTES])
{
    return p2_tx_voice(&call->tx, voice);
}

void p2_uplink_release(p2_uplink_call *call)
{
    p2_tx *tx = &call->tx;
    if (tx->state == P2_TX_PTT && tx->left == P2_TX_PTT_BURSTS)
        tx->state = P2_TX_IDLE;  // PTT released before the first assigned slot
    tx->ending = true;
}

void p2_uplink_talker(p2_uplink_call *call, uint32_t source)
{
    if (call->tx.state != P2_TX_VOICE)
        return;
    if (source != 0 && source != call->tx.source) {
        call->tx.state = P2_TX_IDLE;
        return;
    }
    call->saw_talker = true;
    call->unanswered = 0;
}

static p2_uplink_result signalling(p2_uplink_call *call, unsigned physical, p2_mac *mac, uint8_t *out)
{
    if (!p2_uplink_signalling(physical, mac, call->mask, out)) {
        call->tx.state = P2_TX_IDLE;
        return P2_UPLINK_QUIET;
    }
    return P2_UPLINK_SIGNALLING;
}

bool p2_uplink_slot_emits(const p2_uplink_call *call, uint8_t slot)
{
    unsigned physical = slot % P2_SUPERFRAME_BURSTS;
    const p2_tx *tx = &call->tx;
    if (tx->state == P2_TX_IDLE)
        return false;
    // Figure 7-5. The inbound slot parity is opposite the logical VCH number.
    if (physical < 10)
        return (physical & 1u) != call->channel;
    return physical == 10u + call->channel && tx->state == P2_TX_VOICE && !tx->ending &&
           slot / P2_SUPERFRAME_BURSTS != 3;
}

p2_uplink_result p2_uplink_slot(p2_uplink_call *call, uint8_t slot, bool timing_valid,
                                uint8_t out[P2_UPLINK_USEFUL_DIBITS])
{
    p2_tx *tx = &call->tx;
    if (tx->state == P2_TX_IDLE)
        return P2_UPLINK_QUIET;
    if (!timing_valid || slot != call->next_slot) {
        tx->state = P2_TX_IDLE;
        return P2_UPLINK_QUIET;
    }
    call->next_slot = (slot + 1u) % ULTRA_SLOTS;
    unsigned physical = slot % P2_SUPERFRAME_BURSTS;
    if (slot == 0 && tx->state == P2_TX_VOICE) {
        // Close the previous ultraframe after either outbound SACCH slot.
        // The ultraframe that contained the PTT may have been partial.
        if (call->saw_talker || call->unanswered == NOT_SENT)
            call->unanswered = 0;
        else if (++call->unanswered >= 2) {
            tx->ending = true;
            tx->count = 0;
        }
        call->saw_talker = false;
    }

    if (!p2_uplink_slot_emits(call, slot))
        return P2_UPLINK_QUIET;
    if (physical >= 10) {
        p2_mac mac = { .opcode = P2_MAC_ACTIVE, .offset = (uint8_t)((5 - tx->cycle) % 5),
                       .user = true, .svc = 4, .user_group = tx->group, .user_source = tx->source };
        return signalling(call, physical, &mac, out);
    }
    if (tx->state == P2_TX_PTT) {
        p2_mac mac = { .opcode = P2_MAC_PTT, .offset = (uint8_t)(tx->left - 1),
                       .algid = P2_ALGID_CLEAR, .source = tx->source, .group = tx->group };
        if (!--tx->left)
            tx->state = P2_TX_VOICE;
        return signalling(call, physical, &mac, out);
    }
    if (tx->state == P2_TX_VOICE && tx->ending && !tx->count) {
        tx->state = P2_TX_END;
        tx->left = P2_TX_END_BURSTS;
    }
    if (tx->state == P2_TX_END) {
        p2_mac mac = { .opcode = P2_MAC_END_PTT, .nac = tx->nac, .source = tx->source, .group = tx->group };
        if (!--tx->left)
            tx->state = P2_TX_IDLE;
        return signalling(call, physical, &mac, out);
    }

    uint8_t payload[P2_PAYLOAD_DIBITS];
    uint8_t type = p2_tx_burst(tx, physical, payload);
    if (!p2_uplink_voice(physical, type, payload, call->mask, out)) {
        tx->state = P2_TX_IDLE;
        return P2_UPLINK_QUIET;
    }
    return P2_UPLINK_VOICE;
}
