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

/* Relative PCM power, not calibrated RF dBm. Calibrated to real radio tap
 * levels (~50..6000 peak): 3 dB per step from p=64 (~amp 32) to red at ~amp 4000. */
static uint8_t aw_level(uint32_t p)
{
    unsigned l = 0;
    while (p >= 64u && l < 15u) { p >>= 1; ++l; }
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
    int32_t w = (32767 - sin_q15(i + 64u)) >> 1; /* Hann window via LUT */
    s->fft.re[i] = (int16_t)(((int32_t)pcm * w) >> 15);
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
/* Compact native radio adapter: FFT scratch, 128-sample overlap buffer, and
 * one packed row. 50% overlap runs a full 256-pt Hann FFT every 128 samples
 * (16 ms = 62.5 rows/s at 8 kHz) with no loss in 31.25 Hz bin resolution.
 * 96 real FFT bins (bins 1..96 = 31 Hz..3.0 kHz) packed in 48 bytes. */
typedef struct {
    af_fft_t fft;
    int16_t hist[AF_N];
    uint8_t row[48],pending[48],seq;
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
    __builtin_memset(s->hist,0,sizeof s->hist);
    __builtin_memset(s->row,0,sizeof s->row);
    __builtin_memset(s->pending,0,sizeof s->pending);
    ++s->seq;
}
bool aw_live_feed(aw_live_t *s,int16_t pcm)
{
    s->hist[s->samples++]=pcm;
    if(s->samples<AF_N)return false;
    for(unsigned i=0;i<AF_N;++i){
        int32_t w=(32767-sin_q15(i+64u))>>1; /* Hann window via LUT */
        s->fft.re[i]=(int16_t)(((int32_t)s->hist[i]*w)>>15);
        s->fft.im[i]=0;
    }
    /* 50% overlap: retain newest 128 samples for next FFT in 16 ms. */
    __builtin_memmove(s->hist,s->hist+AF_N/2u,(AF_N/2u)*sizeof(int16_t));
    s->samples=AF_N/2u;
    af_transform(&s->fft);
    for(unsigned b=0;b<96u;++b){
        uint32_t p=af_power(&s->fft,b+1u);
        unsigned l=aw_level(p),shift=(b&1u)*4u;
        uint8_t *v=&s->pending[b/2u];
        if(l>((*v>>shift)&15u))*v=(uint8_t)((*v&~(15u<<shift))|(l<<shift));
    }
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
    /* The native 96-bin (31.25 Hz, 0..3 kHz) 50%-overlap publisher emits
     * after the first 256 samples, then every 128 samples (62.5 rows/s). */
    aw_live_t live;aw_live_reset(&live);
    unsigned emitted=0;
    for(unsigned k=1;k<=96;++k){
        for(unsigned j=0;j<AF_N;++j){
            int16_t x=(int16_t)lround(24000*cos(6.283185307179586*k*j/AF_N));
            if(aw_live_feed(&live,x)){
                ++emitted;
                unsigned bin=k-1u;
                unsigned peak=((live.row[bin/2u]>>((bin&1u)*4u))&15u);
                assert(peak>=11u);
            }
        }
    }
    assert(emitted==191u && live.seq==191u);
    for(unsigned i=0;i<100u;++i) aw_live_feed(&live,1234);
    aw_live_gap(&live);
    assert(live.seq==192u&&!live.samples&&!live.blocks);
    for(unsigned i=0;i<48u;++i)assert(!live.row[i]&&!live.pending[i]);
    assert(sizeof(aw_live_t)<sizeof(aw_t));
    printf("Audio waterfall: 128 tone bins, peak pooling, silence, gap and rollover tests passed; state %zu B\n",sizeof s);
    return 0;
}
#endif
