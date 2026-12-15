/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Experimental 45.45 baud ITA2 RTTY, 8 kHz PCM, 2125/2295 Hz, 170 Hz shift.
 * No RF ownership. Reset on stream discontinuity; one character per return. */
#include <stdint.h>
#include <stdbool.h>
#define RT_N 80u
#define RT_HOP 20u
#define RT_BIT 44u /* 176 samples = 8.8 hops; timer units are 1/5 hop */
typedef struct {
    int8_t pcm[RT_N];
    uint8_t head, count, hop, phase, left, bit, word, quiet;
    bool mark, armed, figures, reverse;
} rt_t;
static const char letters[32] = {0,'E','\n','A',' ','S','I','U','\r','D','R','J','N','F','C','K','T','Z','L','W','H','Y','P','Q','O','B','G',0,'M','X','V',0};
static const char figures[32] = {0,'3','\n','-',' ','\a','8','7','\r','$','4','\'',',','!',':','(','5','"',')','2','#','6','0','1','9','?','&',0,'.','/',';',0};
static uint32_t rt_power(const rt_t *s, int32_t c)
{
    int32_t a=0,b=0;
    for(unsigned i=0;i<RT_N;++i) {
        int32_t v=s->pcm[(s->head+i)%RT_N]+c*a/16384-b;
        b=a;a=v;
    }
    int32_t p=a*a+b*b-(c*a/16384)*b;
    return p>0?(uint32_t)p:0;
}
/* -1: no decision, 0: space, 1: mark. */
static int rt_tone(const rt_t *s)
{
    uint32_t m=rt_power(s,-3212), p=rt_power(s,-7524);
    if(m+p<4096u || (m>p?m-p:p-m)<(m+p)/5u) return -1;
    return (m>p)!=s->reverse;
}
/* Returns a character or zero. Uncertain decisions at sample centers abort. */
char rt_feed(rt_t *s,int16_t pcm)
{
    s->pcm[s->head]=(int8_t)(pcm/256);
    s->head=(uint8_t)((s->head+1u)%RT_N);
    if(s->count<RT_N) ++s->count;
    if(++s->hop<RT_HOP) return 0;
    s->hop=0;
    if(s->count<RT_N) return 0;
    int tone=rt_tone(s);
    if(!s->phase) {
        if(tone==1) {s->armed=true;s->mark=true;s->quiet=0;}
        else if(tone==0 && s->armed && s->mark) {
            s->phase=1;s->left=RT_BIT/2;s->word=s->bit=0;s->armed=false;s->mark=false;
        } else if(tone<0 && ++s->quiet>=5) {s->armed=false;s->quiet=5;}
        return 0;
    }
    if(s->left>5) {s->left-=5;return 0;}
    s->left=(uint8_t)(s->left+RT_BIT-5);
    if(tone<0 || (s->phase==1 && tone!=0)) {s->phase=0;s->armed=false;return 0;}
    if(s->phase==1) {s->phase=2;return 0;}
    if(s->bit<5) {s->word|=(uint8_t)((unsigned)tone<<s->bit++);return 0;}
    s->phase=0;s->armed=tone==1;s->mark=s->armed;
    if(!tone) return 0;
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
static void send(rt_t *s,bool mark,unsigned n,int amp,int noise)
{
    unsigned hz=(mark!=s->reverse)?2125:2295;
    for(unsigned i=0;i<n;++i) {
        phase+=6.283185307179586*hz/8000.;if(phase>=6.283185307179586)phase-=6.283185307179586;
        rng=rng*1664525u+1013904223u;
        int x=(int)lround(amp*sin(phase))+((int)(rng>>16)-32768)*noise/32768;
        char c=rt_feed(s,(int16_t)x);if(c){assert(nout<sizeof out);out[nout++]=c;}
    }
}
static void word(rt_t *s,unsigned code,int amp,int noise,bool stop)
{
    send(s,false,176,amp,noise);
    for(unsigned b=0;b<5;++b)send(s,(code>>b)&1u,176,amp,noise);
    send(s,stop,264,amp,noise);
}
int main(void)
{
    /* ITA2 table independently checked by known letters and figures. */
    assert(letters[1]=='E' && letters[3]=='A' && letters[20]=='H' && letters[28]=='M');
    assert(figures[1]=='3' && figures[23]=='1' && figures[24]=='9' && figures[22]=='0');
    unsigned cases=0;
    for(unsigned rev=0;rev<2;++rev) for(unsigned offset=0;offset<20;++offset) {
        rt_t s={0};s.reverse=rev; nout=0; rng=1;phase=.72;
        send(&s,true,528+offset,12000,1500);
        word(&s,31,12000,1500,true);word(&s,20,12000,1500,true);word(&s,1,12000,1500,true);
        word(&s,18,12000,1500,true);word(&s,18,12000,1500,true);word(&s,24,12000,1500,true);
        word(&s,4,12000,1500,true);word(&s,27,12000,1500,true);word(&s,23,12000,1500,true);word(&s,22,12000,1500,true);
        word(&s,31,12000,1500,true);word(&s,4,12000,1500,true);
        send(&s,true,352,12000,1500);
        if(nout!=9 || memcmp(out,"HELLO 10 ",9)){fprintf(stderr,"rev %u offset %u n %u got %.*s\n",rev,offset,nout,(int)nout,out);return 1;}
        ++cases;
    }
    rt_t s={0};nout=0;send(&s,true,528,12000,0);word(&s,1,12000,0,false);send(&s,false,352,12000,0);assert(!nout);
    s=(rt_t){0};nout=0;send(&s,true,8000,0,1000);assert(!nout);
    printf("RTTY: %u noisy stream cases, reverse polarity, framing and silence rejection; state %zu bytes\n",cases,sizeof s);
    return 0;
}
#endif
