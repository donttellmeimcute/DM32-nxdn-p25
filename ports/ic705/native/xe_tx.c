// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
// One producer and consumer, both in Open705's voc task. No file playback.
#include "xe_tx.h"
#include "dv.h"
#include <string.h>

enum { CAPACITY=8192, FRAME=160 };
static struct {
    dv_tx tx;
    uint32_t rd,wr;
    int16_t dev[CAPACITY], mic[FRAME];
    uint8_t tags[CAPACITY], bank;
    unsigned used;
    int fail,stop,finished;
    // Isolated P2 microphone loop. No network state or RF output.
    p2_uplink_call call;
    uint8_t mask[P2_MASK_BYTES];
    p2_uplink_pcm slot;
} q;

static bool put(void *ctx,uint32_t offset,const int16_t *x,const uint16_t *e,unsigned n)
{
    (void)ctx; (void)offset;
    if (n>CAPACITY-(q.wr-q.rd)) return false;
    for (unsigned i=0;i<n;i++) {
        unsigned j=q.wr++ & (CAPACITY-1);
        int32_t v=(int32_t)x[i]*32768/24000; // 1/4 Hz -> 6000 Hz including pulse overshoot
        q.dev[j]=v>32767?32767:v< -32768?-32768:(int16_t)v;
        unsigned a=e? ((uint32_t)e[i]*63+32767)/65535 : 63;
        q.tags[j]=q.bank|a;
    }
    return true;
}

int xe_start(const struct xe_profile *p)
{
    static const dv_mode modes[]={DN,VW,DMR,N48,N96,P1,P2};
    memset(&q,0,sizeof q);
    if (!p || (unsigned)p->mode>XE_P2_LAB) { q.fail=1; return 0; }
    q.bank=p->mode==XE_P2_LAB?0xc0:p->mode==XE_DMR?0x80:0x40;
    xe_encoder_init(p->mode==XE_VW || p->mode==XE_P1);
    if (p->mode==XE_P2_LAB) {
        // A local 60 ms pre-roll lets the one-frame encoder lookahead
        // and four-word bursts coexist on either channel.
        q.wr=2*P2_UPLINK_SLOT_SAMPLES;
        memset(q.tags,q.bank,q.wr);
        p2_uplink_mask(0xbee00,0x3a5,0x293,q.mask);
        q.fail=!p2_uplink_begin(&q.call,0x293,p->channel,0,p->source,p->group,q.mask);
    } else {
        dv_config c={.mode=modes[p->mode],.src=p->source,.group=p->group,
                     .cc=p->cc,.ran=p->ran,.nac=0x293};
        memcpy(c.callsign,p->call,8);
        // Leave the vocoder and block-oriented frame builder time to fill.
        if (p->mode!=XE_DMR) q.wr=2*FRAME;
        q.fail=!dv_begin(&q.tx,&c,put,NULL);
    }
    return !q.fail;
}

static void encode(void)
{
    uint8_t w[11];
    int n=xe_encode(q.mic,w);
    q.used=0;
    if (!n) return;
    if (q.bank==0xc0) q.fail=!p2_uplink_queue(&q.call,w);
    else q.fail=!dv_push(&q.tx,w,n);
}
void xe_release(void)
{
    if (q.stop || q.fail) return;
    q.stop=1;
    if (q.used) {
        memset(q.mic+q.used,0,(FRAME-q.used)*sizeof(int16_t));
        encode();
    }
    if (q.fail) return;
    memset(q.mic,0,sizeof q.mic);
    encode(); // the last delayed 20 ms
    if (q.fail) return;
    if (q.bank==0xc0) p2_uplink_release(&q.call);
    else {
        q.fail=!dv_end(&q.tx);
        // Feed the last modulated sample through the delayed FIR.
        if (q.bank==0x40 && !q.fail) {
            static const int16_t zero[16]={0};
            static const uint16_t tail[16]={65535,65535,65535,65535,
                65535,65535,65535,65535,65535,63041,55938,45307,32768,20227,9597,2494};
            q.fail=!put(NULL,0,zero,tail,16);
            if (!q.fail) {
                static const uint16_t mute[16]={0};
                q.fail=!put(NULL,0,zero,mute,16);
            }
        }
        q.finished=1;
    }
}

static void lab_slot(void)
{
    uint8_t dibits[P2_UPLINK_USEFUL_DIBITS];
    if (q.call.tx.state==P2_TX_IDLE) { q.finished=1; return; }
    // Local sample clock and local acknowledgement, confined to tag 11.
    p2_uplink_talker(&q.call,q.call.tx.source);
    p2_uplink_result r=p2_uplink_slot(&q.call,q.call.next_slot,true,dibits);
    if (r==P2_UPLINK_QUIET) memset(&q.slot,0,sizeof q.slot);
    else if (!p2_uplink_render(dibits,&q.slot)) { q.fail=1; return; }
    q.fail=!put(NULL,0,q.slot.deviation,q.slot.envelope,P2_UPLINK_SLOT_SAMPLES);
}

int xe_tick(int16_t mic,int16_t *dev,uint8_t *tag)
{
    *dev=0; *tag=0;
    if (q.fail) return 0;
    if (!q.stop) {
        q.mic[q.used++]=mic;
        if (q.used==FRAME) encode();
    }
    if (q.rd==q.wr && q.bank==0xc0 && !q.fail) lab_slot();
    if (q.fail) return 0;
    if (q.rd==q.wr) {
        if (!q.finished) q.fail=1;  // no fabrication on starvation
        return 0;
    }
    unsigned j=q.rd++ & (CAPACITY-1);
    *dev=q.dev[j]; *tag=q.tags[j];
    return 1;
}
int xe_failed(void) { return q.fail; }
