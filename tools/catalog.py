#!/usr/bin/env python3
"""Rebased images and function catalogs, with pcrecomp's rebase.py and disasm32 (no IDA).

    py -3 tools/catalog.py            # -> work/rebased/, work/<module>.functions.json

The three DLLs were linked at the same base (0x10000000), so each is
relocated to one of its own first; the exe has no relocations and stays at
0x00400000. The entry point and the exports seed recursive descent; prologues
and a data scan for code pointers (callback tables, vtables) find the rest.
Everything here is derived from the game's binaries, so it lives in work/ and
is never committed.
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOLS = os.path.join(os.environ.get('PCRECOMP', os.path.join(ROOT, '..', 'pcrecomp')), 'tools')
WORK = os.path.join(ROOT, 'work')

# module -> base. Keep in step with g_mods in src/runtime/host.c.
MODULES = {
    'SWEP1RCR.EXE': 0x00400000,
    'Smush.dll':    0x20000000,
    'IFORCE2.dll':  0x21000000,
    'a3dapi.dll':   0x22000000,
}


def main():
    out = os.path.join(WORK, 'rebased')
    os.makedirs(WORK, exist_ok=True)     # gitignored, so absent in a fresh copy
    subprocess.run([sys.executable, os.path.join(TOOLS, 'pe', 'rebase.py'), os.path.join(ROOT, 'game', 'gnome'), out]
                   + ['%s=0x%08X' % m for m in MODULES.items()], check=True)
    jobs = [subprocess.Popen([sys.executable, os.path.join(TOOLS, 'disasm', 'disasm32.py'), os.path.join(out, m),
                              '-o', os.path.join(WORK, m + '.functions.json')]) for m in MODULES]
    if any([j.wait() for j in jobs]):
        sys.exit('disasm32 failed')


if __name__ == '__main__':
    main()
