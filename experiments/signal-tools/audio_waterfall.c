/* SPDX-License-Identifier: GPL-3.0-or-later */
/* 8 kHz PCM audio waterfall, 64 pairs of FFT bins, two blocks per row.
 * Experimental single translation unit; share headers before firmware linking.
 * Audio task must serialize feed/gap/reset with readers. No RF ownership. */
#include "audio_fft.c"
#include "waterfall_core.c"

enum { AW_BLOCKS = 2, AW_RATE = 8000 };
typedef struct {
    af_fft_t fft;
    wf_t view; /* reuse packed history + pending row; RF raster fields unused */
    uint16_t samples;
    uint8_t blocks;
} aw_t;

void aw_reset(aw_t *s) { __builtin_memset(s, 0, sizeof *s); }

/* Relative PCM power, not calibrated RF dBm. Silence and very small
 * quantization residue are black. Keep the top end for strong audio. */
static uint8_t aw_level(uint32_t p)
{
    unsigned l = 1;
    while (p >= 4u && l < 15u) { p >>= 2; ++l; }
    return l <= 4u ? 0u : (uint8_t)((l-4u)*15u/11u);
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
/* Compact native radio adapter: FFT scratch and one packed row only.
 * LCD owns its history; do not duplicate it inside radio-view snapshots.
 * Sequence counts rows modulo 256. Zero row marks discontinuity. */
typedef struct {
    af_fft_t fft;
    uint8_t row[32],pending[32],seq;
    uint16_t samples;
    uint8_t blocks;
} aw_live_t;
void aw_live_reset(aw_live_t *s)
{
    __builtin_memset(s,0,sizeof *s);
}
void aw_live_gap(aw_live_t *s)
{
    s->samples=s->blocks=0;
    __builtin_memset(s->row,0,sizeof s->row);
    __builtin_memset(s->pending,0,sizeof s->pending);
    ++s->seq;
}
bool aw_live_feed(aw_live_t *s,int16_t pcm)
{
    unsigned i=s->samples,gain=i<128u?i:255u-i;
    s->fft.re[i]=(int16_t)((int32_t)pcm*(int32_t)gain/127);
    s->fft.im[i]=0;
    if(++s->samples<AF_N)return false;
    s->samples=0;af_transform(&s->fft);
    for(unsigned b=0;b<64u;++b){
        uint32_t p=af_power(&s->fft,2u*b+1u),q=af_power(&s->fft,2u*b+2u);
        unsigned l=aw_level(p>q?p:q),shift=(b&1u)*4u;
        uint8_t *v=&s->pending[b/2u];
        if(l>((*v>>shift)&15u))*v=(uint8_t)((*v&~(15u<<shift))|(l<<shift));
    }
    if(++s->blocks<AW_BLOCKS)return false;
    __builtin_memcpy(s->row,s->pending,sizeof s->row);
    __builtin_memset(s->pending,0,sizeof s->pending);
    s->blocks=0;++s->seq;return true;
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
        uint8_t peak=wf_pixel(&s.view,0,b); assert(peak>=12);
        for(unsigned j=0;j<WF_BINS;++j) assert(wf_pixel(&s.view,0,j)<=peak);
    }
    assert(s.view.count==WF_ROWS && s.view.next==0);
    /* Pool a brief tone across a row containing a silent block. */
    block(&s,32,24000,false);
    for(unsigned n=1;n<AW_BLOCKS;++n) block(&s,0,0,n==AW_BLOCKS-1u);
    assert(wf_pixel(&s.view,0,15)>=12);
    for(unsigned n=0;n<AW_BLOCKS;++n) block(&s,0,0,n==AW_BLOCKS-1u);
    for(unsigned b=0;b<WF_BINS;++b) assert(wf_pixel(&s.view,0,b)==0);
    block(&s,80,24000,false);
    for(unsigned n=0;n<33;++n) assert(!aw_feed(&s,1234));
    aw_gap(&s);
    assert(!s.samples && !s.blocks);
    for(unsigned b=0;b<WF_BINS;++b) assert(wf_pixel(&s.view,0,b)==0);
    for(unsigned n=0;n<AW_BLOCKS;++n) block(&s,0,0,n==AW_BLOCKS-1u);
    assert(wf_pixel(&s.view,0,39)==0 && wf_pixel(&s.view,1,39)==0);
    /* The native row publisher must match the original history exactly. */
    aw_live_t live;aw_live_reset(&live);aw_reset(&s);
    for(unsigned k=1;k<=128;++k){
        for(unsigned j=0;j<AF_N*AW_BLOCKS;++j){
            int16_t x=(int16_t)lround(24000*cos(6.283185307179586*k*j/AF_N));
            bool a=aw_feed(&s,x),b=aw_live_feed(&live,x);
            assert(a==b);
            if(a)for(unsigned bin=0;bin<64u;++bin)
                assert(wf_pixel(&s.view,0,bin)==((live.row[bin/2u]>>((bin&1u)*4u))&15u));
        }
    }
    assert(live.seq==128u);
    for(unsigned i=0;i<300u;++i){aw_feed(&s,1234);aw_live_feed(&live,1234);}
    aw_gap(&s);aw_live_gap(&live);
    assert(live.seq==129u&&!live.samples&&!live.blocks);
    for(unsigned i=0;i<32u;++i)assert(!live.row[i]&&!live.pending[i]);
    assert(sizeof(aw_live_t)+900u<sizeof(aw_t));
    printf("Audio waterfall: 128 tone bins, peak pooling, silence, gap and rollover tests passed; state %zu B\n",sizeof s);
    return 0;
}
#endif
