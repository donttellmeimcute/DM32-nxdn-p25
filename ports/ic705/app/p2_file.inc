// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
// Offline DVFILE only. The first sample starts at physical slot zero.
// The clock, channel assignment and site acknowledgements are simulated.
typedef struct {
    int fd;
    unsigned count;
    bool eof, error;
} p2_input;
static bool file_voice(uint8_t *word,void *ctx)
{
    p2_input *in=ctx;
    if (in->eof || in->error) return false;
    int n=read_block(in->fd,word,P2_VCW_BYTES);
    if (!n) { in->eof=true; return false; }
    if (n!=P2_VCW_BYTES || in->count>=30000u) { in->error=true; return false; }
    in->count++;
    return true;
}
static bool p2_file(const dv_config *c,int fd,unsigned *blocks)
{
    static p25_follow_t follow;
    static p2_uplink_session session;
    static p2_uplink_pcm slot;
    static p25_follow_cfg_t cfg;
    if (!c->wacn || !c->sysid || !c->group || c->group>65535 || !c->src || c->slot>1)
        return false;
    memset(&session,0,sizeof session);
    memset(&follow,0,sizeof follow);
    cfg=(p25_follow_cfg_t){.sysid=c->sysid,.wacn=c->wacn,.nac=c->nac,
        .tdma_tx=true,.flags=P25_FOLLOW_TX,.unit_id=c->src,.talk_group=c->group};
    follow.cfg=&cfg;
    // 1 and 2 are sentinel values. This path has no tuning or PTT service.
    follow.view=(p25_follow_view_t){.state=P25_FOLLOW_VOICE,.req=P25_REQ_TALK,.voice_tdma=true,
        .voice_slot=c->slot,.src=c->src,.tg=c->group,.voice_hz=1,.talk_hz=2,
        .wacn=c->wacn,.sysid=c->sysid,.nac=c->nac};
    follow.acc.ptt=true;
    p2_input in={.fd=fd};
    dmr_voice_source_t mic={.next=file_voice,.ctx=&in};
    p2_slot_clock clock={0};
    p2_slot_clock_isch(&clock,p2_slot_header(0,false),0);
    p2_slot_clock_isch(&clock,p2_slot_header(1,false),P2_SLOT_US);
    if (!dv_p2_begin(&session,&follow,&clock,P2_SLOT_US,1,&mic)) return false;
    tx.total=0;
    memset(&slot,0,sizeof slot);
    // Include unassigned slots and preserve the true 30 ms spacing.
    for (unsigned i=0;i<22000;i++) {
        if (icap_should_stop()) break;
        if (i>=2) {
            uint32_t now=(i-1u)*P2_SLOT_US, start=0;
            if (i>2) p2_slot_clock_isch(&clock,p2_slot_header((i-1u)%P2_CLOCK_SLOTS,false),now);
            if (session.call.tx.state==P2_TX_VOICE) {
                if (!p2_session_talker(&session,c->src)) break;
                if (in.eof && session.microphone) p2_session_release(&session);
            }
            p2_session_result status=dv_p2_poll(&session,&clock,now,&start,&slot);
            *blocks=in.count;
            if (in.error || (in.eof && !in.count) || status==P2_SESSION_ABORT) break;
            if (status==P2_SESSION_END)
                return in.eof && in.count && session.call.tx.voice_frames==in.count;
            if (status==P2_SESSION_BURST && start!=i*P2_SLOT_US) break;
        }
        if (!file_samples(NULL,tx.total,slot.deviation,slot.envelope,P2_UPLINK_SLOT_SAMPLES)) break;
        tx.total+=P2_UPLINK_SLOT_SAMPLES;
        if (i%20u==0) metric(2,"Input blocks",in.count);
        icap_yield();
    }
    p2_session_abort(&session);
    return false;
}
