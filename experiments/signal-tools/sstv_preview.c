/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Robot36 preview: 240x240 decoded samples -> 120x90 (4:3), 4-bit color.
 * Single-owner storage; a UI must copy rows under task synchronization.
 * No framebuffer or display hardware access. Missing rows remain invalid. */
#include <stdint.h>
#include <stdbool.h>
enum { SP_W=120, SP_H=90, SP_STRIDE=SP_W/2 };
typedef struct {
    uint8_t pixel[SP_H][SP_STRIDE];
    uint8_t valid[(SP_H+7)/8];
    uint8_t count;
} sp_t;
static const uint16_t sp_palette[16]={
    0x0000,0x4208,0x8410,0xc618,0xffff,0xf800,0x07e0,0x001f,
    0xffe0,0x07ff,0xf81f,0x8000,0x0400,0x0010,0xfd20,0x8200
};
uint16_t sp_color(unsigned index){return index<16?sp_palette[index]:0;}
static unsigned sp_quant(uint16_t c)
{
    int r=(c>>11)&31,g=(c>>5)&63,b=c&31;
    unsigned best=UINT32_MAX,index=0;
    for(unsigned i=0;i<16;++i){
        uint16_t p=sp_palette[i];
        int dr=r-((p>>11)&31),dg=g-((p>>5)&63),db=b-(p&31);
        unsigned err=(unsigned)(4*dr*dr+dg*dg+4*db*db);
        if(err<best){best=err;index=i;}
    }
    return index;
}
void sp_reset(sp_t *s){*s=(sp_t){0};}
/* Compatible with r36_pixel_t. Sample each destination cell at its center.
 * r36_line emits complete rows in order, with x increasing from 0 to 239. */
void sp_pixel(void *ctx,unsigned x,unsigned y,uint16_t c)
{
    sp_t *s=ctx;
    if(!s||x>=240||y>=240||!(x&1u))return;
    unsigned oy=y*SP_H/240u;
    if(y!=(2u*oy+1u)*240u/(2u*SP_H))return;
    unsigned ox=x/2u,shift=(ox&1u)*4u;
    uint8_t *p=&s->pixel[oy][ox/2u];
    *p=(uint8_t)((*p&~(15u<<shift))|(sp_quant(c)<<shift));
    if(ox==SP_W-1u){
        uint8_t mask=(uint8_t)(1u<<(oy&7u));
        if(!(s->valid[oy/8u]&mask)){s->valid[oy/8u]|=mask;++s->count;}
    }
}
bool sp_row(const sp_t *s,unsigned y,uint8_t out[SP_STRIDE])
{
    if(!s||!out||y>=SP_H||!(s->valid[y/8u]&(1u<<(y&7u))))return false;
    __builtin_memcpy(out,s->pixel[y],SP_STRIDE);return true;
}
#ifdef SP_SELFTEST
#include <assert.h>
#include <stdio.h>
int main(void){sp_t s;uint8_t row[SP_STRIDE];sp_reset(&s);
    assert(sizeof s==5413);assert(!sp_row(&s,0,row));
    for(unsigned i=0;i<16;++i)assert(sp_quant(sp_color(i))==i);
    for(unsigned y=0;y<240;++y)for(unsigned x=0;x<240;++x)
        sp_pixel(&s,x,y,sp_color((x/2+y)%16));
    assert(s.count==90);
    for(unsigned y=0;y<90;++y){assert(sp_row(&s,y,row));
        unsigned sy=(2*y+1)*240/(2*90);
        for(unsigned x=0;x<120;++x)assert(((row[x/2]>>((x&1)*4))&15)==(x+sy)%16);}
    sp_reset(&s);
    for(unsigned y=0;y<240;++y)if(y!=4)for(unsigned x=0;x<240;++x)sp_pixel(&s,x,y,0xffff);
    assert(s.count==89&&!sp_row(&s,1,row)&&sp_row(&s,0,row));
    assert(!sp_row(&s,90,row)&&!sp_row(&s,0,0));
    sp_pixel(&s,240,0,0);sp_pixel(&s,0,240,0);assert(s.count==89);
    printf("SSTV preview: 10800 pixels, 16 palette colors, missing row and bounds checks; %zu B state\n",sizeof s);return 0;}
#endif
