"""DE memory arithmetic must not acquire DE register-pop semantics.

The preserved r27 native emitter contains this defect too. The authority here
is its original x87 helper path with direct islands disabled, plus independent
integer-add results. Native r27 differences are recorded, never accepted as
correct. Keeping its JIT boundary preserves its established fault-stop contract;
the pure interpreter has a different outer-loop memory-fault stopping policy.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from jit_workload_tests import setup
from locked60_second_read_range_tests import PREFIX, execute


def program(depth, operation, repeat):
    return PREFIX+bytes.fromhex('db06')*depth+bytes([0xde, 2|(operation<<3)])*repeat+bytes.fromhex('dfe0 dd1f c3')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ['baseline', 'candidate', 'report']:
        p.add_argument('--'+name, type=Path, required=True)
    a = p.parse_args();reference, old, new = [setup(path) for path in [a.baseline, a.baseline, a.candidate]]
    for e in [reference, old, new]:
        e.uc.hook_del(e.counter_hook)
    # Disable direct x87 islands without changing native boundary/accounting
    # and fault handling. The unchanged original batch helpers execute each op.
    reference.uc.mem_write(reference.symbol('g_r10OptimizeE'), b'\0')
    cases = 0;digest = hashlib.sha256();mismatches = [];groups = {};rows = []

    def compare(group, depth, operation, repeat, av=1, bv=1, **kw):
        nonlocal cases
        code = program(depth, operation, repeat)
        aa, bb = struct.pack('<i', av), struct.pack('<h', bv)
        values = [execute(e, code, aa, bb, **kw) for e in [reference, old, new]]
        ref, base, cand = values
        assert cand[:4] == ref[:4], (group, depth, operation, repeat, av, bv, kw,
                                   [(i, x, y) for i, (x, y) in enumerate(zip(ref[0], cand[0])) if x != y][:20])
        if base[:4] != ref[:4]:
            mismatches.append({'depth': depth, 'operation': operation, 'repeat': repeat,
                               'av': av, 'bv': bv, 'options': kw,
                               'r27_output_bits': base[2][0x30000:0x30008].hex(),
                               'reference_output_bits': ref[2][0x30000:0x30008].hex()})
        if operation == 0 and not kw and group == 'semantics':
            output = struct.unpack_from('<d', cand[2], 0x30000)[0]
            assert output == av+repeat*bv, ('independent integer sum', output, av, repeat, bv)
        cases += 1;groups[group] = groups.get(group, 0)+1
        digest.update(cand[0]);digest.update(cand[1]);digest.update(hashlib.sha256(cand[2]).digest())
        return base[4], cand[4]

    for depth in [1, 2, 4, 8]:
        for operation in range(8):
            for repeat in [1, 2, 8, 16]:
                for av, bv in [(1, 1), (7, -3), (-13, 0), (65537, -32768)]:
                    compare('semantics', depth, operation, repeat, av, bv)
    for operation in range(8):
        for cw in [0x017f, 0x027f, 0x037f, 0x067f, 0x0a7f, 0x0e7f, 0x027e]:
            compare('guest_environment', 8, operation, 8, 7, -3, cw=cw)
        for top in range(8):
            compare('TOP_and_sticky_status', 8, operation, 8, sw=(top<<11)|0x220)
        for budget in [1, 4, 8, 16, 24, 32, 64, 128]:
            compare('partial_budget', 8, operation, 16, budget=budget)
        for ea in [0xffff, 0x20ffff, 0x210000, 0xa0050000, 0xfffffffc]:
            compare('memory_fault_order', 8, operation, 8, source_b=ea)
    for operation in [0, 1, 4, 5, 6, 7]:
        compare('prime', 1, operation, 2, 7, 3)
        compare('prime_links', 1, operation, 2, 7, 3, invalidate=False)
        x, y = compare('warm_count', 1, operation, 2, 7, 3, invalidate=False, count=True)
        rows.append({'operation': operation, 'baseline_native_arm64_instructions': x,
                     'candidate_native_arm64_instructions': y})
    assert mismatches, 'The known dense-stack r27 native defect must be reproduced'
    assert all(row['candidate_native_arm64_instructions'] < row['baseline_native_arm64_instructions'] for row in rows)
    result = {'passed': True, 'cases': cases, 'groups': groups,
              'r27_native_mismatch_count': len(mismatches), 'r27_native_mismatches': mismatches,
              'candidate_matches_original_helpers_full_cpu_fpu_ram_fault_retirement_host_fp': True,
              'reference_mode': 'r27 JIT/batch boundaries, direct islands disabled; independent integer sums',
              'workloads': rows, 'state_sha256': digest.hexdigest(),
              'baseline_elf_sha256': hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
              'candidate_elf_sha256': hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
              'test_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
              'switch_performance_measured': False, 'physical_failure_observed': False, 'scope': __doc__}
    a.report.write_text(json.dumps(result, indent=2)+'\n');print(json.dumps({k:v for k,v in result.items() if k != 'r27_native_mismatches'}), flush=True)


if __name__ == '__main__':
    main()
