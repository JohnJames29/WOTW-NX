"""Bounded block-emission stress for short native x87 islands."""
import argparse,json,struct
from pathlib import Path
from jit_workload_tests import setup,run

def get(e,s,n=8):return int.from_bytes(e.uc.mem_read(e.symbol(s),n),'little')

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--candidate',required=True);p.add_argument('--report',required=True)
    a=p.parse_args();e=setup(a.candidate);e.uc.hook_del(e.counter_hook);rows=[]
    for name,op in [('add','d806'),('multiply','d80e'),('divide','d836'),('sqrt','d9fa'),('store','d917')]:
        code=bytes.fromhex('d906')+bytes.fromhex(op+' 90')*96+bytes.fromhex('ddd8 c3')
        old=get(e,'g_nEmitFailE');start=get(e,'g_codeUsedE')
        r=run(e,code,1)
        failed=get(e,'g_nEmitFailE')-old
        assert failed==0,(name,failed)
        rows.append({'case':name,'native_emission_failures':failed,'code_bytes':get(e,'g_codeUsedE')-start,'retired':r['steps']})
    report={'passed':True,'cases':rows,'switch_performance_measured':False}
    Path(a.report).write_text(json.dumps(report,indent=2)+'\n');print(report,flush=True)
if __name__=='__main__':main()
