"""Retain the complete r27 session and quantify targets without invented traces."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import re
from analyze_campaign_log import fields, WINDOW_TAGS

ARENAS = {'GFX/CABIN/CABIN.XMF':'Snow/Ice', 'GFX/WILDWEST/WEST.XMF':'Wild West',
          'GFX/SHIP/SHIP.XMF':'Ship', 'GFX/KITCHEN/KITCHEN.XMF':'Kitchen'}


def analyze(path, four_tom_confirmed=False):
    raw=path.read_bytes();lines=raw.decode('utf-8-sig').splitlines()
    windows={};events=[];hitches=[];slow=[];config=[];final=[]
    arena='front-end/unassigned';epoch=0;last=0;first_window={}
    for number,line in enumerate(lines,1):
        match=re.match(r'\[([^]]+)\]',line);tag=match[1] if match else ''
        data=fields(line)
        if 'swaps' in data:last=data['swaps']
        if tag=='file':
            match=re.search(r'OPEN\s+(.*?)\s+->',line)
            if match:
                asset=match[1].replace('\\','/');asset=re.sub(r'^[A-Za-z]:/','',asset).lstrip('/')
                if asset.upper() in ARENAS:arena=ARENAS[asset.upper()];epoch+=1
                elif asset.upper()=='AUDMUSIC/HMFILES/COTTCLUB.XMH' and arena!='front-end/unassigned':
                    arena='front-end/unassigned';epoch+=1
                events.append({'line':number,'last_observed_swap':last,'asset':asset,'resource_epoch':arena,'epoch':epoch})
        if tag in WINDOW_TAGS and 'swaps' in data:
            row=windows.setdefault(last,{'swaps':last,'resource_epoch':arena,'epoch':epoch})
            key=tag+(':'+data['helper'] if tag=='helper-sample' else '')
            assert key not in row,(last,key)
            row[key]=data
            if tag=='exclusive':
                assert abs(data['wallMs']-data['accountedMs'])<.002
                first_window.setdefault(epoch,last)
        if tag in {'exclusive-hitch','hitch'}:hitches.append({'line':number,'tag':tag,**data})
        if tag=='read-slow':slow.append({'line':number,**data})
        if tag in {'config','timing','clocks','profile','block-profile','render-scale','loading-config'}:
            config.append({'line':number,'tag':tag,'fields':data,'text':line})
        if tag=='jit' and 'final:' in line:final.append(line)
    rows=[];previous=None
    for swap,w in sorted(windows.items()):
        if 'exclusive' not in w:continue
        row={k:w[k] for k in ['swaps','resource_epoch','epoch']}
        row['within_first_two_epoch_windows']=swap-first_window[w['epoch']]<300
        for tag,data in w.items():
            if isinstance(data,dict):row.update({tag+'_'+k:v for k,v in data.items() if k!='swaps'})
        if 'progress' in w:
            current=w['progress']
            if previous and swap-previous['swaps']==w['exclusive']['frames']:
                row['guest_jit_insns']=current['jitInsns']-previous['jitInsns']
                row['jit_dispatch_entries']=current['jitEntries']-previous['jitEntries']
                row['elapsed_jit_ns_per_guest_insn']=row['exclusive_jitMs']*1e6*row['exclusive_frames']/row['guest_jit_insns']
            previous=current
        rows.append(row)
    groups={}
    for name in dict.fromkeys(r['resource_epoch'] for r in rows):
        chosen=[r for r in rows if r['resource_epoch']==name];frames=sum(r['exclusive_frames'] for r in chosen)
        def mean(key):return sum(r.get(key,0)*r['exclusive_frames'] for r in chosen)/frames
        groups[name]={'windows':len(chosen),'frames':frames,'first_window':chosen[0]['swaps'],'last_window':chosen[-1]['swaps'],
                      'scope':'Resource epoch windows, including transitions; not claimed pure gameplay or a matched A/B capture.'}
        groups[name]['weighted_phase_ms']={k:mean('exclusive_'+k) for k in windows[chosen[0]['swaps']]['exclusive'] if k.endswith('Ms')}
    targets={}
    for swap,expected in [(3450,'Snow/Ice'),(8700,'Wild West'),(14100,'Ship')]:
        w=windows[swap];assert w['resource_epoch']==expected,(swap,w['resource_epoch'])
        ex=w['exclusive'];nonjit=ex['wallMs']-ex['jitMs']
        targets[str(swap)]={'arena':expected,'actual_r27':ex,'actual_mesh':w['mesh'],'actual_thread_time':w['thread-time'],
                            'nonjit_ms':nonjit,'jit_reduction_fraction_required_for_6ms':1-6/ex['jitMs'],
                            'total_if_jit_exactly_6ms_other_costs_unchanged':nonjit+6,
                            'additional_nonjit_reduction_to_16_667ms':max(0,nonjit+6-16.667),
                            'caveat':'Budget arithmetic only, not a measured optimized frame or prediction of additive real changes.'}
    result={'log_sha256':hashlib.sha256(raw).hexdigest(),'source':'Physical r27 /0.77.0-rc1 user session',
            'window_count':len(rows),'retained_frames':sum(r['exclusive_frames'] for r in rows),
            'windows':[windows[r['swaps']] for r in rows],'resource_groups':groups,'file_events':events,
            'slow_reads':slow,'hitches':hitches,'configuration':config,'jit_final':final,'target_windows':targets,
            'actual_hot_block_trace_available':any('[block-profile] top=' in line for line in lines),
            'per_frame_p95_ms':None,'per_frame_p99_ms':None,
            'percentile_limitation':'Window averages/peaks/over50 counts cannot recover frame P95/P99 or deadline misses.',
            'clean_exit':any('PASS=1' in line for line in lines),'ram_log_no_drops':any('RAM saved' in line and 'droppedBytes=0' in line for line in lines),
            'primary_jit_target_ms':6.0,'fallback_target_selected':False,'new_performance_target_achieved':False,
            'user_confirmed_scenario':({'players':4,'characters':['Tom']*4,'arenas':['Snow/Ice','Wild West','Ship'],
                                        'provenance':'User confirmation on 2026-10-17; roster is not independently encoded in log.'}
                                       if four_tom_confirmed else None),
            'limitations':['Helpers overlap JIT; do not double count.','No measured GPU busy time.',
                           'Resource-event swaps are preceding log positions, not exact match boundaries.',
                           'Exact input sequence is absent; no invented workload frequencies.',
                           'Different hardware sessions are not a matched performance comparison.']}
    return result,rows


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--log',type=Path,required=True);p.add_argument('--out',type=Path,required=True)
    p.add_argument('--four-tom-confirmed',action='store_true',help='Attach the user-confirmed four-Tom scenario; not inferred from timing data')
    a=p.parse_args()
    r,rows=analyze(a.log,a.four_tom_confirmed);a.out.mkdir(parents=True,exist_ok=True)
    (a.out/'locked60_r27_hardware.json').write_text(json.dumps(r,indent=2)+'\n',encoding='utf-8')
    with (a.out/'locked60_r27_all_windows.csv').open('w',encoding='utf-8',newline='') as f:
        w=csv.DictWriter(f,fieldnames=list(dict.fromkeys(k for row in rows for k in row)));w.writeheader();w.writerows(rows)
    print(json.dumps({k:r[k] for k in ['window_count','retained_frames','resource_groups','target_windows','actual_hot_block_trace_available','clean_exit','ram_log_no_drops']},indent=2))


if __name__=='__main__':main()
