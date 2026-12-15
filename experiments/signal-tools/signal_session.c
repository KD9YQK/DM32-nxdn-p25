/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Prototype receive-only session adapter. One owner/task; callbacks synchronous.
 * Caller controls RF, TX inhibit and audio routing. Never feed from an ISR.
 * Compile this TU alone, not its included experimental .c files separately. */
#include "audio_waterfall.c"
#include "dtmf_rx.c"
#include "rtty_rx.c"
#include "psk31_rx.c"
#include "sstv_vis.c"
#include "pocsag_pcm.c"
typedef enum { ST_OFF, ST_WATERFALL, ST_DTMF, ST_RTTY, ST_PSK31, ST_VIS, ST_POCSAG } st_mode;
typedef enum { ST_AF, ST_DISCRIMINATOR } st_route;
typedef void (*st_event)(void *ctx, st_mode mode, uint32_t value, const ps_event_t *paging);
typedef union { aw_t aw; dtmf_rx_t dtmf; rt_t rtty; psk_t psk; vis_t vis; pc_rx_t paging; } st_workspace;
static st_workspace st;
static st_mode active;
static unsigned rate;
static bool reversed;
/* Invalid requests leave the previous session unchanged. */
bool st_start(st_mode mode,unsigned baud,bool reverse)
{
    if(mode<ST_OFF || mode>ST_POCSAG || (mode==ST_POCSAG && baud!=512 && baud!=1200 && baud!=2400))return false;
    __builtin_memset(&st,0,sizeof st);active=mode;rate=baud;reversed=reverse;
    if(mode==ST_RTTY)st.rtty.reverse=reverse;
    if(mode==ST_POCSAG)pc_reset(&st.paging,baud,0,700);
    return true;
}
void st_gap(void)
{
    if(active==ST_WATERFALL)aw_gap(&st.aw);
    else st_start(active,rate,reversed);
}
/* Samples are contiguous 8 kHz signed mono PCM. Wrong route or rate rejects
 * entire block; resets partial data to prevent accidental cross-route decode. */
bool st_feed(st_route route,unsigned sample_rate,const int16_t *pcm,size_t n,st_event emit,void *ctx)
{
    if(active==ST_OFF || !emit || (!pcm && n))return false;
    if(sample_rate!=8000 || route!=(active==ST_POCSAG?ST_DISCRIMINATOR:ST_AF)){st_gap();return false;}
    for(size_t i=0;i<n;++i){int v=-1;ps_event_t e;
        switch(active){
        case ST_WATERFALL:if(aw_feed(&st.aw,pcm[i]))v=1;break;
        case ST_DTMF:v=dtmf_feed(&st.dtmf,pcm[i]);if(!v)v=-1;break;
        case ST_RTTY:v=rt_feed(&st.rtty,pcm[i]);if(!v)v=-1;break;
        case ST_PSK31:v=psk31_feed(&st.psk,pcm[i]);break;
        case ST_VIS:v=sstv_vis_feed(&st.vis,pcm[i]);break;
        case ST_POCSAG:if(pc_feed(&st.paging,pcm[i],&e)!=PS_NONE)emit(ctx,active,0,&e);break;
        default:break;
        }
        if(v>=0)emit(ctx,active,(uint32_t)v,0);
    }
    return true;
}
uint8_t st_pixel(unsigned age,unsigned bin){return active==ST_WATERFALL?wf_pixel(&st.aw.view,age,bin):0;}
#ifdef ST_SELFTEST
#include <assert.h>
#include <math.h>
#include <stdio.h>
static unsigned events;static uint32_t last;
static void event(void *ctx,st_mode mode,uint32_t value,const ps_event_t *p){(void)ctx;assert(mode==active);assert(!p);++events;last=value;}
int main(void){int16_t pcm[1024]={0};
    assert(st_start(ST_WATERFALL,0,false));
    assert(st_feed(ST_AF,8000,pcm,1023,event,0)&&!events);
    assert(!st_feed(ST_DISCRIMINATOR,8000,pcm,1,event,0));
    assert(st_feed(ST_AF,8000,pcm,1024,event,0)&&events==1&&st_pixel(0,0)==1&&st_pixel(1,0)==0);
    assert(!st_start(ST_POCSAG,999,false));assert(st_pixel(0,0)==1);
    assert(st_start(ST_DTMF,0,false));assert(!st_pixel(0,0));events=0;
    for(unsigned i=0;i<800;++i)pcm[i]=(int16_t)lround(8000*sin(6.283185307179586*697*i/8000)+8000*sin(6.283185307179586*1209*i/8000));
    assert(st_feed(ST_AF,8000,pcm,200,event,0)&&!events);st_gap();
    assert(st_feed(ST_AF,8000,pcm,800,event,0)&&events==1&&last=='1');
    assert(st_start(ST_RTTY,0,true)&&st.rtty.reverse);st_gap();assert(st.rtty.reverse);
    assert(st_start(ST_POCSAG,2400,false));assert(!st_feed(ST_AF,8000,pcm,800,event,0));assert(st.paging.baud==2400);
    assert(st_start(ST_OFF,0,false));assert(!st_feed(ST_AF,8000,pcm,1,event,0));
    printf("Session tests passed; shared workspace %zu bytes, sum of standalone states %zu bytes\n",sizeof st,sizeof(aw_t)+sizeof(dtmf_rx_t)+sizeof(rt_t)+sizeof(psk_t)+sizeof(vis_t)+sizeof(pc_rx_t));return 0;}
#endif
