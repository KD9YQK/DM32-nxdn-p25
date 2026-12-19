/* SPDX-License-Identifier: GPL-3.0-or-later */
/* 45.45 baud ITA2 RTTY decoder, 8 kHz PCM, 2125/2295 Hz, 170 Hz shift.
 * Adaptive noise-floor tracking and smoothed LLR tone decisions.
 * No RF ownership. Reset on stream discontinuity; one character per return. */
#include <stdint.h>
#include <stdbool.h>
#define RT_N 80u
#define RT_HOP 20u
#define RT_BIT 44u /* 176 samples = 8.8 hops; timer units are 1/5 hop */
typedef struct {
    int16_t pcm[RT_N];
    int32_t c_mark, c_space;
    uint8_t head, count, hop, phase, left, bit, word, quiet, bit_units;
    uint64_t noise;
    int64_t llr;
    bool mark, armed, figures, reverse;
} rt_t;
/* Presets: 0=45.45 2125/2295 170Hz, 1=45.45 1275/1445 170Hz,
 *          2=45.45 2295/2125 REV,   3=50 2125/2295 170Hz,
 *          4=100 2125/2295 170Hz */
void rt_set_preset(rt_t *s, uint8_t preset)
{
    *s=(rt_t){0};
    switch(preset){
    case 1: s->c_mark=17655; s->c_space=13831; s->bit_units=44; break; /* 1275/1445 */
    case 2: s->c_mark=-3212; s->c_space=-7524; s->bit_units=44; s->reverse=true; break;
    case 3: s->c_mark=-3212; s->c_space=-7524; s->bit_units=40; break; /* 50 baud */
    case 4: s->c_mark=-3212; s->c_space=-7524; s->bit_units=20; break; /* 100 baud */
    default: s->c_mark=-3212; s->c_space=-7524; s->bit_units=44; break; /* 45.45 2125/2295 */
    }
}
static const char letters[32] = {0,'E','\n','A',' ','S','I','U','\r','D','R','J','N','F','C','K','T','Z','L','W','H','Y','P','Q','O','B','G',0,'M','X','V',0};
static const char figures[32] = {0,'3','\n','-',' ','\a','8','7','\r','$','4','\'',',','!',':','(','5','"',')','2','#','6','0','1','9','?','&',0,'.','/',';',0};
static uint64_t rt_power(const rt_t *s, int32_t c)
{
    int64_t a=0,b=0;
    for(unsigned i=0;i<RT_N;++i) {
        int64_t v=s->pcm[(s->head+i)%RT_N]+(c*a)/16384-b;
        b=a;a=v;
    }
    int64_t p=a*a+b*b-((c*a)/16384)*b;
    return p>0?(uint64_t)p:0;
}
/* -1: no decision, 0: space, 1: mark. Uses adaptive noise-floor tracking. */
static int rt_tone(rt_t *s)
{
    int32_t cm=s->c_mark?s->c_mark:-3212;
    int32_t cs=s->c_space?s->c_space:-7524;
    uint64_t m=rt_power(s,cm), p=rt_power(s,cs);
    uint64_t total=m+p;
    uint64_t hi=m>p?m:p;
    uint64_t lo=m>p?p:m;
    /* Track minimum energy as a fast-attack, slow-decay noise estimate. */
    if(!s->noise || lo < s->noise)
        s->noise = s->noise ? (s->noise*3u + lo)/4u : lo;
    else
        s->noise += (lo - s->noise + 63u)/64u;
    uint64_t gate = 512u + s->noise*2u;
    if(total < gate || (hi - lo) < total/6u) {
        s->llr /= 2;
        return -1;
    }
    int64_t diff = (int64_t)(m>>4) - (int64_t)(p>>4);
    if(s->reverse) diff = -diff;
    s->llr = (s->llr + diff) / 2;
    return s->llr > 0 ? 1 : 0;
}
/* Returns a character or zero. Tolerates mild noise and weak audio levels. */
char rt_feed(rt_t *s,int16_t pcm)
{
    /* Use /16 instead of /256 so real DM32 tap levels (~150..600 peak) retain
     * smooth Goertzel selectivity across 2125 Hz / 2295 Hz. */
    s->pcm[s->head]=(int16_t)(pcm/16);
    s->head=(uint8_t)((s->head+1u)%RT_N);
    if(s->count<RT_N) ++s->count;
    if(++s->hop<RT_HOP) return 0;
    s->hop=0;
    if(s->count<RT_N) return 0;
    int tone=rt_tone(s);
    uint8_t bu=s->bit_units?s->bit_units:RT_BIT;
    if(!s->phase) {
        if(tone==1) {s->armed=true;s->mark=true;s->quiet=0;}
        else if(tone==0 && s->armed && s->mark) {
            s->phase=1;s->left=bu/2u;s->word=s->bit=0;s->armed=false;s->mark=false;
        } else if(tone<0 && ++s->quiet>=8) {s->armed=false;s->quiet=8;}
        return 0;
    }
    if(s->left>5) {s->left-=5;return 0;}
    s->left=(uint8_t)(s->left+bu-5);
    if(s->phase==1) {
        if(tone!=0) {s->phase=0;s->armed=false;return 0;}
        s->phase=2;return 0;
    }
    if(s->bit<5) {
        if(tone<0) {s->phase=0;s->armed=false;return 0;}
        s->word|=(uint8_t)((unsigned)tone<<s->bit++);
        return 0;
    }
    /* Stop bit: require mark to emit, re-arm immediately on mark. */
    s->phase=0;
    if(tone!=1) {s->armed=false;s->mark=false;return 0;}
    s->armed=true;s->mark=true;
    if(s->word==27) {s->figures=true;return 0;}
    if(s->word==31) {s->figures=false;return 0;}
    return (s->figures?figures:letters)[s->word];
}
#ifdef RT_SELFTEST
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
static char out[256];static unsigned nout;static uint32_t rng;static double phase;
static void send(rt_t *s,bool mark,unsigned n,int amp,int noise,int df)
{
    int hz=((mark!=s->reverse)?2125:2295)+df;
    for(unsigned i=0;i<n;++i) {
        phase+=6.283185307179586*hz/8000.;if(phase>=6.283185307179586)phase-=6.283185307179586;
        rng=rng*1664525u+1013904223u;
        int x=(int)lround(amp*sin(phase))+((int)(rng>>16)-32768)*noise/32768;
        if(x>32767)x=32767; else if(x<-32768)x=-32768;
        char c=rt_feed(s,(int16_t)x);if(c){assert(nout<sizeof out);out[nout++]=c;}
    }
}
static void word(rt_t *s,unsigned code,int amp,int noise,bool stop,int df)
{
    send(s,false,176,amp,noise,df);
    for(unsigned b=0;b<5;++b)send(s,(code>>b)&1u,176,amp,noise,df);
    send(s,stop,264,amp,noise,df);
}
static void send_msg(rt_t *s,int amp,int noise,int df,unsigned offset)
{
    send(s,true,528+offset,amp,noise,df);
    word(s,31,amp,noise,true,df);word(s,20,amp,noise,true,df);word(s,1,amp,noise,true,df);
    word(s,18,amp,noise,true,df);word(s,18,amp,noise,true,df);word(s,24,amp,noise,true,df);
    word(s,4,amp,noise,true,df);word(s,27,amp,noise,true,df);word(s,23,amp,noise,true,df);word(s,22,amp,noise,true,df);
    word(s,31,amp,noise,true,df);word(s,4,amp,noise,true,df);
    send(s,true,352,amp,noise,df);
}
int main(void)
{
    assert(letters[1]=='E' && letters[3]=='A' && letters[20]=='H' && letters[28]=='M');
    assert(figures[1]=='3' && figures[23]=='1' && figures[24]=='9' && figures[22]=='0');
    unsigned cases=0;
    for(unsigned rev=0;rev<2;++rev) for(unsigned offset=0;offset<20;++offset) {
        rt_t s={0};s.reverse=rev; nout=0; rng=1;phase=.72;
        send_msg(&s,12000,1500,0,offset);
        if(nout!=9 || memcmp(out,"HELLO 10 ",9)){fprintf(stderr,"rev %u offset %u n %u got %.*s\n",rev,offset,nout,(int)nout,out);return 1;}
        ++cases;
    }
    /* Weak, loud, and frequency-offset signals (+/- 15 Hz). */
    static const struct { int amp, noise, df; } stress[] = {
        {150, 15, 0}, {450, 45, 0}, {2400, 400, 0}, {24000, 3000, 0}, {12000, 1500, -15}, {12000, 1500, 15}
    };
    for(unsigned k=0;k<6;++k){
        rt_t s={0}; nout=0; rng=42u+k; phase=0.3;
        send_msg(&s,stress[k].amp,stress[k].noise,stress[k].df,k*5u);
        if(nout!=9 || memcmp(out,"HELLO 10 ",9)){fprintf(stderr,"stress %u got %.*s\n",k,(int)nout,out);return 1;}
        ++cases;
    }
    rt_t s={0};nout=0;send(&s,true,528,12000,0,0);word(&s,1,12000,0,false,0);send(&s,false,352,12000,0,0);assert(!nout);
    s=(rt_t){0};nout=0;send(&s,true,8000,0,1000,0);assert(!nout);
    printf("RTTY: %u noisy/offset/weak/loud cases, reverse polarity, framing and silence rejection; state %zu bytes\n",cases,sizeof s);
    return 0;
}
#endif
