// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#include <math.h>
#include "armlink.h"
#include "tx.h"
#define XE_SLOT_RECEIVER
#define XE_SLOT_SENDER
#include "xe_slot.h"
extern int link_play_word;
static struct xe_fifo fifo;
static int words[XE_WORDS];
static void packet(unsigned when,const int16_t *dev,const uint8_t *amp)
{
    uint8_t tags[XE_WORDS];
    int16_t data[XE_WORDS];
    xe_pack((uint16_t)when,dev,amp,data,tags);
    for (int i=0;i<XE_WORDS;i++)
        words[i]=(int32_t)(((uint32_t)(uint16_t)data[i]<<16)|((uint32_t)tags[i]<<8));
}
static void faults(void)
{
    int16_t dev[240]={1};
    uint8_t amp[240]={62};
    for (int fault=0;fault<7;fault++) {
        xe_clear(&fifo,0);
        packet(fault==1?200:1300,dev,amp);
        if (fault==2) words[123]^=1<<16;
        if (fault==3) words[22]=0;
        for (int t=0;t<3000;t++) {
            int w=t<XE_WORDS?words[t]:0;
            if (fault==4 && t==350) w=XE_CANCEL<<8;
            if (fault==5 && t==360) continue;
            if (fault==6 && t==300) w=words[0];
            int v=xe_pop(&fifo,t,w);
            if (fault || t<1300-XE_FIR || t>=1300-XE_FIR+XE_PERIOD) assert(!v);
            else {
                int off=t-(1300-XE_FIR);
                assert(v==(off%6?0:words[1+off/6]));
            }
        }
        assert(fifo.fault==!!fault);
    }
}
static void replay(int ch)
{
    char path[64];
    snprintf(path,sizeof path,"granted-%d.bb",ch);
    FILE *src=fopen(path,"rb");
    snprintf(path,sizeof path,"timed-%d.iq",ch);
    FILE *out=fopen(path,"wb");
    assert(src && out);
    xe_clear(&fifo,0);
    unsigned start=62480, tick=start-XE_PERIOD;
    int active=0, slots=0;
    float iq[2];
    link_play_word=0;
    for (int i=0;i<1000;i++) tx_frame(0,RX_P25,0,&iq[0],&iq[1]);
    for (;;) {
        int16_t dev[240]; uint8_t amp[240];
        uint16_t bb[480];
        size_t n=fread(bb,2,480,src);
        assert(!n || n==480);
        int live=0;
        if (n) for (int i=0;i<240;i++) {
            int v=(int16_t)bb[2*i]*32768/24000;
            dev[i]=v>32767?32767:v< -32768?-32768:v;
            amp[i]=((uint32_t)bb[2*i+1]*63+32767)/65535;
            live|=amp[i]!=0;
        }
        if (live) {
            packet(start+slots*XE_PERIOD,dev,amp);
            active++;
        }
        int delay=(slots*311+ch*139)%970;
        for (int k=0;k<XE_PERIOD;k++,tick++) {
            int w=live && k>=delay && k<delay+XE_WORDS?words[k-delay]:0;
            link_play_word=xe_pop(&fifo,(uint16_t)tick,w);
            assert(!fifo.fault);
            tx_frame(1,XE_LAB_MODE,0,&iq[0],&iq[1]);
            assert(isfinite(iq[0]) && isfinite(iq[1]));
            if (slots) assert(fwrite(iq,sizeof(float),2,out)==2);
        }
        if (!n) break;
        slots++;
    }
    assert(active==15 && !fifo.queued && !fifo.filling && !ferror(src));
    fclose(src); fclose(out);
    for (int i=0;i<1000;i++) {
        link_play_word=0;
        tx_frame(0,RX_P25,0,&iq[0],&iq[1]);
        assert(iq[0]==0 && iq[1]==0);
    }
    printf("Timed SHARC loop ch %d: %d assigned bursts, 16-bit tick wrap, variable delivery delay\n",ch,active);
}
void check_slots(void)
{
    faults();
    replay(0); replay(1);
    puts("Deadline, payload error, missing word, cancel, clock jump and duplicate rejected");
}
