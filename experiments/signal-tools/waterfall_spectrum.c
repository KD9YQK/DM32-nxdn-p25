/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Experimental spectrum plot over latest completed sweep; no extra state. */
#include "waterfall_render.c"

/* Palette indices: zero unavailable, 1..7 increasing signal, 8 trace.
 * The indexed LCD also needs colors for text, grid, background and theme. */
uint8_t wf_display_level(uint8_t level)
{
    return level ? (uint8_t)(1u + ((unsigned)level - 1u) * 6u / 14u) : 0u;
}

/* Draw full-height bars with a one-pixel bright top. Invalid bins remain blank.
 * Caller provides a stable sweep snapshot and screen-local fill callback. */
bool wf_spectrum(const wf_t *w, unsigned width, unsigned height,
                 wf_fill_t fill, void *ctx)
{
    if (!w || !fill || !width || !height || width > 320 || height > 320)
        return false;
    fill(ctx, 0, 0, width, height, 0);
    for (unsigned b = 0; b < WF_BINS; ++b) {
        uint8_t p = wf_pixel(w, 0, b);
        unsigned x0 = b * width / WF_BINS, x1 = (b + 1u) * width / WF_BINS;
        if (!p || x0 == x1) continue;
        unsigned h = 1u + ((unsigned)p - 1u) * (height - 1u) / 14u;
        if (h > 1u) fill(ctx, x0, height - h + 1u, x1 - x0, h - 1u, wf_display_level(p));
        fill(ctx, x0, height - h, x1 - x0, 1, 8);
    }
    return true;
}

#ifdef WF_SPECTRUM_SELFTEST
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint8_t screen[320][320];
static unsigned W, H;
static void fill(void *ctx, unsigned x, unsigned y, unsigned w, unsigned h, uint8_t p)
{
    (void)ctx;
    assert(w && h && x+w <= W && y+h <= H && p <= 8);
    for (unsigned j=y; j<y+h; ++j) memset(&screen[j][x],p,w);
}
static void verify(const wf_t *s, unsigned width, unsigned height)
{
    W=width; H=height;
    memset(screen,255,sizeof screen);
    assert(wf_spectrum(s,W,H,fill,NULL));
    for (unsigned x=0;x<W;++x) {
        unsigned b=((x+1u)*WF_BINS-1u)/W;
        uint8_t p=wf_pixel(s,0,b);
        unsigned h=p ? 1u+((unsigned)p-1u)*(H-1u)/14u : 0;
        for(unsigned y=0;y<H;++y) {
            uint8_t expected=!h || y<H-h ? 0 : y==H-h ? 8 : wf_display_level(p);
            assert(screen[y][x]==expected);
        }
    }
}
int main(void)
{
    wf_t s;
    assert(wf_reset(&s,145000000,12500));
    verify(&s,240,80);
    for(unsigned b=0;b<WF_BINS;++b)
        wf_sample(&s,wf_frequency(&s),b==0?-150:b==1?-30:-90,b!=2);
    verify(&s,240,80); verify(&s,233,79); verify(&s,1,1); verify(&s,320,320);
    assert(wf_display_level(0)==0 && wf_display_level(1)==1 && wf_display_level(15)==7);
    assert(!wf_spectrum(&s,0,80,fill,NULL));
    assert(!wf_spectrum(&s,240,321,fill,NULL));
    printf("spectrum tests passed; state %zu bytes\n",sizeof s);
    return 0;
}
#endif
