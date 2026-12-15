/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Experimental centered, unfiltered discriminator PCM at 8 kHz.
 * Manual baud/threshold selection. No RF ownership or automatic baud search.
 * Call reset at every discontinuity; do not feed speaker/de-emphasized audio. */
#include "pocsag_frame.c"
enum { PC_RATE=8000, PC_HALF=4000 };
typedef struct {
    ps_frame_t frame;
    uint16_t phase, baud, hysteresis;
    int16_t center;
    bool level, have_level, clocked;
} pc_rx_t;
bool pc_reset(pc_rx_t *s,unsigned baud,int16_t center,unsigned hysteresis)
{
    if(!s || (baud!=512 && baud!=1200 && baud!=2400) || !hysteresis || hysteresis>32767) return false;
    *s=(pc_rx_t){0};s->baud=(uint16_t)baud;s->center=center;s->hysteresis=(uint16_t)hysteresis;return true;
}
/* Schmitt slicer and edge-reset fractional bit clock. The edge lies between
 * samples; use their midpoint as an approximate time reference. */
ps_kind_t pc_feed(pc_rx_t *s,int16_t sample,ps_event_t *e)
{
    if(!s->baud)return PS_NONE;
    int32_t x=(int32_t)sample-s->center;
    bool level=s->level;
    if(x >= s->hysteresis)level=true;
    else if(x <= -(int32_t)s->hysteresis)level=false;
    else if(!s->have_level)return PS_NONE;
    if(!s->have_level){s->have_level=true;s->level=level;return PS_NONE;}
    if(level!=s->level){s->level=level;s->phase=s->baud/2u;s->clocked=true;return PS_NONE;}
    if(!s->clocked)return PS_NONE;
    unsigned old=s->phase, p=old+s->baud;
    s->phase=(uint16_t)(p>=PC_RATE?p-PC_RATE:p);
    if(old<PC_HALF && p>=PC_HALF)return ps_frame_bit(&s->frame,level,e);
    return PS_NONE;
}
#ifdef PC_SELFTEST
#include <assert.h>
#include <stdio.h>
/* Source symbol stream generated independently with fractional transmitter clock. */
static uint8_t bits[2400];static unsigned nb;
static void append(uint32_t word){for(int b=31;b>=0;--b)bits[nb++]=(word>>b)&1u;}
static uint32_t enc(uint32_t data){uint32_t w=data<<11,v=w>>1;for(int i=30;i>=10;--i)if(v&(1u<<i))v^=0x769u<<(i-10);w|=v<<1;unsigned p=0;for(uint32_t x=w;x;x>>=1)p^=x&1u;return w|p;}
int main(void){
    for(unsigned i=0;i<576;++i)bits[nb++]=i&1u;
    for(unsigned batch=0;batch<2;++batch){append(PS_SYNC);for(unsigned i=0;i<16;++i)append(i==0?enc((0x12345u<<2)|2u):i==1?enc(0x1abcdeu):PS_IDLE);}
    for(unsigned i=0;i<32;++i)bits[nb++]=i&1u;
    unsigned rates[]={512,1200,2400},cases=0;
    for(unsigned r=0;r<3;++r)for(unsigned inv=0;inv<2;++inv)for(unsigned offset=0;offset<8;++offset)for(int drift=-1;drift<=1;++drift){
        pc_rx_t s;assert(pc_reset(&s,rates[r],700,700));ps_event_t e;unsigned locks=0,addr=0,msg=0,idle=0,bad=0,lost=0;uint32_t rng=3;
        unsigned long long pos=(unsigned long long)offset*1000000000ull, step=(unsigned long long)rates[r]*(1000+drift)*1000u;
        const unsigned long long den=8000000000ull;
        while(pos/den<nb){unsigned b=bits[pos/den]^inv; rng=rng*1664525u+1013904223u;int noise=(int)(rng>>16)%2401-1200;
            int16_t x=(int16_t)(700+(b?6500:-6500)+noise);ps_kind_t k=pc_feed(&s,x,&e);
            if(k==PS_LOCK)++locks;else if(k==PS_ADDRESS){assert(e.data==(0x12345u<<3)&&e.function==2);++addr;}else if(k==PS_MESSAGE){assert(e.data==0xabcdeu);++msg;}else if(k==PS_IDLE_WORD)++idle;else if(k==PS_BAD_WORD)++bad;else if(k==PS_LOST)++lost;
            pos+=step;
        }
        if(locks!=2||addr!=2||msg!=2||idle!=28||bad||lost!=1){fprintf(stderr,"rate %u inv %u phase %u drift %d: %u %u %u %u %u %u\n",rates[r],inv,offset,drift,locks,addr,msg,idle,bad,lost);return 1;}
        ++cases;
    }
    pc_rx_t s;ps_event_t e;assert(!pc_reset(&s,1000,0,100));assert(pc_reset(&s,1200,0,100));for(unsigned i=0;i<8000;++i)assert(pc_feed(&s,0,&e)==PS_NONE);
    printf("POCSAG PCM: %u synthetic streams passed; state %zu bytes, event %zu bytes\n",cases,sizeof s,sizeof e);return 0;
}
#endif
