/* SPDX-License-Identifier: GPL-3.0-or-later */
/* FT8/FT4 aligned tone-energy frame collector. FT4 includes both ramps.
 * Caller supplies candidate frequency/timing, common energy scaling per frame.
 * Does not acquire timing/frequency or perform LDPC. */
#include "ft_bits.c"
#include <stddef.h>

typedef struct {
    int8_t soft[174];
    uint8_t pos, used, hits, total, tones, shift;
} ft_frame_t;

typedef enum { FF_MORE, FF_READY, FF_REJECT } ff_result;

bool ff_start(ft_frame_t *s, unsigned tones, unsigned shift)
{
    if(!s || (tones!=4 && tones!=8) || shift>31) return false;
    s->pos=s->used=s->hits=s->total=0;
    s->tones=(uint8_t)tones;s->shift=(uint8_t)shift;return true;
}

/* -2 ramp, -1 data, otherwise expected synchronization tone. */
static int ff_sync(unsigned tones,unsigned p)
{
    static const uint8_t c8[]={3,1,4,0,6,5,2};
    static const uint8_t c4[4][4]={{0,1,3,2},{1,0,2,3},{2,3,1,0},{3,2,0,1}};
    if(tones==8){unsigned k=p%36u;return k<7?c8[k]:-1;}
    if(p==0||p==104)return -2;
    unsigned g=(p-1u)/33u,k=(p-1u)%33u;
    return k<4?c4[g][k]:-1;
}

ff_result ff_feed(ft_frame_t *s,const uint32_t *energy)
{
    if(!s||!energy||(s->tones!=4&&s->tones!=8))return FF_REJECT;
    unsigned len=s->tones==8?79u:105u;
    if(s->pos>=len)return FF_REJECT;
    int sync=ff_sync(s->tones,s->pos++);
    if(sync>=0){
        bool win=true;
        for(unsigned j=0;j<s->tones;++j)if(j!=(unsigned)sync && energy[j]>=energy[sync])win=false;
        ++s->total;if(win)++s->hits;
    }else if(sync==-1){
        unsigned n=s->tones==8?3u:2u;
        if(s->used+n>174u)return FF_REJECT;
        if(!ft_soft_bits(energy,s->tones,s->shift,s->soft+s->used))return FF_REJECT;
        s->used=(uint8_t)(s->used+n);
    }
    if(s->pos<len)return FF_MORE;
    /* Candidate gate only. CRC and LDPC must validate the payload. */
    return s->used==174u && s->hits*4u>=s->total*3u?FF_READY:FF_REJECT;
}
#ifdef FF_SELFTEST
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint32_t rng=42;
static uint32_t next(void){rng=rng*1664525u+1013904223u;return rng;}
int main(void){
    const char *sync8="3140652",*sync4="0132102323103201";
    const unsigned map[]={0,1,3,2,5,6,4,7};
    unsigned count=0;
    for(unsigned tones=4;tones<=8;tones*=2)for(unsigned trial=0;trial<128;++trial){
        ft_frame_t s;assert(ff_start(&s,tones,4));
        unsigned width=tones==8?3:2,len=tones==8?79:105;
        unsigned expected[174],n=0,ns=0;
        for(unsigned p=0;p<len;++p){
            uint32_t e[8];for(unsigned j=0;j<tones;++j)e[j]=next()%100;
            int sync=-1;
            if(tones==8){for(unsigned g=0;g<3;++g)if(p>=36*g&&p<36*g+7)sync=sync8[p-36*g]-'0';}
            else if(p==0||p==104)sync=-2;
            else {for(unsigned g=0;g<4;++g)if(p>=1+33*g&&p<5+33*g)sync=sync4[g*4+p-1-33*g]-'0';}
            if(sync>=0){unsigned k=(unsigned)sync;if(trial&1u && ns++<3)k=(k+1)%tones;e[k]=20000;}
            else if(sync==-1){unsigned v=(next()>>16)%tones;e[map[v]]=20000;for(unsigned b=0;b<width;++b)expected[n++]=(v>>(width-1-b))&1;}
            assert(ff_feed(&s,e)==(p+1==len?FF_READY:FF_MORE));
        }
        assert(n==174&&s.used==174&&s.total==(tones==8?21:16));
        for(unsigned i=0;i<174;++i)assert((s.soft[i]>0)==expected[i]);
        uint32_t e[8]={0};assert(ff_feed(&s,e)==FF_REJECT);++count;
        assert(ff_start(&s,tones,0));for(unsigned p=0;p<len;++p)assert(ff_feed(&s,e)==(p+1==len?FF_REJECT:FF_MORE));
    }
    printf("FT frame: %u valid and %u silent frames; %u soft-bit checks; state %zu bytes\n",count,count,count*174,sizeof(ft_frame_t));return 0;
}
#endif
