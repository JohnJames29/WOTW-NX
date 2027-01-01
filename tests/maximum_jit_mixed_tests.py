"""Full production JIT: mixed x87/SSE residency and guard regressions.

Only instruction work is measured; these are not match/FPS benchmarks.
"""
import argparse, hashlib, json
from pathlib import Path
from jit_workload_tests import setup, run


def loop(body):
    b=bytes.fromhex(body)
    assert len(b)<120
    return b+bytes([0x49,0x75,(-len(b)-3)&255,0xc3])


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--baseline',required=True);p.add_argument('--candidate',required=True);p.add_argument('--report',required=True)
    a=p.parse_args();old=setup(a.baseline);new=setup(a.candidate);rows=[]
    workloads=[
        ('packed',loop('0f2806 0f59c1 0f58c2 0fc6c01b 0f2907 83c610 83c710')),
        ('x87_sse_bridge',loop('d906 0f2806 0f59c1 d80e 0f58c2 0fc6c01b d806 0f2907 d917 d906 0f28c0 d8c1 d91f ddd8 83c610 83c710')),
        ('x87_sse_cross_block',loop('d906 eb00 0f2806 0f59c1 d80e eb00 0f58c2 0fc6c01b d806 0f2907 d91f 83c610 83c710')),
        ('x87_shift_cdq',loop('d906 d80e d806 d91f 89f0 c1e803 99 83c610 83c710')),
    ]
    for name,code in workloads:
        for pressure in [1,2,3,4,64]:
            x=run(old,code,pressure*64);y=run(new,code,pressure*64)
            for runner,result in [(old,x),(new,y)]:
                runner.call(runner.BASE+runner.symbols['_ZN2tj6engine17X87FastFlushImageEPh'][0],runner.CPU+40)
                result['cpu']=bytes(runner.uc.mem_read(runner.CPU,276))
            assert x['cpu']==y['cpu'] and x['memory']==y['memory'] and x['steps']==y['steps'],(name,pressure,x['cpu'].hex(),y['cpu'].hex())
            rows.append({'workload':name,'loop_pressure':pressure,'guest_steps':x['steps'],
                'baseline_arm64_instructions':x['instructions'],'candidate_arm64_instructions':y['instructions'],
                'state_sha256':hashlib.sha256(y['cpu']+y['memory']).hexdigest()})
            print(rows[-1],flush=True)
    Path(a.report).write_text(json.dumps({'passed':True,'workloads':rows,'switch_performance_measured':False,
        'baseline_elf_sha256':hashlib.sha256(Path(a.baseline).read_bytes()).hexdigest(),
        'candidate_elf_sha256':hashlib.sha256(Path(a.candidate).read_bytes()).hexdigest(),
        'description':'Production JIT, translated x86 and emitted ARM64, mixed FP/register dependencies. Loop pressure is an iteration count; it is not multiplayer simulation.'},indent=2)+'\n')


if __name__=='__main__':main()
