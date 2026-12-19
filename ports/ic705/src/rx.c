// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
#include "dv.h"
#include "ysf/ysf_voice.h"
#include <string.h>
static void deliver(dv_rx *r,const uint8_t *w,unsigned n,uint8_t errors)
{
    if (!r->clear) return;
    r->words++;
    if (r->voice) r->voice(r->ctx,w,n,errors);
}
static void end_call(void *ctx) { ((dv_rx *)ctx)->clear=false; }
static void on_nxdn(const nxdn_call_t *v,void *ctx)
{
    dv_rx *r=ctx;
    r->frames++; r->src=v->vcall.src; r->group=v->vcall.dst; r->code=v->ran;
    r->clear=v->have_vcall && !v->vcall.cipher && (!r->c.group || r->c.group==r->group);
}
static void nvoice(const uint8_t *w,void *ctx) { deliver(ctx,w,9,0); }
static const nxdn_call_sink_t ns={on_nxdn,on_nxdn,nvoice,end_call};
static void on_p25(const p25_call_t *v,void *ctx)
{
    dv_rx *r=ctx;
    r->frames++; r->src=v->lc.src; r->group=v->lc.tgid;
    r->clear=v->have_alg && v->algid==P25_ALGID_CLEAR && (!r->c.group || r->c.group==r->group);
}
static void pvoice(const uint8_t *w,uint8_t errors,void *ctx) { deliver(ctx,w,11,errors); }
static const p25_call_sink_t ps={.start=on_p25,.update=on_p25,.voice=pvoice,.end=end_call};
static void on_ysf(const ysf_rx_frame_t *v,void *ctx)
{
    dv_rx *r=ctx;
    r->frames++; r->code=v->fich.sc;
    r->clear=!r->c.dgid || r->c.dgid==r->code;
    if (!r->clear) { r->rejected++; return; }
    if (v->fich.fi==YSF_FI_HEADER && v->dch_len==20) memcpy(r->call,v->dch+10,10);
    if (v->fich.dt==YSF_DT_VD_MODE2 && v->fich.fn==1 && v->dch_len==10)
        memcpy(r->call,v->dch,10);
    if (!v->voice_len) return;
    for (unsigned i=v->voice_first;i<YSF_BLOCKS;i++) {
        uint8_t w[11];
        if (v->voice_len==18) {
            uint8_t errors=ysf_voice_vw_decode(v->voice[i],w);
            deliver(r,w,11,errors);
        } else if (v->voice_len==13) {
            unsigned errors;
            ysf_voice_dn_to_frame(v->voice[i],w,&errors);
            deliver(r,w,9,(uint8_t)errors);
        } else if (v->voice_len==9) deliver(r,v->voice[i],9,0);
    }
}
static const ysf_rx_sink_t ys={on_ysf,end_call};
static void mac(void *ctx,uint8_t channel,const p2_mac *m)
{
    dv_rx *r=ctx;
    if (channel!=r->c.slot) return;
    r->frames++;
    if (m->opcode==P2_MAC_PTT) {
        r->src=m->source; r->group=m->group;
        r->clear=m->algid==P2_ALGID_CLEAR && (!r->c.group || r->group==r->c.group);
    } else if (m->opcode==P2_MAC_ACTIVE && m->user) {
        r->src=m->user_source; r->group=m->user_group;
        r->clear=!(m->svc & P2_SVC_ENCRYPTED) && (!r->c.group || r->group==r->c.group);
    } else if (m->opcode==P2_MAC_END_PTT || m->opcode==P2_MAC_IDLE || m->opcode==P2_MAC_HANGTIME)
        r->clear=false;
}
static void vcw(void *ctx,uint8_t channel,const uint8_t *w,bool encrypted)
{
    dv_rx *r=ctx;
    if (encrypted || channel!=r->c.slot) { r->rejected++; return; }
    deliver(r,w,9,0);
}
static void chunk(const air_chunk_t *c,void *ctx)
{
    dv_rx *r=ctx;
    if (r->c.mode==DMR) dv_dmr_feed(r,c);
    else air_framer_rx(&r->fr,c);
}
bool dv_listen(dv_rx *r,const dv_config *c,uint16_t scale,dv_voice out,void *ctx)
{
    if (!r || !c || (unsigned)c->mode>=DV_COUNT || c->ran>63 || c->dgid>127 ||
        c->slot>1 || c->nac>0xfff || c->cc>15 || c->sysid>0xfff || c->wacn>0xfffff) return false;
    memset(r,0,sizeof *r);
    r->voice=out; r->ctx=ctx; r->c=*c;
    const air_mode_t *mode;
    void *engine;
    switch (c->mode) {
    case P2:
        p2_rx_init(&r->p2.rx,c->slot,c->wacn,c->sysid,c->nac,mac,vcw,r);
        p2_pcm_reset(&r->p2);
        return true;
    case DMR:
        return air_softmodem_rx_open(&r->modem,&dv_dmr_profile,8000,scale,chunk,r);
    case P1:
        p25_call_rx_init(&r->p,c->nac,&ps,r);
        mode=&p25_air_mode; engine=&r->p.rx;
        break;
    case N48: case N96:
        nxdn_call_rx_init(&r->n,c->ran,&ns,r);
        mode=c->mode==N48?&nxdn_air_mode:&nxdn_air_mode_9600;
        engine=&r->n.rx;
        break;
    default:
        ysf_rx_init(&r->y,&ys,r);
        mode=c->narrow?&ysf_air_mode_narrow:&ysf_air_mode;
        engine=&r->y;
    }
    air_framer_init(&r->fr,mode,engine,r->hard,r->soft,P25_UNIT_SYMS_MAX);
    if (!air_softmodem_rx_open(&r->modem,&mode->profile,8000,scale,chunk,r)) return false;
    if (c->mode==DN || c->mode==VW) {
        // The 8 kHz YSF tap already smooths the pulse. Extra averaging
        // here costs the unprotected DN bits on back-to-back transitions.
        r->modem.gain*=r->modem.box;
        r->modem.box=1;
    }
    return true;
}
void dv_gap(dv_rx *r)
{
    r->running=false; r->clear=false; r->gaps++;
    r->src=r->group=0; r->call[0]=0;
    if (r->c.mode==P2) { p2_pcm_reset(&r->p2); return; }
    air_softmodem_rx_reset(&r->modem);
    if (r->c.mode==DMR) memset(&r->d,0,sizeof r->d);
    else air_framer_rx_reset(&r->fr);
}
void dv_samples(dv_rx *r,const int16_t *x,uint16_t n,uint32_t ts)
{
    if (!r || !x || !n) return;
    if (r->c.mode==DMR && n>96) {
        while (n) {
            uint16_t k=n>96?96:n;
            dv_samples(r,x,k,ts); ts+=125u*k; x+=k; n-=k;
        }
        return;
    }
    if (r->running && r->next_us!=ts) dv_gap(r);
    r->running=true; r->next_us=ts+n*125u;
    if (r->c.mode==DMR) {
        for (uint16_t i=0;i<n;i++) r->d.audio[r->d.write++ & 511u]=x[i];
        if (r->d.filled<512) {
            r->d.filled+=n;
            if (r->d.filled>512) r->d.filled=512;
        }
    }
    if (r->c.mode==P2) {
        p2_pcm_push(&r->p2,x,n,ts);
        if (!r->p2.rx.locked) r->clear=false;
    } else air_softmodem_rx(&r->modem,x,n,ts);
}
