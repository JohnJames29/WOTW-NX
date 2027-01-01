#!/usr/bin/env python3
"""Draw the v0.92 power-bar layout model with a synthetic 64x8 test image (no game art).

Rows: the image as written; read back with deko3d 0.5.0's level-0 layout (copy engine
2-GOB blocks, texture unit 1-GOB blocks); read back with the v0.92 layout. Memory the
copy never wrote is shown as a checkerboard. Same address model as tests/v092_tests.cpp.
usage: v092_tile_diagram.py out.png
"""
import sys
from PIL import Image, ImageDraw


def gob(x, y, w, t):  # byte address of texel (x, y), RGBA8, block height 2^t GOBs (64 B x 8 rows)
    xb, wg = x * 4, (w * 4 + 63) // 64
    gx, gy = xb // 64, y // 8
    block = (gy >> t) * wg + gx
    i, iy = xb % 64, y % 8
    return (((block << t) + (gy & ((1 << t) - 1))) * 512 + (i // 32) * 256 + (iy // 2) * 64
            + ((i % 32) // 16) * 32 + (iy % 2) * 16 + (i % 16))


def default_tile(h):
    gobs = (h + h // 2 + 7) // 8
    return 4 if gobs >= 16 else 3 if gobs >= 8 else 2 if gobs >= 4 else 1 if gobs >= 2 else 0


def shrink(t, h):
    while t and (8 << (t - 1)) >= h:
        t -= 1
    return t


def texel(x, y):  # synthetic bar: four 16-texel columns in distinct hues, shaded by x and y
    hues = [(230, 60, 40), (240, 180, 30), (60, 170, 80), (50, 110, 230)]
    r, g, b = hues[x // 16]; k = 0.55 + 0.45 * (x % 16) / 15 * (0.8 + 0.2 * y / 7)
    return (int(r * k), int(g * k), int(b * k))


def readback(write_t, read_t, w=64, h=8):
    mem = {}
    for y in range(h):
        for x in range(w):
            mem[gob(x, y, w, write_t)] = texel(x, y)
    return [[mem.get(gob(x, y, w, read_t)) for x in range(w)] for y in range(h)]


def main():
    w, h, s = 64, 8, 12
    t_old = default_tile(h)
    rows = [('written (synthetic 64x8 image)', [[texel(x, y) for x in range(w)] for y in range(h)]),
            ('deko3d 0.5.0: written with %d-GOB blocks, sampled with %d-GOB blocks' % (1 << t_old, 1 << shrink(t_old, h)),
             readback(t_old, shrink(t_old, h))),
            ('v0.92: written and sampled with %d-GOB blocks' % (1 << shrink(t_old, h)), readback(shrink(t_old, h), shrink(t_old, h)))]
    img = Image.new('RGB', (w * s + 40, len(rows) * (h * s + 44) + 10), (24, 28, 40)); d = ImageDraw.Draw(img)
    for k, (label, px) in enumerate(rows):
        oy = 10 + k * (h * s + 44); d.text((20, oy), label, fill=(235, 235, 235))
        for y in range(h):
            for x in range(w):
                c = px[y][x]
                if c is None:
                    c = (200, 0, 200) if ((x // 2 + y // 2) & 1) else (60, 0, 60)
                d.rectangle([20 + x * s, oy + 16 + y * s, 20 + x * s + s - 1, oy + 16 + y * s + s - 1], fill=c)
        for c in range(1, 4):
            d.line([20 + c * 16 * s, oy + 14, 20 + c * 16 * s, oy + 18 + h * s], fill=(255, 255, 255))
    img.save(sys.argv[1])
    bad = sum(1 for y in range(h) for x in range(w) if rows[1][1][y][x] != rows[0][1][y][x])
    print('old layout wrong texels:', bad, 'of', w * h)


if __name__ == '__main__':
    main()
