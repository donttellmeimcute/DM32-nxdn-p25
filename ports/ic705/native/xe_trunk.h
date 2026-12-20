// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
#ifndef XE_TRUNK_H
#define XE_TRUNK_H
#include <stdint.h>

/* Single owner (voc task), except the read-only display label.
 * start_us is in the unwrapped SHARC input sample domain, modulo 2^32.
 * A transport must preserve RX during the call and cancel pending slots
 * synchronously. The ordinary Open705 PTT and play ring cannot do that. */
struct xe_timed_port {
    uint32_t wacn, unit, cc_in;
    uint16_t sysid, nac;
    int (*allowed)(uint32_t hz);
    int (*control)(uint32_t hz, uint16_t nac, const uint8_t block[12]);
    int (*schedule)(uint32_t hz, uint32_t start_us, uint8_t physical, const int16_t dev[240], const uint16_t amp[240]);
    int (*next_word)(uint8_t ambe[9]);
    void (*cancel)(void);
};
enum xe_net_state {
    XE_OFF, XE_HUNT, XE_LCCH_HUNT, XE_CC, XE_LCCH, XE_TUNE, XE_A, XE_B, XE_LOCK_A, XE_LOCK_B, XE_LOSS
};
void xe_net_open(uint32_t cc, uint16_t tg, uint32_t ms, void (*voice)(const uint8_t *),
                 const struct xe_timed_port *port);
void xe_net_close(void);
uint32_t xe_net_target(void);
int xe_net_settled(uint32_t hz, uint32_t ms);
void xe_net_tick(uint32_t ms);
void xe_net_gap(void);
/* A marker follows each block of 24 discriminator samples. */
void xe_net_input(int marker, int16_t sample);
int xe_net_ptt(int down);
int xe_net_state(void);
const char *xe_net_label(void);
#endif
