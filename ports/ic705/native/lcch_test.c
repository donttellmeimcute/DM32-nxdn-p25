// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
// Extra receive test, synthetic LCCH at the 24 kHz discriminator tap.
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "dv.h"
#include "xe_trunk.h"
#include "p25p2/p2_lcch_crc.h"
static unsigned ms=610,stamp=64128;
static void burst(int slot,p25_tsbk_t m,int bad)
{
    uint8_t d[24]={0},b[12],cw[63]={0},payload[160]={0},out[180],r[21];
    p25_tsbk_make(&m,b);
    d[1]=(b[0]&63)|64;
    memcpy(d+2,b+2,8);
    d[19]=0x29; d[20]=0x30;
    unsigned crc=p2_lcch_crc16(d,164)^bad;
    d[20]|=crc>>12; d[21]=crc>>4; d[22]=crc<<4;
    for (int i=0;i<180;i++) cw[5+i/6]|=((d[i/8]>>(7-i%8))&1)<<(5-i%6);
    p2_rs_encode(cw);
    for (int i=0,k=0;i<159;i++) {
        if (i==0 || i==37 || i==122) continue;
        payload[i]=(cw[5+k/3]>>(4-2*(k%3)))&3;
        k++;
    }
    assert((p2_lcch_decode(payload,r)>=0)==!bad);
    unsigned n=slot%12;
    uint64_t h=p2_burst_has_sync(n)?P2_S_ISCH:
        (p2_isch_encode(0x80|p2_isch_value(n&1,n/4,0,slot/12%4))^UINT64_C(0x8816ce36d7));
    p2_burst_build(h,P2_DUID_LCCH,payload,NULL,n,out);
    for (int i=0;i<720;i++) {
        static const int level[4]={3000,9000,-3000,-9000};
        xe_net_input(0,level[out[i/4]]);
        if (i%24==23) {
            stamp+=48;
            xe_net_input(1,(int16_t)stamp);
            xe_net_tick(++ms);
        }
    }
}
void check_lcch(void)
{
    uint32_t cc=438000000;
    xe_net_open(cc,1234,0,NULL,NULL);
    assert(xe_net_settled(cc,0));
    xe_net_tick(ms);
    assert(xe_net_settled(cc,ms) && xe_net_state()==XE_LCCH_HUNT);
    p25_tsbk_t id={.kind=P25_TSBK_NET,.u.net={.wacn=0xbee00,.sysid=0x3a5,.ch=1,.ssc=0x70}};
    p25_tsbk_t plan={.kind=P25_TSBK_IDEN,.u.iden={.form=P25_OP_IDEN_UP_TDMA,.id=1,.type=3,
        .spacing=100,.base=cc/5,.tx_off=-400}};
    p25_tsbk_t grant={.kind=P25_TSBK_GRANT,.u.grant={.ch=0x1005,.src=1001,.tg=1234}};
    for (int i=0;i<7;i++) burst(i,id,1);
    assert(xe_net_state()==XE_LCCH_HUNT);
    for (int i=7;i<16;i++) burst(i,id,0);
    printf("LCCH identity %s\n",xe_net_label());
    assert(xe_net_state()==XE_LCCH);
    for (int i=16;i<24;i++) burst(i,plan,0);
    for (int i=24;i<30;i++) burst(i,grant,0);
    assert(xe_net_target()==438025000);
    assert(xe_net_settled(438025000,ms) && xe_net_state()==XE_B);
    assert(!xe_net_ptt(1));
    xe_net_tick(ms);
    printf("LCCH invalid CRC rejected, grant RX=%u, %s, TX inhibited\n",xe_net_target(),xe_net_label());
    xe_net_close();
}
