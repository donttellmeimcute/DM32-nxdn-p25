/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <stddef.h>
#include <stdio.h>

#include "p2_pll_probe.h"

enum { RADIO_MODE_DMR, RADIO_BW_12K5, FD6818_TONE_NONE, BF_ROW_REG40 };
enum { FD6818_STATE_RX = 1, FD6818_STATE_TX, FD6818_REG_FREQ_LO, FD6818_REG_FREQ_HI, FD6818_REG_STATE };
enum { UHF_FROM_HZ = 300000000, PIN_UHF_PA = 1, PIN_VHF_PA = 2 };
enum { RX_HZ = 446012500, TX_HZ = 441012500, DMR_BW = 20, NARROW_FM_BW = 12 };

static int mode = RADIO_MODE_DMR;
static const uint32_t rx_hz = RX_HZ;
static bool rf_b, rf_unlocked, transmitting, monitor_blocked, mic_held, fm_only, band_ok = true;
static bool cal_valid = true, have_rx = true, pll_locked = true;
static unsigned enabled_pa;
static uint16_t DAC_DATA_B, l_drive = 900, l_minus_drive = 810;
static const struct { unsigned power_count; } board = { 5 };
static const struct variant { uint16_t bw_dmr; } chip = { DMR_BW };
static struct radio {
    const struct variant *variant;
    uint32_t hz;
    uint16_t state, bw;
    bool tone_input_disabled, tx_audio;
    uint8_t cal;
} fd = { .variant = &chip, .hz = RX_HZ, .state = FD6818_STATE_RX, .bw = DMR_BW };

static bool bf_cal_valid(void) { return cal_valid; }
static bool board_in_band(uint32_t hz, bool tx)
{
    assert(tx);
    return band_ok && ((hz >= 136000000 && hz <= 174000000) || (hz >= 400000000 && hz <= 480000000));
}
static bool board_manual_fm_tx_only(uint32_t hz) { assert(hz); return fm_only; }
static bool hrc_rfburst_armed(void) { return false; }
static bool monitor_tx_blocked(void) { return monitor_blocked; }
static bool pll_probe_pa_off(void) { return enabled_pa == 0; }
static uint32_t synth_hz(uint32_t hz) { return hz; }
static bool fd6818_receiving_at(struct radio *radio, uint32_t hz)
{
    return radio->state == FD6818_STATE_RX && radio->hz == hz;
}

static uint16_t level_drive(uint32_t hz, uint8_t power) { assert(hz); return power ? l_drive : l_minus_drive; }
static void dm32_p2_mic_route(bool hold) { mic_held = hold; }
static void pa_off(void) { enabled_pa = 0; DAC_DATA_B = 0; }
static void hrc_pin_write(unsigned pin, bool on) { assert(on); enabled_pa = pin; }
static uint32_t hrc_micros(void) { return 100; }
static void lna(uint32_t hz, bool rx) { assert(hz == RX_HZ); (void)rx; }
static void write_mod_bias(uint32_t hz) { assert(hz); }
static void fd6818_tx_audio(struct radio *radio, bool on) { radio->tx_audio = on; }
static void fd6818_set_freq(struct radio *radio, uint32_t hz) { radio->hz = hz; }
static void fm_modulation_prepare(uint32_t hz)
{
    assert(hz == TX_HZ && cal_valid);
    fd.tone_input_disabled = true;
    fd.cal = 42;
}
static uint16_t fm_bw_reg(int bw) { assert(bw == RADIO_BW_12K5); return NARROW_FM_BW; }
static void fd6818_set_bandwidth(struct radio *radio, uint16_t bw) { radio->bw = bw; }
static void fd6818_set_state(struct radio *radio, uint16_t state)
{
    radio->state = state;
    if (state == FD6818_STATE_RX)
        radio->tone_input_disabled = false;
}
static void fd6818_dmr_burst_at(struct radio *radio, bool tx, uint16_t bw, uint32_t hz)
{
    fd6818_set_freq(radio, hz);
    fd6818_set_bandwidth(radio, bw);
    fd6818_set_state(radio, tx ? FD6818_STATE_TX : FD6818_STATE_RX);
}
static void hrc_dac_b_power(bool on) { assert(on); }
static void pll_probe_observe(p2_pll_step *reading, uint32_t start)
{
    assert(start == 100);
    if (pll_locked)
        reading->stable_lock_us = 500;
}
static uint16_t fd6818_read(struct radio *radio, unsigned reg)
{
    if (reg == FD6818_REG_STATE)
        return radio->state;
    return (uint16_t)((radio->hz / 10) >> (reg == FD6818_REG_FREQ_HI ? 16 : 0));
}

#define CONFIG_MONITOR_SCAN 1
#include "p2_board_tx.inc"

int main(void)
{
    if (p2_profiles[0].low_hz) {
        // An explicit measured profile supersedes the factory path, including on RF-A.
        l_drive = l_minus_drive = 4095;
        assert(dm32_p2_tx_available());
        assert(dm32_p2_tx_arm(p2_profiles[0].low_hz, p2_profiles[0].power) == p2_profiles[0].gain_q12);
        assert(!dm32_p2_uses_factory_fm());
        dm32_p2_tx_disarm();
        return 0;
    }

    assert(!dm32_p2_tx_available() && dm32_p2_tx_arm(TX_HZ, 1) == 0);
    rf_b = true;
    assert(dm32_p2_tx_available());
    assert(dm32_p2_tx_arm(TX_HZ, 2) == 0);
    assert(dm32_p2_tx_arm(799000000, 1) == 0);
    band_ok = false;
    assert(dm32_p2_tx_arm(TX_HZ, 1) == 0);
    band_ok = true;
    fm_only = true;
    assert(dm32_p2_tx_arm(TX_HZ, 1) == 0);
    fm_only = false;
    cal_valid = false;
    assert(!dm32_p2_tx_available() && dm32_p2_tx_arm(TX_HZ, 1) == 0);
    cal_valid = true;
    rf_unlocked = true;
    assert(!dm32_p2_tx_available() && dm32_p2_tx_arm(TX_HZ, 1) == 0);
    rf_unlocked = false;
    monitor_blocked = true;
    assert(dm32_p2_tx_arm(TX_HZ, 1) == 0);
    monitor_blocked = false;

    const int16_t gain = dm32_p2_tx_arm(TX_HZ, 1);
    int16_t samples[] = {-P2_TX_MAX_DEVIATION_QHZ, -4800, 0, 4800, P2_TX_MAX_DEVIATION_QHZ};
    assert(gain > 0 && p2_tx_scale(samples, 5, gain));
    assert(samples[0] < -1900 && samples[1] == -1900 && samples[2] == 0 && samples[3] == 1900 && samples[4] > 1900);
    assert(dm32_p2_uses_factory_fm() && mic_held && dm32_p2_tx_arm(TX_HZ, 0) == 0);
    assert(dm32_p2_tx_tune(TX_HZ));
    assert(fd.tx_audio && fd.bw == NARROW_FM_BW && fd.tone_input_disabled && fd.cal == 42);
    for (int step = 0; step < 5; ++step) {
        dm32_p2_tx_drive(step);
        assert(enabled_pa == PIN_UHF_PA && DAC_DATA_B == 225 * step);
    }
    dm32_p2_tx_drive(-1);
    assert(pll_probe_pa_off() && DAC_DATA_B == 0);
    assert(dm32_p2_tx_tune(0));
    assert(!fd.tx_audio && fd.bw == DMR_BW && !fd.tone_input_disabled && fd.hz == RX_HZ);
    dm32_p2_tx_disarm();
    assert(!dm32_p2_uses_factory_fm() && !mic_held && pll_probe_pa_off());

    assert(dm32_p2_tx_arm(TX_HZ, 0) == gain);
    pll_locked = false;
    assert(!dm32_p2_tx_tune(TX_HZ) && pll_probe_pa_off());
    pll_locked = true;
    assert(dm32_p2_tx_tune(0));
    dm32_p2_tx_disarm();
    puts("P25 Phase 2 factory transmit checks passed");
    return 0;
}
