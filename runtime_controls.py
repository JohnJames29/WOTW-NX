"""Verified reversible face-button selection for current and retained runtimes."""
import hashlib
import json
import struct
from pathlib import Path

PROFILES=json.loads((Path(__file__).resolve().parent/'assets/runtime_profiles.json').read_text())
PROGRAM_SIZE=PROFILES[0]['size']
PS2_PROGRAM_SHA=PROFILES[0]['ps2_sha']
SWITCH_PROGRAM_SHA=PROFILES[0]['switch_sha']
FACE_PATCHES=tuple(tuple(row) for row in PROFILES[0]['patches'])


def _profile(data):
    if len(data)<0x80 or data[0x10:0x14]!=b'NRO0':
        raise ValueError('The NRO is missing or damaged. Extract the complete release again.')
    size=struct.unpack_from('<I',data,0x18)[0]
    if size+56>len(data):raise ValueError('The NRO is incomplete.')
    sha=hashlib.sha256(data[:size]).hexdigest()
    for profile in PROFILES:
        if profile['size']==size:
            for style in ('ps2','switch'):
                if sha==profile[style+'_sha']:return profile,style
    raise ValueError('Unsupported or modified NRO. Use the complete verified release.')


def runtime_style(data):return _profile(data)[1]


def mapped_runtime(data, style):
    if style not in ('ps2', 'switch'):
        raise ValueError('Choose ps2 or switch.')
    profile,current = _profile(data)
    result = bytearray(data)
    for offset, ps2, switch in profile['patches']:
        expected = ps2 if current == 'ps2' else switch
        if struct.unpack_from('<I', result, offset)[0] != expected:
            raise ValueError('Unexpected controller instruction.')
        struct.pack_into('<I', result, offset, ps2 if style == 'ps2' else switch)
    if runtime_style(result) != style or result[profile['size']:] != data[profile['size']:]:
        raise ValueError('Controller patch verification failed.')
    return bytes(result)
