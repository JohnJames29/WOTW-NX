#!/usr/bin/env python3
"""Apply matching controls and prompts to the working Switch release."""
import argparse
import hashlib
import json
import os
import struct
import tempfile
from pathlib import Path
from runtime_controls import mapped_runtime, runtime_style
from platform_wording import platform_wording

ORIGINAL_XBE_SHA = 'af24eb1094ea69e66ae256d3da5f53f314109533f5f117e764311afb5970d7c9'
LEGACY_PS2_XBE_SHA = '597940d7fb2f003d24dc46a1b56d2d577e5fb0f94c5002d97d5e5704ea9db412'
OLD_PS2_XBE_SHA = '757717d75367a4a6bd145902c98c56e971ebd1db9ec4d6bf901730d36bba8745'
LEGACY_SWITCH_XBE_SHA = '757717d75367a4a6bd145902c98c56e971ebd1db9ec4d6bf901730d36bba8745'
OLD_SWITCH_XBE_SHA = '681b99b19240f2992a10eee20d8338a25c571fd07f9996fa7239b6a56a53b008'
PS2_XBE_SHA = '2959b19e35f924335ea881704d4dabb8c5a82ed71f849557ca4c75720642ab7c'
SWITCH_XBE_SHA = '629f51c06d1c3a30ae5966641c1b2b67ede48e04c981efcd60a38667050730a2'
ORIGINAL_FONT_SHA = '7888a1b49eccd1c2ee7f45ec7759b8f3bb443b4e21be1710254b10c6cb383489'
SWITCH_FONT_SHA = 'e0fe9ff4aed21a26cd37c32c9b0657b82b74aa190ca02057f4fe1bdf3c97606e'
TABLE, STRIDE, RECORDS = 0x1072F2, 255, 227
PLUS_RECORDS = (0, 110, 132, 144, 175, 180)
NAME_PATCHES = (
    (0xDD844, b'BUTC\0', b'BUTX\0'),
    (0xDD84C, b'BUTS\0', b'BUTT\0'),
    (0xDD854, b'BUTX\0', b'BUTC\0'),
    (0xDD85C, b'BUTT\0', b'BUTS\0'),
)
CONTROL_DDS = {'BUTX': 'A.dds', 'BUTC': 'B.dds', 'BUTS': 'X.dds', 'BUTT': 'Y.dds', 'DPAD': 'DPAD.dds'}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def plus_wording(data, reverse=False):
    result = bytearray(data)
    changed = 0
    for language in range(6):
        for record in PLUS_RECORDS:
            offset = TABLE + (language * RECORDS + record) * STRIDE
            text = data[offset:offset + STRIDE].split(b'\0', 1)[0]
            needle, replacement = (b'+', b'START') if reverse else (b'START', b'+')
            if text.startswith(b'TEMP ') or needle not in text:
                continue
            text = text.replace(needle, replacement)
            if len(text) >= STRIDE:
                raise ValueError('Unexpected message size.')
            result[offset:offset + STRIDE] = text.ljust(STRIDE, b'\0')
            changed += 1
    if changed != 30:
        raise ValueError('Unexpected localized message revision.')
    return bytes(result)


def original_xbe(data):
    sha = digest(data)
    if sha == ORIGINAL_XBE_SHA:
        return data
    if sha not in (LEGACY_PS2_XBE_SHA, OLD_PS2_XBE_SHA, OLD_SWITCH_XBE_SHA, PS2_XBE_SHA, SWITCH_XBE_SHA):
        raise ValueError('Unsupported default.xbe. Use the matching original Xbox revision; see SUPPORTED_FILES.md.')
    if sha in (PS2_XBE_SHA, SWITCH_XBE_SHA):
        data = platform_wording(data, reverse=True)
    if sha != LEGACY_PS2_XBE_SHA:
        data = plus_wording(data, reverse=True)
    result = bytearray(data)
    if sha in (LEGACY_PS2_XBE_SHA, OLD_PS2_XBE_SHA, PS2_XBE_SHA):
        for offset, old, new in NAME_PATCHES:
            if result[offset:offset + len(new)] != new:
                raise ValueError('Unexpected button lookup names.')
            result[offset:offset + len(old)] = old
    if digest(result) != ORIGINAL_XBE_SHA:
        raise ValueError('Could not restore the matching original XBE.')
    return bytes(result)


def patched_xbe(original, style):
    if digest(original) != ORIGINAL_XBE_SHA:
        raise ValueError('Original executable checksum mismatch.')
    result = bytearray(original)
    if style == 'ps2':
        for offset, old, new in NAME_PATCHES:
            if result[offset:offset + len(old)] != old:
                raise ValueError('Unexpected original button lookup names.')
            result[offset:offset + len(new)] = new
    if style not in ('ps2', 'switch'):
        raise ValueError('Choose ps2 or switch.')
    data = platform_wording(plus_wording(bytes(result)))
    expected = SWITCH_XBE_SHA if style == 'switch' else PS2_XBE_SHA
    if digest(data) != expected:
        raise ValueError('Patched executable checksum mismatch.')
    return data


def switch_font(original, asset_directory):
    if digest(original) != ORIGINAL_FONT_SHA:
        raise ValueError('FONT.xmf checksum mismatch. Use the matching original Xbox font.')
    result = bytearray(original)
    count = struct.unpack_from('<I', original, 12)[0]
    tx = 56 + struct.unpack_from('<I', original, 36)[0]
    ids = tx + struct.unpack_from('<I', original, 40)[0]
    pixels = ids + 4 + count * 8
    if original[:4] != b'XMF1' or original[tx:tx + 4] != b'TXMF' or original[pixels:pixels + 4] != b'FXMF':
        raise ValueError('Unexpected XMF structure.')
    changed = set()
    for i in range(count):
        entry = tx + 4 + i * 16
        name = original[entry + 12:entry + 16].decode('ascii')
        if name not in CONTROL_DDS:
            continue
        header = tx + struct.unpack_from('<I', original, entry + 4)[0]
        offset = pixels + struct.unpack_from('<I', original, header + 4)[0]
        format_word = struct.unpack_from('<I', original, header + 12)[0]
        if ((format_word >> 8) & 255, (format_word >> 16) & 15,
            (format_word >> 20) & 15, (format_word >> 24) & 15) != (15, 3, 5, 5):
            raise ValueError('Unexpected control texture format.')
        dds = (asset_directory / CONTROL_DDS[name]).read_bytes()
        if len(dds) != 1472 or dds[:4] != b'DDS ' or dds[84:88] != b'DXT5':
            raise ValueError('Control artwork file is missing or damaged.')
        if struct.unpack_from('<II', dds, 12) != (32, 32) or struct.unpack_from('<I', dds, 28)[0] != 3:
            raise ValueError('Unexpected artwork dimensions.')
        result[offset:offset + 1344] = dds[128:]
        changed.add(name)
    if changed != set(CONTROL_DDS) or digest(result) != SWITCH_FONT_SHA:
        raise ValueError('Patched font checksum mismatch.')
    return bytes(result)


def atomic_write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(prefix=path.name + '.', dir=path.parent, delete=False) as handle:
            temporary = Path(handle.name)
            handle.write(data)
            handle.flush()
            os.fsync(handle.fileno())
        temporary.replace(path)
    finally:
        if temporary is not None and temporary.exists():
            temporary.unlink()


def prepare(folder, style, asset_directory, verify_only=False):
    if style not in ('ps2', 'switch'):
        raise ValueError('Choose ps2 or switch.')
    xbe_path = folder / 'default.xbe'
    font_path = folder / 'game/GFX/SFX/FONT.xmf'
    nro_path = folder / 'wotw_nx.nro'
    if not nro_path.exists():
        nro_path = folder / 'WOTW-NX-v0.80.0.nro'
    # Retain in-place control mapping for previously prepared installations.
    if not nro_path.exists():
        nro_path = folder / 'wotw_switch_full_r16.nro'
    if not xbe_path.is_file() or not font_path.is_file() or not nro_path.is_file():
        raise ValueError('Place your own default.xbe beside the NRO and your game files in game/, then run setup again.')
    current_xbe = xbe_path.read_bytes()
    current_font = font_path.read_bytes()
    current_nro = nro_path.read_bytes()
    result_nro = mapped_runtime(current_nro, style)
    original = original_xbe(current_xbe)
    result_xbe = patched_xbe(original, style)
    backup_xbe = folder / '.wotw-originals/default.xbe'
    backup_font = folder / '.wotw-originals/FONT.xmf'
    backup_nro = folder / '.wotw-originals/runtime-ps2.nro'
    if backup_nro.exists() and runtime_style(backup_nro.read_bytes()) != 'ps2':
        raise ValueError('The runtime backup is damaged. Extract the complete player ZIP again.')
    if backup_xbe.exists() and digest(backup_xbe.read_bytes()) != ORIGINAL_XBE_SHA:
        raise ValueError('The existing original-XBE backup is damaged; restore it from your own game copy.')
    if backup_font.exists() and digest(backup_font.read_bytes()) != ORIGINAL_FONT_SHA:
        raise ValueError('The existing original-font backup is damaged; restore it from your own game copy.')
    font_sha = digest(current_font)
    font_original = current_font if font_sha == ORIGINAL_FONT_SHA else None
    if font_original is None and backup_font.exists():
        font_original = backup_font.read_bytes()
    if font_sha not in (ORIGINAL_FONT_SHA, SWITCH_FONT_SHA):
        raise ValueError('Unsupported FONT.xmf. Use the matching original Xbox font; see SUPPORTED_FILES.md.')
    if font_original is not None:
        result_font = switch_font(font_original, asset_directory)
    else:
        result_font = current_font
    report = {'style': style, 'xbe_sha256': digest(result_xbe), 'font_sha256': digest(result_font),
              'nro_sha256': digest(result_nro), 'verified': True, 'files_written': not verify_only}
    # Validate every input/output before creating backups or modifying either file.
    if verify_only:
        return report
    if not backup_xbe.exists():
        atomic_write(backup_xbe, original)
    if font_original is not None and not backup_font.exists():
        atomic_write(backup_font, font_original)
    if not backup_nro.exists():
        atomic_write(backup_nro, mapped_runtime(current_nro, 'ps2'))
    config_path = folder / 'control_style.json'
    current_config = config_path.read_bytes() if config_path.exists() else None
    changes = [(xbe_path, current_xbe, result_xbe), (font_path, current_font, result_font),
               (nro_path, current_nro, result_nro),
               (config_path, current_config, (json.dumps({'style': style})+'\n').encode())]
    if any((path.read_bytes() if path.exists() else None) != before for path, before, after in changes):
        raise ValueError('A file changed during setup. Close other programs and try again.')
    written = []
    try:
        for path, before, after in changes:
            if before != after:
                atomic_write(path, after)
                written.append((path, before))
    except OSError:
        for path, before in reversed(written):
            if before is None:
                path.unlink(missing_ok=True)
            else:
                atomic_write(path, before)
        raise
    return report


def main():
    here = Path(__file__).resolve().parent
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game-dir', type=Path, default=here)
    parser.add_argument('--style', choices=('ps2', 'switch'))
    parser.add_argument('--verify-only', action='store_true')
    args = parser.parse_args()
    style = args.style
    if style is None:
        config = here / 'control_style.json'
        if not config.is_file():
            parser.error('Use --style ps2 or --style switch.')
        style = json.loads(config.read_text())['style']
    try:
        report = prepare(args.game_dir.resolve(), style, here / 'assets/switch_controls', args.verify_only)
    except (OSError, ValueError, KeyError, struct.error) as error:
        print('Setup failed:', error)
        return 1
    print(('Verified' if args.verify_only else 'Prepared') + ' ' + style + ' controls and prompts.')
    print(('A selects; B goes back.' if style == 'switch' else 'B selects; A goes back.') +
          ' Settings, saves and other assets are preserved.')
    print('Original file backups are kept in .wotw-originals when available.')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
