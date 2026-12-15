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

/* Generate tone-bank coefficients without libm on the target.
 * A 50 Hz cosine lookup with linear interpolation covers 0..4 kHz.
 * Frequency input is millihertz to preserve FT8 and FT4 spacing. */
static int32_t ft_coefficient(unsigned mhz)
{
    static const int32_t table[81]={
        2097152, 2095535, 2090687, 2082616, 2071333, 2056856, 2039208, 2018415, 1994510,
        1967530, 1937516, 1904514, 1868576, 1829757, 1788116, 1743718, 1696632, 1646929,
        1594687, 1539986, 1482910, 1423548, 1361991, 1298334, 1232675, 1165115, 1095759,
        1024713, 952087, 877993, 802545, 725860, 648056, 569252, 489570, 409134,
        328067, 246494, 164541, 82334, 0, -82334, -164541, -246494, -328067,
        -409134, -489570, -569252, -648056, -725860, -802545, -877993, -952087, -1024713,
        -1095759, -1165115, -1232675, -1298334, -1361991, -1423548, -1482910, -1539986, -1594687,
        -1646929, -1696632, -1743718, -1788116, -1829757, -1868576, -1904514, -1937516, -1967530,
        -1994510, -2018415, -2039208, -2056856, -2071333, -2082616, -2090687, -2095535, -2097152
    };
    unsigned index=mhz/50000u,rem=mhz%50000u;
    if(index>=80u)return table[80];
    return table[index]+(int32_t)(((int64_t)(table[index+1]-table[index])*rem)/50000);
}
bool ft_coefficients(ft_mode_t mode,unsigned base_mhz,int32_t out[8])
{
    if(!out||(mode!=FT_MODE_8&&mode!=FT_MODE_4&&mode!=FT_MODE_2))return false;
    unsigned tones=mode==FT_MODE_8?8u:4u;
    unsigned length=mode==FT_MODE_8?1280u:mode==FT_MODE_4?384u:192u;
    if(base_mhz<200000u||base_mhz>3500000u)return false;
    int32_t temp[8]={0};
    for(unsigned k=0;k<tones;++k){
        unsigned f=base_mhz+(8000000u*k+length/2u)/length;
        temp[k]=ft_coefficient(f);
        if(temp[k]<-FT_COEF_LIMIT||temp[k]>FT_COEF_LIMIT)return false;
    }
    for(unsigned k=0;k<8;++k)out[k]=temp[k];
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
/* Coarse frequency search over a caller-owned audio window.
 * Evaluate up to eight frequencies at a time; reuse the tone bank
 * workspace. This identifies strong audio tones, not an FT frame.
 * Call outside the real-time audio ISR. No persistent allocation. */
bool ft_search_peak(const int16_t *pcm,unsigned n,unsigned first_mhz,
                    unsigned step_mhz,unsigned bins,
                    unsigned *peak_mhz,uint64_t *peak_energy)
{
    if(!pcm||!peak_mhz||!peak_energy||n<128u||n>1280u||
       first_mhz<200000u||first_mhz>3500000u||!step_mhz||
       !bins||bins>128u||bins-1u>(3500000u-first_mhz)/step_mhz)return false;
    uint64_t best=0;
    unsigned best_freq=first_mhz;
    for(unsigned start=0;start<bins;start+=8u){
        ft_bank_t bank={0};
        unsigned count=bins-start<8u?bins-start:8u;
        bank.tones=(uint8_t)count;bank.length=(uint16_t)n;
        for(unsigned k=0;k<count;++k)
            bank.c[k]=ft_coefficient(first_mhz+(start+k)*step_mhz);
        uint64_t energy[8];
        for(unsigned i=0;i<n;++i)
            (void)ft_feed(&bank,pcm[i],energy);
        for(unsigned k=0;k<count;++k)
            if(energy[k]>best){
                best=energy[k];best_freq=first_mhz+(start+k)*step_mhz;
            }
    }
    if(!best)return false;
    *peak_mhz=best_freq;*peak_energy=best;
    return true;
}
/* Low-cost dominant-tone estimator for clean single-tone acquisition.
 * Linear interpolation of positive-going zero crossings in Q12 sample
 * units. Reject weak windows and implausible crossing intervals.
 * This is a coarse hypothesis source, not a weak-signal detector. */
typedef struct {
    uint32_t first,last,abs_sum;
    uint16_t n,crossings;
    int16_t prev;
    bool bad;
} ft_cross_t;
void ft_cross_reset(ft_cross_t *s)
{
    *s=(ft_cross_t){0};
}
bool ft_cross_feed(ft_cross_t *s,int16_t x,unsigned length,unsigned *peak)
{
    if(!s||!peak||length<128u||length>1280u)return false;
    s->abs_sum+=(unsigned)(x<0?-(int32_t)x:x);
    if(s->n&&s->prev<=0&&x>0){
        unsigned frac=((unsigned)(-(int32_t)s->prev)*4096u)/
                      (unsigned)((int32_t)x-s->prev);
        uint32_t at=((uint32_t)s->n-1u)*4096u+frac;
        if(!s->crossings)s->first=at;
        else if(at-s->last<9000u||at-s->last>172032u)s->bad=true;
        s->last=at;++s->crossings;
    }
    s->prev=x;
    if(++s->n<length)return false;
    bool ok=false;
    if(!s->bad&&s->abs_sum>=length*100u&&s->crossings>=4u&&s->last>s->first){
        uint64_t numer=(uint64_t)(s->crossings-1u)*32768000000ull;
        unsigned f=(unsigned)((numer+(s->last-s->first)/2u)/(s->last-s->first));
        if(f>=200000u&&f<=3500000u){*peak=f;ok=true;}
    }
    ft_cross_reset(s);
    return ok;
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
    /* Quantify interpolation error against host double precision. */
    unsigned maxerr=0;
    for(unsigned m=0;m<3;++m)for(unsigned base=300000;base<=3400000;base+=7319){
        int32_t generated[8];assert(ft_coefficients((ft_mode_t)m,base,generated));
        unsigned tones=m==0?8u:4u;
        for(unsigned k=0;k<tones;++k){
            double hz=base/1000.0+k*8000.0/lengths[m];
            int32_t exact=(int32_t)lround(2*cos(2*pi*hz/8000)*FT_Q);
            int32_t delta=generated[k]-exact;
            unsigned err=(unsigned)(delta<0?-delta:delta);
            if(err>maxerr)maxerr=err;
        }
        for(unsigned k=tones;k<8;++k)assert(!generated[k]);
    }
    assert(maxerr<410u);
    int32_t generated[8];assert(!ft_coefficients(FT_MODE_8,0,generated));
    assert(!ft_coefficients(FT_MODE_8,4000000,generated));
    printf("FT coefficient interpolation max error %u Q20 units\\n",maxerr);
    unsigned short_maxerr=0;
    /* Clean single-tone measurement at all three experimental symbol lengths. */
    for(unsigned m=0;m<3;++m){
        for(unsigned hz=300;hz<=3000;hz+=300){
            for(unsigned phase=0;phase<4;++phase){
                ft_cross_t cross={0};unsigned measured=0;
                for(unsigned i=0;i<lengths[m];++i){
                    int16_t x=(int16_t)lround(6000*sin(2*pi*hz*i/8000+phase*pi/2));
                    assert(ft_cross_feed(&cross,x,lengths[m],&measured)==(i+1u==lengths[m]));
                }
                unsigned target=hz*1000u;
                unsigned err=measured>target?measured-target:target-measured;
                /* A shorter window magnifies endpoint interpolation error.
                 * Keep the established FT8/FT4 bound; measure FT2 separately. */
                if(m==2u && err>short_maxerr)short_maxerr=err;
                if(m!=2u)assert(err<1500u);
            }
        }
        ft_cross_t cross={0};unsigned measured=123;
        for(unsigned i=0;i<lengths[m];++i)
            assert(!ft_cross_feed(&cross,0,lengths[m],&measured));
        assert(measured==123);
    }
    printf("Experimental FT2 peak estimator maximum error: %u millihertz\n",short_maxerr);
    /* Require accuracy within one eighth of the candidate tone spacing. */
    assert(short_maxerr<5208u);
    /* FT2 candidate front-end: verify short-window tone discrimination
     * using generated coefficients, not host-generated exact cosines.
     * This does not assert compatibility with any FT2 framing protocol. */
    unsigned short_cases=0;
    for(unsigned base=400000u;base<=2800000u;base+=400000u){
        int32_t coef[8];
        assert(ft_coefficients(FT_MODE_2,base,coef));
        ft_bank_t bank;
        assert(ft_init(&bank,FT_MODE_2,coef));
        for(unsigned k=0;k<4u;++k){
            for(unsigned phase=0;phase<4u;++phase){
                uint64_t energy[8];
                double hz=base/1000.0+k*8000.0/192.0;
                for(unsigned i=0;i<192u;++i){
                    int16_t x=(int16_t)lround(5000*sin(2*pi*hz*i/8000+phase*pi/2)+noise()/16);
                    assert(ft_feed(&bank,x,energy)==(i==191u));
                }
                for(unsigned j=0;j<4u;++j)if(j!=k)assert(energy[k]>3u*energy[j]);
                ++short_cases;
            }
        }
    }
    printf("Experimental FT2 short-symbol front end: %u generated-coefficient cases passed\n",short_cases);
    /* Continuous phase, successive short symbols; verify the candidate
     * can distinguish each tone without resetting the bank between symbols. */
    unsigned stream_cases=0;
    for(unsigned base=500000u;base<=2500000u;base+=500000u){
        int32_t coef[8];
        ft_bank_t bank;
        assert(ft_coefficients(FT_MODE_2,base,coef));
        assert(ft_init(&bank,FT_MODE_2,coef));
        double phase=0;
        for(unsigned p=0;p<128u;++p){
            unsigned k=(p*3u+p/7u)%4u;
            double delta=2*pi*(base/1000.0+k*8000.0/192.0)/8000.0;
            uint64_t energy[8];
            for(unsigned i=0;i<192u;++i){
                int16_t x=(int16_t)lround(5000*sin(phase)+noise()/16);
                phase+=delta;
                if(phase>2*pi)phase-=2*pi;
                assert(ft_feed(&bank,x,energy)==(i==191u));
            }
            for(unsigned j=0;j<4u;++j)if(j!=k)assert(energy[k]>3u*energy[j]);
            ++stream_cases;
        }
    }
    printf("Experimental short-symbol continuous-phase stream: %u symbols passed\n",stream_cases);
    int16_t window[1280];
    unsigned peak;uint64_t power;
    unsigned searched=0;
    for(unsigned target=300000u;target<=3300000u;target+=300000u){
        for(unsigned i=0;i<1280;++i)
            window[i]=(int16_t)(lround(5000*sin(2*pi*(target/1000.0)*i/8000))+noise()/16);
        assert(ft_search_peak(window,1280,target-50000u,6250u,17,&peak,&power));
        assert(peak==target&&power>0);++searched;
    }
    for(unsigned i=0;i<1280;++i)window[i]=0;
    assert(!ft_search_peak(window,1280,300000u,6250u,17,&peak,&power));
    assert(!ft_search_peak(window,1280,3500000u,6250u,2,&peak,&power));
    assert(!ft_search_peak(window,1280,300000u,0,17,&peak,&power));
    assert(!ft_search_peak(window,127,300000u,6250u,17,&peak,&power));
    printf("FT coarse peak acquisition: %u noisy frequency cases passed\\n",searched);
    ft_bank_t s={0}; int32_t c[8]={FT_COEF_LIMIT+1}; uint64_t p[8];
    assert(!ft_init(&s,FT_MODE_8,c)); assert(!ft_feed(&s,0,p));
    printf("FT tone bank: %u noisy tone cases passed; state %zu bytes; output %zu bytes\n",cases,sizeof s,sizeof p);
    return 0;
}
#endif
