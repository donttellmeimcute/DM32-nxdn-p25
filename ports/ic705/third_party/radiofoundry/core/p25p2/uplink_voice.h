/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef P2_UPLINK_VOICE_H
#define P2_UPLINK_VOICE_H
#include "p2.h"
#include "p2_mac.h"

enum { P2_UPLINK_USEFUL_DIBITS = 168 };
/* Builds the mask beginning at the slot boundary, for all twelve physical slots. */
void p2_uplink_mask(uint32_t wacn, uint16_t sysid, uint16_t nac, uint8_t mask[P2_MASK_BYTES]);
/* The input payload is the output of p2_4v_encode or p2_2v_encode.
 * Output is the 28 ms useful part, with pilots, voice, ESS and DUID. */
bool p2_uplink_voice(unsigned physical_slot, uint8_t duid,
                     const uint8_t payload[P2_PAYLOAD_DIBITS], const uint8_t mask[P2_MASK_BYTES],
                     uint8_t out[P2_UPLINK_USEFUL_DIBITS]);
/* Encodes an inbound IEMI burst with synchronization. Slots 10–11 carry SACCH. */
bool p2_uplink_signalling(unsigned physical_slot, const p2_mac *mac, const uint8_t mask[P2_MASK_BYTES],
                          uint8_t out[P2_UPLINK_USEFUL_DIBITS]);
enum { P2_LCCH_GROUP_REQUEST = 0x41, P2_LCCH_AFFILIATE = 0x68, P2_LCCH_REGISTER = 0x6C };
typedef struct {
    uint32_t source, wacn;
    uint16_t sysid, group;
    uint8_t opcode, svc;
} p2_lcch_request;
/* Builds a scrambled IECI request for the home system. */
bool p2_uplink_lcch_request(unsigned physical_slot, const p2_lcch_request *request,
                            const uint8_t mask[P2_MASK_BYTES], uint8_t out[P2_UPLINK_USEFUL_DIBITS]);
#endif
