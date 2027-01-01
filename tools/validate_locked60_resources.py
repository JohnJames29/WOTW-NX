"""Resource capacity and deferred-log gates; no Switch timing claim."""
import argparse
import hashlib
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tests'))
from maximum_jit_capacity_tests import corpus, exercise
from ram_log_regression_tests import exercise as logging_exercise


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ['candidate', 'xbe', 'out']:
        p.add_argument('--'+name, type=Path, required=True)
    p.add_argument('--cycle', type=int, required=True)
    a = p.parse_args();a.out.mkdir(parents=True, exist_ok=True)
    va, span, data, entries, metadata = corpus(a.xbe)
    for profile in [False, True]:
        row = exercise(a.candidate, va, span, data, entries, 'candidate', profile)
        assert row['emitted_native_blocks'] == 32094
        assert row['emission_failures'] == row['code_cache_resets_during_census'] == 0
        assert row['peak_resident_native_bytes'] < row['code_cache_cap_bytes']
        report = {'passed': True, 'candidate': row, 'corpus': metadata,
                  'switch_performance_measured': False,
                  'harness_sha256': hashlib.sha256((ROOT/'tests/maximum_jit_capacity_tests.py').read_bytes()).hexdigest()}
        suffix = '_profile' if profile else ''
        (a.out/f'locked60_cycle{a.cycle}_capacity{suffix}.json').write_text(json.dumps(report, indent=2)+'\n')
    row = logging_exercise(a.candidate, 1)
    report = {'passed': True, 'candidate': row,
              'execution': 'Production ARM64 platformEscape and DeferredLog callbacks; OS/audio/GLES boundaries stubbed',
              'switch_gameplay_or_sd_latency_measured': False}
    (a.out/f'locked60_cycle{a.cycle}_ram_logging.json').write_text(json.dumps(report, indent=2)+'\n')
    print(json.dumps({'passed': True, 'capacity_profile_off_on': True, 'ram_logging': True}), flush=True)


if __name__ == '__main__':
    main()
