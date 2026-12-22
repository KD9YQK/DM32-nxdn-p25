/* SPDX-License-Identifier: GPL-3.0-or-later */
/* BPSK31 receive decoder: 8 kHz PCM, nominal 1000 Hz carrier, 31.25 baud
 * (256 samples/symbol). Includes automatic 8-phase symbol-timing recovery
 * and decision-directed carrier AFC (+/- 15 Hz around 1000 Hz).
 * Varicode mapping per ITU-R M.2034 / PSK31 spec. -1 means no character. */
#include <stdint.h>
#include <stdbool.h>
static const int8_t osc[16]={127,117,90,49,0,-49,-90,-117,-127,-117,-90,-49,0,49,90,117};
static const uint16_t vc[128]={
0x2ab,0x2db,0x2ed,0x377,0x2eb,0x35f,0x2ef,0x2fd,0x2ff,0xef,0x1d,0x36f,0x2dd,0x1f,0x375,0x3ab,
0x2f7,0x2f5,0x3ad,0x3af,0x35b,0x36b,0x36d,0x357,0x37b,0x37d,0x3b7,0x355,0x35d,0x3bb,0x2fb,0x37f,
0x1,0x1ff,0x15f,0x1f5,0x1db,0x2d5,0x2bb,0x17f,0xfb,0xf7,0x16f,0x1df,0x75,0x35,0x57,0x1af,
0xb7,0xbd,0xed,0xff,0x177,0x15b,0x16b,0x1ad,0x1ab,0x1b7,0xf5,0x1bd,0x1ed,0x55,0x1d7,0x2af,
0x2bd,0x7d,0xeb,0xad,0xb5,0x77,0xdb,0xfd,0x155,0x7f,0x1fd,0x17d,0xd7,0xbb,0xdd,0xab,
0xd5,0x1dd,0xaf,0x6f,0x6d,0x157,0x1b5,0x15d,0x175,0x17b,0x2ad,0x1f7,0x1ef,0x1fb,0x2bf,0x16d,
0x2df,0xb,0x5f,0x2f,0x2d,0x3,0x3d,0x5b,0x2b,0xd,0x1eb,0xbf,0x1b,0x3b,0xf,0x7,
0x3f,0x1bf,0x15,0x17,0x5,0x37,0x7b,0x6b,0xdf,0x5d,0x1d5,0x2b7,0x1bb,0x2b5,0x2d7,0x3b5};
/* 8-slot sub-symbol timing & AFC state (~100 bytes, zero heap/float). */
typedef struct {
    int32_t sub_i, sub_q;
    int32_t win_i[8], win_q[8];
    uint32_t slot_e[8];
    int16_t pi, pq;
    uint16_t base_inc, nco_phase, nco_inc, word;
    uint8_t sub_samples, samp, slot, best_slot, len, lock_cnt;
    bool prev, zero, synced, bad;
} psk_t;
/* Presets: 0=BPSK31 1000Hz, 1=BPSK31 1500Hz, 2=BPSK63 1000Hz,
 *          3=BPSK63 1500Hz, 4=BPSK125 1500Hz */
void psk_set_preset(psk_t *s, uint8_t preset)
{
    *s=(psk_t){0};
    switch(preset){
    case 1: s->base_inc=12288u; s->sub_samples=32u; break; /* BPSK31 1500 Hz */
    case 2: s->base_inc=8192u;  s->sub_samples=16u; break; /* BPSK63 1000 Hz */
    case 3: s->base_inc=12288u; s->sub_samples=16u; break; /* BPSK63 1500 Hz */
    case 4: s->base_inc=12288u; s->sub_samples=8u;  break; /* BPSK125 1500 Hz */
    default: s->base_inc=8192u; s->sub_samples=32u; break; /* BPSK31 1000 Hz */
    }
    s->nco_inc=s->base_inc;
}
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
    uint16_t base=s->base_inc?s->base_inc:8192u;
    uint8_t sub_n=s->sub_samples?s->sub_samples:32u;
    if(!s->nco_inc) s->nco_inc=base;
    unsigned idx=(s->nco_phase>>12)&15u;
    /* Use /16 instead of /256 so real DM32 tap levels (~150..600 peak) retain
     * full phase precision in the 16-point quadrature NCO mixer. */
    int32_t x=pcm/16;
    s->sub_i+=x*osc[idx];
    s->sub_q+=x*osc[(idx+12u)&15u];
    s->nco_phase=(uint16_t)(s->nco_phase+s->nco_inc);
    /* 8 sub-slots per symbol (32 for BPSK31, 16 for BPSK63, 8 for BPSK125). */
    if((++s->samp)<sub_n) return -1;
    s->samp=0;
    unsigned slot=s->slot;
    int32_t div=(int32_t)sub_n*8;
    s->win_i[slot]=s->sub_i/div;
    s->win_q[slot]=s->sub_q/div;
    s->sub_i=s->sub_q=0;
    /* Weighted 4-slot matched window centered on the candidate symbol peak. */
    int32_t si=s->win_i[(slot+5u)&7u]+s->win_i[(slot+6u)&7u]
              +s->win_i[(slot+7u)&7u]+s->win_i[slot];
    int32_t sq=s->win_q[(slot+5u)&7u]+s->win_q[(slot+6u)&7u]
              +s->win_q[(slot+7u)&7u]+s->win_q[slot];
    int16_t i=(int16_t)(si/4), q=(int16_t)(sq/4);
    uint32_t mag=(uint32_t)((int32_t)i*i+(int32_t)q*q);
    /* Smooth energy per timing slot to find peak symbol center automatically. */
    s->slot_e[slot]=(s->slot_e[slot]*7u+mag)/8u;
    s->slot=(uint8_t)((slot+1u)&7u);
    if(slot==7u){
        unsigned best=0;
        for(unsigned k=1;k<8u;++k) if(s->slot_e[k]>s->slot_e[best]) best=k;
        if(!s->len && best!=s->best_slot && s->slot_e[best]>(s->synced?(s->slot_e[s->best_slot]+s->slot_e[s->best_slot]/2u):(s->slot_e[s->best_slot]+s->slot_e[s->best_slot]/4u))){
            s->best_slot=(uint8_t)best;
            s->prev=false;
        }
    }
    if(slot!=s->best_slot) return -1;
    if(mag<144u){
        s->prev=s->synced=s->zero=s->bad=false;s->word=s->len=0;
        s->lock_cnt=0;
        return -1;
    }
    /* Data-independent intra-symbol AFC using sub-slots 64 samples apart
     * inside the symbol peak. Zero 180-deg bit flip inside a symbol, so frequency
     * error is unambiguous even at +/-15 Hz offset on arbitrary data or preamble. */
    {
        int64_t i0=s->win_i[(slot+5u)&7u], q0=s->win_q[(slot+5u)&7u];
        int64_t i1=s->win_i[(slot+7u)&7u], q1=s->win_q[(slot+7u)&7u];
        int64_t dc=q1*i0-i1*q0;
        int64_t dd=i1*i0+q1*q0;
        if(dd>0){
            int64_t step=dc/(dd/16+1);
            int64_t lim=12;
            if(step>lim) step=lim;
            else if(step<-lim) step=-lim;
            int32_t next=(int32_t)s->nco_inc-(int32_t)step;
            if(next>=(int32_t)base-128 && next<=(int32_t)base+128) s->nco_inc=(uint16_t)next; /* +/-15 Hz */
        }
    }
    int32_t dot=(int32_t)i*s->pi+(int32_t)q*s->pq;
    int32_t cross=(int32_t)q*s->pi-(int32_t)i*s->pq;
    bool prev=s->prev;s->pi=i;s->pq=q;s->prev=true;
    if(!prev) return -1;
    int32_t ad=dot<0?-dot:dot, ac=cross<0?-cross:cross;
    if(ad<=ac){
        s->synced=s->zero=s->bad=false;s->word=s->len=0;
        return -1;
    }
    return bit_feed(s,dot>0);
}
#ifdef PSK_SELFTEST
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
static uint32_t rng;static double phase;static int sign;static unsigned seen;static int expect;
static void symbol(psk_t *s,bool bit,double hz,int amp,int noise)
{
    if(!bit)sign=-sign;
    for(unsigned i=0;i<256;++i){
        phase+=6.283185307179586*hz/8000.;if(phase>6.283185307179586)phase-=6.283185307179586;
        rng=rng*1664525u+1013904223u;
        int16_t x=(int16_t)(lround(sign*amp*sin(phase)*sin(3.141592653589793*(i+.5)/256))+((int)(rng>>16)-32768)*noise/32768);
        int c=psk31_feed(s,x);if(c>=0){if(expect>=0){assert(c==expect);++seen;}}
    }
}
int main(void)
{
    unsigned cases=0;
    for(unsigned c=0;c<128;++c){assert(vc[c]&1);for(unsigned d=0;d<c;++d)assert(vc[c]!=vc[d]);}
    assert(vc[' ']==1 && vc['e']==3 && vc['t']==5 && vc['o']==7 && vc['A']==125);
    /* Test arbitrary unaligned starting offsets AND carrier frequency offsets. */
    static const unsigned shifts[]={0,17,48,93,128,175,211,240};
    for(int off=-8;off<=8;off+=4) for(unsigned si=0;si<8;++si){
        psk_t s={0};rng=1;phase=.7;sign=1;seen=0;expect=-1;
        /* Leading unaligned silence/samples to simulate random entry timing. */
        for(unsigned pad=0;pad<shifts[si];++pad) (void)psk31_feed(&s,0);
        /* Idle reversal preamble (0000...) allows automatic timing + AFC lock. */
        for(unsigned z=0;z<40;++z) symbol(&s,false,1000+off,14000,900);
        for(unsigned c=0;c<128;++c){
            expect=(int)c;
            unsigned mask=512;while(!(vc[c]&mask))mask>>=1;
            for(;mask;mask>>=1)symbol(&s,(vc[c]&mask)!=0,1000+off,14000,900);
            symbol(&s,false,1000+off,14000,900);symbol(&s,false,1000+off,14000,900);
            ++cases;
        }
        /* Flush trailing symbol window delay for the last character. */
        symbol(&s,false,1000+off,14000,900);
        if(seen!=128){fprintf(stderr,"off %d shift %u decoded %u/128 best %u inc %u\n",off,shifts[si],seen,s.best_slot,s.nco_inc);return 1;}
    }
    psk_t s={0};for(unsigned n=0;n<8000;++n)assert(psk31_feed(&s,0)==-1);
    printf("BPSK31: %u auto-timed/AFC character cases passed; state %zu bytes\n",cases,sizeof s);return 0;
}
#endif
