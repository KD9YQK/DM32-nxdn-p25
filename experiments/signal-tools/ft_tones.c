/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Experimental FT8/FT4/FT2 symbol-energy bank. 8 kHz PCM16; externally
 * aligned symbol windows and Q20 coefficients (2*cos(2*pi*f/8000)).
 * No frame search, GFSK matched filtering, LDPC or message unpacking yet. */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#define FT_MAX 8u
#define FT_Q 1048576
#define FT_COEF_LIMIT 2070000

typedef enum { FT_MODE_8, FT_MODE_4, FT_MODE_2 } ft_mode_t;
typedef struct {
    int32_t c[FT_MAX], a[FT_MAX], b[FT_MAX];
    uint16_t n, length;
    uint8_t tones;
} ft_bank_t;

bool ft_init(ft_bank_t *s, ft_mode_t mode, const int32_t *coef)
{
    if (!s || !coef || (mode != FT_MODE_8 && mode != FT_MODE_4 && mode != FT_MODE_2)) return false;
    unsigned tones=mode==FT_MODE_8?8u:4u;
    for(unsigned i=0;i<tones;++i)
        if(coef[i]<-FT_COEF_LIMIT || coef[i]>FT_COEF_LIMIT) return false;
    for(unsigned i=0;i<FT_MAX;++i) {s->a[i]=s->b[i]=0; s->c[i]=i<tones?coef[i]:0;}
    s->n=0; s->tones=(uint8_t)tones;
    s->length=mode==FT_MODE_8?1280u:mode==FT_MODE_4?384u:192u;
    return true;
}

/* Caller supplies output storage for 8 bins. Reset state on a stream gap.
 * Input scaling bounds recurrence; split cross-product avoids int64 overflow. */
bool ft_feed(ft_bank_t *s, int16_t pcm, uint64_t out[FT_MAX])
{
    if(!s || !out || !s->length) return false;
    int32_t x=pcm/64;
    for(unsigned k=0;k<s->tones;++k) {
        int32_t v=x+(int32_t)((int64_t)s->c[k]*s->a[k]/FT_Q)-s->b[k];
        s->b[k]=s->a[k]; s->a[k]=v;
    }
    if(++s->n<s->length) return false;
    for(unsigned k=0;k<FT_MAX;++k) {
        int64_t a=s->a[k],b=s->b[k];
        int64_t p=a*a+b*b-((a*s->c[k])/FT_Q)*b;
        out[k]=p>0?(uint64_t)p:0;
        s->a[k]=s->b[k]=0;
    }
    s->n=0;
    return true;
}
#ifdef FT_SELFTEST
#include <assert.h>
#include <math.h>
#include <stdio.h>
static uint32_t rng=1;
static int noise(void) {rng=rng*1664525u+1013904223u;return (int)(rng>>16)-32768;}
int main(void)
{
    const double pi=3.141592653589793;
    const unsigned lengths[]={1280,384,192};
    unsigned cases=0;
    for(unsigned m=0;m<3;++m) {
        unsigned tones=m==0?8:4,n=lengths[m]; double spacing=8000.0/n;
        for(unsigned base=300;base<=2700;base+=400) {
            int32_t c[8]={0}; ft_bank_t s; uint64_t p[8];
            for(unsigned k=0;k<tones;++k) c[k]=(int32_t)lround(2*cos(2*pi*(base+k*spacing)/8000)*FT_Q);
            assert(ft_init(&s,(ft_mode_t)m,c));
            for(unsigned k=0;k<tones;++k) for(int offset=-1;offset<=1;++offset) for(unsigned phase=0;phase<4;++phase) {
                for(unsigned i=0;i<n;++i) {
                    double f=base+(k+offset/8.0)*spacing;
                    int16_t x=(int16_t)(lround(6000*sin(2*pi*f*i/8000+phase*pi/2))+noise()/12);
                    assert(ft_feed(&s,x,p)==(i==n-1));
                }
                for(unsigned j=0;j<tones;++j) if(j!=k) assert(p[k]>p[j]*3);
                for(unsigned j=tones;j<8;++j) assert(!p[j]);
                ++cases;
            }
            for(unsigned i=0;i<n;++i) assert(ft_feed(&s,0,p)==(i==n-1));
            for(unsigned k=0;k<8;++k) assert(!p[k]);
            for(unsigned i=0;i<n;++i) assert(ft_feed(&s,i&1?32767:-32768,p)==(i==n-1));
        }
    }
    ft_bank_t s={0}; int32_t c[8]={FT_COEF_LIMIT+1}; uint64_t p[8];
    assert(!ft_init(&s,FT_MODE_8,c)); assert(!ft_feed(&s,0,p));
    printf("FT tone bank: %u noisy tone cases passed; state %zu bytes; output %zu bytes\n",cases,sizeof s,sizeof p);
    return 0;
}
#endif
