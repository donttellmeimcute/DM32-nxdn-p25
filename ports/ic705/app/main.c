// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
#include "icap.h"
#include "bench.h"
#include <string.h>

static const char *const names[]={"DN","VW","DMR","N48","N96","P1","P2"};
static void metric(int row,const char *label,uint32_t value)
{
    char line[32],digits[10];
    unsigned n=0,i=0;
    while (*label && n<19) line[n++]=*label++;
    line[n++]=' ';
    do { digits[i++]=(char)('0'+value%10); value/=10; } while (value);
    while (i) line[n++]=digits[--i];
    line[n]=0;
    icap_set_line(row,line);
}
static int stay(void)
{
    while (!icap_should_stop()) icap_sleep_ms(100);
    return 0;
}
#ifdef RAM_BENCH
static bool poll(void) { icap_yield(); return icap_should_stop()!=0; }
int app_main(const struct icap_svc *svc)
{
    icap_use(svc);
    if (!icap_is_ic705() || svc->abi_version!=ICAP_ABI_VERSION) return -1;
    icap_clear();
    icap_set_line(0,"XE1POC - RAM TEST / RF OFF");
    bool ok=true;
    for (int i=0;i<P2;i++) {
        if (poll()) return 0;
        unsigned words=bench_loop((dv_mode)i,poll);
        if (words!=(i<=VW?40u:i==DMR?54u:36u)) ok=false;
        metric(i+1,names[i],words);
    }
    unsigned a=bench_p2(0,poll);
    if (poll()) return 0;
    unsigned b=bench_p2(1,poll);
    metric(7,"P2 TX bursts",a+b);
    icap_set_line(0,ok && a==9 && b==9?"RAM PASS / RF OFF":"RAM FAIL / RF OFF");
    return stay();
}
#else

static bool eq(const char *s,const char *t)
{
    while (*s && *s==*t) { s++; t++; }
    return *s==*t;
}
#ifdef RADIO_TX
static uint32_t tx_hz,counts_per_khz;
#endif
static bool setting(dv_config *c,char *line)
{
    char *v=line;
    if (!*line || *line=='#') return true;
    while (*v && *v!='=') v++;
    if (!*v) return false;
    *v++=0;
    if (eq(line,"mode")) {
        for (int i=0;i<DV_COUNT;i++) if (eq(v,names[i])) { c->mode=(dv_mode)i; return true; }
        return false;
    }
    if (eq(line,"callsign")) {
        unsigned i=0;
        while (v[i]) {
            if (i>=10 || v[i]<33 || v[i]>126) return false;
            c->callsign[i]=v[i]; i++;
        }
        c->callsign[i]=0;
        return i!=0;
    }
    unsigned base=10,val=0;
    if (*v=='0' && v[1]=='x') { base=16; v+=2; }
    if (!*v) return false;
    for (;*v;v++) {
        unsigned digit;
        if (*v>='0' && *v<='9') digit=*v-'0';
        else if (*v>='a' && *v<='f') digit=*v-'a'+10;
        else if (*v>='A' && *v<='F') digit=*v-'A'+10;
        else return false;
        if (digit>=base || val>(UINT32_MAX-digit)/base) return false;
        val=val*base+digit;
    }
#ifdef RADIO_TX
    if (eq(line,"tx_hz")) { tx_hz=val; return true; }
    if (eq(line,"counts_per_khz") && val<=32767) { counts_per_khz=val; return true; }
#endif
#define SET(field,max) if (eq(line,#field) && val<=max) { c->field=val; return true; }
    SET(nac,4095) SET(wacn,1048575) SET(sysid,4095) SET(group,16777215)
    SET(src,16777214) SET(slot,1) SET(cc,15) SET(ran,63) SET(dgid,127) SET(narrow,1)
#undef SET
    return false;
}
static bool config(dv_config *c,const char *name)
{
    char buf[512];
    int fd=icap_open(name,ICAP_O_READ);
    if (fd<0) return false;
    int n=0;
    while ((unsigned)n<sizeof buf) {
        int m=icap_read(fd,buf+n,sizeof buf-n);
        if (m<0 || (unsigned)m>sizeof buf-n) { icap_close(fd); return false; }
        if (!m) break;
        n+=m;
    }
    if (icap_close(fd)<0 || !n || (unsigned)n>=sizeof buf) return false;
    int start=0;
    for (int i=0;i<=n;i++) {
        if (i<n && !buf[i]) return false;
        if (i<n && buf[i]!='\r' && buf[i]!='\n') continue;
        buf[i]=0;
        if (!setting(c,buf+start)) return false;
        start=i+1;
    }
    return c->mode<DV_COUNT;
}
#if defined(FILE_TX) || defined(RADIO_TX)
static int read_block(int fd,uint8_t *dst,unsigned need)
{
    unsigned n=0;
    while (n<need) {
        int k=icap_read(fd,dst+n,need-n);
        if (k<0 || (unsigned)k>need-n) return -1;
        if (!k) break;
        n+=k;
    }
    return (int)n;
}
#endif
#ifdef RADIO_TX
#include "ptt.inc"
#elif defined(FILE_TX)
#include "render.inc"
#else
static dv_rx monitor;
static void display(void)
{
    dv_rx *r=&monitor;
    metric(2,"Voice blocks",r->words);
    metric(3,"Events",r->frames);
    metric(4,"Audio gaps",r->gaps);
    if (r->c.mode==DN || r->c.mode==VW) {
        char id[11];
        unsigned i=0;
        for (;i<10 && r->call[i];i++)
            id[i]=(r->call[i]>=32 && r->call[i]<=126)?r->call[i]:'?';
        id[i]=0;
        icap_set_line(5,i?id:"Waiting for callsign");
        metric(6,"DG-ID",r->code);
    } else {
        metric(5,"Last source",r->src);
        metric(6,"Last group/dest",r->group);
    }
    if (r->c.mode==P2) metric(7,"P2 syncs",r->p2.acquisitions);
    else metric(7,"Rejected",r->rejected);
}
int app_main(const struct icap_svc *svc)
{
    icap_use(svc);
    if (!icap_is_ic705() || svc->abi_version!=ICAP_ABI_VERSION) return -1;
    dv_config c={.mode=DV_COUNT,.nac=P25_NAC_ANY};
    struct icap_radio state={0};
    uint32_t ts=0,last=icap_ticks()-250;
    bool initialized=false;
    int16_t x[96];
    icap_clear();
    icap_set_line(0,"XE1POC MONITOR / RF TX OFF");
    if (icap_audio_rate()!=8000 || !ICAP_HAS(audio_read)) {
        icap_set_line(1,"8 kHz input unavailable"); return stay();
    }
    if (!config(&c,"DV705.CFG") || !dv_listen(&monitor,&c,0,NULL,NULL)) {
        icap_set_line(1,"Check DV705.CFG"); return stay();
    }
    icap_set_line(1,names[c.mode]);
    while (!icap_should_stop()) {
        uint32_t now=icap_ticks();
        if (now-last>=250) {
            struct icap_radio current={0};
            if (icap_radio_state(&current)>=0) {
                if (initialized && (state.freq_hz!=current.freq_hz || state.mode!=current.mode || state.is_tx!=current.is_tx))
                    dv_gap(&monitor);
                initialized=true; state=current;
            }
            display(); last=now;
        }
        int n=icap_audio_read(x,96);
        if (n==ICAP_E_OVERRUN) { dv_gap(&monitor); icap_yield(); continue; }
        if (n<0 || n>96) { icap_set_line(1,"Audio input failed"); return stay(); }
        if (!n) { icap_sleep_ms(2); continue; }
        if (!state.is_tx) dv_samples(&monitor,x,n,ts);
        ts+=(uint32_t)n*125u;
        icap_yield();
    }
    return 0;
}
#endif
#endif
