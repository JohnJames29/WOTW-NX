"""Canonical-range loads retain byte offsets, faults and complete guest state."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from jit_workload_tests import setup
from locked60_second_read_range_tests import PREFIX, execute


def program(kind, offsets, observed=True):
    load, add = {'f32': (0xd9, 0xd8), 'f64': (0xdd, 0xdc),
                 'i32': (0xdb, 0xda), 'i16': (0xdf, 0xde)}[kind]
    code = bytearray(PREFIX)
    for at, offset in enumerate(offsets):
        # ESI and EDX have separate host-range proofs. Displacements are always
        # encoded as signed32, including deliberately unaligned/negative cases.
        code += bytes([load if at == 0 else add, 0x86])+struct.pack('<i', offset)
        code += bytes([add, 0x82])+struct.pack('<i', offset)
    code += bytes.fromhex('dfe0 dd1f c3' if observed else 'dd1f dfe0 c3')
    return bytes(code)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ['baseline', 'candidate', 'report']:
        p.add_argument('--'+name, type=Path, required=True)
    a = p.parse_args();old, new = setup(a.baseline), setup(a.candidate)
    for e in [old, new]:
        e.uc.hook_del(e.counter_hook)
    cases = 0;groups = {};digest = hashlib.sha256();rows = []

    def check(group, code, source, **kw):
        nonlocal cases
        x, y = [execute(e, code, source, source, **kw) for e in [old, new]]
        assert x[:4] == y[:4], (group, kw, [(i, q, w) for i, (q, w) in enumerate(zip(x[0], y[0])) if q != w][:12])
        cases += 1;groups[group] = groups.get(group, 0)+1
        digest.update(y[0]);digest.update(y[1]);digest.update(hashlib.sha256(y[2]).digest())
        return x[4], y[4]

    for kind in ['f32', 'f64', 'i32', 'i16']:
        size = {'f32': 4, 'f64': 8, 'i32': 4, 'i16': 2}[kind]
        fmt = {'f32': '<4f', 'f64': '<4d', 'i32': '<4i', 'i16': '<4h'}[kind]
        source = (struct.pack(fmt, 1, 2, -3, 4)*1024)[:8192]
        layouts = [[0, size, size*2], [-size, 0, size], [-3, 1, 7], [0, 1, 3],
                   [0, 2, 7], [0, 7, 15], [0, 1023, 2047], [0, 4080, 4096-size],
                   [0, 4096, 4104], [4, 4+size, 4+2*size]]
        for offsets in layouts:
            for observed in [False, True]:
                code = program(kind, offsets, observed)
                for sw in [0, 0x20, 0x200, 0x220, 0x2800]:
                    check('offset_and_width', code, source, sw=sw)
                for ea in [0xfffc, 0x10003, 0x20fff0, 0x20fffc, 0x80030000, 0xfffffffc]:
                    check('range_bounds_and_alias', code, source, source_b=ea)
                for budget in [1, 5, 7, 13, 64]:
                    check('budget', code, source, budget=budget)
        code = program(kind, [0, size, 2*size])
        for dest in [0x30000, 0x50000, 0x50004, 0x10000, 0x20fffc, 0xfffffffc]:
            check('overlap_store_and_smc', code, source, dest=dest)
        for cw in [0x017f, 0x037f, 0x067f, 0x0a7f, 0x0e7f, 0x027e]:
            check('guest_environment', code, source, cw=cw)
        check('prime', code, source);check('prime_links', code, source, invalidate=False)
        x, y = check('warm_count', code, source, invalidate=False, count=True)
        rows.append({'workload': kind, 'baseline_native_arm64_instructions': x,
                     'candidate_native_arm64_instructions': y})
    # A helper-refused stream need not execute a folded load. Keep it as an
    # unchanged fallback control rather than claiming that it was accelerated.
    assert all(row['candidate_native_arm64_instructions'] <= row['baseline_native_arm64_instructions'] for row in rows)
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
