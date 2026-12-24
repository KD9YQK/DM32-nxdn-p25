#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Opt-in AM audio bench experiment for the modem-free signal tools image."""
import sys
from pathlib import Path

def integrate(tree):
    def edit(path, old, new):
        p = tree / path
        src = p.read_text()
        if src.count(old) != 1:
            raise RuntimeError(f"AM probe anchor mismatch: {path}: {old[:80]}")
        p.write_text(src.replace(old, new, 1))

    p = 'core/radio/radio_sm.c'
    edit(p, 'static bool cw_tool_available(const radio_sm_t *sm)\n{',
         'static bool cw_tool_available_for(const radio_sm_t *sm, bool am_probe)\n{')
    edit(p, 'sm->view.bcast || sm->view.am || sm->view.ch.mode != RADIO_MODE_FM ||',
         'sm->view.bcast || sm->view.am_unavailable || (sm->view.am && !am_probe) || sm->view.ch.mode != RADIO_MODE_FM ||')
    edit(p, 'static bool cw_tool_in_use(const radio_sm_t *sm)\n{',
         '''static bool cw_tool_available(const radio_sm_t *sm)
{
    return cw_tool_available_for(sm, false);
}

static bool cw_tool_in_use(const radio_sm_t *sm)
{''')
    edit(p, 'if (cw_tool_available(sm) && !sm->view.cw.preview && !sm->cw_audio_guard) {',
         'if (cw_tool_available_for(sm, (uint8_t)control == CW_RX_AUDIO_FFT_START) && !sm->view.cw.preview && !sm->cw_audio_guard) {')
    edit(p, 'if (!cw_tool_available(sm) || (sm->view.cw.active && sm->cw_hz != sm->view.ch.rx_hz)) {',
         'if (!cw_tool_available_for(sm, sm->cw_capture && sm->view.cw.data_rx == 7) ||\n'
         '        (sm->view.cw.active && sm->cw_hz != sm->view.ch.rx_hz)) {')

    # Only the audio spectrum is enabled. Existing decoders and TX retain FM guards.
    p = 'core/ui/ui_menus.c'
    edit(p, 'static bool data_rx_can_tune(const radio_view_t *v)',
         '''static bool data_rx_am_probe(const radio_view_t *v)
{
    return v->am && !v->am_unavailable && !v->bcast && v->ch.mode == RADIO_MODE_FM &&
        (v->ch.bw == RADIO_BW_12K5 || v->ch.bw == RADIO_BW_25K);
}
static bool data_rx_can_tune(const radio_view_t *v, uint8_t mode)''')
    edit(p, 'return v->vfo && data_rx_fm(v) && !v->scan &&',
         'return v->vfo && (data_rx_fm(v) || (mode==7 && data_rx_am_probe(v))) && !v->scan &&')
    edit(p, 'if (!data_rx_fm(v)) return "Select FM 12.5/25k";',
         'if (!data_rx_fm(v) && !(mode==7 && data_rx_am_probe(v))) return "Select FM 12.5/25k";')
    edit(p, 'return data_rx_can_tune(ui_view()) ? "OK Rx  Up/Dn tune" : "OK Rx  Tune on FM VFO";',
         'return data_rx_can_tune(ui_view(),0) ? "OK Rx  Up/Dn tune" : "OK Rx  Tune on FM VFO";')
    edit(p, 'if(!data_rx_can_tune(v)){ui_toast("Select FM VFO to tune");return true;}\n        if(!data_rx_len)',
         'if(!data_rx_can_tune(v,mode)){ui_toast("Select VFO to tune");return true;}\n        if(!data_rx_len)')
    edit(p, '''if(!data_rx_can_tune(v)){ui_toast("Select FM VFO to tune");return true;}
        data_rx_len=0;
        if(v->cw.active) radio_req_cw(CW_RX_STOP,0,0);
        radio_req_vfo_step(ev->action==ACT_NAV_UP?1:-1);''',
         '''if(!data_rx_can_tune(v,mode)){ui_toast("Select VFO to tune");return true;}
        data_rx_len=0;
        if(mode==7 && v->am){
            uint32_t hz=v->ch.rx_hz;
            if(hz<10u || hz>UINT32_MAX-10u)return true;
            hz=ev->action==ACT_NAV_UP?hz+10u:hz-10u;
            if(!board_in_band(hz,false))return true;
            if(v->cw.active) radio_req_cw(CW_RX_STOP,0,0);
            radio_req_vfo_set(hz);
        }else{
            if(v->cw.active) radio_req_cw(CW_RX_STOP,0,0);
            radio_req_vfo_step(ev->action==ACT_NAV_UP?1:-1);
        }''')
    edit(p, 'if(!data_rx_can_tune(v) || !hz || !board_in_band(hz,false)){',
         'if(!data_rx_can_tune(v,mode) || !hz || !board_in_band(hz,false)){')
    edit(p, 'int top = ui_draw_top(v, &ui_st, "Audio FFT", NULL)+2;',
         'int top = ui_draw_top(v, &ui_st, v->am?"AM audio probe":"Audio FFT", NULL)+2;')
    edit(p, 'const char *status=data_rx_status(v,7,muted?"Squelch closed":"Audio spectrum");',
         'const char *status=data_rx_status(v,7,muted?"Squelch closed":v->am?"AM audio test":"Audio spectrum");')
    edit(p, 'ui_draw_bottom(&ui_st,data_rx_hint());\n    ui_draw_banner(&ui_st);\n}\nstatic const ui_scr_def_t audio_fft_screen=',
         'ui_draw_bottom(&ui_st,v->am && !data_rx_len && data_rx_can_tune(v,7)?"OK Rx  Up/Dn 10Hz":data_rx_hint());\n'
         '    ui_draw_banner(&ui_st);\n}\nstatic const ui_scr_def_t audio_fft_screen=')

    # This board has been measured at 0x4682 in AM. Upstream FD6818 driver
    # identifies 0x73 bit 4 as AFC off. Limit the write to that exact baseline,
    # save via the existing route lifetime and restore on every stop/failure.
    p = 'boards/dm32/radio_dm32.c'
    edit(p, 'static void aprs_listen_route(bool on)\n{\n\taprs_listen = on;',
         '''#if CONFIG_AM_RX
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
#endif
\taprs_listen = on;''')

    p = 'tests/host/sim/ui_sim.c'
    edit(p, 'view.cw.refused = view.ch.mode != RADIO_MODE_FM || (view.ch.bw != RADIO_BW_12K5 && view.ch.bw != RADIO_BW_25K);',
         'view.cw.refused = view.ch.mode != RADIO_MODE_FM || view.am_unavailable || '
         '(view.am && command!=CW_RX_AUDIO_FFT_START) || (view.ch.bw != RADIO_BW_12K5 && view.ch.bw != RADIO_BW_25K);')
    p = 'tests/host/uiSignalToolsTest.c'
    edit(p, '#include "ui/ui_app.h"', '#include "ui/ui_app.h"\n#include "ui/ui_svc.h"')
    edit(p, '    // No duplicate waterfall in Tools. Signal Tools owns both real views.',
         '''    // AM probe must keep VFO AM while moving the actual dial by 10 Hz.
    sim_reset(screen,SIM_MAP_K);
    CHECK(run("amvfo vfokey dlmode:fm 1 4 5 5 ok"));
    CHECK(ui_svc_vfo_mode(RADIO_MODE_FM, VFO_VARIANT_AM));
    CHECK(sim_view()->am);
    ui_push(SCR_AUDIO_FFT,0);
    CHECK(sim_view()->cw.active && sim_view()->cw.data_rx==7);
    CHECK(run("up"));
    CHECK(sim_view()->am && sim_view()->ch.rx_hz==145500010u && !sim_view()->cw.active);
    CHECK(run("ok"));
    CHECK(sim_view()->cw.active);
    CHECK(run("down"));
    CHECK(sim_view()->ch.rx_hz==145500000u && !sim_view()->cw.active);
    CHECK(run("back"));
    CHECK(!sim_view()->cw.active && sim_rec.tx_count==0);
    // No duplicate waterfall in Tools. Signal Tools owns both real views.''')

    p = 'tests/host/radioCoreTest.c'
    edit(p, 'static void test_cw_rf(void)\n{',
         '''static void test_am_audio_probe(void)
{
    setup_codeplug();start();
    // Mock a valid AM receive path; actual ADC routing is a bench test.
    sm.view.am=true;
    sm.view.am_unavailable=false;
    req(RREQ_CW_TOOL,CW_RX_RTTY_START);
    CHECK(sm.view.cw.refused && !sm.cw_capture);
    req(RREQ_CW_TOOL,CW_RX_AUDIO_FFT_START);
    CHECK(sm.view.cw.active && sm.cw_capture && fm_capture);
    now+=10;radio_sm_tick(&sm,now);
    CHECK(sm.view.cw.active && sm.cw_capture);
    req(RREQ_CW_TOOL,CW_RX_STOP);
    CHECK(!sm.view.cw.active && !fm_capture && fm_starts==fm_stops);
    CHECK(hw.tx_calls==0 && !hw.keyed);
}

static void test_cw_rf(void)
{''')
    edit(p, '\ttest_native_audio_tools();\n\ttest_cw_rf();',
         '\ttest_native_audio_tools();\n\ttest_am_audio_probe();\n\ttest_cw_rf();')

if __name__ == '__main__':
    integrate(Path(sys.argv[1]).resolve())
