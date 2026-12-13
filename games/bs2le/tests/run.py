#!/usr/bin/env python3
# SPDX-License-Identifier: MIT

# run.py: build BS2LE_AimingTweaks.asi and its tests, and run every test
#
#   run.py <i686-w64-mingw32-clang++> [--wine <wine>] [--exe <Bioshock2HD.exe> ...]

import hashlib
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
GAME = os.path.dirname(HERE)
SRC = os.path.join(GAME, 'src')
PROJECT = os.path.dirname(os.path.dirname(GAME))
OUT = os.path.join(GAME, 'build')
FLAGS = ['-std=c++20', '-O2', '-fno-exceptions', '-fno-rtti', '-Wall', '-Wextra', '-Wdocumentation', '-Werror',
         '-static', '-I', SRC, '-I', os.path.join(PROJECT, 'src')]
MOD = [os.path.join(SRC, 'core', 'install.cpp'), os.path.join(SRC, 'features', 'zoom_hold.cpp')]


def test_programs():
    """each test program's source: tests/core/, tests/features/ and tests/ itself, sorted, the load test aside"""
    found = []
    for folder in ('core', 'features', ''):
        d = os.path.join(HERE, folder)
        if os.path.isdir(d):
            found += [os.path.join(d, f) for f in sorted(os.listdir(d))
                      if f.endswith('_test.cpp') and f != 'load_test.cpp']
    return found


def name_of(test):
    """a test program's name, as run.py prints it: its path in tests/, without .cpp"""
    return os.path.relpath(test, HERE)[:-4].replace(os.sep, '/')


def build(cxx, out, sources, extra=()):
    subprocess.run([cxx, *FLAGS, *extra, '-o', out, *sources], check=True)


def take(args, flag, default=None):
    if flag in args:
        i = args.index(flag)
        value = args[i + 1]
        del args[i:i + 2]
        return value
    return default


def main():
    args = sys.argv[1:]
    if not args:
        sys.exit('usage: run.py <i686-w64-mingw32-clang++> [--wine <wine>] [--exe <Bioshock2HD.exe> ...]')
    cxx, args = args[0], args[1:]
    wine = take(args, '--wine', 'wine')
    exes = []
    while '--exe' in args:
        exes.append(take(args, '--exe'))
    os.makedirs(OUT, exist_ok=True)
    asi = os.path.join(OUT, 'BS2LE_AimingTweaks.asi')
    build(cxx, asi, sorted([os.path.join(SRC, 'main.cpp'), *MOD], key=os.path.basename),
          ['-shared', '-s', '-Wl,--no-insert-timestamp', '-Wl,--exclude-all-symbols'])
    with open(asi, 'rb') as f:
        data = f.read()
    print(f'BS2LE_AimingTweaks.asi: {len(data)} bytes, sha256 {hashlib.sha256(data).hexdigest()}', flush=True)
    tests = test_programs()
    for test in tests:
        build(cxx, os.path.join(OUT, os.path.basename(test)[:-4] + '.exe'), [test, *MOD])
    build(cxx, os.path.join(OUT, 'load_test.exe'), [os.path.join(HERE, 'load_test.cpp')])
    shutil.copy(os.path.join(OUT, 'load_test.exe'), os.path.join(OUT, 'Bioshock2HD-load-test.exe'))
    load_dir = os.path.join(OUT, 'load')
    shutil.rmtree(load_dir, ignore_errors=True)
    os.makedirs(load_dir)
    shutil.copy(asi, load_dir)
    env = dict(os.environ, WINEDEBUG=os.environ.get('WINEDEBUG', '-all'))

    def run(name, cmd):
        print(f'== {name}', flush=True)
        return subprocess.run(cmd if os.name == 'nt' else [wine, *cmd], env=env).returncode

    failed = 0
    for test in tests:
        program = os.path.join(OUT, os.path.basename(test)[:-4] + '.exe')
        if os.path.basename(test) == 'install_test.cpp':
            if exes:
                for exe in exes:
                    failed += run(f'{name_of(test)}, {exe}', [program, '--exe', exe]) != 0
            else:
                failed += run(name_of(test), [program]) != 0
        else:
            failed += run(name_of(test), [program]) != 0
    failed += run('load_test, as Bioshock2HD-load-test.exe',
                  [os.path.join(OUT, 'Bioshock2HD-load-test.exe'), '--dir', load_dir]) != 0
    failed += run('load_test', [os.path.join(OUT, 'load_test.exe'), '--dir', load_dir]) != 0
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
