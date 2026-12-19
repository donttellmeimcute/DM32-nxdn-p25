// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
#include "dv.h"
#include <string.h>
enum { PREPARE_US = 9000 };
bool dv_p2_begin(p2_uplink_session *s, p25_follow_t *f, const p2_slot_clock *clock,
                 uint32_t now, uint32_t hz, const dmr_voice_source_t *mic)
{
    if (!s || !f || !clock || !f->cfg || !hz || hz != f->view.voice_hz ||
        !(f->cfg->flags & P25_FOLLOW_TX) || !f->cfg->unit_id || f->view.src != p25_follow_source(f) ||
        f->cfg->talk_group != f->view.tg || !f->view.tg ||
        (f->cfg->sysid != P25_FOLLOW_SYSID_ANY && f->cfg->sysid != f->view.sysid) ||
        (f->cfg->wacn != P25_FOLLOW_WACN_ANY && f->cfg->wacn != f->view.wacn))
        return false;
    return p2_session_begin(s, f, clock, now, PREPARE_US, mic);
}
p2_session_result dv_p2_poll(p2_uplink_session *s, const p2_slot_clock *clock,
                 uint32_t now, uint32_t *start_us, p2_uplink_pcm *slot)
{
    uint8_t bits[P2_UPLINK_USEFUL_DIBITS];
    if (slot) memset(slot, 0, sizeof *slot);
    if (start_us) *start_us = 0;
    if (!s || !clock || !slot || !start_us) {
        if (s) p2_session_abort(s);
        return P2_SESSION_ABORT;
    }
    p2_session_result rc = p2_session_poll(s, clock, now, PREPARE_US, false, true, start_us, bits);
    if (rc == P2_SESSION_BURST && !p2_uplink_render(bits, slot)) {
        p2_session_abort(s);
        *start_us = 0;
        return P2_SESSION_ABORT;
    }
    return rc;
}
