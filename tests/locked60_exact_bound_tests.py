"""Production integer-source x87 exact-bound tests and independent arithmetic.

Full guest FPU/CPU/RAM, fault/retirement and host FP state are compared. Warm
counts are controlled kernels; they are not measured gameplay time or FPS.
"""
import argparse
import hashlib
import json
import random
import struct
from fractions import Fraction
from pathlib import Path
from jit_workload_tests import setup
from locked60_f32_sum_tests import PREFIX, execute


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ['baseline', 'candidate', 'report']:
        p.add_argument('--' + name, type=Path, required=True)
    a = p.parse_args()
    old, new = setup(a.baseline), setup(a.candidate)
    for e in [old, new]:
        e.uc.hook_del(e.counter_hook)
    forms = [
        ('i32_add', 'db06 da4604', 32, 32, 'add'),
        ('i32_sub', 'db06 da6604', 32, 32, 'sub'),
        ('i32_reverse_sub', 'db06 da6e04', 32, 32, 'reverse_sub'),
        ('i16_i32_add', 'df06 da4604', 16, 32, 'add'),
        ('i16_i32_product', 'df06 da4e04', 16, 32, 'product'),
        ('i32_i16_product', 'db06 de4e04', 32, 16, 'product'),
        ('i32_i32_product_unproven', 'db06 da4e04', 32, 32, 'product'),
        ('i32_add_one', 'db06 d9e8 dec1', 32, 1, 'add'),
        ('i32_add_then_i16_product', 'db06 da4604 de4e08', 32, 32, 'chain'),
    ]
    rng = random.Random(0x16e053)
    cases = oracle_cases = 0
    digest = hashlib.sha256()
    rows = []
    groups = {}

    def compare(group, code, source, independent=None, **kw):
        nonlocal cases, oracle_cases
        x = execute(old, code, source, **kw)
        y = execute(new, code, source, **kw)
        assert x[:4] == y[:4], (cases, group, code.hex(), source.hex(), kw, 'full production state')
        if independent is not None:
            exact, observed, rounded = independent
            assert y[2][0x30000:0x30008] == struct.pack('<d', rounded), (group, exact, 'result')
            f = Fraction.from_float(rounded)
            status = struct.unpack_from('<I', y[0], 0)[0] & 65535
            assert bool(status & 0x20) == (bool(kw.get('sw', 0) & 0x20) or f != exact), (group, exact, 'PE')
            assert bool(status & 0x200) == (observed and abs(f) > abs(exact)), (group, exact, 'C1')
            oracle_cases += 1
        cases += 1;groups[group] = groups.get(group, 0) + 1
        digest.update(y[0]);digest.update(y[1]);digest.update(hashlib.sha256(y[2]).digest())
        return x[4], y[4]

    values = {16: [-32768, -32767, -1, 0, 1, 32766, 32767],
              32: [-2147483648, -2147483647, -65537, -1, 0, 1, 65537, 2147483646, 2147483647], 1: [1]}
    for name, body, abit, bbit, operation in forms:
        pairs = [(x, y) for x in values[abit] for y in values[bbit]]
        pairs += [(rng.randrange(-(1 << (abit - 1)), 1 << (abit - 1)),
                   1 if bbit == 1 else rng.randrange(-(1 << (bbit - 1)), 1 << (bbit - 1))) for unused in range(64)]
        for observed in [False, True]:
            tail = 'dfe0 dd1f c3' if observed else 'dd1f dfe0 c3'
            code = PREFIX + bytes.fromhex(body + ' ' + tail)
            for av, bv in pairs:
                source = struct.pack('<iih', av, bv, -32768)
                exact = av + bv if operation == 'add' else av - bv if operation == 'sub' else \
                    bv - av if operation == 'reverse_sub' else av * bv if operation == 'product' else (av + bv) * -32768
                # Fraction intentionally canonicalizes signed zero. Derive the
                # independent IEEE zero sign from the actual original operand
                # operations instead of converting Fraction(0) back to +0.
                rounded = float(av) + float(bv) if operation == 'add' else float(av) - float(bv) if operation == 'sub' else \
                    float(bv) - float(av) if operation == 'reverse_sub' else float(av) * float(bv) if operation == 'product' else \
                    (float(av) + float(bv)) * -32768.
                for sw in [0, 0x20, 0x200, 0x220]:
                    compare(name, code, source, independent=(Fraction(exact), observed, rounded), sw=sw)
            for cw in [0x017f, 0x027f, 0x037f, 0x067f, 0x0a7f, 0x0e7f, 0x027e]:
                compare('environment', code, struct.pack('<iih', 2147483647, -32768, 32767), cw=cw)
            for ea in [0xffff, 0x20ffff, 0xffffffff, 0x80030000]:
                for budget in [1, 3, 5, 7, 64]:
                    compare('fault_budget', code, struct.pack('<iih', 2147483647, -32768, 32767), source_ea=ea, budget=budget)
            source = struct.pack('<iih', 12345, 123, -123)
            for sw in [0, 0x20]:
                compare('warm_prime', code, source, sw=sw)
                before, after = compare('warm_count', code, source, sw=sw, invalidate=False, count=True)
                rows.append({'workload': name, 'c1_observed': observed, 'initial_PE': bool(sw),
                             'baseline_warm_arm64_instructions': before, 'candidate_warm_arm64_instructions': after,
                             'saved_instructions': before - after})
    result = {'passed': True, 'cases': cases, 'independent_oracle_cases': oracle_cases,
              'groups': groups, 'warm_workloads': rows, 'state_sha256': digest.hexdigest(),
              'baseline_elf_sha256': hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
              'candidate_elf_sha256': hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
              'harness_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
              'scope': __doc__, 'switch_performance_measured': False}
    a.report.write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result), flush=True)


if __name__ == '__main__':
    main()
