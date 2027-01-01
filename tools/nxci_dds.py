# SPDX-License-Identifier: BSD-3-Clause
"""Minimal DDS writer: uncompressed 32-bit BGRA (DDPF_RGB | DDPF_ALPHAPIXELS), one mip level.

Uncompressed output is exact and portable; encode to BC3/BC7 afterwards with your engine's own tool (or texconv /
Compressonator) if the original texture is block-compressed, and keep the ORIGINAL's format when the replacement
system requires it (Street12-NX's loader matches the game texture's own format).
"""
import struct

from PIL import Image


def write_dds_bgra(path, im):
    im = im.convert('RGBA')
    w, h = im.size
    r, g, b, a = im.split()
    data = Image.merge('RGBA', (b, g, r, a)).tobytes()  # BGRA in memory = A8R8G8B8 little-endian
    flags = 0x1 | 0x2 | 0x4 | 0x1000 | 0x8  # CAPS HEIGHT WIDTH PIXELFORMAT PITCH
    header = struct.pack('<7I', 124, flags, h, w, w * 4, 0, 1) + bytes(44)
    pixel_format = struct.pack('<2I4s5I', 32, 0x40 | 0x1, b'\0\0\0\0', 32,
                               0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)
    caps = struct.pack('<5I', 0x1000, 0, 0, 0, 0)
    with open(path, 'wb') as f:
        f.write(b'DDS ' + header + pixel_format + caps + data)
