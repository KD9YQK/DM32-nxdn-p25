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
/* Radio-task-owned bounded display snapshot. A damaged message is
 * explicitly flagged; no UI pointer into the live decoder is exposed.
 * Keep sequence outside the decoder so gaps never erase the last page. */
typedef struct {
    uint32_t capcode,seq;
    uint8_t function,flags,length;
    char text[PM_MAX+1];
} pa_view_t;
enum { PA_VIEW_NUMERIC=1, PA_VIEW_DAMAGED=2, PA_VIEW_TRUNCATED=4 };
void pa_view_emit(void *ctx,const pm_t *m)
{
    pa_view_t *v=ctx;
    if(!v||!m)return;
    v->capcode=m->capcode;v->function=m->function;
    v->flags=(m->numeric?PA_VIEW_NUMERIC:0)|
             (m->damaged?PA_VIEW_DAMAGED:0)|
             (m->truncated?PA_VIEW_TRUNCATED:0);
    unsigned n=m->length;
    if(n>PM_MAX){n=PM_MAX;v->flags|=PA_VIEW_TRUNCATED;}
    v->length=(uint8_t)n;
    for(unsigned i=0;i<n;++i)v->text[i]=m->text[i];
    for(unsigned i=n;i<=PM_MAX;++i)v->text[i]=0;
    ++v->seq;
}
/* No route inference: caller must prove that PCM is discriminator data
 * sampled at 8 kHz. Filtered speaker AF is not an acceptable fallback. */
bool pa_view_block(pa_t *s,pa_view_t *v,bool discriminator,unsigned rate,
                   const int16_t *pcm,unsigned n,uint32_t first_us,bool gap)
{
    if(!s||!v)return false;
    if(!discriminator||rate!=8000u){
        pa_gap(s,pa_view_emit,v);return false;
    }
    return pa_block(s,pcm,n,first_us,gap,pa_view_emit,v);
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
    /* Validate route rejection, snapshot ownership and damage labeling. */
    pa_t s;pa_reset(&s,false);pa_view_t view={0};
    uint32_t stamp=0,t=0;int16_t pcm[64];
    while(t/8000u<nb){
        unsigned n=0;
        while(n<64&&t/8000u<nb){pcm[n++]=bits[t/8000u]?8000:-8000;t+=1200;}
        assert(pa_view_block(&s,&view,true,8000,pcm,n,stamp,false));
        stamp+=n*125u;
    }
    assert(view.seq==1&&view.capcode==(0x12345u<<3)&&!view.flags&&!strcmp(view.text,"HI"));
    assert(!pa_view_block(&s,&view,false,8000,pcm,1,stamp,false));
    assert(view.seq==1&&!s.locked&&!strcmp(view.text,"HI"));
    ps_event_t addr={.kind=PS_ADDRESS,.data=123};
    pm_event(&s.message,&addr,pa_view_emit,&view);
    assert(!pa_view_block(&s,&view,true,16000,pcm,1,stamp,false));
    assert(view.seq==2&&view.capcode==123&&view.flags==PA_VIEW_DAMAGED);
    assert(!view.text[0]&&!view.length);
    printf("POCSAG auto: %u streams, baud selection, timestamp wrap, gap and loss recovery; state %zu B\n",cases,sizeof(pa_t));return 0;
}
#endif
