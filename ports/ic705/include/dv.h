// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
#ifndef DV705_H
#define DV705_H
#include "air/air_softmodem.h"
#include "nxdn/nxdn.h"
#include "p25/p25.h"
#include "ysf/ysf_rx.h"
#include "ysf/ysf_tx.h"
#include "p25p2/p2_pcm.h"
#include "p25p2/uplink_pcm.h"
#include "p25p2/uplink_session.h"
#include "ysf/ysf_modem.h"
#include "nxdn/nxdn_modem.h"
#include "mbe/imbe.h"
#include "mbe/mbe_est.h"

typedef enum { DN, VW, DMR, N48, N96, P1, P2, DV_COUNT } dv_mode;
typedef struct {
    dv_mode mode;
    uint32_t src, group, wacn;
    uint16_t nac, sysid;
    uint8_t ran, cc, slot, dgid;
    bool narrow;
    char callsign[11];
} dv_config;

typedef struct {
    imbe_state_t encoder;
    mbe_est_state_t estimator;
    imbe_dec_state_t decoder;
    mbe_state_t synth;
    mbe_frame_t prev, cur;
    mbe_params_t params;
    int32_t work[MBE_BUF_WORDS];
} dv_imbe;
void dv_imbe_init(dv_imbe *v);
void dv_imbe_encode(dv_imbe *v, const int16_t pcm[160], uint8_t word[11]);
int dv_imbe_decode(dv_imbe *v, const uint8_t word[11], uint8_t errors, int16_t pcm[160]);

// An 8 kHz baseband stream, in 1/4 Hz units, with an independent 16-bit amplitude.
// Time is a relative sample index. The sink must consume both arrays synchronously.
typedef bool (*dv_sink)(void *, uint32_t, const int16_t *, const uint16_t *, unsigned);
typedef struct {
    dv_config c;
    union { p25_call_tx_t p; nxdn_call_tx_t n; ysf_tx_config y; };
    union { ysf_mod fast; nxdn_mod slow; };
    int8_t sym[16];
    uint32_t symbols, samples;
    uint8_t words[5][11], count, phase, lc[9], emb[4][4];
    uint32_t total;
    dv_sink out;
    void *ctx;
    bool live;
} dv_tx;
bool dv_begin(dv_tx *, const dv_config *, dv_sink, void *);
bool dv_push(dv_tx *, const uint8_t *word, unsigned size);
bool dv_end(dv_tx *);
// P2 uses the actual granted-carrier state and an absolute ADC clock.
bool dv_p2_begin(p2_uplink_session *, p25_follow_t *, const p2_slot_clock *,
                 uint32_t now, uint32_t tuned_rx_hz, const dmr_voice_source_t *);
p2_session_result dv_p2_poll(p2_uplink_session *, const p2_slot_clock *,
                 uint32_t now, uint32_t *start_us, p2_uplink_pcm *slot);

typedef void (*dv_voice)(void *, const uint8_t *, unsigned size, uint8_t errors);
typedef struct {
    uint8_t history[132], seq;
    unsigned pos, valid, wait, age;
    int16_t audio[512];
    unsigned write,filled;
    uint64_t sync;
    bool armed, voice;
} dv_dmr;
typedef struct {
    dv_config c;
    union { p25_call_rx_t p; nxdn_call_rx_t n; ysf_rx_t y; p2_pcm p2; dv_dmr d; };
    air_framer_t fr;
    air_softmodem_t modem;
    uint8_t hard[P25_UNIT_BYTES_MAX];
    int8_t soft[P25_UNIT_SYMS_MAX];
    uint32_t frames, words, rejected, gaps, next_us, src, group;
    uint8_t code;
    char call[11];
    bool running, clear;
    dv_voice voice;
    void *ctx;
} dv_rx;
bool dv_listen(dv_rx *, const dv_config *, uint16_t counts_per_khz, dv_voice, void *);
void dv_gap(dv_rx *);
void dv_samples(dv_rx *, const int16_t *, uint16_t count, uint32_t first_us);
bool dv_dmr_data(const uint8_t frame[33], uint8_t *cc, uint8_t *kind, uint8_t lc[9]);
void dv_dmr_build(uint8_t frame[33], const uint8_t lc[9], uint8_t cc, bool end);
void dv_dmr_voice(uint8_t frame[33], const uint8_t words[5][11], uint8_t cc,
                  uint8_t seq, const uint8_t fragments[4][4]);
extern const air_profile_t dv_dmr_profile;
void dv_dmr_feed(dv_rx *, const air_chunk_t *);
#endif
