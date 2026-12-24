/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Experimental PCM16, 8 kHz, 20 ms DTMF receive detector. */
#include <stdint.h>
#include <stddef.h>
enum { DTMF_N = 160, DTMF_BINS = 8 };
static const int16_t coef[8] = {27980,26956,25701,24219,19073,16325,13085,9315};
static const char digits[] = "123A456B789C*0#D";
typedef struct { int32_t s1[8], s2[8]; uint32_t energy; uint16_t n; char candidate, held; uint8_t stable, quiet; } dtmf_rx_t;
static uint64_t power(int32_t a, int32_t b, int16_t c)
{
    int64_t p=(int64_t)a*a+(int64_t)b*b-((int64_t)c*a*b)/16384;
    return p>0?(uint64_t)p:0;
}
/* Two consecutive valid blocks to report a digit, two quiet blocks to rearm. */
char dtmf_feed(dtmf_rx_t *s, int16_t pcm)
{
    int32_t x=pcm/32;
    s->energy+=(uint32_t)(x*x);
    for(unsigned k=0;k<8;++k) {
        int32_t v=x+(int32_t)((int64_t)coef[k]*s->s1[k]/16384)-s->s2[k];
        s->s2[k]=s->s1[k]; s->s1[k]=v;
    }
    if(++s->n<DTMF_N) return 0;
    uint64_t best[2]={0,0}, second[2]={0,0}; unsigned idx[2]={0,0};
    for(unsigned k=0;k<8;++k) {
        unsigned g=k/4; uint64_t p=power(s->s1[k],s->s2[k],coef[k]);
        if(p>best[g]) { second[g]=best[g]; best[g]=p; idx[g]=k%4; }
        else if(p>second[g]) second[g]=p;
        s->s1[k]=s->s2[k]=0;
    }
    char d=0;
    if(s->energy>=DTMF_N*16u && best[0]>0 && best[1]>0 &&
        best[0]>=4*second[0] && best[1]>=4*second[1] &&
        best[0]<=4*best[1] && best[1]<=4*best[0] &&
        best[0]+best[1]>=(uint64_t)s->energy*DTMF_N*32/100)
        d=digits[idx[0]*4+idx[1]];
    s->energy=0; s->n=0;
    if(!d) {
        s->candidate=0; s->stable=0;
        if(s->quiet<2) ++s->quiet;
        if(s->quiet>=2) s->held=0;
        return 0;
    }
    s->quiet=0;
    if(d!=s->candidate) { s->candidate=d; s->stable=1; }
    else if(s->stable<2) ++s->stable;
    if(s->stable==2 && !s->held) { s->held=d; return d; }
    return 0;
}
#ifdef DTMF_SELFTEST
#include <assert.h>
#include <math.h>
#include <stdio.h>
static const unsigned freq[]={697,770,852,941,1209,1336,1477,1633};
static unsigned run(dtmf_rx_t *s,unsigned a,unsigned b,int amp1,int amp2,unsigned n,char expected)
{
    unsigned count=0;
    for(unsigned i=0;i<n;++i) {
        int16_t x=(int16_t)lround(amp1*sin(6.283185307179586*a*i/8000)+amp2*sin(6.283185307179586*b*i/8000));
        char d=dtmf_feed(s,x); if(d){assert(d==expected);++count;}
    }
    return count;
}
int main(void)
{
    dtmf_rx_t s={0};
    for(unsigned a=0;a<4;++a) for(unsigned b=0;b<4;++b) {
        assert(run(&s,freq[a],freq[b+4],9000,9000,800,digits[a*4+b])==1);
        assert(run(&s,0,0,0,0,320,0)==0);
        assert(run(&s,freq[a],freq[b+4],9000,5000,800,digits[a*4+b])==1);
        assert(run(&s,0,0,0,0,320,0)==0);
    }
    assert(run(&s,697,1209,9000,0,800,0)==0);
    assert(run(&s,1000,1800,9000,9000,800,0)==0);
    assert(run(&s,697,1209,9000,9000,160,0)==0);
    assert(run(&s,0,0,0,0,320,0)==0);
    uint32_t rng=1; for(unsigned i=0;i<8000;++i) {rng=rng*1664525u+1013904223u; assert(!dtmf_feed(&s,(int16_t)(rng>>16)));}
    printf("DTMF tests passed; state %zu B\n",sizeof s);
    return 0;
}
#endif
