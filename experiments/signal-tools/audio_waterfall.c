/* SPDX-License-Identifier: GPL-3.0-or-later */
/* 8 kHz PCM audio waterfall, 64 pairs of FFT bins, four blocks per row.
 * Experimental single translation unit; share headers before firmware linking.
 * Audio task must serialize feed/gap/reset with readers. No RF ownership. */
#include "audio_fft.c"
#include "waterfall_core.c"

enum { AW_BLOCKS = 4, AW_RATE = 8000 };
typedef struct {
    af_fft_t fft;
    wf_t view; /* reuse packed history + pending row; RF raster fields unused */
    uint16_t samples;
    uint8_t blocks;
} aw_t;

void aw_reset(aw_t *s) { __builtin_memset(s, 0, sizeof *s); }

/* Relative FFT power, not calibrated dBm. Level zero is a missing row;
 * valid silence is 1, every doubling of amplitude adds roughly one level. */
static uint8_t aw_level(uint32_t p)
{
    unsigned l = 1;
    while (p >= 4u && l < 15u) { p >>= 2; ++l; }
    return (uint8_t)l;
}
static void aw_append(aw_t *s)
{
    wf_t *w = &s->view;
    __builtin_memcpy(w->history[w->next], w->pending, WF_ROW_BYTES);
    w->next = (uint8_t)((w->next + 1u) % WF_ROWS);
    if (w->count < WF_ROWS) ++w->count;
    __builtin_memset(w->pending, 0, WF_ROW_BYTES);
    s->samples = s->blocks = 0;
}
/* Discontinuity: discard partial block and peak row, append one gap marker.
 * One marker represents a gap of unknown duration, not a timestamp. */
void aw_gap(aw_t *s)
{
    __builtin_memset(s->view.pending, 0, WF_ROW_BYTES);
    aw_append(s);
}
/* Feed one signed PCM sample; true means a fresh history row is ready.
 * Window in-place, avoiding a separate PCM buffer. Bin b represents FFT
 * bins 2*b+1 and 2*b+2, at 31.25 Hz spacing (DC excluded). */
bool aw_feed(aw_t *s, int16_t pcm)
{
    unsigned i = s->samples;
    unsigned gain = i < 128u ? i : 255u-i;
    s->fft.re[i] = (int16_t)((int32_t)pcm*(int32_t)gain/127);
    s->fft.im[i] = 0;
    if (++s->samples < AF_N) return false;
    s->samples = 0;
    af_transform(&s->fft);
    for (unsigned b=0;b<WF_BINS;++b) {
        uint32_t p=af_power(&s->fft,2u*b+1u), q=af_power(&s->fft,2u*b+2u);
        uint8_t l=aw_level(p>q?p:q);
        unsigned shift=(b&1u)*4u;
        uint8_t *v=&s->view.pending[b/2u];
        if(l>((*v>>shift)&15u)) *v=(uint8_t)((*v&~(15u<<shift))|(l<<shift));
    }
    if (++s->blocks < AW_BLOCKS) return false;
    aw_append(s);
    return true;
}
#ifdef AW_SELFTEST
#include <assert.h>
#include <math.h>
#include <stdio.h>
static void block(aw_t *s,unsigned k,int amp,bool row)
{
    for(unsigned i=0;i<AF_N;++i) {
        int16_t x=(int16_t)lround(amp*cos(6.283185307179586*k*i/AF_N));
        assert(aw_feed(s,x)==(row && i==AF_N-1u));
    }
}
int main(void)
{
    aw_t s; aw_reset(&s);
    for(unsigned k=1;k<=128;++k) {
        for(unsigned n=0;n<AW_BLOCKS;++n) block(&s,k,24000,n==AW_BLOCKS-1u);
        unsigned b=(k-1u)/2u;
        uint8_t peak=wf_pixel(&s.view,0,b); assert(peak>=13);
        for(unsigned j=0;j<WF_BINS;++j) assert(wf_pixel(&s.view,0,j)<=peak);
    }
    assert(s.view.count==WF_ROWS && s.view.next==0);
    /* Pool a brief tone across a row containing three silent blocks. */
    block(&s,32,24000,false);
    for(unsigned n=1;n<AW_BLOCKS;++n) block(&s,0,0,n==AW_BLOCKS-1u);
    assert(wf_pixel(&s.view,0,15)>=13);
    for(unsigned n=0;n<AW_BLOCKS;++n) block(&s,0,0,n==AW_BLOCKS-1u);
    for(unsigned b=0;b<WF_BINS;++b) assert(wf_pixel(&s.view,0,b)==1);
    block(&s,80,24000,false);
    for(unsigned n=0;n<33;++n) assert(!aw_feed(&s,1234));
    aw_gap(&s);
    assert(!s.samples && !s.blocks);
    for(unsigned b=0;b<WF_BINS;++b) assert(wf_pixel(&s.view,0,b)==0);
    for(unsigned n=0;n<AW_BLOCKS;++n) block(&s,0,0,n==AW_BLOCKS-1u);
    assert(wf_pixel(&s.view,0,39)==1 && wf_pixel(&s.view,1,39)==0);
    printf("Audio waterfall: 128 tone bins, peak pooling, silence, gap and rollover tests passed; state %zu B\n",sizeof s);
    return 0;
}
#endif
