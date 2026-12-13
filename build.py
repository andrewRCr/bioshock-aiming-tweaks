#!/usr/bin/env python3
# SPDX-License-Identifier: MIT

# build.py: build BS1LE_AimingTweaks.asi and BS2LE_AimingTweaks.asi
#
#   build.py <i686-w64-mingw32-clang++> [--game bs1le|bs2le]
#
# the compiler is llvm-mingw's 32-bit UCRT clang++. writes each game's .asi and .ini into games/<game>/build/ with no
# PE timestamp and no exported symbols, so the same compiler gives the same bytes, and prints imports, exports and
# sha256 read back from each written file.

import hashlib
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
GAMES = {
    'bs1le': 'BS1LE_AimingTweaks',
    'bs2le': 'BS2LE_AimingTweaks',
}
FLAGS = [
    '-std=c++20', '-O2', '-fno-exceptions', '-fno-rtti', '-Wall', '-Wextra', '-Wdocumentation', '-Werror',
    '-static', '-shared', '-s', '-Wl,--no-insert-timestamp', '-Wl,--exclude-all-symbols',
]


def sha256(path):
    with open(path, 'rb') as f:
        return hashlib.sha256(f.read()).hexdigest()


def cpp_files(src):
    """every .cpp under src, sorted by file name"""
    found = {}
    for folder, _, files in os.walk(src):
        for f in files:
            if f.endswith('.cpp'):
                if f in found:
                    sys.exit(f'two sources named {f}: {found[f]} and {os.path.join(folder, f)}')
                found[f] = os.path.join(folder, f)
    return [found[f] for f in sorted(found)]


def build_game(cc, slug):
    name = GAMES[slug]
    game = os.path.join(HERE, 'games', slug)
    src = os.path.join(game, 'src')
    out = os.path.join(game, 'build')
    os.makedirs(out, exist_ok=True)
    dll = os.path.join(out, f'{name}.asi')
    sources = cpp_files(src)
    subprocess.run([cc, *FLAGS, '-I', src, '-I', os.path.join(HERE, 'src'), '-o', dll, *sources], check=True)
    ini = os.path.join(out, f'{name}.ini')
    shutil.copyfile(os.path.join(game, f'{name}.ini'), ini)
    objdump = os.path.join(os.path.dirname(cc), 'llvm-objdump')
    if os.path.exists(objdump):
        p = subprocess.run([objdump, '-p', dll], check=True, capture_output=True, text=True).stdout
        dlls = [ln.split(':', 1)[1].strip() for ln in p.splitlines() if 'DLL Name:' in ln]
        exports = [ln.split()[-1] for ln in p.split('Export Table:')[-1].splitlines() if ln.strip().startswith('1 ')]
        print(f'{slug} imports:', ', '.join(dlls))
        print(f'{slug} exports:', ', '.join(exports) or '(none)')
    for f in (dll, ini):
        print(f'{sha256(f)}  {os.path.basename(f)} ({os.path.getsize(f)} bytes)')


def main():
    args = sys.argv[1:]
    if not args:
        sys.exit('usage: build.py <i686-w64-mingw32-clang++> [--game bs1le|bs2le]')
    cc, rest = args[0], args[1:]
    targets = list(GAMES)
    if rest:
        if len(rest) == 2 and rest[0] == '--game' and rest[1] in GAMES:
            targets = [rest[1]]
        else:
            sys.exit('usage: build.py <i686-w64-mingw32-clang++> [--game bs1le|bs2le]')
    for slug in targets:
        build_game(cc, slug)


if __name__ == '__main__':
    main()
