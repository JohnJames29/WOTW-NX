"""Exercise exact and refused FILD64 ranges; counts are not Switch timings."""
import argparse,hashlib,json,struct
from pathlib import Path
from jit_workload_tests import setup
from maximum_fp_edge_tests import execute
from unicorn import UC_HOOK_CODE

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--baseline',required=True);p.add_argument('--candidate',required=True);p.add_argument('--report',required=True)
    a=p.parse_args();old=setup(a.baseline);new=setup(a.candidate)
    for e in [old,new]:
        e.uc.hook_del(e.counter_hook);e.counter_hook=e.uc.hook_add(UC_HOOK_CODE,e._instruction)
    rows=[];code=bytes.fromhex('d9e8 ddd8')+bytes.fromhex('df2e d91f')*64+b'\xc3'
    for v in [-(1<<63),-(1<<53)-1,-(1<<53),-123456,-1,0,1,123456,(1<<53),(1<<53)+1,(1<<63)-1]:
        execute(old,code,struct.pack('<q',v));execute(new,code,struct.pack('<q',v))
        x=execute(old,code,struct.pack('<q',v),invalidate=False)
        y=execute(new,code,struct.pack('<q',v),invalidate=False);assert x==y,v
        rows.append({'integer':v,'exact_fast_range':-(1<<53)<=v<=(1<<53),
            'baseline_arm64_instructions':old.maximum_fp_count,'candidate_arm64_instructions':new.maximum_fp_count})
    report={'passed':True,'cases':len(rows),'results':rows,'switch_performance_measured':False,
        'baseline_elf_sha256':hashlib.sha256(Path(a.baseline).read_bytes()).hexdigest(),
        'candidate_elf_sha256':hashlib.sha256(Path(a.candidate).read_bytes()).hexdigest()}
    Path(a.report).write_text(json.dumps(report,indent=2)+'\n');print(report,flush=True)
if __name__=='__main__':main()
