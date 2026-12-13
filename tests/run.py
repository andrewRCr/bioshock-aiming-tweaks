#!/usr/bin/env python3
# SPDX-License-Identifier: MIT

# run.py: build and run every test for both BS1LE_AimingTweaks and BS2LE_AimingTweaks
#
#   tests/run.py <i686-w64-mingw32-clang++> [--wine <wine>] [--bs1le-exe <exe> ...] [--bs2le-exe <exe> ...]

import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(HERE)


def take(args, flag):
    values = []
    while flag in args:
        i = args.index(flag)
        if i + 1 >= len(args):
            sys.exit(f'{flag} needs an argument')
        values.append(args[i + 1])
        del args[i:i + 2]
    return values


def main():
    args = sys.argv[1:]
    if not args:
        sys.exit('usage: tests/run.py <i686-w64-mingw32-clang++> [--wine <wine>] '
                 '[--bs1le-exe <exe> ...] [--bs2le-exe <exe> ...]')
    cxx, rest = args[0], args[1:]
    wines = take(rest, '--wine')
    if len(wines) > 1:
        sys.exit('--wine may be given once')
    bs1_exes = take(rest, '--bs1le-exe')
    bs2_exes = take(rest, '--bs2le-exe')
    if rest:
        sys.exit(f'unexpected arguments: {" ".join(rest)}')

    common = ['--wine', wines[0]] if wines else []
    runs = [
        ('bs1le', bs1_exes),
        ('bs2le', bs2_exes),
    ]
    failed = 0
    for slug, exes in runs:
        print(f'=== {slug} ===', flush=True)
        cmd = [sys.executable, '-I', os.path.join(PROJECT, 'games', slug, 'tests', 'run.py'), cxx, *common]
        for exe in exes:
            cmd += ['--exe', exe]
        if subprocess.run(cmd).returncode != 0:
            failed += 1
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
