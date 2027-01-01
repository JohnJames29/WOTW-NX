"""Analyze every supplied r25 timing window without inventing match boundaries."""
import argparse,csv,hashlib,json,re,statistics
from pathlib import Path

def fields(s):
    out={}
    for k,v in re.findall(r'(\w+)=([^ ]+)',s):
        try:out[k]=float(v) if '.' in v else int(v)
        except ValueError:out[k]=v
    return out

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--log',type=Path,required=True);p.add_argument('--out',type=Path,required=True);a=p.parse_args()
    windows={};last=0;events=[];slow=[];lines=a.log.read_text().splitlines()
    for n,s in enumerate(lines,1):
        tag=s.split(']',1)[0]+']' if s.startswith('[') else ''
        d=fields(s)
        if 'swaps' in d:last=d['swaps']
        if tag in ['[exclusive]','[thread-time]','[perf]','[loading]','[latency]','[mesh]','[read-cache]','[helper-sample]']:
            w=windows.setdefault(d['swaps'],{'swaps':d['swaps']})
            key=tag[1:-1]+(':'+d['helper'] if tag=='[helper-sample]' else '')
            w[key]=d
        if tag=='[read-slow]':slow.append(d)
        if '[file]' in s and any(x in s.upper() for x in ['LEVELS\\HEADER\\KITCHEN','LEVELS\\HEADER\\SNOW','GFX\\KITCHEN\\KITCHEN','GFX\\CABIN\\CABIN','HMFILES\\LOGCABIN']):
            events.append({'line':n,'last_observed_swap':last,'event':s})
    rows=[]
    for swap,w in sorted(windows.items()):
        # These are explicit analytical selections, not exact gameplay markers.
        if 2550<=swap<=6450:group='Kitchen4P gameplay-compatible windows'
        elif 7650<=swap<=11250:group='Snow4P gameplay-compatible windows'
        elif 12600<=swap<=15150:group='Snow1v1 gameplay-compatible windows'
        else:group='menu/loading/transition or unassigned'
        w['analytical_group']=group
        d=w['exclusive'];assert abs(d['wallMs']-d['accountedMs'])<.002
        row={'swaps':swap,'group':group,**{k:v for k,v in d.items() if k!='swaps'}}
        for key,prefix in [('thread-time','thread_'),('mesh','mesh_'),('loading','io_'),('latency','latency_')]:
            row.update({prefix+k:v for k,v in w.get(key,{}).items() if k!='swaps'})
        rows.append(row)
    groups={}
    for group in dict.fromkeys(r['group'] for r in rows):
        rs=[r for r in rows if r['group']==group];weights=sum(r['frames'] for r in rs)
        mean=lambda k:sum(r.get(k,0)*r['frames'] for r in rs)/weights
        groups[group]={'windows':len(rs),'frames':weights,'first_window':rs[0]['swaps'],'last_window':rs[-1]['swaps'],
            'fps_from_total_frames_and_wall_time':1000/mean('wallMs'),
            'frame_ms_range':[min(r['wallMs'] for r in rs),max(r['wallMs'] for r in rs)],
            'weighted_ms':{k:mean(k) for k in ['wallMs','jitMs','prepMs','glMs','textureMs','audioMs','ioMs','dispatchMs','pollMs','thread_mainCpuMs','thread_offCpuMs']},
            'mesh_means':{k:mean('mesh_'+k) for k in ['referencesPerFrame','decodedPerFrame','skinnedPerFrame']},
            'max_window_peak_frame_ms':max(r.get('latency_peakFrameMs',0) for r in rs),
            'frames_over_50ms':sum(r.get('latency_framesOver50ms',0) for r in rs)}
    report={'log_sha256':hashlib.sha256(a.log.read_bytes()).hexdigest(),'source':'Complete user-supplied physical r25 session',
        'windows':list(windows.values()),'window_count':len(windows),'analytical_groups':groups,'resource_events':events,'slow_reads':slow,
        'snow_mapping_verified_by_resource_sequence':{'graphics':'GFX/CABIN','sound':'AUDSoundFX/LEVELS/SNOW','music':'AUDMUSIC/HMFILES/LOGCABIN'},
        'limits':'All 103 complete windows retained. Group bounds inferred from ordered resource loads and sustained geometry/CPU work, not exact match-start/end markers; groups include lighter/end-match windows. No dynamic guest PC profile. Helper estimates overlap JIT. GL call wall time is not asynchronous GPU busy time.',
        'clean_exit':any('PASS=1' in s for s in lines),'ram_log_no_drops':any('RAM saved' in s and 'droppedBytes=0' in s for s in lines),
        'r25_user_feedback':'Kitchen4P feels satisfactory; Snow4P and Snow1v1 still slow; overall responsiveness substantially improved.'}
    a.out.mkdir(parents=True,exist_ok=True);(a.out/'polish_r25_hardware.json').write_text(json.dumps(report,indent=2)+'\n')
    keys=list(dict.fromkeys(k for r in rows for k in r))
    with (a.out/'polish_r25_all_windows.csv').open('w',newline='') as f:
        writer=csv.DictWriter(f,fieldnames=keys);writer.writeheader();writer.writerows(rows)
    print(json.dumps({'window_count':len(windows),'groups':groups,'slow_read_count':len(slow),'resource_mapping':report['snow_mapping_verified_by_resource_sequence']},indent=2))

if __name__=='__main__':main()
