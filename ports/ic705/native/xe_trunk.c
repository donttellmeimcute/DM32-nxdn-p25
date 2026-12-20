// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
#include "xe_trunk.h"
#include "dv.h"
#include <string.h>

enum { BLOCK=24, FRAMES_48K=48, TAPS=37, MAX_STALL_MS=30, GRANT_LOCK_MS=900 };
static struct {
    p25_follow_t f;
    p25_follow_cfg_t cfg;
    p25_follow_cc_t cc;
    p25_rx_t rx;
    air_framer_t fr;
    air_softmodem_t modem;
    uint8_t hard[P25_UNIT_BYTES_MAX];
    int8_t soft[P25_UNIT_SYMS_MAX];
    p2_pcm pcm;
    p2_uplink_session tx;
    p2_uplink_pcm out;
    dmr_voice_source_t mic;
    const struct xe_timed_port *port;
    void (*voice)(const uint8_t *);
    uint32_t ms, last_ms, grant_ms, end_us, target, tuned, source;
    uint16_t stamp;
    int16_t x[BLOCK], delay[TAPS];
    unsigned used, head;
    uint8_t kind;
    bool active, anchored, clear, failed, pending_end, blocked, down;
} net;
static volatile int display;

static void revoke(void)
{
    if (net.port) net.port->cancel();
    p2_session_abort(&net.tx);
    net.blocked=true;
}
static void tune(uint32_t hz,uint8_t what,uint32_t id,void *ctx)
{
    (void)ctx; (void)id;
    if (net.tx.open) revoke();
    if (what==P25_FOLLOW_TUNE_TALK) net.grant_ms=net.ms;
    net.kind=what;
    net.target=hz;
    net.tuned=0;
    net.anchored=net.clear=net.pending_end=false;
    net.used=0;
    display=XE_TUNE;
}
static bool control(uint32_t hz,const uint8_t b[12],void *ctx)
{
    (void)ctx;
    const struct xe_timed_port *p=net.port;
    const p25_follow_view_t *v=&net.f.view;
    return p && net.anchored && net.tuned==net.cc.hz && hz==p->cc_in &&
           p->allowed(hz) && v->wacn==p->wacn && v->sysid==p->sysid && v->nac==p->nac &&
           p->control(hz,v->nac,b);
}
static const p25_follow_hooks_t hooks={.tune=tune,.send=control};
static void unit(const p25_rx_unit_t *u,void *ctx)
{
    (void)ctx;
    if (net.f.tuning || u->duid!=P25_DUID_TSDU || u->nid_errs<0 ||
        (net.f.view.state==P25_FOLLOW_CONTROL && u->nac!=net.f.view.nac)) return;
    p25_follow_unit(&net.f,u,net.ms);
}
static void chunk(const air_chunk_t *c,void *ctx)
{
    (void)ctx;
    if (!net.f.tuning) air_framer_rx(&net.fr,c);
}
static void lcch(void *ctx,uint8_t ch,const uint8_t *pdu)
{
    (void)ctx; (void)ch;
    if (!net.f.tuning && net.kind==P25_FOLLOW_TUNE_LCCH)
        p25_follow_lcch(&net.f,pdu,net.ms);
}
static void mac(void *ctx,uint8_t ch,const p2_mac *m)
{
    (void)ctx;
    const p25_follow_view_t *v=&net.f.view;
    if (net.f.tuning || ch!=v->voice_slot || v->state!=P25_FOLLOW_VOICE) return;
    if (v->req==P25_REQ_TALK) {
        bool forced=(m->release_flags&P2_RELEASE_FORCED) && m->release_target==v->src && m->release_nac==v->nac;
        bool conflict=(m->opcode==P2_MAC_PTT && (m->source!=v->src || m->group!=v->tg || m->algid!=P2_ALGID_CLEAR)) ||
            (m->opcode==P2_MAC_ACTIVE && m->user && ((m->user_source && m->user_source!=v->src) ||
             m->user_group!=v->tg || (m->svc&P2_SVC_ENCRYPTED)));
        if (forced || conflict || (net.tx.open && !p2_session_observe(&net.tx,m))) revoke();
        return;
    }
    if (m->opcode==P2_MAC_PTT || (m->opcode==P2_MAC_ACTIVE && m->user)) {
        bool ptt=m->opcode==P2_MAC_PTT;
        uint16_t group=ptt?m->group:m->user_group;
        net.source=ptt?m->source:m->user_source;
        net.clear=group==net.cfg.talk_group && group==v->tg &&
                  (ptt?m->algid==P2_ALGID_CLEAR:!(m->svc&P2_SVC_ENCRYPTED));
        if (net.clear) p25_follow_tdma_voice(&net.f,net.source,net.ms);
    } else if (m->opcode==P2_MAC_END_PTT || m->opcode==P2_MAC_IDLE || m->opcode==P2_MAC_HANGTIME) {
        net.clear=false;
        if (net.f.voice_heard) net.pending_end=true;
    }
}
static void voice(void *ctx,uint8_t ch,const uint8_t *word,bool encrypted)
{
    (void)ctx;
    if (encrypted) net.clear=false;
    if (net.f.tuning || !net.clear || net.pending_end || net.f.view.voice_slot!=ch ||
        net.f.view.req==P25_REQ_TALK) return;
    p25_follow_tdma_voice(&net.f,net.source,net.ms);
    if (net.voice) net.voice(word);
}
static bool next_word(uint8_t *word,void *ctx)
{
    (void)ctx;
    return net.port && net.down && net.port->next_word(word);
}
static bool qualified(const struct xe_timed_port *p)
{
    return p && p->allowed && p->control && p->schedule && p->next_word && p->cancel &&
           p->unit && p->unit<0xffffff && p->wacn<=0xfffff && p->sysid<=0xfff &&
           p->nac<=0xfff && p->cc_in && p->allowed(p->cc_in);
}
void xe_net_close(void)
{
    if (net.active) {
        revoke();
        p25_follow_end(&net.f);
    }
    memset(&net,0,sizeof net);
    display=XE_OFF;
}
void xe_net_open(uint32_t cc,uint16_t tg,uint32_t ms,void (*sink)(const uint8_t *),
                 const struct xe_timed_port *port)
{
    xe_net_close();
    if (!cc || !tg || (port && !qualified(port))) return;
    net.active=true;
    net.port=port;
    net.voice=sink;
    net.ms=ms;
    net.cc=(p25_follow_cc_t){.hz=cc,.tx_hz=port?port->cc_in:0,.site=0xff};
    net.cfg=(p25_follow_cfg_t){
        .ncc=1,.cc=&net.cc,.tdma_rx=true,.tdma_cc=!port,.tdma_tx=port!=NULL,
        .flags=P25_FOLLOW_SKIP_ENC|P25_FOLLOW_NO_UNIT|(port?P25_FOLLOW_TX:0),
        .talk_group=tg,.unit_id=port?port->unit:0,.nac=port?port->nac:P25_NAC_ANY,
        .wacn=port?port->wacn:P25_FOLLOW_WACN_ANY,.sysid=port?port->sysid:P25_FOLLOW_SYSID_ANY
    };
    net.mic.next=next_word;
    p25_follow_begin(&net.f,&net.cfg,&hooks,NULL,ms);
}
uint32_t xe_net_target(void) { return net.target; }
int xe_net_settled(uint32_t hz,uint32_t ms)
{
    p25_follow_view_t *v=&net.f.view;
    if (!net.active || !hz || hz!=net.target || !net.f.tuning) return 0;
    if (v->req==P25_REQ_TALK && (!net.down || ms-net.grant_ms>=GRANT_LOCK_MS)) {
        // p25_follow_retuned starts a new receiver dwell. Never let that
        // extend an outstanding grant or resurrect a released PTT.
        revoke();
        if (net.down) xe_net_ptt(0);
        p25_follow_talk_end(&net.f,ms);
        return 0;
    }
    net.ms=net.last_ms=ms;
    net.anchored=net.clear=net.pending_end=net.failed=net.blocked=false;
    net.used=net.head=0;
    memset(net.delay,0,sizeof net.delay);
    memset(&net.pcm,0,sizeof net.pcm);
    if (net.kind==P25_FOLLOW_TUNE_CONTROL) {
        p25_rx_init(&net.rx,net.cfg.nac,unit,NULL,NULL);
        net.rx.trunk=true;
        air_framer_init(&net.fr,&p25_air_mode,&net.rx,net.hard,net.soft,P25_UNIT_SYMS_MAX);
        if (!air_softmodem_rx_open(&net.modem,&p25_air_mode.profile,8000,5000,chunk,NULL)) return 0;
    } else if (net.kind==P25_FOLLOW_TUNE_LCCH) {
        p2_rx_init(&net.pcm.rx,P2_RX_CONTROL,0,0,0,NULL,NULL,NULL);
        net.pcm.rx.on_lcch=lcch;
    } else {
        if (!v->voice_tdma || v->enc || v->unit_call || v->tg!=net.cfg.talk_group ||
            v->wacn>0xfffff || v->sysid>0xfff || v->nac>0xfff) return 0;
        p2_rx_init(&net.pcm.rx,v->voice_slot,v->wacn,v->sysid,v->nac,mac,voice,NULL);
    }
    p2_pcm_reset(&net.pcm);
    net.tuned=hz;
    p25_follow_retuned(&net.f,ms);
    xe_net_tick(ms);
    return 1;
}
int xe_net_ptt(int down)
{
    if (!net.active || !net.port || net.down==!!down) return 0;
    if (down && (!net.anchored || net.f.tuning || net.f.view.state!=P25_FOLLOW_CONTROL ||
        net.f.view.reg!=P25_REG_READY || net.f.view.aff_tg!=net.cfg.talk_group ||
        p25_follow_can_talk(&net.f.view,net.cfg.flags)!=P25_TALK_OK)) return 0;
    net.down=!!down;
    p25_follow_ptt(&net.f,net.down,net.ms);
    if (!down && net.tx.open) p2_session_release(&net.tx);
    return 1;
}
void xe_net_gap(void)
{
    if (!net.active || net.f.tuning) return;
    if (net.tx.open || net.f.view.req==P25_REQ_TALK) revoke();
    if (net.down) xe_net_ptt(0);
    net.anchored=net.clear=false;
    net.used=net.head=0;
    memset(net.delay,0,sizeof net.delay);
    if (net.kind==P25_FOLLOW_TUNE_CONTROL) {
        air_softmodem_rx_reset(&net.modem);
        air_framer_rx_reset(&net.fr);
    }
    p2_pcm_reset(&net.pcm);
    net.failed=true;
    display=XE_LOSS;
}
static bool synced(void)
{
    const p2_slot_clock *c=&net.pcm.clock;
    return net.anchored && net.pcm.rx.locked && c->streak>=2 &&
           (c->voice_channels & (1u<<net.f.view.voice_slot)) &&
           net.end_us-c->start_us<P2_CLOCK_FRESH_US;
}
static void uplink(void)
{
    const p25_follow_view_t *v=&net.f.view;
    const struct xe_timed_port *p=net.port;
    uint32_t start;
    if (v->req!=P25_REQ_TALK) return;
    if (!p || net.blocked || v->reg!=P25_REG_READY || v->aff_tg!=v->tg ||
        !p->allowed(v->talk_hz) || net.tuned!=v->voice_hz || !v->voice_tdma ||
        v->src!=p->unit || v->tg!=net.cfg.talk_group || v->nac!=p->nac) goto end;
    if (!net.tx.open) {
        if (!net.down || net.ms-net.grant_ms>=GRANT_LOCK_MS) goto end;
        if (!synced()) return;
        if (!dv_p2_begin(&net.tx,&net.f,&net.pcm.clock,net.end_us,net.tuned,&net.mic)) goto end;
    }
    switch (dv_p2_poll(&net.tx,&net.pcm.clock,net.end_us,&start,&net.out)) {
    case P2_SESSION_WAIT: return;
    case P2_SESSION_BURST:
        if (!p->schedule(v->talk_hz,start,(net.tx.call.next_slot+11u)%12u,
                         net.out.deviation,net.out.envelope)) goto end;
        return;
    default: break;
    }
end:
    revoke();
    if (net.down) xe_net_ptt(0);
    p25_follow_talk_end(&net.f,net.ms);
}
void xe_net_tick(uint32_t ms)
{
    if (!net.active || net.f.tuning) return;
    net.ms=ms;
    if (net.anchored && ms-net.last_ms>=MAX_STALL_MS) xe_net_gap();
    if (net.f.view.req==P25_REQ_TALK && (net.blocked ||
        (!net.tx.open && (!net.down || ms-net.grant_ms>=GRANT_LOCK_MS)))) uplink();
    if (net.f.tuning) return;
    p25_follow_tick(&net.f,ms);
    if (net.f.tuning) return;
    if (net.failed) display=XE_LOSS;
    else if (net.f.view.state==P25_FOLLOW_VOICE)
        display=(synced()?XE_LOCK_A:XE_A)+net.f.view.voice_slot;
    else if (net.f.view.state==P25_FOLLOW_CONTROL) display=net.f.view.cc_tdma?XE_LCCH:XE_CC;
    else display=net.kind==P25_FOLLOW_TUNE_LCCH?XE_LCCH_HUNT:XE_HUNT;
}
// 37-tap linear phase, Kaiser beta 6, 3.6 kHz at 24 kHz, Q15 sum 32768.
static int16_t decimate(const int16_t *x)
{
    static const int16_t h[TAPS]={-8,-6,23,65,60,-47,-210,-249,0,453,703,300,-748,-1682,-1336,995,4793,8365,
        9826,8365,4793,995,-1336,-1682,-748,300,703,453,0,-249,-210,-47,60,65,23,-6,-8};
    for (int k=0;k<3;k++) {
        net.delay[net.head]=x[k];
        net.head=(net.head+1)%TAPS;
    }
    int32_t sum=0;
    for (unsigned i=0;i<TAPS;i++) sum+=net.delay[(net.head+i)%TAPS]*h[i];
    int v=sum>>15;
    return v>32767?32767:v< -32768?-32768:(int16_t)v;
}
void xe_net_input(int marker,int16_t x)
{
    if (!net.active || net.f.tuning) return;
    if (!marker) {
        if (net.used==BLOCK) xe_net_gap();
        net.x[net.used++]=x;
        return;
    }
    uint16_t stamp=(uint16_t)x;
    if (net.anchored && (net.used!=BLOCK || (uint16_t)(stamp-net.stamp)!=FRAMES_48K)) xe_net_gap();
    net.last_ms=net.ms;
    net.stamp=stamp;
    net.used=0;
    if (!net.anchored) {
        // The first marker establishes the epoch. Discard its partial block.
        net.end_us=(uint32_t)stamp*1000u/FRAMES_48K;
        net.anchored=true;
        return;
    }
    net.failed=false;
    int16_t y[BLOCK/3];
    for (unsigned i=0;i<BLOCK/3;i++) y[i]=decimate(net.x+3*i);
    net.end_us+=1000u;
    // Last sample is coincident with this marker, before the FIR's 750 us delay.
    uint32_t first=net.end_us-7u*125u-750u;
    if (net.kind==P25_FOLLOW_TUNE_CONTROL) {
        air_softmodem_rx(&net.modem,y,BLOCK/3,first);
    } else {
        p2_pcm_push(&net.pcm,y,BLOCK/3,first);
        if (!net.pcm.rx.locked) net.clear=false;
        if (net.pending_end) p25_follow_tdma_end(&net.f,net.ms);
        if (!net.f.tuning) uplink();
    }
}
int xe_net_state(void) { return display; }
const char *xe_net_label(void)
{
    static const char *const names[]={"P2 OFF","P2 FIND","P2 TDMA","P2 CC","P2 LCCH","P2 TUNE",
        "P2 A","P2 B","LOCK A","LOCK B","P2 LOSS"};
    return names[display];
}
