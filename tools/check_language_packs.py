#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check the staged DM32 language builder against the selected release."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('builder', type=Path, help='flasher checkout after prepare_release.py')
    root = parser.parse_args().builder.resolve()
    sys.path.insert(0, str(root / 'tools/languages'))
    from build import read
    from prepare import prepare
    from radio_locale import NAMES, set_language

    # The builder prepares one source tree for every regular preset and a
    # different one for Phase 2. Generate without pruning unused UI strings.
    for row in read(root / 'data/releases.json')['releases']:
        if row['board'] != 'dm32' or row['variant'] not in ('full', 'p25-phase2'):
            continue
        manifest = read(root / row['manifest'])
        with tempfile.TemporaryDirectory(prefix='dm32-languages-') as directory:
            work = Path(directory)
            tree = prepare(root, work, manifest, jobs=4)
            for language in NAMES:
                print('Checking', row['variant'], language, flush=True)
                set_language(tree, language)
                subprocess.run([sys.executable, 'tools/i18n.py', '--gen', work / 'lang_tables.h'],
                               cwd=tree, check=True)


if __name__ == '__main__':
    main()
