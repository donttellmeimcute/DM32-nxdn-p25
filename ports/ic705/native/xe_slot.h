// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
/* DCR_PLAY: one 24-bit word per frame, two identical stereo slots.
 * The packet carries the target 48 kHz frame of the modulated IF. Never
 * use the arrival time to start a burst. Shared with g21k (32-bit int). */
#ifndef XE_SLOT_H
#define XE_SLOT_H
#define XE_SAMPLES 240
#define XE_PERIOD 1440
#define XE_FIR 48
#define XE_WORDS 242
#define XE_START 0x31
#define XE_SEAL 0x32
#define XE_CANCEL 0x33
static int xe_fold(int sum, int value, int tag)
{
    return (((sum << 5) | (sum >> 11)) ^ (value & 65535) ^ (tag * 257)) & 65535;
}
#ifdef XE_SLOT_RECEIVER
/* A full burst is committed only after its trailer. Cancellation, a
 * missed clock or a bad packet mutes this over until the next PTT. */
struct xe_fifo {
    int bank[3][XE_SAMPLES];
    int at[3], rd, wr, queued, filling, count, sum;
    int at_prev, valid, fault, prev_tick, running, phase, sample;
};
static void xe_clear(struct xe_fifo *q, int fault)
{
    q->rd=q->wr=q->queued=q->filling=q->count=q->valid=q->running=0;
    q->fault=fault;
}
static int xe_pop(struct xe_fifo *q, int tick, int w)
{
    int tag=(w>>8)&255, value=(w>>16)&65535;
    int age, dt, out=0;
    if (q->fault) return 0;
    if (q->running && ((tick-q->prev_tick)&65535)!=1) goto bad;
    q->running=1;
    q->prev_tick=tick;
    if (q->filling) {
        if (q->count<XE_SAMPLES) {
            if (tag<192) goto bad;
            q->bank[q->wr][q->count++]=w;
            q->sum=xe_fold(q->sum,value,tag);
        } else {
            if (tag!=XE_SEAL || value!=q->sum) goto bad;
            q->filling=0;
            q->at_prev=q->at[q->wr];
            q->valid=1;
            if (++q->wr==3) q->wr=0;
            q->queued++;
        }
    } else if (tag==XE_START) {
        if (q->queued==3) goto bad;
        value=(value-XE_FIR)&65535;
        dt=(value-tick)&65535;
        if (dt<XE_WORDS || dt>4096) goto bad;
        if (q->valid) {
            dt=(value-q->at_prev)&65535;
            if (dt<XE_PERIOD || dt>=32768) goto bad;
        }
        q->at[q->wr]=value;
        q->count=0;
        q->sum=xe_fold(0x705,value,XE_START);
        q->filling=1;
    } else if (tag==XE_CANCEL) goto bad;
    if (q->queued) {
        age=(tick-q->at[q->rd])&65535;
        if (age<XE_PERIOD) {
            if (!age) q->phase=q->sample=0;
            if (q->phase==0) out=q->bank[q->rd][q->sample++];
            if (++q->phase==6) q->phase=0;
            if (age==XE_PERIOD-1) {
                q->queued--;
                if (++q->rd==3) q->rd=0;
            }
        } else if (age<32768) goto bad;
    }
    return out;
bad:
    xe_clear(q,1);
    return 0;
}
#endif
#ifdef XE_SLOT_SENDER
/* The low byte of each 32-bit word never leaves the ARM. */
static void xe_pack(uint16_t when,const int16_t *dev,const uint8_t *amp,
                    int16_t *out,uint8_t *tags)
{
    int sum=xe_fold(0x705,((int)when-XE_FIR)&65535,XE_START);
    out[0]=(int16_t)when;
    tags[0]=XE_START;
    for (int k=0;k<XE_SAMPLES;k++) {
        out[k+1]=dev[k];
        tags[k+1]=(uint8_t)(192|(amp[k]&63));
        sum=xe_fold(sum,dev[k],tags[k+1]);
    }
    out[XE_WORDS-1]=(int16_t)sum;
    tags[XE_WORDS-1]=XE_SEAL;
}
#endif
#endif
