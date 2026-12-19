/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef P2_UPLINK_GRANT_H
#define P2_UPLINK_GRANT_H

#include "p25/p25_follow.h"
#include "p2_clock.h"
#include "uplink_call.h"

/* Arm a fresh scheduler from the follower on its granted downlink. The mask
 * buffer must live until the call ends. No modem or RF writes occur here. */
bool p2_uplink_from_grant(p2_uplink_call *call, p25_follow_t *f,
                          const p2_slot_clock *clock, uint32_t now, uint32_t lead_us,
                          uint8_t mask[P2_MASK_BYTES], uint32_t *first_us);

#endif
