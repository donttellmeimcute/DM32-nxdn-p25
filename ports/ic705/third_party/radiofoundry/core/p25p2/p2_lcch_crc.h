/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef P2_LCCH_CRC_H
#define P2_LCCH_CRC_H

#include <stdint.h>

static inline uint16_t p2_lcch_crc16(const uint8_t *data, unsigned bits)
{
    uint16_t crc = 0;
    for (unsigned i = 0; i < bits; i++) {
        unsigned bit = (data[i / 8] >> (7u - i % 8)) & 1u;
        unsigned feedback = (crc >> 15) ^ bit;
        crc = (uint16_t)(crc << 1);
        if (feedback)
            crc ^= 0x1021u;
    }
    return crc ^ 0xFFFFu;
}

#endif
