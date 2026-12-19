// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
#include "dv.h"
#include "air/air_syms.h"
#include "dmr/fec/dmrFec.h"
#include <string.h>

// ETSI TS 102 361-1 mobile-station burst sync. Only MS simplex is generated.
#define DATA_SYNC UINT64_C(0xd5d7f77fd757)
#define VOICE_SYNC UINT64_C(0x7f7d5dd57dfd)
const air_profile_t dv_dmr_profile = {
    .sym_rate=4800, .levels=4, .shape=AIR_SHAPE_RRC, .shape_param=20,
    .dev_outer_hz=1944, .timing=AIR_TIMING_TDMA, .slot_syms=144,
    .sync_every_syms=1728, .nsyncs=2,
    .sync={{.id=0,.nsyms=24,.max_errs=2,.frame_at=-54,.syms={0xd5,0xd7,0xf7,0x7f,0xd7,0x57}},
           {.id=1,.nsyms=24,.max_errs=2,.frame_at=-54,.syms={0x7f,0x7d,0x5d,0xd5,0x7d,0xfd}}}
};
static void middle(uint8_t *frame, uint64_t bits)
{
    for (unsigned i=0; i<24; i++) air_sym_put(frame,54+i,(uint8_t)(bits>>(46-2*i)));
}
void dv_dmr_build(uint8_t frame[33], const uint8_t lc[9], uint8_t cc, bool end)
{
    uint8_t full[12];
    memset(frame,0,33);
    dmr_lc_encode_full(lc,end ? DMR_RS_MASK_TERMINATOR : DMR_RS_MASK_VOICE_HEADER,full);
    dmrFecBptcEncode(full,frame);
    dmrFecSlotTypeEncode(cc,end ? 2 : 1,frame);
    middle(frame,DATA_SYNC);
}
bool dv_dmr_data(const uint8_t frame[33], uint8_t *cc, uint8_t *kind, uint8_t lc[9])
{
    uint8_t full[12];
    if (!dmrFecSlotTypeDecode(frame,cc,kind) || (*kind!=1 && *kind!=2) ||
        dmrFecBptcDecode(frame,full)<0) return false;
    return dmr_lc_decode_full(full,*kind==2 ? DMR_RS_MASK_TERMINATOR : DMR_RS_MASK_VOICE_HEADER,lc)>=0
           && dmr_lc_is_voice(lc);
}
void dv_dmr_voice(uint8_t frame[33], const uint8_t words[5][11], uint8_t cc,
                  uint8_t seq, const uint8_t fragments[4][4])
{
    memset(frame,0,33);
    for (unsigned i=0;i<108;i++) air_sym_put(frame,i+(i>=54?24:0),air_sym_get(words[i/36],i%36));
    uint64_t m=VOICE_SYNC;
    if (seq) {
        uint16_t emb=dmrFecEmbEncode(cc,false,dmr_emb_lcss(seq));
        m=((uint64_t)(emb>>8)<<40)|(emb&255u);
        if (seq<=4) for (unsigned i=0;i<4;i++) m|=(uint64_t)fragments[seq-1][i]<<(32-8*i);
    }
    middle(frame,m);
}
// The first 54 symbols precede the midpoint sync, farther back than the
// regular demodulator's delay line. Retry a failed LC using the sync timing
// and level over the saved discriminator samples. Both parity checks still apply.
static bool reacquire(dv_dmr *d,uint32_t back,uint8_t *cc,uint8_t *kind,uint8_t *lc)
{
    if (back>25000u) return false;
    int center=(int)((back*12u+62u)/125u);
    for (int shift=-18;shift<=18;shift+=2) {
        int last=center+shift;
        if (last<12 || last+131*20+12>12*(int)d->filled) continue;
        int level[132],sum[2]={0},num[2]={0};
        for (int i=0;i<132;i++) {
            unsigned t=last+(131-i)*20;
            unsigned a=d->write-t/12, rem=t%12;
            level[i]=((12-(int)rem)*d->audio[a&511]+(int)rem*d->audio[(a-1)&511])/12;
            if (i>=54 && i<78) {
                unsigned sign=(DATA_SYNC>>(47-2*(i-54)))&1;
                sum[sign]+=level[i]; num[sign]++;
            }
        }
        if (!num[0] || !num[1]) return false;
        int hi=sum[0]/num[0],lo=sum[1]/num[1],mid=(hi+lo)/2,threshold=(hi-lo)/3;
        if (threshold<1) continue;
        uint8_t trial[33]={0};
        unsigned errors=0;
        for (int i=0;i<132;i++) {
            int x=level[i]-mid;
            uint8_t v=(x<0?2:0)|((x>threshold || x< -threshold)?1:0);
            if (i>=54 && i<78 && v!=((DATA_SYNC>>(46-2*(i-54)))&3)) errors++;
            air_sym_put(trial,i,v);
        }
        if (errors<=2 && dv_dmr_data(trial,cc,kind,lc)) return true;
    }
    return false;
}
static void burst(dv_rx *r,uint32_t last_us)
{
    dv_dmr *d=&r->d;
    uint8_t b[33]={0}, lc[9], cc, kind;
    for (unsigned i=0;i<132;i++) air_sym_put(b,i,d->history[(d->pos+i)%132]);
    if (!d->voice) {
        dmr_lc_t call;
        r->clear=false;
        if ((!dv_dmr_data(b,&cc,&kind,lc) &&
             !reacquire(d,r->next_us-last_us,&cc,&kind,lc)) || cc!=r->c.cc) { r->rejected++; return; }
        dmr_lc_unpack(lc,&call);
        r->frames++; r->code=cc; r->src=call.src; r->group=call.dst;
        r->clear=kind==1 && !call.pf && !(call.svc & DMR_SVC_PRIVACY) &&
                 (!r->c.group || r->group==r->c.group);
        return;
    }
    if (!r->clear) return;
    if (d->seq) {
        uint16_t emb=0;
        for (unsigned i=0;i<8;i++) emb=(emb<<2)|air_sym_get(b,54+i+(i>=4?16:0));
        uint8_t lcss; bool pi;
        if (dmrFecEmbDecode(emb,&cc,&pi,&lcss)<0 || cc!=r->c.cc || pi ||
            lcss!=dmr_emb_lcss(d->seq)) { r->rejected++; r->clear=false; return; }
    }
    r->frames++;
    for (unsigned j=0;j<3;j++) {
        uint8_t w[9]={0};
        for (unsigned k=0;k<36;k++) {
            unsigned i=j*36+k;
            air_sym_put(w,k,air_sym_get(b,i+(i>=54?24:0)));
        }
        r->words++;
        if (r->voice) r->voice(r->ctx,w,9,0);
    }
    if (++d->seq<6) { d->armed=true; d->wait=288; }
}
void dv_dmr_feed(dv_rx *r, const air_chunk_t *c)
{
    dv_dmr *d=&r->d;
    if (c->flags&AIR_CHUNK_GAP) { d->valid=d->wait=0; d->sync=0; d->armed=false; r->clear=false; }
    for (unsigned i=0;i<c->nsyms;i++) {
        uint8_t v=air_sym_get(c->hard,i);
        d->history[d->pos]=v; d->pos=(d->pos+1)%132;
        if (d->valid<132) d->valid++;
        d->sync=((d->sync<<2)|v)&UINT64_C(0xffffffffffff);
        if (r->clear && ++d->age>300) r->clear=false;
        if (d->armed && --d->wait==0) {
            d->armed=false; d->age=0;
            if (d->valid==132) burst(r,c->t_us+(i*1000000u+2400u)/4800u);
        }
        if (d->sync==DATA_SYNC || d->sync==VOICE_SYNC) {
            d->seq=0; d->voice=d->sync==VOICE_SYNC;
            d->armed=true; d->wait=54;
        }
    }
}
