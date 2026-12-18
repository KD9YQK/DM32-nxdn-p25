/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Martin M1/M2, VIS 44/40. Streaming 8-kHz tone estimates, 240x240
 * normalized preview, G/B/R scan order. No heap or full image buffer.
 * Each line is anchored to its own sync; never synthesize missing rows. */
#include "sstv_freq.c"
#include "sstv_robot36.c"
typedef struct {
    sf_t freq;
    uint8_t channel[3][240];
    uint32_t tick, anchor, next, scan_us, period_ticks;
    uint16_t run, line, x, invalid;
    uint8_t plane, transition;
    bool synced, collecting, finished;
} martin_t;

void martin_reset(martin_t *s, unsigned vis)
{
    *s=(martin_t){0};
    s->scan_us=vis==44?146432u:vis==40?73216u:0u;
    s->period_ticks=((4862u+4u*572u+3u*s->scan_us)*8u+500u)/1000u;
    s->finished=!s->scan_us;
}

static uint32_t martin_target(const martin_t *s)
{
    /* Round each center independently (no cumulative rounding drift). */
    uint32_t us=572u+s->plane*(s->scan_us+572u)
        +((2u*s->x+1u)*s->scan_us)/480u;
    return (us*8u+500u)/1000u;
}

void martin_frequency(martin_t *s, uint16_t hz, r36_pixel_t draw, void *ctx)
{
    if(s->finished || !draw)return;
    uint32_t t=s->tick++;
    if ((!s->synced && t>=16000u) ||
        (s->synced && t-s->anchor>s->period_ticks*4u+48u)) {
        s->finished=true;return;
    }
    if(hz>=1100u && hz<=1320u) {
        if(s->run<UINT16_MAX)++s->run;
        s->transition=0;
    } else if(s->run>=20u && hz>1320u && hz<1400u && s->transition<12u) {
        ++s->transition;
    } else {
        if(s->run>=20u && hz>=1400u && hz<=2450u) {
            unsigned jump=0;
            bool accept=!s->synced;
            if(s->synced) {
                uint32_t dt=t-s->anchor;
                jump=(dt+s->period_ticks/2u)/s->period_ticks;
                uint32_t expected=jump*s->period_ticks;
                accept=jump && dt+48u>=expected && dt<=expected+48u;
            }
            if(accept) {
                s->line=(uint16_t)(s->line+jump);
                if(s->line>=256u){s->finished=true;return;}
                s->anchor=t;s->synced=true;s->collecting=true;
                s->plane=0;s->x=0;s->invalid=0;s->next=martin_target(s);
            }
        }
        s->run=0;s->transition=0;
    }
    if(!s->collecting || t-s->anchor<s->next)return;
    if(hz<1400u || hz>2450u)++s->invalid;
    s->channel[s->plane][s->x]=intensity(hz);
    if(++s->x==240u) {
        s->x=0;
        if(++s->plane==3u) {
            s->collecting=false;
            unsigned a=s->line*240u/256u, b=(s->line+1u)*240u/256u;
            if(b>a && s->invalid<=24u) {
                for(unsigned x=0;x<240u;++x) {
                    unsigned g=s->channel[0][x], b2=s->channel[1][x], r=s->channel[2][x];
                    draw(ctx,x,b-1u,(uint16_t)(((r&248u)<<8)|((g&252u)<<3)|(b2>>3)));
                }
            }
            if(s->line==255u)s->finished=true;
            return;
        }
    }
    s->next=martin_target(s);
}

void martin_feed(martin_t *s, int16_t pcm, r36_pixel_t draw, void *ctx)
{
    martin_frequency(s,sf_feed(&s->freq,pcm),draw,ctx);
}

#ifdef MARTIN_SELFTEST
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
static unsigned pixels, rows[240];
static uint16_t image[240][240];
static void test_pixel(void *ctx,unsigned x,unsigned y,uint16_t color)
{
    (void)ctx;assert(x<240&&y<240);
    image[y][x]=color;++pixels;++rows[y];
}
static void clear_test(void){pixels=0;memset(rows,0,sizeof rows);}
static unsigned test_tone(unsigned t, unsigned scan, unsigned line)
{
    if(t<4862u)return 1200;
    t-=4862u;
    unsigned plane=t/(572u+scan);
    unsigned pos=t%(572u+scan);
    if(plane>=3u || pos<572u)return 1500;
    /* Distinct solid RGB primaries, cycle every 16 lines. */
    return plane==(line/16u)%3u?2300:1500;
}
static void run_raster(unsigned vis, bool pcm, unsigned lines, unsigned lost)
{
    martin_t s;martin_reset(&s,vis);clear_test();
    unsigned scan=s.scan_us, period=4862u+4u*572u+3u*scan;
    double phase=.12;
    for(unsigned i=0;i<240u;++i){
        phase+=6.283185307179586*1200/8000;
        if(pcm)martin_feed(&s,(int16_t)lround(17000*sin(phase)),test_pixel,0);
        else martin_frequency(&s,1200,test_pixel,0);
    }
    for(uint32_t i=0; i*125u < period*lines; ++i) {
        unsigned t=i*125u, line=t/period;
        unsigned hz=line==lost?0:test_tone(t%period,scan,line);
        if(pcm){phase+=6.283185307179586*hz/8000;martin_feed(&s,hz?(int16_t)lround(17000*sin(phase)):0,test_pixel,0);}
        else martin_frequency(&s,hz,test_pixel,0);
    }
    for(unsigned i=0;i<64u;++i)martin_frequency(&s,0,test_pixel,0);
    if(lines==256u && lost>=256u) {
        assert(s.finished&&pixels==57600u);
        for(unsigned line=0;line<256u;++line){
            unsigned a=line*240u/256u,b=(line+1u)*240u/256u;
            if(a==b)continue;
            unsigned c=(line/16u)%3u;uint16_t want=c==0?0x07e0:c==1?0x001f:0xf800;
            assert(rows[b-1u]==240u);
            for(unsigned x=8;x<232u;++x){
                uint16_t got=image[b-1u][x];
                if(!pcm)assert(got==want);
                else if(c==0)assert((got&0x07e0u)>=0x0500u);
                else if(c==1)assert((got&31u)>=20u);
                else assert((got&0xf800u)>=0xa000u);
            }
        }
    }
    if(lost<lines) {
        unsigned a=lost*240u/256u,b=(lost+1u)*240u/256u;
        assert(a!=b && rows[b-1u]==0);
        assert(rows[(lost+2u)*240u/256u-1u]==240u);
    }
    printf("Martin VIS %u %s: %u pixels, %zu B state\n",vis,pcm?"PCM":"tone",pixels,sizeof s);
}
int main(void)
{
    for(unsigned vis=40;vis<=44;vis+=4u){
        run_raster(vis,false,256,999);
        run_raster(vis,true,256,999);
        run_raster(vis,false,8,3);
    }
    martin_t s;martin_reset(&s,44);clear_test();
    for(unsigned i=0;i<=16000u;++i)martin_frequency(&s,0,test_pixel,0);
    assert(s.finished&&!pixels);
    return 0;
}
#endif
