#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Modem-free RX focus: archive FT firmware paths, add Martin SSTV,
retain ordinary AM audio without the bench AFC override."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def integrate(tree):
    def edit(rel, old, new):
        p=tree/rel
        src=p.read_text()
        if src.count(old)!=1:
            raise RuntimeError(f"RX focus anchor mismatch: {rel}: {old[:100]}")
        p.write_text(src.replace(old,new,1))

    # Reuse the namespaced Robot36 frequency estimator and row callback.
    src=(ROOT/'experiments/signal-tools/sstv_martin.c').read_text().split('#ifdef MARTIN_SELFTEST')[0]
    src=re.sub(r'^#include ".*"\n','',src,flags=re.M)
    src=re.sub(r'\b(sf_t|sf_feed|r36_pixel_t|intensity)\b',r'pc_\1',src)
    match=re.search(r'typedef struct \{[^}]+\} martin_t;',src)
    edit('core/radio/pc_sstv_types.h','#endif',match.group()+'\n#endif')
    p=tree/'core/radio/pc_sstv_radio.inc'
    p.write_text(p.read_text()+'\n'+re.sub(r'^void (martin_\w+)\(',r'static void \1(',src.replace(match.group(),''),flags=re.M))

    p='core/radio/radio_sm.h'
    edit(p,'union { pc_data_rx_t data_detector; pc_ss36_t sstv_stream; pc_aw_aw_live_t audio_fft; paging_pa_t paging_rx; };',
         'union { pc_data_rx_t data_detector; pc_ss36_t sstv_stream; martin_t sstv_martin; pc_aw_aw_live_t audio_fft; paging_pa_t paging_rx; };')
    edit('core/radio/radio.h','bool sstv_receiving;','bool sstv_receiving;\n\t\tuint8_t sstv_mode; /* VIS of active/last supported image */')
    p='core/radio/radio_sm.c'
    edit(p,'if (sm->view.cw.data_rx == 4) pc_sm_mail_reset(&sm->view.cw.sstv_rows);',
         'if (sm->view.cw.data_rx == 4) { pc_sm_mail_reset(&sm->view.cw.sstv_rows); sm->view.cw.sstv_mode=0; }')
    edit(p,'(uint8_t)control == CW_RX_AUDIO_FFT_START) && !sm->view.cw.preview',
         '((uint8_t)control == CW_RX_AUDIO_FFT_START || (uint8_t)control == CW_RX_VIS_START || (uint8_t)control == CW_RX_DTMF_START)) && !sm->view.cw.preview')
    edit(p,'sm->cw_capture && sm->view.cw.data_rx == 7)',
         'sm->cw_capture && (sm->view.cw.data_rx == 7 || sm->view.cw.data_rx == 4 || sm->view.cw.data_rx == 1))')
    edit(p,'''pc_ss36_feed(&sm->sstv_stream, samples[i], pc_sm_mail_pixel, &sm->view.cw.sstv_rows);
\t\t\t\t\t\tif (seq != sm->view.cw.sstv_rows.seq) changed(sm);
\t\t\t\t\t\tif (sm->sstv_stream.finished || (!sm->sstv_stream.synced && sm->sstv_stream.tick > 16000u)) {''',
         '''bool finished;
\t\t\t\t\t\tif (sm->view.cw.sstv_mode == 8) {
\t\t\t\t\t\t\tpc_ss36_feed(&sm->sstv_stream, samples[i], pc_sm_mail_pixel, &sm->view.cw.sstv_rows);
\t\t\t\t\t\t\tfinished=sm->sstv_stream.finished;
\t\t\t\t\t\t} else {
\t\t\t\t\t\t\tmartin_feed(&sm->sstv_martin, samples[i], pc_sm_mail_pixel, &sm->view.cw.sstv_rows);
\t\t\t\t\t\t\tfinished=sm->sstv_martin.finished;
\t\t\t\t\t\t}
\t\t\t\t\t\tif (seq != sm->view.cw.sstv_rows.seq) changed(sm);
\t\t\t\t\t\tif (finished) {''')
    edit(p,'''if (vis == 8) {
\t\t\t\t\t\tpc_ss36_reset(&sm->sstv_stream);''',
         '''if (vis == 8 || vis == 40 || vis == 44 || vis == 55 || vis == 56 || vis == 60 || vis == 76) {
\t\t\t\t\t\tsm->view.cw.sstv_mode=(uint8_t)vis;
\t\t\t\t\t\tif(vis==8) pc_ss36_reset(&sm->sstv_stream);
\t\t\t\t\t\telse martin_reset(&sm->sstv_martin,(unsigned)vis);''')
    p='boards/dm32/radio_dm32.c'
    edit(p,'''#if CONFIG_AM_RX
static bool am_probe_afc;
#endif
static void aprs_listen_route(bool on)
{
#if CONFIG_AM_RX
    if (on && !aprs_listen && fd6818_am_on(&fd) && !transmitting &&
        fd6818_read(&fd, 0x73u)==0x4682u) {
        fd6818_write(&fd, 0x73u, 0x4692u);
        am_probe_afc=true;
    } else if (!on && am_probe_afc) {
        fd6818_write(&fd, 0x73u, 0x4682u);
        am_probe_afc=false;
    }
#endif''','''static void aprs_listen_route(bool on)
{''')
    p='core/ui/ui_menus.c'
    edit(p,'return v->vfo && (data_rx_fm(v) || (mode==7 && data_rx_am_probe(v))) && !v->scan &&',
         'return v->vfo && (data_rx_fm(v) || ((mode==7 || mode==4 || mode==1) && data_rx_am_probe(v))) && !v->scan &&')
    edit(p,'if (!data_rx_fm(v) && !(mode==7 && data_rx_am_probe(v))) return "Select FM 12.5/25k";',
         'if (!data_rx_fm(v) && !((mode==7 || mode==4 || mode==1) && data_rx_am_probe(v))) return "Select supported FM/AM";')
    edit(p,'data_rx_can_tune(ui_view(),0) ? "OK Rx  Up/Dn tune" : "OK Rx  Tune on FM VFO"',
         'data_rx_can_tune(ui_view(),ui_view()->cw.data_rx) ? "OK Rx  Up/Dn tune" : "OK Rx  Tune on VFO"')
    edit(p,'ui_draw_top(v, &ui_st, "SSTV Robot36", NULL)',
         'ui_draw_top(v, &ui_st, "SSTV receive", NULL)')
    edit(p,'v->cw.sstv_receiving?"Receiving Robot36":"Waiting for VIS 8"',
         'v->cw.sstv_receiving?(v->cw.sstv_mode==44?"Receiving Martin 1":v->cw.sstv_mode==40?"Receiving Martin 2":v->cw.sstv_mode==60?"Receiving Scottie 1":v->cw.sstv_mode==56?"Receiving Scottie 2":v->cw.sstv_mode==76?"Receiving Scottie DX":v->cw.sstv_mode==55?"Receiving SC2-180":"Receiving Robot36"):"Waiting for VIS"')
    edit(p,'"SSTV Robot36", "Audio FFT"',
         '"SSTV receive", "Audio FFT"')
    edit(p,'SCR_VIS_RX, SCR_AUDIO_FFT',
         'SCR_VIS_RX, SCR_AUDIO_FFT')
    edit(p,'return (CONFIG_MONITOR_SCAN ? 2u : 0u) + (CONFIG_CW ? 8u : 0u);',
         'return (CONFIG_MONITOR_SCAN ? 1u : 0u) + (CONFIG_CW ? 8u : 0u);')
    edit(p,'''if(i==(CONFIG_CW?2u:1u)){
        str_copy(it->label,sizeof it->label,"RF waterfall");
        return;
    }
    if (i == 0) {
        str_copy(it->label, sizeof it->label, TR(MSCAN_TITLE, "Frequency Scan"));''',
         '''if (i == 0) {
        str_copy(it->label, sizeof it->label, TR(MSCAN_TITLE, "Frequency Scan"));''')
    edit(p,'''if(i==(CONFIG_CW?2u:1u)){
        ui_push(SCR_RF_WATERFALL,1u);
        return;
    }
    if (i == 0) {
        ui_push(SCR_MONITOR_SCAN, 0);''',
         '''if (i == 0) {
        ui_push(SCR_MONITOR_SCAN, 0);''')
    edit('core/radio/radio_sm.c','cw_receive_reset(sm);\n\t\t\tsm->cw_sample_last_ms = now_ms;\n\t\t\tsm->view.cw.text[0] = \'\\0\';',
         'cw_receive_reset(sm);\n'
         '\t\t\tif (sm->view.cw.data_rx == 2) pc_rx_rt_set_preset(&sm->data_detector.rtty, (uint8_t)(control >> 8));\n'
         '\t\t\tif (sm->view.cw.data_rx == 3) pc_rx_psk_set_preset(&sm->data_detector.psk, (uint8_t)(control >> 8));\n'
         '\t\t\tsm->cw_sample_last_ms = now_ms;\n\t\t\tsm->view.cw.text[0] = \'\\0\';')
    # Ordinary AM audio, but keep 10 Hz tuning only on its spectrum screen.
    edit(p,'ui_draw_top(v, &ui_st, v->am?"AM audio probe":"Audio FFT", NULL)',
         'ui_draw_top(v, &ui_st, "Audio FFT", NULL)')
    edit(p,'static uint8_t data_rx_len;',
         'static uint8_t data_rx_len, rtty_preset, psk_preset;\n'
         'static const char *const rtty_labels[5] = {\n'
         '    "45.45b M2125/S2295 170Hz",\n'
         '    "45.45b M1275/S1445 170Hz",\n'
         '    "45.45b M2295/S2125 REV",\n'
         '    "50b M2125/S2295 170Hz",\n'
         '    "100b M2125/S2295 170Hz"\n'
         '};\n'
         'static const char *const psk_labels[5] = {\n'
         '    "BPSK31 1000Hz auto AFC",\n'
         '    "BPSK31 1500Hz auto AFC",\n'
         '    "BPSK63 1000Hz auto AFC",\n'
         '    "BPSK63 1500Hz auto AFC",\n'
         '    "BPSK125 1500Hz auto AFC"\n'
         '};')
    edit(p,'gfx_text(f, 2, y, detail, ui_col.dim);',
         'const char *eff_detail = mode == 2 ? rtty_labels[rtty_preset % 5u] : mode == 3 ? psk_labels[psk_preset % 5u] : detail;\n'
         '    gfx_text(f, 2, y, eff_detail, ui_col.dim);')
    edit(p,'if(ev->gesture==GESTURE_PRESS && ev->action==ACT_BACK && data_rx_len){',
         'if(ev->gesture==GESTURE_PRESS && (ev->action==ACT_NAV_LEFT || ev->action==ACT_NAV_RIGHT) && (mode==2 || mode==3)){\n'
         '        uint8_t *pr = mode == 2 ? &rtty_preset : &psk_preset;\n'
         '        *pr = (uint8_t)(ev->action==ACT_NAV_RIGHT ? (*pr + 1u) % 5u : (*pr + 4u) % 5u);\n'
         '        radio_req_cw(action, *pr, 0);\n'
         '        return true;\n'
         '    }\n'
         '    if(ev->gesture==GESTURE_PRESS && ev->action==ACT_BACK && data_rx_len){')
    edit(p,'radio_req_cw(v->cw.active && v->cw.data_rx == mode ? CW_RX_STOP : action, 0, 0);',
         'radio_req_cw(v->cw.active && v->cw.data_rx == mode ? CW_RX_STOP : action, mode == 2 ? rtty_preset : mode == 3 ? psk_preset : 0, 0);')
    # Ensure entering RTTY / PSK uses the currently selected preset.
    edit(p,'static void id##_enter(void) { radio_req_cw(action, 0, 0); }',
         'static void id##_enter(void) { radio_req_cw(action, mode == 2 ? rtty_preset : mode == 3 ? psk_preset : 0, 0); }')
    edit(p,'        }\n    }\n    ui_draw_bottom(&ui_st,data_rx_hint());\n    ui_draw_banner(&ui_st);\n}\n#define PC_DATA_SCREEN',
         '        }\n    }\n    ui_draw_bottom(&ui_st, (mode==2 || mode==3) && !data_rx_len ? "OK Rx  </> mode  Up/Dn" : data_rx_hint());\n    ui_draw_banner(&ui_st);\n}\n#define PC_DATA_SCREEN')
    edit(p,'muted?"Squelch closed":v->am?"AM audio test":"Audio spectrum"',
         'muted?"Squelch closed":"Audio spectrum"')

    p='tests/host/sim/ui_sim.c'
    edit(p,'(view.am && command!=CW_RX_AUDIO_FFT_START)',
         '(view.am && command!=CW_RX_AUDIO_FFT_START && command!=CW_RX_VIS_START && command!=CW_RX_DTMF_START)')
    p='tests/host/uiSignalToolsTest.c'
    edit(p,'{"SSTV Robot36", SCR_VIS_RX}','{"SSTV receive", SCR_VIS_RX}')
    edit(p,'{"SSTV Robot36",4},{"Audio FFT",7}',
         '{"SSTV receive",4},{"Audio FFT",7}')
    edit(p,'''    // No duplicate waterfall in Tools. Signal Tools owns both real views.
    sim_reset(screen,SIM_MAP_K);
    if(run("vfokey dlmode:fm 1 4 5 5 ok")){
        ui_push(SCR_TOOLS,0);
        CHECK(!select_named_tool(SCR_TOOLS,"Audio waterfall"));
        CHECK(!select_named_tool(SCR_TOOLS,"RF waterfall"));
        CHECK(select_named_tool(SCR_TOOLS,"Signal tools"));
        CHECK(select_named_tool(SCR_SIGNAL_TOOLS,"RF waterfall"));
        CHECK(ui_frame()->scr==SCR_RF_WATERFALL);
        CHECK(sim_view()->monitor_scan.spectrum_only);
        CHECK(sim_view()->monitor_scan.spectrum_first==145300000u);
        CHECK(sim_view()->monitor_scan.spectrum_bins==65u && sim_view()->monitor_scan.spectrum_step==6250u);
        static const uint32_t spans[]={100000,200000,400000,800000,1600000};
        for(unsigned i=0;i<5u;i++){
            char key[2]={(char)('1'+i),0}; CHECK(run(key));
            const radio_monitor_view_t *m=&sim_view()->monitor_scan;
            CHECK(m->spectrum_only && m->spectrum_first==145500000u-spans[i]/2u);
            CHECK((m->spectrum_bins-1u)*m->spectrum_step==spans[i]);
        }
        CHECK(run("ok"));
        CHECK(sim_view()->monitor_scan.state==MC_PAUSED);
        CHECK(run("back expect:screen=signal-tools"));
        CHECK(sim_view()->monitor_scan.state==MC_OFF && !sim_view()->monitor_scan.spectrum_only && sim_rec.tx_count==0);
    }''',
         '''    ui_push(SCR_VIS_RX,0);
    CHECK(sim_view()->am && sim_view()->cw.active && sim_view()->cw.data_rx==4);
    CHECK(run("back"));
    CHECK(!sim_view()->cw.active);
    // RF waterfall removed; verify Signal Tools no longer exposes it.
    sim_reset(screen,SIM_MAP_K);
    ui_push(SCR_TOOLS,0);
    CHECK(!select_named_tool(SCR_TOOLS,"Audio waterfall"));
    CHECK(!select_named_tool(SCR_TOOLS,"RF waterfall"));
    CHECK(select_named_tool(SCR_TOOLS,"Signal tools"));
    CHECK(!select_named_tool(SCR_SIGNAL_TOOLS,"RF waterfall"));
    CHECK(run("back"));''')
    p='tests/host/radioCoreTest.c'
    edit(p,'    req(RREQ_CW_TOOL,CW_RX_RTTY_START);\n    CHECK(sm.view.cw.refused && !sm.cw_capture);',
         '''    static const uint8_t am_rx[]={CW_RX_VIS_START,CW_RX_DTMF_START};
    for(unsigned k=0;k<sizeof am_rx;++k) {
        req(RREQ_CW_TOOL,am_rx[k]);
        CHECK(sm.view.cw.active && sm.cw_capture && fm_capture);
        now+=10;radio_sm_tick(&sm,now);
        CHECK(sm.view.cw.active && sm.cw_capture);
        req(RREQ_CW_TOOL,CW_RX_STOP);
        CHECK(!sm.view.cw.active && !fm_capture && fm_starts==fm_stops);
    }''')
    polish(tree)
    if str(ROOT / "tools") not in sys.path:
        sys.path.insert(0, str(ROOT / "tools"))
    from integrate_data_tx import integrate as integrate_data_tx
    integrate_data_tx(tree)
    print("RX focus: archived FT/AM AFC probe; Martin M1/M2 and FM/AM analog tools enabled")

def polish(tree):
    def edit(rel, old, new):
        p=tree/rel
        src=p.read_text()
        if src.count(old)!=1:
            raise RuntimeError(f"RX polish anchor mismatch: {rel}: {old[:100]}")
        p.write_text(src.replace(old,new,1))
    p='core/ui/ui_menus.c'
    edit(p, '"SSTV receive", "Audio FFT"', '"SSTV receive", "Audio waterfall"')
    edit(p, 'ui_draw_top(v, &ui_st, "Audio FFT", NULL)',
         'ui_draw_top(v, &ui_st, "Audio waterfall", NULL)')
    edit(p, 'static uint32_t audio_hz;', 'static uint32_t audio_hz;\nstatic bool audio_am;\nstatic uint8_t audio_bw;')
    edit(p, 'audio_hz=ui_view()->ch.rx_hz;', 'audio_hz=ui_view()->ch.rx_hz;\n    audio_am=ui_view()->am; audio_bw=ui_view()->ch.bw;')
    edit(p, 'if(audio_hz!=v->ch.rx_hz){', 'if(audio_hz!=v->ch.rx_hz || audio_am!=v->am || audio_bw!=v->ch.bw){\n        audio_am=v->am; audio_bw=v->ch.bw;')
    edit(p, 'muted?"Squelch closed":"Audio spectrum"', 'muted?"Squelch closed":v->am?"AM audio spectrum":"FM audio spectrum"')
    # The user can see that this is a post-demodulation audio span even when
    # on AM, rather than mistaking it for the RF signal width.
    p='tests/host/uiSignalToolsTest.c'
    edit(p, '{"Audio FFT", SCR_AUDIO_FFT}', '{"Audio waterfall", SCR_AUDIO_FFT}')
    edit(p, '{"Audio FFT",7}', '{"Audio waterfall",7}')
    p='tests/host/radioCoreTest.c'
    edit(p, 'static void test_am_audio_probe(void)', """/* Drive the actual radio PCM consumer across VIS and Martin scanlines.
 * This exercises auto-selection, union ownership and the UI mailbox,
 * not just the independent raster algorithm. */
static void test_martin_capture(void)
{
    static const unsigned codes[]={40,44};
    for(unsigned k=0;k<2;++k){
        setup_codeplug();start();
        sm.view.am=k==0;
        req(RREQ_CW_TOOL,CW_RX_VIS_START);
        CHECK(sm.view.cw.active && sm.cw_capture);
        unsigned vis=codes[k], scan=vis==44?146432u:73216u;
        unsigned period=4862u+4u*572u+3u*scan;
        unsigned parity=0;
        for(unsigned i=0;i<7;++i)parity^=(vis>>i)&1u;
        double phase=.31;
        unsigned total=7280u+(period*8u+124u)/125u;
        for(unsigned at=0;at<total;){
            fm_pos=fm_count=0;
            while(fm_count<256u && at<total){
                unsigned hz;
                if(at<2400u)hz=1900;
                else if(at<2480u)hz=1200;
                else if(at<4880u)hz=1900;
                else if(at<5120u)hz=1200;
                else if(at<7040u){
                    unsigned bit=(at-5120u)/240u;
                    hz=(bit==7u?parity:(vis>>bit)&1u)?1100u:1300u;
                }else if(at<7280u)hz=1200;
                else{
                    unsigned t=((at-7280u)*125u)%period;
                    if(t<4862u)hz=1200;
                    else {
                        t-=4862u;
                        unsigned plane=t/(572u+scan), pos=t%(572u+scan);
                        hz=plane<3u && pos>=572u && plane==2u?2300:1500;
                    }
                }
                phase+=6.283185307179586*hz/8000.0;
                fm_samples[fm_count++]=(int16_t)(17000.0*sin(phase));
                ++at;
            }
            now+=32;radio_sm_tick(&sm,now);
        }
        CHECK(sm.view.cw.sstv_mode==vis && sm.view.cw.sstv_receiving);
        CHECK(sm.view.cw.sstv_rows.seq>=2u);
        req(RREQ_CW_TOOL,CW_RX_STOP);
        CHECK(!sm.view.cw.active && !sm.cw_capture && !fm_capture);
        CHECK(hw.tx_calls==0 && !hw.keyed);
    }
}

static void test_am_audio_probe(void)""")
    edit(p,'\ttest_am_audio_probe();','\ttest_martin_capture();\n\ttest_am_audio_probe();')

if __name__=='__main__':
    integrate(Path(sys.argv[1]).resolve())
