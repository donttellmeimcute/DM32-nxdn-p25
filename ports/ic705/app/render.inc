// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
// Offline baseband renderer. No service for transmission or tuning is used.
static dv_tx tx;
static dv_imbe imbe;
static uint16_t pending[512];
static unsigned used;
static int output;
static bool flush_file(void)
{
    unsigned bytes=2*used;
    used=0;
    return !bytes || icap_write(output,pending,bytes)==(int)bytes;
}
static bool file_samples(void *unused,uint32_t pos,const int16_t *x,const uint16_t *env,unsigned n)
{
    (void)unused; (void)pos;
    for (unsigned i=0;i<n;i++) {
        pending[used++]=(uint16_t)x[i];
        pending[used++]=env?env[i]:65535;
        if (used==512 && (!flush_file() || icap_should_stop())) return false;
    }
    return true;
}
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
#include "p2_file.inc"
int app_main(const struct icap_svc *svc)
{
    icap_use(svc);
    if (!icap_is_ic705() || svc->abi_version!=ICAP_ABI_VERSION) return -1;
    icap_clear();
    icap_set_line(0,"XE1POC TX FILE / RF OFF");
    dv_config c={.mode=DV_COUNT};
    if (!config(&c,"DVFILE.CFG")) {
        icap_set_line(1,"Check DVFILE.CFG"); return stay();
    }
    bool full=c.mode==P1 || c.mode==VW;
    int exists=icap_open("DVOUT.BB",ICAP_O_READ);
    if (exists>=0) { icap_close(exists); icap_set_line(1,"DVOUT.BB already exists"); return stay(); }
    if (exists!=ICAP_E_IO) { icap_set_line(1,"Check card access"); return stay(); }
    int input=icap_open(full?"DVIN.PCM":"DVIN.AMB",ICAP_O_READ);
    if (input<0) { icap_set_line(1,full?"Need DVIN.PCM":"Need DVIN.AMB"); return stay(); }
    output=icap_open("DVOUT.BB",ICAP_O_WRITE);
    if (output<0) { icap_close(input); icap_set_line(1,"Cannot create DVOUT.BB"); return stay(); }
    icap_set_line(1,names[c.mode]);
    used=0;
    unsigned count=0;
    dv_imbe_init(&imbe);
    tx.total=0;
    bool ok=c.mode==P2?p2_file(&c,input,&count):dv_begin(&tx,&c,file_samples,NULL);
    while (ok && c.mode!=P2) {
        int16_t pcm[160]={0};
        uint8_t word[11];
        if (icap_should_stop()) { ok=false; break; }
        int got=read_block(input,full?(uint8_t *)pcm:word,full?sizeof pcm:9);
        if (got==0) break;
        if (got<0 || (full?(got&1):(got!=9)) || count>=30000u) { ok=false; break; }
        if (full) dv_imbe_encode(&imbe,pcm,word);
        ok=dv_push(&tx,word,full?11:9);
        if (++count%25==0) metric(2,"Input blocks",count);
        icap_yield();
    }
    ok=ok && count && (c.mode==P2 || dv_end(&tx)) && flush_file();
    if (icap_close(input)<0) ok=false;
    if (icap_close(output)<0) ok=false;
    metric(2,"Input blocks",count);
    metric(3,"BB samples",tx.total);
    icap_set_line(4,ok?"DVOUT.BB ready":"Incomplete - discard file");
    return stay();
}
