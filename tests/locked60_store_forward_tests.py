"""Exercise immediate guest store-to-FLD forwarding and conservative exclusions."""
import argparse,hashlib,json,struct
from pathlib import Path
from jit_workload_tests import setup
from maximum_fp_edge_tests import execute

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ['baseline','candidate','report']:p.add_argument('--'+n,type=Path,required=True)
    a=p.parse_args();old,new=setup(a.baseline),setup(a.candidate)
    for e in [old,new]:e.uc.hook_del(e.counter_hook)
    bodies=['8b06 8907 d907 dd1f dfe0 c3','8b06 89442420 d9442420 dd1f dfe0 c3',
        '8b06 89478c d9478c dd1f dfe0 c3','8b06 89048f d9048f dd1f dfe0 c3',
        '8b06 648907 64d907 dd1f dfe0 c3',
        '8b06 8907 31c0 d907 dd1f dfe0 c3', # intervening writer: must not forward
        '8b06 668907 d907 dd1f dfe0 c3',   # partial store: must not forward
        '8b06 8907 dd07 dd1f dfe0 c3']     # m64 read: must not forward
    bits=[0,0x80000000,1,0x7fffff,0x800000,0x3f800001,0xbf800001,0x7f7fffff,0x7f800000,0x7f801234,0x7fc01234]
    n=0;digest=hashlib.sha256()
    for i,text in enumerate(bodies):
        # Prime the same owner before the store. All original store and class
        # checks still execute, including unusual CW, aliases and faults.
        code=bytes.fromhex('d9e8 ddd8 90 '+text)
        for value in bits:
            for dest in [0x40000,0x40001,0x80040000,0xa0040000,0x1003e,0x20fffc,0x20ffff,0xffffffff]:
                for cw in [0x027f,0x037f]:
                    args=dict(cw=cw,dest_ea=dest)
                    x=execute(old,code,struct.pack('<I',value),**args);xr=bytes(old.uc.mem_read(old.RAM,0x200000))
                    y=execute(new,code,struct.pack('<I',value),**args);yr=bytes(new.uc.mem_read(new.RAM,0x200000))
                    assert x==y and xr==yr,(i,hex(value),hex(dest),cw)
                    digest.update(y);digest.update(yr);n+=1
        print('store form',i,'passed',flush=True)
    r={'passed':True,'cases':n,'full_guest_ram_and_cpu_fpu_fault_retirement_equal':True,'state_sha256':digest.hexdigest(),
       'baseline_elf_sha256':hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
       'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'switch_performance_measured':False}
    a.report.write_text(json.dumps(r,indent=2)+'\n',encoding='utf-8');print(json.dumps(r),flush=True)

if __name__=='__main__':main()
