/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Experimental renderer: no second framebuffer, no RF or UI ownership. */
#include "waterfall_sweep.c"

/* Callback uses half-open rectangles in screen coordinates and a palette level. */
typedef void (*wf_fill_t)(void *, unsigned, unsigned, unsigned, unsigned, uint8_t);

/* Draw one logical history row at any screen age. With an LCD scroll
 * region the caller can move existing pixels and paint just the new row.
 * Full redraw remains the fallback when hardware scrolling is unavailable. */
bool wf_render_row(const wf_t *w,unsigned age,unsigned width,unsigned height,
                   wf_fill_t fill,void *ctx)
{
    if(!w||!fill||age>=WF_ROWS||!width||!height||width>320||height>320)
        return false;
    unsigned y0=age*height/WF_ROWS,y1=(age+1u)*height/WF_ROWS;
    if(y0==y1)return true;
    unsigned start=0;
    uint8_t prev=wf_pixel(w,age,0);
    for(unsigned b=1;b<=WF_BINS;++b){
        uint8_t next=b<WF_BINS?wf_pixel(w,age,b):255;
        if(next==prev)continue;
        unsigned x0=start*width/WF_BINS,x1=b*width/WF_BINS;
        if(x1>x0)fill(ctx,x0,y0,x1-x0,y1-y0,prev);
        start=b;prev=next;
    }
    return true;
}

/* Newest sweep at top. All pixels in the requested rectangle are covered.
 * The UI must draw from a stable snapshot or serialize with the producer. */
bool wf_render(const wf_t *w, unsigned width, unsigned height,
               wf_fill_t fill, void *ctx)
{
    if (!w || !fill || !width || !height || width > 320 || height > 320)
        return false;
    for(unsigned age=0;age<WF_ROWS;++age)
        if(!wf_render_row(w,age,width,height,fill,ctx))return false;
    return true;
}

#ifdef WF_RENDER_SELFTEST
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint8_t screen[320][320];
static unsigned W, H, calls;
static void paint(void *ctx, unsigned x, unsigned y, unsigned w, unsigned h, uint8_t p)
{
    (void)ctx;
    assert(w && h && x+w <= W && y+h <= H && p <= 15);
    ++calls;
    for (unsigned j=y; j<y+h; ++j)
        for (unsigned i=x; i<x+w; ++i) {
            assert(screen[j][i] == 255);
            screen[j][i] = p;
        }
}
static unsigned verify(const wf_t *s, unsigned w, unsigned h)
{
    W=w; H=h; calls=0;
    memset(screen,255,sizeof screen);
    assert(wf_render(s,w,h,paint,NULL));
    for(unsigned y=0;y<h;++y)
        for(unsigned x=0;x<w;++x) {
            unsigned a=((y+1u)*WF_ROWS-1u)/h;
            unsigned b=((x+1u)*WF_BINS-1u)/w;
            assert(screen[y][x]==wf_pixel(s,a,b));
        }
    return calls;
}
int main(void)
{
    wf_t s;
    assert(wf_reset(&s,145000000,12500));
    assert(verify(&s,240,128)==32);
    for(unsigned a=0;a<WF_ROWS+1u;++a)
        for(unsigned b=0;b<WF_BINS;++b)
            wf_sample(&s,wf_frequency(&s),a%2 ? -30 : -90,b>=16 && b<48);
    unsigned n=verify(&s,240,128);
    assert(n==96);
    assert(screen[0][60]==8 && screen[4][60]==15);
    W=240;H=128;calls=0;
    memset(screen,255,sizeof screen);
    assert(wf_render_row(&s,0,W,H,paint,NULL));
    assert(calls==3);
    for(unsigned y=0;y<H;++y)for(unsigned x=0;x<W;++x)
        assert(screen[y][x]==(y<4?wf_pixel(&s,0,((x+1u)*WF_BINS-1u)/W):255));
    assert(!wf_render_row(&s,WF_ROWS,W,H,paint,NULL));
    assert(!wf_render_row(&s,0,0,H,paint,NULL));
    verify(&s,233,117); verify(&s,1,1); verify(&s,320,320);
    assert(!wf_render(&s,321,128,paint,NULL));
    assert(!wf_render(&s,0,128,paint,NULL));
    printf("render tests passed; 240x128: %u rectangles; persistent state %zu bytes\n",n,sizeof s);
    return 0;
}
#endif
