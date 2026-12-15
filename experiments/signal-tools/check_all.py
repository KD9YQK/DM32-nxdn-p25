#!/usr/bin/env python3
"""Build independent host tests and a deduplicated C-SKY prototype object.

The generated unity source is a temporary integration check, not a firmware
patch. No test asserts are disabled. Requires host cc and C-SKY gcc/size/nm.
"""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent
TESTS = {
    'waterfall_core': 'WF_SELFTEST', 'waterfall_sweep': 'WF_SWEEP_SELFTEST',
    'waterfall_render': 'WF_RENDER_SELFTEST', 'waterfall_spectrum': 'WF_SPECTRUM_SELFTEST',
    'audio_fft': 'AF_SELFTEST', 'audio_waterfall': 'AW_SELFTEST',
    'dtmf_rx': 'DTMF_SELFTEST', 'rtty_rx': 'RT_SELFTEST', 'psk31_rx': 'PSK_SELFTEST',
    'sstv_vis': 'VIS_SELFTEST', 'sstv_freq': 'SF_SELFTEST', 'sstv_robot36': 'R36_SELFTEST',
    'pocsag_bch': 'PS_SELFTEST', 'pocsag_frame': 'PS_FRAME_SELFTEST', 'pocsag_pcm': 'PC_SELFTEST',
    'ft_tones': 'FT_SELFTEST', 'ft_bits': 'FT_BITS_SELFTEST',
}

def run(*args):
    subprocess.run([str(a) for a in args], check=True)

def unity():
    seen = set()
    def expand(name):
        if name in seen:
            return ''
        seen.add(name)
        src = (ROOT / name).read_text()
        return '\n'.join(expand(m.group(1)) if (m := re.fullmatch(r'#include "([a-z0-9_]+\.c)"', line)) else line
                         for line in src.splitlines())
    return '\n'.join(expand(name+'.c') for name in TESTS)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cc', default='cc')
    parser.add_argument('--cross', default='csky-elf-gcc')
    args = parser.parse_args()
    prefix = args.cross.removesuffix('gcc')
    with tempfile.TemporaryDirectory(prefix='dm32-check-') as tmp:
        d = Path(tmp)
        for module, macro in TESTS.items():
            exe = d / module
            run(args.cc, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover=all', '-D'+macro, ROOT/(module+'.c'), '-lm', '-o', exe)
            run(exe)
        source = d/'combined.c'
        source.write_text(unity()+'\n')
        obj = d/'combined.o'
        run(args.cross, '-std=c11', '-mcpu=ck803s', '-msoft-float', '-Os', '-ffreestanding', '-ffunction-sections', '-fdata-sections', '-Wall', '-Wextra', '-Werror', '-c', source, '-o', obj)
        run(prefix+'size', obj)
        run(prefix+'nm', '-u', obj)

if __name__ == '__main__':
    main()
