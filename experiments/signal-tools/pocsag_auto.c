/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Receive-only POCSAG discriminator block consumer. Caller owns RF/tap.
 * Blocks must have a coherent first-sample timestamp and never span a
 * hardware discontinuity. No tuning, TX, or HAL calls in this component. */
#include "pocsag_message.c"
typedef struct {
    pc_rx_t rx[3];
    pm_t message;
    uint32_t next_us;
    uint8_t locked; /* 0 = search, 1..3 = 512/1200/2400 */
    bool have_time;
    int16_t center;
    uint16_t hysteresis;
} pa_t;
static const unsigned pa_rates[3]={512,1200,2400};
static void pa_search(pa_t *s)
{
    for(unsigned i=0;i<3;++i)pc_reset(&s->rx[i],pa_rates[i],s->center,s->hysteresis);
    s->locked=0;
}
/* Configure discriminator calibration without changing baud acquisition.
 * The caller must configure before receiving, not mid-message. */
bool pa_configure(pa_t *s,bool numeric,int16_t center,unsigned hysteresis)
{
    if(!s||!hysteresis||hysteresis>32767u)return false;
    *s=(pa_t){0};
    s->center=center;s->hysteresis=(uint16_t)hysteresis;
    pm_set_numeric(&s->message,numeric);pa_search(s);
    return true;
}
void pa_reset(pa_t *s,bool numeric)
{
    (void)pa_configure(s,numeric,0,700);
}
void pa_gap(pa_t *s,pm_emit_t emit,void *ctx)
{
    pm_gap(&s->message,emit,ctx);pa_search(s);s->have_time=false;
}
/* Timestamp is microseconds modulo 2^32, with 125 us/sample. Allow up to
 * 2 ms IRQ timestamp jitter; hardware gap flag remains authoritative. */
bool pa_block(pa_t *s,const int16_t *pcm,unsigned n,uint32_t first_us,bool gap,pm_emit_t emit,void *ctx)
{
    if(!s||(!pcm&&n)||n>256u)return false;
    if(!n){if(gap)pa_gap(s,emit,ctx);return true;}
    uint32_t delta=first_us-s->next_us;
    if(gap || (s->have_time && delta>2000u && delta<UINT32_MAX-1999u))pa_gap(s,emit,ctx);
    s->next_us=first_us+n*125u;s->have_time=true;
    for(unsigned j=0;j<n;++j){
        ps_event_t e;
        if(s->locked){
            if(pc_feed(&s->rx[s->locked-1u],pcm[j],&e)!=PS_NONE){
                pm_event(&s->message,&e,emit,ctx);
                if(e.kind==PS_LOST)pa_search(s);
            }
        }else for(unsigned i=0;i<3;++i){
            if(pc_feed(&s->rx[i],pcm[j],&e)==PS_LOCK){s->locked=(uint8_t)(i+1u);break;}
        }
    }
    return true;
}
#ifdef PA_SELFTEST
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned calls;static pm_t last;
static void got(void *ctx,const pm_t *m){(void)ctx;last=*m;++calls;}
static uint8_t bits[1200];static unsigned nb;
static void append(uint32_t w){for(int i=31;i>=0;--i)bits[nb++]=(w>>i)&1u;}
static uint32_t enc(uint32_t data){uint32_t w=data<<11,v=w>>1;for(int i=30;i>=10;--i)if(v&(1u<<i))v^=0x769u<<(i-10);w|=v<<1;unsigned p=0;for(uint32_t x=w;x;x>>=1)p^=x&1u;return w|p;}
int main(void){
    for(unsigned i=0;i<576;++i)bits[nb++]=i&1u;
    append(PS_SYNC);append(enc((0x12345u<<2)|3u));
    uint32_t w=0;const char *txt="HI";unsigned pos=0;
    for(unsigned j=0;j<2;++j)for(unsigned i=0;i<7;++i)w|=((uint32_t)(txt[j]>>i)&1u)<<(19-pos++);
    append(enc(0x100000u|w));for(unsigned i=2;i<16;++i)append(PS_IDLE);
    unsigned cases=0;
    for(unsigned r=0;r<3;++r)for(unsigned inv=0;inv<2;++inv)for(unsigned block=64;block<=256;block*=2){
        pa_t s;pa_reset(&s,false);calls=0;uint32_t stamp=UINT32_MAX-2000u,t=0,rng=1;int16_t pcm[256];
        while(t/8000u<nb){unsigned n=0;while(n<block&&t/8000u<nb){rng=rng*1664525u+1013904223u;pcm[n++]=(int16_t)(((bits[t/8000u]^inv)?8000:-8000)+(int)(rng>>16)%601-300);t+=pa_rates[r];}assert(pa_block(&s,pcm,n,stamp,false,got,0));stamp+=n*125u;}
        assert(s.locked==r+1u&&calls==1&&last.capcode==(0x12345u<<3)&&!last.damaged&&!strcmp(last.text,txt));
        ps_event_t addr={.kind=PS_ADDRESS,.data=1};pm_event(&s.message,&addr,got,0);assert(pa_block(&s,pcm,1,stamp+32000u,false,got,0));assert(calls==2&&last.damaged&&!s.locked);
        pm_event(&s.message,&addr,got,0);assert(pa_block(&s,pcm,1,stamp+32125u,true,got,0));assert(calls==3&&last.damaged&&!s.locked);++cases;
    }
    /* Verify nonzero discriminator bias and calibration retention on gaps. */
    for(unsigned r=0;r<3;++r)for(unsigned inv=0;inv<2;++inv){
        pa_t s;calls=0;assert(pa_configure(&s,false,12000,500));
        uint32_t stamp=0,t=0;int16_t pcm[64];
        while(t/8000u<nb){
            unsigned n=0;
            while(n<64&&t/8000u<nb){
                pcm[n++]=(int16_t)(12000+((bits[t/8000u]^inv)?3000:-3000));
                t+=pa_rates[r];
            }
            assert(pa_block(&s,pcm,n,stamp,false,got,0));stamp+=n*125u;
        }
        assert(s.locked==r+1u&&calls==1&&!strcmp(last.text,txt));
        pa_gap(&s,got,0);
        for(unsigned i=0;i<3;++i)assert(s.rx[i].center==12000&&s.rx[i].hysteresis==500);
        assert(!pa_configure(&s,false,0,0));
        assert(!pa_configure(&s,false,0,32768));
        ++cases;
    }
    printf("POCSAG auto: %u streams, baud selection, timestamp wrap, gap and loss recovery; state %zu B\n",cases,sizeof(pa_t));return 0;
}
#endif
