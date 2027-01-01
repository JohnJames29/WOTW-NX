"""Compare graceful first-load faults; optionally reproduce the historical r25 fatal."""
import argparse,hashlib,json,struct
from pathlib import Path
from polish_cpu_tests import Runner
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_X0,UC_ARM64_REG_PC

def exercise(path,expect_fatal):
    r=Runner(path);e=r.e;u=r.u;exits=[]
    def fatal(u,pc,size,data):
        exits.append(u.reg_read(UC_ARM64_REG_X0));u.reg_write(UC_ARM64_REG_PC,e.STOP)
    addr=e.BASE+e.symbols['_Exit'][0];u.hook_add(UC_HOOK_CODE,fatal,begin=addr,end=addr)
    n=0;states=[]
    for code,size in [(bytes.fromhex('8b06'),4),(bytes.fromhex('668b06'),2),(bytes.fromhex('8a06'),1),
                      (bytes.fromhex('0fb606'),1),(bytes.fromhex('0fb706'),2),(bytes.fromhex('0fbe06'),1),(bytes.fromhex('0fbf06'),2)]:
        for ea in [0xffff,0x210000,0xffffffff]:
            r.code(code,jump_stop=True);exits.clear();out,_=r.execute(ea=ea)
            if expect_fatal:assert exits==[0xe7],(code.hex(),ea,exits)
            else:
                assert not exits
                kind,addr,detail=struct.unpack_from('<III',out,276);steps=struct.unpack_from('<Q',out,292)[0]
                assert kind==2 and addr==ea and detail==0x474d0000|size and steps==0,(kind,hex(addr),hex(detail),steps)
                assert struct.unpack_from('<I',out,32)[0]==0x10000
            if not expect_fatal:states.append(out)
            n+=1
    return n,states

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ['baseline','candidate','report']:p.add_argument('--'+name,required=True)
    p.add_argument('--reproduce-r25-defect')
    a=p.parse_args();old,old_states=exercise(a.baseline,False);new,new_states=exercise(a.candidate,False)
    assert old==new and old_states==new_states,'Baseline and candidate first-fault states differ'
    historical=exercise(a.reproduce_r25_defect,True)[0] if a.reproduce_r25_defect else 0
    report={'passed':True,'cases':new,'r25_host_fatal_reproduced_cases':historical,'candidate_returns_guest_fault_without_application_exit':True,
        'baseline_and_candidate_full_guest_fault_states_equal':True,
        'fault_address_width_eip_and_zero_retirement_checked':True,'baseline_elf_sha256':hashlib.sha256(Path(a.baseline).read_bytes()).hexdigest(),
        'candidate_elf_sha256':hashlib.sha256(Path(a.candidate).read_bytes()).hexdigest(),'switch_crash_observed':False,
        'scope':'A defensive defect found in ISA tests, not an explanation of the sustained Snow slowdown.'}
    Path(a.report).write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))

if __name__=='__main__':main()
