/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "uplink_session.h"

#include <stddef.h>

enum { SCHEDULE_AHEAD_US = 2 * P2_SLOT_US, MAX_CLOCK_STEP_US = 500 };

_Static_assert((int)DMR_AMBE_FRAME_BYTES == (int)P2_VCW_BYTES, "AMBE+2 frame length");

static void close_microphone(p2_uplink_session *s)
{
    if (s->microphone && s->microphone->end)
        s->microphone->end(s->microphone->ctx);
    s->microphone = NULL;
}

bool p2_session_begin(p2_uplink_session *s, p25_follow_t *f, const p2_slot_clock *clock,
                      uint32_t now, uint32_t lead, const dmr_voice_source_t *microphone)
{
    if (s->open || !microphone || !microphone->next ||
        !p2_uplink_from_grant(&s->call, f, clock, now, lead, s->mask, &s->next_us))
        return false;
    s->open = true;
    s->produced = false;
    s->preempt = P2_PREEMPT_NONE;
    s->system = f->view.wacn << 12 | f->view.sysid;
    s->unit_id = f->cfg->unit_id ? f->cfg->unit_id : f->view.src;
    s->anchor = *clock;
    s->microphone = microphone;
    if (microphone->begin)
        microphone->begin(microphone->ctx);
    return true;
}

void p2_session_release(p2_uplink_session *s)
{
    if (s->microphone) {
        close_microphone(s);
        p2_uplink_release(&s->call);
    }
}

void p2_session_abort(p2_uplink_session *s)
{
    close_microphone(s);
    s->call.tx.state = P2_TX_IDLE;
    s->open = false;
}

bool p2_session_talker(p2_uplink_session *s, uint32_t source)
{
    if (!s->open)
        return false;
    if (source && s->call.tx.state == P2_TX_VOICE) {
        p2_uplink_talker(&s->call, source);
        if (s->call.tx.state == P2_TX_IDLE) {
            p2_session_abort(s);
            return false;
        }
    }
    return true;
}

bool p2_session_observe(p2_uplink_session *s, const p2_mac *mac)
{
    if (!s->open)
        return false;
    p2_tx *tx = &s->call.tx;
    if ((mac->release_flags & P2_RELEASE_FORCED) && mac->release_target == tx->source &&
        mac->release_nac == tx->nac) {
        if (s->preempt == P2_PREEMPT_NONE) {
            s->preempt = P2_PREEMPT_AUDIO;
            close_microphone(s);
            tx->count = 0;
            tx->ending = true;
            if (tx->state == P2_TX_VOICE || tx->state == P2_TX_PTT) {
                tx->state = P2_TX_END;
                tx->left = P2_TX_END_BURSTS;
            }
        }
        if (!(mac->release_flags & P2_RELEASE_AUDIO))
            s->preempt = P2_PREEMPT_CALL;
    }
    if (s->preempt != P2_PREEMPT_NONE)
        return true;
    uint32_t source;
    uint16_t group;
    bool encrypted;
    if (mac->opcode == P2_MAC_ACTIVE && mac->user) {
        source = mac->user_source;
        if (!source && mac->user_suid) {
            if (mac->user_suid >> 24 != s->system || (mac->user_suid & 0xFFFFFFu) != s->unit_id) {
                p2_session_abort(s);
                return false;
            }
            source = tx->source;
        }
        group = mac->user_group;
        encrypted = (mac->svc & P2_SVC_ENCRYPTED) != 0;
    } else if (mac->opcode == P2_MAC_PTT) {
        source = mac->source;
        group = mac->group;
        encrypted = mac->algid != P2_ALGID_CLEAR;
    } else {
        return true;
    }
    if (encrypted || (source && source != s->call.tx.source) || (group && group != s->call.tx.group)) {
        p2_session_abort(s);
        return false;
    }
    return p2_session_talker(s, source && group ? source : 0);
}

p2_session_result p2_session_poll(p2_uplink_session *s, const p2_slot_clock *clock, uint32_t now,
                                  uint32_t min_lead, bool local_gap, bool ready, uint32_t *start_us,
                                  uint8_t dibits[P2_UPLINK_USEFUL_DIBITS])
{
    if (!s->open)
        return P2_SESSION_END;

    if (s->call.tx.state == P2_TX_IDLE) {
        if (s->produced && (int32_t)(s->last_end_us - now) > 0)
            return P2_SESSION_WAIT;
        p2_session_abort(s);
        return P2_SESSION_END;
    }
    uint8_t nearest;
    uint32_t nearest_us;
    uint8_t channel = s->call.channel;
    int32_t newer = (int32_t)(clock->start_us - s->anchor.start_us);
    if (newer > 0 && (clock->streak >= 2 || (local_gap && clock->resumed))) {
        if ((uint32_t)newer >= P2_CLOCK_HOLD_US || now - clock->start_us >= P2_CLOCK_FRESH_US) {
            p2_session_abort(s);
            return P2_SESSION_ABORT;
        }
        unsigned steps = ((uint32_t)newer + P2_SLOT_US / 2u) / P2_SLOT_US;
        int32_t shift = newer - (int32_t)(steps * P2_SLOT_US);
        if (steps >= P2_CLOCK_SLOTS || (s->anchor.slot + steps) % P2_CLOCK_SLOTS != clock->slot ||
            shift > MAX_CLOCK_STEP_US || shift < -MAX_CLOCK_STEP_US || !(clock->voice_channels & (1u << channel))) {
            p2_session_abort(s);
            return P2_SESSION_ABORT;
        }
        s->anchor = *clock;
    }
    bool tracking = clock->start_us == s->anchor.start_us && clock->slot == s->anchor.slot;
    bool fresh = tracking && p2_slot_clock_next(clock, channel, now, 0, &nearest, &nearest_us);
    bool recovering = tracking && clock->resumed && s->anchor.resumed && now - clock->start_us < P2_CLOCK_FRESH_US;
    if (!fresh && (!s->produced || !(local_gap || recovering) ||
        !p2_slot_clock_hold(&s->anchor, channel, now, &nearest, &nearest_us))) {
        p2_session_abort(s);
        return P2_SESSION_ABORT;
    }
    if ((int32_t)(s->next_us - now) > SCHEDULE_AHEAD_US)
        return P2_SESSION_WAIT;

    uint8_t slot = s->call.next_slot;
    bool emits = p2_uplink_slot_emits(&s->call, slot);
    unsigned ahead = (slot + P2_CLOCK_SLOTS - nearest) % P2_CLOCK_SLOTS;
    uint32_t when = nearest_us + ahead * P2_SLOT_US;
    int32_t clock_step = (int32_t)(when - s->next_us);
    if (min_lead >= SCHEDULE_AHEAD_US || ahead > 2 || clock_step > MAX_CLOCK_STEP_US ||
        clock_step < -MAX_CLOCK_STEP_US || (emits && when - now < min_lead)) {
        p2_session_abort(s);
        return P2_SESSION_ABORT;
    }
    if (when - now > SCHEDULE_AHEAD_US)
        return P2_SESSION_WAIT;
    if (!fresh && emits && when + P2_SLOT_US - s->anchor.start_us > P2_CLOCK_HOLD_US) {
        if (when - now > min_lead)
            return P2_SESSION_WAIT;
        p2_session_abort(s);
        return P2_SESSION_ABORT;
    }

    if (s->microphone) {
        uint8_t voice[P2_VCW_BYTES];
        // DMR and Phase 2 map the same four AMBE+2 words to the same 72 air bits.
        while (s->call.tx.count < P2_TX_QUEUE && s->microphone->next(voice, s->microphone->ctx))
            p2_uplink_queue(&s->call, voice);
    }
    if (!ready && emits)
        return P2_SESSION_WAIT;
    s->next_us = when + P2_SLOT_US;
    p2_uplink_result result = p2_uplink_slot(&s->call, slot, true, dibits);
    if (s->call.tx.ending)
        close_microphone(s);
    if (result == P2_UPLINK_QUIET)
        return P2_SESSION_WAIT;
    s->produced = true;
    s->last_end_us = when + P2_SLOT_US;
    *start_us = when;
    return P2_SESSION_BURST;
}
