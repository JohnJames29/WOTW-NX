"""Warm real production block links before counting arithmetic-publication work.

This isolates instruction counts from initial JIT compilation and preserves
full state, guest instruction accounting, fault and floating point checks.
"""
import argparse
import hashlib
import json
import struct
from pathlib import Path
from polish_cpu_tests import Runner


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ['baseline', 'candidate', 'report']:
        p.add_argument('--' + name, type=Path, required=True)
    a = p.parse_args()
    old, new = Runner(a.baseline), Runner(a.candidate)
    rows = []
    for name, body in [('add_dec_linked', bytes.fromhex('83c001 49 75fa')),
                       ('status_test_dec_linked', bytes.fromhex('f6c441 49 75fa'))]:
        for e in [old, new]:
            e.code(body, jump_stop=True)
        for iterations in [1, 32, 1024]:
            kw = {'gprs': {0: 0x7fffffff, 1: iterations}, 'eflags': 0xffffffff, 'budget': 100000}
            # Counting starts only after both production engines have executed
            # this exact code and established their real blocks and links.
            assert old.execute(**kw)[0] == new.execute(**kw)[0]
            x = old.execute(count=True, **kw)
            y = new.execute(count=True, **kw)
            assert x[0] == y[0], (name, iterations, 'full state')
            assert struct.unpack_from('<I', y[0], 4)[0] == 0
            if name == 'add_dec_linked':
                assert struct.unpack_from('<I', y[0], 0)[0] == 0x7fffffff + iterations
            assert y[1] <= x[1], (name, iterations, 'instruction-count regression')
            rows.append({'workload': name, 'iterations': iterations,
                         'baseline_warm_arm64_instructions': x[1],
                         'candidate_warm_arm64_instructions': y[1],
                         'saved_instructions': x[1] - y[1],
                         'guest_steps': struct.unpack_from('<Q', y[0], 292)[0]})
    result = {'passed': True, 'cases': len(rows), 'workloads': rows,
              'baseline_elf_sha256': hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
              'candidate_elf_sha256': hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
              'harness_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
              'scope': __doc__, 'switch_performance_measured': False}
    a.report.write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result), flush=True)


if __name__ == '__main__':
    main()
