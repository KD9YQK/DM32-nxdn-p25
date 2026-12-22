/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Streaming 8-kHz RGB SSTV receiver for auto-detected VIS modes:
 *   Martin M2/M1 (VIS 40/44)       - G/B/R scan order
 *   Scottie S2/S1/DX (VIS 56/60/76) - R/G/B anchored at mid-line sync
 *   Wraase SC2-180 (VIS 55)        - R/G/B scan order
 * Normalized 240x240 preview, no heap or full image buffer.
 * Each line is anchored to its own sync; never synthesize missing rows. */
#include "sstv_freq.c"
#include "sstv_robot36.c"
typedef struct {
    sf_t freq;
    uint8_t channel[3][240];
    uint32_t tick, anchor, next, scan_us, porch_us, sep_us, period_ticks;
    uint16_t run, line, x, invalid;
    uint8_t plane, transition;
    bool rgb_order, synced, collecting, finished;
} martin_t;

void martin_reset(martin_t *s, unsigned vis)
{
    uint32_t sync_us = 4862u;
    *s=(martin_t){0};
    switch (vis) {
    case 40: /* Martin M2 */
        s->scan_us=73216u; s->porch_us=572u; s->sep_us=572u; sync_us=4862u; s->rgb_order=false; break;
    case 44: /* Martin M1 */
        s->scan_us=146432u; s->porch_us=572u; s->sep_us=572u; sync_us=4862u; s->rgb_order=false; break;
    case 56: /* Scottie S2 */
        s->scan_us=88064u; s->porch_us=1500u; s->sep_us=1500u; sync_us=9000u; s->rgb_order=true; break;
    case 60: /* Scottie S1 */
        s->scan_us=138240u; s->porch_us=1500u; s->sep_us=1500u; sync_us=9000u; s->rgb_order=true; break;
    case 76: /* Scottie DX */
        s->scan_us=345600u; s->porch_us=1500u; s->sep_us=1500u; sync_us=9000u; s->rgb_order=true; break;
    case 55: /* Wraase SC2-180 */
        s->scan_us=235000u; s->porch_us=500u; s->sep_us=0u; sync_us=5523u; s->rgb_order=true; break;
    default:
        s->finished=true; return;
    }
    uint32_t extra_sep = (vis == 40u || vis == 44u) ? 3u * s->sep_us : 2u * s->sep_us;
    uint32_t period_us = sync_us + s->porch_us + extra_sep + 3u * s->scan_us;
    s->period_ticks = (period_us * 8u + 500u) / 1000u;
}

static uint32_t martin_target(const martin_t *s)
{
    /* Round each center independently (no cumulative rounding drift). */
    uint32_t us = s->porch_us + s->plane * (s->scan_us + s->sep_us)
        + ((2u * s->x + 1u) * s->scan_us) / 480u;
    return (us * 8u + 500u) / 1000u;
}

void martin_frequency(martin_t *s, uint16_t hz, r36_pixel_t draw, void *ctx)
{
    if(s->finished || !draw)return;
    uint32_t t=s->tick++;
    /* Never give up on a picture early; only time out after ~10 s with no sync. */
    if ((!s->synced && t>=48000u) ||
        (s->synced && t-s->anchor>s->period_ticks*20u+120u)) {
        s->finished=true;return;
    }
    /* Real zero-crossing FM audio has occasional noise spikes inside sync.
     * Require >= 14 sync ticks (1.75 ms) in [1050, 1360] Hz, tolerating brief
     * transitions, and allow up to +/-15 ms (120 ticks) clock/FM drift. */
    if(hz>=1050u && hz<=1360u) {
        if(s->run<UINT16_MAX)++s->run;
        s->transition=0;
    } else if(s->run>=14u && hz>1360u && hz<1400u && s->transition<16u) {
        ++s->transition;
    } else if(s->run>=14u && hz>=1400u && hz<=2500u) {
        unsigned jump=0;
        bool accept=!s->synced;
        if(s->synced) {
            uint32_t dt=t-s->anchor;
            jump=(dt+s->period_ticks/2u)/s->period_ticks;
            uint32_t expected=jump*s->period_ticks;
            accept=jump && dt+120u>=expected && dt<=expected+120u;
        }
        if(accept) {
            s->line=(uint16_t)(s->line+jump);
            if(s->line>=256u){s->finished=true;return;}
            s->anchor=t;s->synced=true;s->collecting=true;
            s->plane=0;s->x=0;s->invalid=0;s->next=martin_target(s);
        }
        s->run=0;s->transition=0;
    } else {
        /* Tolerate single-sample zero-crossing glitches inside the sync pulse. */
        if(s->transition<2u && s->run>=4u) ++s->transition;
        else { s->run=0; s->transition=0; }
    }
    if(!s->collecting || t-s->anchor<s->next)return;
    if(hz<1400u || hz>2450u)++s->invalid;
    s->channel[s->plane][s->x]=intensity(hz);
    if(++s->x==240u) {
        s->x=0;
        if(++s->plane==3u) {
            s->collecting=false;
            unsigned a=s->line*240u/256u, b=(s->line+1u)*240u/256u;
            if(b>a) {
                for(unsigned x=0;x<240u;++x) {
                    unsigned r, g, b2;
                    if(s->rgb_order) { r=s->channel[0][x]; g=s->channel[1][x]; b2=s->channel[2][x]; }
                    else { g=s->channel[0][x]; b2=s->channel[1][x]; r=s->channel[2][x]; }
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
static unsigned sync_len_us(unsigned vis)
{
    if(vis==56||vis==60||vis==76) return 9000u;
    if(vis==55) return 5523u;
    return 4862u;
}
static unsigned test_tone(unsigned t, const martin_t *s, unsigned sync_us, unsigned line)
{
    if(t<sync_us)return 1200;
    t-=sync_us;
    if(t<s->porch_us)return 1500;
    t-=s->porch_us;
    unsigned span=s->scan_us+s->sep_us;
    unsigned plane=t/span;
    unsigned pos=t%span;
    if(plane>=3u || pos>=s->scan_us)return 1500;
    /* Distinct solid RGB primaries, cycle every 16 lines. */
    return plane==(line/16u)%3u?2300:1500;
}
static void run_raster(unsigned vis, bool pcm, unsigned lines, unsigned lost)
{
    martin_t s;martin_reset(&s,vis);clear_test();
    unsigned sync_us=sync_len_us(vis);
    unsigned extra_sep=(vis==40u||vis==44u)?3u*s.sep_us:2u*s.sep_us;
    unsigned period=sync_us+s.porch_us+extra_sep+3u*s.scan_us;
    double phase=.12;
    for(unsigned i=0;i<240u;++i){
        phase+=6.283185307179586*1200/8000;
        if(pcm)martin_feed(&s,(int16_t)lround(17000*sin(phase)),test_pixel,0);
        else martin_frequency(&s,1200,test_pixel,0);
    }
    for(uint32_t i=0; i*125u < period*lines; ++i) {
        unsigned t=i*125u, line=t/period;
        unsigned hz=line==lost?0:test_tone(t%period,&s,sync_us,line);
        if(pcm){phase+=6.283185307179586*hz/8000;martin_feed(&s,hz?(int16_t)lround(17000*sin(phase)):0,test_pixel,0);}
        else martin_frequency(&s,hz,test_pixel,0);
    }
    for(unsigned i=0;i<64u;++i)martin_frequency(&s,0,test_pixel,0);
    if(lines==256u && lost>=256u) {
        assert(s.finished&&pixels==57600u);
        for(unsigned line=0;line<256u;++line){
            unsigned a=line*240u/256u,b=(line+1u)*240u/256u;
            if(a==b)continue;
            unsigned c=(line/16u)%3u;
            uint16_t want=s.rgb_order?(c==0?0xf800:c==1?0x07e0:0x001f):(c==0?0x07e0:c==1?0x001f:0xf800);
            assert(rows[b-1u]==240u);
            for(unsigned x=8;x<232u;++x){
                uint16_t got=image[b-1u][x];
                if(!pcm)assert(got==want);
                else if(want==0x07e0)assert((got&0x07e0u)>=0x0500u);
                else if(want==0x001f)assert((got&31u)>=20u);
                else assert((got&0xf800u)>=0xa000u);
            }
        }
    }
    if(lost<lines) {
        unsigned a=lost*240u/256u,b=(lost+1u)*240u/256u;
        assert(a!=b && rows[b-1u]==0);
        assert(rows[(lost+2u)*240u/256u-1u]==240u);
    }
    printf("SSTV VIS %u %s: %u pixels, %zu B state\n",vis,pcm?"PCM":"tone",pixels,sizeof s);
}
int main(void)
{
    static const unsigned modes[]={40,44,55,56,60,76};
    for(unsigned m=0;m<sizeof modes/sizeof modes[0];++m){
        unsigned vis=modes[m];
        run_raster(vis,false,256,999);
        run_raster(vis,true,256,999);
        run_raster(vis,false,8,3);
    }
    martin_t s;martin_reset(&s,44);clear_test();
    for(unsigned i=0;i<=48000u;++i)martin_frequency(&s,0,test_pixel,0);
    assert(s.finished&&!pixels);
    return 0;
}
#endif
