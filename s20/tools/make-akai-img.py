#!/usr/bin/env python3
"""Akai floppy test images for the S20 disk code, written independently of the C++ (s20/core/S20DiskImpl.h).

  make-akai-img.py make OUTDIR      writes s900.img, s1000.img, s3000.img (S3000 floppy layout, 2HD) and
                                    s3000dd.img (S1000 layout holding an S3000 sample) into OUTDIR
  make-akai-img.py check IMAGE      validates an S20-formatted image as an Akai S1000 volume (label, FAT, chains,
                                    per-file S20 headers) and prints its files; exit status 1 on any error

Format references: Akai S900/S1000/S3000 floppy layout as in akaiutil (K. M. Indlekofer) and P. Kellett's notes.
All values little endian. 1 KB blocks. 2DD 800 blocks, 2HD 1600 blocks.
  header: 64 dir entries x 24 B at 0 (name12, tag4, type, size3, start2, osver2); FAT at 0x600 (u16 per block);
  label at 0x600 + 2*blocks (name12, 2, osver2, params48).
  S1000/S3000: system blocks 0x4000, file end 0xC000. S900: system blocks 0, file end 0x8000, no label.
  S3000 floppy: header entry 0 type 0xFF, 510-entry directory in the 12 blocks after the header.

The PCM test signal pcm(seed, k) must match the one in s20/core/disktest.cpp.
"""
import os
import random
import struct
import sys

BLOCK = 1024


def pcm(seed, k):
    """16-bit test signal: 256-sample triangle ramps alternating with hashed noise."""
    if ((k >> 8) & 1) == 0:
        return ((k & 255) * 64 - 8192) * (1 + seed % 3)
    x = (k * 2654435761 + seed * 97) & 0xFFFFFFFF
    x ^= x >> 16
    x = (x * 0x45D9F3B) & 0xFFFFFFFF
    x ^= x >> 16
    return (x & 0xFFFF) - 32768


def akai_code(ch):
    if '0' <= ch <= '9':
        return ord(ch) - 48
    if ch == ' ':
        return 10
    if 'A' <= ch <= 'Z':
        return 11 + ord(ch) - 65
    return {'#': 37, '+': 38, '-': 39, '.': 40}.get(ch, 40)


def akai_char(c):
    if c <= 9:
        return chr(48 + c)
    if c == 10:
        return ' '
    if 11 <= c <= 36:
        return chr(65 + c - 11)
    return {37: '#', 38: '+', 39: '-', 40: '.'}.get(c, '.')


def akai_name(s):
    s = (s + ' ' * 12)[:12]
    return bytes(akai_code(c) for c in s)


class Floppy:
    def __init__(self, hd, flavour):
        """flavour: 's900', 's1000', 's3000' (S3000 floppy layout)."""
        self.blocks = 1600 if hd else 800
        self.img = bytearray(self.blocks * BLOCK)
        self.flavour = flavour
        hdr = 5 if hd else 4
        self.sys = hdr + (12 if flavour == 's3000' else 0)
        self.label = 0x600 + 2 * self.blocks
        self.end_code = 0x8000 if flavour == 's900' else 0xC000
        self.rng = random.Random(1234 + self.blocks + len(flavour))
        self.free = list(range(self.sys, self.blocks))
        self.rng.shuffle(self.free)          # scattered, non-contiguous chains exercise the FAT
        if flavour == 's3000':
            self.dir_off, self.dir_max = hdr * BLOCK, 510
        else:
            self.dir_off, self.dir_max = 0, 64
        if flavour != 's900':
            for b in range(self.sys):
                self.set_fat(b, 0x4000)
            for i in range(64):              # header directory: free entries as the S1000 writes them
                e = i * 24
                self.img[e:e + 12] = akai_name('VVVVVVVVVVVV')
                self.img[e + 12:e + 16] = bytes([0 if flavour == 's3000' else 0x20] * 4)
            if flavour == 's3000':
                self.img[16] = 0xFF
            osver = 0x1100 if flavour == 's3000' else 0x0428
            self.img[self.label:self.label + 12] = akai_name('TEST ' + flavour.upper())
            struct.pack_into('<H', self.img, self.label + 14, osver)
            self.img[self.label + 17] = 1
            self.img[self.label + 18] = 1
        self.next_slot = 0

    def set_fat(self, b, v):
        struct.pack_into('<H', self.img, 0x600 + 2 * b, v)

    def add_file(self, name, ftype, data, osver=0):
        n = max(1, (len(data) + BLOCK - 1) // BLOCK)
        blocks = [self.free.pop() for _ in range(n)]
        for i, b in enumerate(blocks):
            self.set_fat(b, blocks[i + 1] if i + 1 < n else self.end_code)
            chunk = data[i * BLOCK:(i + 1) * BLOCK]
            self.img[b * BLOCK:b * BLOCK + len(chunk)] = chunk
        slot = self.next_slot
        self.next_slot += 1
        e = self.dir_off + slot * 24
        if self.flavour == 's900':
            nm = name.encode('ascii')[:10].ljust(10, b' ')
            self.img[e:e + 10] = nm
            self.img[e + 10:e + 16] = bytes(6)
        else:
            self.img[e:e + 12] = akai_name(name)
            self.img[e + 12:e + 16] = bytes([0x20] * 4 if self.flavour != 's3000' else [1, 0, 0, 0])
        self.img[e + 16] = ftype
        self.img[e + 17:e + 20] = struct.pack('<I', len(data))[:3]
        struct.pack_into('<H', self.img, e + 20, blocks[0])
        struct.pack_into('<H', self.img, e + 22, osver)
        return slot


# ------------------------------------------------------------------ sample files

def s1000_sample(name, seed, frames, rate, s3000=False, loops=(), lfirst=0, pmode=2, stune=0, ctune=0,
                 start=0, end=None):
    h = bytearray(192 if s3000 else 150)
    h[0] = 3
    h[1] = 1
    h[2] = 60
    h[3:15] = akai_name(name)
    h[15] = 0x80
    h[16] = len(loops)
    h[17] = lfirst
    h[19] = pmode
    h[20] = ctune & 0xFF
    h[21] = stune & 0xFF
    struct.pack_into('<I', h, 26, frames)
    struct.pack_into('<I', h, 30, start)
    struct.pack_into('<I', h, 34, frames if end is None else end)
    for i, (at, ln) in enumerate(loops):
        struct.pack_into('<IHIH', h, 38 + 12 * i, at, 0, ln, 9999)
    struct.pack_into('<H', h, 136, 0xFFFF)
    struct.pack_into('<H', h, 138, rate)
    pcm_bytes = b''.join(struct.pack('<h', pcm(seed, k)) for k in range(frames))
    return bytes(h) + pcm_bytes


def s900_header(name, frames, rate, mode, start, end, llen):
    h = bytearray(60)
    h[0:10] = name.encode('ascii')[:10].ljust(10, b' ')
    struct.pack_into('<IHHh', h, 0x10, frames, rate, 960, 0)
    h[0x1A] = ord(mode)
    struct.pack_into('<III', h, 0x1C, end, start, llen)
    h[0x2B] = ord('N')
    return h


def s900_q(seed, k):
    return pcm(seed, k) >> 4          # 12-bit signed value


def s900_plain(name, seed, frames, rate, mode, start, end, llen):
    half = (frames + 1) // 2
    d = bytearray(3 * half)
    for i in range(frames):
        u = (s900_q(seed, i) << 4) & 0xFFFF
        if i < half:
            d[2 * i + 1] = u >> 8
            d[2 * i] = (d[2 * i] & 0x0F) | (u & 0xF0)
        else:
            j = i - half
            d[2 * half + j] = u >> 8
            d[2 * j] = (d[2 * j] & 0xF0) | ((u >> 4) & 0x0F)
    return bytes(s900_header(name, frames, rate, mode, start, end, llen)) + bytes(d)


class Bits:
    def __init__(self):
        self.out = bytearray()
        self.n = 0

    def put(self, v, nbits):
        for i in range(nbits - 1, -1, -1):
            if self.n % 8 == 0:
                self.out.append(0)
            if (v >> i) & 1:
                self.out[-1] |= 0x80 >> (self.n % 8)
            self.n += 1


def s900_compressed(name, seed, frames, rate, mode, start, end, llen):
    """Second-difference coding (mod 4096): code 0 = 10 repeats, 1..3 = that many repeats of the running increment,
    code c >= 4: 10 sign bits then 10 magnitudes of n = 16 - c bits."""
    def wrap(x):
        x &= 0xFFF
        return x - 4096 if x >= 2048 else x

    target = [s900_q(seed, k) for k in range(frames)]
    bits = Bits()
    val = inc = 0
    k = 0
    while k < frames:
        # how many of the next samples need no update (running increment already right)?
        z, v = 0, val
        while z < 10 and k + z < frames and wrap(target[k + z] - (v + inc)) == 0:
            v += inc
            z += 1
        if z >= 1:
            cnt = 10 if z == 10 else min(z, 3)
            bits.put(0 if cnt == 10 else cnt, 4)
            for _ in range(cnt):
                val += inc
            k += cnt
            continue
        ups = []
        v, c = val, inc
        for i in range(10):
            t = target[k + i] if k + i < frames else (v + c)
            u = wrap(t - v - c)
            c += u
            v += c
            ups.append(u)
        n = max(1, max(abs(u).bit_length() for u in ups))
        assert n <= 12
        bits.put(16 - n, 4)
        for u in ups:
            bits.put(1 if u < 0 else 0, 1)
        for u in ups:
            bits.put(abs(u), n)
        for u in ups:
            inc += u
            val += inc
        k += 10
    hdr = s900_header(name, frames, rate, mode, start, end, llen)
    return bytes(hdr) + bytes(bits.out)


def make(outdir):
    os.makedirs(outdir, exist_ok=True)
    # --- S900 2DD
    f = Floppy(False, 's900')
    f.add_file('LOOP900', ord('S'), s900_plain('LOOP900', 1, 3001, 20000, 'L', 0, 3001, 1000))
    comp = s900_compressed('COMP900', 2, 5003, 15000, 'O', 10, 5003, 0)
    f.add_file('COMP900', ord('S'), comp, osver=(3 * 2502 + BLOCK - 1) // BLOCK)
    f.add_file('PROG', ord('P'), bytes(range(100)))
    open(os.path.join(outdir, 's900.img'), 'wb').write(f.img)
    # --- S1000 2DD
    f = Floppy(False, 's1000')
    f.add_file('LOOPED', ord('s'), s1000_sample('LOOPED', 3, 4000, 44100, loops=[(3500, 1500)], pmode=0,
                                               stune=-2, ctune=30, start=0, end=4000))
    f.add_file('PROGRAM 1', ord('p'), bytes(150))
    f.add_file('PAD       -L', ord('s'), s1000_sample('PAD       -L', 4, 2500, 22050))
    f.add_file('PAD       -R', ord('s'), s1000_sample('PAD       -R', 5, 2500, 22050))
    f.add_file('ODD-L', ord('s'), s1000_sample('ODD-L', 10, 1000, 32000))
    f.add_file('ODD-R', ord('s'), s1000_sample('ODD-R', 11, 999, 32000))
    open(os.path.join(outdir, 's1000.img'), 'wb').write(f.img)
    # --- S3000 2HD, S3000 floppy layout
    f = Floppy(True, 's3000')
    f.add_file('S3 MONO', 0xF3, s1000_sample('S3 MONO', 6, 6000, 32000, s3000=True,
                                             loops=[(100, 50), (6000, 2000)], lfirst=1, pmode=1, start=5, end=5990))
    f.add_file('S3 ST-R', 0xF3, s1000_sample('S3 ST-R', 8, 1500, 48000, s3000=True))
    f.add_file('S3 ST-L', 0xF3, s1000_sample('S3 ST-L', 7, 1500, 48000, s3000=True))
    f.add_file('PROG3', 0xF0, bytes(192))
    open(os.path.join(outdir, 's3000.img'), 'wb').write(f.img)
    # --- S1000 layout 2DD holding an S3000 sample
    f = Floppy(False, 's1000')
    f.add_file('THREE', 0xF3, s1000_sample('THREE', 9, 777, 44100, s3000=True))
    open(os.path.join(outdir, 's3000dd.img'), 'wb').write(f.img)
    print('wrote', outdir)


def check(path):
    img = open(path, 'rb').read()
    errs = []
    if len(img) not in (819200, 1638400):
        print('bad size'); return 1
    blocks = len(img) // BLOCK
    hdr = 5 if blocks == 1600 else 4
    fat = [struct.unpack_from('<H', img, 0x600 + 2 * b)[0] for b in range(blocks)]
    for b in range(hdr):
        if fat[b] != 0x4000:
            errs.append('system block %d not 0x4000' % b)
    lab = 0x600 + 2 * blocks
    name = ''.join(akai_char(c) for c in img[lab:lab + 12])
    osver = struct.unpack_from('<H', img, lab + 14)[0]
    magic = img[lab + 16 + 0x28:lab + 16 + 0x2C]
    flags = img[lab + 16 + 0x2C]
    if magic != b'S20\x01':
        errs.append('no S20 magic')
    print('volume %r osver %04x flags %d' % (name.rstrip(), osver, flags))
    owner = {}
    any_cont = False
    for i in range(64):
        e = i * 24
        t = img[e + 16]
        if t == 0:
            continue
        nm = ''.join(akai_char(c) for c in img[e:e + 12]).rstrip()
        size = int.from_bytes(img[e + 17:e + 20], 'little')
        b = struct.unpack_from('<H', img, e + 20)[0]
        chain = []
        while True:
            if not (hdr <= b < blocks) or b in owner or len(chain) > blocks:
                errs.append('%s: bad chain at %d' % (nm, b)); break
            owner[b] = i
            chain.append(b)
            nx = fat[b]
            if nx == 0xC000:
                break
            b = nx
        if len(chain) != (size + BLOCK - 1) // BLOCK:
            errs.append('%s: chain %d blocks for %d bytes' % (nm, len(chain), size))
        data = b''.join(img[c * BLOCK:(c + 1) * BLOCK] for c in chain)[:size]
        if data[:4] != b'S20F' or data[4] != 1 or data[5] != t:
            errs.append('%s: bad S20 file header' % nm)
            continue
        part, fl, num = data[6], data[7], struct.unpack_from('<H', data, 8)[0]
        poff = struct.unpack_from('<I', data, 12)[0]
        payload = struct.unpack_from('<I', data, 152)[0]
        if payload != size - 160:
            errs.append('%s: payload field %d != %d' % (nm, payload, size - 160))
        if part > 1:
            any_cont = True
        csum = sum(data[160:]) & 0xFFFFFFFF
        print('file %-12s type %s num %d part %d cont %d poff %d payload %d sum %d'
              % (nm, chr(t), num, part, fl & 1, poff, size - 160, csum))
    for b in range(hdr, blocks):
        if fat[b] != 0 and b not in owner:
            errs.append('block %d allocated but not in any file' % b)
        if fat[b] == 0 and b in owner:
            errs.append('block %d in a file but free' % b)
    if bool(flags & 1) != any_cont:
        errs.append('continued flag %d but continued parts %s' % (flags & 1, any_cont))
    free = sum(1 for b in range(hdr, blocks) if fat[b] == 0)
    print('free blocks', free)
    for e in errs:
        print('ERROR', e)
    return 1 if errs else 0


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'make':
        make(sys.argv[2])
    elif len(sys.argv) == 3 and sys.argv[1] == 'check':
        sys.exit(check(sys.argv[2]))
    else:
        print(__doc__)
        sys.exit(2)
