"""Differential x87 ISA tests; ARM64 counts are not Switch cycle measurements."""
import argparse, hashlib, json, struct
from pathlib import Path
from jit_workload_tests import setup,run
from unicorn import UC_HOOK_CODE

def workload(body):
    return bytes.fromhex(body+' 83c604 83c704 49')+bytes([0x75,(-len(bytes.fromhex(body))-9)&255,0xc3])

def exercise(path):
    e=setup(path);u=e.uc;u.hook_del(e.counter_hook)
    # Includes C++ helpers and dispatcher, while compilation remains excluded.
    e.counter_hook=u.hook_add(UC_HOOK_CODE,e._instruction)
    codes={
        'normal_contiguous':workload('d906 d80e d806 d91f'),
        'two_op_pairs':workload('d906 d80e 90 d806 d91f'),
        'isolated_ops':workload('d906 90 d80e 90 d806 90 d91f'),
        'cross_block_ops':workload('d906 eb00 d80e eb00 d806 eb00 d91f'),
        'fild32':workload('db06 d80e d91f'),
        'fild16':workload('df06 d80e d91f'),
        'fild64':workload('df2e d80e d91f'),
        'fild32_singletons':workload('db06 90 d80e 90 d91f'),
        'masked_zero_divisor':workload('d9e8 d9ee def9 d91f'),
    }
    results=[]
    for name,code in codes.items():
        for pressure in (1,4):
            r=run(e,code,pressure*64)
            e.call(e.BASE+e.symbols['_ZN2tj6engine17X87FastFlushImageEPh'][0],e.CPU+40)
            cpu=bytes(u.mem_read(e.CPU,276))
            results.append({'workload':name,'iterations':pressure*64,'guest_steps':r['steps'],
                'state_sha256':hashlib.sha256(cpu+r['memory']).hexdigest(),
                'arm64_instructions':r['instructions']})
        print(name,'passed',flush=True)
    return results

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--baseline',required=True);p.add_argument('--candidate',required=True);p.add_argument('--report',required=True)
    a=p.parse_args();old=exercise(a.baseline);new=exercise(a.candidate)
    for x,y in zip(old,new):
        assert x['guest_steps']==y['guest_steps'] and x['state_sha256']==y['state_sha256'],(x,y)
    Path(a.report).write_text(json.dumps({'passed':True,'baseline':old,'candidate':new,
        'baseline_elf_sha256':hashlib.sha256(Path(a.baseline).read_bytes()).hexdigest(),
        'candidate_elf_sha256':hashlib.sha256(Path(a.candidate).read_bytes()).hexdigest(),
        'switch_timings_measured':False,'state_memory_and_guest_accounting_identical':True},indent=2)+'\n')
    for x,y in zip(old,new):print(x['workload'],x['iterations'],x['arm64_instructions'],y['arm64_instructions'],flush=True)
if __name__=='__main__':main()
