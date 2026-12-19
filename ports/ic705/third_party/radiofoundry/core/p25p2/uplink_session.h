/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef P2_UPLINK_SESSION_H
#define P2_UPLINK_SESSION_H

#include "dmr/call/dmr_call.h"
#include "uplink_grant.h"

enum { P2_PREEMPT_NONE, P2_PREEMPT_CALL, P2_PREEMPT_AUDIO };

typedef struct {
    p2_uplink_call call;
    uint8_t mask[P2_MASK_BYTES];
    const dmr_voice_source_t *microphone;
    uint32_t next_us, last_end_us, system, unit_id;
    p2_slot_clock anchor;
    bool open, produced;
    uint8_t preempt;
} p2_uplink_session;

typedef enum {
    P2_SESSION_WAIT,
    P2_SESSION_BURST,
    P2_SESSION_END,
    P2_SESSION_ABORT,
} p2_session_result;

bool p2_session_begin(p2_uplink_session *s, p25_follow_t *f, const p2_slot_clock *clock,
                      uint32_t now, uint32_t lead, const dmr_voice_source_t *microphone);
void p2_session_release(p2_uplink_session *s);
void p2_session_abort(p2_uplink_session *s);
/* False revokes this call. Cancel pending bursts immediately. */
bool p2_session_talker(p2_uplink_session *s, uint32_t source);
/* A decoded MAC PDU from the assigned voice channel. */
bool p2_session_observe(p2_uplink_session *s, const p2_mac *mac);
/* The transport may postpone taking a burst until the preparation deadline.
 * On ABORT the caller must cancel all bursts accepted but not yet sent. */
p2_session_result p2_session_poll(p2_uplink_session *s, const p2_slot_clock *clock, uint32_t now,
                                  uint32_t min_lead, bool local_gap, bool ready, uint32_t *start_us,
                                  uint8_t dibits[P2_UPLINK_USEFUL_DIBITS]);

#endif
