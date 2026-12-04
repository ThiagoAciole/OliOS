#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The platform layer's contract (src/platform.h, "Who defines each
function"; docs/porting.md): every plat_ and device_ declaration in the
seam's headers carries a mark, and each device's platform file keeps it.

  required       each platform file defines it;
  optional: X    src/platform_default.c defines it once, weak, answering X;
                 a platform file may define its own;
  shared: F      src/F defines it, and no platform file does.

The platform files are each device's backend (ZYDEV_BACKEND in
config/device/<id>.mk, as the cross build reads it): src/device/<backend>.c
with the .c files it includes (the R36S's includes the Pixel 2's) and its
<backend>_hw.c. A platform file defining a plat_ or device_ function that no
header marks fails too, so a new hook comes with its mark. A device's sticks
file (ZYDEV_STICKS: src/device/<sticks>_sticks.c, what reads its sticks for
the stick calibration) is held the same, and defines plat_stick_gains.

Then a link: a platform file with only the required hooks (each one a stub
written from its declaration), linked with platform_default.c and a file
that takes every required and optional hook's address, leaves none of them
undefined. That is what a new handheld's first platform file links with.

    python3 tools/platform-hooks-check.py    (make check-platform-hooks)
"""
import glob
import os
import re
import shlex
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEADERS = ['src/platform.h', 'src/device.h', 'src/usbpeer.h', 'src/usbport.h', 'src/hwreport.h', 'src/stickcal.h']
DEFAULTS = 'src/platform_default.c'
HOOK = r'(?:plat|device)_[a-z0-9_]+'
MARK = re.compile(r'^/\*\s*(required|optional: [^*]+?|shared: [A-Za-z0-9_./]+)\s*\*/$')

fails = []


def fail(msg):
    fails.append(msg)
    print('  FAIL ' + msg)


def read(path):
    with open(os.path.join(ROOT, path), encoding='utf-8', errors='replace') as f:
        return f.read()


def declarations(path):
    """(name, mark, declaration text, line) for each plat_/device_ function
    declared at the start of a line, up to its ';'"""
    lines = read(path).split('\n')
    out = []
    i = 0
    while i < len(lines):
        m = re.match(r'^[A-Za-z_][A-Za-z0-9_ *]*?\b(' + HOOK + r')\s*\(', lines[i])
        if not m or lines[i].startswith(('#', 'typedef', 'static')):
            i += 1
            continue
        j = i
        while j < len(lines) and ';' not in lines[j]:
            j += 1
        text = '\n'.join(lines[i:j]) + '\n' + lines[j][:lines[j].index(';')]
        rest = lines[j][lines[j].index(';') + 1:].strip()
        mk = MARK.match(rest)
        out.append((m.group(1), mk.group(1) if mk else None, text.strip(), i + 1))
        i = j + 1
    return out


def strip_comments(text):
    return re.sub(r'/\*.*?\*/', lambda m: re.sub(r'[^\n]', ' ', m.group(0)), text, flags=re.S)


def definitions(path, seen=None):
    """The plat_/device_ functions a C file defines, not static, with the .c
    files it includes from its own folder"""
    seen = seen if seen is not None else set()
    if path in seen:
        return {}
    seen.add(path)
    text = strip_comments(read(path))
    found = {}
    for m in re.finditer(r'^([A-Za-z_][^;{}()\n]*?)\b(' + HOOK + r')\s*\([^;{]*?\)\s*\{', text, re.M):
        if re.match(r'(static|typedef)\b', m.group(1)) or m.group(1).startswith('#'):
            continue
        found.setdefault(m.group(2), []).append(path)
    for inc in re.findall(r'^#\s*include\s+"([^"]+\.c)"', text, re.M):
        sub = os.path.normpath(os.path.join(os.path.dirname(path), inc))
        if os.path.exists(os.path.join(ROOT, sub)):
            for k, v in definitions(sub, seen).items():
                found.setdefault(k, []).extend(v)
    return found


def backends():
    out = set()
    for mk in sorted(glob.glob(os.path.join(ROOT, 'config/device/*.mk'))):
        m = re.search(r'^ZYDEV_BACKEND = (\S+)', read(os.path.relpath(mk, ROOT)), re.M)
        if m:
            out.add(m.group(1))
    m = re.search(r'^DEVICE \?= (\S+)', read('mk/native.mk'), re.M)
    if m:
        out.add(m.group(1))
    return sorted(out)


def sticks_files():
    out = set()
    for mk in sorted(glob.glob(os.path.join(ROOT, 'config/device/*.mk'))):
        m = re.search(r'^ZYDEV_STICKS = (\S+)', read(os.path.relpath(mk, ROOT)), re.M)
        if m:
            out.add('src/device/%s_sticks.c' % m.group(1))
    return sorted(out)


def main():
    hooks = {}
    for h in HEADERS:
        for name, mark, text, line in declarations(h):
            if not mark:
                fail(f'{h}:{line} {name} has no mark (required, optional: <default> or shared: <file>)')
                continue
            if name in hooks and hooks[name][0] != mark:
                fail(f'{h}:{line} {name} is marked "{mark}" here and "{hooks[name][0]}" in {hooks[name][2]}')
            hooks.setdefault(name, (mark, text, h))
    required = sorted(n for n, (m, _, _) in hooks.items() if m == 'required')
    optional = sorted(n for n, (m, _, _) in hooks.items() if m.startswith('optional'))
    shared = {n: m.split(': ', 1)[1] for n, (m, _, _) in hooks.items() if m.startswith('shared')}

    # the defaults: one weak definition for each optional hook, and nothing else
    dtext = strip_comments(read(DEFAULTS))
    weak = re.findall(r'^PLAT_DEFAULT\b[^;{(]*?\b(' + HOOK + r')\s*\(', dtext, re.M)
    for n in optional:
        if weak.count(n) != 1:
            fail(f'{DEFAULTS} has {weak.count(n)} PLAT_DEFAULT definitions of optional {n}, not one')
    for n in set(definitions(DEFAULTS)) | set(weak):
        if n not in optional:
            fail(f'{DEFAULTS} defines {n}, which is not marked optional')

    # the shared ones: where the mark says, and in no platform file
    for n, f in sorted(shared.items()):
        if n not in definitions('src/' + f):
            fail(f'{n} is marked "shared: {f}", and src/{f} does not define it')

    bks = backends()
    for b in bks:
        files = ['src/device/%s.c' % b] + (['src/device/%s_hw.c' % b] if os.path.exists(os.path.join(ROOT, 'src/device/%s_hw.c' % b)) else [])
        got = {}
        for f in files:
            for k, v in definitions(f).items():
                got.setdefault(k, []).extend(v)
        for n in required:
            if n not in got:
                fail(f'platform file {b} ({", ".join(files)}) does not define required {n}')
        for n, where in sorted(got.items()):
            if n in shared:
                fail(f'{where[0]} defines {n}, which src/{shared[n]} defines for every device (shared)')
            elif n not in hooks:
                fail(f'{where[0]} defines {n}, which no header in {", ".join(HEADERS)} declares with a mark')

    sticks = sticks_files()
    for f in sticks:
        if not os.path.exists(os.path.join(ROOT, f)):
            fail(f'{f}, a device\'s sticks file (ZYDEV_STICKS), is not there')
            continue
        got = definitions(f)
        if 'plat_stick_gains' not in got:
            fail(f'{f}, a device\'s sticks file (ZYDEV_STICKS), does not define plat_stick_gains')
        for n, where in sorted(got.items()):
            if n in shared:
                fail(f'{where[0]} defines {n}, which src/{shared[n]} defines for every device (shared)')
            elif n not in hooks:
                fail(f'{where[0]} defines {n}, which no header in {", ".join(HEADERS)} declares with a mark')

    link(required, optional, hooks)

    if fails:
        print(f'platform-hooks: {len(fails)} failed')
        return 1
    print(f'ok: {len(hooks)} hooks marked ({len(required)} required, {len(optional)} optional with a '
          f'default, {len(shared)} shared); {len(bks)} platform files ({", ".join(bks)}) define every '
          f'required one; {len(sticks)} sticks files answer plat_stick_gains; the required ones and the '
          f'defaults link whole')
    return 0


def link(required, optional, hooks):
    """A platform file with the required hooks alone, linked with the
    defaults: nothing of the seam left undefined"""
    cc = shlex.split(os.environ.get('CC') or 'cc')
    try:
        sdl = shlex.split(subprocess.run(['pkg-config', '--cflags', 'sdl2'], capture_output=True,
                                         text=True, check=True).stdout)
    except (OSError, subprocess.CalledProcessError):
        fail('no SDL2 headers (pkg-config --cflags sdl2) for the link of the required hooks and the defaults')
        return
    inc = '#include "device.h"\n#include "hwreport.h"\n#include "stickcal.h"\n#include "usbpeer.h"\n#include "usbport.h"\n'
    with tempfile.TemporaryDirectory() as d:
        stubs = inc + ''.join('%s { __builtin_trap(); }\n' % hooks[n][1] for n in required)
        refs = inc + 'void *const hook_refs[] = {\n' + ''.join('\t(void *)%s,\n' % n for n in required + optional) + '};\n'
        for name, body in (('stubs.c', stubs), ('refs.c', refs)):
            with open(os.path.join(d, name), 'w') as f:
                f.write(body)
        flags = ['-std=gnu11', '-D_GNU_SOURCE', '-Werror=implicit-function-declaration', '-Werror=return-type',
                 '-I' + os.path.join(ROOT, 'src')] + sdl
        objs = []
        for src in (os.path.join(d, 'stubs.c'), os.path.join(d, 'refs.c'), os.path.join(ROOT, DEFAULTS)):
            obj = os.path.join(d, os.path.basename(src) + '.o')
            r = subprocess.run(cc + flags + ['-c', src, '-o', obj], capture_output=True, text=True)
            if r.returncode:
                fail(f'{os.path.basename(src)} does not compile:\n{r.stderr}')
                return
            objs.append(obj)
        whole = os.path.join(d, 'whole.o')
        r = subprocess.run(['ld', '-r', '-o', whole] + objs, capture_output=True, text=True)
        if r.returncode:
            fail(f'the required stubs and the defaults do not link (ld -r):\n{r.stderr}')
            return
        nm = subprocess.run(['nm', '-u', whole], capture_output=True, text=True, check=True).stdout
        left = sorted({s.lstrip('_') for s in re.findall(r'\b_?(' + HOOK + r')\b', nm)})
        for n in left:
            fail(f'{n} is left undefined by a platform file with the required hooks alone and the defaults')


if __name__ == '__main__':
    sys.exit(main())
