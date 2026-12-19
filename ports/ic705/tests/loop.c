// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
#include "bench.h"
#include "dmr/ambe/ambeFec.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "p2_selftest_wave.inc"
static dv_rx r;
static dv_tx t;
static dv_imbe codec;
static const dv_config fixture={.callsign="XE1POC",.src=4321,.group=1234,.nac=0x293,.sysid=0x3a5,
                                .wacn=0xbee00,.cc=1,.ran=1,.dgid=0};
static unsigned mismatch, received, nonzero;
static uint8_t words[60][11];
static void receive(void *ctx,const uint8_t *w,unsigned n,uint8_t errors)
{
    (void)ctx;
    if (r.c.mode==P2) return;
    unsigned start=r.c.mode==DMR?6:0;
    if (r.c.mode==DMR && (received<start || received>=start+60)) {
        assert(n==9 && !memcmp(w,p2_silence_vcw,9));
    } else if (received<start+60) {
        uint8_t expected[11]; memcpy(expected,words[received-start],n);
        if (r.c.mode==P1) expected[10]=(expected[10]&254u)|(received&1u);
        if (memcmp(w,expected,n)) mismatch++;
    }
    if (n==11) {
        int16_t audio[160];
        dv_imbe_decode(&codec,w,errors,audio);
        for (int i=0;i<160;i++) if (audio[i]) nonzero++;
    }
    received++;
}
static bool feed(void *ctx,uint32_t offset,const int16_t *x,const uint16_t *env,unsigned n)
{
    (void)ctx;
    if (t.c.mode==DMR) {
        assert(n==480 && env);
        for (unsigned i=240;i<n;i++) assert(!env[i] && !x[i]);
    } else assert(!env);
    while (n) {
        unsigned k=n>36?36:n;
        dv_samples(&r,x,k,offset*125u);
        x+=k; offset+=k; n-=k;
    }
    return true;
}
static void loop(dv_mode mode,unsigned scale)
{
    dv_config c=fixture; c.mode=mode;
    mismatch=received=nonzero=0;
    dv_imbe_init(&codec);
    assert(dv_listen(&r,&c,scale,receive,NULL));
    int16_t lead[160]={0}; dv_samples(&r,lead,160,0u-160u*125u);
    assert(dv_begin(&t,&c,feed,NULL));
    unsigned size=mode==P1||mode==VW?11:9;
    for (unsigned j=0;j<60;j++) {
        if (size==11) {
            int16_t pcm[160];
            for (unsigned i=0;i<160;i++) pcm[i]=(int16_t)((i*317+j*131)%11000-5500);
            dv_imbe_encode(&codec,pcm,words[j]);
        } else {
            uint8_t bits[49];
            for (unsigned i=0;i<49;i++) bits[i]=((i*57+23*j+11)^(j*i))>>3&1;
            ambeFecEncode(bits,words[j]);
        }
        assert(dv_push(&t,words[j],size));
    }
    assert(dv_end(&t));
    int16_t tail[160]={0};
    dv_samples(&r,tail,160,t.total*125u);
    assert(received==(mode==P1?63u:mode==DMR?72u:60u) && !mismatch && !r.gaps);
    if (size==11) assert(nonzero>0);
    if (mode==DMR) assert(r.frames==28 && !r.rejected);
    if (mode==DN || mode==VW) assert(!memcmp(r.call,"XE1POC",6));
    else assert(r.src==c.src && r.group==c.group);
    printf("%s scale=%u samples=%u metadata=%u voice=%u delta=%u src=%u group=%u call=%s nonzero=%u rejected=%u\n",
           ((const char *[]){"DN","VW","DMR","N48","N96","P1"})[mode],scale,t.total,r.frames,
           r.words,mismatch,r.src,r.group,r.call,nonzero,r.rejected);
}
static void phase2rx(void)
{
    dv_config c=fixture; c.mode=P2;
    assert(dv_listen(&r,&c,0,receive,NULL));
    for (unsigned i=0;i<sizeof p2_fixture;) {
        unsigned n=sizeof p2_fixture-i;
        if (n>36) n=36;
        int16_t x[36];
        for (unsigned j=0;j<n;j++) x[j]=p2_fixture[i+j]*256;
        dv_samples(&r,x,n,i*125u); i+=n;
    }
    assert(r.p2.acquisitions && r.words>=70 && r.group==c.group);
    printf("P2 PCM samples=%zu MAC=%u voice=%u src=%u group=%u acquisitions=%u\n",
           sizeof p2_fixture,r.frames,r.words,r.src,r.group,r.p2.acquisitions);
    dv_samples(&r,(int16_t[1]){0},1,r.next_us+125u);
    assert(r.gaps==1 && !r.p2.clock.streak && !r.clear);
}
int main(void)
{
    for (int i=DN;i<P2;i++) {
        loop((dv_mode)i,4000);
        loop((dv_mode)i,0);
    }
    phase2rx();
    for (int i=DN;i<P2;i++) {
        unsigned got=bench_loop((dv_mode)i,NULL);
        assert(got==(i<=VW?40u:i==DMR?54u:36u));
    }
    for (unsigned i=0;i<2;i++) {
        unsigned bursts=bench_p2(i,NULL);
        assert(bursts==9);
        printf("P2 uplink ch=%u bursts=%u\n",i,bursts);
    }
    dv_config c=fixture;
    c.mode=P2;
    assert(!dv_begin(&t,&c,feed,NULL));
    c.slot=2;
    assert(!dv_listen(&r,&c,0,NULL,NULL));
    puts("All baseband tests passed");
    return 0;
}
