#!/usr/bin/env python3
"""Execute the shipped AArch64 input translator in Unicorn (CPU only)."""
import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM
from unicorn.arm64_const import UC_ARM64_REG_SP, UC_ARM64_REG_X19, UC_ARM64_REG_X23, UC_ARM64_REG_X3

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from runtime_controls import mapped_runtime, runtime_style, FACE_PATCHES, PROGRAM_SIZE


def expected_state(mask, style, axes):
    digital = sum(output for bit, output in ((13,1),(15,2),(12,4),(14,8),
                                             (10,16),(11,32),(4,64),(5,128)) if mask & (1 << bit))
    face = (0,1,2,3) if style == 'switch' else (1,0,3,2)
    analog = bytes(255 if mask & (1 << bit) else 0 for bit in face + (7,6,8,9))
    sticks = struct.pack('<4H', *(axis & 65535 for axis in axes))
    return struct.pack('<H', digital) + analog + sticks + b'\0\0'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runtime', type=Path, required=True)
    args = parser.parse_args()
    original = args.runtime.read_bytes()
    ps2 = mapped_runtime(original, 'ps2')
    switch = mapped_runtime(original, 'switch')
    assert mapped_runtime(switch, 'ps2') == ps2
    allowed = {offset + i for offset, _, _ in FACE_PATCHES for i in range(4)}
    changed = [i for i, (a,b) in enumerate(zip(ps2, switch)) if a != b]
    assert changed and set(changed) <= allowed and ps2[PROGRAM_SIZE:] == switch[PROGRAM_SIZE:]
    cases = 0
    for style, binary in (('ps2', ps2), ('switch', switch)):
        uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        uc.mem_map(0, 0x2000000)
        uc.mem_write(0, binary[:PROGRAM_SIZE])
        uc.mem_map(0x4000000, 0x10000)
        stack = 0x4008000
        previous = [None] * 4
        packets = [0] * 4
        for port in range(4):
            axes = (-32768 + port, 32767 - port, -12345 + port, 23456 - port)
            pad = 0x6CC9F8 + port * 56
            uc.mem_write(pad + 32, struct.pack('<4i', *axes))
            for mask in range(65536):
                uc.mem_write(pad + 16, struct.pack('<Q', mask))
                uc.reg_write(UC_ARM64_REG_SP, stack)
                uc.reg_write(UC_ARM64_REG_X19, port)
                uc.reg_write(UC_ARM64_REG_X23, port)
                uc.reg_write(UC_ARM64_REG_X3, 0x10000000)
                # Enter after controller polling; stop immediately before the guest-memory lookup.
                uc.emu_start(0x17C38, 0x17DB0, count=150)
                result = bytes(uc.mem_read(stack + 0x1A0, 24))
                state = expected_state(mask, style, axes)
                if previous[port] != state:
                    packets[port] += 1
                    previous[port] = state
                assert result == struct.pack('<I', packets[port]) + state, (style, port, mask, result.hex())
                cases += 1
            # Identical states keep packet numbers; another controller's history stays separate.
            uc.reg_write(UC_ARM64_REG_X19, port)
            uc.reg_write(UC_ARM64_REG_X23, port)
            uc.reg_write(UC_ARM64_REG_X3, 0x10000000)
            uc.emu_start(0x17C38, 0x17DB0, count=150)
            assert bytes(uc.mem_read(stack + 0x1A0, 24)) == struct.pack('<I', packets[port]) + previous[port]
        print('PASS:', style, 'all 65,536 button combinations on each of four controller slots', flush=True)
    report = {'passed': True, 'actual_shipped_aarch64_input_code_executed': True,
              'emulator': 'Unicorn CPU emulator', 'button_states_tested': cases,
              'controller_slots': 4, 'button_masks_per_controller_per_style': 65536,
              'digital_shoulders_sticks_packet_counters_verified': True,
              'switch_face_channels': ['A','B','X','Y'], 'ps2_face_channels': ['B','A','Y','X'],
              'input_instructions_changed': len(FACE_PATCHES), 'program_bytes_changed': len(changed),
              'changed_offsets_hex': [hex(i) for i in changed],
              'launcher_assets_preserved': True, 'switch_program_rebuilt': False,
              'switch_program_sha256': hashlib.sha256(switch[:PROGRAM_SIZE]).hexdigest(),
              'ps2_program_sha256': hashlib.sha256(ps2[:PROGRAM_SIZE]).hexdigest(),
              'switch_hardware_tested': False, 'game_boot_or_fps_tested': False}
    (ROOT / 'validation/runtime_controls_tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print('PASS: only four face-input instructions change; both directions restore exact program bytes.')


if __name__ == '__main__':
    main()
