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
    files[p] = s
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
