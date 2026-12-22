#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Upgrade the existing APRS scope in a fully prepared modem-free build tree.

Uses snapshots already serialized by the APRS service. The FFT is performed
only in the UI task, not in the radio/audio task. Fail closed on source drift.
"""
from pathlib import Path
import shutil
import sys

ROOT = Path(__file__).resolve().parents[1]
EXPERIMENTS = ROOT / 'experiments/signal-tools'

def replace(s, old, new):
    if s.count(old) != 1:
        raise RuntimeError('APRS scope anchor missing/ambiguous: ' + old)
    return s.replace(old, new)


def add_scope_shortcuts(tree, files):
    """Append a Tools row without moving any existing internal tool IDs."""
    p = tree / 'core/ui/ui_menus.c'
    s = p.read_text()
    start = s.index('enum { T_SCAN, T_POSITION, T_HOTSPOT,')
    end = s.index('};', start)
    s = s[:start] + replace(s[start:end], 'T_COUNT', 'T_AUDIO_WATERFALL, T_COUNT') + s[end:]
    s = replace(s, 'static bool tool_shown(uint16_t i)\n{',
                'static bool tool_shown(uint16_t i)\n{\n\tif (i == T_AUDIO_WATERFALL)\n\t\treturn CONFIG_APRS_RX;')
    start = s.index('static void tools_item(uint16_t row, ui_item_t *it)\n{')
    end = s.index('static void tools_select(', start)
    item = s[start:end]
    item = replace(item, 'uint16_t i = tools_row(row);',
                   'uint16_t i = tools_row(row);\n'
                   '\tif (i == T_AUDIO_WATERFALL) {\n'
                   '\t\tstr_copy(it->label, sizeof it->label, "Audio waterfall");\n'
                   '\t\titem_num(it, (uint16_t)(row + 1u));\n'
                   '\t\treturn;\n\t}')
    s = s[:start] + item + s[end:]
    start = s.index('static void tools_select(uint16_t row, bool hold)\n{')
    end = s.index('static const ui_scr_def_t tools_screen', start)
    selection = s[start:end]
    # The final overlay may dispatch using a local tool ID or tools_row(row)
    # directly. Hook the function entry, not the internal switch expression.
    selection = replace(selection, 'static void tools_select(uint16_t row, bool hold)\n{',
                        'static void tools_select(uint16_t row, bool hold)\n{\n'
                        '#if CONFIG_APRS_RX\n'
                        '\tif (tools_row(row) == T_AUDIO_WATERFALL) {\n'
                        '\t\tui_push(SCR_APRS_SCOPE, 0);\n'
                        '\t\treturn;\n\t}\n'
                        '#endif')
    files[p] = s[:start] + selection + s[end:]

    p = tree / 'core/ui/ui_find.c'
    s = p.read_text()
    anchor = '{ TRN(APRS_ROW_STATIONS_HEARD, "Stations heard"), "heard", SCR_APRS_HEARD },'
    files[p] = replace(s, anchor, anchor +
                       '\n\t{ TRN(APRS_SCOPE_TITLE, "AFSK scope"), "audio waterfall spectrum fft", SCR_APRS_SCOPE },')


def upgrade(tree):
    files = {}
    def edit(rel, old, new):
        p = tree / rel
        s = files[p] if p in files else p.read_text()
        files[p] = replace(s, old, new)

    edit('core/aprs/aprs.h', '#define APRS_SCOPE_SAMPLES 64u', '#define APRS_SCOPE_SAMPLES 256u')
    edit('core/aprs/aprs_int.h', 'uint8_t scope_count;', 'uint16_t scope_count;')
    edit('core/aprs/aprs_ax25.c', 'aprs_s.scope_count = (uint8_t)(keep + k);',
         'aprs_s.scope_count = (uint16_t)(keep + k);')
    edit('core/aprs/aprs_ax25.c', 'Keep the newest 64 consecutive samples.', 'Keep the newest 256 consecutive samples.')
    p = tree / 'core/ui/ui_aprs.c'
    s = p.read_text()
    s = replace(s, '#define SCOPE_BINS 16u\n#define SCOPE_ROWS 18u',
                '#include "aprs_scope_fft.inc"\n#define SCOPE_BINS SCOPE_FFT_BINS\n#define SCOPE_ROWS 32u')
    s = replace(s, 'scope_water[SCOPE_ROWS][SCOPE_BINS]', 'scope_water[SCOPE_ROWS][SCOPE_FFT_BYTES]')
    a = s.index('static const int8_t scope_sin[64]')
    b = s.index('static void scope_enter(void)', a)
    if 'static uint8_t scope_level(unsigned bin)' not in s[a:b]:
        raise RuntimeError('Unexpected APRS scope DFT implementation')
    s = s[:a] + s[b:]
    s = replace(s, 'for (unsigned i = 0; i < SCOPE_BINS; ++i)\n\t\t\tscope_water[scope_next][i] = scope_level(i);',
                'scope_fft_row(scope_pcm, scope_water[scope_next]);')
    s = replace(s, 'scope_water[src][bin]', 'scope_fft_pixel(scope_water[src], bin)')
    s = replace(s, '"250 Hz - 4 kHz" : "8 ms"', '"62.5 Hz/bin - 4 kHz" : "32 ms"')
    s = replace(s, 'scope_seen = scope_waterfall = false;',
                'scope_seen = false;\n\tscope_waterfall = true;')
    files[p] = s
    add_scope_shortcuts(tree, files)
    # These are included in ui_aprs.c, not independently compiled by the Makefile.
    # Keep the previously tested algorithm exact except for private linkage.
    fft = (EXPERIMENTS / 'audio_fft.c').read_text()
    for decl in ('void af_load(', 'void af_transform(', 'uint32_t af_power('):
        fft = replace(fft, decl, 'static ' + decl)
    files[tree / 'core/ui/signal_audio_fft.inc'] = fft
    scope = (EXPERIMENTS / 'aprs_scope_fft.c').read_text()
    files[tree / 'core/ui/aprs_scope_fft.inc'] = replace(scope, '#include "audio_fft.c"', '#include "signal_audio_fft.inc"')
    for path, source in files.items():
        path.write_text(source)
    print('Modem-free APRS scope: 256 PCM samples, 64 packed bins, 32 history rows')

if __name__ == '__main__':
    upgrade(Path(sys.argv[1]).resolve())
