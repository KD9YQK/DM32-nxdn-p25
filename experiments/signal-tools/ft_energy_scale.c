/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Bridge 64-bit tone energies to frame collector's 32-bit input.
 * One fixed shift per candidate preserves relative confidence across symbols.
 * Saturation is reported rather than silently wrapping. */
#include <stdint.h>
#include <stdbool.h>
bool ft_energy_scale(const uint64_t *in,uint32_t *out,unsigned tones,unsigned shift,bool *clipped)
{
    if(!in||!out||!clipped||(tones!=4&&tones!=8)||shift>63)return false;
    *clipped=false;
    for(unsigned i=0;i<tones;++i){
        uint64_t v=in[i]>>shift;
        if(v>UINT32_MAX){v=UINT32_MAX;*clipped=true;}
        out[i]=(uint32_t)v;
    }
    return true;
}
#ifdef FT_SCALE_SELFTEST
#include <assert.h>
#include <stdio.h>
int main(void){
    uint64_t in[8]={0,1,255,256,UINT32_MAX,UINT64_C(1)<<32,UINT64_MAX,UINT64_C(1)<<40};
    uint32_t out[8];bool clip;
    unsigned cases=0;
    for(unsigned n=4;n<=8;n*=2)for(unsigned s=0;s<64;++s){
        assert(ft_energy_scale(in,out,n,s,&clip));
        bool expected=false;
        for(unsigned i=0;i<n;++i){uint64_t v=in[i]>>s;expected|=v>UINT32_MAX;assert(out[i]==(v>UINT32_MAX?UINT32_MAX:v));}
        assert(clip==expected);++cases;
    }
    assert(!ft_energy_scale(in,out,8,64,&clip));
    assert(!ft_energy_scale(in,out,3,0,&clip));
    printf("FT energy scaling: %u cases passed\n",cases);return 0;
}
#endif
