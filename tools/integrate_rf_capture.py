#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Connect the experimental RF row collector to the existing monitor RX owner.

Only bounded linear rasters (2..64 positions) produce rows. Normal wide and
list scans remain unchanged. Collect settled MC_LISTEN samples before the
threshold/evidence logic, and publish via the existing radio view. No new
radio request, tuning, PTT, or ownership logic.
"""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]

def replace(s, old, new):
    if s.count(old) != 1:
        raise RuntimeError('RF capture anchor missing/ambiguous: ' + old)
    return s.replace(old, new)

def integrate(tree):
    files = {}
    def edit(rel, old, new):
        p = tree / rel
        s = files[p] if p in files else p.read_text()
        files[p] = replace(s, old, new)

    # Keep a separate per-radio-state workspace. Only the radio task mutates it.
    core = (ROOT / 'experiments/signal-tools/rf_scan_capture.c').read_text()
    start = core.index('typedef struct {')
    end = core.index('} rf_capture_t;', start) + len('} rf_capture_t;')
    typ = core[start:end]
    files[tree / 'core/radio/rf_capture_type.h'] = (
        '/* SPDX-License-Identifier: GPL-3.0-or-later */\n'
        '#ifndef RADIO_RF_CAPTURE_TYPE_H\n#define RADIO_RF_CAPTURE_TYPE_H\n'
        '#include <stdint.h>\n#include <stdbool.h>\n' + typ + '\n#endif\n')
    impl = core[end:core.index('uint8_t rf_capture_pixel(')]
    impl = replace(impl, 'bool rf_capture_reset(', 'static bool rf_capture_reset(')
    impl = replace(impl, 'bool rf_capture_sample(', 'static bool rf_capture_sample(')
    files[tree / 'core/radio/rf_capture_impl.inc'] = (
        '/* SPDX-License-Identifier: GPL-3.0-or-later */\n'
        '#include "radio/rf_capture_type.h"\n' + impl)
    edit('core/radio/radio.h', '#include "radio/monitor_cw.h"',
         '#include "radio/monitor_cw.h"\n#include "radio/rf_capture_type.h"')
    # Later overlays can grow or reorder the monitor metadata fields.
    # Target its unique typedef terminator rather than a particular field.
    edit('core/radio/radio.h', '} radio_monitor_view_t;',
         '\t// Packed settled RSSI row, two bins per byte. Zero = unavailable.\n'
         '\tuint32_t spectrum_first, spectrum_step, spectrum_seq;\n'
         '\tuint8_t spectrum_bins, spectrum_row[32];\n'
         '\tbool spectrum_continuous;\n'
         '} radio_monitor_view_t;')
    edit('core/radio/radio_sm.h', 'struct mc_session monitor_session;',
         'struct mc_session monitor_session;\n\trf_capture_t monitor_spectrum;')
    # Install helpers within the existing CONFIG_MONITOR_SCAN block.
    signature = 'bool radio_sm_monitor_start(radio_sm_t *sm, const struct mc_cfg *requested, uint32_t now_ms)'
    edit('core/radio/radio_sm.c', signature,
         '#include "radio/rf_capture_impl.inc"\n\n'
         'static void monitor_spectrum_start(radio_sm_t *sm, const struct mc_cfg *cfg, bool started)\n'
         '{\n'
         '\tradio_monitor_view_t *v = &sm->view.monitor_scan;\n'
         '\tmemset(&sm->monitor_spectrum, 0, sizeof sm->monitor_spectrum);\n'
         '\tv->spectrum_first = v->spectrum_step = v->spectrum_seq = 0;\n'
         '\tv->spectrum_bins = 0;\n'
         '\tv->spectrum_continuous = false;\n'
         '\tmemset(v->spectrum_row, 0, sizeof v->spectrum_row);\n'
         '\tif (!started || cfg->auto_digital || cfg->list_count || !cfg->step || cfg->hi <= cfg->lo)\n'
         '\t\treturn;\n'
         '\tuint32_t span = cfg->hi - cfg->lo;\n'
         '\tif (span / cfg->step > 63u || span / cfg->step < 1u ||\n'
         '\t    !rf_capture_reset(&sm->monitor_spectrum, cfg->lo, cfg->step))\n'
         '\t\treturn;\n'
         '\tv->spectrum_first = cfg->lo;\n'
         '\tv->spectrum_step = cfg->step;\n'
         '\tv->spectrum_bins = (uint8_t)(span / cfg->step + 1u);\n'
         '}\n\n' + signature)
    edit('core/radio/radio_sm.c',
         'enum mc_action action = mc_session_start(&sm->monitor_session, &cfg, now_ms, &monitor_ops, sm);',
         'enum mc_action action = mc_session_start(&sm->monitor_session, &cfg, now_ms, &monitor_ops, sm);\n'
         '\tmonitor_spectrum_start(sm, &cfg, action == MC_TUNE);')
    edit('core/radio/radio_sm.c',
         'struct mc_sample sample = { .tune_id = scan->tune_id, .rssi = st.rssi_dbm, .valid = st.rssi_dbm < 0,\n\t\t.carrier = scan->cfg.auto_digital && auto_carrier(&st) };',
         'struct mc_sample sample = { .tune_id = scan->tune_id, .rssi = st.rssi_dbm, .valid = st.rssi_dbm < 0,\n\t\t.carrier = scan->cfg.auto_digital && auto_carrier(&st) };\n'
         '\t// Observe only settled, unclassified samples before scanner thresholding.\n'
         '\tif (session->owns_rx && scan->state == MC_LISTEN &&\n'
         '\t    rf_capture_sample(&sm->monitor_spectrum, scan->hz, sample.tune_id,\n'
         '\t                      sample.rssi, true, sample.valid)) {\n'
         '\t\tradio_monitor_view_t *v = &sm->view.monitor_scan;\n'
         '\t\tmemcpy(v->spectrum_row, sm->monitor_spectrum.row, sizeof v->spectrum_row);\n'
         '\t\tv->spectrum_seq = sm->monitor_spectrum.seq;\n'
         '\t\tchanged(sm);\n'
         '\t}')
    # Toggle only inside a live bounded user scan. Reuse the existing skip
    # path to exit a held/probing state; do not retune from the UI.
    edit('core/radio/radio.h',
         'RADIO_MONITOR_RESUME, RADIO_MONITOR_SKIP };',
         'RADIO_MONITOR_RESUME, RADIO_MONITOR_SKIP, RADIO_MONITOR_SPECTRUM };')
    edit('core/radio/radio_sm.c',
         'static void monitor_command(radio_sm_t *sm, int32_t cmd, uint32_t now_ms)\n{',
         'static void monitor_command(radio_sm_t *sm, int32_t cmd, uint32_t now_ms)\n{\n'
         '\tif (cmd == RADIO_MONITOR_SPECTRUM) {\n'
         '\t\tstruct mc_session *session = &sm->monitor_session;\n'
         '\t\tradio_monitor_view_t *v = &sm->view.monitor_scan;\n'
         '\t\tif (!session->owns_rx || session->restore_fault || v->spectrum_bins < 2u ||\n'
         '\t\t    session->scan.cfg.auto_digital || session->scan.cfg.filter == MC_FREQ_COPY)\n'
         '\t\t\treturn;\n'
         '\t\tv->spectrum_continuous = !v->spectrum_continuous;\n'
         '\t\tif (v->spectrum_continuous && (session->scan.state == MC_HELD ||\n'
         '\t\t    session->scan.state == MC_VERIFY || v->manual_audio))\n'
         '\t\t\tcmd = RADIO_MONITOR_SKIP;\n'
         '\t\telse { changed(sm); return; }\n'
         '\t}')
    # Collect actual RSSI first. Suppress only the copy passed to the existing
    # classifier; its normal dwell, advance and hardware ownership remain.
    edit('core/radio/radio_sm.c',
         'enum mc_action action = mc_poll(scan, now_ms, sample, monitor_allowed, sm);',
         'if (sm->view.monitor_scan.spectrum_continuous && scan->state == MC_LISTEN) {\n'
         '\t\tsample.valid = false;\n\t\tsample.carrier = false;\n\t\tsample.evidence = MC_UNKNOWN;\n\t}\n'
         '\tenum mc_action action = mc_poll(scan, now_ms, sample, monitor_allowed, sm);')

    # A continuous waterfall measures RSSI, not protocol evidence. The scan
    # has already waited its hardware settling interval by MC_LISTEN.
    # Advance after the first usable measurement rather than waiting out
    # the discovery dwell; invalid readings retain the ordinary timeout.
    edit('core/radio/radio_sm.c',
         'if (sm->view.monitor_scan.spectrum_continuous && scan->state == MC_LISTEN) {\n'
         '\t\tsample.valid = false;',
         'bool spectrum_step = sm->view.monitor_scan.spectrum_continuous && scan->state == MC_LISTEN &&\n'
         '\t\tsample.valid && sample.rssi >= -160;\n'
         '\tif (sm->view.monitor_scan.spectrum_continuous && scan->state == MC_LISTEN) {\n'
         '\t\tsample.valid = false;')
    edit('core/radio/radio_sm.c',
         'enum mc_action action = mc_poll(scan, now_ms, sample, monitor_allowed, sm);',
         'enum mc_action action = spectrum_step ? mc_advance(scan, now_ms, monitor_allowed, sm) :\n'
         '\t\tmc_poll(scan, now_ms, sample, monitor_allowed, sm);')
    edit('tests/host/radioCoreTest.c','static void test_monitor_scan(void)\n{',
         '''static void test_fast_waterfall(void)
{
    setup_codeplug();start();
    uint32_t saved=hw.rx_hz;
    const struct mc_cfg cfg={.lo=146625000,.hi=146637500,.step=6250,
                            .threshold=-90,.filter=MC_BOTH};
    hw.st.rssi_dbm=-75;
    CHECK(radio_sm_monitor_start(&sm,&cfg,now));
    req(RREQ_MONITOR_SCAN,RADIO_MONITOR_SPECTRUM);
    CHECK(sm.view.monitor_scan.spectrum_continuous);
    run(25);
    CHECK(hw.rx_hz==cfg.lo); // Never sample/retune before the normal settle.
    run(195);
    CHECK(sm.view.monitor_scan.spectrum_seq>=1u && scan_hw_rx_only);
    CHECK(sm.view.monitor_scan.state!=MC_HELD && sm.view.monitor_scan.state!=MC_VERIFY);
    CHECK(sm.view.monitor_scan.spectrum_row[0]!=0);
    req(RREQ_MONITOR_SCAN,RADIO_MONITOR_PAUSE);
    uint32_t hz=hw.rx_hz,seq=sm.view.monitor_scan.spectrum_seq;
    run(250);
    CHECK(hw.rx_hz==hz && sm.view.monitor_scan.spectrum_seq==seq);
    req(RREQ_MONITOR_SCAN,RADIO_MONITOR_STOP);
    CHECK(hw.rx_hz==saved && !scan_hw_rx_only && hw.tx_calls==0);

    // A failed/invalid measurement must not create a fictitious fast bin.
    hw.st.rssi_dbm=0;
    CHECK(radio_sm_monitor_start(&sm,&cfg,now));
    req(RREQ_MONITOR_SCAN,RADIO_MONITOR_SPECTRUM);
    run(70);
    CHECK(hw.rx_hz==cfg.lo && sm.view.monitor_scan.spectrum_seq==0);
    hw.st.rssi_dbm=-120;
    run(20);
    CHECK(hw.rx_hz==cfg.lo+cfg.step);
    req(RREQ_MONITOR_SCAN,RADIO_MONITOR_STOP);
    CHECK(hw.rx_hz==saved && !scan_hw_rx_only && hw.tx_calls==0);
}

static void test_monitor_scan(void)
{''')
    edit('tests/host/radioCoreTest.c','test_monitor_scan();',
         'test_monitor_scan();\n\ttest_fast_waterfall();')

    edit('docs/spec/radio-features.md',
         "The displayed frequency is the receiver's tuned raster point.",
         "In continuous RF waterfall mode, a valid settled RSSI measurement advances the bounded raster without waiting for protocol discovery. Invalid measurements retain the ordinary dwell timeout. Normal discovery mode retains its full dwell and classification.\n\n"
         "The displayed frequency is the receiver's tuned raster point.")
    edit('docs/user/12-scan.md',
         'Transmit remains inhibited while this receive session is active. Ordinary VFO scan is available without this',
         'In the modem-free RF waterfall, **1** toggles the continuous RSSI sweep. It advances after a valid settled reading instead of waiting for a protocol match; short bursts may be missed. Disable continuous sweep to use normal discovery.\n\n'
         'Transmit remains inhibited while this receive session is active. Ordinary VFO scan is available without this')
    from integrate_rf_display import integrate_display
    integrate_display(tree, files)
    for p, content in files.items():
        p.write_text(content)
    print('Modem-free monitor: bounded settled RSSI rows published via radio view')

if __name__ == '__main__':
    integrate(Path(sys.argv[1]).resolve())
