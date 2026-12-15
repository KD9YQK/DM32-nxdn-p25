/* SPDX-License-Identifier: GPL-3.0-or-later */
/* BPSK31 receive prototype: 8 kHz PCM, 1000 Hz carrier, externally aligned
 * 256-sample symbols. Varicode mapping per ITU-R M.2034 / PSK31 spec.
 * No automatic timing/carrier acquisition. -1 means no character. */
#include <stdint.h>
#include <stdbool.h>
static const int8_t osc[8]={127,90,0,-90,-127,-90,0,90};
static const uint16_t vc[128]={
0x2ab,0x2db,0x2ed,0x377,0x2eb,0x35f,0x2ef,0x2fd,0x2ff,0xef,0x1d,0x36f,0x2dd,0x1f,0x375,0x3ab,
0x2f7,0x2f5,0x3ad,0x3af,0x35b,0x36b,0x36d,0x357,0x37b,0x37d,0x3b7,0x355,0x35d,0x3bb,0x2fb,0x37f,
0x1,0x1ff,0x15f,0x1f5,0x1db,0x2d5,0x2bb,0x17f,0xfb,0xf7,0x16f,0x1df,0x75,0x35,0x57,0x1af,
0xb7,0xbd,0xed,0xff,0x177,0x15b,0x16b,0x1ad,0x1ab,0x1b7,0xf5,0x1bd,0x1ed,0x55,0x1d7,0x2af,
0x2bd,0x7d,0xeb,0xad,0xb5,0x77,0xdb,0xfd,0x155,0x7f,0x1fd,0x17d,0xd7,0xbb,0xdd,0xab,
0xd5,0x1dd,0xaf,0x6f,0x6d,0x157,0x1b5,0x15d,0x175,0x17b,0x2ad,0x1f7,0x1ef,0x1fb,0x2bf,0x16d,
0x2df,0xb,0x5f,0x2f,0x2d,0x3,0x3d,0x5b,0x2b,0xd,0x1eb,0xbf,0x1b,0x3b,0xf,0x7,
0x3f,0x1bf,0x15,0x17,0x5,0x37,0x7b,0x6b,0xdf,0x5d,0x1d5,0x2b7,0x1bb,0x2b5,0x2d7,0x3b5};
typedef struct {int32_t i,q;int16_t pi,pq;uint16_t word;uint8_t n,len;bool prev,zero,synced,bad;} psk_t;
static int bit_feed(psk_t *s,bool bit)
{
    if(!bit && s->zero){
        int ch=-1;
        if(s->synced && !s->bad && s->len)
            for(unsigned c=0;c<128;++c)if(vc[c]==s->word){ch=(int)c;break;}
        s->word=0;s->len=0;s->synced=true;s->bad=false;return ch;
    }
    if(bit){
        if(s->zero && s->len){if(s->len<10){s->word<<=1;++s->len;}else s->bad=true;}
        if(s->len<10){s->word=(uint16_t)((s->word<<1)|1u);++s->len;}else s->bad=true;
    }
    s->zero=!bit;return -1;
}
int psk31_feed(psk_t *s,int16_t pcm)
{
    unsigned n=s->n;
    if(n>=64 && n<192){int32_t x=pcm/256;s->i+=x*osc[n&7];s->q+=x*osc[(n+6)&7];}
    if(++s->n) return -1; /* uint8_t wraps after 256 samples */
    int16_t i=(int16_t)(s->i/128),q=(int16_t)(s->q/128);s->i=s->q=0;
    int32_t mag=(int32_t)i*i+(int32_t)q*q;
    if(mag<10000){s->prev=s->synced=s->zero=s->bad=false;s->word=s->len=0;return -1;}
    int32_t dot=(int32_t)i*s->pi+(int32_t)q*s->pq;
    int32_t cross=(int32_t)q*s->pi-(int32_t)i*s->pq;
    bool prev=s->prev;s->pi=i;s->pq=q;s->prev=true;
    if(!prev)return -1;
    if((dot<0?-dot:dot)<(cross<0?-cross:cross)){s->synced=s->zero=s->bad=false;s->word=s->len=0;return -1;}
    return bit_feed(s,dot>0);
}
#ifdef PSK_SELFTEST
#include <assert.h>
#include <math.h>
#include <stdio.h>
static uint32_t rng;static double phase;static int sign;static unsigned seen;static int expect;
static void symbol(psk_t *s,bool bit,double hz,int amp,int noise)
{
    if(!bit)sign=-sign;
    for(unsigned i=0;i<256;++i){
        phase+=6.283185307179586*hz/8000.;if(phase>6.283185307179586)phase-=6.283185307179586;
        rng=rng*1664525u+1013904223u;
        int16_t x=(int16_t)(lround(sign*amp*sin(phase)*sin(3.141592653589793*(i+.5)/256))+((int)(rng>>16)-32768)*noise/32768);
        int c=psk31_feed(s,x);if(c>=0){assert(c==expect);++seen;}
    }
}
int main(void)
{
    unsigned cases=0;
    for(unsigned c=0;c<128;++c){assert(vc[c]&1);for(unsigned d=0;d<c;++d)assert(vc[c]!=vc[d]);}
    assert(vc[' ']==1 && vc['e']==3 && vc['t']==5 && vc['o']==7 && vc['A']==125);
    for(int off=-3;off<=3;off+=3)for(unsigned shift=0;shift<3;++shift){
        psk_t s={0};s.n=(uint8_t)(shift*24);rng=1;phase=.7;sign=1;seen=0;expect=-1;
        for(unsigned z=0;z<8;++z)symbol(&s,false,1000+off,14000,1200);
        for(unsigned c=0;c<128;++c){expect=(int)c;unsigned mask=512;while(!(vc[c]&mask))mask>>=1;
            for(;mask;mask>>=1)symbol(&s,(vc[c]&mask)!=0,1000+off,14000,1200);
            symbol(&s,false,1000+off,14000,1200);symbol(&s,false,1000+off,14000,1200);++cases;}
        assert(seen==128);
    }
    psk_t s={0};for(unsigned n=0;n<8000;++n)assert(psk31_feed(&s,0)==-1);
    printf("BPSK31: %u character cases passed; state %zu bytes\n",cases,sizeof s);return 0;
}
#endif
