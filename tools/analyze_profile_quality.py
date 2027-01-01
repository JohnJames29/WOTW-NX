"""Read-only quality audit for the pending physical profile capture.

Only this isolated output directory is written. Missing counters produce null
rates, not invented zero drops. Top-16 rows are a censored histogram, not a full
time distribution. This does not recommend or modify a runtime.
"""
import argparse
import collections
import hashlib
import importlib.util
import json
from pathlib import Path
import re
import sys
sys.dont_write_bytecode = True


def ratio(numerator, denominator):
    return numerator/denominator if denominator else None


def quality(data):
    completed=data['samples']; invalid=data['invalidLedger']; drops=data['drops']
    stored=completed-invalid-drops
    top_samples=sum(row['samples'] for row in data['top_blocks'])
    return {
        'valid_completed_samples':completed-invalid,
        'stored_samples':stored,
        'table_drop_fraction_of_valid_completed':ratio(drops,completed-invalid),
        'table_drop_fraction_of_all_completed':ratio(drops,completed),
        'invalid_ledger_fraction_of_completed':ratio(invalid,completed),
        'cancellation_fraction_of_closed_or_cancelled':ratio(data['cancelled'],completed+data['cancelled']),
        'printed_top_samples':top_samples,
        'printed_top_sample_count_coverage':ratio(top_samples,stored),
        'pending_change_inferred_from_start_balance':data['starts']-completed-data['cancelled'],
        'clock_read_balance_error':data['clockReads']-data['starts']-completed,
        'stored_count_nonnegative':stored>=0,
        'printed_samples_within_stored':0<=top_samples<=stored,
        'reported_top_own_ms':sum(row['ownMs'] for row in data['top_blocks']),
        'unprinted_own_time_fraction':None,
        'unprinted_own_time_reason':'Full histogram own-time sum is not printed; top-16 count coverage is not time coverage.',
    }


def analyze(log, tool):
    raw=log.read_bytes();text=raw.decode('utf-8-sig')
    spec=importlib.util.spec_from_file_location('read_only_block_parser',tool)
    module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
    # Existing analyzer expects game-relative resource paths; actual file log
    # includes D:\. Normalize a read-only string only, never the supplied log.
    normalized=re.sub(r'(?m)^(\[file\]\s+OPEN\s+)[A-Za-z]:[\\/]',r'\1',text)
    parsed=module.parse(normalized)
    for window in parsed['windows']:
        window['quality']=quality(window)
    totals=parsed['totals']
    if parsed['windows']:
        total_view={key:totals.get(key,0) for key in ['starts','samples','cancelled','drops','clockReads','invalidLedger','crossedWindows']}
        total_view['top_blocks']=[row for window in parsed['windows'] for row in window['top_blocks']]
        overall=quality(total_view)
    else:
        overall=None
    by_arena={}
    for arena in dict.fromkeys(window['resource_epoch'] for window in parsed['windows']):
        windows=[window for window in parsed['windows'] if window['resource_epoch']==arena]
        total_view={key:sum(window[key] for window in windows) for key in ['starts','samples','cancelled','drops','clockReads','invalidLedger','crossedWindows']}
        total_view['top_blocks']=[row for window in windows for row in window['top_blocks']]
        by_arena[arena]={'windows':len(windows),'totals':{key:value for key,value in total_view.items() if key!='top_blocks'},'quality':quality(total_view)}

    dispatch_windows=[];current={};arena='front-end/unassigned'
    for line in normalized.splitlines():
        if line.startswith('[file]'):
            match=re.search(r'OPEN\s+(.*?)\s+->',line)
            asset=match[1].replace('\\','/').upper().lstrip('/') if match else ''
            if asset in module.ARENAS:arena=module.ARENAS[asset]
            elif asset=='AUDMUSIC/HMFILES/COTTCLUB.XMH':arena='front-end/unassigned'
        match=re.match(r'^\[(profile(?:-window)?)\]\s+(.*)$',line)
        if not match:continue
        tag,body=match.groups();fields=dict(module.KV.findall(body))
        if body.startswith('SNAP '):
            current[tag]={'tag':tag,'resource_epoch':arena,'metadata':fields,'top_buckets':[]}
            for key in ['f','from','dispatches','samples','drops']:
                current[tag][key]=int(fields[key])
            accepted=current[tag]['samples'];dropped=current[tag]['drops']
            current[tag]['table_drop_fraction']=ratio(dropped,accepted+dropped)
            dispatch_windows.append(current[tag])
        elif body.startswith('top') and tag in current:
            pc=int(fields['eip'],16)
            current[tag]['top_buckets'].append({'bucket_start':hex(pc),'bucket_end_inclusive':hex(pc+63),
                 'samples':int(fields['samples']),'share_percent':float(fields['share'].rstrip('%')),
                 'avg_us':float(fields['avgUs']),'aligned_to_64_bytes':pc%64==0})

    return {'source_log_sha256':hashlib.sha256(raw).hexdigest(),
        'parser_sha256':hashlib.sha256(tool.read_bytes()).hexdigest(),
        'normalization':'Read-only removal of a leading Xbox drive prefix from file-open records for arena detection.',
        'block_profile_present':bool(parsed['windows']),'block_analysis':parsed,
        'block_quality_overall':overall,'block_quality_by_resource_epoch':by_arena,
        'dispatch_profiles':dispatch_windows,
        'interpretation':[
            'Block header samples means completed boundaries, including table drops and invalid-ledger samples. Stored=completed-invalid-drops.',
            'Dispatch header samples means accepted histogram samples. Its table drop denominator is accepted+dropped, not accepted.',
            'Lifetime table fill and 32-probe overflow can preferentially exclude newly encountered blocks; do not uniformly rescale missing costs.',
            'Top-16 absent PCs are unreported, not zero. A top-16 aggregate is a lower bound on retained histogram observations for that PC.',
            'Block ownMs includes outgoing/next-entry and sampling seams and possible OS descheduling; nested exclusive phases are subtracted only with phaseTiming=1.',
            'Clock-pair calibration is not full boundary calibration. Keep raw measurements; do not subtract a guessed fixed per-sample cost.',
            'Do not sum cumulative profile snapshots together or combine profile and profile-window totals. Block-profile headers are window deltas.',
            'Dispatch PCs describe 64-byte buckets containing chain entry contexts, not exact block entries or whole-function hotspots.',
            'Close-window attribution can cross resource boundaries; inspect crossedWindows and exclude mixed transition windows when ranking arenas.',
        ]}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--log',type=Path,required=True)
    parser.add_argument('--parser',type=Path,default=Path(__file__).resolve().with_name('analyze_block_profile.py'))
    parser.add_argument('--out',type=Path,required=True)
    args=parser.parse_args();result=analyze(args.log,args.parser)
    args.out.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({key:result[key] for key in ['block_profile_present','block_quality_overall','block_quality_by_resource_epoch']},indent=2))


if __name__=='__main__':main()
