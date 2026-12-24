/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Experimental SSTV frequency estimation from centered 8 kHz PCM.
 * Interpolated same-polarity zero crossings, no floating point or heap.
 * Outputs 0 until a credible period is observed; holds most recent estimate.
 * Reset on stream gaps. Not a line synchronizer or a noise squelch. */
#include <stdint.h>
#include <stdbool.h>
typedef struct {
    uint32_t sample, crossing[2], last_update;
    int16_t prev;
    uint16_t hz;
    uint8_t seen;
    bool have_prev;
} sf_t;
void sf_reset(sf_t *s) { *s=(sf_t){0}; }
uint16_t sf_feed(sf_t *s,int16_t x)
{
    uint32_t t=s->sample++;
    if(s->have_prev && ((s->prev<0 && x>=0)||(s->prev>=0 && x<0))) {
        unsigned edge=x>=0;
        int32_t a=s->prev,b=x;
        unsigned mag=(unsigned)(a<0?-a:a), next=(unsigned)(b<0?-b:b);
        unsigned frac=(mag*256u)/(mag+next);
        uint32_t at=((t-1u)<<8)+frac;
        unsigned mask=1u<<edge;
        if(s->seen&mask) {
            uint32_t period=at-s->crossing[edge];
            /* Reject implausible periods before division; 900..2700 Hz. */
            if(period>=758u && period<=2276u) {
                s->hz=(uint16_t)((2048000u+period/2u)/period);
                s->last_update=t;
            }
        }
        s->crossing[edge]=at;s->seen|=(uint8_t)mask;
    }
    s->prev=x;s->have_prev=true;
    if(t-s->last_update>16u) s->hz=0;
    return s->hz;
}
#ifdef SF_SELFTEST
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
static uint32_t rng=1;
int main(void) {
    unsigned cases=0, worst=0; double total=0;
    for(unsigned hz=1100;hz<=2300;hz+=25)for(unsigned phase=0;phase<8;++phase) {
        sf_t s;sf_reset(&s);unsigned n=0;double err=0;
        for(unsigned i=0;i<800;++i){rng=rng*1664525u+1013904223u;
            int noise=(int)(rng>>16)%401-200;
            int16_t x=(int16_t)lround(18000*sin(6.283185307179586*hz*i/8000+phase*.37)+noise);
            unsigned got=sf_feed(&s,x);
            if(i>=32){assert(got);err+=abs((int)got-(int)hz);++n;}
        }
        unsigned mae=(unsigned)lround(err/n);if(mae>worst)worst=mae;total+=err/n;++cases;
        for(unsigned i=0;i<32;++i)sf_feed(&s,0);
        assert(s.hz==0);
    }
    sf_t s;sf_reset(&s);s.sample=UINT32_MAX-100;
    for(unsigned i=0;i<800;++i)sf_feed(&s,(int16_t)lround(16000*sin(6.283185307179586*1900*i/8000)));
    assert(abs((int)s.hz-1900)<150);
    sf_reset(&s);for(unsigned i=0;i<800;++i)assert(sf_feed(&s,0)==0);
    printf("SSTV frequency: %u noisy tone cases; mean absolute error %.1f Hz; worst per-case mean %u Hz; state %zu B\n",cases,total/cases,worst,sizeof s);
    assert(worst<100);
    return 0;
}
#endif
