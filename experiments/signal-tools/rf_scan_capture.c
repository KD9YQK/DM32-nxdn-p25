/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Radio-task-side collector for a bounded 65-position Frequency Scan raster.
 * Caller supplies the current tune ID and settled raw RSSI, before thresholding.
 * One owner; publish a copy of the completed row using the existing view lock.
 * No tuning, TX, or audio control. Zero nibble means below display floor or no measurement. */
#include <stdint.h>
#include <stdbool.h>
#include "waterfall_core.c"

typedef struct {
    uint32_t first, step, last_id, seq;
    uint8_t pending[33], row[33];
    int16_t pending_peak, row_peak; // 0 means no displayed measurement
    uint8_t last_bin, pending_peak_bin, row_peak_bin, center_bin;
    bool seen;
} rf_capture_t;

bool rf_capture_reset(rf_capture_t *c, uint32_t first, uint32_t step)
{
    if (!c || !first || !step || step > (UINT32_MAX-first)/64u) return false;
    __builtin_memset(c,0,sizeof *c);c->first=first;c->step=step;c->center_bin=32;return true;
}
static uint8_t rf_capture_level(int16_t dbm)
{
    // Fixed RSSI display floor, independent of the scan discovery threshold.
    // Preserve absolute signal contrast instead of coloring idle noise.
    if(dbm <= -115) return 0;
    if(dbm >= -45) return 15;
    return (uint8_t)(1u+(unsigned)(dbm+114)*14u/69u);
}
/* Return true once a new row is published on a forward tune-ID wrap in frequency.
 * Same tune ID may improve a bin but must not publish. Stale ID, out-of-raster
 * frequency, unsettled/invalid reading never paints a bin. Invalid readings
 * still track the frequency traversal when the tune is settled. */
bool rf_capture_sample(rf_capture_t *c,uint32_t hz,uint32_t id,int16_t dbm,bool settled,bool valid)
{
    if(!c || !c->step || !settled || hz<c->first) return false;
    uint32_t delta=hz-c->first, bin=delta/c->step;
    if(bin>=65 || delta%c->step) return false;
    bool publish=false;
    if(c->seen){
        uint32_t advance=id-c->last_id;
        if(advance>=UINT32_C(0x80000000) || (!advance && bin!=c->last_bin))return false;
        if(advance && bin<=c->last_bin){
            __builtin_memcpy(c->row,c->pending,sizeof c->row);
            __builtin_memset(c->pending,0,sizeof c->pending);
            c->row_peak=c->pending_peak;c->row_peak_bin=c->pending_peak_bin;
            c->pending_peak=0;c->pending_peak_bin=0;++c->seq;publish=true;
        }
    }
    c->seen=true;c->last_id=id;c->last_bin=(uint8_t)bin;
    if(valid && dbm<0 && dbm>=-160){
        unsigned shift=(bin&1u)*4u;uint8_t *p=&c->pending[bin/2u];
        unsigned v=rf_capture_level(dbm);
        if(v>((*p>>shift)&15u))*p=(uint8_t)((*p&~(15u<<shift))|(v<<shift));
        // A saturated display color is not a tie in the measured RSSI.
        // If actual RSSI ties, prefer its measured bin nearest the center.
        int d=(int)bin-c->center_bin, old=(int)c->pending_peak_bin-c->center_bin;
        if(v && (!c->pending_peak || dbm>c->pending_peak ||
                 (dbm==c->pending_peak && d*d<old*old))){
            c->pending_peak=dbm;c->pending_peak_bin=(uint8_t)bin;
        }
    }
    return publish;
}
uint8_t rf_capture_pixel(const rf_capture_t *c,unsigned bin)
{
    return c && c->seq && bin<65?(uint8_t)((c->row[bin/2u]>>((bin&1u)*4u))&15u):0;
}
/* Legacy 64-bin prototype history adapter (native RF view uses all 65).
 * Consume completed rows under the existing view lock. Sequence is owned
 * by the consumer; do not replay a row on repeated UI refreshes.
 * A skipped producer row is represented by a blank history row. */
bool rf_capture_to_history(const rf_capture_t *c,wf_t *w,uint32_t *consumed)
{
    if(!c||!w||!consumed||!c->seen||c->first!=w->first_hz||
       c->step!=w->step_hz||!w->step_hz||w->bin)return false;
    uint32_t delta=c->seq-*consumed;
    if(!delta||delta>=UINT32_C(0x80000000))return false;
    if(delta>WF_ROWS)delta=WF_ROWS;
    while(delta>1u){
        __builtin_memset(w->history[w->next],0,WF_ROW_BYTES);
        w->next=(uint8_t)((w->next+1u)%WF_ROWS);
        if(w->count<WF_ROWS)++w->count;
        --delta;
    }
    __builtin_memcpy(w->history[w->next],c->row,WF_ROW_BYTES);
    w->next=(uint8_t)((w->next+1u)%WF_ROWS);
    if(w->count<WF_ROWS)++w->count;
    *consumed=c->seq;
    return true;
}
#ifdef RF_CAPTURE_SELFTEST
#include <assert.h>
#include <stdio.h>
int main(void){rf_capture_t c;unsigned rows=0;
    assert(!rf_capture_reset(&c,UINT32_MAX-10,1));
    assert(!rf_capture_level(-160) && !rf_capture_level(-130));
    assert(rf_capture_level(-105)<rf_capture_level(-75));
    assert(rf_capture_level(-45)==15 && rf_capture_level(-30)==15);
    assert(rf_capture_reset(&c,145000000,12500));
    uint32_t id=UINT32_MAX-15u;
    for(unsigned pass=0;pass<40;++pass){
        for(unsigned b=0;b<65;++b){
            if(b==3||b==4)continue;
            uint32_t hz=c.first+b*c.step;++id;
            assert(!rf_capture_sample(&c,hz,id,-30,false,true));
            bool pub=rf_capture_sample(&c,hz,id,-130,true,b!=5);
            assert(pub==(pass>0&&b==0));rows+=pub;
            if(b==1 || b==64)assert(!rf_capture_sample(&c,hz,id,-30,true,true));
            assert(!rf_capture_sample(&c,hz,id-1,-30,true,true));
            assert(!rf_capture_sample(&c,hz+1,id,-30,true,true));
        }
        if(pass){assert(rf_capture_pixel(&c,0)==0);assert(rf_capture_pixel(&c,1)==15&&rf_capture_pixel(&c,64)==15);
            assert(!rf_capture_pixel(&c,3)&&!rf_capture_pixel(&c,4)&&!rf_capture_pixel(&c,5));}
    }
    assert(rows==39&&c.seq==39);
    wf_t w;uint32_t consumed=37;
    assert(wf_reset(&w,c.first,c.step));
    assert(rf_capture_to_history(&c,&w,&consumed)&&consumed==39&&w.count==2);
    assert(wf_pixel(&w,0,1)==15&&!wf_pixel(&w,1,1));
    assert(!rf_capture_to_history(&c,&w,&consumed));
    c.seq+=100;
    assert(rf_capture_to_history(&c,&w,&consumed)&&w.count==WF_ROWS);
    assert(wf_pixel(&w,0,1)==15&&!wf_pixel(&w,31,1));
    consumed=UINT32_MAX;c.seq=0;
    assert(rf_capture_to_history(&c,&w,&consumed)&&consumed==0);
    assert(!rf_capture_to_history(&c,&w,&consumed));
    assert(wf_reset(&w,446000000,6250));
    ++c.seq;assert(!rf_capture_to_history(&c,&w,&consumed));
    assert(rf_capture_reset(&c,446000000,6250)&&!rf_capture_pixel(&c,1));
    // A quiet, high-RSSI bin is excluded by the caller; it must not
    // dominate the real measured peak. Saturated bins retain raw RSSI.
    assert(rf_capture_reset(&c,438010000,6250));c.center_bin=8;
    for(unsigned b=0;b<17;++b)
        assert(!rf_capture_sample(&c,c.first+b*c.step,b+1,-35-(b==8?0:5),true,b==7||b==8));
    assert(rf_capture_sample(&c,c.first,18,-40,true,false));
    assert(c.row_peak==-35 && c.row_peak_bin==8);
    assert(rf_capture_pixel(&c,7)==15 && rf_capture_pixel(&c,8)==15 && !rf_capture_pixel(&c,0));
    printf("RF capture: %u rows, skipped bins, weak RSSI, stale/rollover tune IDs passed; state %zu B\n",rows,sizeof c);return 0;
}
#endif
