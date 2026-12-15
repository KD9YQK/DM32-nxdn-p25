/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Minimal runtime for the experimental signal-tools link check only.
 * Not a replacement for the firmware's libgcc or libc. No target execution
 * verified. Compile separately with -ffreestanding -fno-builtin. */
#include <stdint.h>
#include <stddef.h>

uint64_t __muldi3(uint64_t a, uint64_t b)
{
    uint32_t al=(uint32_t)a, bl=(uint32_t)b;
    uint32_t a0=al&65535u,a1=al>>16,b0=bl&65535u,b1=bl>>16;
    uint32_t t=a0*b0, low=t&65535u;
    t=a1*b0+(t>>16);
    uint32_t mid=t&65535u, high=t>>16;
    t=a0*b1+mid;
    high+=a1*b1+(t>>16)+(uint32_t)(a>>32)*bl+al*(uint32_t)(b>>32);
    return ((uint64_t)high<<32)|((uint32_t)(t<<16)|low);
}

uint64_t __udivdi3(uint64_t n,uint64_t d)
{
    /* Defined diagnostic sentinel on zero; no caller may rely on it. */
    if(!d)return UINT64_MAX;
    uint64_t q=0,r=0;
    for(unsigned i=0;i<64;++i){
        unsigned carry=(unsigned)(r>>63);
        r=(r<<1)|(n>>63);n<<=1;q<<=1;
        if(carry||r>=d){r-=d;q|=1;}
    }
    return q;
}

void *memcpy(void *d,const void *s,size_t n)
{
    unsigned char *p=d;const unsigned char *q=s;
    while(n--)*p++=*q++;
    return d;
}
void *memset(void *d,int c,size_t n)
{
    unsigned char *p=d;
    while(n--)*p++=(unsigned char)c;
    return d;
}

#ifdef CK_SMOKE_SELFTEST
#include <assert.h>
#include <stdio.h>
static uint64_t rng=UINT64_C(0x123456789abcdef0);
static uint64_t next(void){rng^=rng<<13;rng^=rng>>7;rng^=rng<<17;return rng;}
int main(void)
{
    const uint64_t edge[]={0,1,2,65535,65536,UINT32_MAX,UINT64_C(0x100000000),UINT64_C(0x8000000000000000),UINT64_MAX};
    unsigned cases=0;
    for(unsigned i=0;i<sizeof edge/sizeof *edge;++i)for(unsigned j=0;j<sizeof edge/sizeof *edge;++j){
        uint64_t a=edge[i],b=edge[j];assert(__muldi3(a,b)==a*b);assert(__udivdi3(a,b)==(b?a/b:UINT64_MAX));++cases;
    }
    for(unsigned i=0;i<100000;++i){uint64_t a=next(),b=next()>>(i%64);assert(__muldi3(a,b)==a*b);assert(__udivdi3(a,b)==(b?a/b:UINT64_MAX));++cases;}
    unsigned char a[256],b[256];
    for(unsigned i=0;i<256;++i)a[i]=(unsigned char)i;
    assert(memset(b,0x1ab,sizeof b)==b);for(unsigned i=0;i<256;++i)assert(b[i]==0xab);
    assert(memcpy(b+1,a+2,253)==b+1);for(unsigned i=1;i<254;++i)assert(b[i]==a[i+1]);assert(b[0]==0xab&&b[254]==0xab);
    printf("CK803S smoke runtime: %u arithmetic pairs and memory tests passed\n",cases);return 0;
}
#endif
