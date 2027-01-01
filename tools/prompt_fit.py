#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Fit a replacement button prompt (e.g. a Kenney glyph) into an ORIGINAL prompt texture's canvas so that it shows at
the same size, place and visual weight in game.

Texture resolution is not display size. A 32x32 original whose glyph only covers (3,2)-(26,25) is drawn with ~6 px of
transparent margin; the game scales the WHOLE canvas. A replacement that fills its canvas edge to edge therefore looks
~30 % larger in game even at the same 32x32 resolution. This tool measures the original's visible (alpha) box and puts
the replacement's visible box exactly there, in a canvas of the original's size times --scale (a higher-resolution
replacement keeps the same proportions: --scale 2 makes 64x64 with the glyph at twice the coordinates).

  python tools/prompt_fit.py --original orig_LB.png --icon kenney/switch_button_l.png --out L.png \
      [--scale 2] [--fit box|height|width|area] [--tint 255,255,255] [--dds L.dds] [--preview cmp.png]
  python tools/prompt_fit.py --canvas 32x32 --box 3,2,26,25 --icon ... --out ...   (no original image at hand)

Prints the measured boxes. Never stretches: the replacement keeps its own aspect ratio.
"""
import argparse
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from nxci_dds import write_dds_bgra  # noqa: E402

ALPHA_THRESHOLD = 8  # below this alpha a pixel is "not visible" (DXT noise, soft shadows' faint tail)


def visible_box(im, threshold=ALPHA_THRESHOLD):
    """(x0, y0, x1, y1) exclusive of the pixels with alpha > threshold, or None."""
    a = np.asarray(im.convert('RGBA'))[..., 3]
    ys, xs = np.nonzero(a > threshold)
    if len(xs) == 0:
        return None
    return int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1


def coverage(im, box):
    """Mean alpha (0..1) inside box: the glyph's 'visual weight' (a ring is lighter than a filled disc)."""
    a = np.asarray(im.convert('RGBA'))[..., 3].astype(np.float32) / 255.0
    x0, y0, x1, y1 = box
    return float(a[y0:y1, x0:x1].mean())


def premultiplied_resize(im, size):
    """Resize without dark/light fringes: resample colour times alpha, then divide."""
    arr = np.asarray(im.convert('RGBA')).astype(np.float32)
    alpha = arr[..., 3:4] / 255.0
    pre = np.concatenate([arr[..., :3] * alpha, arr[..., 3:4]], axis=2)
    chans = [np.asarray(Image.fromarray(np.ascontiguousarray(pre[..., c]), 'F').resize(size, Image.LANCZOS))
             for c in range(4)]
    a = np.clip(chans[3], 0, 255)
    cov = np.maximum(a / 255.0, 1e-6)
    rgb = [np.clip(chans[c] / cov, 0, 255) for c in range(3)]
    out = np.dstack(rgb + [a])
    out[..., :3][out[..., 3] < 0.5] = 0
    return Image.fromarray(np.round(out).astype(np.uint8), 'RGBA')


def fit(icon, canvas_size, target_box, mode='box', tint=None):
    """Place icon's visible content into target_box of a transparent canvas, keeping its aspect ratio.

    mode: box    - largest uniform scale that fits inside the box (default)
          height - match the box height (wide originals such as 'LB' plates: keep the row height of the HUD)
          width  - match the box width
          area   - match the original's visible area (for very different shapes: circle vs rounded square)
    """
    icon = icon.convert('RGBA')
    ib = visible_box(icon)
    if ib is None:
        raise ValueError('icon has no visible pixels')
    icon = icon.crop(ib)
    iw, ih = icon.size
    x0, y0, x1, y1 = target_box
    bw, bh = x1 - x0, y1 - y0
    if mode == 'height':
        s = bh / ih
    elif mode == 'width':
        s = bw / iw
    elif mode == 'area':
        s = (bw * bh / (iw * ih)) ** 0.5
    else:
        s = min(bw / iw, bh / ih)
    nw, nh = max(1, round(iw * s)), max(1, round(ih * s))
    glyph = premultiplied_resize(icon, (nw, nh))
    if tint:
        arr = np.asarray(glyph).copy()
        arr[..., :3] = np.array(tint, np.uint8)
        glyph = Image.fromarray(arr, 'RGBA')
    canvas = Image.new('RGBA', canvas_size, (0, 0, 0, 0))
    ox = x0 + (bw - nw) // 2
    oy = y0 + (bh - nh) // 2
    canvas.alpha_composite(glyph, (ox, oy))
    return canvas


def comparison(original, replacement, k=8):
    """Side-by-side magnified preview (original, replacement) with each visible box outlined in yellow."""
    ims = [im for im in (original, replacement) if im is not None]
    w, h = ims[0].size
    sheet = Image.new('RGBA', (len(ims) * (w * k + 8) + 4, h * k + 4), (96, 96, 96, 255))
    draw = ImageDraw.Draw(sheet)
    for i, im in enumerate(ims):
        x = 2 + i * (w * k + 8)
        sheet.alpha_composite(im.resize((w * k, h * k), Image.NEAREST), (x, 2))
        b = visible_box(im)
        if b:
            s = w * k / im.size[0]
            draw.rectangle([x + b[0] * s, 2 + b[1] * s, x + b[2] * s - 1, 2 + b[3] * s - 1], outline=(255, 220, 0, 255))
    return sheet


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--original', help='the original prompt texture (PNG/DDS decoded to PNG)')
    ap.add_argument('--canvas', help='WxH, when no original image is available')
    ap.add_argument('--box', help='x0,y0,x1,y1 (exclusive) visible box, when no original image is available')
    ap.add_argument('--icon', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--scale', type=float, default=1.0, help='output resolution multiple of the original canvas')
    ap.add_argument('--fit', default='box', choices=['box', 'height', 'width', 'area'])
    ap.add_argument('--tint', help='R,G,B: recolour a monochrome glyph (Kenney glyphs are white)')
    ap.add_argument('--dds', help='also write an uncompressed BGRA DDS here')
    ap.add_argument('--preview', help='write a magnified before/after comparison PNG here')
    a = ap.parse_args(argv)

    original = Image.open(a.original).convert('RGBA') if a.original else None
    if original:
        canvas = original.size
        box = visible_box(original)
    else:
        if not (a.canvas and a.box):
            ap.error('give --original, or both --canvas and --box')
        canvas = tuple(int(v) for v in a.canvas.lower().split('x'))
        box = tuple(int(v) for v in a.box.split(','))
    out_canvas = (round(canvas[0] * a.scale), round(canvas[1] * a.scale))
    out_box = tuple(round(v * a.scale) for v in box)
    tint = tuple(int(v) for v in a.tint.split(',')) if a.tint else None
    result = fit(Image.open(a.icon), out_canvas, out_box, a.fit, tint)
    result.save(a.out)
    if a.dds:
        write_dds_bgra(a.dds, result)
    rb = visible_box(result)
    print(f'original canvas {canvas[0]}x{canvas[1]} visible box {box}'
          + (f' weight {coverage(original, box):.2f}' if original else ''))
    print(f'replacement canvas {out_canvas[0]}x{out_canvas[1]} visible box {rb} weight {coverage(result, rb):.2f}')
    if original and abs(coverage(original, box) - coverage(result, rb)) > 0.25:
        print('note: visual weight differs a lot (outline vs filled style?): consider the other Kenney variant')
    if a.preview:
        comparison(original, result.resize(canvas, Image.LANCZOS) if a.scale != 1 else result).save(a.preview)
    return 0


if __name__ == '__main__':
    sys.exit(main())
