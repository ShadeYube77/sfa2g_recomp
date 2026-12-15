#!/usr/bin/env python3
"""Make seed.bin from your own PCSX2 save state.

The recomp still takes part of the Anthology's start-up state (its settings and the memory its menu program
sets up before a game starts) from a save state of the game, instead of running the Anthology's menu program.
This tool copies that part out of a save state you make yourself.

Make the save state in PCSX2 with your own Street Fighter Alpha Anthology (USA, SLUS-21317) disc:
start the game from the Anthology's menu and save a state once it is running (its title screen is easiest;
any later point works too). One save state per game.

    python make_seed.py <save state .p2s or eeMemory.bin> <sfa2g | sfa3u> [seed.bin]

PCSX2 save states are zip files compressed with Zstandard: if Python says it is missing, run
    python -m pip install zstandard
"""
import sys, struct, zlib, os

# Address windows taken from the save state, per game. Everything else is loaded from the disc by the
# recomp itself (main program, game module, graphics banks) or starts from zero (68000 work RAM).
WINDOWS = {
    'sfa3u': (b'SFZ3SEED', [(None, 0x1f0000), (0xa70000, 0xbc7000), (0x19d0000, 0x2000000)]),
    'sfa2g': (b'SFA2SEED', [(None, 0x1f0000), (0x870000, 0x904000), (0x13d0000, 0x140cc00), (0x1910000, 0x2000000)]),
}
# The window that starts at None begins where the Anthology's main program (SLUS_213.17) ends.
ELF_END = {'sfa3u': 0x18b800, 'sfa2g': 0x18b680}
# fingerprint of the first 8 KB of each game's module in memory, to catch a save state of the wrong game
MODULE_SHA1 = {'sfa3u': '7113996c70c41c5a', 'sfa2g': 'b61b23b7f50e3f4e'}
NAMES = {'sfa3u': 'Street Fighter Alpha 3 Upper', 'sfa2g': 'Street Fighter Alpha 2 Gold'}

def read_ee(path):
    data = open(path, 'rb').read()
    if not data.startswith(b'PK'):
        return data                                     # already an eeMemory.bin
    # find eeMemory.bin in the zip's central directory
    end = data.rfind(b'PK\x05\x06'); count, cd = struct.unpack_from('<H', data, end + 10)[0], struct.unpack_from('<I', data, end + 16)[0]
    o = cd
    for _ in range(count):
        method, csize, usize = struct.unpack_from('<H', data, o + 10)[0], struct.unpack_from('<I', data, o + 20)[0], struct.unpack_from('<I', data, o + 24)[0]
        nlen, xlen, clen = struct.unpack_from('<HHH', data, o + 28); lho = struct.unpack_from('<I', data, o + 42)[0]
        name = data[o + 46:o + 46 + nlen].decode('latin-1')
        o += 46 + nlen + xlen + clen
        if name.split('/')[-1] != 'eeMemory.bin': continue
        ln, lx = struct.unpack_from('<HH', data, lho + 26); start = lho + 30 + ln + lx
        raw = data[start:start + csize]
        if method == 0: return raw
        if method == 8: return zlib.decompress(raw, -15)
        if method == 93:
            try:
                import zstandard
                return zstandard.ZstdDecompressor().decompressobj().decompress(raw)
            except ImportError: pass
            try:                                        # a system libzstd (Linux / macOS)
                import ctypes, ctypes.util
                z = ctypes.CDLL(ctypes.util.find_library('zstd') or 'libzstd.so.1')
                z.ZSTD_decompress.restype = ctypes.c_size_t; z.ZSTD_isError.restype = ctypes.c_uint
                buf = ctypes.create_string_buffer(usize); r = z.ZSTD_decompress(buf, usize, raw, len(raw))
                if not z.ZSTD_isError(r): return buf.raw[:r]
            except OSError: pass
            sys.exit('This save state needs Zstandard: run  python -m pip install zstandard  and try again.')
        sys.exit(f'Unknown compression {method} in the save state.')
    sys.exit('No eeMemory.bin in that file - is it a PCSX2 save state?')

def main():
    if len(sys.argv) < 3 or sys.argv[2] not in WINDOWS: sys.exit(__doc__)
    game = sys.argv[2]; out = sys.argv[3] if len(sys.argv) > 3 else 'seed.bin'
    ee = read_ee(sys.argv[1])
    if len(ee) < 32 << 20: sys.exit('eeMemory.bin is smaller than 32 MB - not a PS2 save state?')
    import hashlib
    if hashlib.sha1(ee[0x1f0000:0x1f2000]).hexdigest()[:16] != MODULE_SHA1[game]:
        other = [g for g in MODULE_SHA1 if MODULE_SHA1[g] == hashlib.sha1(ee[0x1f0000:0x1f2000]).hexdigest()[:16]]
        sys.exit(f'This save state is not from {NAMES[game]}' + (f' (it is {NAMES[other[0]]}).' if other else
                 '. Start that game from the Anthology menu, then save the state.'))
    magic, wins = WINDOWS[game]
    recs = []
    for lo, hi in wins:
        lo = ELF_END[game] if lo is None else lo
        a = lo
        while a < hi:                                   # keep the non-zero 1 KB blocks, merged into runs
            n = min(0x400 - (a & 0x3ff), hi - a)
            if any(ee[a:a + n]):
                if recs and recs[-1][0] + len(recs[-1][1]) == a: recs[-1][1].extend(ee[a:a + n])
                else: recs.append([a, bytearray(ee[a:a + n])])
            a += n
    with open(out, 'wb') as f:
        f.write(magic); f.write(struct.pack('<I', len(recs)))
        for a, d in recs: f.write(struct.pack('<II', a, len(d))); f.write(d)
    print(f'{out}: {len(recs)} blocks, {sum(len(d) for _, d in recs)} bytes from the save state')

if __name__ == '__main__':
    main()
