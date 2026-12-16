#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Optional receive-only, gap-aware block API for the existing HRC tap.

The legacy tap_read ABI is unchanged. One call never crosses a physical
half-buffer boundary. Timestamp and discontinuity belong to the same block.
No new route acquisition, radio mode, or transmit capability is introduced.
"""
import sys
from pathlib import Path

def refine_waterfalls(edit):
    """Keep the muted audio display dark and carry actual rows across UI snapshots."""
    edit('core/radio/radio.h',
         'uint8_t audio_fft_row[32], audio_fft_seq;',
         'uint8_t audio_fft_rows[4][32], audio_fft_seq, audio_fft_valid, audio_fft_epoch;')
    edit('core/radio/radio_sm.c',
         '\t\tmemset(sm->view.cw.audio_fft_row, 0, sizeof sm->view.cw.audio_fft_row);\n'
         '\t\t++sm->view.cw.audio_fft_seq;',
         '\t\tsm->view.cw.audio_fft_valid = 0;\n'
         '\t\t++sm->view.cw.audio_fft_epoch;')
    edit('core/radio/radio_sm.c',
         '''\t\t\t\tcase 7:
\t\t\t\t\tif (pc_aw_aw_live_feed(&sm->audio_fft, samples[i])) {
\t\t\t\t\t\tmemcpy(sm->view.cw.audio_fft_row, sm->audio_fft.row, 32);
\t\t\t\t\t\t++sm->view.cw.audio_fft_seq;
\t\t\t\t\t\tchanged(sm);
\t\t\t\t\t}
\t\t\t\t\tbreak;''',
         '''\t\t\t\tcase 7: {
                    // The modem tap is before speaker mute; honor the real FM
                    // squelch gate here, without affecting the other decoders.
                    bool muted=sm->view.squelch && !sm->view.monitor && sm->view.state!=RS_RX;
                    if (pc_aw_aw_live_feed(&sm->audio_fft, muted?0:samples[i])) {
                        uint8_t *row=sm->view.cw.audio_fft_rows[sm->view.cw.audio_fft_seq & 3u];
                        if(muted) memset(row,0,32);
                        else memcpy(row,sm->audio_fft.row,32);
                        ++sm->view.cw.audio_fft_seq;
                        if(sm->view.cw.audio_fft_valid<4u) ++sm->view.cw.audio_fft_valid;
                        changed(sm);
                    }
                    break;
                }''')
    p='core/ui/ui_menus.c'
    edit(p, 'static uint8_t audio_hist[24][32], audio_next, audio_count, audio_seq;',
         '#define AUDIO_HIST_ROWS 40u\n'
         'static uint8_t audio_hist[AUDIO_HIST_ROWS][32], audio_next, audio_count, audio_seq, audio_epoch;')
    edit(p,'audio_seq = ui_view()->cw.audio_fft_seq;',
         'audio_seq = ui_view()->cw.audio_fft_seq;\n    audio_epoch=ui_view()->cw.audio_fft_epoch;')
    edit(p,'''    if (v->cw.data_rx == 7) {
        unsigned delta = (uint8_t)(v->cw.audio_fft_seq - audio_seq);
        if (delta) {
            /* The view publishes only the newest FFT row. Never insert
             * artificial zero rows for intermediate unpublished frames.
             * Scroll once per observed snapshot, preserving real samples. */
            memcpy(audio_hist[audio_next], v->cw.audio_fft_row, 32);
            audio_next = (uint8_t)((audio_next+1u)%24u);
            if (audio_count<24u) ++audio_count;
            audio_seq = v->cw.audio_fft_seq;
        }
    }''',
         '''    if(v->cw.data_rx==7){
        unsigned valid=v->cw.audio_fft_valid;
        unsigned delta=(uint8_t)(v->cw.audio_fft_seq-audio_seq);
        if(audio_epoch!=v->cw.audio_fft_epoch){
            audio_epoch=v->cw.audio_fft_epoch;
            delta=valid; // a capture gap is not a fabricated black row
        }
        if(delta>valid) delta=valid;
        if(delta>4u) delta=4u;
        uint8_t first=(uint8_t)(v->cw.audio_fft_seq-delta);
        while(delta--){
            memcpy(audio_hist[audio_next],v->cw.audio_fft_rows[first++ & 3u],32);
            audio_next=(uint8_t)((audio_next+1u)%AUDIO_HIST_ROWS);
            if(audio_count<AUDIO_HIST_ROWS) ++audio_count;
        }
        audio_seq=v->cw.audio_fft_seq;
    }''')
    edit(p,'''    gfx_text(f,2,top,data_rx_status(v,7,"0 - 4 kHz  Relative level"),ui_col.fg);
    top += f->h+3;
    int w=gfx_width(), h=ui_layout.hint_y-top-2;
    if (w>0 && h>0) {
        for (unsigned y=0; y<audio_count; ++y) {
            const uint8_t *row=audio_hist[(audio_next+23u-y)%24u];
            int y0=top+(int)y*h/24, y1=top+(int)(y+1u)*h/24;
            if(y1<=y0)continue;
            unsigned start=0, prev=row[0]&15u;
            for(unsigned x=1;x<=64u;++x){
                unsigned next=x<64u?(row[x/2u]>>((x&1u)*4u))&15u:16u;
                if(next==prev)continue;
                int x0=(int)start*w/64, x1=(int)x*w/64;
                /* RGB565 thermal ramp: black, blue, cyan, yellow, red. */
                unsigned r=prev>7u?(prev-7u)*31u/8u:0u;
                unsigned g=prev>8u?(15u-prev)*63u/7u:prev*63u/8u;
                unsigned b=prev<8u?prev*31u/7u:(15u-prev)*31u/7u;
                uint16_t color=(uint16_t)((r<<11)|(g<<5)|b);
                if(x1>x0)gfx_fill(x0,y0,x1-x0,y1-y0,color);
                start=x;prev=next;
            }
        }
    }''',
         '''    bool muted=v->squelch && !v->monitor && v->state!=RS_RX;
    const char *status=data_rx_status(v,7,muted?"Squelch closed":"Audio spectrum");
    gfx_text(f,2,top,status,ui_col.fg);
    // RF strength is separate from the relative demodulated audio power.
    if(v->cw.active && v->cw.data_rx==7 && v->rssi_dbm<0 && v->rssi_dbm>=-160){
        char rssi[16];sbuf_t b;sb_init(&b,rssi,sizeof rssi);
        sb_i32(&b,v->rssi_dbm);sb_str(&b," dBm");
        int x=gfx_width()-gfx_text_width(f,rssi)-1;
        if(x>gfx_text_width(f,status)+4)gfx_text(f,x,top,rssi,ui_col.dim);
    }
    top+=f->h+2;
    static const color_t heat[16]={
        0, RGB565(0,0,20), RGB565(0,0,40), RGB565(0,0,72),
        RGB565(0,15,108), RGB565(0,42,148), RGB565(0,80,175),
        RGB565(0,125,180), RGB565(0,185,175), RGB565(0,215,100),
        RGB565(75,235,35), RGB565(185,245,0), RGB565(255,210,0),
        RGB565(255,140,0), RGB565(255,65,0), RGB565(255,25,0)
    };
    int w=gfx_width(), bottom=ui_layout.hint_y-f->h-1, h=bottom-top;
    if(w>=64 && h>=20){
        int trace=h/4, base=top+trace-1, water=base+2, wh=bottom-water;
        gfx_fill(0,top,w,h,0);
        gfx_hline(0,base,w,RGB565(64,64,64));
        if(audio_count && !muted && v->cw.samples_live){
            const uint8_t *row=audio_hist[(audio_next+AUDIO_HIST_ROWS-1u)%AUDIO_HIST_ROWS];
            for(unsigned x=0;x<64u;++x){
                unsigned q=(row[x/2u]>>((x&1u)*4u))&15u;
                int bh=(int)q*(trace-1)/15;
                int x0=(int)x*w/64,x1=(int)(x+1u)*w/64;
                if(bh)gfx_fill(x0,base-bh,x1-x0,bh,heat[q]);
            }
        }
        // Newest time at top; no invented rows, black means quiet.
        unsigned rows=(unsigned)wh<AUDIO_HIST_ROWS?(unsigned)wh:AUDIO_HIST_ROWS;
        unsigned age_limit=audio_count<rows?audio_count:rows;
        unsigned j=(audio_next+AUDIO_HIST_ROWS-1u)%AUDIO_HIST_ROWS;
        for(unsigned age=0;age<age_limit;++age){
            const uint8_t *row=audio_hist[j];
            j=j?j-1u:AUDIO_HIST_ROWS-1u;
            int y0=water+(int)age*wh/(int)rows,y1=water+(int)(age+1u)*wh/(int)rows;
            unsigned start=0,prev=row[0]&15u;
            for(unsigned x=1;x<=64u;++x){
                unsigned q=x<64u?(row[x/2u]>>((x&1u)*4u))&15u:16u;
                if(q==prev)continue;
                int x0=(int)start*w/64,x1=(int)x*w/64;
                if(prev && x1>x0)gfx_fill(x0,y0,x1-x0,y1-y0,heat[prev]);
                start=x;prev=q;
            }
        }
        gfx_text(f,1,bottom,"0",ui_col.dim);
        gfx_text(f,w/2-gfx_text_width(f,"2k")/2,bottom,"2k",ui_col.dim);
        gfx_text(f,w-gfx_text_width(f,"4kHz")-1,bottom,"4kHz",ui_col.dim);
    }''')
    # The actual state-machine regression sends nonzero PCM before and after
    # opening the simulated squelch. Other receivers keep unmuted capture.
    edit('tests/host/radioCoreTest.c',
         'if(modes[k]==1) CHECK(strcmp(sm.view.cw.text,"1")==0);',
         '''if(modes[k]==1) CHECK(strcmp(sm.view.cw.text,"1")==0);
        if(modes[k]==7){
            CHECK(sm.view.cw.audio_fft_valid==2);
            for(unsigned r=0;r<4;r++) for(unsigned i=0;i<32;i++)
                CHECK(!sm.view.cw.audio_fft_rows[r][i]);
            sm.view.squelch=0; // open audio, no change in the PCM test tone
            for(unsigned b=0;b<2;b++){
                fm_pos=0;fm_count=256;
                for(unsigned i=0;i<256;i++)
                    fm_samples[i]=(int16_t)(18000.0*sin(6.283185307179586*i/8.0));
                now+=32;radio_sm_tick(&sm,now);
            }
            CHECK(sm.view.cw.audio_fft_valid==3);
            uint8_t row=(uint8_t)(sm.view.cw.audio_fft_seq-1u)&3u;
            CHECK((sm.view.cw.audio_fft_rows[row][7]>>4)>=10);
        }''')
    edit('tests/host/radioCoreTest.c',
         'CHECK(!sm.view.cw.samples_live && sm.view.cw.active);\n        req(RREQ_CW_TOOL,CW_RX_STOP);',
         'CHECK(!sm.view.cw.samples_live && sm.view.cw.active);\n'
         '        if(modes[k]==7) CHECK(!sm.view.cw.audio_fft_valid);\n'
         '        req(RREQ_CW_TOOL,CW_RX_STOP);')


    edit('tests/host/uiSignalToolsTest.c',
         '\tmorse_send_test(screen);\n\tif (failures)',
         '\tmorse_send_test(screen);\n'+
         '''    // Center on the current RX and preserve equal lower/upper offsets.
    sim_reset(screen,SIM_MAP_K);
    if(run("vfokey dlmode:fm 1 4 5 5 ok")){
        ui_push(SCR_MONITOR_SCAN,0);
        CHECK(select_named_tool(SCR_MONITOR_SCAN,"Center on RX"));
        const ui_scr_def_t *menu=ui_scr[SCR_MONITOR_SCAN];
        ui_item_t lo={0},hi={0},step={0};
        menu->item(2,&lo);menu->item(3,&hi);menu->item(4,&step);
        double low=0,high=0;
        CHECK(sscanf(lo.value,"%lf",&low)==1 && sscanf(hi.value,"%lf",&high)==1);
        CHECK(low<145.5 && high>145.5 && low+high>290.99999 && low+high<291.00001);
        CHECK(step.value[0]);
        CHECK(run("back"));
    }
    if (failures)''')
    # Set a symmetric 33-bin (or smaller near a band edge) raster around the
    # currently selected receive frequency. The chosen step controls the span.
    edit('core/ui/ui_menus.c',
         'MS_STEP, MS_RSSI, MS_FILTER, MS_CONFIG_COUNT };',
         'MS_STEP, MS_RSSI, MS_FILTER, MS_CENTER, MS_CONFIG_COUNT };')
    edit('core/ui/ui_menus.c',
         'static const tr_id_t names[] = {\n\t\tTRN(MSCAN_START, "Start sweep"),',
         '''if(i==MS_CENTER){
        str_copy(it->label,sizeof it->label,"Center on RX");
        sbuf_t value;
        sb_init(&value,it->value,sizeof it->value);
        sb_freq(&value,ui_view()->ch.rx_hz);
        return;
    }
    static const tr_id_t names[] = {
        TRN(MSCAN_START, "Start sweep"),''')
    edit('core/ui/ui_menus.c',
         '\tif (i == MS_START) {\n\t\tstatic const uint8_t filters[] = {',
         '''    if(i==MS_CENTER){
        uint32_t hz=ui_view()->ch.rx_hz, step=monitor_steps[monitor_step];
        for(uint8_t band=0;band<board_band_count();++band){
            if(!monitor_supported_band(band))continue;
            const band_t *b=&board.bands[band];
            if(hz<b->lo_hz || hz>b->hi_hz)continue;
            uint32_t n=(hz-b->lo_hz)/step, high=(b->hi_hz-hz)/step;
            if(n>high)n=high;
            if(n>16u)n=16u;
            if(!n)continue;
            monitor_set_band(band);
            monitor_lo=hz-n*step;monitor_hi=hz+n*step;
            ui_toast("RX centered; start sweep");
            return;
        }
        ui_toast("Too close to RX band edge");
        return;
    }
    if (i == MS_START) {
        static const uint8_t filters[] = {''')

def integrate(tree):
    edits = {}
    def edit(rel, old, new):
        p=tree/rel
        s=edits[p] if p in edits else p.read_text()
        if s.count(old)!=1:
            raise RuntimeError('Baseband block anchor missing/ambiguous: '+old)
        edits[p]=s.replace(old,new)
    p='hal/hal_baseband.h'
    edit(p,'uint32_t (*rx_time_us)(void);',
         'uint32_t (*rx_time_us)(void);\n'
         '\t// Optional read bounded to one contiguous physical block; metadata valid only if return > 0.\n'
         '\tuint16_t (*rx_block)(int16_t *buf, uint16_t max, uint32_t *first_us, bool *gap);')
    p='drivers/modem/hrc7000/hrc7000_air.h'
    edit(p,'uint16_t hrc7000_air_tap_read(hrc7000_air_t *a, int16_t *buf, uint16_t max);',
         'uint16_t hrc7000_air_tap_read(hrc7000_air_t *a, int16_t *buf, uint16_t max);\n'
         'uint16_t hrc7000_air_tap_block(hrc7000_air_t *a, int16_t *buf, uint16_t max, uint32_t *first_us, bool *gap);')
    p='drivers/modem/hrc7000/hrc7000_air.c'
    edit(p,'a->st.no_half++;\n\t\treturn;',
         'a->st.no_half++;\n\t\ta->gap = true;\n\t\treturn;')
    edit(p,'uint32_t hrc7000_air_tap_time(const hrc7000_air_t *a)\n{',
         '''uint16_t hrc7000_air_tap_block(hrc7000_air_t *a, int16_t *buf, uint16_t max,
                               uint32_t *first_us, bool *gap)
{
    if (!a->tap || !buf || !max || !first_us || !gap) return 0;
    uint32_t t = a->tail, n = a->head - t;
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (!n) return 0;
    uint32_t left = HALF - t % HALF;
    if (n > left) n = left;
    if (n > max) n = max;
    // Producer cannot recycle this half while tail still points into it.
    *first_us = sample_time(a, t);
    *gap = (t % HALF == 0) && a->gap_half[(t / HALF) % 2u];
    for (uint32_t i = 0; i < n; ++i)
        buf[i] = a->buf->ring[(t+i) % HRC7000_AIR_RING];
    __atomic_thread_fence(__ATOMIC_RELEASE);
    a->tail = t+n;
    return (uint16_t)n;
}

uint32_t hrc7000_air_tap_time(const hrc7000_air_t *a)
{''')
    p='platform/hrc7000/dmr_glue.c'
    edit(p,'const hal_baseband_t hrc_baseband = {',
         '''HRC_FLASHFUNC static uint16_t tap_block(int16_t *buf, uint16_t max, uint32_t *first_us, bool *gap)
{
    return air_on ? hrc7000_air_tap_block(AIR, buf, max, first_us, gap) : 0;
}

const hal_baseband_t hrc_baseband = {''')
    edit(p,'.rx_time_us = tap_time,','.rx_time_us = tap_time, .rx_block = tap_block,')
    p='tests/host/hrc7000AirTest.c'
    # Exercise the actual modem implementation with existing simulated interrupts.
    edit(p,'static void test_rx_session(void)\n{',
         '''static void test_tap_blocks(void)
{
    setup();
    int16_t out[600];
    uint32_t stamp = 0;
    bool gap = false;
    CHECK(hrc7000_air_tap_block(A, out, 600, &stamp, &gap) == 0);
    CHECK(hrc7000_air_tap_start(A));
    copy_half();
    copy_half();
    copy_half(); // third half dropped: do not cross into it
    CHECK(A->st.overruns == 1);
    CHECK(hrc7000_air_tap_block(A, out, 17, &stamp, &gap) == 17);
    CHECK(gap && stamp == sample_t[(uint16_t)out[0]]);
    CHECK(hrc7000_air_tap_block(A, out, 600, &stamp, &gap) == HALF-17);
    CHECK(!gap && stamp == sample_t[(uint16_t)out[0]]);
    CHECK(hrc7000_air_tap_block(A, out, 600, &stamp, &gap) == HALF);
    CHECK(!gap && stamp == sample_t[(uint16_t)out[0]]);
    CHECK(hrc7000_air_tap_block(A, out, 600, &stamp, &gap) == 0);
    copy_half();
    CHECK(hrc7000_air_tap_block(A, out, 600, &stamp, &gap) == HALF);
    CHECK(gap && stamp == sample_t[(uint16_t)out[0]]);
    REG(C7_FM_ADDR_SW) = 0;
    REG(C7_SYS_INTERP_LIST) = C7_SYS_FM_RX;
    hrc7000_air_isr_sys(A);
    REG(C7_SYS_INTERP_LIST) = 0;
    CHECK(A->st.no_half == 1);
    copy_half();
    CHECK(hrc7000_air_tap_block(A, out, 600, &stamp, &gap) == HALF);
    CHECK(gap && stamp == sample_t[(uint16_t)out[0]]);
    hrc7000_air_tap_stop(A);
    CHECK(dmr_set_up() && lock_depth == 0 && rf_on == 0);
    CHECK(hrc7000_air_tap_block(A, out, 600, &stamp, &gap) == 0);
    printf("Gap-aware baseband block tests passed\\n");
}

static void test_rx_session(void)
{''')
    edit(p,'\ttest_tap();','\ttest_tap();\n\ttest_tap_blocks();')
    # Expose an explicit eligibility check rather than treating arbitrary
    # FM speaker PCM as a discriminator. The HRC provider advertises
    # 8 kHz mono, DC to 3 kHz (band edges still need bench measurement).
    edit('hal/hal_baseband.h', '\n#endif\n',
         '''
/* Receive-only paging requires DC-coupled mono discriminator data.
 * A provider with unknown or AC-coupled response is not a fallback. */
static inline bool hal_baseband_paging_ready(const hal_baseband_t *b)
{
    return b && b->rx_rate_hz == 8000u && b->rx_channels == 1u &&
           b->rx_lo_hz == 0u && b->rx_hi_hz >= 2400u &&
           b->rx_start && b->rx_stop && b->rx_block;
}

#endif
''')
    # Generate the paging implementation from the tested decoder chain.
    # Compile in a private translation unit namespace before enabling ownership.
    import re
    root=Path(__file__).resolve().parents[1]/'experiments/signal-tools'
    src='\n'.join(re.split(r'^#ifdef [A-Z0-9_]*SELFTEST',
                 (root/(name+'.c')).read_text(),maxsplit=1,flags=re.M)[0]
                 for name in ('pocsag_bch','pocsag_frame','pocsag_pcm','pocsag_message','pocsag_auto'))
    src=re.sub(r'^#include "[^"]+"\s*$', '',src,flags=re.M)
    names=re.compile(r'\b(?:ps_|pc_|pm_|pa_|PS_|PC_|PM_|PA_)[A-Za-z0-9_]+\b')
    src=names.sub(lambda m:'paging_'+m.group(),src)
    type_rx=re.compile(r'^(?:typedef (?:struct|enum)\s*\{[^}]*\}\s+\w+;|typedef void \(\*\w+\)[^;]+;|enum\s*\{[^}]*\};)',re.M)
    types='\n'.join(m.group() for m in type_rx.finditer(src))
    edits[tree/'core/radio/pc_paging_types.h']=(
        '#ifndef PC_PAGING_TYPES_H\n#define PC_PAGING_TYPES_H\n#include <stdint.h>\n#include <stdbool.h>\n'
        +types+'\n#endif\n')
    edits[tree/'core/radio/pc_paging_impl.inc']=(
        '#include "radio/pc_paging_types.h"\n'+type_rx.sub('',src))
    # Keep decoder and its published view distinct. The decoder shares
    # the existing audio workspace; no additional live audio buffer.
    p=tree/'core/radio/radio_sm.h'
    edits[p]='#include "radio/pc_paging_types.h"\n'+p.read_text()
    edit('core/radio/radio_sm.h','pc_aw_aw_live_t audio_fft; };',
         'pc_aw_aw_live_t audio_fft; paging_pa_t paging_rx; };')
    p=tree/'core/radio/radio.h'
    edits[p]='#include "radio/pc_paging_types.h"\n'+p.read_text()
    edit('core/radio/radio.h','uint8_t audio_fft_row[32], audio_fft_seq;',
         'uint8_t audio_fft_row[32], audio_fft_seq;\n\t\tpaging_pa_view_t paging;')
    # Keep paging capture separate from the speaker-audio consumer.
    # Existing CW tool cancellation handles PTT, retuning and navigation.
    edit('core/radio/radio_sm.h','bool cw_capture;',
         'bool cw_capture, paging_capture;')
    p='core/radio/radio_sm.c'
    edit(p,'#include "radio/pc_aw_impl.inc"',
         '#include "radio/pc_aw_impl.inc"\n#include "hal_baseband.h"\n#include "radio/pc_paging_impl.inc"')
    edit(p,'static void cw_receive_stop(radio_sm_t *sm)\n{\n',
         'static void cw_receive_stop(radio_sm_t *sm)\n{\n'
         '\tif (sm->paging_capture) {\n'
         '\t\tsm->paging_capture = false;\n'
         '\t\tboard.baseband->rx_stop();\n'
         '\t\tpaging_pa_gap(&sm->paging_rx, paging_pa_view_emit, &sm->view.cw.paging);\n'
         '\t}\n')
    edit(p,'static void cw_tool_tick(radio_sm_t *sm, uint32_t now_ms)\n{',
         '''/* Bound discriminator drain to the existing audio task budget.
 * Never join PCM across hardware gaps; stop capture on invalid provider
 * output or prolonged absence instead of decoding stale samples. */
static void paging_receive_tick(radio_sm_t *sm, uint32_t now_ms)
{
    const hal_baseband_t *b=board.baseband;
    int16_t samples[128];
    for(unsigned budget=1024u;budget;){
        unsigned max=budget<128u?budget:128u;
        uint32_t stamp=0,seq=sm->view.cw.paging.seq;
        bool gap=false;
        uint16_t n=b->rx_block(samples,(uint16_t)max,&stamp,&gap);
        if(n>max){
            cw_receive_stop(sm);sm->view.cw.refused=true;changed(sm);return;
        }
        if(!n)break;
        budget-=n;sm->cw_sample_last_ms=now_ms;
        (void)paging_pa_view_block(&sm->paging_rx,&sm->view.cw.paging,
                                  true,b->rx_rate_hz,samples,n,stamp,gap);
        if(seq!=sm->view.cw.paging.seq)changed(sm);
    }
    if(now_ms-sm->cw_sample_last_ms>CW_AUDIO_STALL_MS){
        cw_receive_stop(sm);sm->view.cw.refused=true;changed(sm);
    }
}

static void cw_tool_tick(radio_sm_t *sm, uint32_t now_ms)
{''')
    edit(p,'if (sm->cw_capture) {\n\t\tcw_receive_audio(sm, now_ms);',
         'if (sm->paging_capture) {\n\t\tpaging_receive_tick(sm, now_ms);\n\t\treturn;\n\t}\n'
         '\tif (sm->cw_capture) {\n\t\tcw_receive_audio(sm, now_ms);')
    edit('core/radio/radio.h','CW_RX_FT4_START, CW_RX_AUDIO_FFT_START\n',
         'CW_RX_FT4_START, CW_RX_AUDIO_FFT_START, CW_RX_PAGING_ALPHA, CW_RX_PAGING_NUMERIC\n')
    edit('core/radio/radio_task.c','action <= CW_RX_AUDIO_FFT_START',
         'action <= CW_RX_PAGING_NUMERIC')
    edit(p,'case CW_RX_AUDIO_FFT_START:\n\tcase CW_RX_RF_START:',
         'case CW_RX_AUDIO_FFT_START:\n\tcase CW_RX_PAGING_ALPHA:\n\tcase CW_RX_PAGING_NUMERIC:\n\tcase CW_RX_RF_START:')
    edit(p,'if (!sm->view.cw.rf_envelope) {\n\t\t\t\tconst hal_afsk_t *h = board.afsk;',
         '''if ((uint8_t)control == CW_RX_PAGING_ALPHA || (uint8_t)control == CW_RX_PAGING_NUMERIC) {
                const hal_baseband_t *b=board.baseband;
                if(!hal_baseband_paging_ready(b)){
                    sm->view.cw.refused=true;break;
                }
#if CONFIG_APRS_RX
                aprs_rx_stop();
#endif
#if RADIO_MDC_RX
                mdc_rx_stop(sm);
#endif
                activity(sm, now_ms);
#if CONFIG_BATTERY_SAVE
                if(sm->save_asleep && board.radio->rx_sleep != NULL)
                    board.radio->rx_sleep(false);
                sm->save_on=sm->save_asleep=sm->view.rx_sleeping=false;
#endif
                if(!b->rx_start()){
                    sm->view.cw.refused=true;break;
                }
                sm->paging_capture=true;
            } else if (!sm->view.cw.rf_envelope) {
                const hal_afsk_t *h = board.afsk;''')
    edit(p,'(uint8_t)control == CW_RX_AUDIO_FFT_START ? 7 : 0;',
         '(uint8_t)control == CW_RX_AUDIO_FFT_START ? 7 : (uint8_t)control == CW_RX_PAGING_ALPHA ? 8 : (uint8_t)control == CW_RX_PAGING_NUMERIC ? 9 : 0;')
    edit(p,'sm->view.cw.data_rx = (uint8_t)control == CW_RX_DTMF_START',
         'if(sm->paging_capture) {\n'
         '\t\t\t\tpaging_pa_reset(&sm->paging_rx, (uint8_t)control == CW_RX_PAGING_NUMERIC);\n'
         '\t\t\t\tmemset(&sm->view.cw.paging,0,sizeof sm->view.cw.paging);\n'
         '\t\t\t}\n\t\t\tsm->view.cw.data_rx = (uint8_t)control == CW_RX_DTMF_START')
    # POCSAG receive screens share the existing tool navigation and
    # stop action. Keep numeric/alpha explicit rather than guessing.
    edit('core/ui/ui_nav.h','SCR_FT4_RX, SCR_AUDIO_FFT,',
         'SCR_FT4_RX, SCR_AUDIO_FFT, SCR_PAGING_ALPHA, SCR_PAGING_NUMERIC,')
    p='core/ui/ui_menus.c'
    edit(p,'static uint8_t audio_hist[24][32]', '''static void paging_alpha_enter(void)
{
    radio_req_cw(CW_RX_PAGING_ALPHA,0,0);
}
static void paging_numeric_enter(void)
{
    radio_req_cw(CW_RX_PAGING_NUMERIC,0,0);
}
static bool paging_alpha_key(const input_event_t *ev)
{
    return data_rx_key(ev,8,CW_RX_PAGING_ALPHA);
}
static bool paging_numeric_key(const input_event_t *ev)
{
    return data_rx_key(ev,9,CW_RX_PAGING_NUMERIC);
}
static void paging_draw(bool numeric)
{
    const radio_view_t *v=ui_view();
    const paging_pa_view_t *m=&v->cw.paging;
    gfx_clear(ui_col.bg);
    int y=ui_draw_top(v,&ui_st,numeric?"POCSAG numeric":"POCSAG alpha",NULL)+3;
    const font_t *f=ui_layout.tiny;
    unsigned mode=numeric?9u:8u;
    gfx_text(f,2,y,v->cw.refused?"Capture unavailable":
        v->cw.active && v->cw.data_rx==mode?"Auto 512/1200/2400":"Stopped",ui_col.fg);
    y+=f->h+3;
    if(m->seq && !!(m->flags & paging_PA_VIEW_NUMERIC)==numeric){
        char id[16]="ID ";
        uint32_t cap=m->capcode;
        for(unsigned i=0;i<7u;++i){id[9u-i]=(char)('0'+cap%10u);cap/=10u;}
        id[10]=' ';id[11]='F';id[12]=(char)('0'+(m->function&3u));id[13]=0;
        gfx_text(f,2,y,id,ui_col.rx);y+=f->h+2;
        if(m->flags & (paging_PA_VIEW_DAMAGED|paging_PA_VIEW_TRUNCATED)){
            gfx_text(f,2,y,(m->flags & paging_PA_VIEW_DAMAGED)?"Incomplete message":"Truncated message",ui_col.dim);
            y+=f->h+2;
        }
        for(unsigned off=0;off<m->length && off<80u && y<ui_layout.hint_y-f->h;){
            char line[17];unsigned n=0;
            while(n<16u && off<m->length && off<80u)line[n++]=m->text[off++];
            line[n]=0;gfx_text(f,2,y,line,ui_col.fg);y+=f->h+1;
        }
    }else{
        gfx_text(f,2,y,"Waiting for page",ui_col.dim);
    }
    ui_draw_bottom(&ui_st,"OK start/stop  Back");
    ui_draw_banner(&ui_st);
}
static void paging_alpha_draw(void){paging_draw(false);}
static void paging_numeric_draw(void){paging_draw(true);}
static const ui_scr_def_t paging_alpha_screen={
    .name="paging_alpha",.flags=SF_FIELD,.draw=paging_alpha_draw,
    .key=paging_alpha_key,.enter=paging_alpha_enter,.leave=data_rx_stop,
};
static const ui_scr_def_t paging_numeric_screen={
    .name="paging_numeric",.flags=SF_FIELD,.draw=paging_numeric_draw,
    .key=paging_numeric_key,.enter=paging_numeric_enter,.leave=data_rx_stop,
};
static uint8_t audio_hist[24][32]''')
    edit(p,'(CONFIG_CW ? 8u : 0u)','(CONFIG_CW ? 10u : 0u)')
    ui=tree/p
    if edits[ui].count('signal_tools_count() - 7u')!=4:
        raise RuntimeError('Paging menu offset mismatch')
    edits[ui]=edits[ui].replace('signal_tools_count() - 7u','signal_tools_count() - 9u')
    edit(p,'"FT4 receive", "Audio waterfall"};',
         '"FT4 receive", "Audio waterfall", "POCSAG alpha", "POCSAG numeric"};')
    edit(p,'SCR_FT4_RX, SCR_AUDIO_FFT};',
         'SCR_FT4_RX, SCR_AUDIO_FFT, SCR_PAGING_ALPHA, SCR_PAGING_NUMERIC};')
    edit(p,'[SCR_AUDIO_FFT] = &audio_fft_screen,',
         '[SCR_AUDIO_FFT] = &audio_fft_screen,\n\t[SCR_PAGING_ALPHA] = &paging_alpha_screen,\n\t[SCR_PAGING_NUMERIC] = &paging_numeric_screen,')
    # FT2 shares FT8/FT4's existing receiver state; keep paging mode IDs stable.
    edit('core/radio/radio.h','CW_RX_PAGING_ALPHA, CW_RX_PAGING_NUMERIC\n',
         'CW_RX_PAGING_ALPHA, CW_RX_PAGING_NUMERIC, CW_RX_FT2_START\n')
    edit('core/radio/radio_task.c','action <= CW_RX_PAGING_NUMERIC',
         'action <= CW_RX_FT2_START')
    p='core/radio/radio_sm.c'
    edit(p,'case CW_RX_PAGING_NUMERIC:\n\tcase CW_RX_RF_START:',
         'case CW_RX_PAGING_NUMERIC:\n\tcase CW_RX_FT2_START:\n\tcase CW_RX_RF_START:')
    edit(p,'(uint8_t)control == CW_RX_PAGING_NUMERIC ? 9 : 0;',
         '(uint8_t)control == CW_RX_PAGING_NUMERIC ? 9 : (uint8_t)control == CW_RX_FT2_START ? 10 : 0;')
    edit(p,'if (sm->view.cw.data_rx == 5 || sm->view.cw.data_rx == 6)\n'
         '\t\t(void)pc_ft_ft_auto_start(&sm->ft_rx, sm->view.cw.data_rx == 5 ? 8u : 4u, 0, 4);',
         'if (sm->view.cw.data_rx == 5 || sm->view.cw.data_rx == 6 || sm->view.cw.data_rx == 10)\n'
         '\t\t(void)pc_ft_ft_auto_start_mode(&sm->ft_rx, sm->view.cw.data_rx == 10 ? pc_ft_FT_MODE_2 :\n'
         '\t\t\tsm->view.cw.data_rx == 5 ? pc_ft_FT_MODE_8 : pc_ft_FT_MODE_4, 0, 4);')
    edit(p,'case 5: case 6:\n',
         'case 5: case 6: case 10:\n')
    # Expose a real receive screen only, not a promise of decoded FT2 messages.
    edit('core/ui/ui_nav.h','SCR_PAGING_ALPHA, SCR_PAGING_NUMERIC,',
         'SCR_PAGING_ALPHA, SCR_PAGING_NUMERIC, SCR_FT2_RX,')
    p='core/ui/ui_menus.c'
    edit(p,'#undef PC_DATA_SCREEN',
         'PC_DATA_SCREEN(ft2_rx, 10, CW_RX_FT2_START, "FT2 receive", "Experimental FT2 audio")\n'
         '#undef PC_DATA_SCREEN')
    edit(p,'(CONFIG_CW ? 10u : 0u)','(CONFIG_CW ? 11u : 0u)')
    ui=tree/p
    if edits[ui].count('signal_tools_count() - 9u')!=4:
        raise RuntimeError('FT2 menu offset mismatch')
    edits[ui]=edits[ui].replace('signal_tools_count() - 9u','signal_tools_count() - 10u')
    edit(p,'"FT4 receive", "Audio waterfall", "POCSAG alpha", "POCSAG numeric"};',
         '"FT4 receive", "FT2 receive", "Audio waterfall", "POCSAG alpha", "POCSAG numeric"};')
    edit(p,'SCR_FT4_RX, SCR_AUDIO_FFT, SCR_PAGING_ALPHA, SCR_PAGING_NUMERIC};',
         'SCR_FT4_RX, SCR_FT2_RX, SCR_AUDIO_FFT, SCR_PAGING_ALPHA, SCR_PAGING_NUMERIC};')
    edit(p,'[SCR_PAGING_NUMERIC] = &paging_numeric_screen,',
         '[SCR_PAGING_NUMERIC] = &paging_numeric_screen,\n\t[SCR_FT2_RX] = &ft2_rx_screen,')
    # The VFO quick-context shortcut remains, but expose the same menu from
    # the ordinary Tools list too. Append, keeping every existing row stable.
    edit('core/ui/ui_menus.c','static const ui_scr_def_t tools_screen = {',
         '''#if CONFIG_MONITOR_SCAN || CONFIG_CW
static uint16_t pc_tools_count(void) { return tools_count() + 1u; }
static void pc_tools_item(uint16_t row, ui_item_t *it)
{
    if (row < tools_count()) { tools_item(row, it); return; }
    if (row == tools_count()) {
        str_copy(it->label, sizeof it->label, TR(SIGNAL_TOOLS_TITLE, "Signal tools"));
        item_num(it, row + 1u);
    }
}
static void pc_tools_select(uint16_t row, bool hold)
{
    if (row < tools_count()) tools_select(row, hold);
    else if (row == tools_count()) ui_push(SCR_SIGNAL_TOOLS, 0);
}
#endif
static const ui_scr_def_t tools_screen = {''')
    edit('core/ui/ui_menus.c','.count = tools_count, .item = tools_item, .select = tools_select,',
         '''#if CONFIG_MONITOR_SCAN || CONFIG_CW
    .count = pc_tools_count, .item = pc_tools_item, .select = pc_tools_select,
#else
    .count = tools_count, .item = tools_item, .select = tools_select,
#endif''')
    # Reuse the existing APRS-owned iMet telemetry screen. It already
    # enforces RX-only FM on 400.15-406 MHz and reports valid GPS/PTU data.
    # Do not add another capture owner or modify its receive restrictions.
    edit('core/ui/ui_menus.c','static const ui_scr_def_t signal_tools_screen = {',
         '''#if CONFIG_APRS_RX
static uint16_t pc_signal_count(void) { return signal_tools_count() + 1u; }
static void pc_signal_item(uint16_t row, ui_item_t *it)
{
    if (row < signal_tools_count()) signal_tools_item(row, it);
    else if (row == signal_tools_count())
        str_copy(it->label, sizeof it->label, "iMet radiosonde");
}
static void pc_signal_select(uint16_t row, bool hold)
{
    if (row < signal_tools_count()) signal_tools_select(row, hold);
    else if (row == signal_tools_count()) ui_push(SCR_APRS_SONDE, 0);
}
#endif
static const ui_scr_def_t signal_tools_screen = {''')
    edit('core/ui/ui_menus.c','.count = signal_tools_count, .item = signal_tools_item,\n\t.select = signal_tools_select,',
         '''#if CONFIG_APRS_RX
    .count = pc_signal_count, .item = pc_signal_item, .select = pc_signal_select,
#else
    .count = signal_tools_count, .item = signal_tools_item, .select = signal_tools_select,
#endif'''.replace('#if CONFIG_APRS_RX','\n#if CONFIG_APRS_RX',1))

    # One coherent capture UI for all native receive tools. The receiver
    # still owns tuning and capture; never write a codeplug or start TX.
    p='core/ui/ui_menus.c'
    edit(p, 'static void data_rx_stop(void) { radio_req_cw(CW_RX_STOP, 0, 0); }\n'
         'static bool data_rx_key(const input_event_t *ev, uint8_t mode, uint8_t action)\n'
         '{\n'
         '    if (ev->gesture != GESTURE_PRESS || ev->action != ACT_SELECT) return false;\n'
         '    radio_req_cw(ui_view()->cw.active && ui_view()->cw.data_rx == mode ?\n'
         '        CW_RX_STOP : action, 0, 0);\n'
         '    return true;\n'
         '}',
         '''static char data_rx_digits[UI_ENTRY_MAX + 1u];
static uint8_t data_rx_len;
static void data_rx_stop(void)
{
    data_rx_len=0;
    radio_req_cw(CW_RX_STOP, 0, 0);
}
static bool data_rx_fm(const radio_view_t *v)
{
    return !v->am && !v->bcast && v->ch.mode == RADIO_MODE_FM &&
        (v->ch.bw == RADIO_BW_12K5 || v->ch.bw == RADIO_BW_25K);
}
static bool data_rx_can_tune(const radio_view_t *v)
{
    return v->vfo && data_rx_fm(v) && !v->scan &&
        (v->state==RS_IDLE || v->state==RS_RX);
}
static const char *data_rx_status(const radio_view_t *v, uint8_t mode, const char *listening)
{
    if (!data_rx_fm(v)) return "Select FM 12.5/25k";
    if (v->scan) return "Stop scan/dual watch";
    if (v->cw.refused) return "Capture unavailable";
    return v->cw.active && v->cw.data_rx==mode ? listening : "Stopped";
}
static int data_rx_frequency(const radio_view_t *v, const font_t *f, int y)
{
    char line[24]; sbuf_t b;
    sb_init(&b,line,sizeof line);
    if(data_rx_len) {
        sb_str(&b,"Set MHz: "); sb_str(&b,data_rx_digits);
    } else {
        sb_str(&b,v->vfo ? "VFO " : "RX ");
        sb_freq(&b,v->ch.rx_hz);
    }
    gfx_text(f,2,y,line,ui_col.fg);
    return y+f->h+2;
}
static const char *data_rx_hint(void)
{
    if(data_rx_len) return "OK set  Back cancel";
    return data_rx_can_tune(ui_view()) ? "OK Rx  Up/Dn tune" : "OK Rx  Tune on FM VFO";
}
static bool data_rx_key(const input_event_t *ev, uint8_t mode, uint8_t action)
{
    const radio_view_t *v=ui_view();
    if(ev->gesture==GESTURE_PRESS && ev->action==ACT_BACK && data_rx_len){
        data_rx_len=0; return true;
    }
    if(ev->gesture==GESTURE_PRESS && ev->action>=ACT_DIGIT_0 && ev->action<=ACT_DIGIT_9){
        if(!data_rx_can_tune(v)){ui_toast("Select FM VFO to tune");return true;}
        if(!data_rx_len) data_rx_digits[0]=0;
        ui_freq_entry_digit(data_rx_digits,&data_rx_len,(char)('0'+ev->action-ACT_DIGIT_0));
        return true;
    }
    if((ev->gesture==GESTURE_PRESS || ev->gesture==GESTURE_REPEAT) &&
       (ev->action==ACT_NAV_UP || ev->action==ACT_NAV_DOWN)){
        if(!data_rx_can_tune(v)){ui_toast("Select FM VFO to tune");return true;}
        data_rx_len=0;
        if(v->cw.active) radio_req_cw(CW_RX_STOP,0,0);
        radio_req_vfo_step(ev->action==ACT_NAV_UP?1:-1);
        return true;
    }
    if (ev->gesture != GESTURE_PRESS || ev->action != ACT_SELECT) return false;
    if(data_rx_len){
        uint32_t hz=ui_freq_entry_hz(data_rx_digits,data_rx_len);
        if(!data_rx_can_tune(v) || !hz || !board_in_band(hz,false)){
            ui_toast("Invalid FM VFO frequency");return true;
        }
        data_rx_len=0;
        if(v->cw.active) radio_req_cw(CW_RX_STOP,0,0);
        radio_req_vfo_set(hz);
        return true;
    }
    radio_req_cw(v->cw.active && v->cw.data_rx == mode ? CW_RX_STOP : action, 0, 0);
    return true;
}''')
    edit(p,'gfx_text(f, 2, y, v->cw.refused ? "FM capture unavailable" :\n'
         '        v->cw.active && v->cw.data_rx == mode ? "Listening (FM audio)" : "Stopped", ui_col.fg);',
         'y=data_rx_frequency(v,f,y);\n'
         '    gfx_text(f,2,y,data_rx_status(v,mode,"Listening (FM audio)"),ui_col.fg);')
    edit(p,'gfx_text(f, 2, top, v->cw.refused ? "FM capture unavailable" :\n'
         '        v->cw.sstv_receiving ? "Receiving Robot36" :\n'
         '        v->cw.active && v->cw.data_rx == 4 ? "Waiting for VIS 8" : "Stopped", ui_col.fg);',
         'top=data_rx_frequency(v,f,top);\n'
         '    gfx_text(f,2,top,data_rx_status(v,4,v->cw.sstv_receiving?"Receiving Robot36":"Waiting for VIS 8"),ui_col.fg);')
    edit(p,'gfx_text(f,2,y,v->cw.refused?"Capture unavailable":\n'
         '        v->cw.active && v->cw.data_rx==mode?"Auto 512/1200/2400":"Stopped",ui_col.fg);',
         'y=data_rx_frequency(v,f,y);\n'
         '    gfx_text(f,2,y,data_rx_status(v,mode,"Auto 512/1200/2400"),ui_col.fg);')
    edit(p,'gfx_text(f, 2, top, v->cw.refused ? "FM capture unavailable" :\n'
         '        v->cw.active && v->cw.data_rx==7 ? "0 - 4 kHz  Relative level" : "Stopped", ui_col.fg);',
         'top=data_rx_frequency(v,f,top);\n'
         '    gfx_text(f,2,top,data_rx_status(v,7,"0 - 4 kHz  Relative level"),ui_col.fg);')
    # Do not leave an old waterfall on screen after changing receive frequency.
    edit(p,'static uint8_t audio_hist[24][32], audio_next, audio_count, audio_seq;',
         'static uint8_t audio_hist[24][32], audio_next, audio_count, audio_seq;\n'
         'static uint32_t audio_hz;')
    edit(p,'audio_seq = ui_view()->cw.audio_fft_seq;',
         'audio_seq = ui_view()->cw.audio_fft_seq;\n    audio_hz=ui_view()->ch.rx_hz;')
    edit(p,'if (v->cw.data_rx == 7) {\n        unsigned delta',
         'if(audio_hz!=v->ch.rx_hz){\n'
         '        audio_hz=v->ch.rx_hz; audio_next=audio_count=0;\n'
         '        audio_seq=v->cw.audio_fft_seq;\n'
         '    }\n'
         '    if (v->cw.data_rx == 7) {\n        unsigned delta')
    u=tree/p
    # Four native draw functions, each has the exact same old footer.
    for old in ('ui_draw_bottom(&ui_st, "OK start/stop  Back");',
                'ui_draw_bottom(&ui_st,"OK start/stop  Back");'):
        expected=3 if ', "' in old else 1
        if edits[u].count(old)!=expected: raise RuntimeError('Native tool footer count')
        edits[u]=edits[u].replace(old,'ui_draw_bottom(&ui_st,data_rx_hint());')
    # The ordinary Tools shortcut must open the native receiver, not the
    # APRS-owned scope (which remains available inside APRS).
    edit(p,'if (i == T_AUDIO_WATERFALL)\n\t\treturn CONFIG_APRS_RX;',
         'if (i == T_AUDIO_WATERFALL)\n\t\treturn CONFIG_CW || CONFIG_APRS_RX;')
    edit(p,'#if CONFIG_APRS_RX\n\tif (tools_row(row) == T_AUDIO_WATERFALL) {\n'
         '\t\tui_push(SCR_APRS_SCOPE, 0);\n\t\treturn;\n\t}\n#endif',
         '#if CONFIG_CW || CONFIG_APRS_RX\n\tif (tools_row(row) == T_AUDIO_WATERFALL) {\n'
         '#if CONFIG_CW\n\t\tui_push(SCR_AUDIO_FFT, 0);\n'
         '#else\n\t\tui_push(SCR_APRS_SCOPE, 0);\n#endif\n\t\treturn;\n\t}\n#endif')
    # Extend the UI simulator to model every real receive request. Without
    # this the old menu-only test silently accepted ignored start commands.
    p='tests/host/sim/ui_sim.c'
    edit(p,'case CW_RX_RF_START:\n\t\tview.cw.rf_envelope = command == CW_RX_RF_START;',
         '''case CW_RX_DTMF_START: case CW_RX_RTTY_START: case CW_RX_PSK_START:
    case CW_RX_VIS_START: case CW_RX_FT8_START: case CW_RX_FT4_START:
    case CW_RX_AUDIO_FFT_START: case CW_RX_PAGING_ALPHA: case CW_RX_PAGING_NUMERIC:
    case CW_RX_FT2_START:
    case CW_RX_RF_START:
        view.cw.data_rx = command==CW_RX_DTMF_START?1:command==CW_RX_RTTY_START?2:
            command==CW_RX_PSK_START?3:command==CW_RX_VIS_START?4:
            command==CW_RX_FT8_START?5:command==CW_RX_FT4_START?6:
            command==CW_RX_AUDIO_FFT_START?7:command==CW_RX_PAGING_ALPHA?8:
            command==CW_RX_PAGING_NUMERIC?9:command==CW_RX_FT2_START?10:0;
        view.cw.rf_envelope = command == CW_RX_RF_START;''')
    edit(p,'case CW_RX_STOP: view.cw.refused = view.cw.active = false; break;',
         'case CW_RX_STOP: view.cw.data_rx=0; view.cw.refused = view.cw.active = false; break;')


    # Make capture activity truthful: opening a route is not evidence that
    # the modem is delivering samples. A gap or stop clears the indication.
    edit('core/radio/radio.h','uint8_t data_rx; /* 0 Morse, 1 DTMF, 2 RTTY, 3 PSK31, 4 SSTV */',
         'uint8_t data_rx; /* 0 Morse; 1..10 native receivers */\n\t\tbool samples_live;')
    p='core/radio/radio_sm.c'
    edit(p,'sm->view.cw.data_rx = 0;\n\tsm->sstv_armed = false;',
         'sm->view.cw.data_rx = 0;\n\tsm->view.cw.samples_live = false;\n\tsm->sstv_armed = false;')
    edit(p,'static void cw_receive_reset(radio_sm_t *sm)\n{',
         'static void cw_receive_reset(radio_sm_t *sm)\n{\n\tsm->view.cw.samples_live = false;')
    edit(p,'if (!sm->cw_capture) {\n\t\t\t\tsm->view.cw.active = false;\n\t\t\t\tsm->view.cw.refused = true;',
         'if (!sm->cw_capture) {\n\t\t\t\tcw_receive_stop(sm);\n\t\t\t\tsm->view.cw.refused = true;')
    edit(p,'budget -= n;\n\tsm->cw_sample_last_ms = now_ms;'.replace('\n\t','\n\t\t'),
         'budget -= n;\n\t\tsm->cw_sample_last_ms = now_ms;\n'
         '\t\tif(!sm->view.cw.samples_live){sm->view.cw.samples_live=true;changed(sm);}')
    edit(p,'budget-=n;sm->cw_sample_last_ms=now_ms;',
         'budget-=n;sm->cw_sample_last_ms=now_ms;\n'
         '        if(!sm->view.cw.samples_live){sm->view.cw.samples_live=true;changed(sm);}')
    edit('core/ui/ui_menus.c','return v->cw.active && v->cw.data_rx==mode ? listening : "Stopped";',
         'if(!v->cw.active || v->cw.data_rx!=mode) return "Stopped";\n'
         '    return v->cw.samples_live ? listening : "Waiting for samples";')
    # Verify the real radio state machine, not just the UI's simulated RPC.
    p='tests/host/radioCoreTest.c'
    edit(p,'static void test_cw_rf(void)\n{',
         '''static void test_native_audio_tools(void)
{
    static const uint8_t commands[]={
        CW_RX_DTMF_START,CW_RX_RTTY_START,CW_RX_PSK_START,CW_RX_VIS_START,
        CW_RX_FT8_START,CW_RX_FT4_START,CW_RX_AUDIO_FFT_START,CW_RX_FT2_START
    };
    static const uint8_t modes[]={1,2,3,4,5,6,7,10};
    for(unsigned k=0;k<sizeof commands;++k){
        setup_codeplug();start();
        uint32_t hz=hw.rx_hz;
        req(RREQ_CW_TOOL,commands[k]);
        CHECK(sm.view.cw.active && sm.cw_capture && fm_capture && sm.view.cw.data_rx==modes[k]);
        CHECK(!sm.view.cw.samples_live);
        for(unsigned b=0;b<4;b++){
            fm_pos=0;fm_count=256;
            for(unsigned i=0;i<256;i++){
                double t=6.283185307179586*(b*256u+i)/8000.0;
                fm_samples[i]=(int16_t)(6000.0*(sin(697.0*t)+sin(1209.0*t)));
            }
            now+=32;radio_sm_tick(&sm,now);
        }
        CHECK(sm.view.cw.samples_live && sm.view.cw.active);
        if(modes[k]==1) CHECK(strcmp(sm.view.cw.text,"1")==0);
        // The next gap discards partial data and proves that "live" is
        // derived from actual accepted PCM, not just rx_start success.
        fm_count=256;fm_pos=0;fm_loss_during_read=true;
        now+=10;radio_sm_tick(&sm,now);
        CHECK(!sm.view.cw.samples_live && sm.view.cw.active);
        req(RREQ_CW_TOOL,CW_RX_STOP);
        CHECK(!sm.view.cw.active && !sm.view.cw.samples_live && !fm_capture && fm_starts==fm_stops);
        CHECK(hw.rx_hz==hz && hw.tx_calls==0 && !hw.keyed);
    }
    setup_codeplug();start();
    fm_capture_fail=true;
    req(RREQ_CW_TOOL,CW_RX_DTMF_START);
    CHECK(sm.view.cw.refused && !sm.view.cw.active && !sm.view.cw.samples_live && !fm_capture);
}

static void test_cw_rf(void)
{''')
    edit(p,'test_cw_audio_receive();\n\ttest_cw_rf();',
         'test_cw_audio_receive();\n\ttest_native_audio_tools();\n\ttest_cw_rf();')
    edit('tests/host/cwRequestTest.py','CW_SEND_CQ, CW_SEND_CALL, CW_SEND_73,\n    };',
         'CW_SEND_CQ, CW_SEND_CALL, CW_SEND_73,\n'
         '        CW_RX_DTMF_START, CW_RX_RTTY_START, CW_RX_PSK_START, CW_RX_VIS_START,\n'
         '        CW_RX_FT8_START, CW_RX_FT4_START, CW_RX_AUDIO_FFT_START,\n'
         '        CW_RX_PAGING_ALPHA, CW_RX_PAGING_NUMERIC, CW_RX_FT2_START,\n    };')
    edit('docs/spec/radio-features.md','### 2.1 Dual watch',
         '''### Native signal receivers (modem-free profile)

The audio waterfall and native data decoders share the FM receive route.
A successful capture request enters a waiting state; the live indication
requires samples accepted by the decoder. A gap resets partial decoder state,
and a stop or failed reopen clears the live indication. A decoded message
is separate evidence from PCM availability. The paging receiver uses the
same state indication for accepted discriminator blocks.

The receive frequency is the current channel or VFO frequency. In an FM VFO,
the native receiver UI can stop capture and request a normal VFO step or
frequency entry. Capture is restarted explicitly after tuning. No codeplug
write or transmit request is made by those controls.

### 2.1 Dual watch''')
    edit('docs/user/12-scan.md','### Receive Morse',
         '''### Native signal receivers

On the modem-free build, open **Tools > Signal tools** for the native
decoders. **Audio waterfall** in Tools opens the same native receiver.
Select an ordinary 12.5 or 25 kHz FM channel first; disable scan and
dual watch. The screen displays the receive frequency. **OK** starts or
stops capture. **Waiting for samples** means the receive route opened but
no valid sample block has arrived yet, not that a message was decoded.

In an FM VFO, **Up/Down** step the VFO frequency, or type a frequency
and press **OK** to tune. **Back** cancels entry. Tuning stops capture;
press **OK** again to start on the new frequency. This adjusts the normal
VFO, not a separate receiver, and does not change stored memory channels.
The APRS AFSK scope remains in the APRS menu.

### Receive Morse''')

    # Test the ordinary Tools entry and every existing decoder selection.
    # Enter each screen from a fresh simulator so no receiver state leaks.
    edit('tests/host/uiSignalToolsTest.c','int main(void)\n{',
         '''static bool select_named_tool(ui_scr_t screen, const char *label)
{
    const ui_scr_def_t *tools = ui_scr[screen];
    for (uint16_t i = 0; i < tools->count(); ++i) {
        ui_item_t item = {0};
        tools->item(i, &item);
        if (strcmp(item.label, label) != 0) continue;
        tools->select(i, false);
        return true;
    }
    return false;
}

static void pc_menu_access_test(const sim_geom_t *screen)
{
    static const struct { const char *label; ui_scr_t screen; } entries[] = {
        {"Frequency Scan", SCR_MONITOR_SCAN},
        {"Morse", SCR_MORSE},
        {"DTMF receive", SCR_DTMF_RX},
        {"RTTY receive", SCR_RTTY_RX},
        {"PSK31 (experimental)", SCR_PSK_RX},
        {"SSTV Robot36", SCR_VIS_RX},
        {"FT8 receive", SCR_FT8_RX},
        {"FT4 receive", SCR_FT4_RX},
        {"Audio waterfall", SCR_AUDIO_FFT},
        {"POCSAG alpha", SCR_PAGING_ALPHA},
        {"POCSAG numeric", SCR_PAGING_NUMERIC},
        {"FT2 receive", SCR_FT2_RX},
#if CONFIG_APRS_RX
        {"iMet radiosonde", SCR_APRS_SONDE},
#endif
    };
    for (unsigned n=0; n<sizeof entries/sizeof entries[0]; ++n) {
        sim_reset(screen, SIM_MAP_K);
        ui_push(SCR_TOOLS, 0);
        bool found = select_named_tool(SCR_TOOLS, "Signal tools");
        CHECK(found);
        if (!found || !run("expect:screen=signal-tools")) continue;
        found = select_named_tool(SCR_SIGNAL_TOOLS, entries[n].label);
        CHECK(found);
        if (!found) continue;
        CHECK(ui_frame()->scr == entries[n].screen);
        if (ui_frame()->scr != entries[n].screen) continue;
        CHECK(sim_rec.tx_count == 0);
        CHECK(run("back expect:screen=signal-tools"));
        CHECK(sim_rec.tx_count == 0);
    }
    // All native receivers must start on FM, stop on OK, restart and
    // release capture when leaving. The menu simulation must not silently
    // ignore the new commands.
    static const struct {const char *label; uint8_t mode;} rx[] = {
        {"DTMF receive",1},{"RTTY receive",2},{"PSK31 (experimental)",3},
        {"SSTV Robot36",4},{"FT8 receive",5},{"FT4 receive",6},
        {"FT2 receive",10},{"Audio waterfall",7},{"POCSAG alpha",8},{"POCSAG numeric",9}
    };
    for(unsigned n=0;n<sizeof rx/sizeof rx[0];++n){
        sim_reset(screen,SIM_MAP_K);
        if(!run("vfokey dlmode:fm")) continue;
        ui_push(SCR_TOOLS,0);
        if(!select_named_tool(SCR_TOOLS,"Signal tools")) {CHECK(false);continue;}
        if(!select_named_tool(SCR_SIGNAL_TOOLS,rx[n].label)) {CHECK(false);continue;}
        CHECK(sim_view()->cw.active && sim_view()->cw.data_rx==rx[n].mode);
        CHECK(run("ok"));
        CHECK(!sim_view()->cw.active);
        CHECK(run("ok"));
        CHECK(sim_view()->cw.active && sim_view()->cw.data_rx==rx[n].mode);
        uint32_t before=sim_view()->ch.rx_hz;
        CHECK(run("up"));
        CHECK(!sim_view()->cw.active && sim_view()->ch.rx_hz>before);
        CHECK(run("1 4 5 5 ok"));
        CHECK(sim_view()->ch.rx_hz==145500000u && !sim_view()->cw.active);
        CHECK(run("ok"));
        CHECK(sim_view()->cw.active && sim_view()->cw.data_rx==rx[n].mode);
        CHECK(run("back expect:screen=signal-tools"));
        CHECK(!sim_view()->cw.active && sim_rec.tx_count==0 && sim_rec.codeplug_writes==0);
    }
    // Ordinary Tools waterfall must be the same native capture path.
    sim_reset(screen,SIM_MAP_K);
    if(run("vfokey dlmode:fm")){
        ui_push(SCR_TOOLS,0);
        CHECK(select_named_tool(SCR_TOOLS,"Audio waterfall"));
        CHECK(ui_frame()->scr==SCR_AUDIO_FFT && sim_view()->cw.active && sim_view()->cw.data_rx==7u);
        CHECK(run("back"));
        CHECK(!sim_view()->cw.active && sim_rec.tx_count==0);
    }
    // On a digital channel, refuse the request without pretending to listen.
    sim_reset(screen,SIM_MAP_K);
    if(run("vfokey dlmode:dmr")){
        ui_push(SCR_TOOLS,0);
        CHECK(select_named_tool(SCR_TOOLS,"Signal tools"));
        CHECK(select_named_tool(SCR_SIGNAL_TOOLS,"DTMF receive"));
        CHECK(!sim_view()->cw.active && sim_view()->cw.refused);
        CHECK(run("back"));
        CHECK(sim_rec.tx_count==0);
    }
    puts("Signal Tools menu, capture controls and VFO tuning tested");
}

int main(void)
{''')
    edit('tests/host/uiSignalToolsTest.c','signal_tools_access_test(screen);',
         'signal_tools_access_test(screen);\n\tpc_menu_access_test(screen);')
    refine_waterfalls(edit)
    for p,s in edits.items():p.write_text(s)
    print('Modem-free: optional gap-aware baseband blocks and driver regression integrated')

if __name__=='__main__':
    integrate(Path(sys.argv[1]).resolve())
