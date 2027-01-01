"""Check complete-log retention, attribution and arithmetic of supplied evidence."""
import argparse
import hashlib
import json
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
from analyze_campaign_log import analyze


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--log', type=Path, required=True)
    parser.add_argument('--report', type=Path, required=True)
    args = parser.parse_args()
    report, rows = analyze(args.log)
    source = args.log.read_text(encoding='utf-8-sig').splitlines()
    assert len(rows) == sum(line.startswith('[exclusive]') for line in source) == 78
    assert len(report['slow_reads']) == sum(line.startswith('[read-slow]') for line in source) == 25
    assert len(report['hitches']) == sum(line.startswith(('[exclusive-hitch]', '[hitch]')) for line in source) == 18
    assert sum(group['frames'] for group in report['analytical_groups'].values()) == sum(row['exclusive_frames'] for row in rows) == 11699
    assert sum(group['frames_over_50ms'] for group in report['analytical_groups'].values()) == 9
    assert len(report['file_events']) == sum(line.startswith('[file] OPEN ') for line in source) == 153
    windows = {window['swaps']: window for window in report['windows']}
    for swap, values in [(4350, [28.570, 16.623, 4.858, 3.490]), (8850, [28.088, 19.014, 3.606, 2.508])]:
        assert [windows[swap]['exclusive'][key] for key in ['wallMs', 'jitMs', 'prepMs', 'glMs']] == values
    assets = [event['asset'].upper() for event in report['resource_events']]
    assert any('GFX/CABIN/CABIN.XMF' in asset for asset in assets)
    assert any('HMFILES/LOGCABIN.XMB' in asset for asset in assets)
    assert any('GFX/WILDWEST/WEST.XMF' in asset for asset in assets)
    assert any('HMFILES/EXTRAIN.XMB' in asset for asset in assets)
    assert report['arena_attribution']['4350']['arena'] == 'Snow/Ice'
    assert report['arena_attribution']['8850']['arena'] == 'Desert'
    for group in report['analytical_groups'].values():
        selected = [row for row in rows if row['group'] == next(name for name, value in report['analytical_groups'].items() if value is group)]
        total_wall = sum(row['exclusive_wallMs']*row['exclusive_frames'] for row in selected)
        assert abs(group['fps_from_frames_and_total_wall_time'] - 1000*group['frames']/total_wall) < 1e-10
        exact = [row for row in selected if 'retired_jit_instructions' in row]
        assert sum(row['retired_jit_instructions'] for row in exact) == group['jit_counter_deltas']['retired_guest_instructions']
    assert report['hot_pc_profile_available'] is False
    assert report['clean_exit'] and report['ram_log_no_drops']
    assert report['clock_domain_mhz_values'] == [(1785., 614.4, 1600.)]
    # Report exports game-relative paths only, not the source attachment path.
    assert 'C:\\Users' not in json.dumps(report) and 'John' not in json.dumps(report)
    out = {'passed': True, 'complete_windows': len(rows), 'retained_frames': 11699,
           'file_events': 153, 'slow_reads': 25, 'hitch_records': 18,
           'log_sha256': hashlib.sha256(args.log.read_bytes()).hexdigest(),
           'analyzer_sha256': hashlib.sha256((Path(__file__).resolve().parents[1]/'tools/analyze_campaign_log.py').read_bytes()).hexdigest(),
           'scope': __doc__, 'performance_improvement_established': False}
    args.report.write_text(json.dumps(out, indent=2)+'\n')
    print(json.dumps(out, indent=2))


if __name__ == '__main__':
    main()
