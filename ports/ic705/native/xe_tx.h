// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
#ifndef XE_TX_H
#define XE_TX_H
#include <stdint.h>
enum xe_mode { XE_DN, XE_VW, XE_DMR, XE_N48, XE_N96, XE_P1, XE_P2_LAB };
struct xe_profile {
    enum xe_mode mode;
    uint32_t source, group;
    uint8_t cc, ran, channel;
    char call[9];
};
int xe_start(const struct xe_profile *p);
void xe_release(void);
int xe_tick(int16_t mic, int16_t *dev, uint8_t *tag);
int xe_failed(void);
void xe_encoder_init(int full);
int xe_encode(const int16_t *mic, uint8_t *bits);
#endif
