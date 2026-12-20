// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
// Test the patched vocoder task and PTT lab interception with a virtual
// clock, the original mode table and a memory sink instead of SSIF0.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "radio.h"
#include "play_tx.h"
#include "settings.h"
#include "modes.h"
#include "xe_tx.h"
#include "xe_trunk.h"
void (*dv_voice)(int,const uint8_t *,int);
volatile uint32_t radio_want_hz;
volatile unsigned radio_want_seq;
void radio_request(uint32_t hz,int mode) { assert(mode==RADIO_P25); radio_want_hz=hz; radio_want_seq++; }
int radio_mode_ok(int mode,uint32_t hz) { return mode==RADIO_P25 && hz>0; }
#define TICKS_PER_MS 1u
#define SCOPE_TAG_RX 0x1d
#define PPR(port) 32
#define P5_MICPTT 32
struct radio_state radio;
struct radio_tx_state radio_tx;
struct play_stats play_stats;
volatile unsigned xe_epoch, radio_lab_bursts, radio_lab_error;
#define XE_SLOT_SENDER
#include "xe_slot.h"
volatile int radio_tx_end, radio_tx_hold, radio_p2_lab, radio_want_tx;
static struct settings cfg;
static unsigned now_ms,cmd_last,words;
static int ptt_src, expected, dsp_from_sd=1, low;
static void nop(void) {}
#define MODE(id) const struct dv_mode dv_##id={.name=#id,.rx_start=nop}
MODE(dmr); MODE(ysf); MODE(nxdn48); MODE(nxdn96); MODE(p25); MODE(m17); MODE(dstar);
void settings_get(struct settings *p) { *p=cfg; }
static unsigned ticks(void) { return now_ms; }
static int battery_empty(void) { return low; }
static void bt_audio_words(void) {}
static void cmd(unsigned v) { cmd_last=v; }
void play_xe_begin(void) { words=0; }
void play_audio_start(void) { assert(0); }
int play_tx_put(const int16_t *x,int n,int step) { (void)x;(void)n;(void)step;assert(0);return 0; }
int play_ahead_ms(void) { return 20; }
int play_xe_put(const int16_t *x,const uint8_t *tags,int n)
{
    assert(x && n>0 && n<=256);
    for (int i=0;i<n;i++) if (tags[i]) {
        assert((tags[i]&192)==expected);
        if (tags[i]&63) words++;
    }
    return n;
}
int play_xe_packet(const int16_t *x,const uint8_t *tags)
{
    assert(tags[0]==XE_START && tags[241]==XE_SEAL);
    return play_xe_put(x+1,tags+1,XE_SAMPLES)==XE_SAMPLES;
}
#include "routing.inc"
int (*radio_p2_selected)(void)=xe_lab_selected;
static int lab_edge(int ptt)
{
    int want=radio_want_tx;
    uint32_t now=ticks();
#include "lab.inc"
    return 0;
}
static void feed(void)
{
    for (int i=0;i<80;i++) link_sample(0x1e,i*60-2400);
    now_ms+=10;
    if (radio_p2_lab) link_sample(0x15,(int16_t)(48u*now_ms));
    link_run();
}

void check_routes(void)
{
    cfg=(struct settings){.p25_id=123456,.nxdn_id=1234,.dmr_id=1234567,.my_call="XE1POC",
        .xe_dmrtg=99,.xe_nxtg=10,.xe_p25tg=1,.xe_p25=1};
    radio.rx=1;
    radio_want_tx=-1;
    int modes[]={RADIO_DMR,RADIO_NXDN48,RADIO_NXDN96,RADIO_YSF,RADIO_YSF,RADIO_P25,RADIO_P25,RADIO_P25};
    for (int i=0;i<8;i++) {
        radio.mode=modes[i]; cfg.xe_vw=i==4; cfg.xe_p25=i>=6?i-4:1;
        expected=i==0?128:i>=6?192:64;
        link_run();
        if (i>=6) {
            assert(menu_ui_tx_missing(radio.mode));
            low=1; assert(lab_edge(1) && !radio_p2_lab); low=0;
            dsp_from_sd=0; assert(lab_edge(1) && !radio_p2_lab); dsp_from_sd=1;
            assert(lab_edge(1) && radio_p2_lab && !radio_tx.on && cmd_last==0x75000002);
        } else {
            assert(!menu_ui_tx_missing(radio.mode));
            assert(!lab_edge(1)); xe_epoch++; radio_tx.on=1;
        }
        for (int n=0;n<115;n++) feed();
        assert(words>0 && radio_tx_hold && radio_want_tx==-1);
        if (i>=6) assert(lab_edge(0) && radio_tx_end);
        else radio_tx_end=1;
        for (int n=0;n<90 && radio_tx_hold;n++) feed();
        assert(!radio_tx_hold && !xe_failed() && radio_want_tx==-1);
        if (i>=6) assert(lab_edge(-1) && !radio_p2_lab && cmd_last==0x75000000);
        radio_tx_end=radio_tx.on=0;
        now_ms+=150; link_run();
    }
    cfg.xe_p25=0;
    assert(menu_ui_tx_missing(RADIO_P25));
    cfg.xe_dmrtg=0; assert(menu_ui_tx_missing(RADIO_DMR));
    cfg.xe_dmrtg=99; cfg.xe_cc1=17; assert(menu_ui_tx_missing(RADIO_DMR));
    cfg.xe_cc1=1; assert(!menu_ui_tx_missing(RADIO_DMR));
    expected=128; radio.mode=RADIO_DMR; link_run(); radio_tx.on=1; xe_epoch++; feed();
    play_stats.restarts++; feed();
    assert(!radio_tx_hold && !radio_want_tx);
    radio_want_tx=-1; xe_epoch++; feed(); now_ms+=101; link_run();
    assert(!radio_tx_hold && !radio_want_tx);
    radio_tx.on=0; radio.mode=RADIO_P25; cfg.xe_p25=2;
    assert(lab_edge(1) && radio_p2_lab);
    now_ms+=15001; assert(lab_edge(-1) && !radio_p2_lab && !radio_tx.on);
    puts("PTT routes, lab isolation, TX release and loss checks passed");
}

static unsigned p2_heard_count;
static void test_voice(int codec,const uint8_t *w,int n)
{
    assert(codec==1 && w && n==9);
    p2_heard_count++;
}
void test_radio_input(int tag,int16_t x) { link_sample(tag,x); }
void test_radio_tick(void)
{
    now_ms++;
    link_run();
    assert(!radio_tx.on && !radio_p2_lab && !radio_tx_hold);
}
void test_radio_init(void)
{
    cfg=(struct settings){.p25_id=1001,.xe_p25tg=1234,.xe_p25=4};
    assert(menu_ui_tx_missing(RADIO_P25) && !xe_lab_selected());
    p2_heard_count=0;
    radio.mode=RADIO_P25; radio.rx=1;
    radio.hz=radio_want_hz=438000000;
    radio_want_tx=-1;
    dv_voice=test_voice;
    for (int i=0;i<40;i++) test_radio_tick();
}
void test_radio_tune(uint32_t hz)
{
    for (int i=0;i<5;i++) test_radio_tick();
    assert(radio_want_hz==hz);
    radio.hz=hz;
    for (int i=0;i<40;i++) test_radio_tick();
    if (hz==438000000) {
        assert(p2_heard_count>=60);
        cfg.xe_p25=0;
        test_radio_tick();
        assert(xe_net_state()==XE_OFF);
    }
}
