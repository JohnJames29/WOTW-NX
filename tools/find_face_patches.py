#!/usr/bin/env python3
"""Locate the four face-button bit extractions of fillXInput in a Switch-layout NRO.

The Switch layout maps HidNpadButton A/B/X/Y (bits 0..3) to the Xbox A/B/X/Y analog
bytes; the PlayStation layout swaps A<->B and X<->Y. In the compiled code this is four
bit-field extracts on the same source register, in order:
    ubfx xD, xN, #1, #1      (Xbox B  <- Switch B)
    sbfx wD, wN, #0, #1      (Xbox A  <- Switch A)
    ubfx xD, xN, #2, #1      (Xbox X  <- Switch X)
    ubfx xD, xN, #3, #1      (Xbox Y  <- Switch Y)
The PlayStation words swap the extracted bit (1<->0, 2<->3) and keep the registers.
Prints the four offsets and the eight reviewed ps2,switch words for register_runtime.py.
"""
import struct, sys


def fields(word):
    return (word >> 22) & 0x3FF, (word >> 16) & 0x3F, (word >> 10) & 0x3F, (word >> 5) & 31, word & 31


def is_ubfx64(w, lsb):  # UBFM X, imms == immr (width 1)
    op, immr, imms, rn, rd = fields(w)
    return op == 0x34D and immr == lsb and imms == lsb


def is_sbfx32(w, lsb):  # SBFM W, width 1
    op, immr, imms, rn, rd = fields(w)
    return op == 0x04C and immr == lsb and imms == lsb


def with_lsb(w, lsb):
    return (w & ~((0x3F << 16) | (0x3F << 10))) | (lsb << 16) | (lsb << 10)


def find(nro):
    size = struct.unpack_from('<I', nro, 24)[0]
    words = lambda o: struct.unpack_from('<I', nro, o)[0]
    hits = []
    for o in range(0, size - 0x80, 4):
        w0 = words(o)
        if not is_ubfx64(w0, 1):
            continue
        rn = fields(w0)[3]
        s = next((p for p in range(o + 4, o + 16, 4) if is_sbfx32(words(p), 0) and fields(words(p))[3] == rn), None)
        if s is None:
            continue
        x = next((p for p in range(s + 4, s + 0x40, 4) if is_ubfx64(words(p), 2) and fields(words(p))[3] == rn), None)
        if x is None:
            continue
        y = next((p for p in range(x + 4, x + 0x40, 4) if is_ubfx64(words(p), 3) and fields(words(p))[3] == rn), None)
        if y is None:
            continue
        hits.append((o, s, x, y))
    return hits


def main():
    nro = open(sys.argv[1], 'rb').read()
    hits = find(nro)
    if len(hits) != 1:
        raise SystemExit(f'expected exactly one face-button site, found {len(hits)}: {hits}')
    offsets = hits[0]
    word = lambda o: struct.unpack_from('<I', nro, o)[0]
    sw = [word(o) for o in offsets]
    ps2 = [with_lsb(sw[0], 0), with_lsb(sw[1], 1), with_lsb(sw[2], 3), with_lsb(sw[3], 2)]
    print('--face-offsets', ' '.join(hex(o) for o in offsets))
    print('--face-words', ' '.join(f'{hex(p)} {hex(s)}' for p, s in zip(ps2, sw)))


if __name__ == '__main__':
    main()
