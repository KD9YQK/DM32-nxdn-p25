/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Radio-task-side collector for a bounded 64-position Frequency Scan raster.
 * Caller supplies the current tune ID and settled raw RSSI, before thresholding.
 * One owner; publish a copy of the completed row using the existing view lock.
 * No tuning, TX, or audio control. Zero nibble means no measurement. */
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint32_t first, step, last_id, seq;
    uint8_t pending[32], row[32];
    uint8_t last_bin;
    bool seen;
} rf_capture_t;

bool rf_capture_reset(rf_capture_t *c, uint32_t first, uint32_t step)
{
    if (!c || !first || !step || step > (UINT32_MAX-first)/63u) return false;
    __builtin_memset(c,0,sizeof *c);c->first=first;c->step=step;return true;
}
static uint8_t rf_capture_level(int16_t dbm)
{
    if(dbm < -150) return 1;
    if(dbm >= -30) return 15;
    return (uint8_t)(1+((dbm+150)*14+60)/120);
}
/* Return true once a new row is published on a forward tune-ID wrap in frequency.
 * Same tune ID may improve a bin but must not publish. Stale ID, out-of-raster
 * frequency, unsettled/invalid reading never paints a bin. Invalid readings
 * still track the frequency traversal when the tune is settled. */
bool rf_capture_sample(rf_capture_t *c,uint32_t hz,uint32_t id,int16_t dbm,bool settled,bool valid)
{
    if(!c || !c->step || !settled || hz<c->first) return false;
    uint32_t delta=hz-c->first, bin=delta/c->step;
    if(bin>=64 || delta%c->step) return false;
    bool publish=false;
    if(c->seen){
        uint32_t advance=id-c->last_id;
        if(advance>=UINT32_C(0x80000000) || (!advance && bin!=c->last_bin))return false;
        if(advance && bin<=c->last_bin){
            __builtin_memcpy(c->row,c->pending,sizeof c->row);
            __builtin_memset(c->pending,0,sizeof c->pending);++c->seq;publish=true;
        }
    }
    c->seen=true;c->last_id=id;c->last_bin=(uint8_t)bin;
    if(valid && dbm<0 && dbm>=-160){
        unsigned shift=(bin&1u)*4u;uint8_t *p=&c->pending[bin/2u];
        unsigned v=rf_capture_level(dbm);
        if(v>((*p>>shift)&15u))*p=(uint8_t)((*p&~(15u<<shift))|(v<<shift));
    }
    return publish;
}
uint8_t rf_capture_pixel(const rf_capture_t *c,unsigned bin)
{
    return c && c->seq && bin<64?(uint8_t)((c->row[bin/2u]>>((bin&1u)*4u))&15u):0;
}
#ifdef RF_CAPTURE_SELFTEST
#include <assert.h>
#include <stdio.h>
int main(void){rf_capture_t c;unsigned rows=0;
    assert(!rf_capture_reset(&c,UINT32_MAX-10,1));
    assert(rf_capture_reset(&c,145000000,12500));
    uint32_t id=UINT32_MAX-15u;
    for(unsigned pass=0;pass<40;++pass){
        for(unsigned b=0;b<64;++b){
            if(b==3||b==4)continue;
            uint32_t hz=c.first+b*c.step;++id;
            assert(!rf_capture_sample(&c,hz,id,-30,false,true));
            bool pub=rf_capture_sample(&c,hz,id,-130,true,b!=5);
            assert(pub==(pass>0&&b==0));rows+=pub;
            if(b==1)assert(!rf_capture_sample(&c,hz,id,-30,true,true));
            assert(!rf_capture_sample(&c,hz,id-1,-30,true,true));
            assert(!rf_capture_sample(&c,hz+1,id,-30,true,true));
        }
        if(pass){assert(rf_capture_pixel(&c,0)==3);assert(rf_capture_pixel(&c,1)==15);
            assert(!rf_capture_pixel(&c,3)&&!rf_capture_pixel(&c,4)&&!rf_capture_pixel(&c,5));}
    }
    assert(rows==39&&c.seq==39);
    assert(rf_capture_reset(&c,446000000,6250)&&!rf_capture_pixel(&c,1));
    printf("RF capture: %u rows, skipped bins, weak RSSI, stale/rollover tune IDs passed; state %zu B\n",rows,sizeof c);return 0;
}
#endif
