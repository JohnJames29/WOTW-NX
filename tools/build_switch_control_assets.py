#!/usr/bin/env python3
"""Encode Switch UI vector buttons into the original five texture mip chains.

No resource headers, addresses, dimensions, format, file length or regular-font
pixels change. ImageMagick rasterizes deterministic UI primitives and encodes
the existing DXT5 format. This is an asset build, not a runtime render change.
"""
import argparse
import hashlib
import json
import shutil
import struct
import subprocess
from pathlib import Path

BASELINE_SHA256 = '7888a1b49eccd1c2ee7f45ec7759b8f3bb443b4e21be1710254b10c6cb383489'
LABELS = {'BUTX': 'A', 'BUTC': 'B', 'BUTS': 'X', 'BUTT': 'Y', 'DPAD': 'D-pad'}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def resources(data):
    if data[:4] != b'XMF1':
        raise ValueError('Require XMF1')
    count = struct.unpack_from('<I', data, 12)[0]
    tx = 56 + struct.unpack_from('<I', data, 36)[0]
    ids = tx + struct.unpack_from('<I', data, 40)[0]
    pixels = ids + 4 + count * 8
    if data[tx:tx + 4] != b'TXMF' or data[ids:ids + 4] != b'IDSF' or data[pixels:pixels + 4] != b'FXMF':
        raise ValueError('Unexpected XMF resource layout')
    result = {}
    for i in range(count):
        entry = tx + 4 + i * 16
        kind, header_offset, _, tag = struct.unpack_from('<III4s', data, entry)
        header = tx + header_offset
        common, offset, _, format_word, size = struct.unpack_from('<5I', data, header)
        if kind != 1 or common & 0x70000 != 0x40000 or size != 0:
            raise ValueError('Unexpected texture resource')
        w = 1 << ((format_word >> 20) & 15)
        h = 1 << ((format_word >> 24) & 15)
        mips = (format_word >> 16) & 15
        code = (format_word >> 8) & 255
        length = sum(((max(1, w >> mip) + 3) // 4) * ((max(1, h >> mip) + 3) // 4) * 16 for mip in range(mips))
        start = pixels + offset
        if code != 0x0F or start + length > len(data):
            raise ValueError('Require bounded existing DXT5 mip data')
        result[tag.decode('ascii')] = {'offset': start, 'bytes': length, 'width': w, 'height': h, 'mips': mips}
    return result


def make_icon(label, folder, convert):
    stem = 'DPAD' if label == 'D-pad' else label
    png = folder / (stem + '.png')
    dds = folder / (stem + '.dds')
    if label == 'D-pad':
        body = '<path d="M11 3 H21 V11 H29 V21 H21 V29 H11 V21 H3 V11 H11 Z" fill="#252525" stroke="#f2f2f2" stroke-width="1"/>'
        draw = 'polygon 88,24 168,24 168,88 232,88 232,168 168,168 168,232 88,232 88,168 24,168 24,88 88,88'
        args = ['-draw', draw]
    else:
        body = f'<circle cx="16" cy="16" r="13.5" fill="#252525" stroke="#f2f2f2" stroke-width="1"/><text x="16" y="22.2" text-anchor="middle" font-family="DejaVu Sans" font-size="18.5" fill="white">{label}</text>'
        args = ['-draw', 'circle 128,128 236,128', '-fill', 'white', '-stroke', 'none', '-font', 'DejaVu-Sans', '-pointsize', '148', '-gravity', 'Center', '-annotate', '+0+0', label]
    (folder / (stem + '.svg')).write_text(f'<svg xmlns="http://www.w3.org/2000/svg" width="32" height="32" viewBox="0 0 32 32">{body}</svg>\n')
    subprocess.run([convert, '-size', '256x256', 'xc:none', '-fill', '#252525', '-stroke', '#f2f2f2', '-strokewidth', '8'] + args + ['-filter', 'Lanczos', '-resize', '32x32', 'PNG32:' + str(png)], check=True)
    subprocess.run([convert, str(png), '-define', 'dds:compression=dxt5', '-define', 'dds:mipmaps=2', str(dds)], check=True)
    data = dds.read_bytes()
    if data[:4] != b'DDS ' or data[84:88] != b'DXT5' or struct.unpack_from('<II', data, 12) != (32, 32) or struct.unpack_from('<I', data, 28)[0] != 3 or len(data) != 128 + 1344:
        raise ValueError('Require the exact existing 32x32/16x16/8x8 DXT5 chain')
    return data[128:]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--icons', type=Path, required=True)
    parser.add_argument('--report', type=Path, required=True)
    args = parser.parse_args()
    original = args.baseline.read_bytes()
    if digest(original) != BASELINE_SHA256:
        raise ValueError('Require the original supplied FONT.xmf; refusing another asset version')
    convert = shutil.which('convert')
    if not convert:
        raise RuntimeError('ImageMagick convert is required to build the vector UI assets')
    args.icons.mkdir(parents=True, exist_ok=True)
    result = bytearray(original)
    layout = resources(original)
    patches = []
    allowed = set()
    for name, label in LABELS.items():
        info = layout[name]
        if (info['width'], info['height'], info['mips'], info['bytes']) != (32, 32, 3, 1344):
            raise ValueError('Unexpected button texture dimensions or mip allocation')
        payload = make_icon(label, args.icons, convert)
        offset = info['offset']
        result[offset:offset + len(payload)] = payload
        allowed.update(range(offset, offset + len(payload)))
        patches.append({'resource': name, 'displayed_symbol': label, **info, 'new_mips_sha256': digest(payload)})
    changed = [i for i, (a, b) in enumerate(zip(original, result)) if a != b]
    if not set(changed) <= allowed or len(original) != len(result):
        raise ValueError('Change outside button mip data')
    if resources(result) != layout:
        raise ValueError('Texture resource layout changed')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(result)
    report = {'release': 'r20 Switch control artwork', 'baseline_font_sha256': digest(original), 'font_sha256': digest(result),
              'font_bytes': len(result), 'changed_bytes': len(changed), 'updated_resources': patches,
              'all_headers_and_offsets_identical': True, 'format_dimensions_mips_and_length_identical': True,
              'FONT_FONG_INFI_SPLR_pixels_identical': True, 'changes_confined_to_five_control_mip_chains': True,
              'new_runtime_code_or_per_frame_work': False, 'switch_hardware_tested': False}
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
