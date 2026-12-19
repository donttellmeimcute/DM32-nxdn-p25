// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
#include <stdint.h>
#include <string.h>
void *memset(void *d,int b,size_t n)
{
    unsigned char *a=d;
    while(n--) *a++=(unsigned char)b;
    return d;
}
void *memcpy(void *d,const void *s,size_t n)
{
    unsigned char *a=d;
    const unsigned char *b=s;
    while(n--) *a++=*b++;
    return d;
}
void *memmove(void *d,const void *s,size_t n)
{
    unsigned char *a=d;
    const unsigned char *b=s;
    if ((uintptr_t)a<(uintptr_t)b) return memcpy(d,s,n);
    while (n) { --n; a[n]=b[n]; }
    return d;
}
int memcmp(const void *a,const void *b,size_t n)
{
    const unsigned char *x=a,*y=b;
    while (n--) { int z=*x++-*y++; if (z) return z; }
    return 0;
}
