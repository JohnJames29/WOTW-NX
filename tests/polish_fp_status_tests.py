"""FNSTSW AX differential across status/control words and no-wait paths."""
import argparse,hashlib,json,random,struct
from pathlib import Path
from jit_workload_tests import setup
from maximum_fp_edge_tests import execute

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--baseline',required=True);p.add_argument('--candidate',required=True);p.add_argument('--report',required=True)
    a=p.parse_args();old=setup(a.baseline);new=setup(a.candidate)
    for e in [old,new]:e.uc.hook_del(e.counter_hook)
    r=random.Random(0x53574158)
    statuses=[0,0xffff,0x8080,0x3fff,0x7f00,0x200,0x20]+[1<<i for i in range(16)]+[r.randrange(65536) for _ in range(100)]
    controls=[0x027f,0x017f,0x037f,0x067f,0x0a7f,0x0e7f,0x027e,0,0xffff]
    digest=hashlib.sha256();n=0
    for cw in controls:
        for sw in statuses:
            for eax in [0x12345678,0xa5a50000]:
                code=b'\xb8'+struct.pack('<I',eax)+bytes.fromhex('dfe0 c3')
                x=execute(old,code,b'',cw=cw,sw=sw,tw=0xaaaa)
                y=execute(new,code,b'',cw=cw,sw=sw,tw=0xaaaa)
                assert x==y,(hex(cw),hex(sw),hex(eax),[(i,a,b) for i,(a,b) in enumerate(zip(x,y)) if a!=b][:15])
                digest.update(y);n+=1
        print('CW',hex(cw),'passed',flush=True)
    # The low AX result is the following memory EA; the existing batch split
    # must reload/use this new value before calculating the next instruction.
    for sw in [0,0x20,0x4000,0xffff]:
        code=bytes.fromhex('b800000300 dfe0 d900 d91f c3')
        x=execute(old,code,b'',sw=sw);y=execute(new,code,b'',sw=sw);assert x==y,sw;n+=1;digest.update(y)
    report={'passed':True,'cases':n,'status_patterns':len(statuses),'control_words':controls,
        'no_wait_unmasked_exceptions_and_eax_address_dependency_tested':True,
        'state_memory_retire_and_fault_results_identical':True,'result_sha256':digest.hexdigest(),
        'switch_performance_measured':False,
        'baseline_elf_sha256':hashlib.sha256(Path(a.baseline).read_bytes()).hexdigest(),
        'candidate_elf_sha256':hashlib.sha256(Path(a.candidate).read_bytes()).hexdigest()}
    Path(a.report).write_text(json.dumps(report,indent=2)+'\n');print(report,flush=True)
if __name__=='__main__':main()
