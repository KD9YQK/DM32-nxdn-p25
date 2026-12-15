/* SPDX-License-Identifier: GPL-3.0-or-later */
/* POCSAG extended BCH(31,21), receive-only. Bit 0 is overall even parity. */
#include <stdint.h>
#define PS_SYNC UINT32_C(0x7cd215d8)
#define PS_IDLE UINT32_C(0x7a89c197)
static const uint16_t ps_bit_syndrome[32] = {
    0x400, 0x401, 0x402, 0x404, 0x408, 0x410, 0x420, 0x440,
    0x480, 0x500, 0x600, 0x769, 0x5bb, 0x776, 0x585, 0x70a,
    0x57d, 0x6fa, 0x69d, 0x653, 0x7cf, 0x4f7, 0x5ee, 0x7dc,
    0x4d1, 0x5a2, 0x744, 0x5e1, 0x7c2, 0x4ed, 0x5da, 0x7b4
};
static uint16_t ps_syndrome(uint32_t word)
{
    uint16_t s=0;
    for (unsigned i=0;word;++i,word>>=1)
        if (word&1u) s^=ps_bit_syndrome[i];
    return s;
}
/* Return corrected bit count (0..2), or -1; leave invalid word untouched.
 * More than three errors can masquerade as a correctable word. */
int ps_correct(uint32_t *word)
{
    uint16_t s=ps_syndrome(*word);
    if (!s) return 0;
    if (s&0x400u) {
        for (unsigned i=0;i<32;++i)
            if (s==ps_bit_syndrome[i]) { *word^=UINT32_C(1)<<i; return 1; }
    } else {
        for (unsigned i=0;i<31;++i)
            for (unsigned j=i+1;j<32;++j)
                if (s==(ps_bit_syndrome[i]^ps_bit_syndrome[j])) {
                    *word^=(UINT32_C(1)<<i)|(UINT32_C(1)<<j); return 2;
                }
    }
    return -1;
}
#ifdef PS_SELFTEST
#include <assert.h>
#include <stdio.h>
/* Independent polynomial long division checks the table and generates vectors. */
static unsigned ref(uint32_t word)
{
    unsigned parity=0;
    for(uint32_t x=word;x;x>>=1) parity^=x&1u;
    uint32_t v=word>>1;
    for(int i=30;i>=10;--i) if(v&(UINT32_C(1)<<i)) v^=UINT32_C(0x769)<<(i-10);
    return v|(parity<<10);
}
static uint32_t codeword(uint32_t data)
{
    uint32_t w=data<<11;
    w|=(ref(w)&1023u)<<1;
    return w|(ref(w)>>10);
}
int main(void)
{
    for(unsigned i=0;i<32;++i) assert(ps_bit_syndrome[i]==ref(UINT32_C(1)<<i));
    assert(ref(PS_SYNC)==0 && ref(PS_IDLE)==0);
    uint32_t vectors[]={PS_SYNC,PS_IDLE,0,codeword(0x1fffff),codeword(0x12345)};
    unsigned checked=0;
    for(unsigned v=0;v<sizeof vectors/sizeof vectors[0];++v) {
        uint32_t base=vectors[v],w=base;
        assert(ps_correct(&w)==0 && w==base); ++checked;
        for(unsigned i=0;i<32;++i) {
            w=base^(UINT32_C(1)<<i); assert(ps_correct(&w)==1 && w==base); ++checked;
            for(unsigned j=i+1;j<32;++j) {
                w=base^(UINT32_C(1)<<i)^(UINT32_C(1)<<j);
                assert(ps_correct(&w)==2 && w==base); ++checked;
                for(unsigned k=j+1;k<32;++k) {
                    uint32_t bad=base^(UINT32_C(1)<<i)^(UINT32_C(1)<<j)^(UINT32_C(1)<<k);
                    w=bad; assert(ps_correct(&w)==-1 && w==bad); ++checked;
                }
            }
        }
    }
    printf("POCSAG BCH: %u codeword cases passed\n",checked);
    return 0;
}
#endif
