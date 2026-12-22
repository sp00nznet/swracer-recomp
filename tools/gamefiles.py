#!/usr/bin/env python3
r"""Put your copy of Episode I Racer in game/, from wherever it is.

    py -3 tools/gamefiles.py E:\                  # the CD in a drive
    py -3 tools/gamefiles.py RACER.cue            # a BIN/CUE (the .cue or the .bin)
    py -3 tools/gamefiles.py RACER.iso            # a 2048-byte ISO
    py -3 tools/gamefiles.py "D:\disc"            # a folder holding the disc's files
    py -3 tools/gamefiles.py                      # look in every drive

The disc holds the game unpacked, in gnome\: its programs, data\, the movies.
gnome\ is copied to game\gnome\, and game\ then stands for the disc too (the
host answers "CD Path" with it). Nothing is run, and nothing is mounted: disc
images are read with pcrecomp's ISO9660 walker.

It supplies your own copy to the local build; nothing is downloaded, and none
of it is ever committed.
"""
import os
import shutil
import string
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'game')
TOOLS = os.path.join(os.environ.get('PCRECOMP', os.path.join(ROOT, '..', 'pcrecomp')), 'tools', 'assets')
NEEDED = ('SWEP1RCR.EXE', 'Smush.dll', 'IFORCE2.dll', 'a3dapi.dll', 'data/Sounds.map', 'data/anims/PlanetG.znm',
          'data/config/default/wheel.map', 'data/lev01/out_modelblock.bin', 'data/lev01/out_textureblock.bin',
          'data/lev01/out_splineblock.bin', 'data/lev01/out_spriteblock.bin')


def missing(d):
    return [n for n in NEEDED if not os.path.isfile(os.path.join(d, 'gnome', *n.split('/')))]


def from_image(path):
    sys.path.insert(0, TOOLS)
    import iso_peek

    if path.lower().endswith('.cue'):   # the first FILE line names the BIN
        with open(path, errors='replace') as f:
            name = next((ln.split('"')[1] for ln in f if ln.strip().upper().startswith('FILE') and '"' in ln), None)
        if not name:
            sys.exit('%s names no BIN file' % path)
        path = os.path.join(os.path.dirname(path), name)
    with open(path, 'rb') as f:         # a raw sector starts with a sync pattern; byte 15 is its mode
        head = f.read(16)
    raw = head[:12] == b'\0' + b'\xff' * 10 + b'\0'
    data = 24 if raw and head[15] == 2 else 16

    class RawReader(iso_peek.Reader):
        def read(self, off, n):
            out = bytearray()
            while n > 0:
                sec, within = divmod(off, 2048)
                take = min(n, 2048 - within)
                self.fh.seek(sec * 2352 + data + within)
                out += self.fh.read(take)
                off += take
                n -= take
            return bytes(out)

    reader = (RawReader if raw else iso_peek.Reader)(path)
    files = [f for f in iso_peek.walk(reader) if f[0].lower().startswith('gnome/')]
    if not files:
        sys.exit('%s is not the Episode I Racer disc (no gnome folder on it)' % path)
    print('reading %d files (%d MB) from %s' % (len(files), sum(n for _, _, n in files) >> 20, path))
    top = os.path.normpath(os.path.join(OUT, 'gnome'))
    for p, off, n in files:
        dst = os.path.normpath(os.path.join(top, *p.split('/')[1:]))
        if not dst.startswith(top + os.sep):
            sys.exit('a bad path in the image: %s' % p)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        with open(dst, 'wb') as f:
            for o in range(0, n, 1 << 24):
                f.write(reader.read(off + o, min(1 << 24, n - o)))


def main():
    src = sys.argv[1].strip('"') if len(sys.argv) > 1 else ''
    if not src:
        src = next(('%s:\\' % c for c in string.ascii_uppercase if not missing('%s:\\' % c)), '')
        if not src:
            sys.exit('no drive holds the Episode I Racer CD; pass a drive, folder or disc image')
    if os.path.isfile(src):
        from_image(src)
    elif not missing(src):
        print('copying %s' % src)
        shutil.copytree(os.path.join(src, 'gnome'), os.path.join(OUT, 'gnome'), dirs_exist_ok=True,
                        copy_function=shutil.copyfile)   # not copy2: a CD's files are read-only
    else:
        sys.exit('%s holds no Episode I Racer disc (missing gnome/%s)' % (src, missing(src)[0]))
    left = missing(OUT)
    if left:
        sys.exit('copied, but %s is still missing gnome/%s' % (OUT, ', gnome/'.join(left)))
    # What the installer adds: an empty folder for the settings in use.
    os.makedirs(os.path.join(OUT, 'gnome', 'data', 'config', 'current'), exist_ok=True)
    print('done: %s' % OUT)


if __name__ == '__main__':
    main()
