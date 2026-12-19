/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Experimental 256-point real audio FFT, Q15, no heap or floating point.
 * One right shift per stage; output is normalized by 256. Input is PCM16.
 * Caller owns state and must serialize capture and FFT processing. */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#define AF_N 256u
typedef struct { int16_t re[AF_N], im[AF_N]; } af_fft_t;
static const int16_t af_sin[65] = {0, 804, 1608, 2410, 3212, 4011, 4808, 5602, 6393, 7179, 7962, 8739, 9512, 10278, 11039, 11793, 12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530, 18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594, 23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790, 27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956, 30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971, 32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757, 32767};
static int32_t sin_q15(unsigned p)
{
    p &= 255u;
    unsigned k = p & 63u;
    if (p & 64u) k = 64u-k;
    return (p & 128u) ? -af_sin[k] : af_sin[k];
}
static int16_t sat16(int32_t n)
{
    return n > 32767 ? 32767 : n < -32768 ? -32768 : (int16_t)n;
}
/* Optional Hann window (reusing quarter-wave sin LUT) for cleaner sidelobes. */
void af_load(af_fft_t *f, const int16_t *pcm, bool window)
{
    for (unsigned i=0;i<AF_N;++i) {
        if (window) {
            int32_t w = (32767 - sin_q15(i + 64u)) >> 1; /* 0..32767 */
            f->re[i] = (int16_t)(((int32_t)pcm[i] * w) >> 15);
        } else {
            f->re[i] = pcm[i];
        }
        f->im[i] = 0;
    }
}
void af_transform(af_fft_t *f)
{
    for (unsigned i=1,j=0;i<AF_N;++i) {
        unsigned bit=AF_N/2;
        for (;j&bit;bit>>=1) j^=bit;
        j^=bit;
        if (i<j) { int16_t t=f->re[i]; f->re[i]=f->re[j]; f->re[j]=t;
                   t=f->im[i]; f->im[i]=f->im[j]; f->im[j]=t; }
    }
    for (unsigned len=2;len<=AF_N;len*=2) {
        unsigned half=len/2, stride=AF_N/len;
        for (unsigned j=0;j<half;++j) {
            int32_t c=sin_q15(j*stride+64u), s=-sin_q15(j*stride);
            for (unsigned a=j;a<AF_N;a+=len) {
                unsigned b=a+half;
                int32_t br=f->re[b], bi=f->im[b];
                /* Scale individual products before addition to avoid overflow. */
                int32_t tr=(br*c)/32768-(bi*s)/32768;
                int32_t ti=(br*s)/32768+(bi*c)/32768;
                int32_t ar=f->re[a], ai=f->im[a];
                f->re[a]=sat16((ar+tr)/2); f->im[a]=sat16((ai+ti)/2);
                f->re[b]=sat16((ar-tr)/2); f->im[b]=sat16((ai-ti)/2);
            }
        }
    }
}
uint32_t af_power(const af_fft_t *f,unsigned bin)
{
    if (bin>AF_N/2) return 0;
    int32_t r=f->re[bin], i=f->im[bin];
    return (uint32_t)(r*r)+(uint32_t)(i*i);
}
#ifdef AF_SELFTEST
#include <assert.h>
#include <math.h>
#include <stdio.h>
static unsigned peak(const af_fft_t *f)
{
    unsigned p=1;
    for(unsigned b=2;b<128;++b) if(af_power(f,b)>af_power(f,p)) p=b;
    return p;
}
int main(void)
{
    af_fft_t f; int16_t pcm[AF_N];
    for(unsigned i=0;i<AF_N;++i) pcm[i]=0;
    af_load(&f,pcm,false); af_transform(&f);
    for(unsigned b=0;b<=128;++b) assert(af_power(&f,b)==0);
    for(unsigned k=1;k<128;++k) {
        for(unsigned i=0;i<AF_N;++i) pcm[i]=(int16_t)lround(26000*sin(6.283185307179586*k*i/AF_N));
        af_load(&f,pcm,false); af_transform(&f);
        assert(peak(&f)==k); assert(af_power(&f,k)>165000000u && af_power(&f,k)<172000000u);
        af_load(&f,pcm,true); af_transform(&f); assert(peak(&f)==k);
    }
    for(unsigned i=0;i<AF_N;++i) pcm[i]=(int16_t)lround(18000*sin(6.283185307179586*22*i/AF_N)+9000*sin(6.283185307179586*39*i/AF_N));
    af_load(&f,pcm,false); af_transform(&f); assert(peak(&f)==22); assert(af_power(&f,39)>19000000u);
    for(unsigned i=0;i<AF_N;++i) pcm[i]=i%2 ? 32767 : -32768;
    af_load(&f,pcm,false); af_transform(&f); assert(af_power(&f,128)>1000000000u);
    assert(af_power(&f,129)==0);
    printf("FFT tests passed: 127 single-tone bins, windowed/unwindowed, dual tone, silence, full-scale Nyquist; state %zu B\n",sizeof f);
    return 0;
}
#endif
