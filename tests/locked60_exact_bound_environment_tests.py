"""Host/guest FP environments and transactional stores for exact-bound x87."""
import argparse
import hashlib
import json
import struct
from pathlib import Path
from jit_workload_tests import setup
from locked60_f32_sum_tests import PREFIX, execute


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ['baseline', 'candidate', 'report']:
        p.add_argument('--' + name, type=Path, required=True)
    a = p.parse_args();old, new = setup(a.baseline), setup(a.candidate)
    for e in [old, new]:e.uc.hook_del(e.counter_hook)
    cases = 0;groups = {};digest = hashlib.sha256()
    forms = ['db06 da4604', 'db06 da6604', 'df06 da4e04', 'db06 de4e04', 'db06 d9e8 dec1']
    for body in forms:
        for observed in [False, True]:
            code = PREFIX + bytes.fromhex(body + (' dfe0 dd1f c3' if observed else ' dd1f dfe0 c3'))
            for group, source, options in [
                ('environment', struct.pack('<ii', av, bv), {'cw': cw, 'fpcr': fpcr, 'fpsr': fpsr})
                for av, bv in [(0, -1), (-1, 0), (-32768, 2147483647)]
                for cw in [0x017f, 0x027f, 0x037f, 0x067f, 0x0a7f, 0x0e7f, 0x027e]
                for fpcr in [0, 1 << 22, 2 << 22, 3 << 22, 1 << 24, 1 << 25]
                for fpsr in [0, 0x10]
            ] + [
                ('destination_guard', struct.pack('<ii', -32768, 2147483647), {'dest_ea': ea, 'budget': budget})
                for ea in [0xffff, 0x10000, 0x20ffff, 0xffffffff, 0x80040000]
                for budget in [1, 3, 5, 7, 64]
            ]:
                x = execute(old, code, source, **options);y = execute(new, code, source, **options)
                assert x[:4] == y[:4], (cases, body, observed, group, options, 'CPU/FPU/allRAM/fault/retirement/hostFP')
                cases += 1;groups[group] = groups.get(group, 0) + 1
                digest.update(y[0]);digest.update(y[1]);digest.update(hashlib.sha256(y[2]).digest())
    result = {'passed': True, 'cases': cases, 'groups': groups, 'state_sha256': digest.hexdigest(),
              'baseline_elf_sha256': hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
              'candidate_elf_sha256': hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
              'harness_sha256': hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
              'scope': __doc__, 'switch_performance_measured': False}
    a.report.write_text(json.dumps(result, indent=2) + '\n');print(json.dumps(result), flush=True)


if __name__ == '__main__':main()
