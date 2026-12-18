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
    'ft_tones': 'FT_SELFTEST', 'ft_bits': 'FT_BITS_SELFTEST', 'ft_frame': 'FF_SELFTEST', 'ft_energy_scale': 'FT_SCALE_SELFTEST',
}

# These TUs are tested independently: the session includes several decoders,
# and the smoke runtime intentionally defines libc/compiler helper names.
EXTRA_TESTS = {'signal_session': 'ST_SELFTEST', 'ck803s_smoke_runtime': 'CK_SMOKE_SELFTEST',
               'aprs_scope_fft': 'AF_SCOPE_SELFTEST', 'rf_scan_capture': 'RF_CAPTURE_SELFTEST', 'sstv_stream': 'SS36_SELFTEST', 'sstv_martin': 'MARTIN_SELFTEST', 'sstv_preview': 'SP_SELFTEST', 'sstv_mailbox': 'SM_MAIL_SELFTEST', 'pocsag_message': 'PM_SELFTEST', 'pocsag_auto': 'PA_SELFTEST'}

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
    parser.add_argument('--smoke-link', action='store_true',
                        help='also link with the experimental minimal CK803S runtime (not firmware)')
    args = parser.parse_args()
    prefix = args.cross.removesuffix('gcc')
    with tempfile.TemporaryDirectory(prefix='dm32-check-') as tmp:
        d = Path(tmp)
        for module, macro in {**TESTS, **EXTRA_TESTS}.items():
            exe = d / module
            extra = ['-fno-builtin'] if module == 'ck803s_smoke_runtime' else []
            run(args.cc, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover=all', *extra, '-D'+macro, ROOT/(module+'.c'), '-lm', '-o', exe)
            run(exe)
        source = d/'combined.c'
        source.write_text(unity()+'\n')
        obj = d/'combined.o'
        flags = ['-std=c11', '-mcpu=ck803s', '-msoft-float', '-Os', '-ffreestanding', '-ffunction-sections', '-fdata-sections', '-Wall', '-Wextra', '-Werror']
        run(args.cross, *flags, '-c', source, '-o', obj)
        run(prefix+'size', obj)
        run(prefix+'nm', '-u', obj)
        session = d/'session.o'
        run(args.cross, *flags, '-c', ROOT/'signal_session.c', '-o', session)
        run(prefix+'size', session)
        if args.smoke_link:
            runtime = d/'runtime.o'
            elf = d/'link-smoke.elf'
            run(args.cross, *flags, '-fno-builtin', '-c', ROOT/'ck803s_smoke_runtime.c', '-o', runtime)
            # No startup or radio memory map: link validation only, never flash.
            run(prefix+'ld', '--no-undefined', '-e', 'ft_crc77', '-Ttext', '0x10000', '-o', elf, obj, runtime)
            undefined = subprocess.check_output([prefix+'nm', '-u', str(elf)], text=True).strip()
            if undefined:
                raise SystemExit('Unresolved smoke-link symbols: '+undefined)
            run(prefix+'size', elf)
            print('Standalone CK803S smoke link: no undefined symbols')

if __name__ == '__main__':
    main()
