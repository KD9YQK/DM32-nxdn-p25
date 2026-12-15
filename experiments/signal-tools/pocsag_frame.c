/* SPDX-License-Identifier: GPL-3.0-or-later */
/* POCSAG framing for clock-recovered, MSB-first bits. RX only.
 * Exact sync acquisition in either polarity; periodic sync accepts one error.
 * No audio slicer, clock recovery, or message text assembly in this layer. */
#include <stdbool.h>
#include "pocsag_bch.c"

typedef enum { PS_NONE, PS_LOCK, PS_LOST, PS_IDLE_WORD, PS_ADDRESS,
               PS_MESSAGE, PS_BAD_WORD } ps_kind_t;
typedef struct {
    uint32_t data; /* address: capcode; message: 20 raw payload bits */
    uint8_t function, corrections, slot;
    ps_kind_t kind;
} ps_event_t;
typedef struct {
    uint32_t shift;
    uint8_t bits, slot, seen;
    bool locked, inverted;
} ps_frame_t;

static bool ps_near_sync(uint32_t w)
{
    uint32_t diff=w^PS_SYNC;
    return !diff || !(diff&(diff-1u));
}
/* Returns one event per boundary, or PS_NONE. Slot is 0..15. */
ps_kind_t ps_frame_bit(ps_frame_t *s, bool bit, ps_event_t *e)
{
    *e=(ps_event_t){0};
    s->shift=(s->shift<<1)|(uint32_t)bit;
    if(s->seen<32) ++s->seen;
    if(!s->locked) {
        if(s->seen==32 && (s->shift==PS_SYNC || s->shift==~PS_SYNC)) {
            s->inverted=s->shift!=PS_SYNC;s->locked=true;s->bits=s->slot=0;
            return e->kind=PS_LOCK;
        }
        return PS_NONE;
    }
    if(++s->bits<32) return PS_NONE;
    s->bits=0;
    uint32_t w=s->inverted?~s->shift:s->shift;
    if(s->slot==16) {
        s->slot=0;
        if(ps_near_sync(w)) return e->kind=PS_LOCK;
        s->locked=false;
        /* Retain shift register for sliding reacquisition on following bits. */
        return e->kind=PS_LOST;
    }
    e->slot=s->slot++;
    int corrected=ps_correct(&w);
    if(corrected<0) return e->kind=PS_BAD_WORD;
    e->corrections=(uint8_t)corrected;
    if(w==PS_IDLE) return e->kind=PS_IDLE_WORD;
    if(w>>31) {
        e->data=(w>>11)&UINT32_C(0xfffff);
        return e->kind=PS_MESSAGE;
    }
    e->data=(((w>>13)&UINT32_C(0x3ffff))<<3)|(e->slot/2u);
    e->function=(uint8_t)((w>>11)&3u);
    return e->kind=PS_ADDRESS;
}
#ifdef PS_FRAME_SELFTEST
#include <assert.h>
#include <stdio.h>
/* Independent encoder using polynomial division. */
static uint32_t encode(uint32_t data)
{
    uint32_t w=data<<11,v=w>>1;
    for(int i=30;i>=10;--i)if(v&(UINT32_C(1)<<i))v^=UINT32_C(0x769)<<(i-10);
    w|=v<<1;uint32_t p=w;unsigned parity=0;
    while(p){parity^=p&1u;p>>=1;}
    return w|parity;
}
static ps_kind_t send(ps_frame_t *s,ps_event_t *e,uint32_t w,bool inv)
{
    for(int i=31;i>=1;--i)assert(ps_frame_bit(s,((w>>i)&1u)!=inv,e)==PS_NONE);
    return ps_frame_bit(s,(w&1u)!=inv,e);
}
int main(void)
{
    unsigned batches=0;
    for(unsigned inv=0;inv<2;++inv)for(unsigned offset=0;offset<32;++offset){
        ps_frame_t s={0};ps_event_t e;
        for(unsigned n=0;n<576+offset;++n)assert(ps_frame_bit(&s,(n&1u)!=inv,&e)==PS_NONE);
        assert(send(&s,&e,PS_SYNC,inv)==PS_LOCK && s.inverted==!!inv);
        for(unsigned batch=0;batch<3;++batch){
            for(unsigned slot=0;slot<16;++slot){
                uint32_t addr=0x12345u+slot,fn=slot&3u,msg=0xabcdeu+slot;
                if(slot%4==0){
                    assert(send(&s,&e,encode((addr<<2)|fn)^0x100u,inv)==PS_ADDRESS);
                    assert(e.data==(addr<<3|slot/2u)&&e.function==fn&&e.corrections==1);
                }else if(slot%4==1){
                    assert(send(&s,&e,encode(0x100000u|msg)^0x81u,inv)==PS_MESSAGE);
                    assert(e.data==msg&&e.corrections==2);
                }else if(slot%4==2){assert(send(&s,&e,PS_IDLE,inv)==PS_IDLE_WORD);}
                else {assert(send(&s,&e,PS_IDLE^7u,inv)==PS_BAD_WORD);}
                assert(e.slot==slot);
            }
            assert(send(&s,&e,PS_SYNC^(1u<<batch),inv)==PS_LOCK);
            ++batches;
        }
        for(unsigned slot=0;slot<16;++slot)assert(send(&s,&e,PS_IDLE,inv)==PS_IDLE_WORD);
        assert(send(&s,&e,0,inv)==PS_LOST && !s.locked);
        assert(send(&s,&e,PS_SYNC,!inv)==PS_LOCK && s.inverted==!inv);
    }
    printf("POCSAG frames: %u batches, 64 acquisition/reacquisition streams, state %zu bytes, event %zu bytes\n",batches,sizeof(ps_frame_t),sizeof(ps_event_t));
    return 0;
}
#endif
