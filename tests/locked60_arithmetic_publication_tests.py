"""Independent 32-bit arithmetic flags truth plus production ARM64 differential.

All production constructors run, including the complete parity table. No timing
or gameplay frequency is inferred from these controlled guest programs.
"""
import argparse
import hashlib
import json
import random
import struct
from pathlib import Path
from polish_cpu_tests import Runner

MASK = 0xffffffff
ARITH = 0x8d5
OPS = {'add': 0, 'adc': 2, 'sbb': 3, 'sub': 5, 'cmp': 7}


def truth(name, a, b, flags):
    carry = flags & 1 if name in {'adc', 'sbb'} else 0
    sub = name in {'sub', 'cmp', 'sbb', 'dec'}
    total = a - b - carry if sub else a + b + carry
    result = total & MASK
    cf = int(total < 0) if sub else int(total > MASK)
    of = ((a ^ b) & (a ^ result) if sub else ~(a ^ b) & (a ^ result)) >> 31 & 1
    bits = cf | (int((result & 255).bit_count() % 2 == 0) << 2)
    bits |= (a ^ b ^ result) & 0x10
    bits |= (int(result == 0) << 6) | (result & 0x80000000) >> 24 | (of << 11)
    if name in {'inc', 'dec'}:
        return result, (flags & ~(ARITH & ~1)) | (bits & ~1)
    return a if name == 'cmp' else result, (flags & ~ARITH) | bits


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for n in ['baseline', 'candidate', 'report']:
        p.add_argument('--' + n, type=Path, required=True)
    a = p.parse_args()
    old, new = Runner(a.baseline), Runner(a.candidate)
    cases = oracle_cases = 0
    digest = hashlib.sha256()
    rng = random.Random(0x8d5b1f)
    values = [0, 1, 2, 7, 8, 15, 16, 127, 128, 255, 256, 0xffff,
              0x7ffffffe, 0x7fffffff, 0x80000000, 0x80000001, 0xfffffffe, MASK]
    pairs = [(x, y) for x in values for y in values]
    pairs += [(rng.getrandbits(32), rng.getrandbits(32)) for _ in range(384)]
    flags_values = [0, 1, 2, 0x8d5, 0x8d4, 0xfffff72a, MASK]
    rows = []

    def code(body):
        old.code(body, jump_stop=True)
        new.code(body, jump_stop=True)

    def check(oracle=None, **kw):
        nonlocal cases, oracle_cases
        x = old.execute(**kw)
        y = new.execute(**kw)
        assert x[0] == y[0], (cases, old.body.hex(), kw, 'full differential state')
        if oracle:
            result, flags, reg = oracle
            assert struct.unpack_from('<I', y[0], 36)[0] == flags, (
                cases, old.body.hex(), kw, 'independent EFLAGS', hex(flags), hex(struct.unpack_from('<I', y[0], 36)[0]))
            actual = struct.unpack_from('<I', y[0], 300 if reg == 'memory' else reg * 4)[0]
            assert actual == result, (cases, old.body.hex(), 'independent result', hex(result), hex(actual))
            oracle_cases += 1
        cases += 1
        digest.update(y[0])
        return x[1], y[1]

    # Every arithmetic operation gets the entire boundary pair grid plus seeded
    # full-width operands; both incoming carries and unrelated/reserved flag bits.
    for name, op in OPS.items():
        code(bytes([0x01 + op * 8, 0xc8]))  # op EAX, ECX
        for index, (av, bv) in enumerate(pairs):
            for flags in [flags_values[index % len(flags_values)], flags_values[(index + 1) % len(flags_values)]]:
                rv, fv = truth(name, av, bv, flags)
                check(oracle=(rv, fv, 0), gprs={0: av, 1: bv}, eflags=flags)

    # Every guest destination/source alias, including ESP, with a JMP stop that
    # never reads the guest stack. Same-register operands must use the same input.
    for name, op in OPS.items():
        for dst in range(8):
            for src in range(8):
                code(bytes([0x01 + op * 8, 0xc0 | src << 3 | dst]))
                for av, bv in [(0x7fffffff, 1), (0x80000000, MASK), (15, 1), (0, MASK)]:
                    if src == dst:
                        bv = av
                    for flags in [0xfffff72a, MASK]:
                        rv, fv = truth(name, av, bv, flags)
                        check(oracle=(rv, fv, dst), gprs={dst: av, src: bv}, eflags=flags)

    # EAX-special, full ModRM immediate, sign-extended immediate, and reversed
    # register direction share the publication path but have different sources.
    for name, op in OPS.items():
        for imm in [0, 1, 15, 16, 127, 128, 255, 0x7fffffff, 0x80000000, MASK]:
            signed8 = (imm & 127) - (imm & 128)
            forms = [(bytes([5 + op * 8]) + struct.pack('<I', imm), imm),
                     (bytes([0x81, 0xc0 | op << 3]) + struct.pack('<I', imm), imm),
                     (bytes([0x83, 0xc0 | op << 3, imm & 255]), signed8 & MASK)]
            for body, operand in forms:
                code(body)
                for av in values:
                    for flags in [0, MASK]:
                        rv, fv = truth(name, av, operand, flags)
                        check(oracle=(rv, fv, 0), gprs={0: av}, eflags=flags)
        code(bytes([0x03 + op * 8, 0xc1]))
        for av, bv in pairs[:32]:
            rv, fv = truth(name, av, bv, MASK)
            check(oracle=(rv, fv, 0), gprs={0: av, 1: bv}, eflags=MASK)

    for name, base in [('inc', 0x40), ('dec', 0x48)]:
        for reg in range(8):
            code(bytes([base + reg]))
            for av in values:
                for flags in flags_values:
                    rv, fv = truth(name, av, 1, flags)
                    check(oracle=(rv, fv, reg), gprs={reg: av}, eflags=flags)

    # Valid memory load and RMW forms: deterministic guest MOV initializes the
    # input without affecting incoming flags, followed by the real operation.
    for name, op in OPS.items():
        for av, bv in [(0, 1), (15, 1), (0x7fffffff, 1), (0x80000000, MASK), (MASK, MASK)]:
            for memdst in [False, True]:
                init = av if memdst else bv
                body = bytes.fromhex('c706') + struct.pack('<I', init)
                body += bytes([0x01 + op * 8 if memdst else 0x03 + op * 8, 0x06])
                code(body)
                for flags in flags_values:
                    rv, fv = truth(name, av, bv, flags)
                    check(oracle=(rv, fv, 'memory' if memdst else 0),
                          gprs={0: bv if memdst else av}, eflags=flags)

    # A helper/fault/observer after the producer must see complete EFLAGS.
    # Faulting memory producers must not partially publish flags either.
    for name, op in OPS.items():
        for observer in ['8b16', '8916', '0f92c2', 'dfe0', '6683c201', 'c1d203']:
            code(bytes([0x01 + op * 8, 0xc8]) + bytes.fromhex(observer))
            for ea in [0x30000, 0xffffffff, 0x20ffff, 0x80030000]:
                for budget in [1, 2, 3, 7, 128]:
                    check(ea=ea, budget=budget, gprs={0: 0x7fffffff, 1: 1}, eflags=MASK)
        for body in [bytes([0x01 + op * 8, 0x06]), bytes([0x03 + op * 8, 0x06])]:
            code(b'\x90' + body)
            for ea in [0xffff, 0x20ffff, MASK, 0x80030000]:
                for budget in [1, 2, 3, 128]:
                    check(ea=ea, budget=budget, gprs={0: 0x7fffffff}, eflags=MASK)

    # Full flags are consumed by SETcc before the next producer. Counting warm
    # code also checks that partial flags, logical producers and byte/word paths
    # retain their respective behavior; no synthetic speed-to-FPS conversion.
    workloads = {
        'full_add_setl': bytes.fromhex('83c001 0f9cc2') * 24,
        'full_adc_setp': bytes.fromhex('83d001 0f9ac2') * 24,
        'full_sbb_seto': bytes.fromhex('83d801 0f90c2') * 24,
        'full_cmp_setle': bytes.fromhex('83f801 0f9ec2') * 24,
        'inc_setb': bytes.fromhex('40 0f92c2') * 24,
        'dec_setp': bytes.fromhex('48 0f9ac2') * 24,
        'carry_only_add_dec': bytes.fromhex('83c001 4b') * 24,
        'unchanged_byte': bytes.fromhex('80c001 0f9cc2') * 24,
        'unchanged_word': bytes.fromhex('6683c001 0f9cc2') * 24,
        'unchanged_logic': bytes.fromhex('83e003 0f9cc2') * 24,
    }
    for name, body in workloads.items():
        code(body)
        check(gprs={0: 0x7fffffff}, eflags=MASK)
        before, after = check(count=True, gprs={0: 0x7fffffff}, eflags=MASK)
        assert after <= before, (name, 'warm ARM64 instruction regression', before, after)
        rows.append({'workload': name, 'baseline_arm64_instructions': before,
                     'candidate_arm64_instructions': after, 'saved_instructions': before - after})

    result = {'passed': True, 'cases': cases, 'independent_oracle_cases': oracle_cases,
              'state_sha256': digest.hexdigest(), 'warm_workloads': rows,
              'baseline_elf_sha256': hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
              'candidate_elf_sha256': hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
              'harness_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
              'engine_startup': 'Production CPU/static constructors; all 256 parity values verified',
              'scope': __doc__, 'switch_performance_measured': False}
    a.report.write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(result), flush=True)


if __name__ == '__main__':
    main()
