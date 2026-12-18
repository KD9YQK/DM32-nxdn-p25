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
    /* Reject only when even perfect remaining sync cannot satisfy the
     * final 75% gate. Never discard a candidate that could still pass. */
    unsigned expected_sync=s->tones==8?21u:16u;
    unsigned required=(expected_sync*3u+3u)/4u;
    if(s->hits+expected_sync-s->total<required){
        s->pos=(uint8_t)len;return FF_REJECT;
    }
    if(s->pos<len)return FF_MORE;
    /* Candidate gate only. CRC and LDPC must validate the payload. */
    return s->used==174u && s->hits*4u>=s->total*3u?FF_READY:FF_REJECT;
}
/* Streaming search for the initial Costas synchronization sequence.
 * Input consists of symbol energies at a hypothesized timing/frequency.
 * Retains only seven tone decisions, with 255 representing ties/silence.
 * A hit proposes a candidate; subsequent sync, LDPC and CRC must validate it. */
typedef struct { uint8_t history[7],used,tones; } ft_sync_search_t;
bool ft_sync_search_start(ft_sync_search_t *s,unsigned tones)
{
    if(!s||(tones!=4u&&tones!=8u))return false;
    s->used=0;s->tones=(uint8_t)tones;return true;
}
bool ft_sync_search_feed(ft_sync_search_t *s,const uint32_t *e)
{
    if(!s||!e||(s->tones!=4u&&s->tones!=8u))return false;
    unsigned length=s->tones==8u?7u:4u;
    unsigned winner=255u;uint32_t best=0;
    for(unsigned k=0;k<s->tones;++k){
        if(e[k]>best){best=e[k];winner=k;}
        else if(e[k]==best)winner=255u;
    }
    if(s->used==length){
        for(unsigned k=1;k<length;++k)s->history[k-1]=s->history[k];
        --s->used;
    }
    s->history[s->used++]=(uint8_t)winner;
    if(s->used<length)return false;
    unsigned hits=0;
    for(unsigned k=0;k<length;++k)
        if(s->history[k]==(unsigned)ff_sync(s->tones,k+(s->tones==4u?1u:0u)))++hits;
    return hits==length;
}
/* Continuous aligned-symbol acquisition. After detecting the initial
 * Costas block, seed its already-observed sync counts and collect the
 * rest of the frame. FT4's leading ramp carries no payload.
 * The caller must supply consecutive symbols at a fixed frequency.
 * Copy a completed frame before feeding more symbols. */
typedef struct {
    ft_sync_search_t search;
    ft_frame_t frame;
    uint8_t shift;
    bool collecting;
} ft_stream_t;
bool ft_stream_start(ft_stream_t *s,unsigned tones,unsigned shift)
{
    if(!s||shift>31u||!ft_sync_search_start(&s->search,tones))return false;
    s->shift=(uint8_t)shift;
    s->collecting=false;
    return ff_start(&s->frame,tones,shift);
}
void ft_stream_gap(ft_stream_t *s)
{
    if(s)(void)ft_stream_start(s,s->search.tones,s->shift);
}
ff_result ft_stream_feed(ft_stream_t *s,const uint32_t *energy)
{
    if(!s||!energy||(s->search.tones!=4u&&s->search.tones!=8u))return FF_REJECT;
    if(s->collecting){
        ff_result r=ff_feed(&s->frame,energy);
        if(r!=FF_MORE){
            s->collecting=false;
            (void)ft_sync_search_start(&s->search,s->search.tones);
        }
        return r;
    }
    if(ft_sync_search_feed(&s->search,energy)){
        unsigned n=s->search.tones==8u?7u:4u;
        (void)ff_start(&s->frame,s->search.tones,s->shift);
        s->frame.pos=(uint8_t)(n+(s->search.tones==4u?1u:0u));
        s->frame.hits=s->frame.total=(uint8_t)n;
        s->collecting=true;
    }
    return FF_MORE;
}
/* FT8/FT4 protocol parity-check matrix (one-based indices, zero padding).
 * Protocol constants sourced from kgoba/ft8_lib, ft8/constants.c.
 * A syndrome of zero is necessary, not sufficient: CRC also required. */
static const uint8_t ft_checks[83][7]={
    {4,31,59,91,92,96,153},
    {5,32,60,93,115,146,0},
    {6,24,61,94,122,151,0},
    {7,33,62,95,96,143,0},
    {8,25,63,83,93,96,148},
    {6,32,64,97,126,138,0},
    {5,34,65,78,98,107,154},
    {9,35,66,99,139,146,0},
    {10,36,67,100,107,126,0},
    {11,37,67,87,101,139,158},
    {12,38,68,102,105,155,0},
    {13,39,69,103,149,162,0},
    {8,40,70,82,104,114,145},
    {14,41,71,88,102,123,156},
    {15,42,59,106,123,159,0},
    {1,33,72,106,107,157,0},
    {16,43,73,108,141,160,0},
    {17,37,74,81,109,131,154},
    {11,44,75,110,121,166,0},
    {45,55,64,111,130,161,173},
    {8,46,71,112,119,166,0},
    {18,36,76,89,113,114,143},
    {19,38,77,104,116,163,0},
    {20,47,70,92,138,165,0},
    {2,48,74,113,128,160,0},
    {21,45,78,83,117,121,151},
    {22,47,58,118,127,164,0},
    {16,39,62,112,134,158,0},
    {23,43,79,120,131,145,0},
    {19,35,59,73,110,125,161},
    {20,36,63,94,136,161,0},
    {14,31,79,98,132,164,0},
    {3,44,80,124,127,169,0},
    {19,46,81,117,135,167,0},
    {7,49,58,90,100,105,168},
    {12,50,61,118,119,144,0},
    {13,51,64,114,118,157,0},
    {24,52,76,129,148,149,0},
    {25,53,69,90,101,130,156},
    {20,46,65,80,120,140,170},
    {21,54,77,100,140,171,0},
    {35,82,133,142,171,174,0},
    {14,30,83,113,125,170,0},
    {4,29,68,120,134,173,0},
    {1,4,52,57,86,136,152},
    {26,51,56,91,122,137,168},
    {52,84,110,115,145,168,0},
    {7,50,81,99,132,173,0},
    {23,55,67,95,172,174,0},
    {26,41,77,109,141,148,0},
    {2,27,41,61,62,115,133},
    {27,40,56,124,125,126,0},
    {18,49,55,124,141,167,0},
    {6,33,85,108,116,156,0},
    {28,48,70,85,105,129,158},
    {9,54,63,131,147,155,0},
    {22,53,68,109,121,174,0},
    {3,13,48,78,95,123,0},
    {31,69,133,150,155,169,0},
    {12,43,66,89,97,135,159},
    {5,39,75,102,136,167,0},
    {2,54,86,101,135,164,0},
    {15,56,87,108,119,171,0},
    {10,44,82,91,111,144,149},
    {23,34,71,94,127,153,0},
    {11,49,88,92,142,157,0},
    {29,34,87,97,147,162,0},
    {30,50,60,86,137,142,162},
    {10,53,66,84,112,128,165},
    {22,57,85,93,140,159,0},
    {28,32,72,103,132,166,0},
    {28,29,84,88,117,143,150},
    {1,26,45,80,128,147,0},
    {17,27,89,103,116,153,0},
    {51,57,98,163,165,172,0},
    {21,37,73,138,152,169,0},
    {16,47,76,130,137,154,0},
    {3,24,30,72,104,139,0},
    {9,40,90,106,134,151,0},
    {15,58,60,74,111,150,163},
    {18,42,79,144,146,152,0},
    {25,38,65,99,122,160,0},
    {17,42,75,129,170,172,0},
};
unsigned ft_syndrome(const uint8_t code[22])
{
    unsigned failures=0;
    for(unsigned r=0;r<83;++r){
        unsigned parity=0;
        for(unsigned j=0;j<7&&ft_checks[r][j];++j)
            parity^=getbit(code,ft_checks[r][j]-1u);
        failures+=parity;
    }
    return failures;
}
/* Hard-decision fast path; never accept a CRC-only candidate. */
ft_msg_kind ft_hard_message(const ft_frame_t *s,char out[25])
{
    if(!s||!out||(s->tones!=4&&s->tones!=8)||s->used!=174u||
       s->pos!=(s->tones==8?79u:105u)||
       s->total!=(s->tones==8?21u:16u)||s->hits*4u<s->total*3u)
        return FT_MSG_INVALID;
    uint8_t word[22]={0};
    for(unsigned i=0;i<174;++i)
        if(s->soft[i]>0)word[i/8]|=(uint8_t)(128u>>(i%8));
    if(ft_syndrome(word))return FT_MSG_INVALID;
    return ft_decode91(word,s->tones==4,out);
}
/* Bounded low-memory weighted bit flipping. Every variable has degree
 * three. Prefer a flip that improves syndrome weight, breaking ties
 * with the least reliable channel decision. Require both parity and CRC.
 * This is a first correction stage, not full belief propagation. */
bool ft_correct_word(const int8_t soft[174],uint8_t out[22],unsigned budget)
{
    if(!soft||!out||budget>32u)return false;
    uint8_t word[22]={0},bad[174];
    for(unsigned i=0;i<174;++i)
        if(soft[i]>0)word[i/8]|=(uint8_t)(128u>>(i%8));
    for(unsigned pass=0;;++pass){
        unsigned failures=0;
        for(unsigned i=0;i<174;++i)bad[i]=0;
        for(unsigned r=0;r<83;++r){
            unsigned parity=0;
            for(unsigned j=0;j<7&&ft_checks[r][j];++j)
                parity^=getbit(word,ft_checks[r][j]-1u);
            if(parity){
                ++failures;
                for(unsigned j=0;j<7&&ft_checks[r][j];++j)
                    ++bad[ft_checks[r][j]-1u];
            }
        }
        if(!failures){
            if(!ft_check91(word))return false;
            for(unsigned i=0;i<22;++i)out[i]=word[i];
            return true;
        }
        if(pass>=budget)return false;
        unsigned best=174u,best_bad=1u,best_cost=256u;
        for(unsigned i=0;i<174;++i){
            int llr=soft[i];
            bool disagree=(getbit(word,i)!=0)!=(llr>0);
            unsigned mag=(unsigned)(llr<0?-llr:llr);
            unsigned cost=disagree?0u:mag;
            if(bad[i]>best_bad||(bad[i]==best_bad&&bad[i]>=2u&&cost<best_cost)){
                best=i;best_bad=bad[i];best_cost=cost;
            }
        }
        if(best==174u)return false;
        word[best/8]^=(uint8_t)(128u>>(best%8));
    }
}
/* Layered normalized min-sum: signed confidence is positive for bit 1.
 * One signed message per check edge, one posterior per variable.
 * No floating point, allocation or persistent storage. */
bool ft_minsum_word(const int8_t soft[174],uint8_t out[22],unsigned rounds)
{
    if(!soft||!out||rounds>32u)return false;
    int16_t posterior[174];
    /* Exactly 522 non-padding edges (174 variables x degree 3). */
    int8_t message[522]={0};
    uint8_t word[22];
    for(unsigned i=0;i<174;++i)posterior[i]=soft[i];
    for(unsigned pass=0;;++pass){
        for(unsigned i=0;i<22;++i)word[i]=0;
        for(unsigned i=0;i<174;++i)
            if(posterior[i]>0)word[i/8]|=(uint8_t)(128u>>(i%8));
        if(!ft_syndrome(word)&&ft_check91(word)){
            for(unsigned i=0;i<22;++i)out[i]=word[i];
            return true;
        }
        if(pass>=rounds)return false;
        unsigned edge=0;
        for(unsigned r=0;r<83;++r){
            int16_t q[7];unsigned count=0;
            for(;count<7&&ft_checks[r][count];++count){
                unsigned v=ft_checks[r][count]-1u;
                q[count]=(int16_t)(posterior[v]-message[edge+count]);
            }
            /* Compute the two smallest magnitudes and total sign parity
             * once per row instead of re-scanning for every edge. Equal
             * minima deliberately populate both slots. */
            unsigned min1=127u,min2=127u,which=7u,parity=0;
            for(unsigned j=0;j<count;++j){
                unsigned a=(unsigned)(q[j]<0?-q[j]:q[j]);
                parity^=q[j]>0;
                if(a<min1){min2=min1;min1=a;which=j;}
                else if(a<min2)min2=a;
            }
            for(unsigned j=0;j<count;++j){
                unsigned mag=j==which?min2:min1;
                int m=(int)(mag*3u/4u);
                if(!(parity^(q[j]>0)))m=-m;
                message[edge+j]=(int8_t)m;
                posterior[ft_checks[r][j]-1u]=(int16_t)(q[j]+m);
            }
            edge+=count;
        }
    }
}
/* Decode a synchronized candidate with bounded correction. */
ft_msg_kind ft_corrected_message(const ft_frame_t *s,char out[25],unsigned budget)
{
    if(!s||!out||(s->tones!=4&&s->tones!=8)||s->used!=174u||
       s->pos!=(s->tones==8?79u:105u)||
       s->total!=(s->tones==8?21u:16u)||s->hits*4u<s->total*3u)
        return FT_MSG_INVALID;
    uint8_t word[22];
    if(!ft_correct_word(s->soft,word,budget))return FT_MSG_INVALID;
    return ft_decode91(word,s->tones==4,out);
}
/* Try the inexpensive hard/bit-flip path first, then soft min-sum.
 * Both paths validate parity and CRC before unpacking. */
ft_msg_kind ft_adaptive_message(const ft_frame_t *s,char out[25],unsigned rounds)
{
    if(!s||!out||rounds>32u||(s->tones!=4&&s->tones!=8)||s->used!=174u||
       s->pos!=(s->tones==8?79u:105u)||
       s->total!=(s->tones==8?21u:16u)||s->hits*4u<s->total*3u)
        return FT_MSG_INVALID;
    uint8_t word[22];
    if(!ft_correct_word(s->soft,word,rounds<4u?rounds:4u)&&
       !ft_minsum_word(s->soft,word,rounds))return FT_MSG_INVALID;
    return ft_decode91(word,s->tones==4,out);
}
/* Aligned PCM candidate pipeline. A gap invalidates the entire candidate:
 * never concatenate symbols across dropped audio blocks. */
#include "ft_tones.c"
#include "ft_energy_scale.c"
typedef struct {
    ft_bank_t bank;
    ft_frame_t frame;
    uint8_t energy_shift;
    bool active;
} ft_candidate_t;

bool ft_candidate_start(ft_candidate_t *s, ft_mode_t mode,
                        const int32_t *coef, unsigned energy_shift,
                        unsigned soft_shift)
{
    if(!s)return false;
    s->active=false;
    if((mode!=FT_MODE_8 && mode!=FT_MODE_4 && mode!=FT_MODE_2)||energy_shift>63)return false;
    if(!ft_init(&s->bank,mode,coef) ||
       !ff_start(&s->frame,s->bank.tones,soft_shift))return false;
    s->energy_shift=(uint8_t)energy_shift;
    s->active=true;
    return true;
}
ff_result ft_candidate_feed(ft_candidate_t *s,int16_t pcm,bool gap)
{
    uint64_t raw[8];
    uint32_t energy[8];
    bool clipped;
    if(!s||!s->active)return FF_REJECT;
    if(gap){s->active=false;return FF_REJECT;}
    if(!ft_feed(&s->bank,pcm,raw))return FF_MORE;
    if(!ft_energy_scale(raw,energy,s->bank.tones,s->energy_shift,&clipped)||clipped){
        s->active=false;return FF_REJECT;
    }
    ff_result r=ff_feed(&s->frame,energy);
    if(r!=FF_MORE)s->active=false;
    return r;
}

/* Continuous PCM receiver at a selected base audio frequency and
 * symbol phase. No audio history allocation. Acquisition searches
 * the Costas block continuously; decoding remains a task-level operation.
 * Caller consumes FF_READY immediately, before the next acquisition. */
typedef struct {
    ft_bank_t bank;
    ft_stream_t stream;
    uint8_t energy_shift;
    bool configured;
} ft_pcm_stream_t;
bool ft_pcm_stream_start(ft_pcm_stream_t *s,ft_mode_t mode,unsigned base_mhz,
                         unsigned energy_shift,unsigned soft_shift)
{
    int32_t coef[8];
    if(!s||(mode!=FT_MODE_8&&mode!=FT_MODE_4&&mode!=FT_MODE_2)||
       energy_shift>63u||soft_shift>31u||
       !ft_coefficients(mode,base_mhz,coef))return false;
    if(!ft_init(&s->bank,mode,coef)||
       !ft_stream_start(&s->stream,s->bank.tones,soft_shift))return false;
    s->energy_shift=(uint8_t)energy_shift;
    s->configured=true;
    return true;
}
void ft_pcm_stream_gap(ft_pcm_stream_t *s)
{
    if(!s||!s->configured)return;
    for(unsigned k=0;k<8;++k)s->bank.a[k]=s->bank.b[k]=0;
    s->bank.n=0;
    ft_stream_gap(&s->stream);
}
ff_result ft_pcm_stream_feed(ft_pcm_stream_t *s,int16_t pcm)
{
    uint64_t raw[8];uint32_t energy[8];bool clipped;
    if(!s||!s->configured)return FF_REJECT;
    if(!ft_feed(&s->bank,pcm,raw))return FF_MORE;
    if(!ft_energy_scale(raw,energy,s->bank.tones,s->energy_shift,&clipped)||clipped){
        ft_pcm_stream_gap(s);return FF_REJECT;
    }
    return ft_stream_feed(&s->stream,energy);
}

/* Four staggered timing phases share one frame collector. Searching
 * needs only tone banks and short sync histories, not four payloads.
 * After lock, only the selected bank runs until completion or rejection. */
typedef struct {
    ft_bank_t bank[4];
    ft_sync_search_t search[4];
    ft_frame_t frame;
    uint16_t delay[4],length;
    uint8_t energy_shift,soft_shift;
    int8_t locked,ready;
    bool configured;
} ft_phase_rx_t;
bool ft_phase_start(ft_phase_rx_t *s,ft_mode_t mode,unsigned base_mhz,
                    unsigned energy_shift,unsigned soft_shift)
{
    int32_t coef[8];
    if(!s)return false;
    s->configured=false;
    if((mode!=FT_MODE_8&&mode!=FT_MODE_4&&mode!=FT_MODE_2)||energy_shift>63u||soft_shift>31u||
       !ft_coefficients(mode,base_mhz,coef))return false;
    for(unsigned k=0;k<4;++k){
        if(!ft_init(&s->bank[k],mode,coef)||
           !ft_sync_search_start(&s->search[k],s->bank[k].tones))return false;
    }
    s->length=s->bank[0].length;
    s->energy_shift=(uint8_t)energy_shift;s->soft_shift=(uint8_t)soft_shift;
    for(unsigned k=0;k<4;++k)s->delay[k]=(uint16_t)(k*s->length/4u);
    (void)ff_start(&s->frame,s->bank[0].tones,soft_shift);
    s->locked=s->ready=-1;s->configured=true;
    return true;
}
void ft_phase_gap(ft_phase_rx_t *s)
{
    if(!s||!s->configured)return;
    for(unsigned k=0;k<4;++k){
        for(unsigned j=0;j<8;++j)s->bank[k].a[j]=s->bank[k].b[j]=0;
        s->bank[k].n=0;
        (void)ft_sync_search_start(&s->search[k],s->bank[k].tones);
        s->delay[k]=(uint16_t)(k*s->length/4u);
    }
    (void)ff_start(&s->frame,s->bank[0].tones,s->soft_shift);
    s->locked=s->ready=-1;
}
ff_result ft_phase_feed(ft_phase_rx_t *s,int16_t pcm)
{
    uint64_t raw[8];uint32_t energy[8];bool clipped;
    if(!s||!s->configured)return FF_REJECT;
    if(s->ready>=0)ft_phase_gap(s);
    if(s->locked>=0){
        unsigned k=(unsigned)s->locked;
        if(!ft_feed(&s->bank[k],pcm,raw))return FF_MORE;
        if(!ft_energy_scale(raw,energy,s->bank[k].tones,s->energy_shift,&clipped)||clipped){
            ft_phase_gap(s);return FF_REJECT;
        }
        ff_result r=ff_feed(&s->frame,energy);
        if(r==FF_READY)s->ready=(int8_t)k;
        else if(r==FF_REJECT)ft_phase_gap(s);
        return r;
    }
    for(unsigned k=0;k<4;++k){
        if(s->delay[k]){--s->delay[k];continue;}
        if(!ft_feed(&s->bank[k],pcm,raw))continue;
        if(!ft_energy_scale(raw,energy,s->bank[k].tones,s->energy_shift,&clipped)||clipped){
            (void)ft_sync_search_start(&s->search[k],s->bank[k].tones);continue;
        }
        if(ft_sync_search_feed(&s->search[k],energy)){
            unsigned tones=s->bank[k].tones,n=tones==8u?7u:4u;
            (void)ff_start(&s->frame,tones,s->soft_shift);
            s->frame.pos=(uint8_t)(n+(tones==4u?1u:0u));
            s->frame.hits=s->frame.total=(uint8_t)n;
            s->locked=(int8_t)k;break;
        }
    }
    return FF_MORE;
}

/* Retune a selected-frequency receiver from a captured tone peak.
 * The initial Costas tone can occupy any expected sync position;
 * the caller selects the hypothesis. A successful retune resets timing.
 * Reject changes during collection so a partial codeword cannot mix
 * frequencies. This is acquisition plumbing, not a blind band scan. */
bool ft_phase_retune_peak(ft_phase_rx_t *s,unsigned peak_mhz,unsigned sync_pos)
{
    if(!s||!s->configured||s->locked>=0||s->ready>=0)return false;
    unsigned tones=s->bank[0].tones;
    if(sync_pos>=(tones==8u?7u:4u))return false;
    unsigned k=(unsigned)ff_sync(tones,sync_pos+(tones==4u?1u:0u));
    unsigned offset=(8000000u*k+s->length/2u)/s->length;
    if(peak_mhz<offset)return false;
    unsigned base=peak_mhz-offset;
    ft_mode_t mode=tones==8u?FT_MODE_8:FT_MODE_4;
    int32_t coef[8];
    if(!ft_coefficients(mode,base,coef))return false;
    return ft_phase_start(s,mode,base,s->energy_shift,s->soft_shift);
}

/* Estimate the base frequency from an initial Costas block of measured
 * tone peaks. A median rejects isolated bad peaks; at least all but one
 * peak must agree within a quarter tone spacing. Zero means unavailable.
 * Does not retain PCM or assume the supplied block is already validated. */
bool ft_sync_base_mode(ft_mode_t mode,const unsigned *peaks,unsigned *base_mhz)
{
    if(mode!=FT_MODE_8&&mode!=FT_MODE_4&&mode!=FT_MODE_2)return false;
    unsigned tones=mode==FT_MODE_8?8u:4u;
    if(!peaks||!base_mhz||(tones!=4u&&tones!=8u))return false;
    unsigned n=tones==8u?7u:4u,length=mode==FT_MODE_8?1280u:mode==FT_MODE_4?384u:192u;
    unsigned estimates[7],used=0;
    for(unsigned i=0;i<n;++i){
        unsigned k=(unsigned)ff_sync(tones,i+(tones==4u?1u:0u));
        unsigned offset=(8000000u*k+length/2u)/length;
        if(peaks[i]<offset||peaks[i]>4000000u)continue;
        unsigned v=peaks[i]-offset;
        if(v<200000u||v>3500000u)continue;
        unsigned j=used++;
        while(j&&estimates[j-1]>v){estimates[j]=estimates[j-1];--j;}
        estimates[j]=v;
    }
    if(used<n-1u)return false;
    unsigned median=estimates[used/2u],tolerance=2000000u/length;
    unsigned hits=0,sum=0;
    for(unsigned i=0;i<used;++i){
        unsigned v=estimates[i],d=v>median?v-median:median-v;
        if(d<=tolerance){++hits;sum+=v;}
    }
    if(hits<n-1u)return false;
    unsigned base=(sum+hits/2u)/hits;
    int32_t coef[8];
    if(!ft_coefficients(mode,base,coef))return false;
    *base_mhz=base;return true;
}

bool ft_sync_base(unsigned tones,const unsigned *peaks,unsigned *base_mhz)
{
    if(tones!=4u&&tones!=8u)return false;
    return ft_sync_base_mode(tones==8u?FT_MODE_8:FT_MODE_4,peaks,base_mhz);
}

/* Rolling frequency hypothesis search. Feed one measured peak per
 * symbol at a candidate timing phase, or zero for an absent peak.
 * The complete initial Costas block proposes a base frequency.
 * Subsequent frame decoding must still validate LDPC and CRC. */
typedef struct {
    unsigned peaks[7];
    uint8_t used,tones;
} ft_freq_search_t;
bool ft_freq_search_start(ft_freq_search_t *s,unsigned tones)
{
    if(!s||(tones!=4u&&tones!=8u))return false;
    s->used=0;s->tones=(uint8_t)tones;
    return true;
}
bool ft_freq_search_feed(ft_freq_search_t *s,unsigned peak,unsigned *base)
{
    if(!s||!base||(s->tones!=4u&&s->tones!=8u))return false;
    unsigned n=s->tones==8u?7u:4u;
    if(s->used==n){
        for(unsigned i=1;i<n;++i)s->peaks[i-1]=s->peaks[i];
        --s->used;
    }
    s->peaks[s->used++]=peak;
    return s->used==n&&ft_sync_base(s->tones,s->peaks,base);
}
/* Begin collecting the remainder of a frame after a frequency search.
 * The search permits one missing sync peak: credit only n-1 hits,
 * conservatively retaining the normal final synchronization gate.
 * Caller starts the next PCM sample on the next symbol boundary. */
bool ft_phase_acquired(ft_phase_rx_t *s,ft_mode_t mode,unsigned base,
                       unsigned energy_shift,unsigned soft_shift)
{
    if(!ft_phase_start(s,mode,base,energy_shift,soft_shift))return false;
    unsigned tones=s->bank[0].tones,n=tones==8u?7u:4u;
    s->frame.pos=(uint8_t)(n+(tones==4u?1u:0u));
    s->frame.total=(uint8_t)n;
    s->frame.hits=(uint8_t)(n-1u);
    s->locked=0;
    return true;
}

/* Automatic frequency and timing search for a dominant single signal.
 * Four staggered crossing estimators share one frame receiver.
 * No PCM history, dynamic allocation, or frequency-bin sweep. */
typedef struct {
    ft_cross_t cross[4];
    ft_freq_search_t search[4];
    ft_phase_rx_t rx;
    uint16_t delay[4],tick[4],length;
    uint8_t tones,energy_shift,soft_shift;
    bool collecting;
} ft_auto_rx_t;
bool ft_auto_start_mode(ft_auto_rx_t *s,ft_mode_t mode,unsigned energy_shift,unsigned soft_shift)
{
    if(!s||(mode!=FT_MODE_8&&mode!=FT_MODE_4&&mode!=FT_MODE_2)||energy_shift>63u||soft_shift>31u)return false;
    unsigned tones=mode==FT_MODE_8?8u:4u;
    s->tones=(uint8_t)tones;s->length=mode==FT_MODE_8?1280u:mode==FT_MODE_4?384u:192u;
    s->energy_shift=(uint8_t)energy_shift;s->soft_shift=(uint8_t)soft_shift;
    s->collecting=false;
    for(unsigned k=0;k<4;++k){
        ft_cross_reset(&s->cross[k]);
        (void)ft_freq_search_start(&s->search[k],tones);
        s->delay[k]=(uint16_t)(k*s->length/4u);s->tick[k]=0;
    }
    return true;
}
bool ft_auto_start(ft_auto_rx_t *s,unsigned tones,unsigned energy_shift,unsigned soft_shift)
{
    if(tones!=4u&&tones!=8u)return false;
    return ft_auto_start_mode(s,tones==8u?FT_MODE_8:FT_MODE_4,energy_shift,soft_shift);
}
ff_result ft_auto_feed(ft_auto_rx_t *s,int16_t pcm)
{
    if(!s||(s->tones!=4u&&s->tones!=8u))return FF_REJECT;
    ft_mode_t mode=s->length==192u?FT_MODE_2:s->tones==8u?FT_MODE_8:FT_MODE_4;
    if(s->collecting){
        if(s->rx.ready<0){
            ff_result r=ft_phase_feed(&s->rx,pcm);
            if(r==FF_REJECT)(void)ft_auto_start_mode(s,mode,s->energy_shift,s->soft_shift);
            return r;
        }
        (void)ft_auto_start_mode(s,mode,s->energy_shift,s->soft_shift);
    }
    for(unsigned k=0;k<4;++k){
        if(s->delay[k]){--s->delay[k];continue;}
        unsigned peak=0,base;
        /* The nearest of four timing hypotheses can be 1/8 symbol off.
         * For FT8 measure only the center so neighboring tones cannot bias the
         * crossing estimate. Keep the full clock for the payload bank. */
        unsigned guard=s->tones==8u?s->length/8u:0u;
        unsigned tick=++s->tick[k];
        if(tick==s->length)s->tick[k]=0;
        ft_freq_search_t *search=&s->search[k];
        unsigned n=s->tones==8u?7u:4u;
        if(tick>guard&&tick<=s->length-guard){
            (void)ft_cross_feed(&s->cross[k],pcm,s->length-2u*guard,&peak);
            if(tick==s->length-guard){
                if(search->used==n){
                    for(unsigned j=1;j<n;++j)search->peaks[j-1]=search->peaks[j];
                    --search->used;
                }
                search->peaks[search->used++]=peak;
            }
        }
        if(tick!=s->length)continue;
        if(search->used==n&&ft_sync_base_mode(mode,search->peaks,&base)&&
           ft_phase_acquired(&s->rx,mode,
                             base,s->energy_shift,s->soft_shift)){
            s->collecting=true;break;
        }
    }
    return FF_MORE;
}

#ifdef FF_SELFTEST
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
static uint32_t rng=42;
static uint32_t next(void){rng=rng*1664525u+1013904223u;return rng;}
int main(void){
    const char *sync8="3140652",*sync4="0132102323103201";
    /* FT2 uses the FT4 frame at twice its symbol rate (WSJT-X Improved
     * FT2 specification and interoperable Decodium waveform).
     * Verify the aligned PCM path, including all 105 symbols. */
    {
        ft_candidate_t rx;
        int32_t coef[8];
        assert(ft_coefficients(FT_MODE_2,1500000u,coef));
        assert(ft_candidate_start(&rx,FT_MODE_2,coef,0,4));
        double phase=0;
        for(unsigned p=0;p<105u;++p){
            int sync=ff_sync(4u,p);
            unsigned tone=sync>=0?(unsigned)sync:0u;
            double delta=6.283185307179586*(1500.0+tone*8000.0/192.0)/8000.0;
            for(unsigned i=0;i<192u;++i){
                int16_t pcm=(int16_t)lround(6000*sin(phase));
                phase+=delta;
                if(phase>6.283185307179586)phase-=6.283185307179586;
                ff_result r=ft_candidate_feed(&rx,pcm,false);
                assert(r==((p==104u&&i==191u)?FF_READY:FF_MORE));
            }
        }
        assert(rx.frame.used==174u && rx.frame.hits==16u);
        puts("FT2 aligned PCM: complete 105-symbol FT4-compatible frame collected");
        ft_auto_rx_t auto_rx;
        assert(ft_auto_start_mode(&auto_rx,FT_MODE_2,0,4));
        phase=0;
        for(unsigned i=0;i<384u;++i)assert(ft_auto_feed(&auto_rx,0)==FF_MORE);
        unsigned ready=0;
        for(unsigned p=0;p<105u;++p){
            int sync=ff_sync(4u,p);
            unsigned tone=sync>=0?(unsigned)sync:0u;
            double delta=6.283185307179586*(1500.0+tone*8000.0/192.0)/8000.0;
            for(unsigned i=0;i<192u;++i){
                int16_t pcm=(int16_t)lround(6000*sin(phase));
                phase+=delta;
                if(phase>6.283185307179586)phase-=6.283185307179586;
                if(ft_auto_feed(&auto_rx,pcm)==FF_READY)++ready;
            }
        }
        assert(ready==1u);
        assert(auto_rx.rx.frame.used==174u);
        puts("FT2 automatic acquisition: complete frame after silence");

    }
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
        assert(ff_start(&s,tones,0));
        unsigned rejected=0;
        for(unsigned p=0;p<len;++p)if(ff_feed(&s,e)==FF_REJECT){rejected=p+1;break;}
        assert(rejected==(tones==8?6u:35u));
        assert(ff_feed(&s,e)==FF_REJECT);
    }
    /* Each individual bit participates in exactly three parity checks. */
    uint8_t code[22]={0};
    assert(ft_syndrome(code)==0);
    unsigned edges=0;
    for(unsigned r=0;r<83;++r)for(unsigned k=0;k<7&&ft_checks[r][k];++k)++edges;
    assert(edges==522u);
    for(unsigned i=0;i<174;++i){
        code[i/8]=(uint8_t)(128u>>(i%8));
        assert(ft_syndrome(code)==3);
        code[i/8]=0;
    }
    ft_frame_t hard={0};char msg[25];
    hard.tones=8;hard.pos=79;hard.used=174;hard.total=21;hard.hits=21;
    for(unsigned i=0;i<174;++i)hard.soft[i]=-100;
    assert(ft_hard_message(&hard,msg)==FT_MSG_TEXT&&!strcmp(msg,"             "));
    hard.soft[173]=100;
    assert(ft_hard_message(&hard,msg)==FT_MSG_INVALID);
    assert(ft_corrected_message(&hard,msg,1)==FT_MSG_TEXT);
    hard.soft[173]=-100;
    for(unsigned i=0;i<174;++i){
        hard.soft[i]=1;
        assert(ft_corrected_message(&hard,msg,0)==FT_MSG_INVALID);
        assert(ft_corrected_message(&hard,msg,1)==FT_MSG_TEXT);
        hard.soft[i]=-100;
    }
    /* Two errors with disjoint parity neighborhoods. */
    unsigned paired=0;
    for(unsigned j=1;j<174;++j){
        bool overlap=false;
        for(unsigned r=0;r<83;++r){
            bool a=false,b=false;
            for(unsigned k=0;k<7;++k){
                if(ft_checks[r][k]==1u)a=true;
                if(ft_checks[r][k]==j+1u)b=true;
            }
            if(a&&b)overlap=true;
        }
        if(overlap)continue;
        hard.soft[0]=1;hard.soft[j]=2;
        assert(ft_corrected_message(&hard,msg,1)==FT_MSG_INVALID);
        assert(ft_corrected_message(&hard,msg,2)==FT_MSG_TEXT);
        hard.soft[0]=-100;hard.soft[j]=-100;++paired;
    }
    assert(paired>100);
    unsigned recovered=0,fast=0;
    for(unsigned trial=0;trial<128;++trial){
        for(unsigned i=0;i<174;++i)hard.soft[i]=-100;
        for(unsigned i=0;i<6;++i)hard.soft[(trial*13u+i*29u)%174u]=1;
        if(ft_corrected_message(&hard,msg,4)==FT_MSG_TEXT)++fast;
        if(ft_adaptive_message(&hard,msg,12)==FT_MSG_TEXT){
            assert(!strcmp(msg,"             "));++recovered;
        }
    }
    assert(recovered>=fast&&recovered>0);
    printf("FT six-error synthetic cases: fast %u/128, adaptive %u/128\\n",fast,recovered);
    for(unsigned i=0;i<174;++i)hard.soft[i]=-100;
    assert(ft_adaptive_message(&hard,msg,33)==FT_MSG_INVALID);
    uint8_t corrected[22];
    for(unsigned i=0;i<174;++i){
        hard.soft[i]=1;
        assert(ft_minsum_word(hard.soft,corrected,4));
        assert(!ft_syndrome(corrected)&&ft_check91(corrected));
        hard.soft[i]=-100;
    }
    assert(!ft_minsum_word(hard.soft,corrected,33));
    for(unsigned i=0;i<22;++i)corrected[i]=0xa5;
    hard.soft[0]=1;
    assert(!ft_minsum_word(hard.soft,corrected,0));
    for(unsigned i=0;i<22;++i)assert(corrected[i]==0xa5);
    hard.soft[0]=-100;
    assert(ft_corrected_message(&hard,msg,33)==FT_MSG_INVALID);
    hard.pos=78;
    assert(ft_corrected_message(&hard,msg,2)==FT_MSG_INVALID);
    assert(ft_hard_message(&hard,msg)==FT_MSG_INVALID);
    /* Search the initial sync pattern after unrelated symbols and silence. */
    for(unsigned tones=4;tones<=8;tones*=2){
        ft_sync_search_t search;
        assert(ft_sync_search_start(&search,tones));
        uint32_t e[8]={0};
        for(unsigned j=0;j<20;++j)assert(!ft_sync_search_feed(&search,e));
        unsigned length=tones==8u?7u:4u;
        for(unsigned j=0;j<length;++j){
            unsigned k=(unsigned)ff_sync(tones,j+(tones==4u?1u:0u));
            memset(e,0,sizeof e);e[k]=10000;
            assert(ft_sync_search_feed(&search,e)==(j+1u==length));
        }
        assert(ft_sync_search_start(&search,tones));
        for(unsigned j=0;j<length;++j){
            unsigned k=(unsigned)ff_sync(tones,j+(tones==4u?1u:0u));
            memset(e,0,sizeof e);e[k]=10000;
            if(j==1u)e[(k+1u)%tones]=10000;
            assert(!ft_sync_search_feed(&search,e));
        }
    }
    /* Exercise continuous search -> frame collection -> decode, and
     * reacquisition after a dropped block, in both modes. */
    for(unsigned tones=4;tones<=8;tones*=2){
        ft_stream_t stream;
        assert(ft_stream_start(&stream,tones,4));
        unsigned len=tones==8u?79u:105u;
        unsigned first=tones==8u?0u:1u;
        for(unsigned trial=0;trial<2;++trial){
            uint32_t e[8]={0};
            for(unsigned p=0;p<10;++p)
                assert(ft_stream_feed(&stream,e)==FF_MORE);
            for(unsigned p=first;p<len;++p){
                int sync=ff_sync(tones,p);
                memset(e,0,sizeof e);
                e[sync>=0?(unsigned)sync:0u]=20000;
                assert(ft_stream_feed(&stream,e)==(p+1u==len?FF_READY:FF_MORE));
            }
            assert(!stream.collecting&&stream.frame.used==174u);
            for(unsigned i=0;i<174;++i)assert(stream.frame.soft[i]<0);
            assert(stream.frame.hits==(tones==8u?21u:16u));
            if(tones==8u)assert(ft_adaptive_message(&stream.frame,msg,12)==FT_MSG_TEXT);
            for(unsigned p=first;p<first+(tones==8u?7u:4u);++p){
                memset(e,0,sizeof e);e[ff_sync(tones,p)]=20000;
                assert(ft_stream_feed(&stream,e)==FF_MORE);
            }
            assert(stream.collecting);
            ft_stream_gap(&stream);
            assert(!stream.collecting&&!stream.search.used&&!stream.frame.used);
        }
    }
    /* Exhaust every possible number of initial sync errors and check that
     * early rejection is equivalent to the final synchronization gate. */
    for(unsigned tones=4;tones<=8;tones*=2){
        unsigned total=tones==8?21:16,len=tones==8?79:105;
        for(unsigned errors=0;errors<=total;++errors){
            ft_frame_t s;assert(ff_start(&s,tones,0));
            unsigned seen=0;ff_result result=FF_MORE;
            for(unsigned p=0;p<len && result==FF_MORE;++p){
                uint32_t e[8]={0};int sync=ff_sync(tones,p);
                if(sync>=0){if(seen++>=errors)e[sync]=1000;}
                else e[0]=1000;
                result=ff_feed(&s,e);
            }
            assert(result==(errors<=total/4?FF_READY:FF_REJECT));
        }
    }
    /* Exercise the entire PCM-to-frame chain with aligned synthetic tones. */
    for(unsigned tones=4;tones<=8;tones*=2){
        ft_candidate_t c;
        const double pi=3.141592653589793;
        unsigned n=tones==8?1280:384,len=tones==8?79:105;
        int32_t coef[8]={0};
        for(unsigned k=0;k<tones;++k)coef[k]=(int32_t)lround(2*cos(2*pi*(1000.0+k*8000.0/n)/8000)*1048576);
        ft_mode_t mode=tones==8?FT_MODE_8:FT_MODE_4;
        assert(ft_candidate_start(&c,mode,coef,0,4));
        for(unsigned p=0;p<len;++p){
            int sync=ff_sync(tones,p);
            unsigned k=sync>=0?(unsigned)sync:0;
            for(unsigned i=0;i<n;++i){
                int16_t x=(int16_t)lround(6000*sin(2*pi*(1000.0+k*8000.0/n)*i/8000));
                assert(ft_candidate_feed(&c,x,false)==(p+1==len&&i+1==n?FF_READY:FF_MORE));
            }
        }
        assert(c.frame.used==174);
        for(unsigned i=0;i<174;++i)assert(c.frame.soft[i]<0);
        assert(ft_candidate_feed(&c,0,false)==FF_REJECT);
        assert(ft_candidate_start(&c,mode,coef,0,4));
        assert(ft_candidate_feed(&c,0,false)==FF_MORE);
        assert(ft_candidate_feed(&c,0,true)==FF_REJECT);
        assert(ft_candidate_feed(&c,0,false)==FF_REJECT);
        assert(!ft_candidate_start(&c,(ft_mode_t)99,coef,0,4));
    }
    /* Continuous PCM reception following silence, then a second frame. */
    for(unsigned tones=4;tones<=8;tones*=2){
        ft_pcm_stream_t rx={0};
        unsigned n=tones==8u?1280u:384u,len=tones==8u?79u:105u;
        ft_mode_t mode=tones==8u?FT_MODE_8:FT_MODE_4;
        assert(ft_pcm_stream_start(&rx,mode,1000000u,0,4));
        for(unsigned trial=0;trial<2;++trial){
            for(unsigned i=0;i<n*2u;++i)assert(ft_pcm_stream_feed(&rx,0)==FF_MORE);
            for(unsigned p=0;p<len;++p){
                int sync=ff_sync(tones,p);
                unsigned k=sync>=0?(unsigned)sync:0u;
                for(unsigned i=0;i<n;++i){
                    double angle=6.283185307179586*(1000.0+k*8000.0/n)*i/8000;
                    int16_t x=(int16_t)lround(6000*sin(angle));
                    assert(ft_pcm_stream_feed(&rx,x)==(p+1u==len&&i+1u==n?FF_READY:FF_MORE));
                }
            }
            assert(rx.stream.frame.used==174u);
            if(tones==8u)assert(ft_adaptive_message(&rx.stream.frame,msg,12)==FT_MSG_TEXT);
            for(unsigned i=0;i<n/2u;++i)assert(ft_pcm_stream_feed(&rx,100)==FF_MORE);
            ft_pcm_stream_gap(&rx);
            assert(!rx.bank.n&&!rx.stream.collecting&&!rx.stream.search.used);
        }
        assert(!ft_pcm_stream_start(&rx,(ft_mode_t)99,1000000u,0,4));
        assert(rx.configured&&rx.bank.tones==tones);
    }
    /* Acquire symbol timing from four exact quarter-symbol offsets.
     * Earlier lanes may also lock if their windows overlap sufficiently;
     * the complete frame must still pass synchronization and payload checks. */
    for(unsigned tones=4;tones<=8;tones*=2){
        unsigned n=tones==8u?1280u:384u,len=tones==8u?79u:105u;
        ft_mode_t mode=tones==8u?FT_MODE_8:FT_MODE_4;
        for(unsigned phase=0;phase<4;++phase){
            ft_phase_rx_t rx={0};
            assert(ft_phase_start(&rx,mode,1000000u,0,4));
            for(unsigned i=0;i<n*2u+phase*n/4u;++i)
                assert(ft_phase_feed(&rx,0)==FF_MORE);
            bool ready=false;
            for(unsigned p=0;p<len&&!ready;++p){
                int sync=ff_sync(tones,p);
                unsigned k=sync>=0?(unsigned)sync:0u;
                for(unsigned i=0;i<n;++i){
                    double angle=6.283185307179586*(1000.0+k*8000.0/n)*i/8000;
                    ff_result r=ft_phase_feed(&rx,(int16_t)lround(6000*sin(angle)));
                    if(r==FF_READY){ready=true;break;}
                }
            }
            for(unsigned i=0;i<n&&!ready;++i)
                if(ft_phase_feed(&rx,0)==FF_READY)ready=true;
            assert(ready&&rx.ready>=0);
            assert(rx.frame.used==174u);
            if(tones==8u)
                assert(ft_adaptive_message(&rx.frame,msg,12)==FT_MSG_TEXT);
            ft_phase_gap(&rx);
            assert(rx.locked<0&&rx.ready<0);
        }
    }
    /* Retune using a known sync tone position at several frequencies. */
    for(unsigned tones=4;tones<=8;tones*=2){
        ft_phase_rx_t rx={0};
        ft_mode_t mode=tones==8u?FT_MODE_8:FT_MODE_4;
        assert(ft_phase_start(&rx,mode,1000000u,0,4));
        for(unsigned base=450000u;base<=2450000u;base+=500000u){
            for(unsigned p=0;p<(tones==8u?7u:4u);++p){
                unsigned k=(unsigned)ff_sync(tones,p+(tones==4u?1u:0u));
                unsigned peak=base+(8000000u*k+rx.length/2u)/rx.length;
                int32_t expected[8];
                assert(ft_coefficients(mode,base,expected));
                assert(ft_phase_retune_peak(&rx,peak,p));
                for(unsigned lane=0;lane<4;++lane)
                    for(unsigned j=0;j<tones;++j)assert(rx.bank[lane].c[j]==expected[j]);
                assert(rx.locked<0&&rx.ready<0);
            }
        }
        assert(!ft_phase_retune_peak(&rx,0,0));
        assert(!ft_phase_retune_peak(&rx,1000000u,7));
        rx.locked=0;
        assert(!ft_phase_retune_peak(&rx,1000000u,0));
    }
    /* Recover a frequency from a complete initial sync sequence,
     * including one missing or grossly incorrect peak. */
    for(unsigned tones=4;tones<=8;tones*=2){
        unsigned n=tones==8u?7u:4u,length=tones==8u?1280u:384u;
        for(unsigned base=450000u;base<=2450000u;base+=500000u){
            unsigned peaks[7]={0},found=0;
            for(unsigned p=0;p<n;++p){
                unsigned k=(unsigned)ff_sync(tones,p+(tones==4u?1u:0u));
                peaks[p]=base+(8000000u*k+length/2u)/length;
            }
            assert(ft_sync_base(tones,peaks,&found)&&found==base);
            for(unsigned p=0;p<n;++p){
                unsigned old=peaks[p];
                peaks[p]=0;
                assert(ft_sync_base(tones,peaks,&found)&&found==base);
                peaks[p]=old+50000u;
                assert(ft_sync_base(tones,peaks,&found)&&found==base);
                peaks[p]=old;
            }
            peaks[0]=peaks[1]=0;
            found=123u;assert(!ft_sync_base(tones,peaks,&found)&&found==123u);
            for(unsigned p=0;p<n;++p)peaks[p]=base;
            assert(!ft_sync_base(tones,peaks,&found));
        }
    }
    /* Rolling frequency acquisition followed immediately by data
     * collection, without needing to replay the first Costas block. */
    for(unsigned tones=4;tones<=8;tones*=2){
        unsigned n=tones==8u?7u:4u,length=tones==8u?1280u:384u;
        unsigned base=1500000u,found=0;
        ft_freq_search_t search;
        assert(ft_freq_search_start(&search,tones));
        for(unsigned p=0;p<20;++p)
            assert(!ft_freq_search_feed(&search,0,&found));
        for(unsigned p=0;p<n;++p){
            unsigned k=(unsigned)ff_sync(tones,p+(tones==4u?1u:0u));
            unsigned peak=base+(8000000u*k+length/2u)/length;
            if(p==0)peak=0;
            assert(ft_freq_search_feed(&search,peak,&found)==(p+1u==n));
        }
        assert(found==base);
        ft_phase_rx_t rx={0};
        assert(ft_phase_acquired(&rx,tones==8u?FT_MODE_8:FT_MODE_4,found,0,4));
        unsigned first=n+(tones==4u?1u:0u),len=tones==8u?79u:105u;
        assert(rx.frame.pos==first&&rx.locked==0);
        for(unsigned p=first;p<len;++p){
            int sync=ff_sync(tones,p);
            unsigned k=sync>=0?(unsigned)sync:0u;
            for(unsigned i=0;i<length;++i){
                double angle=6.283185307179586*(base/1000.0+k*8000.0/length)*i/8000;
                ff_result r=ft_phase_feed(&rx,(int16_t)lround(6000*sin(angle)));
                assert(r==(p+1u==len&&i+1u==length?FF_READY:FF_MORE));
            }
        }
        assert(rx.frame.used==174u&&rx.ready==0);
        if(tones==8u)assert(ft_adaptive_message(&rx.frame,msg,12)==FT_MSG_TEXT);
    }
    /* Continuous PCM acquisition at an unknown frequency and phase. */
    for(unsigned tones=4;tones<=8;tones*=2){
        unsigned length=tones==8u?1280u:384u,len=tones==8u?79u:105u;
        for(unsigned phase=0;phase<4;++phase){
            ft_auto_rx_t rx={0};
            assert(ft_auto_start(&rx,tones,0,4));
            for(unsigned i=0;i<2u*length+phase*length/4u;++i)
                assert(ft_auto_feed(&rx,0)==FF_MORE);
            bool ready=false;
            for(unsigned p=0;p<len&&!ready;++p){
                int sync=ff_sync(tones,p);
                unsigned k=sync>=0?(unsigned)sync:0u;
                for(unsigned i=0;i<length;++i){
                    double angle=6.283185307179586*(1500.0+k*8000.0/length)*i/8000;
                    if(ft_auto_feed(&rx,(int16_t)lround(6000*sin(angle)))==FF_READY){ready=true;break;}
                }
            }
            for(unsigned i=0;i<length&&!ready;++i)
                if(ft_auto_feed(&rx,0)==FF_READY)ready=true;
            assert(ready&&rx.rx.frame.used==174u);
            if(tones==8u)assert(ft_adaptive_message(&rx.rx.frame,msg,12)==FT_MSG_TEXT);
        }
    }
    assert(sizeof(ft_phase_rx_t)+500u<4u*sizeof(ft_pcm_stream_t));
    printf("FT four-phase acquisition state %zu bytes\\n",sizeof(ft_phase_rx_t));
    printf("FT PCM stream state %zu bytes\\n",sizeof(ft_pcm_stream_t));
    printf("FT frame: %u valid and %u silent frames; %u soft-bit checks; state %zu bytes\n",count,count,count*174,sizeof(ft_frame_t));return 0;
}
#endif
