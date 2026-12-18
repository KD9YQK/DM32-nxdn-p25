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
    edit(p,'#include "radio/pc_ft_types.h"\n','')
    edit(p,'pc_ft_ft_auto_rx_t ft_rx;','martin_t sstv_martin;')
    edit('core/radio/radio.h','bool sstv_receiving;','bool sstv_receiving;\n\t\tuint8_t sstv_mode; /* VIS of active/last supported image */')
    p='core/radio/radio_sm.c'
    edit(p,'#include "radio/pc_ft_impl.inc"\n','')
    edit(p,'''\tif (sm->view.cw.data_rx == 5 || sm->view.cw.data_rx == 6 || sm->view.cw.data_rx == 10)
\t\t(void)pc_ft_ft_auto_start_mode(&sm->ft_rx, sm->view.cw.data_rx == 10 ? pc_ft_FT_MODE_2 :
\t\t\tsm->view.cw.data_rx == 5 ? pc_ft_FT_MODE_8 : pc_ft_FT_MODE_4, 0, 4);
''','')
    edit(p,'if (sm->view.cw.data_rx == 4) pc_sm_mail_reset(&sm->view.cw.sstv_rows);',
         'if (sm->view.cw.data_rx == 4) { pc_sm_mail_reset(&sm->view.cw.sstv_rows); sm->view.cw.sstv_mode=0; }')
    for action in ('FT8','FT4','FT2'):
        edit(p,f'\tcase CW_RX_{action}_START:\n','')
    for old in ('(uint8_t)control == CW_RX_FT8_START ? 5 : ', '(uint8_t)control == CW_RX_FT4_START ? 6 : ', '(uint8_t)control == CW_RX_FT2_START ? 10 : '):
        edit(p,old,'')
    edit(p,'(uint8_t)control == CW_RX_AUDIO_FFT_START) && !sm->view.cw.preview',
         '((uint8_t)control == CW_RX_AUDIO_FFT_START || (uint8_t)control == CW_RX_VIS_START || (uint8_t)control == CW_RX_DTMF_START)) && !sm->view.cw.preview')
    edit(p,'sm->cw_capture && sm->view.cw.data_rx == 7)',
         'sm->cw_capture && (sm->view.cw.data_rx == 7 || sm->view.cw.data_rx == 4 || sm->view.cw.data_rx == 1))')
    file=tree/p
    s=file.read_text()
    start=s.index('\t\t\t\tcase 5: case 6: case 10:\n')
    end=s.index('\t\t\t\tcase 4: {',start)
    edit(p,s[start:end],'')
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
         '''if (vis == 8 || vis == 40 || vis == 44) {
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
         'v->cw.sstv_receiving?(v->cw.sstv_mode==44?"Receiving Martin 1":v->cw.sstv_mode==40?"Receiving Martin 2":"Receiving Robot36"):"Waiting for VIS"')
    edit(p,'"SSTV Robot36", "FT8 receive", "FT4 receive", "FT2 receive", "Audio FFT"',
         '"SSTV receive", "Audio FFT"')
    edit(p,'SCR_VIS_RX, SCR_FT8_RX, SCR_FT4_RX, SCR_FT2_RX, SCR_AUDIO_FFT',
         'SCR_VIS_RX, SCR_AUDIO_FFT')
    for rx, num, mode, desc in (('ft8',8,5,'Auto tone; experimental'),('ft4',4,6,'Auto tone; experimental'),('ft2',2,10,'Experimental FT2 audio')):
        edit(p,f'PC_DATA_SCREEN({rx}_rx, {mode}, CW_RX_FT{num}_START, "FT{num} receive", "{desc}")\n','')
        edit(p,f'\t[SCR_FT{num}_RX] = &{rx}_rx_screen,\n','')
    edit(p,'(CONFIG_CW ? 11u : 0u)','(CONFIG_CW ? 8u : 0u)')
    file=tree/p
    s=file.read_text()
    assert s.count('signal_tools_count() - 10u')==4
    file.write_text(s.replace('signal_tools_count() - 10u','signal_tools_count() - 7u'))
    # Ordinary AM audio, but keep 10 Hz tuning only on its spectrum screen.
    edit(p,'ui_draw_top(v, &ui_st, v->am?"AM audio probe":"Audio FFT", NULL)',
         'ui_draw_top(v, &ui_st, "Audio FFT", NULL)')
    edit(p,'muted?"Squelch closed":v->am?"AM audio test":"Audio spectrum"',
         'muted?"Squelch closed":"Audio spectrum"')

    p='tests/host/sim/ui_sim.c'
    edit(p,'case CW_RX_VIS_START: case CW_RX_FT8_START: case CW_RX_FT4_START:','case CW_RX_VIS_START:')
    edit(p,'    case CW_RX_FT2_START:\n','')
    edit(p,'            command==CW_RX_FT8_START?5:command==CW_RX_FT4_START?6:\n','')
    edit(p,'command==CW_RX_PAGING_NUMERIC?9:command==CW_RX_FT2_START?10:0;',
         'command==CW_RX_PAGING_NUMERIC?9:0;')
    edit(p,'(view.am && command!=CW_RX_AUDIO_FFT_START)',
         '(view.am && command!=CW_RX_AUDIO_FFT_START && command!=CW_RX_VIS_START && command!=CW_RX_DTMF_START)')
    p='tests/host/uiSignalToolsTest.c'
    for num in (8,4,2):
        edit(p,f'        {{"FT{num} receive", SCR_FT{num}_RX}},\n','')
    edit(p,'{"SSTV Robot36", SCR_VIS_RX}','{"SSTV receive", SCR_VIS_RX}')
    edit(p,'{"SSTV Robot36",4},{"FT8 receive",5},{"FT4 receive",6},\n        {"FT2 receive",10},{"Audio FFT",7}',
         '{"SSTV receive",4},{"Audio FFT",7}')
    edit(p,'    // No duplicate waterfall in Tools. Signal Tools owns both real views.',
         '''    ui_push(SCR_VIS_RX,0);
    CHECK(sim_view()->am && sim_view()->cw.active && sim_view()->cw.data_rx==4);
    CHECK(run("back"));
    CHECK(!sim_view()->cw.active);
    ui_push(SCR_SIGNAL_TOOLS,0);
    CHECK(!select_named_tool(SCR_SIGNAL_TOOLS,"FT8 receive"));
    CHECK(!select_named_tool(SCR_SIGNAL_TOOLS,"FT4 receive"));
    CHECK(!select_named_tool(SCR_SIGNAL_TOOLS,"FT2 receive"));
    CHECK(run("back"));
    // No duplicate waterfall in Tools. Signal Tools owns both real views.''')
    p='tests/host/radioCoreTest.c'
    edit(p,'CW_RX_FT8_START,CW_RX_FT4_START,CW_RX_AUDIO_FFT_START,CW_RX_FT2_START','CW_RX_AUDIO_FFT_START')
    edit(p,'static const uint8_t modes[]={1,2,3,4,5,6,7,10};','static const uint8_t modes[]={1,2,3,4,7};')
    edit(p,'    req(RREQ_CW_TOOL,CW_RX_FT8_START);\n    CHECK(sm.view.cw.refused && !sm.cw_capture);',
         '''    static const uint8_t retired[]={CW_RX_FT8_START,CW_RX_FT4_START,CW_RX_FT2_START};
    for (unsigned k=0;k<sizeof retired;++k) {
        for (unsigned am=0;am<2;++am) {
            sm.view.am=am;
            req(RREQ_CW_TOOL,retired[k]);
            CHECK(sm.view.cw.refused && !sm.cw_capture);
        }
    }
    static const uint8_t am_rx[]={CW_RX_VIS_START,CW_RX_DTMF_START};
    for(unsigned k=0;k<sizeof am_rx;++k) {
        req(RREQ_CW_TOOL,am_rx[k]);
        CHECK(sm.view.cw.active && sm.cw_capture && fm_capture);
        now+=10;radio_sm_tick(&sm,now);
        CHECK(sm.view.cw.active && sm.cw_capture);
        req(RREQ_CW_TOOL,CW_RX_STOP);
        CHECK(!sm.view.cw.active && !fm_capture && fm_starts==fm_stops);
    }''')
    polish(tree)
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
