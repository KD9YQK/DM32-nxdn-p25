/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Robot36 scanline reconstruction from demodulated frequency samples at 8 kHz.
 * Caller aligns sample zero to the 9 ms sync start and delivers 1200 samples.
 * Output is 240x240 RGB565 (320x240 source horizontally reduced).
 * No PCM-to-frequency estimator or line timing recovery in this component. */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
enum { R36_W=240, R36_H=240, R36_C=120, R36_N=1200 };
typedef struct {
    uint8_t y[2][R36_W], cr[R36_C], cb[R36_C];
    uint16_t line;
    bool even_ready;
} r36_t;
typedef void (*r36_pixel_t)(void *,unsigned,unsigned,uint16_t);
static uint8_t intensity(unsigned hz)
{
    if(hz<=1500) return 0;
    if(hz>=2300) return 255;
    return (uint8_t)(((hz-1500)*255u+400u)/800u);
}
static unsigned clamp(int x) {return x<0?0u:x>255?255u:(unsigned)x;}
/* Full-range YCbCr, signed centered chroma; approximate BT.601. */
static uint16_t rgb(unsigned y,unsigned cb,unsigned cr)
{
    int b=(int)cb-128,r=(int)cr-128;
    unsigned R=clamp((int)y+359*r/256),G=clamp((int)y-(88*b+183*r)/256),B=clamp((int)y+454*b/256);
    return (uint16_t)(((R&248u)<<8)|((G&252u)<<3)|(B>>3));
}
static bool near(const uint16_t *p,unsigned start,unsigned count,unsigned hz)
{
    unsigned good=0;
    for(unsigned i=0;i<count;++i){unsigned v=p[start+i];if(v+100u>=hz && v<=hz+100u)++good;}
    return good*4u>=count*3u;
}
/* The caller supplies the line number from the timing layer. Lost or invalid
 * lines cannot accidentally borrow color data from a different pair. */
bool r36_line(r36_t *s,unsigned line,const uint16_t hz[R36_N],r36_pixel_t draw,void *ctx)
{
    if(!s||!hz||!draw||line>=R36_H)return false;
    unsigned odd=line&1u;
    if(!near(hz,12,48,1200)||!near(hz,808,20,odd?2300:1500)) {s->even_ready=false;return false;}
    if(!odd)s->even_ready=false;
    for(unsigned x=0;x<R36_W;++x)s->y[odd][x]=intensity(hz[96+(2*x+1)*704u/(2*R36_W)]);
    uint8_t *ch=odd?s->cb:s->cr;
    for(unsigned x=0;x<R36_C;++x)ch[x]=intensity(hz[848+(2*x+1)*352u/(2*R36_C)]);
    if(!odd){s->line=(uint16_t)line;s->even_ready=true;return true;}
    if(!s->even_ready||s->line+1u!=line){s->even_ready=false;return false;}
    for(unsigned row=0;row<2;++row)for(unsigned x=0;x<R36_W;++x)
        draw(ctx,x,line-1u+row,rgb(s->y[row][x],s->cb[x/2],s->cr[x/2]));
    s->even_ready=false;return true;
}
#ifdef R36_SELFTEST
#include <assert.h>
#include <stdio.h>
static unsigned pixels; static uint16_t image[240][240];
static void draw(void *ctx,unsigned x,unsigned y,uint16_t c){(void)ctx;assert(x<240&&y<240);image[y][x]=c;++pixels;}
static unsigned tone(unsigned v){return 1500+(v*800u+127u)/255u;}
static void line(uint16_t *p,unsigned odd,unsigned y,unsigned c){
    for(unsigned i=0;i<1200;++i)p[i]=(uint16_t)(i<72?1200:i<96?1500:i<800?tone(y):i<836?(odd?2300:1500):i<848?1900:tone(c));
}
int main(void){r36_t s={0};uint16_t p[1200];
    assert(rgb(0,128,128)==0);assert(rgb(255,128,128)==0xffff);
    assert((rgb(76,85,255)&0xf800)==0xf800);assert((rgb(29,255,107)&31)==31);
    for(unsigned y=0;y<240;++y){line(p,y&1u,y,128);assert(r36_line(&s,y,p,draw,0));}
    assert(pixels==240u*240u);
    for(unsigned y=0;y<240;++y)for(unsigned x=0;x<240;++x)assert(image[y][x]==rgb(y,128,128));
    pixels=0;line(p,0,76,255);assert(r36_line(&s,0,p,draw,0));line(p,1,76,85);assert(r36_line(&s,1,p,draw,0));assert(pixels==480);assert(image[0][0]==rgb(76,85,255));
    line(p,0,50,128);assert(r36_line(&s,2,p,draw,0));line(p,1,50,128);assert(!r36_line(&s,5,p,draw,0));assert(pixels==480);
    line(p,0,50,128);p[20]=1900;assert(r36_line(&s,6,p,draw,0));line(p,1,50,128);for(unsigned i=808;i<828;++i)p[i]=1500;assert(!r36_line(&s,7,p,draw,0));
    assert(!r36_line(&s,240,p,draw,0));assert(pixels==480);
    printf("Robot36: 57600 grayscale pixels, color pair, invalid sync/pair tests passed; state %zu B, caller input %zu B\n",sizeof s,sizeof p);return 0;}
#endif
