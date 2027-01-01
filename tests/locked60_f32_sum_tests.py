"""Exact original-F32 sums: production FPU differential and Fraction oracle.

Tests original add/sub/reverse-sub through the production JIT, full FNSAVE state,
all guest RAM, fault/retirement results and host FPCR/FPSR. No Switch timing claim.
"""
import argparse
import hashlib
import json
import random
import struct
from fractions import Fraction
from pathlib import Path
from jit_workload_tests import setup
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_X8, UC_ARM64_REG_FPCR, UC_ARM64_REG_FPSR


PREFIX = bytes.fromhex('d9e8 ddd8 90')
BODIES = {'add': 'd906 d84604', 'sub': 'd906 d86604', 'reverse_sub': 'd906 d86e04'}


def program(kind, observed):
    # The arithmetic C1 is consumed before the store only in the observed form.
    tail = 'dfe0 dd1f' if observed else 'dd1f dfe0'
    return PREFIX + bytes.fromhex(BODIES[kind] + ' ' + tail + ' c3')


def execute(e, code, source, cw=0x027f, sw=0, budget=10000,
            source_ea=0x30000, dest_ea=0x40000, fpcr=0, fpsr=0,
            invalidate=True, count=False):
    u = e.uc
    e.call(e.symbol('GuestMemoryClearFault'))
    e.call(e.BASE + e.symbols['_ZN2tj6engine22X87FastInvalidateImageEPKh'][0], e.CPU + 40)
    if invalidate:
        u.mem_write(e.RAM, code)
        e.call(e.symbol('EngineInvalidateCode'), 0x10000, len(code))
    cpu = bytearray(276)
    struct.pack_into('<10I', cpu, 0, 0, 0, 0, 0, 0x1f0000, 0, source_ea, dest_ea, 0x10000, 0xfffff72b)
    struct.pack_into('<HHHHH', cpu, 40, cw, 0, sw, 0, 0xffff)
    u.mem_write(e.CPU, bytes(cpu))
    u.mem_write(e.RAM + 0x20000, source.ljust(256, b'\0'))
    u.mem_write(e.RAM + 0x30000, b'\xaa' * 256)
    u.mem_write(e.RAM + 0x1e0000, struct.pack('<I', 0x18000))
    u.reg_write(UC_ARM64_REG_FPCR, fpcr)
    u.reg_write(UC_ARM64_REG_FPSR, fpsr)
    u.reg_write(UC_ARM64_REG_X8, e.CPU + 0x2000)
    hook = u.hook_add(UC_HOOK_CODE, e._instruction) if count else None
    e.call(e.BASE + e.symbols['_ZN2tj6engine3RunERNS0_8CpuStateEjm'][0], e.CPU, 0x18000, budget)
    instructions = e.count
    if hook is not None:
        u.hook_del(hook)
    host_fp = (u.reg_read(UC_ARM64_REG_FPCR), u.reg_read(UC_ARM64_REG_FPSR))
    result = bytes(u.mem_read(e.CPU + 0x2000, 24))
    e.call(e.BASE + e.symbols['_ZN2tj6engine17X87FastFlushImageEPh'][0], e.CPU + 40)
    state = bytes(u.mem_read(e.CPU, 276))
    ram = bytes(u.mem_read(e.RAM, 0x200000))
    return state, result, ram, host_fp, instructions


def oracle(kind, aa, bb):
    a, b = [struct.unpack('<f', struct.pack('<I', v))[0] for v in [aa, bb]]
    exact = Fraction.from_float(a) + Fraction.from_float(b) if kind == 'add' else \
        Fraction.from_float(a) - Fraction.from_float(b) if kind == 'sub' else Fraction.from_float(b) - Fraction.from_float(a)
    rounded = a + b if kind == 'add' else a - b if kind == 'sub' else b - a
    rounded_fraction = Fraction.from_float(rounded)
    return rounded, exact != rounded_fraction, abs(rounded_fraction) > abs(exact)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ['baseline', 'candidate', 'report']:
        p.add_argument('--' + name, type=Path, required=True)
    p.add_argument('--quick', action='store_true', help='Representative counts and compact boundaries before expensive full validation')
    a = p.parse_args()
    old, new = setup(a.baseline), setup(a.candidate)
    for e in [old, new]:
        e.uc.hook_del(e.counter_hook)
    cases = oracle_cases = 0
    digest = hashlib.sha256()
    groups = {}
    rows = []

    def compare(group, code, source, independent=None, **kw):
        nonlocal cases, oracle_cases
        x = execute(old, code, source, **kw)
        y = execute(new, code, source, **kw)
        assert x[:4] == y[:4], (cases, group, code.hex(), source.hex(), kw, 'CPU/FPU/allRAM/fault/retirement/hostFP')
        if independent:
            kind, aa, bb, observed = independent
            rounded, inexact, up = oracle(kind, aa, bb)
            assert y[2][0x30000:0x30008] == struct.pack('<d', rounded), ('exact rational result', kind, hex(aa), hex(bb))
            status = struct.unpack_from('<I', y[0], 0)[0] & 0xffff
            assert bool(status & 0x20) == (bool(kw.get('sw', 0) & 0x20) or inexact), ('PE', kind, hex(aa), hex(bb), hex(status), inexact)
            assert bool(status & 0x200) == (up if observed else False), ('C1', kind, hex(aa), hex(bb), hex(status), up, observed)
            oracle_cases += 1
        cases += 1
        groups[group] = groups.get(group, 0) + 1
        digest.update(y[0]);digest.update(y[1]);digest.update(hashlib.sha256(y[2]).digest())
        return x[4], y[4]

    # Explicit normal-F32 exponent distances include both signs, zero handling,
    # cancellation and the sufficient (not necessary)28-bit boundary.
    pairs = [(0, 0), (0x80000000, 0x80000000), (0, 0x80000000),
             (0, 0x3f800001), (0x80000000, 0xbf800001)]
    for ea in ([127] if a.quick else [1, 2, 64, 100, 127, 200, 253, 254]):
        for delta in [-29, -28, -27, 0, 27, 28, 29]:
            eb = ea + delta
            if not 1 <= eb <= 254:
                continue
            for mantissa_a, mantissa_b in [(0, 1), (1, 0x7fffff), (0x7fffff, 0x7fffff)]:
                for sign in [0, 0x80000000]:
                    pairs.append((ea << 23 | mantissa_a, sign | eb << 23 | mantissa_b))
    rng = random.Random(0x16f32053)
    if not a.quick:
        for unused in range(128):
            ea = rng.randrange(1, 255);eb = max(1, min(254, ea + rng.choice([-30, -29, -28, -1, 0, 1, 28, 29, 30])))
            pairs.append((ea << 23 | rng.getrandbits(23) | rng.randrange(2) << 31,
                          eb << 23 | rng.getrandbits(23) | rng.randrange(2) << 31))
    for kind in BODIES:
        for observed in [False, True]:
            code = program(kind, observed)
            for aa, bb in pairs:
                for sw in ([0, 0x20] if a.quick else [0, 0x20, 0x200, 0x220]):
                    compare('normal_boundaries', code, struct.pack('<II', aa, bb),
                            independent=(kind, aa, bb, observed), sw=sw)

    if not a.quick:
        exceptional = [(1, 0x3f800000), (0x7fffff, 0x800001), (0x7f800000, 0xff800000),
                       (0x7fc01234, 0x3f800000), (0x7f801234, 0x3f800000), (0xff801234, 0x7fc01234)]
        for kind in BODIES:
            for observed in [False, True]:
                code = program(kind, observed)
                for aa, bb in exceptional:
                    for sw in [0, 0x20, 0x220]:
                        compare('exceptional_fallback', code, struct.pack('<II', aa, bb), sw=sw)
                source = struct.pack('<II', 0x3f800001, 0x32800001)
                for cw in [0x007f, 0x017f, 0x027f, 0x037f, 0x067f, 0x0a7f, 0x0e7f, 0x027e]:
                    for fpcr in [0, 1 << 22, 2 << 22, 3 << 22, 1 << 24, 1 << 25]:
                        compare('environment_fallback', code, source, cw=cw, fpcr=fpcr, fpsr=0x10)
                for ea in [0xffff, 0x20ffff, 0xffffffff, 0x80030000]:
                    for budget in [1, 2, 3, 4, 5, 7, 64]:
                        compare('source_fault_budget', code, source, source_ea=ea, budget=budget)
                for ea in [0xffff, 0x20ffff, 0xffffffff, 0x80040000]:
                    compare('destination_fault', code, source, dest_ea=ea)
                for budget in [1, 2, 3, 4, 5, 6, 7, 8]:
                    compare('normal_budget', code, source, budget=budget)
        # A sum is never marked as original-F32 for a subsequent arithmetic op.
        # The following extra add must retain its original residual semantics.
        chain = PREFIX + bytes.fromhex('d906 d84604 d84608 dfe0 dd1f c3')
        for vals in [(0x3f800001, 0x32800001, 0x26800001), (0x7f7fffff, 0xff7fffff, 0x00800000)]:
            compare('no_f32_result_propagation', chain, struct.pack('<3I', *vals))

    # Each workload is explicitly primed without counting, then executes warm.
    for kind in BODIES:
        for observed in [False, True]:
            code = program(kind, observed)
            for label, aa, bb in [('inside28', 0x3f800001, 0x31800001),
                                  ('outside29', 0x3f800001, 0x31000001),
                                  ('cancel', 0x3f800001, 0xbf800001), ('zero_pair', 0, 0),
                                  ('one_zero', 0, 0x3f800001)]:
                source = struct.pack('<II', aa, bb)
                for sw in [0, 0x20]:
                    compare('warm_prime', code, source, sw=sw)
                    before, after = compare('warm_count', code, source, sw=sw, invalidate=False, count=True)
                    rows.append({'kind': kind, 'c1_observed': observed, 'operands': label, 'initial_PE': bool(sw),
                                 'baseline_warm_arm64_instructions': before, 'candidate_warm_arm64_instructions': after,
                                 'saved_instructions': before - after})
    result = {'passed': True, 'cases': cases, 'independent_oracle_cases': oracle_cases,
              'groups': groups, 'warm_workloads': rows, 'state_sha256': digest.hexdigest(),
              'baseline_elf_sha256': hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
              'candidate_elf_sha256': hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
              'harness_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
              'scope': __doc__, 'quick': a.quick, 'switch_performance_measured': False}
    a.report.write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result), flush=True)


if __name__ == '__main__':
    main()
