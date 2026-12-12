#!/usr/bin/env python3
# SPDX-License-Identifier: MIT

# release.py: build the BS1LE_ZoomHold and BS2LE_ZoomHold release zips
#
#   release.py <i686-w64-mingw32-clang++> <out dir> --loader <loader zip> [--wine <wine>]
#              [--bs1le-exe <exe> ...] [--bs2le-exe <exe> ...]
#   release.py <i686-w64-mingw32-clang++> <out dir> --loader <loader zip> --no-tests
#
# runs every test (tests/run.py) or, with --no-tests, builds both DLLs (build.py), as CI's Linux release job does while
# its Windows job runs the tests. checks before writing anything: that each DLL matches its tested sha256 (llvm-mingw
# 20261117 UCRT builds the same source to the same bytes), that the loader zip and its dinput8.dll match the pinned
# Ultimate ASI Loader v10.1.2 Win32 release, that THIRD-PARTY.md's notices match the toolchain's copies and the loader's
# license word for word, and that each game's README names this version under Tested with. writes
# <out>/BS1LE_ZoomHold_<version>.zip and <out>/BS2LE_ZoomHold_<version>.zip, mirroring each game's folder from its root
# (Build/Final/...) with EXTRACT_TO_GAME_FOLDER.txt at the zip's root, and reads each zip back. standard library only.

import hashlib
import os
import re
import subprocess
import sys
import textwrap
import time
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))

GAMES = {
    'bs1le': {
        'name': 'BS1LE_ZoomHold',
        'tested_dll': 'fd03c3d69277c78ecd19525a56fe149720a7f9d5b66b4bebb06316a998766e29',  # 1.0.0
        'extract_note': (
            b"Extract everything here into BioShock Remastered's folder (the folder containing\r\n"
            b"Build\\Final\\BioshockHD.exe). If Build\\Final\\ already has an ASI loader, you can\r\n"
            b"skip dinput8.dll.\r\n"
        ),
    },
    'bs2le': {
        'name': 'BS2LE_ZoomHold',
        'tested_dll': 'e3894f9cd796953382cdee33345dc549fef38bc64f052f8c919308fc03a3ce6a',  # 1.0.0
        'extract_note': (
            b"Extract everything here into BioShock 2 Remastered's folder (the folder containing\r\n"
            b"Build\\Final\\Bioshock2HD.exe). If Build\\Final\\ already has an ASI loader, you can\r\n"
            b"skip dinput8.dll.\r\n"
        ),
    },
}

# Ultimate ASI Loader v10.1.2 (32-bit, NoPDB), bundled as Build/Final/dinput8.dll
LOADER_URL = ('https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases/download/v10.1.2/'
              'Ultimate-ASI-Loader-NoPDB.zip')
LOADER_ZIP = 'bdb9563b806f213c4d350a1445808f17c8e5aacfa84fa35603add5404571d425'
LOADER_DLL = '9b6aa2a6f651b1ebd73996ecfb0d05f707cafca4cc92902035779b53999bd03a'
LOADER_LICENSE = 'ceca73c504e39084b0b80d2a437aea9988313d1915418d3c629c3e4a8313f5a1'

RUNTIME_NOTICE = os.path.join('i686-w64-mingw32', 'share', 'mingw32', 'COPYING.MinGW-w64-runtime.txt')
LEGACY_LLVM = '==============================================================================\nLegacy LLVM License'
WIDTH = 100


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def read(*parts, mode='r'):
    with open(os.path.join(*parts), mode, **({} if 'b' in mode else {'encoding': 'utf-8', 'newline': ''})) as f:
        return f.read()


def game_version(slug):
    m = re.search(r'^constexpr const char \*kVersion = "([0-9.]+)";$',
                  read(HERE, 'games', slug, 'src', 'main.cpp'), re.M)
    if not m:
        sys.exit(f'games/{slug}/src/main.cpp holds no kVersion')
    return m.group(1)


def notices_problem(toolchain):
    """what is wrong with THIRD-PARTY.md's notices against the toolchain's copies, or None"""
    blocks = re.findall(r'```text\n(.*?)```', read(HERE, 'THIRD-PARTY.md'), re.S)
    try:
        runtime = read(toolchain, RUNTIME_NOTICE)
        llvm = read(toolchain, 'LICENSE.TXT')
    except OSError as e:
        return f'the toolchain has no {e.filename}'
    if len(blocks) != 3:
        return f'THIRD-PARTY.md has {len(blocks)} notices, not 3'
    if blocks[0] != runtime:
        return f"the MinGW-w64 runtime notice differs from the toolchain's {RUNTIME_NOTICE}"
    if not blocks[1].startswith(LEGACY_LLVM) or blocks[1] not in llvm:
        return "the LLVM notice is not the legacy section of the toolchain's LICENSE.TXT"
    if sha256(blocks[2].encode()) != LOADER_LICENSE:
        return "the third notice is not Ultimate ASI Loader's license as pinned"
    return None


def loader(path):
    """the loader's dinput8.dll from its release zip, and what is wrong with either, or None"""
    try:
        data = read(path, mode='rb')
    except OSError as e:
        return None, f'no loader zip: {e}'
    if sha256(data) != LOADER_ZIP:
        return None, f'the loader zip is {sha256(data)[:16]}..., not the one pinned ({LOADER_ZIP[:16]}...)'
    with zipfile.ZipFile(path) as z:
        if z.namelist() != ['dinput8.dll']:
            return None, f'the loader zip holds {z.namelist()}, not dinput8.dll alone'
        dll = z.read('dinput8.dll')
    if sha256(dll) != LOADER_DLL:
        return None, f"the loader's dinput8.dll is {sha256(dll)[:16]}..., not the one pinned ({LOADER_DLL[:16]}...)"
    return dll, None


def inline(text):
    """markdown inline marks as plain text"""
    text = re.sub(r'\[([^]]+)\]\(([^)]+)\)', r'\1 (\2)', text)
    return text.replace('**', '').replace('`', '')


def readme_txt(md):
    """the README as plain text with CRLF lines: headings underlined, the settings table as a list, no build section"""
    md = md.split('\n## Build\n')[0].strip('\n')
    out = []
    for block in md.split('\n\n'):
        lines = block.split('\n')
        if lines[0].startswith('#'):
            title = inline(lines[0].lstrip('#').strip())
            out += [title, ('=' if lines[0].startswith('# ') else '-') * len(title)]
        elif lines[0].startswith('|'):
            for line in lines[2:]:
                name, default, values, what = (inline(c.strip()) for c in line.strip('|').split('|'))
                head = f'- {name} (default {default}; values: {values})'
                out += textwrap.wrap(f'{head}: {what}', WIDTH, subsequent_indent='  ', break_on_hyphens=False)
        else:
            items = []
            for line in lines:
                if line.startswith('- ') or not items:
                    items.append(line.strip())
                else:
                    items[-1] += ' ' + line.strip()
            for item in items:
                indent = '  ' if item.startswith('- ') else ''
                out += textwrap.wrap(inline(item), WIDTH, subsequent_indent=indent, break_on_hyphens=False)
        out.append('')
    return '\r\n'.join(out).encode('utf-8')


def write_zip(path, members):
    when = time.localtime()[:6]
    with zipfile.ZipFile(path + '.part', 'w', zipfile.ZIP_DEFLATED) as z:
        for name, data in members.items():
            info = zipfile.ZipInfo(name, when)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            z.writestr(info, data)
    with zipfile.ZipFile(path + '.part') as z:
        if z.testzip() is not None or sorted(z.namelist()) != sorted(members):
            sys.exit(f'{path}: the zip read back wrong; nothing written')
        for name, data in members.items():
            if z.read(name) != data:
                sys.exit(f'{path}: {name} read back wrong; nothing written')
    os.replace(path + '.part', path)
    print(f'{path}: sha256 {sha256(read(path, mode="rb"))}')
    for name, data in members.items():
        print(f'  {name}  {len(data)} bytes  {sha256(data)[:16]}...')


def main():
    args = sys.argv[1:]
    if len(args) < 4 or '--loader' not in args[2:-1]:
        sys.exit('usage: release.py <i686-w64-mingw32-clang++> <out dir> --loader <loader zip> '
                 '[--wine <wine>] [--bs1le-exe <exe> ...] [--bs2le-exe <exe> ...] | --no-tests')
    cxx, out, rest = args[0], args[1], args[2:]
    at = rest.index('--loader')
    loader_zip = rest[at + 1]
    del rest[at:at + 2]
    toolchain = os.path.dirname(os.path.dirname(os.path.abspath(cxx)))

    versions = {slug: game_version(slug) for slug in GAMES}
    if len(set(versions.values())) != 1:
        sys.exit(f'game versions differ: {versions}')
    ver = next(iter(versions.values()))

    if rest == ['--no-tests']:
        if subprocess.run([sys.executable, '-I', os.path.join(HERE, 'build.py'), cxx]).returncode:
            sys.exit('the build failed; nothing written')
    elif '--no-tests' in rest:
        sys.exit('--no-tests takes no other options')
    elif subprocess.run([sys.executable, '-I', os.path.join(HERE, 'tests', 'run.py'), cxx, *rest]).returncode:
        sys.exit('the tests failed; nothing written')

    problems = []
    loader_dll, problem = loader(loader_zip)
    if problem:
        problems.append(problem)
    problem = notices_problem(toolchain)
    if problem:
        problems.append(problem)

    built = {}
    for slug, info in GAMES.items():
        name = info['name']
        game_dir = os.path.join(HERE, 'games', slug)
        dll = read(game_dir, 'build', f'{name}.asi', mode='rb')
        ini = read(game_dir, f'{name}.ini', mode='rb')
        md = read(game_dir, 'README.md')
        if sha256(dll) != info['tested_dll']:
            problems.append(
                f'{name}.asi is {sha256(dll)[:16]}..., not the build tested in game ({info["tested_dll"][:16]}...)')
        if not re.search(rf'^## Tested with\n\nVersion {re.escape(ver)},', md, re.M):
            problems.append(f"games/{slug}/README.md's Tested with section doesn't name version {ver}")
        built[slug] = (dll, ini, md)

    if problems:
        sys.exit('nothing written:\n  ' + '\n  '.join(problems))

    license_bytes = read(HERE, 'LICENSE', mode='rb')
    third_party_bytes = read(HERE, 'THIRD-PARTY.md', mode='rb')
    os.makedirs(out, exist_ok=True)
    for slug, info in GAMES.items():
        name = info['name']
        dll, ini, md = built[slug]
        members = {
            'EXTRACT_TO_GAME_FOLDER.txt': info['extract_note'],
            'Build/Final/dinput8.dll': loader_dll,
            f'Build/Final/{name}.asi': dll,
            f'Build/Final/{name}.ini': ini,
            f'Build/Final/{name}_README.txt': readme_txt(md),
            f'Build/Final/{name}_LICENSE.txt': license_bytes,
            f'Build/Final/{name}_THIRD-PARTY.md': third_party_bytes,
        }
        write_zip(os.path.join(out, f'{name}_{ver}.zip'), members)


if __name__ == '__main__':
    main()
