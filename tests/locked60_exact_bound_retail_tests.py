"""Replay original owned-XBE integer-difference scaling fragments.

These seven static fragments were found conservatively in original .text; no
claim is made that they are sampled hotspots, full functions or full matches.
Original instructions and scale data are read from the supplied owned XBE.
"""
import argparse
import hashlib
import json
import math
import struct
from fractions import Fraction
from pathlib import Path
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
from jit_workload_tests import setup
from maximum_fp_retail_math_tests import load
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_X8, UC_ARM64_REG_FPCR, UC_ARM64_REG_FPSR


ENTRIES = [0x567e1, 0x56b15, 0x57d7f, 0x57dee, 0x57ec8, 0x583bf, 0x58426]


def original(data, address, size):
    base = struct.unpack_from('<I', data, 0x104)[0]
    count, table = struct.unpack_from('<II', data, 0x11c)
    for i in range(count):
        unused, va, vs, offset, rawsize = struct.unpack_from('<5I', data, table - base + i * 56)
        if va <= address and address + size <= va + rawsize:
            return data[offset + address - va:offset + address - va + size]
    raise ValueError(hex(address))


def f80_fraction(raw):
    significand, se = struct.unpack('<QH', raw)
    if not significand:
        return Fraction(0)
    assert (se & 0x7fff) not in [0, 0x7fff]
    exponent = (se & 0x7fff) - 16383 - 63
    value = Fraction(significand << exponent) if exponent >= 0 else Fraction(significand, 1 << -exponent)
    return -value if se & 0x8000 else value


def execute(e, entry, stop, av, bv, cw=0x027f, sw=0, budget=10000, count=False):
    u = e.uc
    if getattr(e, 'retail_window', None) != (entry, stop):
        e.call(e.symbol('EngineSetExecRange'), entry, stop)
        e.retail_window = entry, stop
    e.call(e.symbol('GuestMemoryClearFault'))
    e.call(e.BASE + e.symbols['_ZN2tj6engine22X87FastInvalidateImageEPKh'][0], e.CPU + 40)
    cpu = bytearray(276)
    struct.pack_into('<10I', cpu, 0, 0, 0, 0, 0, 0x1f0000, 0, 0, 0, entry, 0xfffff72b)
    struct.pack_into('<HHHHH', cpu, 40, cw, 0, 0, 0, 0xffff)
    u.mem_write(e.CPU, bytes(cpu))
    helper = e.BASE + e.symbols['_ZN2tj6engine7X87ExecERNS0_8CpuStateEhhj'][0]
    e.call(helper, e.CPU, 0xd9, 0xe8, 0)
    e.call(helper, e.CPU, 0xdd, 0xd8, 0)
    u.mem_write(e.CPU + 44, struct.pack('<H', sw))
    stack = bytearray(256)
    struct.pack_into('<ii', stack, 16, bv, av)
    u.mem_write(e.RAM + 0x1e0000, bytes(stack))
    u.reg_write(UC_ARM64_REG_FPCR, 0);u.reg_write(UC_ARM64_REG_FPSR, 0)
    u.reg_write(UC_ARM64_REG_X8, e.CPU + 0x2000)
    hook = u.hook_add(UC_HOOK_CODE, e._instruction) if count else None
    e.call(e.BASE + e.symbols['_ZN2tj6engine3RunERNS0_8CpuStateEjm'][0], e.CPU, stop, budget)
    instructions = e.count
    if hook is not None:
        u.hook_del(hook)
    fp = u.reg_read(UC_ARM64_REG_FPCR), u.reg_read(UC_ARM64_REG_FPSR)
    result = bytes(u.mem_read(e.CPU + 0x2000, 24))
    e.call(e.BASE + e.symbols['_ZN2tj6engine17X87FastFlushImageEPh'][0], e.CPU + 40)
    return bytes(u.mem_read(e.CPU, 276)), result, bytes(u.mem_read(e.RAM, 0x200000)), fp, instructions


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ['baseline', 'candidate', 'xbe', 'report']:
        p.add_argument('--' + name, type=Path, required=True)
    a = p.parse_args();raw = a.xbe.read_bytes()
    old, new = setup(a.baseline), setup(a.candidate)
    for e in [old, new]:
        load(e, raw);e.uc.hook_del(e.counter_hook)
    decoder = Cs(CS_ARCH_X86, CS_MODE_32);decoder.detail = True
    values = [-2147483648, -2147483647, -65537, -1, 0, 1, 65537, 2147483646, 2147483647]
    cases = oracle_cases = 0;rows = [];digest = hashlib.sha256()
    for entry in ENTRIES:
        ins = list(decoder.disasm(original(raw, entry, 48), entry))[:3]
        assert [x.mnemonic for x in ins] == ['fild', 'fisub', 'fmul']
        stop = ins[-1].address + ins[-1].size
        scale_address = ins[-1].operands[0].mem.disp
        scale = struct.unpack('<f', original(raw, scale_address, 4))[0]
        assert math.isfinite(scale)
        before = after = steps = 0
        for cw in [0x027f, 0x017f, 0x037f, 0x067f, 0x0a7f, 0x0e7f]:
            for index, av in enumerate(values):
                bv = values[-1-index]
                for sw in [0, 0x20, 0x200, 0x220]:
                    kw = dict(cw=cw, sw=sw)
                    assert execute(old, entry, stop, av, bv, **kw)[:4] == execute(new, entry, stop, av, bv, **kw)[:4]
                    x = execute(old, entry, stop, av, bv, count=True, **kw)
                    y = execute(new, entry, stop, av, bv, count=True, **kw)
                    assert x[:4] == y[:4], (hex(entry), av, bv, kw, 'full state')
                    if cw == 0x027f:
                        expected = Fraction.from_float(float(av - bv) * scale)
                        assert f80_fraction(y[0][68:78]) == expected, (hex(entry), av, bv, 'exact result')
                        before += x[4];after += y[4];steps += struct.unpack_from('<Q', y[1], 16)[0]
                        oracle_cases += 1
                    cases += 1;digest.update(y[0]);digest.update(y[1]);digest.update(hashlib.sha256(y[2]).digest())
        for budget in [1, 2, 3, 4]:
            x = execute(old, entry, stop, values[0], values[-1], budget=budget)
            y = execute(new, entry, stop, values[0], values[-1], budget=budget)
            assert x[:4] == y[:4], (hex(entry), budget, 'short budget')
            cases += 1;digest.update(y[0])
        rows.append({'entry': hex(entry), 'stop_exclusive': hex(stop), 'guest_instructions': 3,
                     'original_bytes_sha256': hashlib.sha256(original(raw, entry, stop-entry)).hexdigest(),
                     'normal_cw_baseline_warm_arm64_instructions': before,
                     'normal_cw_candidate_warm_arm64_instructions': after,
                     'normal_cw_guest_steps': steps, 'measured_gameplay_frequency': None})
    result = {'passed': True, 'cases': cases, 'independent_result_oracle_cases': oracle_cases,
              'fragments': rows, 'state_sha256': digest.hexdigest(),
              'baseline_elf_sha256': hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
              'candidate_elf_sha256': hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
              'xbe_sha256': hashlib.sha256(raw).hexdigest(),
              'harness_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
              'scope': __doc__, 'switch_performance_measured': False}
    a.report.write_text(json.dumps(result, indent=2) + '\n');print(json.dumps(result), flush=True)


if __name__ == '__main__':
    main()
