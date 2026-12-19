/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 lyra XE1POC (changes) */
#include "p2_pcm.h"
#include <limits.h>
#include <string.h>
#include "p2_pcm_taps.inc"

enum {
    SEARCH = 16, SYNC = P2_ISCH_DIBITS, COEFFICIENTS = 23, SAMPLE_US = 125,
    LAST_HEADER_SYMBOL_US = (SYNC / 2u - 1u) * 1000000u / P2_SYMBOL_RATE,
    RESUME_WARMUP_US = 5000, RESUME_TOLERANCE_US = 300,
};
static const int8_t levels[] = { 1, 3, -1, -3 };

void p2_pcm_reset(p2_pcm *p)
{
    memset(p->search, 0, sizeof p->search);
    memset(p->input, 0, sizeof p->input);
    p->samples = 0;
    p->symbols = 0;
    p->head = 0;
    p->resume_voice = 0;
    memset(p->eq, 0, sizeof p->eq);
    memset(p->previous, 0, sizeof p->previous);
    p->clock = (p2_slot_clock){ 0 };
    p2_rx_reset(&p->rx);
}

void p2_pcm_resume(p2_pcm *p, uint32_t first_us)
{
    p2_slot_clock anchor = p->clock;
    if (!p->rx.locked || anchor.streak < 2)
        anchor.voice_channels = 0;
    p2_pcm_resume_from(p, first_us, anchor);
}

void p2_pcm_resume_from(p2_pcm *p, uint32_t first_us, p2_slot_clock anchor)
{
    p2_pcm_reset(p);
    uint32_t age = first_us - anchor.start_us;
    if (!anchor.voice_channels || age >= P2_CLOCK_HOLD_US)
        return;
    unsigned steps = (age + RESUME_WARMUP_US + P2_SLOT_US - 1u) / P2_SLOT_US;
    if (steps * P2_SLOT_US >= P2_CLOCK_HOLD_US)
        return;
    p->resume_slot = (uint8_t)((anchor.slot + steps) % P2_CLOCK_SLOTS);
    p->resume_us = anchor.start_us + steps * P2_SLOT_US;
    p->resume_voice = anchor.voice_channels;
}

static int16_t symbol(const p2_pcm *p, uint32_t sample, unsigned tick)
{
    const int16_t *taps = p2_pcm_taps[tick];
    unsigned first = (sample - 10u) & 31u;
    int32_t value = 0;
    for (unsigned k = 0; k < COEFFICIENTS; k++)
        value += p->input[(first + k) & 31u] * (int32_t)taps[k];
    value /= 16384;
    if (value > INT16_MAX) return INT16_MAX;
    if (value < INT16_MIN) return INT16_MIN;
    return (int16_t)value;
}

static unsigned dibit(int16_t value, int32_t gain, int32_t bias)
{
    int32_t centered = ((int32_t)value * 256 - bias);
    if (gain < 0) {
        centered = -centered;
        gain = -gain;
    }
    if (centered < 0)
        return centered < -2 * gain ? 3u : 2u;
    return centered > 2 * gain ? 1u : 0u;
}

// S-ISCH is balanced and contains only the two outer levels. Avoid
// extracting 40-bit fields on every probe of the 16 search phases.
#define SYNC_LEVEL(i) (((P2_S_ISCH >> (38u - 2u * (i))) & 2u) ? -3 : 3)
static const int8_t sync_levels[SYNC] = {
    SYNC_LEVEL(0), SYNC_LEVEL(1), SYNC_LEVEL(2), SYNC_LEVEL(3), SYNC_LEVEL(4),
    SYNC_LEVEL(5), SYNC_LEVEL(6), SYNC_LEVEL(7), SYNC_LEVEL(8), SYNC_LEVEL(9),
    SYNC_LEVEL(10), SYNC_LEVEL(11), SYNC_LEVEL(12), SYNC_LEVEL(13), SYNC_LEVEL(14),
    SYNC_LEVEL(15), SYNC_LEVEL(16), SYNC_LEVEL(17), SYNC_LEVEL(18), SYNC_LEVEL(19)
};
#undef SYNC_LEVEL

static void sync_fit(const p2_pcm_phase *phase, unsigned head, uint64_t header, int32_t *bias,
                     int32_t *gain, uint32_t *score)
{
    int32_t sx = 0, sy = 0, sxy = 0, sxx = 0, syy = 0;
    bool sync = header == P2_S_ISCH;
    if (sync)
        syy = SYNC * 9;
    for (unsigned k = 0; k < SYNC; k++) {
        int32_t x = phase->history[head] / 16;
        if (++head == SYNC) head = 0;
        int32_t y = sync_levels[k];
        if (!sync) {
            y = levels[(header >> (38u - 2u * k)) & 3u];
            sy += y;
            syy += y * y;
        }
        sx += x;
        sxy += x * y;
        sxx += x * x;
    }
    int32_t cov = SYNC * sxy - sx * sy;
    int32_t xx = SYNC * sxx - sx * sx;
    int32_t yy = SYNC * syy - sy * sy;
    uint64_t product = (uint64_t)xx * yy;
    uint64_t matched = (int64_t)cov * cov;

    *score = 0;
    if (!product || matched * 100 < product * 81 || !cov) return;
    *score = (uint32_t)(1000 * matched / product);
    *gain = (int32_t)((int64_t)cov * 4096 / yy);
    *bias = (sx * 4096 - *gain * sy) / SYNC;
}

// Only a known S-ISCH trains the discriminator equalizer. Work in units of
// 32 ADC counts so residuals and the sums of squares fit in signed 32 bits.
static int32_t neighbor(const int16_t *x, unsigned i, unsigned tap, int32_t off)
{
    static const int8_t delays[] = { -1, 1, -2, -3, 0 };
    return x[(int)i + delays[tap]] / 32 - off;
}

static int32_t residual(const int16_t *x, unsigned i, const int8_t eq[5], int32_t off, int32_t gain)
{
    int32_t prediction = 0;
    for (unsigned j = 0; j < 5; ++j)
        prediction += eq[j] * neighbor(x, i, j, off);
    int32_t known = sync_levels[i];
    return x[i] / 32 - off - gain * known - prediction / 128;
}

// Four coordinate-descent passes over the 16 inner symbols. Validate the
// improvement on the actual sync before using the coefficients on payload.
static bool __attribute__((noinline)) train_eq(const int16_t *x, int32_t bias, int32_t gain, int8_t eq[5])
{
    int32_t off = bias / 8192, level = gain / 8192;
    if (level > -4 && level < 4)
        return false;
    int32_t before = 0, after = 0;
    for (unsigned i = 3; i < SYNC - 1; ++i) {
        int32_t e = residual(x, i, eq, off, level);
        before += e * e;
    }
    if (before < 2 * level * level)
        return false;
    for (unsigned pass = 0; pass < 4; ++pass) {
        for (unsigned j = 0; j < 5; ++j) {
            int32_t cross = 0, power = 0;
            for (unsigned i = 3; i < SYNC - 1; ++i) {
                int32_t v = neighbor(x, i, j, off);
                cross += v * residual(x, i, eq, off, level);
                power += v * v;
            }
            if (power < 128)
                return false;
            int32_t q = eq[j] + cross / (power / 128);
            eq[j] = (int8_t)(q < -48 ? -48 : q > 48 ? 48 : q);
        }
    }
    for (unsigned i = 3; i < SYNC - 1; ++i) {
        int32_t e = residual(x, i, eq, off, level);
        after += e * e;
    }
    return after < before / 2 && after <= 8 * level * level;
}

static void __attribute__((noinline)) track_levels(p2_pcm *p, const int16_t *x, uint32_t score,
                                                   int32_t bias, int32_t gain)
{
    int8_t eq[5] = { 0 };
    if (!train_eq(x, bias, gain, eq)) {
        if (score < 900)
            return;
        memset(eq, 0, sizeof eq);
    }
    memcpy(p->eq, eq, sizeof eq);
    p->gain = gain;
    p->bias = bias;
}

static void track_from(p2_pcm *p, unsigned tick, unsigned phase)
{
    unsigned next = tick + phase + 16u;
    p->track_sample = p->samples - 16u + next / 12u;
    p->track_tick = next % 12u;
    p->acquisitions++;
}

// Keep the reacquisition frame off the call path that decodes a whole burst.
static bool __attribute__((noinline)) resume_header(p2_pcm *p, unsigned tick)
{
    uint64_t expected = p2_slot_header(p->resume_slot, false);
    uint64_t alternate = p2_slot_header(p->resume_slot, true);
    uint64_t decoded = 0;
    unsigned best = SEARCH;
    uint32_t best_score = 0, best_time = 0;
    int32_t best_bias = 0, best_gain = 0;
    uint32_t base = p->samples_epoch_us + (p->samples - 16u) * SAMPLE_US;
    int32_t d = (int32_t)(base - LAST_HEADER_SYMBOL_US - p->resume_us);
    if (d > RESUME_TOLERANCE_US) {
        p->resume_voice = 0;
        return false;
    }
    for (unsigned k = 0; k < SEARCH; k++) {
        uint32_t time = base + ((tick + k) * SAMPLE_US + 6u) / 12u - LAST_HEADER_SYMBOL_US;
        int32_t drift = (int32_t)(time - p->resume_us);
        if (drift < -RESUME_TOLERANCE_US || drift > RESUME_TOLERANCE_US)
            continue;
        const p2_pcm_phase *phase = &p->search[k];
        for (unsigned opt = 0; opt < (expected == alternate ? 1u : 2u); opt++) {
            uint64_t word = opt == 0 ? expected : alternate;
            uint32_t score;
            int32_t bias, gain;
            sync_fit(phase, p->head, word, &bias, &gain, &score);
            if (score <= best_score || (gain < 0) != (p->gain < 0))
                continue;
            uint64_t recovered = 0;
            for (unsigned i = 0; i < SYNC; i++)
                recovered = (recovered << 2) | dibit(phase->history[(p->head + i) % SYNC], gain, bias);
            if (recovered == word) {
                best = k;
                best_score = score;
                best_time = time;
                best_bias = bias;
                best_gain = gain;
                decoded = recovered;
            }
        }
    }
    if (best == SEARCH)
        return false;
    p->bias = best_bias;
    p->gain = best_gain;
    p->rx.locked = p->rx.known = true;
    p->rx.shift = decoded;
    p->rx.pos = SYNC;
    p->rx.burst = (uint8_t)((p->resume_slot + P2_SUPERFRAME_BURSTS - 1u) % P2_SUPERFRAME_BURSTS);
    for (unsigned i = 0; i < SYNC; i++)
        p->rx.buf[i] = (uint8_t)((decoded >> (38u - 2u * i)) & 3u);
    p->clock = (p2_slot_clock){ .start_us = best_time, .slot = p->resume_slot,
                               .streak = 1, .voice_channels = p->resume_voice, .resumed = true };
    p->resume_voice = 0;
    track_from(p, tick, best);
    return true;
}

static void search_symbol(p2_pcm *p, unsigned tick)
{
    unsigned best = SEARCH;
    unsigned score_best = 0, header_score = 0;
    int32_t best_bias = 0, best_gain = 0;
    unsigned write = p->head;
    p->head = (p->head + 1u) % SYNC;
    for (unsigned k = 0; k < SEARCH; k++) {
        p2_pcm_phase *phase = &p->search[k];
        unsigned offset = tick + k;
        phase->history[write] = symbol(p, p->samples - 16u + offset / 12u, offset % 12u);
        uint32_t score;
        int32_t bias, gain;
        sync_fit(phase, p->head, P2_S_ISCH, &bias, &gain, &score);
        if (!score) continue;
        if (p2_pcm_candidate(phase, p->symbols, gain < 0, (uint16_t)score) && phase->score > score_best) {
            best = k;
            score_best = phase->score;
            header_score = score;
            best_bias = bias;
            best_gain = gain;
        }
    }
    if (p->resume_voice && resume_header(p, tick))
        return;
    if (best == SEARCH) return;
    p->bias = best_bias;
    p->gain = best_gain;
    for (unsigned k = 0; k < SYNC; k++)
        p2_rx_dibit(&p->rx, dibit(p->search[best].history[(p->head + k) % SYNC], p->gain, p->bias));
    if (p->rx.locked) {
        // The first I-ISCH can be the only chance to learn the voice slot
        // before the PTT. Reuse an idle phase instead of adding stack space.
        int16_t *header = p->search[(best + 1u) % SEARCH].history;
        for (unsigned i = 0; i < SYNC; ++i)
            header[i] = p->search[best].history[(p->head + i) % SYNC];
        track_levels(p, header, header_score, best_bias, best_gain);
        for (unsigned i = 0; i < 3; ++i)
            p->previous[i] = header[SYNC - 1u - i];
        track_from(p, tick, best);
    }
}

static void track_symbol(p2_pcm *p)
{
    unsigned tick = p->track_tick;
    uint32_t sample = p->track_sample;
    int16_t value = symbol(p, sample, tick);
    int correction = 0;
    unsigned pos = p->rx.pos;
    unsigned burst = (p->rx.burst + 1u) % P2_SUPERFRAME_BURSTS;
    if (p->rx.known && pos < SYNC && p2_burst_has_sync(burst)) {
        // Reuse three acquisition histories while locked to compare early, on-time and late samples.
        p->search[0].history[pos] = symbol(p, sample - (tick == 0), (tick + 11u) % 12u);
        p->search[1].history[pos] = value;
        p->search[2].history[pos] = symbol(p, sample + (tick == 11u), (tick + 1u) % 12u);
        if (pos == SYNC - 1u) {
            uint32_t best = 0;
            int32_t best_bias = 0, best_gain = 0;
            static const unsigned order[] = { 1, 0, 2 };
            for (unsigned k = 0; k < 3; k++) {
                unsigned phase = order[k];
                uint32_t score;
                int32_t bias, gain;
                sync_fit(&p->search[phase], 0, P2_S_ISCH, &bias, &gain, &score);
                if (score > best && (gain < 0) == (p->gain < 0)) {
                    best = score;
                    correction = (int)phase - 1;
                    best_bias = bias;
                    best_gain = gain;
                }
            }
            if (best)
                track_levels(p, p->search[1 + correction].history, best, best_bias, best_gain);
        }
    }
    int32_t filtered = value;
    if (p->eq[0] || p->eq[1] || p->eq[2] || p->eq[3] || p->eq[4]) {
        int32_t off = p->bias / 256;
        int32_t echo = p->eq[0] * (p->previous[0] - off) + p->eq[2] * (p->previous[1] - off)
                     + p->eq[3] * (p->previous[2] - off) + p->eq[4] * (value - off);
        if (p->eq[1]) {
            unsigned ahead = tick + (unsigned)(16 + correction);
            echo += p->eq[1] * (symbol(p, sample + ahead / 12u, ahead % 12u) - off);
        }
        filtered -= echo / 128;
        if (filtered > INT16_MAX) filtered = INT16_MAX;
        if (filtered < INT16_MIN) filtered = INT16_MIN;
    }
    p->previous[2] = p->previous[1];
    p->previous[1] = p->previous[0];
    p->previous[0] = value;
    p2_rx_dibit(&p->rx, dibit((int16_t)filtered, p->gain, p->bias));
    if (pos == SYNC - 1u) {
        // The ISCH spans the slot boundary. The last symbol starts nine symbols after it.
        uint32_t symbol_us = p->samples_epoch_us + sample * SAMPLE_US + (tick * SAMPLE_US + 6u) / 12u;
        p2_slot_clock_isch(&p->clock, p->rx.shift, symbol_us - LAST_HEADER_SYMBOL_US);
    }
    unsigned next = tick + (unsigned)(16 + correction);
    p->track_sample += next / 12u;
    p->track_tick = next % 12u;
    if (!p->rx.locked) {
        p->head = 0;
        p->clock.streak = 0;
        memset(p->eq, 0, sizeof p->eq);
        memset(p->previous, 0, sizeof p->previous);
        p->clock.resumed = false;
        memset(p->search, 0, sizeof p->search);
    }
}

void p2_pcm_push(p2_pcm *p, const int16_t *pcm, unsigned n, uint32_t first_us)
{
    p->samples_epoch_us = first_us - p->samples * SAMPLE_US;
    for (unsigned i = 0; i < n; i++) {
        p->input[p->samples++ & 31u] = pcm[i];
        if (!p->rx.locked && !(p->samples & 3u) && p->samples >= 28u) {
            for (unsigned tick = 0; tick < 48u && !p->rx.locked; tick += 16u, p->symbols++)
                search_symbol(p, tick);
        }
        // Twelve later FIR samples plus two for the equalizer's next symbol.
        while (p->rx.locked && (int32_t)(p->samples - p->track_sample) >= 15)
            track_symbol(p);
    }
}
