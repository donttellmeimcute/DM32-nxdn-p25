// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
// Synthetic baseband only. All destinations are memory buffers.
#include "bench.h"
#include <string.h>
static const dv_config fixture={.src=4321,.group=1234,.wacn=0xbee00,.sysid=0x3a5,.nac=0x293,
                                .callsign="XE1POC",.cc=1,.ran=1};
static bool silence(uint8_t *w,void *ctx)
{
    unsigned *left=ctx;
    if (!*left) return false;
    --*left;
    memcpy(w,p2_silence_vcw,9);
    return true;
}
unsigned bench_p2(unsigned channel,bench_poll stop)
{
    if (channel>1) return 0;
    static p25_follow_t f;
    static p2_uplink_session s;
    static p2_uplink_pcm slot;
    static p25_follow_cfg_t cfg;
    memset(&f,0,sizeof f);
    memset(&s,0,sizeof s);
    cfg=(p25_follow_cfg_t){.sysid=fixture.sysid,.wacn=fixture.wacn,.nac=fixture.nac,
        .tdma_tx=true,.flags=P25_FOLLOW_TX,.unit_id=fixture.src,.talk_group=fixture.group};
    f.cfg=&cfg;
    // Nonzero sentinel identifiers stand in for the two synthesizer settings.
    f.view=(p25_follow_view_t){.state=P25_FOLLOW_VOICE,.req=P25_REQ_TALK,.voice_tdma=true,
        .voice_slot=channel,.src=fixture.src,.tg=fixture.group,.voice_hz=1,.talk_hz=2,
        .wacn=fixture.wacn,.sysid=fixture.sysid,.nac=fixture.nac};
    f.acc.ptt=true;
    unsigned left=18, emitted=0;
    dmr_voice_source_t mic={.next=silence,.ctx=&left};
    p2_slot_clock clock={0};
    uint32_t base=UINT32_MAX-100000u, now=base+P2_SLOT_US;
    if (dv_p2_begin(&s,&f,&clock,now,1,&mic)) return 0;
    p2_slot_clock_isch(&clock,p2_slot_header(0,false),base);
    p2_slot_clock_isch(&clock,p2_slot_header(1,false),now);
    if (dv_p2_begin(&s,&f,&clock,now,3,&mic)) return 0;
    f.view.enc=true;
    if (dv_p2_begin(&s,&f,&clock,now,1,&mic)) return 0;
    f.view.enc=false;
    if (!dv_p2_begin(&s,&f,&clock,now,1,&mic)) return 0;
    uint32_t start;
    if (dv_p2_poll(&s,&clock,now+P2_CLOCK_FRESH_US,&start,&slot)!=P2_SESSION_ABORT) return 0;
    f.acc.talk_taken=false;
    if (!dv_p2_begin(&s,&f,&clock,now,1,&mic)) return 0;
    for (unsigned i=1;i<45;i++) {
        if (stop && stop()) { p2_session_abort(&s); return 0; }
        now=base+i*P2_SLOT_US;
        if (i>1) p2_slot_clock_isch(&clock,p2_slot_header(i,false),now);
        uint8_t physical=s.call.next_slot;
        bool expected=p2_uplink_slot_emits(&s.call,physical);
        p2_session_result result=dv_p2_poll(&s,&clock,now,&start,&slot);
        if (result==P2_SESSION_ABORT) return 0;
        if (result==P2_SESSION_END) return s.call.tx.voice_frames==18 ? emitted:0;
        if (result==P2_SESSION_BURST) {
            if (!expected || start!=now+P2_SLOT_US || slot.envelope[0] ||
                slot.envelope[239] || slot.envelope[120]!=65535) return 0;
            unsigned energy=0;
            for (unsigned k=0;k<240;k++) energy+=slot.deviation[k]!=0;
            if (!energy) return 0;
            emitted++;
            if (s.call.tx.state==P2_TX_VOICE && s.microphone && !left) p2_session_release(&s);
        } else {
            for (unsigned k=0;k<240;k++) if (slot.envelope[k] || slot.deviation[k]) return 0;
        }
    }
    p2_session_abort(&s);
    return 0;
}
static bool loopback(void *ctx,uint32_t ts,const int16_t *x,const uint16_t *env,unsigned n)
{
    (void)env;
    while (n) {
        unsigned use=n<36?n:36;
        dv_samples(ctx,x,use,ts*125u);
        ts+=use; x+=use; n-=use;
    }
    return true;
}
unsigned bench_loop(dv_mode mode,bench_poll stop)
{
    static dv_rx r;
    static dv_tx t;
    static const int16_t pad[160]={0};
    dv_config c=fixture;
    c.mode=mode;
    if (!dv_listen(&r,&c,4000,NULL,NULL)) return 0;
    dv_samples(&r,pad,160,0u-160u*125u);
    if (!dv_begin(&t,&c,loopback,&r)) return 0;
    for (unsigned i=0;i<36;i++) {
        if (stop && stop()) return 0;
        if (mode==P1 || mode==VW) {
            if (!dv_push(&t,imbe_silence,11)) return 0;
        } else if (!dv_push(&t,p2_silence_vcw,9)) return 0;
    }
    if (!dv_end(&t)) return 0;
    dv_samples(&r,pad,160,t.total*125u);
    return r.words;
}
