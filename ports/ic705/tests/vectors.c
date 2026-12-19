// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
#include "dv.h"
#include "dmr/ambe/ambeFec.h"
#include "p2_selftest_wave.inc"
#include <stdio.h>
#include <assert.h>
static void params(FILE *f,const uint8_t *word)
{
    uint8_t bits[49], packed[7]={0};
    assert(!ambeFecDecode(word,bits,NULL));
    for (unsigned k=0;k<49;k++) packed[k/8]|=bits[k]<<(7-k%8);
    for (unsigned k=0;k<7;k++) fprintf(f,"%02X",packed[k]);
    fputc('\n',f);
}
static void voice(void *ctx,const uint8_t *word,unsigned size,uint8_t errors)
{
    assert(size==9 && !errors);
    params(ctx,word);
}
int main(void)
{
    FILE *in=fopen("build/input.amb","wb"),*ref=fopen("build/words.txt","w");
    assert(in && ref);
    uint32_t s=0xa5dd3042;
    for (unsigned j=0;j<240;j++) {
        uint8_t bits[49],w[9];
        for (unsigned i=0;i<49;i++) {
            s^=s<<13; s^=s>>17; s^=s<<5;
            bits[i]=j<60?(((i*57+23*j+11)^(j*i))>>3&1):s>>31;
        }
        ambeFecEncode(bits,w);
        assert(fwrite(w,1,9,in)==9);
        params(ref,w);
    }
    params(ref,p2_silence_vcw);
    assert(!fclose(in) && !fclose(ref));
    static dv_rx r;
    dv_config c={.mode=P2,.group=1234,.nac=0x293,.sysid=0x3a5,.wacn=0xbee00};
    ref=fopen("build/p2down.txt","w");
    FILE *pcm=fopen("build/p2down.s16","wb");
    assert(ref && pcm && dv_listen(&r,&c,0,voice,ref));
    for (unsigned i=0;i<sizeof p2_fixture;i++) {
        int16_t v=p2_fixture[i]*256;
        assert(fwrite(&v,sizeof v,1,pcm)==1);
        dv_samples(&r,&v,1,i*125u);
    }
    assert(r.words==80 && r.src==1001 && r.group==1234);
    assert(!fclose(ref) && !fclose(pcm));
}
