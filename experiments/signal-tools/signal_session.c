/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Prototype receive-only session adapter. One owner/task; callbacks synchronous.
 * Caller controls RF, TX inhibit and audio routing. Never feed from an ISR.
 * Compile this TU alone, not its included experimental .c files separately. */
#include "audio_waterfall.c"
#include "dtmf_rx.c"
#include "rtty_rx.c"
#include "psk31_rx.c"
#include "sstv_vis.c"
#include "pocsag_auto.c"
#include "ft_frame.c"
#include "sstv_stream.c"
#include "sstv_mailbox.c"
typedef enum { ST_OFF, ST_WATERFALL, ST_DTMF, ST_RTTY, ST_PSK31, ST_VIS, ST_POCSAG, ST_FT8, ST_FT4, ST_SSTV, ST_POCSAG_AUTO, ST_FT8_AUTO, ST_FT4_AUTO } st_mode;
typedef enum { ST_AF, ST_DISCRIMINATOR } st_route;
typedef void (*st_event)(void *ctx, st_mode mode, uint32_t value, const ps_event_t *paging);
typedef union { aw_t aw; dtmf_rx_t dtmf; rt_t rtty; psk_t psk; vis_t vis; pc_rx_t paging; pa_t auto_page; ft_candidate_t ft; ft_phase_rx_t phase; struct { union { ss36_t stream; vis_t vis; }; bool armed; } sstv; } st_workspace;
static st_workspace st;
static st_mode active;
static unsigned rate;
static bool reversed;
static sm_mail_t sstv_mail;
/* Task-owned last validated FT message; UI copies the snapshot rather
 * than accessing the live frame. Sequence changes only on valid decode. */
typedef struct { uint32_t seq; ft_msg_kind kind; char text[25]; } st_ft_view_t;
static st_ft_view_t ft_view;
bool st_ft_view_copy(st_ft_view_t *out)
{
    if(!out||(active!=ST_FT8_AUTO&&active!=ST_FT4_AUTO)||!ft_view.kind)return false;
    *out=ft_view;return true;
}
/* Automatic paging uses timestamped discriminator blocks, not AF. */
bool st_paging_configure(bool numeric,int16_t center,unsigned hysteresis)
{
    if(!hysteresis||hysteresis>32767u)return false;
    __builtin_memset(&st,0,sizeof st);
    if(!pa_configure(&st.auto_page,numeric,center,hysteresis))return false;
    active=ST_POCSAG_AUTO;rate=0;reversed=numeric;return true;
}
bool st_paging_start(bool numeric)
{
    return st_paging_configure(numeric,0,700);
}
bool st_paging_block(st_route route,unsigned sample_rate,const int16_t *pcm,
                     unsigned n,uint32_t first_us,bool gap,pm_emit_t emit,void *ctx)
{
    if(active!=ST_POCSAG_AUTO||!emit)return false;
    if(route!=ST_DISCRIMINATOR||sample_rate!=8000){pa_gap(&st.auto_page,emit,ctx);return false;}
    return pa_block(&st.auto_page,pcm,n,first_us,gap,emit,ctx);
}
const sm_mail_t *st_sstv_view(void){return active==ST_SSTV?&sstv_mail:0;}
/* FT candidates require an externally acquired frequency and symbol boundary. */
bool st_ft_start(st_mode mode,const int32_t *coef,unsigned energy_shift,unsigned soft_shift)
{
    if(mode!=ST_FT8 && mode!=ST_FT4)return false;
    ft_candidate_t candidate;
    if(!ft_candidate_start(&candidate,mode==ST_FT8?FT_MODE_8:FT_MODE_4,coef,energy_shift,soft_shift))return false;
    __builtin_memset(&st,0,sizeof st);st.ft=candidate;active=mode;rate=0;reversed=false;return true;
}
/* Automatic symbol phase at a selected audio center. Configuration
 * is validated before replacing the shared session workspace. */
bool st_ft_auto_start(st_mode mode,unsigned base_mhz,unsigned energy_shift,unsigned soft_shift)
{
    int32_t coef[8];
    if((mode!=ST_FT8_AUTO&&mode!=ST_FT4_AUTO)||energy_shift>63u||soft_shift>31u)return false;
    ft_mode_t m=mode==ST_FT8_AUTO?FT_MODE_8:FT_MODE_4;
    if(!ft_coefficients(m,base_mhz,coef))return false;
    __builtin_memset(&st,0,sizeof st);
    if(!ft_phase_start(&st.phase,m,base_mhz,energy_shift,soft_shift))return false;
    __builtin_memset(&ft_view,0,sizeof ft_view);
    active=mode;rate=0;reversed=false;return true;
}
ft_msg_kind st_ft_auto_message(char out[25],unsigned rounds)
{
    if((active!=ST_FT8_AUTO&&active!=ST_FT4_AUTO)||st.phase.ready<0)return FT_MSG_INVALID;
    return ft_adaptive_message(&st.phase.frame,out,rounds);
}
/* Only valid during a completed-candidate callback, before changing session. */
const int8_t *st_ft_soft(void)
{
    return (active==ST_FT8||active==ST_FT4)&&!st.ft.active&&st.ft.frame.used==174&&st.ft.frame.hits*4u>=st.ft.frame.total*3u&&st.ft.frame.total ? st.ft.frame.soft:0;
}
/* Invalid requests leave the previous session unchanged. */
bool st_start(st_mode mode,unsigned baud,bool reverse)
{
    if(mode<ST_OFF || (mode>ST_POCSAG && mode!=ST_SSTV) || (mode==ST_POCSAG && baud!=512 && baud!=1200 && baud!=2400))return false;
    __builtin_memset(&st,0,sizeof st);active=mode;rate=baud;reversed=reverse;
    if(mode==ST_SSTV)sm_mail_reset(&sstv_mail);
    if(mode==ST_RTTY)st.rtty.reverse=reverse;
    if(mode==ST_POCSAG)pc_reset(&st.paging,baud,0,700);
    return true;
}
void st_gap(void)
{
    if(active==ST_WATERFALL)aw_gap(&st.aw);
    else if(active==ST_FT8_AUTO||active==ST_FT4_AUTO)ft_phase_gap(&st.phase);
    else if(active==ST_FT8||active==ST_FT4){st.ft.active=false;st.ft.frame.used=0;}
    else if(active==ST_POCSAG_AUTO){
        int16_t center=st.auto_page.center;
        unsigned hysteresis=st.auto_page.hysteresis;
        (void)pa_configure(&st.auto_page,reversed,center,hysteresis);
    }
    else st_start(active,rate,reversed);
}
/* Samples are contiguous 8 kHz signed mono PCM. Wrong route or rate rejects
 * entire block; resets partial data to prevent accidental cross-route decode. */
bool st_feed(st_route route,unsigned sample_rate,const int16_t *pcm,size_t n,st_event emit,void *ctx)
{
    if(active==ST_OFF || active==ST_POCSAG_AUTO || !emit || (!pcm && n))return false;
    if(sample_rate!=8000 || route!=(active==ST_POCSAG?ST_DISCRIMINATOR:ST_AF)){st_gap();return false;}
    for(size_t i=0;i<n;++i){int v=-1;ps_event_t e;
        switch(active){
        case ST_WATERFALL:if(aw_feed(&st.aw,pcm[i]))v=1;break;
        case ST_DTMF:v=dtmf_feed(&st.dtmf,pcm[i]);if(!v)v=-1;break;
        case ST_RTTY:v=rt_feed(&st.rtty,pcm[i]);if(!v)v=-1;break;
        case ST_PSK31:v=psk31_feed(&st.psk,pcm[i]);break;
        case ST_VIS:v=sstv_vis_feed(&st.vis,pcm[i]);break;
        case ST_POCSAG:if(pc_feed(&st.paging,pcm[i],&e)!=PS_NONE)emit(ctx,active,0,&e);break;
        case ST_SSTV:
            if(!st.sstv.armed){
                int code=sstv_vis_feed(&st.sstv.vis,pcm[i]);
                if(code==8){sm_mail_reset(&sstv_mail);ss36_reset(&st.sstv.stream);st.sstv.armed=true;v=8;}
            }else{
                unsigned seq=sstv_mail.seq;
                ss36_feed(&st.sstv.stream,pcm[i],sm_mail_pixel,&sstv_mail);
                if(sstv_mail.seq!=seq)v=256+sstv_mail.seq;
                if(st.sstv.stream.finished){st.sstv.armed=false;__builtin_memset(&st.sstv.vis,0,sizeof st.sstv.vis);}
            }
            break;
        case ST_FT8_AUTO:case ST_FT4_AUTO:
            if(ft_phase_feed(&st.phase,pcm[i])==FF_READY){
                char decoded[25]={0};
                ft_msg_kind kind=ft_adaptive_message(&st.phase.frame,decoded,12);
                if(kind!=FT_MSG_INVALID){
                    __builtin_memcpy(ft_view.text,decoded,sizeof decoded);
                    ft_view.kind=kind;++ft_view.seq;
                    v=174;
                }
            }
            break;
        case ST_FT8:case ST_FT4:
            if(st.ft.active){ff_result result=ft_candidate_feed(&st.ft,pcm[i],false);if(result==FF_READY)v=174;else if(result==FF_REJECT)st.ft.frame.used=0;}
            break;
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
static unsigned page_events;
static void page_event(void *ctx,const pm_t *m){(void)ctx;assert(m->damaged&&m->numeric);++page_events;}
static unsigned events;static uint32_t last;
static void event(void *ctx,st_mode mode,uint32_t value,const ps_event_t *p){(void)ctx;assert(mode==active);assert(!p);++events;last=value;}
int main(void){int16_t pcm[1024]={0};
    assert(st_start(ST_WATERFALL,0,false));
    assert(st_feed(ST_AF,8000,pcm,AW_BLOCKS*AF_N-1u,event,0)&&!events);
    assert(!st_feed(ST_DISCRIMINATOR,8000,pcm,1,event,0));
    /* A real silence row is black; check count as well as color so the
     * test distinguishes a delivered row from an uninitialized one. */
    assert(st_feed(ST_AF,8000,pcm,AW_BLOCKS*AF_N,event,0)&&events==1&&st.aw.view.count==2&&st_pixel(0,0)==0&&st_pixel(1,0)==0);
    assert(!st_start(ST_POCSAG,999,false));assert(st.aw.view.count==2);
    assert(st_start(ST_DTMF,0,false));assert(!st_pixel(0,0));events=0;
    for(unsigned i=0;i<800;++i)pcm[i]=(int16_t)lround(8000*sin(6.283185307179586*697*i/8000)+8000*sin(6.283185307179586*1209*i/8000));
    assert(st_feed(ST_AF,8000,pcm,200,event,0)&&!events);st_gap();
    assert(st_feed(ST_AF,8000,pcm,800,event,0)&&events==1&&last=='1');
    assert(st_start(ST_RTTY,0,true)&&st.rtty.reverse);st_gap();assert(st.rtty.reverse);
    assert(st_start(ST_POCSAG,2400,false));assert(!st_feed(ST_AF,8000,pcm,800,event,0));assert(st.paging.baud==2400);
    int32_t coef[8]={0};
    for(unsigned k=0;k<8;++k)coef[k]=(int32_t)lround(2*cos(6.283185307179586*(1000.0+k*6.25)/8000)*1048576);
    assert(st_ft_start(ST_FT8,coef,0,4));events=0;
    assert(!st_ft_soft());assert(st_feed(ST_AF,8000,pcm,100,event,0)&&st.ft.bank.n==100);
    assert(!st_feed(ST_DISCRIMINATOR,8000,pcm,1,event,0)&&!st.ft.active&&!st_ft_soft());
    assert(st_ft_start(ST_FT8,coef,0,4));
    for(unsigned p=0;p<79;++p){
        int sync=ff_sync(8,p);unsigned k=sync>=0?(unsigned)sync:0;
        for(unsigned i=0;i<1280;++i){int16_t x=(int16_t)lround(6000*sin(6.283185307179586*(1000.0+k*6.25)*i/8000));assert(st_feed(ST_AF,8000,&x,1,event,0));}
    }
    assert(events==1&&last==174&&st_ft_soft());
    for(unsigned i=0;i<174;++i)assert(st_ft_soft()[i]<0);
    st_gap();assert(!st_ft_soft());
    assert(st_ft_auto_start(ST_FT8_AUTO,1000000u,0,4));events=0;
    assert(!st_ft_auto_start(ST_FT8_AUTO,0,0,4));
    assert(active==ST_FT8_AUTO);
    char msg[25];assert(st_ft_auto_message(msg,12)==FT_MSG_INVALID);
    for(unsigned i=0;i<320;++i){int16_t z=0;assert(st_feed(ST_AF,8000,&z,1,event,0));}
    for(unsigned p=0;p<79&&!events;++p){
        int sync=ff_sync(8,p);unsigned k=sync>=0?(unsigned)sync:0;
        for(unsigned i=0;i<1280&&!events;++i){
            int16_t x=(int16_t)lround(6000*sin(6.283185307179586*(1000.0+k*6.25)*i/8000));
            assert(st_feed(ST_AF,8000,&x,1,event,0));
        }
    }
    for(unsigned i=0;i<1280&&!events;++i){int16_t z=0;assert(st_feed(ST_AF,8000,&z,1,event,0));}
    assert(events==1&&last==174);
    assert(st_ft_auto_message(msg,12)==FT_MSG_TEXT);
    st_ft_view_t view;
    assert(st_ft_view_copy(&view)&&view.seq==1&&view.kind==FT_MSG_TEXT);
    assert(!__builtin_strcmp(view.text,"             "));
    {int16_t z=0;assert(st_feed(ST_AF,8000,&z,1,event,0));}
    assert(st_ft_auto_message(msg,12)==FT_MSG_INVALID);
    assert(st_ft_view_copy(&view)&&view.seq==1);
    assert(!st_feed(ST_DISCRIMINATOR,8000,pcm,1,event,0));
    assert(st_ft_auto_message(msg,12)==FT_MSG_INVALID);
    assert(st.phase.locked<0&&st.phase.ready<0);
    assert(st_ft_view_copy(&view)&&view.seq==1);
    assert(st_ft_auto_start(ST_FT4_AUTO,1000000u,0,4));
    assert(!st_ft_view_copy(&view));
    assert(st_start(ST_SSTV,0,false));assert(st_sstv_view()&&!st_sstv_view()->seq);
    assert((void *)&st.sstv.stream==(void *)&st.sstv.vis);
    ss36_reset(&st.sstv.stream);st.sstv.armed=true;
    st.sstv.stream.finished=true;
    assert(st_feed(ST_AF,8000,pcm,1,event,0));
    assert(!st.sstv.armed);
    const unsigned char *vis_bytes=(const unsigned char *)&st.sstv.vis;
    for(unsigned i=0;i<sizeof st.sstv.vis;++i)assert(!vis_bytes[i]);
    uint32_t generation=st_sstv_view()->generation;
    st.sstv.armed=true;
    assert(!st_feed(ST_DISCRIMINATOR,8000,pcm,1,event,0));
    assert(!st.sstv.armed&&st_sstv_view()->generation==generation+1);
    assert(st_paging_start(true));assert(st.auto_page.message.numeric);
    assert(!st_feed(ST_DISCRIMINATOR,8000,pcm,1,event,0));
    assert(st_paging_block(ST_DISCRIMINATOR,8000,pcm,1,1000,false,page_event,0));
    ps_event_t addr={.kind=PS_ADDRESS,.data=123};
    pm_event(&st.auto_page.message,&addr,page_event,0);
    assert(!st_paging_block(ST_AF,8000,pcm,1,1125,false,page_event,0));
    assert(page_events==1&&!st.auto_page.locked&&!st.auto_page.have_time);
    assert(st_paging_block(ST_DISCRIMINATOR,8000,pcm,1,1250,false,page_event,0));
    pm_event(&st.auto_page.message,&addr,page_event,0);
    assert(st_paging_block(ST_DISCRIMINATOR,8000,pcm,0,1375,true,page_event,0));
    assert(page_events==2&&!st.auto_page.have_time);
    st_gap();assert(st.auto_page.message.numeric);
    assert(st_paging_configure(true,12000,500));
    assert(!st_paging_configure(false,0,0));
    assert(active==ST_POCSAG_AUTO&&st.auto_page.message.numeric);
    st_gap();
    assert(st.auto_page.center==12000&&st.auto_page.hysteresis==500);
    assert(st.auto_page.message.numeric&&!st.auto_page.have_time);
    for(unsigned i=0;i<3;++i)assert(st.auto_page.rx[i].center==12000&&st.auto_page.rx[i].hysteresis==500);
    assert(st_paging_start(false)&&st.auto_page.center==0&&st.auto_page.hysteresis==700);
    assert(st_start(ST_OFF,0,false));assert(!st_sstv_view());assert(!st_feed(ST_AF,8000,pcm,1,event,0));
    printf("Session tests passed; shared workspace %zu bytes, sum of standalone states %zu bytes\n",sizeof st,sizeof(aw_t)+sizeof(dtmf_rx_t)+sizeof(rt_t)+sizeof(psk_t)+sizeof(vis_t)+sizeof(pc_rx_t));return 0;}
#endif
