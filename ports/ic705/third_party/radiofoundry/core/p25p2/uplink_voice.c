/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "uplink_voice.h"
#include "p2_lcch_crc.h"
#include <string.h>

#define LFSR_BITS 44u
#define LFSR_MASK ((UINT64_C(1) << LFSR_BITS) - 1u)
#include "uplink_basis.inc"

// BBAC-1 Annex E. Six guard symbols precede the 168 modulated dibits.
enum { GUARD_DIBITS = 6, INBOUND_SYNC_DIBITS = 22 };
static const uint8_t duid_positions[] = { 46, 83, 132, 169 };
static const uint8_t pilot_b[] = { 2, 0, 2, 0 };

static void put_suffix(uint8_t out[P2_UPLINK_USEFUL_DIBITS], uint8_t duid)
{
    uint8_t encoded = p2_duid_encode(duid);
    for (unsigned field = 0; field < 4; field++)
        out[duid_positions[field] - GUARD_DIBITS] = (uint8_t)((encoded >> (6u - 2u * field)) & 3u);
    memcpy(out + P2_UPLINK_USEFUL_DIBITS - sizeof pilot_b, pilot_b, sizeof pilot_b);
}

static uint64_t apply(const uint64_t basis[LFSR_BITS], uint64_t state)
{
    uint64_t value = 0;
    for (unsigned k = 0; k < LFSR_BITS; k++)
        if ((state >> k) & 1u)
            value ^= basis[k];
    return value;
}

void p2_uplink_mask(uint32_t wacn, uint16_t sysid, uint16_t nac, uint8_t mask[P2_MASK_BYTES])
{
    uint64_t state = (uint64_t)(wacn & 0xFFFFFu) << 24 | (uint64_t)(sysid & 0xFFFu) << 12 | (nac & 0xFFFu);
    state = apply(jump_2p43, state ? state : LFSR_MASK);
    p2_mask((uint32_t)(state >> 24), (uint16_t)(state >> 12), (uint16_t)state, mask);
}

bool p2_uplink_voice(unsigned physical_slot, uint8_t duid,
                     const uint8_t payload[P2_PAYLOAD_DIBITS], const uint8_t mask[P2_MASK_BYTES],
                     uint8_t out[P2_UPLINK_USEFUL_DIBITS])
{
    if (physical_slot >= 10 || (duid != P2_DUID_4V && duid != P2_DUID_2V))
        return false;

    static const uint8_t pilot_a[] = { 0, 2, 0, 2 };
    static const uint8_t outbound_payload[] = { 1, 38, 74, 123 };
    static const uint8_t lengths[] = { 36, 36, 48, 36 };
    unsigned symbol = 10;
    unsigned offset = physical_slot * 180;
    memcpy(out, pilot_a, sizeof pilot_a);
    for (unsigned field = 0; field < 4; field++) {
        for (unsigned d = 0; d < lengths[field]; d++, symbol++)
            out[symbol - GUARD_DIBITS] = payload[outbound_payload[field] + d] ^ p2_mask_dibit(mask, offset + symbol);
        symbol++;
    }
    put_suffix(out, duid);
    return true;
}

static void inbound_signalling(unsigned physical_slot, uint8_t duid, const uint8_t *data, unsigned omitted,
                               const uint8_t *mask, uint8_t out[P2_UPLINK_USEFUL_DIBITS])
{
    uint8_t codeword[63] = { 0 };
    for (unsigned i = 0; i < 35 - omitted; i++) {
        unsigned bit = 6u * i;
        unsigned adjacent = (unsigned)data[bit / 8] << 8 | data[bit / 8 + 1];
        codeword[omitted + i] = (uint8_t)((adjacent >> (10u - (bit & 7u))) & 63u);
    }
    p2_rs_encode(codeword);

    // BBAC-A table 11 uses 22 dibits for the inbound sync.
    const uint64_t sync = UINT64_C(0x5F577D577FF);
    for (unsigned i = 0; i < INBOUND_SYNC_DIBITS; i++)
        out[i] = (uint8_t)((sync >> (42u - 2u * i)) & 3u);
    unsigned field = 0, message_dibit = 0;
    unsigned offset = physical_slot * 180;
    for (unsigned i = 28; i < duid_positions[3]; i++) {
        if (i == duid_positions[field]) {
            field++;
            continue;
        }
        unsigned word = codeword[omitted + message_dibit / 3];
        uint8_t dibit = (uint8_t)((word >> (4 - 2 * (message_dibit % 3))) & 3u);
        out[i - GUARD_DIBITS] = mask ? dibit ^ p2_mask_dibit(mask, offset + i) : dibit;
        message_dibit++;
    }
    put_suffix(out, duid);
}

bool p2_uplink_signalling(unsigned physical_slot, const p2_mac *mac, const uint8_t mask[P2_MASK_BYTES],
                          uint8_t out[P2_UPLINK_USEFUL_DIBITS])
{
    if (physical_slot >= P2_SUPERFRAME_BURSTS)
        return false;
    bool end = mac->opcode == P2_MAC_END_PTT;
    bool sacch = physical_slot >= 10;
    if (!end && (!mask || (mac->opcode != P2_MAC_PTT && !(sacch && mac->opcode == P2_MAC_ACTIVE))))
        return false;

    // IEMI uses 144 bits plus CRC-12, with nine shortened symbols.
    uint8_t data[20] = { 0 };
    if (!p2_mac_build(mac, data, P2_FACCH_BYTES))
        return false;
    uint16_t crc = p2_crc12(data, 144);
    data[18] = (uint8_t)(crc >> 4);
    data[19] = (uint8_t)(crc << 4);
    // MAC_END_PTT conveys the color code and goes out without scrambling.
    uint8_t duid = sacch ? (end ? P2_DUID_SACCH : P2_DUID_SACCH_S)
                         : (end ? P2_DUID_FACCH : P2_DUID_FACCH_S);
    inbound_signalling(physical_slot, duid, data, 9, end ? NULL : mask, out);
    return true;
}

bool p2_uplink_lcch_request(unsigned physical_slot, const p2_lcch_request *request,
                            const uint8_t mask[P2_MASK_BYTES], uint8_t out[P2_UPLINK_USEFUL_DIBITS])
{
    if (!mask || physical_slot >= P2_SUPERFRAME_BURSTS || !request->source || request->source > 0xFFFFFFu ||
        request->wacn > 0xFFFFFu || request->sysid > 0xFFFu)
        return false;

    // BBAD-A 2.2.3. MAC_SIGNAL has offset 7 and null information in the unused content.
    uint8_t data[18] = { 0x1C, request->opcode };
    unsigned source_at;
    switch (request->opcode) {
    case P2_LCCH_REGISTER:
        data[2] = 10;
        data[3] = 0x60; // AABC-E 2.3.39. Valid capabilities and half-rate two-slot TDMA.
        data[4] = (uint8_t)(request->wacn >> 12);
        data[5] = (uint8_t)(request->wacn >> 4);
        data[6] = (uint8_t)(request->wacn << 4 | request->sysid >> 8);
        data[7] = (uint8_t)request->sysid;
        source_at = 8;
        break;
    case P2_LCCH_AFFILIATE:
        if (!request->group)
            return false;
        data[2] = 9;
        data[3] = (uint8_t)(request->sysid >> 8);
        data[4] = (uint8_t)request->sysid;
        data[5] = (uint8_t)(request->group >> 8);
        data[6] = (uint8_t)request->group;
        source_at = 7;
        break;
    case P2_LCCH_GROUP_REQUEST:
        if (!request->group)
            return false;
        data[2] = request->svc;
        data[3] = (uint8_t)(request->group >> 8);
        data[4] = (uint8_t)request->group;
        source_at = 5;
        break;
    default:
        return false;
    }
    data[source_at] = (uint8_t)(request->source >> 16);
    data[source_at + 1] = (uint8_t)(request->source >> 8);
    data[source_at + 2] = (uint8_t)request->source;
    uint16_t crc = p2_lcch_crc16(data, 120);
    data[15] = (uint8_t)(crc >> 8);
    data[16] = (uint8_t)crc;
    // BBAE Table 1 always scrambles IECI. The two reserved bits after the CRC are zero.
    inbound_signalling(physical_slot, 4, data, 12, mask, out);
    return true;
}
