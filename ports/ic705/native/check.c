// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
// Native harness uses the actual Open705 encoder, interpolator and IF modulator.
#include <stdio.h>
#include <assert.h>
#include <math.h>
#include "armlink.h"
#include "tx.h"
#include "xe_tx.h"
#include "dmr/ambe/ambeFec.h"
#include "p25/p25.h"
#include "air/air_syms.h"

int rx_ours, link_rate_word=0x73020606, link_play_word, link_out;
// This TX-only harness must never enter the receive machine.
void rx_iq(const struct rx_frame *f,float *x,float *y)
{
    (void)f; (void)x; (void)y;
    assert(0);
}
static const int modes[]={RX_YSF,RX_YSF,RX_DMR,RX_NXDN48,RX_NXDN96,RX_P25,XE_LAB_MODE};
static const char *names[]={"DN","VW","DMR","N48","N96","P1","P2"};
static unsigned sample(int mode,int16_t dev,uint8_t tag,FILE *fp)
{
    unsigned nz=0;
    for (int i=0;i<6;i++) {
        float iq[2]={0};
        link_play_word=i?0:(int32_t)((uint32_t)(uint16_t)dev<<16 | (uint32_t)tag<<8);
        tx_frame(1,mode,0,&iq[0],&iq[1]);
        assert(isfinite(iq[0]) && isfinite(iq[1]));
        double power=iq[0]*iq[0]+iq[1]*iq[1];
        assert(power<0.064);
        nz+=power>1e-8;
        if (fp) assert(fwrite(iq,sizeof(float),2,fp)==2);
    }
    return nz;
}

static void reset(void)
{
    link_play_word=0;
    for (int i=0;i<1000;i++) {
        float a,b;
        tx_frame(0,RX_P25,0,&a,&b);
        if (i==999) assert(!a&&!b);
    }
}
static void test(int k,int count,int slot,int save)
{
    struct xe_profile p={k,1234567,99,1,1,slot,"XE1POC"};
    if (k==XE_N48||k==XE_N96) p.source=1234;
    if (k==XE_P2_LAB) p.source=p.group=1;
    FILE *fp=0,*bb=0;
    if (save) {
        char path[64];
        snprintf(path,sizeof path,"%s-%d.iq",names[k],slot); fp=fopen(path,"wb");
        snprintf(path,sizeof path,"%s-%d.link",names[k],slot); bb=fopen(path,"wb");
        assert(fp && bb);
    }
    assert(xe_start(&p));
    int i=0; unsigned nz=0;
    for (;;i++) {
        if (i==count) xe_release();
        int16_t dev; uint8_t tag;
        int live=xe_tick((int16_t)(6000*sin(i*.203)+3500*cos(i*.147)),&dev,&tag);
        if (xe_failed() || (!live && i<count) || i>count+10000) {
            fprintf(stderr,"%s %d ch%d failure at %d\n",names[k],count,slot,i);
            assert(0);
        }
        if (!live) break;
        if (k==XE_P2_LAB) assert((tag&192)==192);
        if (k==XE_DMR) assert((tag&192)==128);
        if (save) {
            fwrite(&dev,2,1,bb); fwrite(&tag,1,1,bb);
            unsigned power=sample(modes[k],dev,tag,fp);
            nz+=power;
            if (k==XE_DMR && (i+480-8)%480>=240) assert(!power);
        }
    }
    if (k!=XE_P2_LAB) assert(i-count<6800);
    if (save) {
        assert(nz);
        printf("%s ch%d tap %d, tail %d, nonzero IF %u\n",names[k],slot,count,i-count,nz);
        fclose(fp); fclose(bb); reset();
    }
}
static void refs(void)
{
    FILE *ambe=fopen("mic.amb","wb");
    assert(ambe);
    for (int full=0;full<2;full++) {
        FILE *f=fopen(full?"full.txt":"voice.txt","w");
        assert(f);
        xe_encoder_init(full);
        for (int k=0;k<=150;k++) {
            int16_t x[160]; uint8_t word[11],bits[49];
            for (int j=0;j<160;j++) {
                int i=k*160+j;
                x[j]=k==150?0:(int16_t)(6000*sin(i*.203)+3500*cos(i*.147));
            }
            if (!xe_encode(x,word)) continue;
            if (!full) {
                assert(fwrite(word,9,1,ambe)==1);
                assert(!ambeFecDecode(word,bits,NULL));
                for (int j=0;j<7;j++) word[j]=0;
                for (int j=0;j<49;j++) word[j/8]|=bits[j]<<(7-j%8);
            }
            for (int j=0;j<(full?11:7);j++) fprintf(f,"%02X",word[j]);
            fputc(10,f);
        }
        fclose(f);
    }
    fclose(ambe);
    for (int j=0;j<2;j++) {
        unsigned nac=j?0x293:0;
        uint8_t b[40]; char path[64];
        snprintf(path,sizeof path,"tdu-%u.bin",nac);
        FILE *f=fopen(path,"wb");
        assert(f);
        p25_unit_begin(b,P25_TDU_SYMS,nac,P25_DUID_TDU,P25_SS_UNKNOWN);
        for (int i=0;i<8*P25_TDU_SYMS;i++) fputc(air_sym_get(b,i%P25_TDU_SYMS),f);
        fclose(f);
    }
}

int main(void)
{
    extern void check_routes(void);
    extern void check_trunk(void);
    extern void check_lcch(void);
    extern void check_slots(void);
    refs();
    check_lcch();
    check_trunk();
    check_slots();
    check_routes();
    for (int k=0;k<7;k++) {
        if (k==XE_P2_LAB) continue;
        for (int n=0;n<500;n++) assert(!sample(modes[k],8000,255,NULL));
        reset();
    }
    for (int k=0;k<7;k++) for (int slot=0;slot<=(k==XE_P2_LAB);slot++) {
        int sizes[]={1,159,160,161,477,1600,4501,24000,60801};
        for (unsigned i=0;i<sizeof sizes/sizeof *sizes;i++) test(k,sizes[i],slot,sizes[i]==24000);
    }
    puts("Open705 microphone to IF checks passed");
}
