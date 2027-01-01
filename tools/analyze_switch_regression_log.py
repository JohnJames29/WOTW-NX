"""Summarize supplied Switch logs without inventing absent frame measurements."""
import argparse
import hashlib
import json
import re
import statistics
from pathlib import Path


def analyze(path):
    raw=path.read_bytes();text=raw.decode('utf-8-sig');hitches=[];perf=[]
    for line in text.splitlines():
        if not line.startswith(('[hitch]','[perf]')):continue
        row={k:float(v) for k,v in re.findall(r'(\w+)=([0-9.]+)',line)}
        if line.startswith('[hitch]'):hitches.append(row)
        if line.startswith('[perf]'):perf.append(row)
    span=[r for r in hitches if 23<=r['swap']<=38]
    complete=len(span)==16 and {int(r['swap']) for r in span}==set(range(23,39))
    match=re.search(r'pbDraws=(\d+)',text);total=re.search(r'insns=(\d+) \(([0-9.]+)% of (\d+) executed\)',text)
    out={'log_sha256':hashlib.sha256(raw).hexdigest(),'logged_hitches':len(hitches),
         'ram_log_active_values':sorted({int(r['ramLog']) for r in hitches if 'ramLog' in r}),
         'world_pushbuffer_draws':int(match[1]) if match else None,'perf_windows':perf,
         'buffer_activation_message_present':'gameplay diagnostics now retained in RAM' in text,
         'ram_tail_saved':'RAM saved receivedBytes=' in text,
         'notes':'Hitch-only logs do not establish average FPS or percentiles for unlogged frames.'}
    if complete:out['complete_swaps_23_38']={'frames':16,'median_frame_ms':statistics.median(r['frameMs'] for r in span),
         'min_frame_ms':min(r['frameMs'] for r in span),'max_frame_ms':max(r['frameMs'] for r in span),
         'median_other_ms':statistics.median(r['otherMs'] for r in span)}
    if total:out['guest_instructions']={'jit':int(total[1]),'total':int(total[3]),'fraction_native':int(total[1])/int(total[3])}
    return out


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('log',type=Path);p.add_argument('--comparison',type=Path);p.add_argument('--out',type=Path)
    a=p.parse_args();report=analyze(a.log)
    if a.comparison:report={'baseline':report,'candidate':analyze(a.comparison),'controlled_match_conditions_verified_by_tool':False}
    if a.out:a.out.write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))


if __name__=='__main__':main()
