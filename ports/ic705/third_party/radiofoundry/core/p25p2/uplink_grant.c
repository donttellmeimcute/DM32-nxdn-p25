/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "uplink_grant.h"

bool p2_uplink_from_grant(p2_uplink_call *call, p25_follow_t *f,
                          const p2_slot_clock *clock, uint32_t now, uint32_t lead_us,
                          uint8_t mask[P2_MASK_BYTES], uint32_t *first_us)
{
    const p25_follow_view_t *v = &f->view;
    uint8_t slot;
    uint32_t when;

    if (call->tx.state != P2_TX_IDLE || !f->cfg->tdma_tx || f->tuning || !f->acc.ptt || f->acc.talk_taken ||
        v->state != P25_FOLLOW_VOICE || v->req != P25_REQ_TALK || !v->voice_tdma ||
        v->unit_call || v->enc || !v->talk_hz || !v->voice_hz ||
        v->wacn > 0xFFFFFu || v->sysid > 0xFFFu || v->nac > 0xFFFu ||
        !p2_slot_clock_next(clock, v->voice_slot, now, lead_us, &slot, &when))
        return false;

    p2_uplink_mask(v->wacn, v->sysid, v->nac, mask);
    if (!p2_uplink_begin(call, v->nac, v->voice_slot, slot, v->src, v->tg, mask))
        return false;
    f->acc.talk_taken = true;
    *first_us = when;
    return true;
}
