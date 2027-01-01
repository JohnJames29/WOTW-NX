#!/usr/bin/env python3
"""Replace launcher metadata/icon while retaining every executable program byte."""
import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from runtime_controls import PS2_PROGRAM_SHA
WORKING_PROGRAM_SHA = PS2_PROGRAM_SHA
TITLE, AUTHOR, VERSION = 'Tom and Jerry War of the Whiskers', 'Community Port', '0.81.0'


def digest(data):
    return hashlib.sha256(data).hexdigest()


def customize(data, icon, require_working=False):
    if data[0x10:0x14] != b'NRO0' or len(data) < 0x80:
        raise ValueError('Invalid NRO.')
    end = struct.unpack_from('<I', data, 0x18)[0]
    if end + 56 > len(data):
        raise ValueError('Truncated NRO assets.')
    magic, version, _, _, off, size, romoff, romsize = struct.unpack_from('<4sI6Q', data, end)
    if magic != b'ASET' or version != 0 or size != 0x4000 or romoff or romsize:
        raise ValueError('Require the expected launcher asset layout without ROMFS.')
    if off + size > len(data) - end or not icon.startswith(b'\xff\xd8') or not icon.endswith(b'\xff\xd9'):
        raise ValueError('Invalid launcher assets.')
    program = data[:end]
    if require_working and digest(program) != WORKING_PROGRAM_SHA:
        raise ValueError('Require the registered runtime program.')
    nacp = bytearray(data[end + off:end + off + size])
    for language in range(16):
        start = language * 0x300
        for at, capacity, text in ((start, 0x200, TITLE), (start + 0x200, 0x100, AUTHOR)):
            nacp[at:at + capacity] = text.encode().ljust(capacity, b'\0')
    nacp[0x3060:0x3070] = VERSION.encode().ljust(16, b'\0')
    header = struct.pack('<4sI6Q', b'ASET', 0, 56, len(icon), 56 + len(icon), len(nacp), 0, 0)
    output = program + header + icon + nacp
    assert output[:end] == program
    return output, {'program_bytes': end, 'program_sha256': digest(program),
                    'nro_sha256': digest(output), 'nro_bytes': len(output),
                    'program_preserved_exactly': True, 'icon_sha256': digest(icon)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runtime', type=Path, required=True)
    parser.add_argument('--icon', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--require-working-program', action='store_true')
    args = parser.parse_args()
    data, info = customize(args.runtime.read_bytes(), args.icon.read_bytes(), args.require_working_program)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(data)
    print(json.dumps(info, indent=2))


if __name__ == '__main__':
    main()
