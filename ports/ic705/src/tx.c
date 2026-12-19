// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
#include "dv.h"
#include "air/air_syms.h"
#include "ysf/ysf_voice.h"
#include <string.h>
#include "pulse.inc"

static bool emit(dv_tx *t, const int16_t *x, const uint16_t *env, unsigned n)
{
    if (n && !t->out(t->ctx,t->total,x,env,n)) t->live=false;
    if (t->live) t->total+=n;
    return t->live;
}
// Continuous sample-domain frequency pulses. The P25 table assumes a direct FM
// deviation input. No target DAC response, gain or PA calibration is implied.
static unsigned c4fm(dv_tx *t,int level,int16_t *out)
{
    t->sym[t->symbols++ & 15]=level;
    unsigned n=0;
    while (t->samples*3/5+6<t->symbols) {
        unsigned base=t->samples*3/5;
        const int16_t *p=pulse[t->samples%5];
        int32_t sum=0;
        for (unsigned i=0;i<13;i++) sum+=p[i]*t->sym[(base+i-6)&15];
        out[n++]=(int16_t)((sum*2400)>>14);
        t->samples++;
    }
    return n;
}
static bool modulate(dv_tx *t,const uint8_t *b,unsigned first,unsigned len,bool flush)
{
    int16_t x[112];
    unsigned n=0;
    for (unsigned i=0;i<len;i++) {
        uint8_t d=air_sym_get(b,first+i);
        if (t->c.mode==P1) n+=c4fm(t,air_sym_level(d),x+n);
        else if (t->c.mode==N48) n+=nxdn_mod_dibit(&t->slow,d,x+n);
        else n+=ysf_mod_dibit(&t->fast,d,x+n);
        if (n>=88) {
            if (!emit(t,x,NULL,n)) return false;
            n=0;
        }
    }
    if (flush) {
        if (t->c.mode==P1) { for (unsigned i=0;i<6;i++) n+=c4fm(t,0,x+n); }
        else if (t->c.mode==N48) n+=nxdn_mod_flush(&t->slow,x+n);
        else n+=ysf_mod_flush(&t->fast,x+n);
    }
    return emit(t,x,NULL,n);
}
static bool drain(dv_tx *t)
{
    for (int guard=0;guard<32;guard++) {
        bool p=t->c.mode==P1;
        uint16_t first=0;
        uint16_t n=p ? p25_call_tx_ready(&t->p,&first) : nxdn_call_tx_ready(&t->n,&first);
        if (!n) return true;
        if (!modulate(t,p?t->p.unit:nxdn_call_tx_syms(&t->n),first,n,false)) return false;
        if (p) p25_call_tx_sent(&t->p,n);
        else nxdn_call_tx_sent(&t->n,n);
    }
    t->live=false;
    return false;
}
static void yvoice(void *ctx,unsigned frame,unsigned k,uint8_t *out,unsigned len)
{
    (void)frame;
    dv_tx *t=ctx;
    if (len==18) ysf_voice_vw_encode(t->words[k],out);
    else if (len==13) ysf_voice_dn_from_frame(t->words[k],out);
}
static bool yframe(dv_tx *t,unsigned index)
{
    uint8_t b[YSF_FRAME_BYTES];
    if (!ysf_tx_frame_build(&t->y,index,b)) return false;
    return modulate(t,b,0,YSF_FRAME_DIBITS,false);
}
// DMR direct MS timing. Center 132 dibits in one slot, leave the other quiet.
// The envelope is a separate output. Silence alone never switches a PA off.
static bool dslot(dv_tx *t,bool data,bool end)
{
    uint8_t b[33];
    int16_t x[480]={0};
    uint16_t env[480]={0};
    if (data) dv_dmr_build(b,t->lc,t->c.cc,end);
    else {
        dv_dmr_voice(b,t->words,t->c.cc,t->phase,t->emb);
        t->phase=(t->phase+1u)%6u;
    }
    ysf_mod_init(&t->fast,737);
    unsigned n=10;
    for (unsigned i=0;i<132;i++) n+=ysf_mod_dibit(&t->fast,air_sym_get(b,i),x+n);
    n+=ysf_mod_flush(&t->fast,x+n);
    if (n!=230) return false;
    for (unsigned i=10;i<n;i++) env[i]=65535;
    for (unsigned i=1;i<=4;i++) env[10-i]=env[n-1+i]=(uint16_t)((5-i)*13107);
    return emit(t,x,env,480);
}
bool dv_begin(dv_tx *t,const dv_config *c,dv_sink sink,void *ctx)
{
    if (!t || !c || !sink) return false;
    memset(t,0,sizeof *t);
    if ((unsigned)c->mode>=P2) return false;
    t->c=*c; t->out=sink; t->ctx=ctx;
    if (c->mode==DN || c->mode==VW) {
        if (!c->callsign[0] || c->callsign[10] || c->dgid>127) return false;
        ysf_mod_init(&t->fast,c->narrow?512:1024);
        t->y=(ysf_tx_config){.dt=c->mode==DN?YSF_DT_VD_MODE2:YSF_DT_VOICE_FR,
            .dev=c->narrow,.dgid=c->dgid,.cycles=1,.ctx=t,.voice=yvoice};
        memset(t->y.src,' ',10); memset(t->y.dest,' ',10);
        memset(t->y.down,' ',10); memset(t->y.up,' ',10);
        memset(t->y.rem1,' ',10); memset(t->y.rem2,' ',10);
        memset(t->y.rem3,' ',10); memset(t->y.rem4,' ',10);
        for (unsigned i=0;i<10 && c->callsign[i];i++) t->y.src[i]=c->callsign[i];
        memcpy(t->y.dest,"ALL",3);
        t->live=true;
        uint8_t lead[36];
        memset(lead,0x77,sizeof lead);
        return modulate(t,lead,0,144,false) && yframe(t,0);
    }
    if (!c->src || c->src>=0xffffffu || !c->group || c->group>0xffffffu) return false;
    if (c->mode==DMR) {
        if (c->cc>15 || c->slot>1) return false;
        dmr_lc_t lc={.flco=DMR_FLCO_GROUP_VOICE,.dst=c->group,.src=c->src};
        dmr_lc_pack(&lc,t->lc);
        dmr_emb_lc_encode(t->lc,t->emb);
        t->live=true;
        if (c->slot) {
            const int16_t z[240]={0}; const uint16_t muted[240]={0};
            if (!emit(t,z,muted,240)) return false;
        }
        for (unsigned i=0;i<3;i++) if (!dslot(t,true,false)) return false;
        // Give a receiver two bursts (A and B) to qualify the colour code
        // before the first user word. Keep the normal embedded LC cycle.
        for (unsigned i=0;i<6;i++) if (!dv_push(t,p2_silence_vcw,9)) return false;
        return true;
    }
    if (c->group>65535) return false;
    if (c->mode==P1) {
        if (c->nac>0xfff || c->nac==P25_NAC_ANY || c->nac==P25_NAC_REPEAT_ANY) return false;
        p25_lc_t lc={.lcf=P25_LCF_GROUP,.src=c->src,.tgid=c->group};
        p25_call_tx_begin(&t->p,c->nac,&lc,P25_SS_UNKNOWN);
    } else {
        if (c->ran>63 || c->src>NXDN_UNIT_MAX) return false;
        bool fast=c->mode==N96;
        if (fast) ysf_mod_init(&t->fast,910);
        else nxdn_mod_init(&t->slow,1024);
        nxdn_vcall_t v={.msg=NXDN_MSG_VCALL,.src=c->src,.dst=c->group,
            .call_type=NXDN_CALL_GROUP,.voice_opt=fast?NXDN_VOICE_9600_EHR:NXDN_VOICE_4800_EHR};
        nxdn_call_tx_begin(&t->n,&v,c->ran,NXDN_DIR_INBOUND,fast);
    }
    t->live=true;
    if (c->mode==P1) {
        uint8_t lead[36];
        memset(lead,0x5f,sizeof lead);
        if (!modulate(t,lead,0,144,false)) return false;
    } else {
        // First send the preamble, then repeat the complete SACCH/VCALL
        // header without restarting the pulse shaper. drain() sends the
        // second copy and hands off to the first voice superframe.
        uint16_t first, n=nxdn_call_tx_ready(&t->n,&first);
        if (n!=NXDN_PREAMBLE_SYMS ||
            !modulate(t,nxdn_call_tx_syms(&t->n),first,n,false)) return false;
        nxdn_call_tx_sent(&t->n,n);
        n=nxdn_call_tx_ready(&t->n,&first);
        if (n!=NXDN_FRAME_SYMS ||
            !modulate(t,nxdn_call_tx_syms(&t->n),first,n,false)) return false;
    }
    return drain(t);
}
bool dv_push(dv_tx *t,const uint8_t *word,unsigned size)
{
    if (!t || !t->live || !word) return false;
    dv_mode m=t->c.mode;
    if (size!=((m==P1 || m==VW)?11u:9u)) return false;
    if (m==P1) {
        if (!p25_call_tx_wants_voice(&t->p)) return false;
        p25_call_tx_voice(&t->p,word);
        return drain(t);
    }
    if (m==N48 || m==N96)
        return nxdn_call_tx_wants_voice(&t->n) && nxdn_call_tx_voice(&t->n,word) && drain(t);
    memcpy(t->words[t->count++],word,size);
    if (t->count<(m==DMR?3:5)) return true;
    t->count=0;
    if (m==DMR) return dslot(t,false,false);
    unsigned f=1+t->phase;
    t->phase=f%(ysf_tx_total_frames(&t->y)-2);
    return yframe(t,f);
}
bool dv_end(dv_tx *t)
{
    if (!t || !t->live) return false;
    dv_mode m=t->c.mode;
    bool ok=true;
    if (m==P1 || m==N48 || m==N96) {
        if (m==P1) p25_call_tx_end(&t->p,imbe_silence);
        else nxdn_call_tx_end(&t->n,p2_silence_vcw);
        ok=drain(t) && (m==P1?p25_call_tx_done(&t->p):nxdn_call_tx_done(&t->n));
    } else {
        // Finish A..F before the terminator so it cannot be mistaken for
        // another burst of voice. Pad only with valid AMBE+2 silence.
        while (ok && (t->count || (m==DMR && t->phase)))
            ok=m==VW?dv_push(t,imbe_silence,11):dv_push(t,p2_silence_vcw,9);
        if (m==DMR) ok=ok && dslot(t,true,true);
        else ok=ok && yframe(t,ysf_tx_total_frames(&t->y)-1);
    }
    if (m!=DMR) ok=ok && modulate(t,NULL,0,0,true);
    t->live=false;
    return ok;
}
