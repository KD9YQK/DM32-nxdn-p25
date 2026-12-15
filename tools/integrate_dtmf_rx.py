#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Use the existing CW FM capture lifecycle for receive-only DTMF.

DTMF and Morse are mutually exclusive; the PCM reader, buffer loss handling,
FM availability checks, tuning/TX cancellation and APRS/MDC arbitration
remain with the existing radio task. No changes to DTMF transmit.
"""
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]

def integrate(tree):
    files = {}
    def edit(rel, old, new):
        p = tree / rel
        s = files[p] if p in files else p.read_text()
        if s.count(old) != 1:
            raise RuntimeError('DTMF integration anchor missing/ambiguous: ' + old)
        files[p] = s.replace(old, new)

    # Namespace the tested detector, then separate type and implementation
    # so it can use the radio state object's existing CPU-RAM placement.
    code = (ROOT / 'experiments/signal-tools/dtmf_rx.c').read_text().split('#ifdef DTMF_SELFTEST')[0]
    for word in ('coef', 'digits', 'power', 'dtmf_feed', 'dtmf_rx_t', 'DTMF_N', 'DTMF_BINS'):
        code = re.sub(r'\b' + word + r'\b', 'pc_rx_' + word, code)
    start = code.index('typedef struct {')
    end = code.index('} pc_rx_dtmf_rx_t;', start) + len('} pc_rx_dtmf_rx_t;')
    files[tree/'core/radio/pc_dtmf_type.h'] = (
        '/* SPDX-License-Identifier: GPL-3.0-or-later */\n#ifndef PC_DTMF_TYPE_H\n'
        '#define PC_DTMF_TYPE_H\n#include <stdint.h>\n' + code[start:end] + '\n#endif\n')
    files[tree/'core/radio/pc_dtmf_impl.inc'] = (
        '#include "radio/pc_dtmf_type.h"\n' + code[:start] +
        code[end:].replace('char pc_rx_dtmf_feed(', 'static char pc_rx_dtmf_feed('))
    edit('core/radio/radio.h', 'CW_SEND_TEXT, CW_RX_RF_START\n',
         'CW_SEND_TEXT, CW_RX_RF_START, CW_RX_DTMF_START\n')
    edit('core/radio/radio.h', 'key_armed, rf_tx, rf_envelope;',
         'key_armed, rf_tx, rf_envelope, dtmf_rx;')
    edit('core/radio/radio_sm.h', 'struct cw_audio cw_detector;',
         'struct cw_audio cw_detector;\n\tpc_rx_dtmf_rx_t dtmf_detector;')
    p = tree/'core/radio/radio_sm.h'
    files[p] = '#include "radio/pc_dtmf_type.h"\n' + files[p]
    edit('core/radio/radio_task.c', 'action <= CW_RX_RF_START',
         'action <= CW_RX_DTMF_START')
    p = 'core/radio/radio_sm.c'
    edit(p, '#define CW_AUDIO_STALL_MS 160u', '#define CW_AUDIO_STALL_MS 160u\n#include "radio/pc_dtmf_impl.inc"')
    edit(p, 'sm->view.cw.active = false;\n\tsm->view.cw.evidence = false;',
         'sm->view.cw.active = false;\n\tsm->view.cw.dtmf_rx = false;\n\tsm->view.cw.evidence = false;')
    edit(p, 'cw_audio_init(&sm->cw_detector);',
         'cw_audio_init(&sm->cw_detector);\n\tmemset(&sm->dtmf_detector, 0, sizeof sm->dtmf_detector);')
    edit(p, 'case CW_RX_START:\n\tcase CW_RX_RF_START:',
         'case CW_RX_START:\n\tcase CW_RX_DTMF_START:\n\tcase CW_RX_RF_START:')
    edit(p, 'sm->cw_hz = sm->view.ch.rx_hz;\n\t\t\tcw_receive_reset(sm);',
         'sm->cw_hz = sm->view.ch.rx_hz;\n'
         '\t\t\tsm->view.cw.dtmf_rx = (uint8_t)control == CW_RX_DTMF_START;\n'
         '\t\t\tcw_receive_reset(sm);')
    edit(p, 'bool evidence = cw_rx_evidence(&sm->cw_envelope);',
         'bool evidence = sm->view.cw.dtmf_rx ? (c != 0 || sm->view.cw.evidence) : cw_rx_evidence(&sm->cw_envelope);')
    edit(p, 'bool keyed;\n\t\t\tif (cw_audio_sample(&sm->cw_detector, samples[i], &keyed)) {',
         'if (sm->view.cw.dtmf_rx) {\n'
         '\t\t\t\tchar d = pc_rx_dtmf_feed(&sm->dtmf_detector, samples[i]);\n'
         '\t\t\t\tif (d) cw_receive_char(sm, d);\n'
         '\t\t\t\tcontinue;\n\t\t\t}\n'
         '\t\t\tbool keyed;\n\t\t\tif (cw_audio_sample(&sm->cw_detector, samples[i], &keyed)) {')

    # Separate UI, with no transmitter functions or Morse menu changes.
    edit('core/ui/ui_nav.h', '\n\tSCR_COUNT',
         '\n#if CONFIG_CW\n\tSCR_DTMF_RX,\n#endif\n\tSCR_COUNT')
    p = 'core/ui/ui_menus.c'
    edit(p, 'static uint16_t signal_tools_count(void)',
         '''#if CONFIG_CW
static void dtmf_rx_enter(void)
{
    radio_req_cw(CW_RX_DTMF_START, 0, 0);
}
static void dtmf_rx_leave(void) { radio_req_cw(CW_RX_STOP, 0, 0); }
static bool dtmf_rx_key(const input_event_t *ev)
{
    if (ev->gesture != GESTURE_PRESS || ev->action != ACT_SELECT)
        return false;
    radio_req_cw(ui_view()->cw.active && ui_view()->cw.dtmf_rx ?
        CW_RX_STOP : CW_RX_DTMF_START, 0, 0);
    return true;
}
static void dtmf_rx_draw(void)
{
    const radio_view_t *v = ui_view();
    gfx_clear(ui_col.bg);
    int y = ui_draw_top(v, &ui_st, "DTMF receive", NULL) + 3;
    const font_t *f = ui_layout.tiny;
    gfx_text(f, 2, y, v->cw.refused ? "FM capture unavailable" :
        v->cw.active && v->cw.dtmf_rx ? "Listening (FM audio)" : "Stopped", ui_col.fg);
    y += f->h + 4;
    if (v->cw.dtmf_rx)
        gfx_text(f, 2, y, v->cw.text, ui_col.rx);
    ui_draw_bottom(&ui_st, "OK start/stop  Back");
    ui_draw_banner(&ui_st);
}
static const ui_scr_def_t dtmf_rx_screen = {
    .name = "dtmf-rx", .flags = SF_FIELD, .draw = dtmf_rx_draw,
    .key = dtmf_rx_key, .enter = dtmf_rx_enter, .leave = dtmf_rx_leave,
};
#endif

static uint16_t signal_tools_count(void)''')
    edit(p, '#if CONFIG_MONITOR_SCAN && CONFIG_CW\n\treturn 2;\n#else\n\treturn 1;\n#endif',
         'return (CONFIG_MONITOR_SCAN ? 1u : 0u) + (CONFIG_CW ? 2u : 0u);')
    edit(p, 'static void signal_tools_item(uint16_t i, ui_item_t *it)\n{',
         'static void signal_tools_item(uint16_t i, ui_item_t *it)\n{\n'
         '#if CONFIG_CW\n'
         '\tif (i == signal_tools_count() - 1u) {\n'
         '\t\tstr_copy(it->label, sizeof it->label, "DTMF receive");\n\t\treturn;\n\t}\n#endif')
    edit(p, 'static void signal_tools_select(uint16_t i, bool hold)\n{',
         'static void signal_tools_select(uint16_t i, bool hold)\n{\n'
         '#if CONFIG_CW\n'
         '\tif (i == signal_tools_count() - 1u) {\n'
         '\t\tui_push(SCR_DTMF_RX, 0);\n\t\treturn;\n\t}\n#endif')
    edit(p, '[SCR_MORSE] = &morse_screen,',
         '[SCR_MORSE] = &morse_screen,\n\t[SCR_DTMF_RX] = &dtmf_rx_screen,')
    for p, content in files.items():
        p.write_text(content)
    print('Modem-free: DTMF RX uses existing FM audio session')

if __name__ == '__main__':
    integrate(Path(sys.argv[1]).resolve())
