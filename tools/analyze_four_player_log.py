"""Summarize supplied Switch measurements; do not infer GPU time from CPU timers."""
import argparse,hashlib,json,re,statistics
from pathlib import Path
def analyze(path):
    data=Path(path).read_bytes();text=data.decode('utf-8-sig',errors='replace');records={}
    for line in text.splitlines():
        m=re.match(r'^\[([^\]]+)\] (.*)',line)
        if not m:continue
        fields=dict(re.findall(r'(\w+)=([^\s]+)',m[2]))
        for k,v in list(fields.items()):
            try:fields[k]=float(v) if '.' in v else int(v)
            except ValueError:pass
        records.setdefault(m[1],[]).append(fields)
    relevant={tag:[r for r in rows if 3000<=r.get('swaps',r.get('swap',0))<=3900] for tag,rows in records.items()}
    selected=[]
    for perf in relevant.get('perf',[]):
        swap=perf['swaps'];row={'swaps':swap}
        for tag in ['perf','phases','r16-math','loading','exclusive','thread-time']:
            row.update(next((r for r in relevant.get(tag,[]) if r.get('swaps')==swap),{}))
        if 'publicationsPerFrame' in row and 'registerReuseEntriesPerFrame' in row:
            row['legacy_fp_diagnostic_instructions_per_frame']=8*row['publicationsPerFrame']+4*row['registerReuseEntriesPerFrame']
        selected.append(row)
    report={'log_sha256':hashlib.sha256(data).hexdigest(),'selected_swap_range':[3000,3900],
      'windows':selected,'hitches':records.get('hitch',[]),'exclusive_hitches':records.get('exclusive-hitch',[]),
      'configuration':records.get('config',[]),'timing_configuration':records.get('timing',[]),
      'clock_windows':records.get('clocks',[]),'switch_measurements':True,
      'gpu_busy_time_measured':False,'r24_fps_measured':bool(records.get('exclusive')),
      'limitations':['Old phases overlap; otherMs includes I/O and untimed host/GL work.',
        'JIT counts are retired instructions, not cycles or function timings.',
        'Thread offCpuMs includes scheduling and waits, not exclusively GPU waits.',
        'Helper-sample estimates overlap jitMs; never add them to the exclusive sum.']}
    if selected:
        report['selected_frame_ms_mean']=statistics.mean(r['frameMs'] for r in selected)
    return report
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('log',type=Path);p.add_argument('--report',type=Path,required=True)
    a=p.parse_args();r=analyze(a.log);a.report.write_text(json.dumps(r,indent=2)+'\n');print(json.dumps({k:v for k,v in r.items() if k not in ['hitches','clock_windows','windows','exclusive_hitches']},indent=2))
if __name__=='__main__':main()
