/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Experimental SSTV VIS header detector, 8000 Hz signed PCM. Receive only.
 * 5 ms tone decisions; 30 ms symbols. Returns -1 or a parity-checked VIS code.
 * Does not yet decode image pixels. Reset the state on audio discontinuity. */
#include <stdint.h>
#include <stdbool.h>
enum { VIS_N=40 };
enum { T_NONE, T_1100, T_1200, T_1300, T_1900 };
enum { V_LEADER, V_BREAK, V_SECOND, V_START, V_DATA };
typedef struct {
    int32_t a[4], b[4];
    uint32_t energy;
    uint8_t n, state, ticks, bits, code, parity;
} vis_t;
static const int16_t coeff[4]={21281,19261,17121,2571};
static int vis_decision(vis_t *s, unsigned tone)
{
    switch(s->state) {
    case V_LEADER:
        if(tone==T_1900) { if(s->ticks<65) ++s->ticks; }
        else if(s->ticks>=35 && (tone==T_1200 || tone==T_NONE)) { s->state=V_BREAK; s->ticks=1; s->bits=(tone==T_1200); }
        else s->ticks=0;
        break;
    case V_BREAK:
        if(tone==T_1900 && s->bits) { s->state=V_SECOND; s->ticks=1; }
        else if(tone==T_1200 && s->ticks<5) { s->bits=1; ++s->ticks; }
        else if(++s->ticks>5) { s->state=V_LEADER; s->ticks=0; }
        break;
    case V_SECOND:
        if(tone==T_1900) { if(s->ticks<65) ++s->ticks; }
        else if((tone==T_1200 || tone==T_NONE) && s->ticks>=35) {
            s->state=V_START; s->ticks=1; s->code=s->bits=s->parity=0;
        } else { s->state=V_LEADER; s->ticks=0; }
        break;
    case V_START:
        ++s->ticks;
        if(s->ticks==3 && tone!=T_1200) { s->state=V_LEADER; s->ticks=0; }
        else if(s->ticks==6) { s->state=V_DATA; s->ticks=0; }
        break;
    case V_DATA:
        ++s->ticks;
        if(s->ticks==3) {
            if(s->bits==8) {
                int result=(tone==T_1200 && !s->parity)?s->code:-1;
                s->state=V_LEADER; s->ticks=0; return result;
            }
            if(tone!=T_1100 && tone!=T_1300) { s->state=V_LEADER; s->ticks=0; break; }
            unsigned bit=tone==T_1100;
            if(s->bits<7) s->code|=(uint8_t)(bit<<s->bits);
            s->parity^=(uint8_t)bit;
        }
        if(s->ticks==6) { s->ticks=0; ++s->bits; }
        break;
    default: s->state=V_LEADER; s->ticks=0; break;
    }
    return -1;
}
int sstv_vis_feed(vis_t *s, int16_t pcm)
{
    /* Use /8 instead of /64 so real DM32 tap levels (~150..600 peak) retain
     * smooth Goertzel selectivity across 1100/1200/1300/1900 Hz. */
    int32_t x=pcm/8;
    s->energy+=(uint32_t)(x*x);
    for(unsigned k=0;k<4;++k) {
        int32_t v=x+((int64_t)coeff[k]*s->a[k])/16384-s->b[k];
        s->b[k]=s->a[k]; s->a[k]=v;
    }
    if(++s->n<VIS_N) return -1;
    int64_t best=0, second=0; unsigned tone=T_NONE;
    for(unsigned k=0;k<4;++k) {
        int64_t a=s->a[k], b=s->b[k];
        int64_t p=a*a+b*b-(a*b*coeff[k])/16384;
        if(p>best) { second=best; best=p; tone=T_1100+k; }
        else if(p>second) second=p;
        s->a[k]=s->b[k]=0;
    }
    if(s->energy<VIS_N*4u || best<(int64_t)s->energy*VIS_N/5 || best*4<second*5) tone=T_NONE;
    s->energy=0; s->n=0;
    return vis_decision(s,tone);
}
#ifdef VIS_SELFTEST
#include <assert.h>
#include <math.h>
#include <stdio.h>
static unsigned found; static int expected; static double phase; static unsigned rng=1;
static void send(vis_t *s, unsigned hz, unsigned samples, int amp, int noise)
{
    for(unsigned i=0;i<samples;++i) {
        phase+=6.283185307179586*hz/8000;
        if(phase>=6.283185307179586) phase-=6.283185307179586;
        rng=rng*1664525u+1013904223u;
        int16_t x=(int16_t)(lround(amp*sin(phase))+((int)(rng>>16)-32768)*noise/32768);
        int r=sstv_vis_feed(s,x);
        if(r>=0) {assert(r==expected); ++found;}
    }
}
static void packet(unsigned code,unsigned offset,int amp,int noise,bool bad_parity,bool bad_stop)
{
    vis_t s={0}; found=0; expected=(int)code; phase=.34;
    send(&s,0,offset,0,noise);
    send(&s,1900,2400,amp,noise); send(&s,1200,80,amp,noise);
    send(&s,1900,2400,amp,noise); send(&s,1200,240,amp,noise);
    unsigned parity=bad_parity;
    for(unsigned i=0;i<7;++i) {unsigned bit=(code>>i)&1; parity^=bit;send(&s,bit?1100:1300,240,amp,noise);}
    send(&s,parity?1100:1300,240,amp,noise); send(&s,bad_stop?1900:1200,240,amp,noise);
    send(&s,1500,320,amp,noise);
    if(found!=(unsigned)(!bad_parity&&!bad_stop)) {fprintf(stderr,"failed code %u offset %u amp %d noise %d parity %d stop %d found %u\n",code,offset,amp,noise,bad_parity,bad_stop,found);assert(0);}
}
int main(void)
{
    for(unsigned c=0;c<128;++c) packet(c,0,12000,0,false,false);
    for(unsigned c=0;c<128;++c) for(unsigned o=0;o<40;++o) packet(c,o,10000,700,false,false);
    /* Verify real DM32 HR_C7000 tap levels (~150..600 peak). */
    packet(8,0,150,20,false,false);
    packet(44,0,450,40,false,false);
    packet(60,0,450,40,false,false);
    packet(56,0,250,25,false,false);
    packet(8,0,12000,0,true,false); packet(44,0,12000,0,false,true);
    vis_t s={0}; found=0; send(&s,1900,16000,9000,0); send(&s,0,8000,0,500); assert(!found);
    printf("VIS self-test: 128 codes, 40 sample alignments, parity and stop rejection; state %zu bytes\n",sizeof s);
    return 0;
}
#endif
