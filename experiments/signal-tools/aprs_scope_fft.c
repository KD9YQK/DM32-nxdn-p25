/* SPDX-License-Identifier: GPL-3.0-or-later */
/* UI-task-only snapshot FFT. 256 consecutive PCM samples; packed 64 bins,
 * two positive-frequency FFT bins per display bin. Not continuous capture. */
#include "audio_fft.c"
#define SCOPE_FFT_BINS 64u
#define SCOPE_FFT_BYTES 32u
static af_fft_t scope_fft;
static void scope_fft_row(const int16_t pcm[AF_N], uint8_t row[SCOPE_FFT_BYTES])
{
    af_load(&scope_fft,pcm,true);
    af_transform(&scope_fft);
    for(unsigned b=0;b<SCOPE_FFT_BINS;++b){
        uint32_t p=af_power(&scope_fft,2u*b+1u),q=af_power(&scope_fft,2u*b+2u);
        if(q>p)p=q;
        uint8_t level=0;
        while(p>=64u && level<7u){p>>=2;++level;}
        if(!(b&1u))row[b/2u]=level;
        else row[b/2u]|=(uint8_t)(level<<4);
    }
}
static uint8_t scope_fft_pixel(const uint8_t row[SCOPE_FFT_BYTES],unsigned b)
{
    return b<SCOPE_FFT_BINS?(uint8_t)((row[b/2u]>>((b&1u)*4u))&15u):0;
}
#ifdef AF_SCOPE_SELFTEST
#include <assert.h>
#include <math.h>
#include <stdio.h>
int main(void){int16_t pcm[AF_N]={0};uint8_t row[SCOPE_FFT_BYTES];
    scope_fft_row(pcm,row);for(unsigned b=0;b<64;++b)assert(scope_fft_pixel(row,b)==0);
    for(unsigned k=1;k<=128;++k){
        for(unsigned i=0;i<AF_N;++i)pcm[i]=(int16_t)lround(1000*cos(6.283185307179586*k*i/AF_N));
        scope_fft_row(pcm,row);unsigned b=(k-1)/2;uint8_t p=scope_fft_pixel(row,b);assert(p>=4);
        for(unsigned j=0;j<64;++j)assert(scope_fft_pixel(row,j)<=p);
    }
    assert(!scope_fft_pixel(row,64));
    printf("APRS scope: 128 tone bins and silence passed; FFT workspace %zu B; packed row %zu B\n",sizeof scope_fft,sizeof row);return 0;
}
#endif
