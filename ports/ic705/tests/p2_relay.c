// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
// Lab-only, one clear call per file. Read the demodulated subscriber bursts
// from stdin. There is no reference voice input. Validate the inbound fields,
// then build a *separate* synthetic site's outbound slots for DSD-neo.
#include "dv.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t mask[P2_MASK_BYTES],words[256][9],ess[P2_ESS_HEX];
static unsigned count,ptt,end,cycle,active;
static uint32_t src;
static uint16_t group;

static void signalling(const uint8_t *d,unsigned slot,unsigned type)
{
    uint64_t sync=0;
    for (int i=0;i<22;i++) sync=(sync<<2)|d[i];
    assert(sync==UINT64_C(0x5f577d577ff));
    bool plain=type==P2_DUID_FACCH;
    uint8_t code[63]={0},pdu[20]={0};
    unsigned j=0;
    for (unsigned i=22;i<163;i++) {
        if (i==40 || i==77 || i==126) continue;
        uint8_t v=d[i]^(plain?0:p2_mask_dibit(mask,slot*180+6+i));
        code[9+j/3]|=v<<(4-2*(j%3));
        if (j<78) pdu[j/4]|=v<<(6-2*(j%4));
        j++;
    }
    assert(j==138);
    uint8_t check[63]={0};
    memcpy(check,code,35);
    p2_rs_encode(check);
    assert(!memcmp(code,check,55));
    assert(p2_crc12(pdu,144)==((pdu[18]<<4)|(pdu[19]>>4)));
    p2_mac call;
    assert(p2_mac_parse(pdu,P2_FACCH_BYTES,&call));
    if (call.opcode==P2_MAC_PTT) {
        assert(type==P2_DUID_FACCH_S && call.algid==P2_ALGID_CLEAR && !count && ptt<2);
        if (!ptt) { src=call.source; group=call.group; }
        assert(call.source==src && call.group==group && call.offset==1-ptt);
        ptt++;
    } else if (call.opcode==P2_MAC_ACTIVE) {
        assert(type==P2_DUID_SACCH_S && slot>=10 && call.user && !end);
        assert(call.user_source==src && call.user_group==group && !(call.svc&P2_SVC_ENCRYPTED));
        active++;
    } else {
        assert(plain && call.opcode==P2_MAC_END_PTT && count && end<2);
        assert(call.source==src && call.group==group && call.nac==0x293);
        end++;
    }
}
static void burst(const uint8_t *d,unsigned slot)
{
    static const uint8_t pilot_b[]={2,0,2,0}, pilot_a[]={0,2,0,2};
    assert(!memcmp(d+164,pilot_b,4));
    uint8_t cw=(d[40]<<6)|(d[77]<<4)|(d[126]<<2)|d[163];
    int type=p2_duid_decode(cw);
    assert(type>=0 && p2_duid_encode(type)==cw);
    if (type!=P2_DUID_4V && type!=P2_DUID_2V) {
        signalling(d,slot,(unsigned)type);
        return;
    }
    assert(slot<10 && ptt==2 && !end && count<=252 && !memcmp(d,pilot_a,4));
    uint8_t payload[160]={0};
    for (unsigned i=4;i<163;i++) {
        if (i==40 || i==77 || i==126) continue;
        unsigned k=i<78?i-3:i-4;
        payload[k]=d[i]^p2_mask_dibit(mask,slot*180+6+i);
    }
    if (cycle==4) {
        assert(type==P2_DUID_2V);
        p2_2v_decode(payload,words+count,ess+16);
        count+=2;
        uint8_t alg,mi[9]; uint16_t key;
        assert(p2_ess_decode(ess,&alg,&key,mi)==0 && alg==P2_ALGID_CLEAR);
    } else {
        assert(type==P2_DUID_4V);
        p2_4v_decode(payload,words+count,ess+4*cycle);
        count+=4;
    }
    cycle=(cycle+1)%5;
}
int main(int argc,char **argv)
{
    int lab=argc==4 && !strcmp(argv[3],"--open705-loop");
    int grant=argc==4 && !strcmp(argv[3],"--granted");
    assert((argc==3 || lab || grant) && (!strcmp(argv[1],"0") || !strcmp(argv[1],"1")));
    unsigned ch=argv[1][0]-'0';
    p2_uplink_mask(0xbee00,0x3a5,0x293,mask);
    int index,last=-1;
    unsigned next=(ch?0:1)+(lab?0:2);
    while ((index=getchar())!=EOF) {
        unsigned slot=index%12;
        assert(index>last && (slot<10?(slot&1u)!=ch:slot==10+ch));
        if (slot<10) {
            if (grant && last<0) next=(unsigned)index;
            assert((unsigned)index==next);
            next+=2;
            if (next%12>=10) next+=2;
        }
        last=index;
        uint8_t d[168];
        assert(fread(d,1,sizeof d,stdin)==sizeof d);
        for (unsigned i=0;i<sizeof d;i++) assert(d[i]<=3);
        burst(d,slot);
    }
    assert(!ferror(stdin) && src==(lab?1:grant?1001+ch:4321) && group==(lab?1:(grant && ch)?4321:1234) && ptt==2 && end==2 && count);
    FILE *f=fopen(argv[2],"wb");
    assert(f && fwrite(words,9,count,f)==count && !fclose(f));
    fprintf(stderr,"H-CPM ch=%u src=%u group=%u PTT=%u ACTIVE=%u END=%u AMBE=%u\n",
            ch,src,group,ptt,active,end,count);
    // Feed the recovered words to an isolated site model. No RF output.
    p2_tx t[2],*channels[]={t,t+1};
    for (int i=0;i<2;i++) p2_tx_init(t+i,0x293);
    p2_mask(0xbee00,0x3a5,0x293,mask);
    unsigned k=0,idle=0;
    for (unsigned i=0;i<240;i++) {
        if (i==24) p2_tx_begin(t+ch,group,src);
        if (i>=24 && k<count) {
            while (k<count && p2_tx_voice(t+ch,words[k])) k++;
            if (k==count) {
                assert(t[ch].state==P2_TX_VOICE || t[ch].state==P2_TX_PTT);
                t[ch].ending=true; // finish all queued data even for short calls
            }
        }
        uint8_t data[180];
        p2_outbound_burst(channels,i%12,i/12,mask,data);
        assert(fwrite(data,1,180,stdout)==180);
        if (i>=24 && !p2_tx_busy(t+ch) && ++idle>=24 && i%4==1) {
            assert(k==count && t[ch].voice_frames==count);
            return 0;
        }
    }
    return 1;
}
