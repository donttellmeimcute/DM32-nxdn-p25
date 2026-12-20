// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
// Synthetic C4FM site and recorded-in-source 8 kHz downlink fixture.
// No edits to the follower's view, no injected ISCH or scheduling decisions.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "xe_trunk.h"
#include "dv.h"
#include "air/air_syms.h"
#include "../src/pulse.inc"
#include "../tests/p2_selftest_wave.inc"
#define LINK_TAG_RX 0x1d
#include "stamp.inc"
enum { CC=438000000, CC_IN=433000000, VOICE=438025000, UP=433025000, TG=1234, ID=1001,
       SYS=0x3a5, WACN=0xbee00, NAC=0x293 };
static unsigned uid=ID,group=TG;
static unsigned ms,words,locked,sent,requests,cancels,refuse,through_radio;
static uint32_t last,now;
static int bad;
static FILE *capture,*microphone;
static unsigned fed,first_us,first_idx;
extern void test_radio_input(int tag,int16_t x);
extern void test_radio_init(void);
extern void test_radio_tune(uint32_t hz);
extern void test_radio_tick(void);
static void heard(const uint8_t *w) { assert(w); words++; }
static int allowed(uint32_t hz) { return hz==CC_IN || hz==UP; }
static int control(uint32_t hz,uint16_t nac,const uint8_t *b)
{
    p25_isp_t isp;
    static const unsigned expected[]={P25_ISP_U_REG_REQ,P25_ISP_GRP_AFF_REQ,P25_ISP_GRP_V_REQ};
    assert(hz==CC_IN && nac==NAC && p25_tsbk_crc(b)==(b[10]<<8|b[11]));
    assert(p25_isp_parse(b,&isp) && isp.src==uid && requests<3 && isp.opcode==expected[requests]);
    assert(requests?isp.tg==group:isp.wacn==WACN);
    requests++;
    return 1;
}
static int schedule(uint32_t hz,uint32_t when,uint8_t slot,const int16_t *d,const uint16_t *a)
{
    assert(hz==UP);
    unsigned nz=0;
    for (int i=0;i<240;i++) if (d[i] && a[i]) nz++;
    assert(nz>100);
    if (sent) assert(when-last>=29000 && when-last<=181000);
    if (capture) {
        if (!sent) { first_us=when; first_idx=slot; }
        unsigned idx=first_idx+(when-first_us+15000)/30000;
        int jitter=(int)(when-first_us-(idx-first_idx)*30000u);
        assert(jitter>=-500 && jitter<=500 && idx%12==slot);
        assert(!fseek(capture,(long)idx*240*4,SEEK_SET));
        for (int i=0;i<240;i++) {
            assert(fwrite(d+i,2,1,capture)==1);
            assert(fwrite(a+i,2,1,capture)==1);
        }
    }
    last=when; sent++;
    return !refuse;
}
static int mic(uint8_t *w)
{
    if (!microphone) { memcpy(w,p2_silence_vcw,9); return 1; }
    if (fed==36) return 0;
    assert(fread(w,9,1,microphone)==1);
    fed++;
    return 1;
}
static void cancel(void) { cancels++; }
static struct xe_timed_port port={WACN,ID,CC_IN,SYS,NAC,allowed,control,schedule,mic,cancel};
static void push(int16_t v)
{
    for (unsigned i=0;i<3;i++) {
        int w=xe_tag(0x1d000000|((uint16_t)v<<8),1);
        assert(w>>24==LINK_TAG_RX);
        if (through_radio) test_radio_input(w>>24,v);
        else xe_net_input(0,v);
        xe_adc=(xe_adc+1)&65535;
        w=xe_tag(0,1);
        xe_adc=(xe_adc+1)&65535;
        if (!w) continue;
        assert(w>>24==0x16);
        if (bad) { w+=256; bad=0; }
        if (through_radio) {
            test_radio_input(0x16,(int16_t)(w>>8));
            test_radio_tick();
        } else {
            xe_net_input(1,(int16_t)(w>>8));
            xe_net_tick(++ms);
        }
        if (xe_net_state()==XE_LOCK_A || xe_net_state()==XE_LOCK_B) locked++;
    }
}
static void broadcast(p25_tsbk_t m,int invalid)
{
    uint8_t unit[P25_UNIT_BYTES_MAX],b[12];
    unsigned n=p25_blocks_syms(1);
    m.last=true;
    p25_tsbk_make(&m,b);
    if (invalid==1) b[10]^=1;
    p25_unit_begin(unit,n,invalid==2?NAC+1:NAC,P25_DUID_TSDU,P25_SS_IDLE);
    p25_block_put(unit,0,b);
    for (unsigned i=0;i*3<n*5;i++) {
        int sum=0;
        for (int j=0;j<13;j++) {
            int pos=(int)(i*3/5)+j-6;
            if (pos>=0 && (unsigned)pos<n) sum+=pulse[i%5][j]*air_sym_level(air_sym_get(unit,pos));
        }
        push((int16_t)((sum*3000)>>14));
    }
}
static const p25_tsbk_t identity={.kind=P25_TSBK_NET,.u.net={.wacn=WACN,.sysid=SYS,.ch=1,.ssc=0x70}};
static const p25_tsbk_t site={.kind=P25_TSBK_RFSS,.u.site={.sysid=SYS,.rfss=1,.site=2,.ch=1,.ssc=0x70}};
static const p25_tsbk_t plan={.kind=P25_TSBK_IDEN,.u.iden={.form=P25_OP_IDEN_UP_TDMA,.id=1,.type=3,
    .spacing=100,.base=CC/5,.tx_off=-400}};
static void grant(unsigned id,unsigned tg,unsigned slot,unsigned svc,int invalid)
{
    p25_tsbk_t m={.kind=P25_TSBK_GRANT,.opcode=P25_OP_GRP_V_GRANT,.u.grant={
        .ch=0x1004+slot,.src=id,.tg=tg,.svc=svc}};
    for (int i=0;i<3;i++) broadcast(m,invalid);
}
static void begin(int active)
{
    xe_net_close();
    ms=UINT32_MAX-250;
    requests=sent=cancels=words=locked=refuse=last=0;
    xe_count=xe_stamp=0; xe_adc=65000;
    port.unit=uid;
    if (through_radio) test_radio_init();
    else {
        xe_net_open(CC,group,ms,heard,active?&port:NULL);
        assert(!xe_net_ptt(1) && !xe_net_settled(VOICE,ms) && xe_net_settled(CC,ms));
    }
    for (int i=0;i<5;i++) broadcast(identity,0);
    for (int i=0;i<4;i++) broadcast(site,0);
    for (int i=0;i<5;i++) broadcast(plan,0);
    assert(xe_net_state()==XE_CC);
    if (!active) return;
    assert(requests==1 && !xe_net_ptt(1));
    for (int i=0;i<6;i++)
        broadcast((p25_tsbk_t){.kind=P25_TSBK_REG_RSP,.u.reg={.id=uid,.addr=uid,.sysid=SYS}},0);
    assert(requests==2 && !xe_net_ptt(1));
    for (int i=0;i<3;i++)
        broadcast((p25_tsbk_t){.kind=P25_TSBK_AFF_RSP,.u.aff={.dst=uid,.tg=group}},0);
    assert(xe_net_ptt(1));
    for (int i=0;i<4;i++) broadcast(identity,0);
    assert(requests==3 && !sent);
}
static void assign(unsigned slot)
{
    grant(uid,group,slot,0,0);
    assert(xe_net_target()==VOICE && !sent);
    if (through_radio) test_radio_tune(VOICE);
    else {
        assert(xe_net_state()==XE_TUNE);
        assert(!xe_net_settled(CC,ms) && xe_net_settled(VOICE,ms));
    }
    assert(xe_net_state()==(slot?XE_B:XE_A));
    now=0;
}
static void samples(unsigned n)
{
    while (n-- && now<sizeof p2_fixture) push((int16_t)(p2_fixture[now++]*256));
}
void check_trunk(void)
{
    setbuf(stdout,NULL);
    begin(0);
    grant(ID,TG,0,0,1); grant(ID,TG,0,0,2);
    grant(ID,TG+1,0,0,0); grant(ID,TG,0,P25_SVC_PROTECTED,0);
    assert(xe_net_target()==CC && !xe_net_ptt(1));
    assign(0);
    samples(sizeof p2_fixture);
    printf("P2 TRACK CC, grant A, %u ms locked, %u AMBE+2 words, %u TX\n",locked,words,sent);
    assert(locked && words>=60 && !sent && !requests);
    xe_net_tick(ms+1100);
    assert(xe_net_target()==CC);
    through_radio=1; begin(0); assign(0); samples(sizeof p2_fixture); test_radio_tune(CC);
    assert(locked && !sent && !requests);
    through_radio=0;
    begin(0); assign(1); samples(6500);
    assert(locked && !words && !sent);
    xe_net_tick(ms+31); assert(xe_net_state()==XE_LOSS);
    begin(1); grant(ID+1,TG,0,0,0);
    assert(!sent && xe_net_target()==CC);
    begin(1);
    assert(xe_net_ptt(0));
    grant(ID,TG,0,0,0); assert(!sent && xe_net_target()==CC);
    for (unsigned slot=0;slot<2;slot++) {
        begin(1); assign(slot);
        while (now<sizeof p2_fixture && sent<2) samples(8);
        printf("P2 simulated port %c, %u access messages, %u ms locked, %u H-CPM slots\n",
               'A'+slot,requests,locked,sent);
        assert(locked && sent>=2 && !cancels);
        bad=1; samples(8);
        assert(cancels && xe_net_target()==CC);
        unsigned count=sent; samples(2000); assert(sent==count);
    }
    // The fixture carries a different talker and group on B.
    begin(1); assign(1); samples(8000);
    assert(sent && cancels && xe_net_target()==CC);
    for (unsigned slot=0;slot<2;slot++) {
        uid=slot?1002:ID;
        group=slot?4321:TG;
        begin(1); assign(slot);
        capture=fopen(slot?"granted-1.bb":"granted-0.bb","wb");
        microphone=fopen("mic.amb","rb");
        assert(capture && microphone);
        fed=0;
        while (now<sizeof p2_fixture && fed<36 && !cancels) samples(8);
        assert(fed==36 && !cancels && xe_net_ptt(0));
        samples(8000);
        printf("P2 grant %c with PTT release, %u scheduled slots, %u encoded frames, return %u\n",
               'A'+slot,sent,fed,xe_net_target());
        assert(sent>=14 && cancels && xe_net_target()==CC);
        fclose(capture); fclose(microphone);
        capture=microphone=NULL;
    }
    uid=ID; group=TG;
    begin(1); grant(ID,TG,0,0,0);
    assert(xe_net_target()==VOICE && !xe_net_settled(VOICE,ms+1000));
    assert(cancels && !sent && xe_net_target()==CC);
    begin(1); grant(ID,TG,0,0,0);
    assert(xe_net_target()==VOICE && xe_net_ptt(0) && !xe_net_settled(VOICE,ms));
    assert(cancels && !sent && xe_net_target()==CC);
    begin(1); assign(0); refuse=1;
    samples(8000);
    assert(sent==1 && cancels && xe_net_target()==CC);
    begin(1); assign(0);
    for (unsigned i=0;i<8000;i++) push(0);
    assert(!sent && xe_net_target()==CC);
    xe_net_close();
    xe_net_open(CC,TG,0,heard,NULL);
    assert(xe_net_settled(CC,0));
    xe_net_tick(610);
    assert(xe_net_settled(CC,610) && xe_net_state()==XE_LCCH_HUNT);
    xe_net_close();
    puts("P2 invalid CRC, NAC, TG, protected, foreign and late grants, stale clock, DMA gap, transport refusal and no ISCH passed");
}
