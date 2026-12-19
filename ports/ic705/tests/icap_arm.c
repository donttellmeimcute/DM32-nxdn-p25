// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
// QEMU-only ICAP test harness for the applications built by this checkout.
#include "icap.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef NATIVE_TEST
int bench_main(const struct icap_svc *);
int file_main(const struct icap_svc *);
int ptt_main(const struct icap_svc *);
int monitor_main(const struct icap_svc *);
#else
#include <sys/mman.h>
#endif
#include "p2_selftest_wave.inc"

static char panel[8][40];
static unsigned pos, polls, ticks, waits, closes;
static const char *cfg;
static uint8_t inbuf[36*320];
static uint8_t outbuf[256000];
static unsigned input_size=sizeof inbuf;
static unsigned input_n,output_n;
#include <stdbool.h>
static bool replay,occupied;
static int open_cfg(const char *name,int flags)
{
    if (!strcmp(name,"DVOUT.BB")) {
        if (flags==ICAP_O_READ) return occupied?4:ICAP_E_IO;
        assert(flags==ICAP_O_WRITE && !occupied);
        output_n=0;
        return 3;
    }
    assert(flags==ICAP_O_READ);
    if (!strcmp(name,"DVIN.PCM") || !strcmp(name,"DVIN.AMB")) { input_n=0; return 2; }
    assert(!strcmp(name,"DV705.CFG") || !strcmp(name,"DVFILE.CFG"));
    return 1;
}
static int read_cfg(int fd,void *p,uint32_t size)
{
    if (fd==2) {
        unsigned n=input_size-input_n;
        if (n>size) n=size;
        memcpy(p,inbuf+input_n,n);
        input_n+=n;
        return n;
    }
    assert(fd==1);
    unsigned n=strlen(cfg);
    if (n>size) n=size;
    if (n>7) n=7;
    memcpy(p,cfg,n); cfg+=n;
    return n;
}
static int close_cfg(int fd) { assert(fd>=1 && fd<=4); closes++; return 0; }
static int write_out(int fd,const void *p,uint32_t n)
{
    assert(fd==3 && output_n+n<=sizeof outbuf);
    memcpy(outbuf+output_n,p,n); output_n+=n;
    return n;
}
static void line(int i,const char *s)
{
    assert(i>=0 && i<8 && strlen(s)<sizeof panel[i]);
    strcpy(panel[i],s);
}
static void clear(void) { memset(panel,0,sizeof panel); }
static int state(struct icap_radio *s) { *s=(struct icap_radio){.mode=7,.freq_hz=1}; return 0; }
static void pause_ms(uint32_t ms) { ticks+=ms; waits++; }
static void yield_now(void) { ticks++; }
static int stop(void) { assert(++polls<5000); return waits>=2; }
static uint32_t millis(void) { return ticks; }
static int rate(void) { return 8000; }
static int audio(int16_t *out,int n)
{
    if (!pos && ticks==0) { ticks++; return ICAP_E_OVERRUN; }
    if (replay) {
        if (pos>=output_n/4+320) { ticks+=300; return 0; }
        for (int j=0;j<n;j++,pos++) {
            out[j]=0;
            if (pos>=160 && pos-160<output_n/4) memcpy(out+j,outbuf+4*(pos-160),2);
        }
        ticks+=n/8;
        return n;
    }
    if (pos==sizeof p2_fixture) { ticks+=300; return 0; }
    if (n>36) n=36;
    if ((unsigned)n>sizeof p2_fixture-pos) n=sizeof p2_fixture-pos;
    for (int i=0;i<n;i++) out[i]=(int16_t)p2_fixture[pos++]*256;
    ticks+=(unsigned)n/8;
    return n;
}
static struct icap_svc svc={
    .abi_version=3,.radio_id=ICAP_RADIO_IC705,.size=sizeof svc,
    .set_line=line,.clear=clear,.should_stop=stop,.sleep_ms=pause_ms,.yield=yield_now,
    .tick_ms=millis,.f_open=open_cfg,.f_read=read_cfg,.f_close=close_cfg,.f_write=write_out,
    .radio_state=state,.audio_rate=rate,.audio_read=audio
};
// The additional TX callbacks used below only capture audio into RAM.
static void run(const char *path,const char *settings)
{
#ifdef NATIVE_TEST
    icap_entry_t entry=strstr(path,"DVTX")?ptt_main:strstr(path,"BENCH")?bench_main:strstr(path,"FILE")?file_main:monitor_main;
#else
    struct icap_header h;
    FILE *file=fopen(path,"rb");
    assert(file && fread(&h,sizeof h,1,file)==1);
    assert(h.magic==ICAP_MAGIC && h.abi_version==3 && !h.flags);
    if (strstr(path,"DVTX")) {
        struct icap_header_ext ext;
        assert(h.hdr_size==96 && fread(&ext,sizeof ext,1,file)==1);
        assert(!strcmp(ext.mode[0].name,"DVTX") && ext.mode[0].radio_mode==ICAP_RMODE_KEEP);
    } else assert(h.hdr_size==sizeof h);
    size_t len=h.load_size+h.bss_size;
    uint8_t *image=mmap(NULL,len,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_ANONYMOUS|MAP_PRIVATE,-1,0);
    assert(image!=MAP_FAILED && fread(image,1,h.load_size,file)==h.load_size);
    for (unsigned i=0;i<h.reloc_count;i++) {
        uint32_t off;
        assert(fread(&off,4,1,file)==1 && !(off&3) && off+4<=h.load_size);
        uint32_t *p=(uint32_t *)(image+off);
        assert(*p<=len);
        *p+=(uintptr_t)image;
    }
    assert(fgetc(file)==EOF);
    fclose(file);
    __builtin___clear_cache((char *)image,(char *)image+h.load_size);
    assert(h.entry_off<h.load_size);
    icap_entry_t entry=(icap_entry_t)(image+h.entry_off);
#endif
    cfg=settings;
    waits=polls=ticks=pos=closes=0;
    assert(entry(&svc)==0);
    if (!strstr(path,"DVTX")) assert(closes==(!settings?0u:strstr(path,"DVFILE")?(occupied?2u:3u):1u));
    for (int i=0;i<8;i++) printf("%s / ",panel[i]);
    puts("STOP ok");
#ifndef NATIVE_TEST
    assert(munmap(image,len)==0);
#endif
}
#include "ptt_mock.inc"
static void file_trials(void)
{
    static const char *const modes[]={"DMR","N48","N96","P2","P2"};
    static const unsigned lengths[]={1,12,18,60,73,180};
    for (unsigned m=0;m<5;m++) {
        char settings[160];
        unsigned slot=m==4;
        snprintf(settings,sizeof settings,"mode=%s\nsrc=4321\ngroup=1234\ncc=1\nran=1\n"
                 "slot=%u\nwacn=0xBEE00\nsysid=0x3A5\nnac=0x293\n",modes[m],slot);
        for (unsigned k=0;k<sizeof lengths/sizeof lengths[0];k++) {
            unsigned words=lengths[k];
            input_size=words*9;
            FILE *in=fopen("build/input.amb","rb");
            assert(in && !fseek(in,words==60?0:60*9,SEEK_SET));
            assert(fread(inbuf,1,input_size,in)==input_size && !fclose(in));
            run("build/DVFILE.APP",settings);
            assert(!strcmp(panel[4],"DVOUT.BB ready") && output_n && output_n%4==0);
            if (m>=3) assert(output_n%960==0);
            if (!m) assert(output_n==1920u*(4+6*((words+6+17)/18)));
            char path[80];
            snprintf(path,sizeof path,"build/%s-%u-%u.bb",modes[m],slot,words);
            FILE *f=fopen(path,"wb");
            assert(f && fwrite(outbuf,1,output_n,f)==output_n && !fclose(f));
        }
        input_size=10;
        run("build/DVFILE.APP",settings);
        assert(!strcmp(panel[4],"Incomplete - discard file"));
    }
}
int main(void)
{
    setbuf(stdout,NULL);
    run("build/DVBENCH.APP",NULL);
    assert(!strcmp(panel[0],"RAM PASS / RF OFF"));
    run("build/DV705.APP","mode=P2\r\nslot=0\nwacn=0xBEE00\nsysid=0x3A5\nnac=0x293\ngroup=1234\n");
    assert(!strcmp(panel[2],"Voice blocks 80") && !strcmp(panel[6],"Last group/dest 1234"));
    run("build/DV705.APP","mode=P2\nslot=2");
    assert(!strcmp(panel[1],"Check DV705.CFG"));
    for (unsigned i=0;i<sizeof inbuf;i+=2) {
        int16_t sample=(int)((i*317u)%11000u)-5500;
        memcpy(inbuf+i,&sample,2);
    }
    for (int test=0;test<2;test++) {
        const char *settings=test?"mode=VW\ncallsign=XE1POC\n":"mode=P1\nsrc=4321\ngroup=1234\nnac=0x293\n";
        run("build/DVFILE.APP",settings);
        assert(!strcmp(panel[4],"DVOUT.BB ready") && output_n && output_n%4==0);
        occupied=true;
        run("build/DVFILE.APP",settings);
        assert(!strcmp(panel[1],"DVOUT.BB already exists"));
        occupied=false;
        replay=true;
        run("build/DV705.APP",settings);
        assert(!strcmp(panel[2],test?"Voice blocks 40":"Voice blocks 36"));
        replay=false;
    }
    file_trials();
    ptt_trials();
#ifdef NATIVE_TEST
    puts("ICAP service test passed");
#else
    puts("ICAP ARM test passed");
#endif
}
