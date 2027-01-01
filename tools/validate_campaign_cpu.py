"""Run the campaign's production-ARM64 differential gates; no Switch FPS claim."""
import argparse
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ('baseline', 'candidate', 'xbe', 'out'):
        p.add_argument('--' + name, type=Path, required=True)
    p.add_argument('--jobs', type=int, default=2)
    p.add_argument('--only', nargs='*')
    p.add_argument('--resume', action='store_true', help='Keep passed results bound to these exact ELFs; retry failures')
    a = p.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    common = ['--baseline', str(a.baseline.resolve()), '--candidate', str(a.candidate.resolve())]
    xbe = ['--xbe', str(a.xbe.resolve())]
    specs = [
        ('selftest', 'jit_selftest_emulated.py', ['--elf', str(a.candidate.resolve())]),
        ('jit', 'maximum_jit_tests.py', common + xbe),
        ('mixed', 'maximum_jit_mixed_tests.py', common),
        ('sse', 'polish_cpu_tests.py', common + xbe + ['--suite', 'sse']),
        ('memory', 'polish_cpu_tests.py', common + xbe + ['--suite', 'memory']),
        ('integer', 'polish_integer_tests.py', common),
        ('fault', 'polish_fault_tests.py', common),
        ('load', 'campaign_load_run_tests.py', common + xbe),
        ('stack', 'campaign_stack_tests.py', common),
        ('word', 'campaign_word_tests.py', common),
        ('variable_shift', 'campaign_variable_shift_tests.py', common + xbe),
        ('fp_edge', 'maximum_fp_edge_tests.py', common),
        ('fp_retail', 'maximum_fp_retail_math_tests.py', common + xbe),
        ('fp_bridge', 'polish_fp_bridge_tests.py', common),
        ('fp_status', 'polish_fp_status_tests.py', common),
        ('fp_range', 'campaign_fp_range_tests.py', common),
        ('fp_context', 'campaign_fp_context_tests.py', common),
        ('fucompp', 'maximum_fp_fucompp_tests.py', common),
        ('fp_workload', 'maximum_fp_workloads.py', common),
        ('fp_counter', 'fp_counter_regression_tests.py', common),
        ('fp_dense', 'maximum_fp_emitter_limits.py', ['--candidate', str(a.candidate.resolve())]),
        ('retail_kernels', 'campaign_retail_kernel_tests.py', common + xbe),
        ('block_profile', 'campaign_block_profile_tests.py', ['--candidate', str(a.candidate.resolve())]),
        ('audio', 'maximum_audio_arm64_tests.py', common),
    ]
    if a.only:
        unknown = set(a.only) - {s[0] for s in specs}
        if unknown:
            p.error('Unknown tests: ' + ', '.join(sorted(unknown)))
        specs = [s for s in specs if s[0] in a.only]

    harness_sha256={name:hashlib.sha256((ROOT/'tests'/name).read_bytes()).hexdigest()
        for name in ['arm64_elf.py','jit_workload_tests.py',*(s[1] for s in specs)]}

    rows, prior_attempts = [], []
    suite = a.out / 'campaign_final_cpu_suite.json'
    if a.resume and suite.exists():
        previous = json.loads(suite.read_text(encoding='utf-8'))
        # A passing focused run can be broadened to the complete suite without
        # rerunning unchanged checks. Every prior dependency must still match.
        assert previous.get('harness_sha256') and all(
            harness_sha256.get(name)==value for name,value in previous['harness_sha256'].items()
        ),'Test harness changed; run in a fresh output directory'
        assert {row['name'] for row in previous['tests']} <= {s[0] for s in specs},'Resume cannot narrow the prior suite'
        assert previous['baseline_elf_sha256'] == hashlib.sha256(a.baseline.read_bytes()).hexdigest()
        assert previous['candidate_elf_sha256'] == hashlib.sha256(a.candidate.read_bytes()).hexdigest()
        prior_attempts = previous.get('prior_failed_attempts', [])
        for row in previous['tests']:
            if row['passed']:
                assert json.loads((a.out / row['report']).read_text(encoding='utf-8'))['passed']
                rows.append(row)
            else:
                prior_attempts.append(row)
        completed = {r['name'] for r in rows}
        specs = [s for s in specs if s[0] not in completed]

    def run(spec):
        name, script, args = spec
        report = a.out / ('campaign_final_' + name + '.json')
        log = a.out / ('campaign_final_' + name + '.log')
        command = [sys.executable, str(ROOT / 'tests' / script), *args, '--report', str(report.resolve())]
        started = time.monotonic()
        env = dict(os.environ, PYTHONUTF8='1')
        with log.open('w', encoding='utf-8') as stream:
            result = subprocess.run(command, stdout=stream, stderr=subprocess.STDOUT, env=env)
        row = {'name': name, 'exit_code': result.returncode,
               'elapsed_seconds': round(time.monotonic() - started, 3),
               'report': report.name, 'log': log.name}
        if result.returncode == 0 and report.exists():
            data = json.loads(report.read_text(encoding='utf-8'))
            row['passed'] = data.get('passed', False)
        else:
            row['passed'] = False
        print(json.dumps(row), flush=True)
        return row

    with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as pool:
        for future in concurrent.futures.as_completed([pool.submit(run, s) for s in specs]):
            rows.append(future.result())
    result = {'passed': all(r['passed'] for r in rows),
              'baseline_elf_sha256': hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
              'candidate_elf_sha256': hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
              'switch_gameplay_or_fps_measured': False, 'tests': sorted(rows, key=lambda r: r['name']),
              'harness_sha256':harness_sha256,'engine_startup':'production CPU/static-data constructors executed by ArmElf; parity table checked against all256 entries',
              'prior_failed_attempts': prior_attempts}
    (a.out / 'campaign_final_cpu_suite.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    sys.exit(0 if result['passed'] else 1)


if __name__ == '__main__':
    main()
