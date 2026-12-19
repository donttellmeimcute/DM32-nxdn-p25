// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
// The ICAP emulator has no RF output. The simulated frequency is a sentinel.
enum scenario { ALLOW, BLOCK, WRONG_MODE, BUSY, MISSING, PREARM, NO_ARM,
                REVOKE, DENY, SHORT, WRITE_ERR, STOP, RETUNE, NO_END,
                BAD_AUDIO, WRONG_FREQ, DELAY, TOO_LATE, DUPLICATE, NO_MODE };
static enum scenario trial;
static unsigned begin_n,end_n,accepted,open_n;
static int16_t sent[16000];
static int tx_open(const char *path,int flags)
{
    assert(flags==ICAP_O_READ);
    open_n++;
    if (!strcmp(path,"@TX")) return 3;
    if (!strcmp(path,"@RADIO")) return 4;
    if (!strcmp(path,"DVTX.CFG")) return 1;
    assert(!strcmp(path,"DVSEND.PCM") || !strcmp(path,"DVSEND.AMB"));
    input_n=0;
    return 2;
}
static int tx_read(int fd,void *out,uint32_t len)
{
    if (fd<=2) return read_cfg(fd,out,len);
    if (fd==4) return snprintf(out,len,"mode=7 data=1 fm=%d rx=0 dv=0 busy=%d",
                               trial!=WRONG_MODE,trial==BUSY);
    if (trial==MISSING) return ICAP_E_IO;
    return snprintf(out,len,"st=0 n=1 err=0 clk=1 owner=%d beacon=%d gate=%d%s",
            trial==REVOKE && begin_n,trial==PREARM || (waits && trial!=NO_ARM),
            trial==BLOCK?7:0,trial==DUPLICATE?" gate=0":"");
}
static int tx_mode(char *s,int n)
{
    if (trial==NO_MODE) return 0;
    return snprintf(s,n,"DVTX");
}
static int tx_stop(void)
{
    assert(++polls<5000);
    return (trial==STOP && accepted) || panel[7][0] || waits>400;
}
static int tx_state(struct icap_radio *v)
{
    *v=(struct icap_radio){.mode=7,.freq_hz=trial==WRONG_FREQ || (trial==RETUNE && accepted)?2:1};
    return 0;
}
static int tx_begin(void)
{
    assert(!begin_n && waits>0 && open_n==closes);
    begin_n++;
    if (trial==DENY) return ICAP_E_PERM;
    if (trial==TOO_LATE) return 150000;
    return trial==DELAY || trial==REVOKE?1500:0;
}
static void tx_end(void) { assert(begin_n==1 && !end_n); end_n++; }
static int tx_write(const int16_t *x,int n)
{
    assert(begin_n==1 && end_n==0 && n>0 && n<=160 && accepted+(unsigned)n<=16000);
    if (trial==WRITE_ERR) return ICAP_E_IO;
    if (trial==SHORT) return n-1;
    memcpy(sent+accepted,x,2*n);
    accepted+=n;
    if (trial==DELAY) assert(ticks>=500);
    ticks+=(unsigned)n/8;
    return n;
}
static void tx_test(const char *mode,enum scenario which)
{
    char s[200];
    snprintf(s,sizeof s,"mode=%s\ntx_hz=1\ncounts_per_khz=4000\n"
             "src=4321\ngroup=1234\nran=1\nnac=0x293\ncallsign=XE1POC\n",mode);
    trial=which;
    begin_n=end_n=accepted=open_n=0;
    svc.tx_end=trial==NO_END?NULL:tx_end;
    run("build/DVTX.APP",s);
    assert(open_n==closes);
}
static void ptt_trials(void)
{
    svc.f_open=tx_open; svc.f_read=tx_read; svc.mode=tx_mode;
    svc.radio_state=tx_state; svc.should_stop=tx_stop;
    svc.tx_begin=tx_begin; svc.tx_audio_write=tx_write;
    const char *modes[]={"DN","N48","N96","VW","P1"};
    for (int i=0;i<5;i++) {
        if (i<3) {
            FILE *input=fopen("build/input.amb","rb");
            input_size=60*9;
            assert(input && fread(inbuf,1,input_size,input)==input_size && !fclose(input));
        } else {
            input_size=sizeof inbuf;
            for (unsigned k=0;k<input_size;k++) inbuf[k]=(uint8_t)(k*29+11);
        }
        tx_test(modes[i],ALLOW);
        assert(begin_n==1 && end_n==1 && accepted && !strcmp(panel[6],"Audio queued / check RF"));
        char name[80];
        snprintf(name,sizeof name,"build/gated-%s.s16",modes[i]);
        FILE *file=fopen(name,"wb");
        assert(file && fwrite(sent,2,accepted,file)==accepted && !fclose(file));
    }
    input_size=60*9;
    FILE *input=fopen("build/input.amb","rb");
    assert(input && fread(inbuf,1,input_size,input)==input_size && !fclose(input));
    for (int i=BLOCK;i<=NO_MODE;i++) {
        if (i==BAD_AUDIO) input_size--;
        tx_test("N48",i);
        if (i==BAD_AUDIO) input_size++;
        if (i==DENY) assert(begin_n==1 && !end_n && !accepted);
        else if (i==DELAY) assert(begin_n==1 && end_n==1 && accepted==11600);
        else if (i==STOP || i==RETUNE) assert(begin_n==1 && end_n==1 && accepted==160);
        else if (i==SHORT || i==WRITE_ERR || i==TOO_LATE || i==REVOKE)
            assert(begin_n==1 && end_n==1 && !accepted);
        else assert(!begin_n && !end_n && !accepted);
    }
    for (int i=0;i<2;i++) {
        tx_test(i?"P2":"DMR",ALLOW);
        assert(!begin_n && !end_n && !accepted);
    }
    puts("ICAP PTT and abort tests passed (mock services, RF off)");
}
