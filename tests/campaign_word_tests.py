"""Compare native word ALU and RMW paths with r26's actual C++ flag helpers."""
import argparse
import hashlib
import json
import random
import struct
from pathlib import Path
from polish_cpu_tests import Runner


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ['baseline', 'candidate', 'report']:
        p.add_argument('--' + name, type=Path, required=True)
    a = p.parse_args()
    old, new = Runner(a.baseline), Runner(a.candidate)
    cases, digest, rows = 0, hashlib.sha256(), []
    values = [0, 1, 2, 7, 8, 15, 16, 31, 0x7f, 0x80, 0xff, 0x100,
              0x7ffe, 0x7fff, 0x8000, 0x8001, 0xfffe, 0xffff]

    def code(body):
        old.code(body, jump_stop=True)
        new.code(body, jump_stop=True)

    def compare(**kw):
        nonlocal cases
        x, y = old.execute(**kw), new.execute(**kw)
        assert x[0] == y[0], (cases, kw, x[0].hex(), y[0].hex())
        cases += 1
        digest.update(y[0])
        return x[1], y[1]

    for op in range(8):
        for direction in [0, 2]:
            code(bytes([0x66, 0x01 + op * 8 + direction, 0xc8 if direction == 0 else 0xc1]))
            for x in values:
                for y in values:
                    for cf in [0, 1]:
                        compare(gprs={0: 0xa5a50000 | x, 1: 0x5a5a0000 | y}, eflags=0xfffff7fe | cf)
        for immediate in values:
            for encoding in ['accumulator', 'modrm']:
                body = (bytes([0x66, 0x05 + op * 8]) if encoding == 'accumulator'
                        else bytes([0x66, 0x81, 0xc0 | (op << 3)])) + struct.pack('<H', immediate)
                code(body)
                for x in values:
                    for cf in [0, 1]:
                        compare(gprs={0: 0x76540000 | x}, eflags=0xabcdf7fe | cf)
        # Repeated full-width word results and flags must remain observable.
        body = bytes([0x66, 0x01 + op * 8, 0xc8]) * 32 + b'\x9c\x5a'
        code(body)
        compare(gprs={0: 0x12347fff, 1: 0x56780001})
        x, y = compare(gprs={0: 0x12347fff, 1: 0x56780001}, count=True)
        rows.append({'workload': 'word_alu_32', 'op': op,
                     'baseline_arm64_instructions': x, 'candidate_arm64_instructions': y})
    for body in [b'\x66\x40', b'\x66\x48', b'\x66\x85\xc8', b'\x66\xa9\xff\x80',
                 b'\x66\xf7\xc0\xff\x00']:
        code(body)
        for x in values:
            for y in values:
                for cf in [0, 1]:
                    compare(gprs={0: 0xffff0000 | x, 1: 0xeeee0000 | y}, eflags=0xaffefffe | cf)
    # Guest memory faults, aliases, unaligned words, register-source and immediate
    # RMW forms. The shared bounds and both SMC checks are still executed.
    addresses = [0xffff, 0x30000, 0x30001, 0x3003f, 0x20fffe,
                 0x20ffff, 0x210000, 0x80030000, 0xffffffff]
    for prefix in [b'', b'\x66']:
        for op in range(8):
            for mode in ['memory_left', 'memory_right', 'immediate']:
                if mode == 'immediate':
                    body = prefix + bytes([0x81 if prefix else 0x80, 0x06 | (op << 3)])
                    body += b'\xff\x7f' if prefix else b'\x7f'
                else:
                    body = prefix + bytes([(1 if prefix else 0) + op * 8 + (2 if mode == 'memory_right' else 0),
                                           0x0e if mode == 'memory_left' else 0x06])
                code(b'\x90' + body)
                for address in addresses:
                    for value in values:
                        for cf in [0, 1]:
                            compare(ea=address, gprs={1: 0xffee0000 | value}, eflags=0xafaf0ffe | cf)
    # Exercise resident x87 values across the now call-free word operation.
    for middle in [b'\x66\x01\xc8', b'\x66\x11\xc8', b'\x66\x85\xc8', b'\x66\x40']:
        code(bytes.fromhex('d906 d80e') + middle + bytes.fromhex('d806 d91f'))
        for seed in range(16):
            compare(seed=seed)
    report = {'passed': True, 'cases': cases, 'all_checked_state_memory_faults_fp_and_retirement_equal': True,
              'workloads': rows, 'result_sha256': digest.hexdigest(),
              'baseline_elf_sha256': hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
              'candidate_elf_sha256': hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
              'switch_performance_measured': False,
              'limits': 'Exact r26 helper differential on controlled states, not a frame replay or cycle model.'}
    a.report.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report), flush=True)


if __name__ == '__main__':
    main()
