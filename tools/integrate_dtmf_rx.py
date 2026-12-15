#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Use the existing CW FM capture lifecycle for receive-only DTMF.

DTMF, RTTY, experimental PSK31 and Morse are mutually exclusive; the PCM reader, buffer loss handling,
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
        '#define PC_DTMF_TYPE_H\n#include <stdint.h>\n#include <stdbool.h>\n' + code[start:end] + '\n#endif\n')
    files[tree/'core/radio/pc_dtmf_impl.inc'] = (
        '#include "radio/pc_dtmf_type.h"\n' + code[:start] +
        code[end:].replace('char pc_rx_dtmf_feed(', 'static char pc_rx_dtmf_feed('))
    # Add further tested decoders in the same capture task and workspace.
    # Prefix private identifiers to avoid collisions in radio_sm.c.
    for name, typ, macro, words in (
        ('rtty_rx', 'rt_t', 'RT_SELFTEST', ('RT_N','RT_HOP','RT_BIT','letters','figures','rt_power','rt_tone','rt_feed','rt_t')),
        ('psk31_rx', 'psk_t', 'PSK_SELFTEST', ('osc','vc','bit_feed','psk31_feed','psk_t')),
    ):
        extra = (ROOT/'experiments/signal-tools'/f'{name}.c').read_text().split('#ifdef '+macro)[0]
        for word in words:
            extra = re.sub(r'\b'+word+r'\b','pc_rx_'+word,extra)
        lo = extra.index('typedef struct {')
        hi = extra.index('} pc_rx_'+typ+';',lo)+len('} pc_rx_'+typ+';')
        header = tree/'core/radio/pc_dtmf_type.h'
        # Preserve array-size definitions that the extracted state type needs.
        constants = re.findall(r'^#define pc_rx_[^\n]+
    header = tree/'core/radio/pc_dtmf_type.h'
    files[header] = files[header].replace('\n#endif\n',
        '\ntypedef union { pc_rx_dtmf_rx_t dtmf; pc_rx_rt_t rtty; pc_rx_psk_t psk; } pc_data_rx_t;\n#endif\n')
    edit('core/radio/radio.h', 'CW_SEND_TEXT, CW_RX_RF_START\n',
         'CW_SEND_TEXT, CW_RX_RF_START, CW_RX_DTMF_START, CW_RX_RTTY_START, CW_RX_PSK_START\n')
    edit('core/radio/radio.h', 'key_armed, rf_tx, rf_envelope;',
         'key_armed, rf_tx, rf_envelope;\n\tuint8_t data_rx; /* 0 Morse, 1 DTMF, 2 RTTY, 3 PSK31 */')
    edit('core/radio/radio_sm.h', 'struct cw_audio cw_detector;',
         'struct cw_audio cw_detector;\n\tpc_data_rx_t data_detector;')
    p = tree/'core/radio/radio_sm.h'
    files[p] = '#include "radio/pc_dtmf_type.h"\n' + files[p]
    edit('core/radio/radio_task.c', 'action <= CW_RX_RF_START',
         'action <= CW_RX_PSK_START')
    p = 'core/radio/radio_sm.c'
    edit(p, '#define CW_AUDIO_STALL_MS 160u', '#define CW_AUDIO_STALL_MS 160u\n#include "radio/pc_dtmf_impl.inc"')
    edit(p, 'sm->view.cw.active = false;\n\tsm->view.cw.evidence = false;',
         'sm->view.cw.active = false;\n\tsm->view.cw.data_rx = 0;\n\tsm->view.cw.evidence = false;')
    edit(p, 'cw_audio_init(&sm->cw_detector);',
         'cw_audio_init(&sm->cw_detector);\n\tmemset(&sm->data_detector, 0, sizeof sm->data_detector);')
    edit(p, 'case CW_RX_START:\n\tcase CW_RX_RF_START:',
         'case CW_RX_START:\n\tcase CW_RX_DTMF_START:\n\tcase CW_RX_RTTY_START:\n\tcase CW_RX_PSK_START:\n\tcase CW_RX_RF_START:')
    edit(p, 'sm->cw_hz = sm->view.ch.rx_hz;\n\t\t\tcw_receive_reset(sm);',
         'sm->cw_hz = sm->view.ch.rx_hz;\n'
         '\t\t\tsm->view.cw.data_rx = (uint8_t)control == CW_RX_DTMF_START ? 1 : (uint8_t)control == CW_RX_RTTY_START ? 2 : (uint8_t)control == CW_RX_PSK_START ? 3 : 0;\n'
         '\t\t\tcw_receive_reset(sm);')
    edit(p, 'bool evidence = cw_rx_evidence(&sm->cw_envelope);',
         'bool evidence = sm->view.cw.data_rx ? (c != 0 || sm->view.cw.evidence) : cw_rx_evidence(&sm->cw_envelope);')
    edit(p, 'bool keyed;\n\t\t\tif (cw_audio_sample(&sm->cw_detector, samples[i], &keyed)) {',
         'if (sm->view.cw.data_rx) {\n'
         '\t\t\t\tint d = -1;\n'
         '\t\t\t\tswitch (sm->view.cw.data_rx) {\n'
         '\t\t\t\tcase 1: d = pc_rx_dtmf_feed(&sm->data_detector.dtmf, samples[i]); break;\n'
         '\t\t\t\tcase 2: d = pc_rx_rt_feed(&sm->data_detector.rtty, samples[i]); break;\n'
         '\t\t\t\tcase 3: d = pc_rx_psk31_feed(&sm->data_detector.psk, samples[i]); break;\n'
         '\t\t\t\tdefault: break;\n\t\t\t\t}\n'
         '\t\t\t\tif (d == 10 || d == 13) d = 32;\n'
         '\t\t\t\tif (d >= 32 && d <= 126) cw_receive_char(sm, (char)d);\n'
         '\t\t\t\tcontinue;\n\t\t\t}\n'
         '\t\t\tbool keyed;\n\t\t\tif (cw_audio_sample(&sm->cw_detector, samples[i], &keyed)) {')

    # Separate UI, with no transmitter functions or Morse menu changes.
    edit('core/ui/ui_nav.h', '\n\tSCR_COUNT',
         '\n#if CONFIG_CW\n\tSCR_DTMF_RX, SCR_RTTY_RX, SCR_PSK_RX,\n#endif\n\tSCR_COUNT')
    p = 'core/ui/ui_menus.c'
    edit(p, 'static uint16_t signal_tools_count(void)',
         '''#if CONFIG_CW
static void data_rx_stop(void) { radio_req_cw(CW_RX_STOP, 0, 0); }
static bool data_rx_key(const input_event_t *ev, uint8_t mode, uint8_t action)
{
    if (ev->gesture != GESTURE_PRESS || ev->action != ACT_SELECT) return false;
    radio_req_cw(ui_view()->cw.active && ui_view()->cw.data_rx == mode ?
        CW_RX_STOP : action, 0, 0);
    return true;
}
static void data_rx_draw(uint8_t mode, const char *title, const char *detail)
{
    const radio_view_t *v = ui_view();
    gfx_clear(ui_col.bg);
    int y = ui_draw_top(v, &ui_st, title, NULL) + 3;
    const font_t *f = ui_layout.tiny;
    gfx_text(f, 2, y, v->cw.refused ? "FM capture unavailable" :
        v->cw.active && v->cw.data_rx == mode ? "Listening (FM audio)" : "Stopped", ui_col.fg);
    y += f->h + 2;
    gfx_text(f, 2, y, detail, ui_col.dim);
    y += f->h + 4;
    if (v->cw.data_rx == mode) {
        /* Bounded wrapping even on the smaller display geometry. */
        const char *text = v->cw.text;
        char line[17];
        for (unsigned off = 0; text[off] && y < ui_layout.hint_y - f->h;) {
            unsigned n = 0;
            while (n < sizeof line - 1u && text[off]) line[n++] = text[off++];
            line[n] = 0;
            gfx_text(f, 2, y, line, ui_col.rx);
            y += f->h + 2;
        }
    }
    ui_draw_bottom(&ui_st, "OK start/stop  Back");
    ui_draw_banner(&ui_st);
}
#define PC_DATA_SCREEN(id, mode, action, label, detail) \\
static void id##_enter(void) { radio_req_cw(action, 0, 0); } \\
static bool id##_key(const input_event_t *ev) { return data_rx_key(ev, mode, action); } \\
static void id##_draw(void) { data_rx_draw(mode, label, detail); } \\
static const ui_scr_def_t id##_screen = { \\
    .name = #id, .flags = SF_FIELD, .draw = id##_draw, \\
    .key = id##_key, .enter = id##_enter, .leave = data_rx_stop, \\
};
PC_DATA_SCREEN(dtmf_rx, 1, CW_RX_DTMF_START, "DTMF receive", "16 symbols")
PC_DATA_SCREEN(rtty_rx, 2, CW_RX_RTTY_START, "RTTY receive", "45.45 baud 2125/2295 Hz")
PC_DATA_SCREEN(psk_rx, 3, CW_RX_PSK_START, "PSK31 experimental", "1 kHz fixed; timing limited")
#undef PC_DATA_SCREEN
#endif

static uint16_t signal_tools_count(void)''')
    edit(p, '#if CONFIG_MONITOR_SCAN && CONFIG_CW\n\treturn 2;\n#else\n\treturn 1;\n#endif',
         'return (CONFIG_MONITOR_SCAN ? 1u : 0u) + (CONFIG_CW ? 4u : 0u);')
    edit(p, 'static void signal_tools_item(uint16_t i, ui_item_t *it)\n{',
         'static void signal_tools_item(uint16_t i, ui_item_t *it)\n{\n'
         '#if CONFIG_CW\n'
         '\tif (i >= signal_tools_count() - 3u && i < signal_tools_count()) {\n'
         '\t\tstatic const char *const labels[] = {"DTMF receive", "RTTY receive", "PSK31 (experimental)"};\n'
         '\t\tstr_copy(it->label, sizeof it->label, labels[i - (signal_tools_count() - 3u)]);\n\t\treturn;\n\t}\n#endif')
    edit(p, 'static void signal_tools_select(uint16_t i, bool hold)\n{',
         'static void signal_tools_select(uint16_t i, bool hold)\n{\n'
         '#if CONFIG_CW\n'
         '\tif (i >= signal_tools_count() - 3u && i < signal_tools_count()) {\n'
         '\t\tstatic const ui_scr_t screens[] = {SCR_DTMF_RX, SCR_RTTY_RX, SCR_PSK_RX};\n'
         '\t\tui_push(screens[i - (signal_tools_count() - 3u)], 0);\n\t\treturn;\n\t}\n#endif')
    edit(p, '[SCR_MORSE] = &morse_screen,',
         '[SCR_MORSE] = &morse_screen,\n\t[SCR_DTMF_RX] = &dtmf_rx_screen,\n\t[SCR_RTTY_RX] = &rtty_rx_screen,\n\t[SCR_PSK_RX] = &psk_rx_screen,')
    for p, content in files.items():
        p.write_text(content)
    print('Modem-free: DTMF/RTTY/PSK31 share existing FM audio session')

if __name__ == '__main__':
    integrate(Path(sys.argv[1]).resolve())
, extra[:lo], re.M)
        preamble = re.sub(r'^#define pc_rx_[^\n]+\n', '', extra[:lo], flags=re.M)
        files[header] = files[header].replace('\n#endif\n',
            '\n'+'\n'.join(constants)+'\n'+extra[lo:hi]+'\n#endif\n')
        impl = tree/'core/radio/pc_dtmf_impl.inc'
        files[impl] += preamble+extra[hi:]
    header = tree/'core/radio/pc_dtmf_type.h'
    files[header] = files[header].replace('\n#endif\n',
        '\ntypedef union { pc_rx_dtmf_rx_t dtmf; pc_rx_rt_t rtty; pc_rx_psk_t psk; } pc_data_rx_t;\n#endif\n')
    edit('core/radio/radio.h', 'CW_SEND_TEXT, CW_RX_RF_START\n',
         'CW_SEND_TEXT, CW_RX_RF_START, CW_RX_DTMF_START, CW_RX_RTTY_START, CW_RX_PSK_START\n')
    edit('core/radio/radio.h', 'key_armed, rf_tx, rf_envelope;',
         'key_armed, rf_tx, rf_envelope;\n\tuint8_t data_rx; /* 0 Morse, 1 DTMF, 2 RTTY, 3 PSK31 */')
    edit('core/radio/radio_sm.h', 'struct cw_audio cw_detector;',
         'struct cw_audio cw_detector;\n\tpc_data_rx_t data_detector;')
    p = tree/'core/radio/radio_sm.h'
    files[p] = '#include "radio/pc_dtmf_type.h"\n' + files[p]
    edit('core/radio/radio_task.c', 'action <= CW_RX_RF_START',
         'action <= CW_RX_PSK_START')
    p = 'core/radio/radio_sm.c'
    edit(p, '#define CW_AUDIO_STALL_MS 160u', '#define CW_AUDIO_STALL_MS 160u\n#include "radio/pc_dtmf_impl.inc"')
    edit(p, 'sm->view.cw.active = false;\n\tsm->view.cw.evidence = false;',
         'sm->view.cw.active = false;\n\tsm->view.cw.data_rx = 0;\n\tsm->view.cw.evidence = false;')
    edit(p, 'cw_audio_init(&sm->cw_detector);',
         'cw_audio_init(&sm->cw_detector);\n\tmemset(&sm->data_detector, 0, sizeof sm->data_detector);')
    edit(p, 'case CW_RX_START:\n\tcase CW_RX_RF_START:',
         'case CW_RX_START:\n\tcase CW_RX_DTMF_START:\n\tcase CW_RX_RTTY_START:\n\tcase CW_RX_PSK_START:\n\tcase CW_RX_RF_START:')
    edit(p, 'sm->cw_hz = sm->view.ch.rx_hz;\n\t\t\tcw_receive_reset(sm);',
         'sm->cw_hz = sm->view.ch.rx_hz;\n'
         '\t\t\tsm->view.cw.data_rx = (uint8_t)control == CW_RX_DTMF_START ? 1 : (uint8_t)control == CW_RX_RTTY_START ? 2 : (uint8_t)control == CW_RX_PSK_START ? 3 : 0;\n'
         '\t\t\tcw_receive_reset(sm);')
    edit(p, 'bool evidence = cw_rx_evidence(&sm->cw_envelope);',
         'bool evidence = sm->view.cw.data_rx ? (c != 0 || sm->view.cw.evidence) : cw_rx_evidence(&sm->cw_envelope);')
    edit(p, 'bool keyed;\n\t\t\tif (cw_audio_sample(&sm->cw_detector, samples[i], &keyed)) {',
         'if (sm->view.cw.data_rx) {\n'
         '\t\t\t\tint d = -1;\n'
         '\t\t\t\tswitch (sm->view.cw.data_rx) {\n'
         '\t\t\t\tcase 1: d = pc_rx_dtmf_feed(&sm->data_detector.dtmf, samples[i]); break;\n'
         '\t\t\t\tcase 2: d = pc_rx_rt_feed(&sm->data_detector.rtty, samples[i]); break;\n'
         '\t\t\t\tcase 3: d = pc_rx_psk31_feed(&sm->data_detector.psk, samples[i]); break;\n'
         '\t\t\t\tdefault: break;\n\t\t\t\t}\n'
         '\t\t\t\tif (d == 10 || d == 13) d = 32;\n'
         '\t\t\t\tif (d >= 32 && d <= 126) cw_receive_char(sm, (char)d);\n'
         '\t\t\t\tcontinue;\n\t\t\t}\n'
         '\t\t\tbool keyed;\n\t\t\tif (cw_audio_sample(&sm->cw_detector, samples[i], &keyed)) {')

    # Separate UI, with no transmitter functions or Morse menu changes.
    edit('core/ui/ui_nav.h', '\n\tSCR_COUNT',
         '\n#if CONFIG_CW\n\tSCR_DTMF_RX, SCR_RTTY_RX, SCR_PSK_RX,\n#endif\n\tSCR_COUNT')
    p = 'core/ui/ui_menus.c'
    edit(p, 'static uint16_t signal_tools_count(void)',
         '''#if CONFIG_CW
static void data_rx_stop(void) { radio_req_cw(CW_RX_STOP, 0, 0); }
static bool data_rx_key(const input_event_t *ev, uint8_t mode, uint8_t action)
{
    if (ev->gesture != GESTURE_PRESS || ev->action != ACT_SELECT) return false;
    radio_req_cw(ui_view()->cw.active && ui_view()->cw.data_rx == mode ?
        CW_RX_STOP : action, 0, 0);
    return true;
}
static void data_rx_draw(uint8_t mode, const char *title, const char *detail)
{
    const radio_view_t *v = ui_view();
    gfx_clear(ui_col.bg);
    int y = ui_draw_top(v, &ui_st, title, NULL) + 3;
    const font_t *f = ui_layout.tiny;
    gfx_text(f, 2, y, v->cw.refused ? "FM capture unavailable" :
        v->cw.active && v->cw.data_rx == mode ? "Listening (FM audio)" : "Stopped", ui_col.fg);
    y += f->h + 2;
    gfx_text(f, 2, y, detail, ui_col.dim);
    y += f->h + 4;
    if (v->cw.data_rx == mode) {
        /* Bounded wrapping even on the smaller display geometry. */
        const char *text = v->cw.text;
        char line[17];
        for (unsigned off = 0; text[off] && y < ui_layout.hint_y - f->h;) {
            unsigned n = 0;
            while (n < sizeof line - 1u && text[off]) line[n++] = text[off++];
            line[n] = 0;
            gfx_text(f, 2, y, line, ui_col.rx);
            y += f->h + 2;
        }
    }
    ui_draw_bottom(&ui_st, "OK start/stop  Back");
    ui_draw_banner(&ui_st);
}
#define PC_DATA_SCREEN(id, mode, action, label, detail) \\
static void id##_enter(void) { radio_req_cw(action, 0, 0); } \\
static bool id##_key(const input_event_t *ev) { return data_rx_key(ev, mode, action); } \\
static void id##_draw(void) { data_rx_draw(mode, label, detail); } \\
static const ui_scr_def_t id##_screen = { \\
    .name = #id, .flags = SF_FIELD, .draw = id##_draw, \\
    .key = id##_key, .enter = id##_enter, .leave = data_rx_stop, \\
};
PC_DATA_SCREEN(dtmf_rx, 1, CW_RX_DTMF_START, "DTMF receive", "16 symbols")
PC_DATA_SCREEN(rtty_rx, 2, CW_RX_RTTY_START, "RTTY receive", "45.45 baud 2125/2295 Hz")
PC_DATA_SCREEN(psk_rx, 3, CW_RX_PSK_START, "PSK31 experimental", "1 kHz fixed; timing limited")
#undef PC_DATA_SCREEN
#endif

static uint16_t signal_tools_count(void)''')
    edit(p, '#if CONFIG_MONITOR_SCAN && CONFIG_CW\n\treturn 2;\n#else\n\treturn 1;\n#endif',
         'return (CONFIG_MONITOR_SCAN ? 1u : 0u) + (CONFIG_CW ? 4u : 0u);')
    edit(p, 'static void signal_tools_item(uint16_t i, ui_item_t *it)\n{',
         'static void signal_tools_item(uint16_t i, ui_item_t *it)\n{\n'
         '#if CONFIG_CW\n'
         '\tif (i >= signal_tools_count() - 3u && i < signal_tools_count()) {\n'
         '\t\tstatic const char *const labels[] = {"DTMF receive", "RTTY receive", "PSK31 (experimental)"};\n'
         '\t\tstr_copy(it->label, sizeof it->label, labels[i - (signal_tools_count() - 3u)]);\n\t\treturn;\n\t}\n#endif')
    edit(p, 'static void signal_tools_select(uint16_t i, bool hold)\n{',
         'static void signal_tools_select(uint16_t i, bool hold)\n{\n'
         '#if CONFIG_CW\n'
         '\tif (i >= signal_tools_count() - 3u && i < signal_tools_count()) {\n'
         '\t\tstatic const ui_scr_t screens[] = {SCR_DTMF_RX, SCR_RTTY_RX, SCR_PSK_RX};\n'
         '\t\tui_push(screens[i - (signal_tools_count() - 3u)], 0);\n\t\treturn;\n\t}\n#endif')
    edit(p, '[SCR_MORSE] = &morse_screen,',
         '[SCR_MORSE] = &morse_screen,\n\t[SCR_DTMF_RX] = &dtmf_rx_screen,\n\t[SCR_RTTY_RX] = &rtty_rx_screen,\n\t[SCR_PSK_RX] = &psk_rx_screen,')
    for p, content in files.items():
        p.write_text(content)
    print('Modem-free: DTMF/RTTY/PSK31 share existing FM audio session')

if __name__ == '__main__':
    integrate(Path(sys.argv[1]).resolve())
