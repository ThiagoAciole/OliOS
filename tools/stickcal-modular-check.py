#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The stick calibration's shared files name no handheld and no stick reader
(src/stickcal.h, "What reads the sticks is the handheld's own"): each reader
is a file of its own, src/device/<name>_sticks.c, that a handheld's build
names (src/device/build.h, `sticks`; ZYDEV_STICKS in config/device/<id>.mk),
so a handheld with sticks of another kind adds its file and nothing here.

In the shared files' code (their comments left out, their strings kept):
  - no handheld's id (config/handhelds) or name, and no reader's
    (ZYDEV_STICKS, the src/device/*_sticks.c files);
  - no device path or kernel word (/sys/, /dev/, /tmp/, sysfs, of_node,
    joypad) and no build switch for one device (ZYPEROS_DEVICE_ID,
    ZYPEROS_PROFILE);
  - src/stickcal.c reaches the handheld through plat_stick_gains alone.
And each reader file a build names is there; each one there is named.

    python3 tools/stickcal-modular-check.py    (make check-stickcal)
"""
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SHARED = ['src/stickcal.c', 'src/stickcal.h', 'src/stickcal_screen.c', 'src/stickcal_screen.h',
          'src/tour_screen.c']
WORDS = ['smart pro', 'pixel 2', 'trimui', 'gkd', 'anbernic', 'sysfs', 'of_node', 'joypad',
         'ZYPEROS_DEVICE_ID', 'ZYPEROS_PROFILE']
PATHS = ['/sys/', '/dev/', '/tmp/', '/run/']

fails = []


def read(path):
    with open(os.path.join(ROOT, path), encoding='utf-8', errors='replace') as f:
        return f.read()


def code(text):
    """The text with its comments blanked, line numbers kept"""
    text = re.sub(r'/\*.*?\*/', lambda m: re.sub(r'[^\n]', ' ', m.group(0)), text, flags=re.S)
    return re.sub(r'//[^\n]*', '', text)


def main():
    ids = [w for w in re.sub(r'#[^\n]*', '', read('config/handhelds')).split()]
    sticks = {}
    for mk in sorted(glob.glob(os.path.join(ROOT, 'config/device/*.mk'))):
        m = re.search(r'^ZYDEV_STICKS = (\S+)', read(os.path.relpath(mk, ROOT)), re.M)
        if m:
            sticks.setdefault(m.group(1), []).append(os.path.basename(mk)[:-3])
    files = {os.path.basename(f)[:-len('_sticks.c')] for f in glob.glob(os.path.join(ROOT, 'src/device/*_sticks.c'))}
    names = sorted(set(ids) | set(sticks) | files)

    for name, devs in sorted(sticks.items()):
        if name not in files:
            fails.append(f'config/device/{devs[0]}.mk names the sticks file src/device/{name}_sticks.c, '
                         'which is not there')
    for name in sorted(files - set(sticks)):
        fails.append(f'src/device/{name}_sticks.c is no handheld\'s sticks file (no ZYDEV_STICKS names it)')

    for path in SHARED:
        lines = code(read(path)).split('\n')
        for n, line in enumerate(lines, 1):
            for w in names + WORDS:
                if re.search(r'(?<![A-Za-z0-9_])' + re.escape(w) + r'(?![A-Za-z0-9_])', line, re.I):
                    fails.append(f'{path}:{n} names "{w}": {line.strip()}')
            for p in PATHS:
                if p in line:
                    fails.append(f'{path}:{n} names the path "{p}": {line.strip()}')
    core = code(read('src/stickcal.c'))
    for hook in sorted(set(re.findall(r'\b((?:plat|device)_[a-z0-9_]+)\s*\(', core)) - {'plat_stick_gains'}):
        fails.append(f'src/stickcal.c calls {hook}: the handheld is reached through plat_stick_gains alone')
    if 'plat_stick_gains' not in core:
        fails.append('src/stickcal.c never asks plat_stick_gains for the handheld\'s reader')

    for f in fails:
        print('  FAIL ' + f)
    if fails:
        print(f'stickcal-modular: {len(fails)} failed')
        return 1
    print(f'stickcal-modular: {len(SHARED)} shared files name none of {len(names)} handhelds and readers '
          f'({", ".join(names)}); {len(sticks)} sticks files, each named by its build')
    return 0


if __name__ == '__main__':
    sys.exit(main())
