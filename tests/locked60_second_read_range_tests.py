"""Two independent x87 input ranges: full production-state differential.

Exercises the complete compiled JIT and original helpers in ARM64 emulation.
This is a controlled correctness/count workload, not a match or Switch timing.
"""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct
from jit_workload_tests import setup
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_X8, UC_ARM64_REG_FPCR, UC_ARM64_REG_FPSR

PREFIX = bytes.fromhex('d9e8 ddd8 90')
BODIES = {
    'f32': 'd906 d802 d84e04 d86204 d87608 d84208 dfe0 dd1f',
    'f64': 'dd06 dc02 dc4e08 dc6210 dc7608 dc4218 dfe0 dd1f',
    'integers': 'db06 da02 de4e04 da6204 da4608 da4208 dfe0 dd1f',
    'indexed': 'd90486 d80482 d84c8604 d8648204 d8448608 d8448208 dfe0 dd1f',
    'fs': '64d906 64d802 64d84e04 64d86204 64d84608 64d84208 dfe0 dd1f',
    'compare': 'd906 d802 d84e04 d86204 d84608 d84208 d85e0c dfe0 dd1f',
    'store_then_status': 'd906 d802 d84e04 d86204 d84608 d84208 d91f dfe0',
    # A third base retains independent ordinary access checks.
    'three_bases': 'd906 d802 d807 d84e04 d84204 d84704 dfe0 dd1f',
    'too_wide': 'd906 d802 d88600100000 d84204 d84608 dfe0 dd1f',
}


def execute(e, code, aa, bb, *, source_a=0x30000, source_b=0x50000,
            dest=0x40000, cw=0x027f, sw=0, budget=10000, fpcr=0, fpsr=0,
            invalidate=True, count=False):
    u = e.uc
    e.call(e.symbol('GuestMemoryClearFault'))
    e.call(e.BASE+e.symbols['_ZN2tj6engine22X87FastInvalidateImageEPKh'][0], e.CPU+40)
    if invalidate:
        u.mem_write(e.RAM, code);e.call(e.symbol('EngineInvalidateCode'), 0x10000, len(code))
    cpu = bytearray(276)
    struct.pack_into('<10I', cpu, 0, 1, 0, source_b, 0, 0x1f0000, 0,
                     source_a, dest, 0x10000, 0xfffff72b)
    struct.pack_into('<HHHHH', cpu, 40, cw, 0, sw, 0, 0xffff)
    u.mem_write(e.CPU, bytes(cpu));u.mem_write(e.RAM+0x20000, aa.ljust(256, b'\0'))
    u.mem_write(e.RAM+0x40000, bb.ljust(256, b'\0'))
    u.mem_write(e.RAM+0x30000, b'\xaa'*256)
    u.mem_write(e.RAM+0x1e0000, struct.pack('<I', 0x18000))
    u.reg_write(UC_ARM64_REG_FPCR, fpcr);u.reg_write(UC_ARM64_REG_FPSR, fpsr)
    u.reg_write(UC_ARM64_REG_X8, e.CPU+0x2000)
    hook = u.hook_add(UC_HOOK_CODE, e._instruction) if count else None
    e.call(e.BASE+e.symbols['_ZN2tj6engine3RunERNS0_8CpuStateEjm'][0], e.CPU, 0x18000, budget)
    n = e.count
    if hook is not None:
        u.hook_del(hook)
    host = u.reg_read(UC_ARM64_REG_FPCR), u.reg_read(UC_ARM64_REG_FPSR)
    result = bytes(u.mem_read(e.CPU+0x2000, 24))
    e.call(e.BASE+e.symbols['_ZN2tj6engine17X87FastFlushImageEPh'][0], e.CPU+40)
    return bytes(u.mem_read(e.CPU, 276)), result, bytes(u.mem_read(e.RAM, 0x200000)), host, n


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ['baseline', 'candidate', 'report']:
        p.add_argument('--'+name, type=Path, required=True)
    a = p.parse_args();old, new = setup(a.baseline), setup(a.candidate)
    for e in [old, new]:
        e.uc.hook_del(e.counter_hook)
    r = random.Random(0x54574f52414e4745)
    normal = struct.pack('<8f', 1.25, .5, 2., -.25, 3., 4., 5., 6.)
    wide = struct.pack('<8d', 1.25, .5, 2., -.25, 3., 4., 5., 6.)
    special = struct.pack('<8I', 0, 0x80000000, 1, 0x7f800000, 0x7fc01234, 0x7f801234, 0xff800000, 0x00800000)
    sources = [normal, wide, bytes(64), b'\xff'*64, special]+[r.randbytes(64) for _ in range(12)]
    cases = 0;groups = {};digest = hashlib.sha256();rows = []

    def check(group, code, aa=normal, bb=normal, **kw):
        nonlocal cases
        x, y = [execute(e, code, aa, bb, **kw) for e in [old, new]]
        assert x[:4] == y[:4], (group, kw, [(i, q, w) for i, (q, w) in enumerate(zip(x[0], y[0])) if q != w][:12])
        cases += 1;groups[group] = groups.get(group, 0)+1
        digest.update(y[0]);digest.update(y[1]);digest.update(hashlib.sha256(y[2]).digest())
        return x[4], y[4]

    for name, body in BODIES.items():
        for source in sources:
            for sw in [0, 0x20, 0x220, 0x2800]:
                for prefix in [b'', PREFIX]:
                    check(name, prefix+bytes.fromhex(body+' c3'), source, source[::-1], sw=sw)
    edges = [0xfffc, 0x10000, 0x10003, 0x20fff0, 0x20fffc, 0x210000,
             0x80030000, 0xa0050000, 0xfffffffc]
    for name in ['f32', 'f64', 'integers', 'indexed', 'fs', 'compare']:
        code = PREFIX+bytes.fromhex(BODIES[name]+' c3')
        for edge in edges:
            for which in ['source_a', 'source_b']:
                check('source_bounds_alias_and_fault_order', code, **{which: edge})
        for dest in [0x30000, 0x30004, 0x50000, 0x50004, 0x10000, 0x20fffc, 0xfffffffc]:
            check('overlap_smc_and_store_bounds', code, dest=dest)
        for budget in [1, 3, 5, 7, 9, 13, 64]:
            check('partial_budget', code, budget=budget)
        for cw in [0x017f, 0x037f, 0x067f, 0x0a7f, 0x0e7f, 0x027e]:
            check('nondefault_guest_environment', code, cw=cw)
        for fpcr in [1<<22, 2<<22, 3<<22, 1<<24, 1<<25]:
            check('host_environment', code, fpcr=fpcr, fpsr=0x9f)
    for name in ['f32', 'f64', 'integers', 'indexed', 'fs', 'compare']:
        code = PREFIX+bytes.fromhex(BODIES[name]+' c3')
        check('prime', code)
        # Both code and direct links are warmed without counting.
        check('prime_links', code, invalidate=False)
        x, y = check('warm_count', code, invalidate=False, count=True)
        rows.append({'workload': name, 'baseline_native_arm64_instructions': x,
                     'candidate_native_arm64_instructions': y})
    assert any(row['candidate_native_arm64_instructions'] < row['baseline_native_arm64_instructions'] for row in rows)
    report = {'passed': True, 'cases': cases, 'groups': groups, 'workloads': rows,
              'full_cpu_fpu_ram_fault_retirement_host_fp_equal': True,
              'state_sha256': digest.hexdigest(),
              'baseline_elf_sha256': hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
              'candidate_elf_sha256': hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
              'test_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
              'switch_performance_measured': False, 'scope': __doc__}
    a.report.write_text(json.dumps(report, indent=2)+'\n');print(json.dumps(report), flush=True)


if __name__ == '__main__':
    main()
