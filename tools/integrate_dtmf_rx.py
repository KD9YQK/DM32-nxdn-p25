#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Use the existing CW FM capture lifecycle for receive-only DTMF.

DTMF, RTTY, experimental PSK31, SSTV VIS and Morse are mutually exclusive; the PCM reader, buffer loss handling,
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
        ('sstv_vis', 'vis_t', 'VIS_SELFTEST', ('VIS_N','T_NONE','T_1100','T_1200','T_1300','T_1900','V_LEADER','V_BREAK','V_SECOND','V_START','V_DATA','coeff','vis_decision','sstv_vis_feed','vis_t')),
    ):
        extra = (ROOT/'experiments/signal-tools'/f'{name}.c').read_text().split('#ifdef '+macro)[0]
        for word in words:
            extra = re.sub(r'\b'+word+r'\b','pc_rx_'+word,extra)
        lo = extra.index('typedef struct {')
        hi = extra.index('} pc_rx_'+typ+';',lo)+len('} pc_rx_'+typ+';')
        header = tree/'core/radio/pc_dtmf_type.h'
        # Keep array-size macros in the header before the dependent type.
        lines = extra[:lo].splitlines(keepends=True)
        constants = ''.join(line for line in lines if line.startswith('#define pc_rx_'))
        preamble = ''.join(line for line in lines if not line.startswith('#define pc_rx_'))
        files[header] = files[header].replace('\n#endif\n','\n'+constants+extra[lo:hi]+'\n#endif\n')
        impl = tree/'core/radio/pc_dtmf_impl.inc'
        files[impl] += preamble+extra[hi:]
    header = tree/'core/radio/pc_dtmf_type.h'
    files[header] = files[header].replace('\n#endif\n',
        '\ntypedef union { pc_rx_dtmf_rx_t dtmf; pc_rx_rt_t rtty; pc_rx_psk_t psk; pc_rx_vis_t vis; } pc_data_rx_t;\n#endif\n')
    edit('core/radio/radio.h', 'CW_SEND_TEXT, CW_RX_RF_START\n',
         'CW_SEND_TEXT, CW_RX_RF_START, CW_RX_DTMF_START, CW_RX_RTTY_START, CW_RX_PSK_START, CW_RX_VIS_START\n')
    edit('core/radio/radio.h', 'key_armed, rf_tx, rf_envelope;',
         'key_armed, rf_tx, rf_envelope;\n\tuint8_t data_rx; /* 0 Morse, 1 DTMF, 2 RTTY, 3 PSK31, 4 SSTV VIS */')
    edit('core/radio/radio_sm.h', 'struct cw_audio cw_detector;',
         'struct cw_audio cw_detector;\n\tpc_data_rx_t data_detector;')
    p = tree/'core/radio/radio_sm.h'
    files[p] = '#include "radio/pc_dtmf_type.h"\n' + files[p]
    edit('core/radio/radio_task.c', 'action <= CW_RX_RF_START',
         'action <= CW_RX_VIS_START')
    p = 'core/radio/radio_sm.c'
    edit(p, '#define CW_AUDIO_STALL_MS 160u', '#define CW_AUDIO_STALL_MS 160u\n#include "radio/pc_dtmf_impl.inc"')
    edit(p, 'sm->view.cw.active = false;\n\tsm->view.cw.evidence = false;',
         'sm->view.cw.active = false;\n\tsm->view.cw.data_rx = 0;\n\tsm->view.cw.evidence = false;')
    edit(p, 'cw_audio_init(&sm->cw_detector);',
         'cw_audio_init(&sm->cw_detector);\n\tmemset(&sm->data_detector, 0, sizeof sm->data_detector);')
    edit(p, 'case CW_RX_START:\n\tcase CW_RX_RF_START:',
         'case CW_RX_START:\n\tcase CW_RX_DTMF_START:\n\tcase CW_RX_RTTY_START:\n\tcase CW_RX_PSK_START:\n\tcase CW_RX_VIS_START:\n\tcase CW_RX_RF_START:')
    edit(p, 'sm->cw_hz = sm->view.ch.rx_hz;\n\t\t\tcw_receive_reset(sm);',
         'sm->cw_hz = sm->view.ch.rx_hz;\n'
         '\t\t\tsm->view.cw.data_rx = (uint8_t)control == CW_RX_DTMF_START ? 1 : (uint8_t)control == CW_RX_RTTY_START ? 2 : (uint8_t)control == CW_RX_PSK_START ? 3 : (uint8_t)control == CW_RX_VIS_START ? 4 : 0;\n'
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
         '\t\t\t\tcase 4: {\n'
         '\t\t\t\t\tint vis = pc_rx_sstv_vis_feed(&sm->data_detector.vis, samples[i]);\n'
         '\t\t\t\t\tif (vis >= 0) {\n'
         '\t\t\t\t\t\tcw_receive_char(sm, 86); cw_receive_char(sm, 73); cw_receive_char(sm, 83); cw_receive_char(sm, 32);\n'
         '\t\t\t\t\t\tcw_receive_char(sm, (char)(48 + vis / 100));\n'
         '\t\t\t\t\t\tcw_receive_char(sm, (char)(48 + vis / 10 % 10));\n'
         '\t\t\t\t\t\tcw_receive_char(sm, (char)(48 + vis % 10));\n'
         '\t\t\t\t\t\tcw_receive_char(sm, 32);\n'
         '\t\t\t\t\t}\n'
         '\t\t\t\t\tbreak;\n\t\t\t\t}\n'
         '\t\t\t\tdefault: break;\n\t\t\t\t}\n'
         '\t\t\t\tif (d == 10 || d == 13) d = 32;\n'
         '\t\t\t\tif (d >= 32 && d <= 126) cw_receive_char(sm, (char)d);\n'
         '\t\t\t\tcontinue;\n\t\t\t}\n'
         '\t\t\tbool keyed;\n\t\t\tif (cw_audio_sample(&sm->cw_detector, samples[i], &keyed)) {')

    # Separate UI, with no transmitter functions or Morse menu changes.
    edit('core/ui/ui_nav.h', '\n\tSCR_COUNT',
         '\n#if CONFIG_CW\n\tSCR_DTMF_RX, SCR_RTTY_RX, SCR_PSK_RX, SCR_VIS_RX,\n#endif\n\tSCR_COUNT')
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
PC_DATA_SCREEN(vis_rx, 4, CW_RX_VIS_START, "SSTV VIS receive", "Mode header only")
#undef PC_DATA_SCREEN
#endif

static uint16_t signal_tools_count(void)''')
    edit(p, '#if CONFIG_MONITOR_SCAN && CONFIG_CW\n\treturn 2;\n#else\n\treturn 1;\n#endif',
         'return (CONFIG_MONITOR_SCAN ? 1u : 0u) + (CONFIG_CW ? 5u : 0u);')
    edit(p, 'static void signal_tools_item(uint16_t i, ui_item_t *it)\n{',
         'static void signal_tools_item(uint16_t i, ui_item_t *it)\n{\n'
         '#if CONFIG_CW\n'
         '\tif (i >= signal_tools_count() - 4u && i < signal_tools_count()) {\n'
         '\t\tstatic const char *const labels[] = {"DTMF receive", "RTTY receive", "PSK31 (experimental)", "SSTV VIS receive"};\n'
         '\t\tstr_copy(it->label, sizeof it->label, labels[i - (signal_tools_count() - 4u)]);\n\t\treturn;\n\t}\n#endif')
    edit(p, 'static void signal_tools_select(uint16_t i, bool hold)\n{',
         'static void signal_tools_select(uint16_t i, bool hold)\n{\n'
         '#if CONFIG_CW\n'
         '\tif (i >= signal_tools_count() - 4u && i < signal_tools_count()) {\n'
         '\t\tstatic const ui_scr_t screens[] = {SCR_DTMF_RX, SCR_RTTY_RX, SCR_PSK_RX, SCR_VIS_RX};\n'
         '\t\tui_push(screens[i - (signal_tools_count() - 4u)], 0);\n\t\treturn;\n\t}\n#endif')
    edit(p, '[SCR_MORSE] = &morse_screen,',
         '[SCR_MORSE] = &morse_screen,\n\t[SCR_DTMF_RX] = &dtmf_rx_screen,\n\t[SCR_RTTY_RX] = &rtty_rx_screen,\n\t[SCR_PSK_RX] = &psk_rx_screen,\n\t[SCR_VIS_RX] = &vis_rx_screen,')
    from integrate_sstv_image import integrate_sstv_image
    integrate_sstv_image(tree, files)
    # Generate private FT source, not yet connected to the radio task.
    ft_impl = []
    for name in ('ft_bits','ft_tones','ft_energy_scale','ft_frame'):
        src = (ROOT/'experiments/signal-tools'/f'{name}.c').read_text()
        src = re.split(r'^#ifdef [A-Z0-9_]*SELFTEST', src, maxsplit=1, flags=re.M)[0]
        src = re.sub(r'^#include "[^"]+"\s*$', '', src, flags=re.M)
        ft_impl.append(src)
    joined = '\n'.join(ft_impl)
    names = set(re.findall(r'^(?:static\s+)?(?:bool|void|unsigned|int|int32_t|uint32_t|ft_msg_kind|ff_result)\s+(\w+)\s*\(', joined, re.M))
    names.update(re.findall(r'\b(?:ft_\w+_t|ft_msg_kind|ff_result|FT_[A-Z0-9_]+|FF_[A-Z0-9_]+)\b', joined))
    names.update(re.findall(r'^static const uint8_t (\w+)\[', joined, re.M))
    name_rx = re.compile(r'\b(?:'+'|'.join(sorted(names))+r')\b')
    joined = name_rx.sub(lambda m: 'pc_ft_'+m.group(), joined)
    type_rx = re.compile(r'^typedef (?:struct|enum)\s*\{[^}]*\}\s+\w+;', re.M)
    ft_types = [m.group() for m in type_rx.finditer(joined)]
    required = ('pc_ft_ft_phase_rx_t','pc_ft_ft_frame_t','pc_ft_ft_bank_t','pc_ft_ft_auto_rx_t')
    if not all(any(t.endswith(n+';') for t in ft_types) for n in required):
        raise RuntimeError('FT generated type extraction failed')
    macros = '\n'.join(re.findall(r'^#define pc_ft_.*$', joined, re.M))
    files[tree/'core/radio/pc_ft_types.h'] = (
        '#ifndef PC_FT_TYPES_H\n#define PC_FT_TYPES_H\n#include <stdint.h>\n#include <stdbool.h>\n'
        +macros+'\n'+'\n'.join(ft_types)+'\n#endif\n')
    files[tree/'core/radio/pc_ft_impl.inc'] = (
        '#include "radio/pc_ft_types.h"\n'+type_rx.sub('',joined))
    # Native FT8/FT4 uses the same mutually exclusive FM capture session.
    # Automatic dominant-tone frequency and symbol timing acquisition.
    # Compile-time check the shared state without enabling menu entry yet.
    edit('core/radio/radio_sm.h',
         'union { pc_data_rx_t data_detector; pc_ss36_t sstv_stream; };',
         'union { pc_data_rx_t data_detector; pc_ss36_t sstv_stream; pc_ft_ft_auto_rx_t ft_rx; };')
    p = tree/'core/radio/radio_sm.h'
    files[p] = '#include "radio/pc_ft_types.h"\n' + files[p]
    edit('core/radio/radio_sm.c', '#include "radio/pc_sstv_radio.inc"',
         '#include "radio/pc_sstv_radio.inc"\n#include "radio/pc_ft_impl.inc"')
    edit('core/radio/radio_sm.c',
         'if (sm->view.cw.data_rx == 4) pc_sm_mail_reset(&sm->view.cw.sstv_rows);',
         'if (sm->view.cw.data_rx == 4) pc_sm_mail_reset(&sm->view.cw.sstv_rows);\n'
         '\tif (sm->view.cw.data_rx == 5 || sm->view.cw.data_rx == 6)\n'
         '\t\t(void)pc_ft_ft_auto_start(&sm->ft_rx, sm->view.cw.data_rx == 5 ? 8u : 4u, 0, 4);')
    edit('core/radio/radio_sm.c',
         '\t\t\t\tcase 3: d = pc_rx_psk31_feed(&sm->data_detector.psk, samples[i]); break;',
         '\t\t\t\tcase 3: d = pc_rx_psk31_feed(&sm->data_detector.psk, samples[i]); break;\n'
         '\t\t\t\tcase 5: case 6:\n'
         '\t\t\t\t\tif (pc_ft_ft_auto_feed(&sm->ft_rx, samples[i]) == pc_ft_FF_READY) {\n'
         '\t\t\t\t\t\tchar msg[25];\n'
         '\t\t\t\t\t\tif (pc_ft_ft_adaptive_message(&sm->ft_rx.rx.frame, msg, 12) != pc_ft_FT_MSG_INVALID) {\n'
         '\t\t\t\t\t\t\tfor (unsigned j = 0; j < sizeof msg && msg[j]; ++j) cw_receive_char(sm, msg[j]);\n'
         '\t\t\t\t\t\t\tcw_receive_char(sm, 32);\n'
         '\t\t\t\t\t\t}\n'
         '\t\t\t\t\t}\n'
         '\t\t\t\t\tbreak;')
    # Enable the native receive-only menu actions after decoder integration.
    edit('core/radio/radio.h',
         'CW_RX_PSK_START, CW_RX_VIS_START\n',
         'CW_RX_PSK_START, CW_RX_VIS_START, CW_RX_FT8_START, CW_RX_FT4_START\n')
    edit('core/radio/radio_task.c', 'action <= CW_RX_VIS_START',
         'action <= CW_RX_FT4_START')
    edit('core/radio/radio_sm.c', 'case CW_RX_VIS_START:\n\tcase CW_RX_RF_START:',
         'case CW_RX_VIS_START:\n\tcase CW_RX_FT8_START:\n\tcase CW_RX_FT4_START:\n\tcase CW_RX_RF_START:')
    edit('core/radio/radio_sm.c', '(uint8_t)control == CW_RX_VIS_START ? 4 : 0;',
         '(uint8_t)control == CW_RX_VIS_START ? 4 : (uint8_t)control == CW_RX_FT8_START ? 5 : (uint8_t)control == CW_RX_FT4_START ? 6 : 0;')
    edit('core/ui/ui_nav.h', 'SCR_DTMF_RX, SCR_RTTY_RX, SCR_PSK_RX, SCR_VIS_RX,',
         'SCR_DTMF_RX, SCR_RTTY_RX, SCR_PSK_RX, SCR_VIS_RX, SCR_FT8_RX, SCR_FT4_RX,')
    edit('core/ui/ui_menus.c', '#undef PC_DATA_SCREEN',
         'PC_DATA_SCREEN(ft8_rx, 5, CW_RX_FT8_START, "FT8 receive", "Auto tone; experimental")\n'
         'PC_DATA_SCREEN(ft4_rx, 6, CW_RX_FT4_START, "FT4 receive", "Auto tone; experimental")\n'
         '#undef PC_DATA_SCREEN')
    edit('core/ui/ui_menus.c', 'return (CONFIG_MONITOR_SCAN ? 1u : 0u) + (CONFIG_CW ? 5u : 0u);',
         'return (CONFIG_MONITOR_SCAN ? 1u : 0u) + (CONFIG_CW ? 7u : 0u);')
    p=tree/'core/ui/ui_menus.c'
    if files[p].count('signal_tools_count() - 4u') != 4:
        raise RuntimeError('FT menu offset anchor mismatch')
    files[p]=files[p].replace('signal_tools_count() - 4u','signal_tools_count() - 6u')
    edit('core/ui/ui_menus.c', '"SSTV Robot36"};',
         '"SSTV Robot36", "FT8 receive", "FT4 receive"};')
    edit('core/ui/ui_menus.c', 'SCR_PSK_RX, SCR_VIS_RX};',
         'SCR_PSK_RX, SCR_VIS_RX, SCR_FT8_RX, SCR_FT4_RX};')
    edit('core/ui/ui_menus.c', '[SCR_VIS_RX] = &vis_rx_screen,',
         '[SCR_VIS_RX] = &vis_rx_screen,\n\t[SCR_FT8_RX] = &ft8_rx_screen,\n\t[SCR_FT4_RX] = &ft4_rx_screen,')
    # Native audio FFT publisher: only a packed row is copied to radio view.
    fft = (ROOT/'experiments/signal-tools/audio_fft.c').read_text().split('#ifdef AF_SELFTEST')[0]
    aw = (ROOT/'experiments/signal-tools/audio_waterfall.c').read_text().split('#ifdef AW_SELFTEST')[0]
    level = aw[aw.index('static uint8_t aw_level'):aw.index('static void aw_append')]
    live = aw[aw.index('typedef struct {\n    af_fft_t fft;\n    uint8_t row'): ]
    src = fft+'\n#define AW_BLOCKS 2u\n'+level+live
    words = ('AF_N AW_BLOCKS af_fft_t af_sin sin_q15 sat16 af_load af_transform af_power '
             'aw_level aw_live_t aw_live_reset aw_live_gap aw_live_feed').split()
    rx = re.compile(r'\b(?:'+'|'.join(words)+r')\b')
    src = rx.sub(lambda m:'pc_aw_'+m.group(),src)
    types_rx = re.compile(r'^typedef struct \{[^}]*\}\s+\w+;',re.M)
    types = '\n'.join(m.group() for m in types_rx.finditer(src))
    files[tree/'core/radio/pc_aw_types.h'] = (
        '#ifndef PC_AW_TYPES_H\n#define PC_AW_TYPES_H\n#include <stdint.h>\n#include <stdbool.h>\n'
        '#define pc_aw_AF_N 256u\n'+types+'\n#endif\n')
    files[tree/'core/radio/pc_aw_impl.inc'] = (
        '#include "radio/pc_aw_types.h"\n'+types_rx.sub('',src))
    p=tree/'core/radio/radio_sm.h'
    files[p]='#include "radio/pc_aw_types.h"\n'+files[p]
    edit('core/radio/radio_sm.h','pc_ft_ft_auto_rx_t ft_rx; };',
         'pc_ft_ft_auto_rx_t ft_rx; pc_aw_aw_live_t audio_fft; };')
    edit('core/radio/radio.h','bool sstv_receiving;',
         'bool sstv_receiving;\n\t\tuint8_t audio_fft_row[32], audio_fft_seq;')
    edit('core/radio/radio_sm.c','#include "radio/pc_ft_impl.inc"',
         '#include "radio/pc_ft_impl.inc"\n#include "radio/pc_aw_impl.inc"')
    edit('core/radio/radio_sm.c','if (sm->view.cw.data_rx == 5 || sm->view.cw.data_rx == 6)',
         'if (sm->view.cw.data_rx == 7) {\n'
         '\t\tpc_aw_aw_live_reset(&sm->audio_fft);\n'
         '\t\tmemset(sm->view.cw.audio_fft_row, 0, sizeof sm->view.cw.audio_fft_row);\n'
         '\t\t++sm->view.cw.audio_fft_seq;\n\t}\n'
         '\tif (sm->view.cw.data_rx == 5 || sm->view.cw.data_rx == 6)')
    edit('core/radio/radio_sm.c','\t\t\t\tcase 5: case 6:',
         '\t\t\t\tcase 7:\n'
         '\t\t\t\t\tif (pc_aw_aw_live_feed(&sm->audio_fft, samples[i])) {\n'
         '\t\t\t\t\t\tmemcpy(sm->view.cw.audio_fft_row, sm->audio_fft.row, 32);\n'
         '\t\t\t\t\t\t++sm->view.cw.audio_fft_seq;\n'
         '\t\t\t\t\t\tchanged(sm);\n'
         '\t\t\t\t\t}\n'
         '\t\t\t\t\tbreak;\n'
         '\t\t\t\tcase 5: case 6:')
    # Activate the audio FFT application. History belongs to the UI.
    edit('core/radio/radio.h','CW_RX_FT8_START, CW_RX_FT4_START\n',
         'CW_RX_FT8_START, CW_RX_FT4_START, CW_RX_AUDIO_FFT_START\n')
    edit('core/radio/radio_task.c','action <= CW_RX_FT4_START',
         'action <= CW_RX_AUDIO_FFT_START')
    edit('core/radio/radio_sm.c','case CW_RX_FT4_START:\n\tcase CW_RX_RF_START:',
         'case CW_RX_FT4_START:\n\tcase CW_RX_AUDIO_FFT_START:\n\tcase CW_RX_RF_START:')
    edit('core/radio/radio_sm.c','(uint8_t)control == CW_RX_FT4_START ? 6 : 0;',
         '(uint8_t)control == CW_RX_FT4_START ? 6 : (uint8_t)control == CW_RX_AUDIO_FFT_START ? 7 : 0;')
    edit('core/ui/ui_nav.h','SCR_FT8_RX, SCR_FT4_RX,',
         'SCR_FT8_RX, SCR_FT4_RX, SCR_AUDIO_FFT,')
    edit('core/ui/ui_menus.c','#undef PC_DATA_SCREEN',
         '''#undef PC_DATA_SCREEN
static uint8_t audio_hist[24][32], audio_next, audio_count, audio_seq;
static void audio_fft_enter(void)
{
    memset(audio_hist, 0, sizeof audio_hist);
    audio_next = audio_count = 0;
    audio_seq = ui_view()->cw.audio_fft_seq;
    radio_req_cw(CW_RX_AUDIO_FFT_START, 0, 0);
}
static bool audio_fft_key(const input_event_t *ev)
{
    return data_rx_key(ev, 7, CW_RX_AUDIO_FFT_START);
}
static void audio_fft_draw(void)
{
    const radio_view_t *v = ui_view();
    if (v->cw.data_rx == 7) {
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
    }
    gfx_clear(ui_col.bg);
    int top = ui_draw_top(v, &ui_st, "Audio waterfall", NULL)+2;
    const font_t *f = ui_layout.tiny;
    gfx_text(f, 2, top, v->cw.refused ? "FM capture unavailable" :
        v->cw.active && v->cw.data_rx==7 ? "0 - 4 kHz  Relative level" : "Stopped", ui_col.fg);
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
    }
    ui_draw_bottom(&ui_st, "OK start/stop  Back");
    ui_draw_banner(&ui_st);
}
static const ui_scr_def_t audio_fft_screen={
    .name="audio_fft", .flags=SF_FIELD, .draw=audio_fft_draw,
    .key=audio_fft_key, .enter=audio_fft_enter, .leave=data_rx_stop,
};''')
    edit('core/ui/ui_menus.c','(CONFIG_CW ? 7u : 0u)',
         '(CONFIG_CW ? 8u : 0u)')
    p=tree/'core/ui/ui_menus.c'
    if files[p].count('signal_tools_count() - 6u')!=4:
        raise RuntimeError('Audio FFT menu offset mismatch')
    files[p]=files[p].replace('signal_tools_count() - 6u','signal_tools_count() - 7u')
    edit('core/ui/ui_menus.c','"FT8 receive", "FT4 receive"};',
         '"FT8 receive", "FT4 receive", "Audio waterfall"};')
    edit('core/ui/ui_menus.c','SCR_FT8_RX, SCR_FT4_RX};',
         'SCR_FT8_RX, SCR_FT4_RX, SCR_AUDIO_FFT};')
    edit('core/ui/ui_menus.c','[SCR_FT4_RX] = &ft4_rx_screen,',
         '[SCR_FT4_RX] = &ft4_rx_screen,\n\t[SCR_AUDIO_FFT] = &audio_fft_screen,')
    for p, content in files.items():
        p.write_text(content)
    print('Modem-free: DTMF/RTTY/PSK31/SSTV VIS share existing FM audio session')

if __name__ == '__main__':
    integrate(Path(sys.argv[1]).resolve())
