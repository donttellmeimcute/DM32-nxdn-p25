// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
// One-shot ICAP request, conditional on the loader granting TX in FM-D.
// An ordinary USB-D beacon grant cannot carry this signal. No automatic TX.
enum { MAX_AUDIO=16000, ARM_MS=30000, MAX_WAIT_MS=120000 };
static int16_t audio[MAX_AUDIO];
static dv_tx mod;
static dv_imbe codec;

static bool capture(void *ctx,uint32_t pos,const int16_t *x,const uint16_t *env,unsigned n)
{
    (void)ctx;
    // ICAP has no envelope or timed burst output. Never drop that channel.
    if (env || pos>MAX_AUDIO || n>MAX_AUDIO-pos) return false;
    for (unsigned j=0;j<n;j++) {
        int32_t v=(int32_t)x[j]*(int32_t)counts_per_khz/4000;
        if (v>32767 || v< -32768) return false;
        audio[pos+j]=(int16_t)v;
    }
    return true;
}
static const char *prepare(const dv_config *c)
{
    bool full=c->mode==VW || c->mode==P1;
    if (c->mode==P2 || c->mode==DMR) return "TDMA needs timed PA control";
    if (!dv_begin(&mod,c,capture,NULL)) return "Check TX IDs / level";
    int f=icap_open(full?"DVSEND.PCM":"DVSEND.AMB",ICAP_O_READ);
    if (f<0) return full?"Need DVSEND.PCM":"Need DVSEND.AMB";
    if (full) dv_imbe_init(&codec);
    bool ok=true;
    unsigned blocks=0;
    while (ok && !icap_should_stop()) {
        int16_t pcm[160]={0};
        uint8_t w[11];
        int n=read_block(f,full?(uint8_t*)pcm:w,full?sizeof pcm:9);
        if (n==0) break;
        if (n<0 || (full?(n&1):(n!=9))) { ok=false; break; }
        if (full) dv_imbe_encode(&codec,pcm,w);
        ok=dv_push(&mod,w,full?11:9);
        blocks++;
        icap_yield();
    }
    if (icap_close(f)<0 || !ok || !blocks || icap_should_stop() || !dv_end(&mod))
        return "Check file, length or gain";
    metric(4,"Samples ready",mod.total);
    return NULL;
}

// @RADIO and @TX are read-only virtual files in the public SDK.
static bool status_read(const char *name,char *buf)
{
    int f=icap_open(name,ICAP_O_READ);
    if (f<0) return false;
    int n=icap_read(f,buf,255);
    if (icap_close(f)<0 || n<=0 || n>=255) return false;
    buf[n]=0;
    return true;
}
static int field(const char *s,const char *key)
{
    int found=-1;
    while (*s) {
        while (*s && *s<=' ') s++;
        const char *v=s,*k=key;
        while (*k && *v==*k) { v++; k++; }
        if (!*k && *v=='=') {
            v++;
            if (found!=-1 || *v<'0' || *v>'9') return -1;
            int n=0;
            while (*v>='0' && *v<='9') {
                if (n>1000000) return -1;
                n=10*n+(*v++-'0');
            }
            if (*v>' ') return -1;
            found=n;
        }
        while (*s>' ') s++;
    }
    return found;
}
static bool same_vfo(const struct icap_radio *start)
{
    struct icap_radio now={0};
    return icap_radio_state(&now)==0 && now.freq_hz==start->freq_hz && now.mode==start->mode;
}
static const char *check_gate(int *armed)
{
    char b[256];
    if (!status_read("@TX",b)) return "No @TX status";
    int g=field(b,"gate");
    *armed=field(b,"beacon");
    if (g>=0) metric(3,"ICAP TX gate",(unsigned)g);
    if (g==7) return "Loader rejects radio mode";
    if (g!=0 || field(b,"owner")!=0 || field(b,"st")!=0 || field(b,"clk")!=1 ||
        (*armed!=0 && *armed!=1)) return "TX blocked by loader";
    if (!status_read("@RADIO",b)) return "No @RADIO status";
    if (field(b,"fm")!=1 || field(b,"data")!=1 || field(b,"rx")!=0 || field(b,"dv")!=0)
        return "Need FM-D on MAIN";
    if (field(b,"busy")!=0) return "Channel busy or unknown";
    return NULL;
}
static const char *send_once(const struct icap_radio *start)
{
    int wait=icap_tx_begin();
    if (wait<0) return "PTT refused by loader";
    // From this point every path converges on tx_end, including STOP,
    // permission loss, a short write, and a channel or radio mode change.
    uint32_t began=icap_ticks();
    unsigned pos=0;
    const char *result="Request stopped";
    if (wait>MAX_WAIT_MS) goto release;
    while (wait>1000 && icap_ticks()-began<(unsigned)wait-1000u) {
        if (icap_should_stop() || !same_vfo(start)) goto release;
        char b[256];
        if (!status_read("@TX",b) || field(b,"owner")!=0 || field(b,"beacon")!=1) goto release;
        icap_sleep_ms(20);
    }
    while (pos<mod.total) {
        if (icap_should_stop() || !same_vfo(start) || icap_ticks()-began>(unsigned)wait+3000u)
            goto release;
        int n=(int)(mod.total-pos);
        if (n>160) n=160;
        if (icap_tx_write(audio+pos,n)!=n) {
            result="TX interrupted by loader";
            goto release;
        }
        pos+=(unsigned)n;
    }
    result="Audio queued / check RF";
release:
    icap_tx_end();
    metric(5,"Accepted samples",pos);
    return result;
}
static const char *run_tx(const dv_config *c)
{
    struct icap_radio start={0};
    char selected[8]={0};
    if (icap_radio_state(&start)!=0 || !start.freq_hz || start.is_tx) return "Radio busy or unknown";
    metric(2,"VFO Hz",start.freq_hz);
    if (c->mode==DMR || c->mode==P2) return "TDMA needs timed PA control";
    if (!icap_tx_available() || !ICAP_HAS(tx_audio_write) || !ICAP_HAS(tx_end) ||
        icap_audio_rate()!=8000) return "Missing ICAP TX services";
    int arm=0;
    const char *why=check_gate(&arm);
    if (why) return why;
    if (icap_mode(selected,sizeof selected)!=4 || !eq(selected,"DVTX"))
        return "Select DVTX in MODE";
    if (arm) return "Disarm and restart DVTX";
    if (!tx_hz || !counts_per_khz || start.freq_hz!=tx_hz) return "Check TX Hz and calibration";
    why=prepare(c);
    if (why) return why;
    why=check_gate(&arm);
    if (why) return why;
    if (arm) return "Disarm and restart DVTX";
    icap_set_line(6,"Hold DVTX once to request TX");
    uint32_t t=icap_ticks();
    while (!icap_should_stop() && icap_ticks()-t<ARM_MS) {
        icap_sleep_ms(100);
        why=check_gate(&arm);
        if (why) return why;
        struct icap_radio cur={0};
        if (icap_radio_state(&cur)!=0 || cur.freq_hz!=tx_hz || cur.is_tx || cur.mode!=start.mode)
            return "VFO changed or in use";
        if (arm && !icap_should_stop()) {
            icap_set_line(6,"One request / STOP to cancel");
            return send_once(&start);
        }
    }
    return "Request expired";
}
int app_main(const struct icap_svc *svc)
{
    icap_use(svc);
    if (!icap_is_ic705() || svc->abi_version!=ICAP_ABI_VERSION) return -1;
    icap_clear();
    icap_set_line(0,"XE1POC DVTX / single request");
    tx_hz=counts_per_khz=0;
    dv_config c={.mode=DV_COUNT};
    if (!config(&c,"DVTX.CFG")) { icap_set_line(1,"Check DVTX.CFG"); return stay(); }
    icap_set_line(1,names[c.mode]);
    const char *reason=run_tx(&c);
    icap_set_line(6,reason);
    icap_set_line(7,"Exit and disarm after test");
    return stay();
}
