"""Retain and summarize complete r26 hardware evidence without inventing traces.

Match labels use the user's declared order and ordered resource-load evidence.
Selected sustained intervals are analytical selections, not match event markers.
All windows, transitions, hitches, helper samples and file events remain in JSON.
"""
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import re

WINDOW_TAGS = {'exclusive', 'thread-time', 'helper-sample', 'perf', 'phases',
               'r6-render', 'r16-math', 'read-cache', 'loading', 'latency', 'mesh',
               'clocks', 'progress'}
GROUPS = [
    ('Snow4P sustained selection', 2550, 7500),
    ('Desert4P sustained selection', 8550, 11550),
]


def fields(line):
    out = {}
    for key, val in re.findall(r'(\w+)=([^\s]+)', line):
        try:
            out[key] = float(val) if any(x in val for x in '.eE') else int(val)
        except ValueError:
            out[key] = val
    return out


def correlation(xs, ys):
    mx, my = sum(xs)/len(xs), sum(ys)/len(ys)
    xx, yy = sum((x-mx)**2 for x in xs), sum((y-my)**2 for y in ys)
    return sum((x-mx)*(y-my) for x, y in zip(xs, ys))/math.sqrt(xx*yy) if xx and yy else None


def analyze(path):
    raw = path.read_bytes()
    lines = raw.decode('utf-8-sig').splitlines()
    windows, events, slow, hitches, jit, configuration, heartbeat = {}, [], [], [], [], [], []
    last_swap = 0
    for num, line in enumerate(lines, 1):
        tag_match = re.match(r'\[([^]]+)\]', line)
        tag = tag_match[1] if tag_match else ''
        data = fields(line)
        if 'swaps' in data:
            last_swap = data['swaps']
        if tag in WINDOW_TAGS and 'swaps' in data:
            row = windows.setdefault(data['swaps'], {'swaps': data['swaps']})
            key = tag + (':' + data['helper'] if tag == 'helper-sample' else '')
            if key in row:
                raise ValueError(f'duplicate {key} window {data["swaps"]}')
            row[key] = data
        if tag == 'file':
            match = re.search(r'OPEN\s+(.*?)\s+->', line)
            if match:
                asset = match[1].replace('\\', '/')
                events.append({'line': num, 'last_observed_swap': last_swap, 'asset': asset})
        if tag == 'read-slow':
            slow.append({'line': num, **data})
        if tag in {'exclusive-hitch', 'hitch'}:
            hitches.append({'line': num, 'tag': tag, **data})
        if tag == 'jit' and 'final:' in line:
            jit.append(line)
        if tag in {'config', 'timing', 'loading-config', 'render-scale', 'clocks', 'profile'}:
            configuration.append({'line': num, 'tag': tag, 'last_observed_swap': last_swap, 'fields': data, 'text': line})
        if tag == 'heartbeat':
            heartbeat.append({'line': num, **data})

    rows = []
    previous_progress = None
    for swap, window in sorted(windows.items()):
        if 'exclusive' not in window:
            continue  # only a final progress record may have no complete timing window
        ex = window['exclusive']
        if abs(ex['wallMs'] - ex['accountedMs']) > .002:
            raise ValueError(f'inconsistent exclusive ledger at {swap}')
        group = next((name for name, lo, hi in GROUPS if lo <= swap <= hi), 'menu/loading/transition or unassigned')
        window['analytical_group'] = group
        # Resource epoch is deliberately distinct from sustained selection.
        window['resource_epoch'] = ('Snow/CABIN resource epoch' if 2250 <= swap <= 7650 else
                                    'Desert/WILDWEST resource epoch' if 8250 <= swap <= 11700 else
                                    'front-end/other')
        row = {'swaps': swap, 'group': group, 'resource_epoch': window['resource_epoch']}
        for tag, vals in window.items():
            if isinstance(vals, dict):
                row.update({tag+'_'+key: val for key, val in vals.items() if key != 'swaps'})
        if 'progress' in window:
            current = window['progress']
            if previous_progress is not None and swap-previous_progress['swaps'] == ex['frames']:
                row['retired_jit_instructions'] = current['jitInsns']-previous_progress['jitInsns']
                row['jit_dispatch_entries'] = current['jitEntries']-previous_progress['jitEntries']
                row['jit_ns_per_retired_guest_instruction'] = ex['jitMs']*1e6*ex['frames']/row['retired_jit_instructions']
            previous_progress = current
        rows.append(row)

    groups = {}
    for name in dict.fromkeys(row['group'] for row in rows):
        selected = [row for row in rows if row['group'] == name]
        frames = sum(row['exclusive_frames'] for row in selected)
        def mean(key):
            return sum(row.get(key, 0)*row['exclusive_frames'] for row in selected)/frames
        ms = {key: mean('exclusive_'+key) for key in windows[rows[0]['swaps']]['exclusive']
              if key.endswith('Ms')}
        groups[name] = {
            'windows': len(selected), 'frames': frames,
            'first_window': selected[0]['swaps'], 'last_window': selected[-1]['swaps'],
            'fps_from_frames_and_total_wall_time': 1000/ms['wallMs'],
            'window_frame_ms_range': [min(row['exclusive_wallMs'] for row in selected), max(row['exclusive_wallMs'] for row in selected)],
            'weighted_ms': ms,
            'thread_means': {key: mean('thread-time_'+key) for key in ['mainCpuMs', 'offCpuMs', 'processMiB', 'nativeCallsPerFrame', 'hostCallsPerFrame', 'pollCallsPerFrame']},
            'mesh_means': {key: mean('mesh_'+key) for key in ['referencesPerFrame', 'decodedPerFrame', 'skinnedPerFrame', 'repeatedWorkSavedPct']},
            'phase_means': {key: mean('phases_'+key) for key in ['hashMiBPerFrame', 'texRequestsPerFrame', 'cacheHitsPerFrame', 'uploadsPerFrame', 'entriesPerFrame', 'insnsPerEntry']},
            'helper_means': {helper: {key: mean('helper-sample:'+helper+'_'+key) for key in ['callsPerFrame', 'estimatedMsPerFrame']} for helper in ['x87-batch', 'sse']},
            'max_window_peak_frame_ms': max(row.get('latency_peakFrameMs', 0) for row in selected),
            'frames_over_50ms': sum(row.get('latency_framesOver50ms', 0) for row in selected),
            'max_window_loading_peak_read_ms': max(row.get('loading_peakReadMs', 0) for row in selected),
            'instruction_estimate_per_frame': mean('phases_entriesPerFrame')*mean('phases_insnsPerEntry'),
            'instruction_estimate_caveat': 'Product of rounded per-window log values; this aggregate product is not an exact retirement counter.',
            'window_correlations_not_causal': {key: correlation([row['exclusive_jitMs'] for row in selected], [row.get(key, 0) for row in selected])
                                             for key in ['mesh_decodedPerFrame', 'mesh_skinnedPerFrame', 'phases_entriesPerFrame', 'helper-sample:x87-batch_estimatedMsPerFrame']},
        }
        # Weighted per-window product avoids the covariance lost by multiplying means.
        groups[name]['instruction_estimate_per_frame'] = sum(row['phases_entriesPerFrame']*row['phases_insnsPerEntry']*row['exclusive_frames'] for row in selected)/frames
        exact = [row for row in selected if 'retired_jit_instructions' in row]
        exact_frames = sum(row['exclusive_frames'] for row in exact)
        retired = sum(row['retired_jit_instructions'] for row in exact)
        groups[name]['jit_counter_deltas'] = {
            'frames_with_exact_progress_deltas': exact_frames,
            'retired_guest_instructions': retired,
            'jit_dispatch_entries': sum(row['jit_dispatch_entries'] for row in exact),
            'retired_guest_instructions_per_frame': retired/exact_frames,
            'jit_ns_per_retired_guest_instruction': sum(row['exclusive_jitMs']*row['exclusive_frames']*1e6 for row in exact)/retired,
            'caveat': 'Elapsed JIT ownership normalized by exact progress-counter deltas. Includes generated execution and helper time; not a per-opcode cycle measurement. First window has no preceding progress counter and is excluded.',
        }

    resource_events = [event for event in events if any(item in event['asset'].upper() for item in
                      ['GFX/CABIN/', 'GFX/WILDWEST/', 'LEVELS/HEADER/SNOW', 'LEVELS/HEADER/WILDWEST', '/HMFILES/LOGCABIN', '/HMFILES/EXTRAIN'])]
    clock_values = sorted({(entry['fields'].get('cpuMHz'), entry['fields'].get('gpuMHz'), entry['fields'].get('memMHz'))
                           for entry in configuration if entry['tag'] == 'clocks'})
    report = {
        'log_sha256': hashlib.sha256(raw).hexdigest(), 'source': 'Complete physical r26 user session',
        'window_count': len(rows), 'windows': [windows[row['swaps']] for row in rows],
        'analytical_groups': groups, 'file_events': events, 'resource_events': resource_events,
        'slow_reads': slow, 'hitches': hitches, 'jit_final': jit, 'configuration': configuration,
        'heartbeats': heartbeat,
        'arena_attribution': {
            '4350': {'arena': 'Snow/Ice', 'graphics': 'GFX/CABIN', 'audio': 'AUDSOUNDFX/LEVELS/HEADER/SNOW', 'music': 'AUDMUSIC/HMFILES/LOGCABIN', 'players': 4},
            '8850': {'arena': 'Desert', 'graphics': 'GFX/WILDWEST', 'audio': 'AUDSOUNDFX/LEVELS/HEADER/WILDWEST', 'music': 'AUDMUSIC/HMFILES/EXTRAIN', 'players': 4},
            'evidence': 'User declares Snow then Desert, both 4P. CABIN/LOGCABIN load at ~2100; WILDWEST/EXTRAIN load at ~8117. No intervening arena load before the selected windows.',
            'boundaries': 'File-event swaps are the last observed preceding log swap, not exact open timestamps. Selected 2550..7500 and 8550..11550 windows exclude load/front-end intervals; 7650 and 11700 may contain match ending/transition work. No explicit match-start/end marker exists.',
        },
        'clock_domain_mhz_values': clock_values,
        'clean_exit': any('PASS=1' in line for line in lines),
        'ram_log_no_drops': any('RAM saved' in line and 'droppedBytes=0' in line for line in lines),
        'hot_pc_profile_available': False,
        'limitations': [
            'Selected gameplay intervals are resource- and workload-supported analytical selections, not exact match markers.',
            'Helper estimates overlap JIT and must not be added to the exclusive ledger.',
            'GL wall time includes driver work and waits; asynchronous GPU busy time is not measured.',
            'The disabled r4 sampler and sparse loop-boundary heartbeat PCs cannot locate in-chain hot guest instructions.',
            'r25 and r26 sessions have different duration, combat progression and no captured deterministic input trace; their averages do not measure an A/B speedup.',
            'PASS=1 and clean shutdown cover this session; they are not proof of complete game compatibility or long-run stability.',
        ],
    }
    return report, rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--log', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--r25-analysis', type=Path)
    args = parser.parse_args()
    report, rows = analyze(args.log)
    if args.r25_analysis:
        prior = json.loads(args.r25_analysis.read_text())
        report['r25_reference'] = {'log_sha256': prior['log_sha256'], 'analytical_groups': prior['analytical_groups'],
                                   'comparison_is_matched': False, 'reason': report['limitations'][4]}
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out/'campaign_r26_hardware.json').write_text(json.dumps(report, indent=2)+'\n')
    with (args.out/'campaign_r26_all_windows.csv').open('w', newline='') as stream:
        writer = csv.DictWriter(stream, fieldnames=list(dict.fromkeys(key for row in rows for key in row)))
        writer.writeheader(); writer.writerows(rows)
    print(json.dumps({key: report[key] for key in ['window_count', 'analytical_groups', 'arena_attribution', 'clock_domain_mhz_values', 'clean_exit', 'ram_log_no_drops']}, indent=2))


if __name__ == '__main__':
    main()
