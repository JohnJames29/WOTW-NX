"""Proof-descriptor overflow must never manufacture x87 exactness/range facts.

Compare dense squaring islands to the preserved r27 implementation. Baseline
findings are recorded separately; every candidate case must match the reference
in complete CPU/FPU/RAM, fault/retirement and host FP state. No timing claim.
"""
import argparse
import hashlib
import json
import struct
from pathlib import Path
from jit_workload_tests import setup
from locked60_f32_sum_tests import PREFIX, execute


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ['reference', 'baseline', 'candidate', 'report']:
        p.add_argument('--' + name, type=Path, required=True)
    a = p.parse_args()
    engines = [setup(f) for f in [a.reference, a.baseline, a.candidate]]
    for e in engines:e.uc.hook_del(e.counter_hook)
    cases = 0;baseline_mismatches = [];digest = hashlib.sha256()
    rows = []
    for bits in [0x3f800001, 0x3f7fffff, 0xbf800001, 0xbf7fffff, 0, 0x80000000, 0x3f800000, 0xbf800000]:
        for n in [1, 20, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 40, 47, 55, 60, 63]:
            code = PREFIX + bytes.fromhex('d906') + bytes.fromhex('d8c8') * n + bytes.fromhex('dfe0 dd1f c3')
            for sw in [0, 0x20, 0x200, 0x220]:
                states = [execute(e, code, struct.pack('<I', bits), sw=sw) for e in engines]
                ref, base, cand = [x[:4] for x in states]
                assert cand == ref, (hex(bits), n, sw, 'candidate diverges from preserved r27',
                                    [[i for i,(x,y) in enumerate(zip(ref[0],t[0])) if x!=y] for t in [base,cand]])
                cases += 1;digest.update(cand[0]);digest.update(cand[1]);digest.update(hashlib.sha256(cand[2]).digest())
                if base != ref:
                    row = {'bits': hex(bits), 'squarings': n, 'initial_sw': hex(sw),
                           'reference_status': hex(struct.unpack_from('<I', ref[0], 0)[0] & 65535),
                           'baseline_status': hex(struct.unpack_from('<I', base[0], 0)[0] & 65535),
                           'candidate_status': hex(struct.unpack_from('<I', cand[0], 0)[0] & 65535),
                           'baseline_cpu_byte_offsets_different': [i for i,(x,y) in enumerate(zip(ref[0],base[0])) if x!=y]}
                    baseline_mismatches.append(row)
    for bits in [0x3f800001, 0x3f7fffff]:
        code = PREFIX + bytes.fromhex('d906') + bytes.fromhex('d8c8') * 33 + bytes.fromhex('dfe0 dd1f c3')
        for budget in [1, 4, 8, 16, 32, 64, 128]:
            states = [execute(e, code, struct.pack('<I', bits), budget=budget) for e in engines]
            assert states[0][:4] == states[2][:4], (hex(bits), budget, 'partial retirement')
            cases += 1;digest.update(states[2][0]);digest.update(states[2][1])
    result = {'passed': True, 'cases': cases, 'baseline_mismatch_cases': baseline_mismatches,
              'baseline_mismatch_count': len(baseline_mismatches), 'state_sha256': digest.hexdigest(),
              'reference_elf_sha256': hashlib.sha256(a.reference.read_bytes()).hexdigest(),
              'baseline_elf_sha256': hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
              'candidate_elf_sha256': hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
              'harness_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
              'scope': __doc__, 'switch_performance_measured': False}
    a.report.write_text(json.dumps(result, indent=2) + '\n');print(json.dumps(result), flush=True)


if __name__ == '__main__':main()
