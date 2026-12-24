/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Experimental Robot36 streaming line acquisition. Arm after VIS 8.
 * A sustained 1200 Hz sync ending at the porch establishes sample 72.
 * Subsequent syncs must agree with the 150 ms raster; missing lines are
 * explicitly skipped. Does not own audio or the display. */
#include "sstv_freq.c"
#include "sstv_robot36.c"
typedef struct {
    sf_t freq;
    r36_t image;
    uint16_t hz[R36_N];
    uint32_t tick, last_sync;
    uint16_t pos, line, run;
    uint8_t transition;
    bool synced, collecting, finished;
} ss36_t;
void ss36_reset(ss36_t *s) { *s=(ss36_t){0}; }
/* Returns 1 for a valid completed line, -1 for a rejected line, else 0.
 * A completed even line is buffered; its odd partner emits two image rows. */
int ss36_frequency(ss36_t *s, uint16_t hz, r36_pixel_t draw, void *ctx)
{
    if(s->finished || !draw)return 0;
    uint32_t t=s->tick++;
    /* VIS may be false or the transmission may stop before the first line.
     * Bound acquisition to two seconds at 8 kHz so the session can rearm. */
    if(!s->synced && t>=16000u){s->finished=true;return -1;}
    if(hz>=1100u && hz<=1300u){if(s->run<UINT16_MAX)++s->run;s->transition=0;}
    else if(s->run>=40u && hz>1300u && hz<1400u && s->transition<12u){++s->transition;}
    else {
        if(s->run>=40u && hz>=1400u && hz<=2400u){
            unsigned jump=0;
            bool accept=!s->synced;
            if(s->synced){
                uint32_t dt=t-s->last_sync;
                if(dt<=R36_N*4u+40u){
                    jump=(dt+R36_N/2u)/R36_N;
                    uint32_t predicted=jump*R36_N;
                    accept=jump && dt+40u>=predicted && dt<=predicted+40u;
                }
                if(dt>R36_N*4u+40u){s->finished=true;return -1;}
            }
            if(accept){
                if(s->collecting || jump>1u)s->image.even_ready=false;
                if(s->synced)s->line=(uint16_t)(s->line+jump);
                if(s->line>=R36_H){s->finished=true;return 0;}
                s->last_sync=t;s->synced=true;s->collecting=true;
                /* Initial VIS stop can merge with the first sync. The
                 * trailing edge, not the start of the low tone, is our anchor. */
                for(unsigned i=0;i<72u;++i)s->hz[i]=1200;
                s->pos=72;
            }
        }
        s->run=0;s->transition=0;
    }
    if(s->synced && !s->collecting && t-s->last_sync>R36_N*4u+40u){s->finished=true;return -1;}
    if(!s->collecting)return 0;
    s->hz[s->pos++]=hz;
    if(s->pos<R36_N)return 0;
    s->collecting=false;
    bool ok=r36_line(&s->image,s->line,s->hz,draw,ctx);
    if(s->line==R36_H-1u)s->finished=true;
    return ok?1:-1;
}
int ss36_feed(ss36_t *s,int16_t pcm,r36_pixel_t draw,void *ctx)
{
    return ss36_frequency(s,sf_feed(&s->freq,pcm),draw,ctx);
}
#ifdef SS36_SELFTEST
#include <assert.h>
#include <stdio.h>
#include <math.h>
static unsigned pixels, rows[240];
static uint16_t image[240][240];
static void draw(void *ctx,unsigned x,unsigned y,uint16_t c){(void)ctx;assert(x<240&&y<240);image[y][x]=c;++rows[y];++pixels;}
static unsigned tone(unsigned v){return 1500+(v*800u+127u)/255u;}
static unsigned line_hz(unsigned i,unsigned y){return i<72?1200:i<96?1500:i<800?tone(y):i<836?((y&1u)?2300:1500):i<848?1900:tone(128);}
static void clear(void){pixels=0;__builtin_memset(rows,0,sizeof rows);}
int main(void){ss36_t s;ss36_reset(&s);clear();
    for(unsigned i=0;i<120;++i)ss36_frequency(&s,1200,draw,0); /* VIS stop */
    for(unsigned y=0;y<240;++y)for(unsigned i=0;i<1200;++i)ss36_frequency(&s,line_hz(i,y),draw,0);
    assert(s.finished && pixels==57600);
    for(unsigned y=0;y<240;++y)for(unsigned x=0;x<240;++x)assert(image[y][x]==rgb(y,128,128));
    ss36_reset(&s);clear();
    for(unsigned y=0;y<8;++y)for(unsigned i=0;i<1200;++i)ss36_frequency(&s,y==3?0:line_hz(i,y),draw,0);
    assert(rows[0]==240&&rows[1]==240&&rows[2]==0&&rows[3]==0&&rows[4]==240&&rows[5]==240&&rows[6]==240&&rows[7]==240);
    ss36_reset(&s);clear();
    for(unsigned i=0;i<16000u;++i)assert(ss36_frequency(&s,0,draw,0)==0);
    assert(ss36_frequency(&s,0,draw,0)==-1&&s.finished&&!pixels);
    assert(ss36_frequency(&s,1200,draw,0)==0);
    ss36_reset(&s);clear();
    for(unsigned i=0;i<1200;++i)ss36_frequency(&s,line_hz(i,0),draw,0);
    assert(s.synced&&!s.finished);
    for(unsigned i=0;i<6000;++i)ss36_frequency(&s,0,draw,0);
    assert(s.finished&&!pixels);
    ss36_reset(&s);clear();double phase=.17;
    for(unsigned i=0;i<240;++i){phase+=6.283185307179586*1200/8000;ss36_feed(&s,(int16_t)lround(16000*sin(phase)),draw,0);}
    for(unsigned y=0;y<8;++y)for(unsigned i=0;i<1200;++i){phase+=6.283185307179586*line_hz(i,120+(y&1u))/8000;
        ss36_feed(&s,(int16_t)lround(16000*sin(phase)),draw,0);}
    for(unsigned i=0;i<32;++i)ss36_feed(&s,0,draw,0);
    assert(pixels>=1440); /* at least three complete pairs; real estimator latency allowed */
    printf("SSTV stream: full 57600-pixel raster, missing-line recovery, PCM %u pixels; workspace %zu B\n",pixels,sizeof s);return 0;
}
#endif
