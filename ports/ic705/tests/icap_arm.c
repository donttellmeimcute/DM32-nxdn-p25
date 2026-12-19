// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
// QEMU-only ICAP test harness for the two applications built by this checkout.
#include "icap.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "p2_selftest_wave.inc"

static char panel[8][40];
static unsigned pos, polls, ticks, waits, closes;
static const char *cfg;
static int open_cfg(const char *name,int flags)
{
    assert(!strcmp(name,"DV705.CFG") && flags==ICAP_O_READ);
    return 1;
}
static int read_cfg(int fd,void *p,uint32_t size)
{
    assert(fd==1);
    unsigned n=strlen(cfg);
    if (n>size) n=size;
    if (n>7) n=7;
    memcpy(p,cfg,n); cfg+=n;
    return n;
}
static int close_cfg(int fd) { assert(fd==1); closes++; return 0; }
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
    .tick_ms=millis,.f_open=open_cfg,.f_read=read_cfg,.f_close=close_cfg,
    .radio_state=state,.audio_rate=rate,.audio_read=audio
};
// No TX or network callbacks. The CI stage checks the CRC before this step.
static void run(const char *path,const char *settings)
{
    struct icap_header h;
    FILE *file=fopen(path,"rb");
    assert(file && fread(&h,sizeof h,1,file)==1);
    assert(h.magic==ICAP_MAGIC && h.hdr_size==sizeof h && h.abi_version==3);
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
    cfg=settings;
    waits=polls=ticks=pos=closes=0;
    __builtin___clear_cache((char *)image,(char *)image+h.load_size);
    assert(h.entry_off<h.load_size);
    icap_entry_t entry=(icap_entry_t)(image+h.entry_off);
    assert(entry(&svc)==0);
    assert(closes==(settings?1u:0u));
    for (int i=0;i<8;i++) printf("%s / ",panel[i]);
    puts("STOP ok");
    assert(munmap(image,len)==0);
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
    puts("ICAP ARM test passed");
}
