#!/usr/bin/env python3
"""Build the translated game code (gen/) from your own Street Fighter Alpha Anthology (USA) disc image.

    python tools/setup_game.py <Anthology ISO>

Reads three files from the disc: the Anthology's main program (SLUS_213.17), its driver (sub_usa.bin, X_DATA
entry 203) and this game's module (X_DATA entry MODULE below), then runs tools/translate.py on them, which
writes gen/. Nothing from the disc is kept apart from what translate.py writes into gen/. Run it once before
build.bat (and again after updating the tools). Needs Python 3 only.
"""
import os, struct, subprocess, sys, tempfile

GAME = 'sfa2g'                  # sfa2g or sfa3u
MODULE = {'sfa2g': (526, 'zero6_usa.bin', 0x600000), 'sfa3u': (350, 'zero5_usa.bin', 0x800000)}[GAME]
SECTOR = 2048

def iso_find(f, name):
    """Find a file in the ISO 9660 root directory: returns (offset, size)."""
    f.seek(16 * SECTOR); pvd = f.read(SECTOR)
    if pvd[1:6] != b'CD001': sys.exit('That file is not an ISO 9660 disc image.')
    root = pvd[156:190]; lba, size = struct.unpack_from('<I', root, 2)[0], struct.unpack_from('<I', root, 10)[0]
    f.seek(lba * SECTOR); d = f.read(size); i = 0
    while i < len(d):
        l = d[i]
        if l == 0: i = (i // SECTOR + 1) * SECTOR; continue
        n = d[i + 33:i + 33 + d[i + 32]].decode('latin-1').split(';')[0]
        if n.upper() == name.upper():
            return struct.unpack_from('<I', d, i + 2)[0] * SECTOR, struct.unpack_from('<I', d, i + 10)[0]
        i += l
    sys.exit(f'{name} is not on this disc - is it Street Fighter Alpha Anthology (USA, SLUS-21317)?')

def afs_entry(f, base, idx):
    f.seek(base); h = f.read(8)
    if h[:4] != b'AFS\0': sys.exit('X_DATA.BIN is not an AFS archive.')
    f.seek(base + 8 + idx * 8); o, s = struct.unpack('<II', f.read(8))
    f.seek(base + o); return f.read(s)

def unlz(src, cap):
    """Capcom word LZ, as used for the modules (same as unlz_words in src/disc.c)."""
    n = len(src) & ~1; out = bytearray(); i = 0
    rd = lambda k: src[k] | src[k + 1] << 8
    while i < n:
        fl = rd(i); i += 2
        for b in range(15, -1, -1):
            if i >= n or len(out) >= cap: return bytes(out)
            if fl >> b & 1:
                w = rd(i); i += 2; ln, dist = w >> 11, w & 0x7ff
                if not ln:
                    if i >= n: return bytes(out)
                    ln = rd(i); i += 2
                if not dist:
                    if not ln: return bytes(out)
                    out += bytes(2 * ln); continue
                for _ in range(ln):
                    s = len(out) - dist * 2
                    out += out[s:s + 2] if s >= 0 else b'\0\0'
            else:
                out += src[i:i + 2]; i += 2
    return bytes(out[:cap])

def main():
    if len(sys.argv) < 2: sys.exit(__doc__)
    here = os.path.dirname(os.path.abspath(__file__)); proj = os.path.dirname(here)
    with open(sys.argv[1], 'rb') as f:
        eo, es = iso_find(f, 'SLUS_213.17'); f.seek(eo); elf = f.read(es)
        xo, _ = iso_find(f, 'X_DATA.BIN')
        sub = unlz(afs_entry(f, xo, 203), 0x40000)
        idx, mname, cap = MODULE
        mod = unlz(afs_entry(f, xo, idx), cap)
    print(f'Read SLUS_213.17 ({len(elf)} bytes), sub_usa.bin ({len(sub)}), {mname} ({len(mod)}) from the disc')
    with tempfile.TemporaryDirectory() as tmp:
        paths = []
        for name, data in (('module.bin', mod), ('SLUS_213.17', elf), ('sub_usa.bin', sub)):
            p = os.path.join(tmp, name); open(p, 'wb').write(data); paths.append(p)
        print('Translating (this takes a minute)...')
        r = subprocess.run([sys.executable, os.path.join(here, 'translate.py')] + paths + [os.path.join(proj, 'gen')])
    if r.returncode: sys.exit('translate.py failed.')
    print('Done: gen/ is ready. Now run build.bat.')

if __name__ == '__main__':
    main()
