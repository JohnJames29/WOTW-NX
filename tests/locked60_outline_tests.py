"""Outlined x87 fallback descriptors, return seams and dense tail capacity."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from jit_workload_tests import setup
from locked60_second_read_range_tests import PREFIX, execute


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ['baseline', 'candidate', 'report']:
        p.add_argument('--'+name, type=Path, required=True)
    a = p.parse_args();old, new = setup(a.baseline), setup(a.candidate)
    for e in [old, new]:
        e.uc.hook_del(e.counter_hook)
    unit = bytes.fromhex('d906 d84604 d84e08 dd1f')
    streams = {
        'one_island': PREFIX+unit,
        'many_islands': PREFIX+unit*24,
        'flags_between_islands': PREFIX+bytes.fromhex('b901000000 85c9')+unit+bytes.fromhex('0f94c0')+unit,
        'status_only': bytes.fromhex('dfe0')*96,
        'dense_store_tails': PREFIX+bytes.fromhex('dd1f')*96,
        'store_status_pairs': PREFIX+bytes.fromhex('d906 d91f dfe0')*32,
        'helper_then_continue': PREFIX+bytes.fromhex('d906 d9fa dfe0 dd1f')+unit,
        'failed_destination_then_status': PREFIX+unit+bytes.fromhex('dfe0'),
    }
    sources = [struct.pack('<8f', 1, 2, 3, 4, -1, -2, -3, -4), bytes(64),
               struct.pack('<8I', 1, 0x80000000, 0x7f800000, 0x7fc01234, 0x7f801234, 0xff800000, 0x800000, 0)]
    cases = 0;digest = hashlib.sha256();groups = {};rows = []

    def compare(name, code, source=sources[0], **kw):
        nonlocal cases
        x, y = [execute(e, code+b'\xc3', source, source, **kw) for e in [old, new]]
        assert x[:4] == y[:4], (name, kw, [(i, q, w) for i, (q, w) in enumerate(zip(x[0], y[0])) if q != w][:16])
        cases += 1;groups[name] = groups.get(name, 0)+1
        digest.update(y[0]);digest.update(y[1]);digest.update(hashlib.sha256(y[2]).digest())
        return x[4], y[4]

    for name, code in streams.items():
        for source in sources:
            for cw in [0x027f, 0x017f, 0x037f, 0x067f, 0x0a7f, 0x0e7f, 0x027e]:
                for sw in [0, 0x220, 0x2800]:
                    compare(name, code, source, cw=cw, sw=sw)
        for budget in [1, 3, 7, 16, 32, 63, 64, 65, 128, 256]:
            compare('partial_budget', code, budget=budget)
        for dest in [0x30000, 0x50000, 0x10000, 0x20fffc, 0xfffffffc]:
            compare('overlap_smc_destination_failure', code, dest=dest)
        for ea in [0xffff, 0x20fffc, 0x210000, 0x80030000, 0xfffffffc]:
            compare('source_failure_aliases', code, source_a=ea)
    for cw in [0x027f, 0x067f]:
        code = streams['many_islands']
        compare('prime', code, cw=cw);compare('prime_links', code, cw=cw, invalidate=False)
        x, y = compare('warm_count', code, cw=cw, invalidate=False, count=True)
        rows.append({'guest_cw': hex(cw), 'baseline_native_arm64_instructions': x,
                     'candidate_native_arm64_instructions': y})
    # Cold paths may gain a return branch; record them explicitly. Only the
    # successful default-environment hot path is expected to remove branches.
    assert rows[0]['candidate_native_arm64_instructions'] < rows[0]['baseline_native_arm64_instructions']
    result = {'passed': True, 'cases': cases, 'groups': groups, 'workloads': rows,
              'full_cpu_fpu_ram_fault_retirement_host_fp_equal': True,
              'state_sha256': digest.hexdigest(),
              'baseline_elf_sha256': hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
              'candidate_elf_sha256': hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
              'test_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
              'switch_performance_measured': False, 'scope': __doc__}
    a.report.write_text(json.dumps(result, indent=2)+'\n');print(json.dumps(result), flush=True)


if __name__ == '__main__':
    main()
