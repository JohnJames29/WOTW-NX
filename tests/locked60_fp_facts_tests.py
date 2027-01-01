"""Production ARM64 differential for partial x87 reuse and exact binary32 products."""
import argparse,hashlib,json,random,struct
from pathlib import Path
from jit_workload_tests import setup
from maximum_fp_edge_tests import execute
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_FPCR,UC_ARM64_REG_FPSR


def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ['baseline','candidate','report']:p.add_argument('--'+n,type=Path,required=True)
    a=p.parse_args();old,new=setup(a.baseline),setup(a.candidate)
    for e in [old,new]:e.uc.hook_del(e.counter_hook)
    codes=[bytes.fromhex('d9e8 ddd8 90 '+s) for s in [
        'd906 d84e04 dd1f dfe0 c3',
        'd906 d94604 d9c9 dec9 dd1f dfe0 c3',
        'd906 d9e0 d9e1 d84e04 dd1f dfe0 c3',
        'd906 de4e08 dd1f dfe0 c3',
    ]]
    bits=[0,0x80000000,1,0x7fffff,0x800000,0x800001,0x3f000001,0x3f800000,
          0x3f800001,0x4b800001,0x7f7ffffe,0x7f7fffff,0x7f800000,0xff800000,0x7fc01234,0x7f801234]
    rng=random.Random(0x42333236);pairs=[(x,y) for x in bits for y in bits]
    pairs += [(rng.getrandbits(32),rng.getrandbits(32)) for _ in range(256)]
    n=0;digest=hashlib.sha256();rows=[]
    def compare(code,source,**kwargs):
        nonlocal n
        x=execute(old,code,source,**kwargs);y=execute(new,code,source,**kwargs)
        assert x==y,(n,code.hex(),source.hex(),kwargs,'CPU/FPU/fault/retirement/RAM differs')
        fp=[(e.uc.reg_read(UC_ARM64_REG_FPCR),e.uc.reg_read(UC_ARM64_REG_FPSR)) for e in [old,new]]
        assert fp[0]==fp[1],(n,'FPCR/FPSR differs',fp)
        digest.update(y);n+=1
    for index,code in enumerate(codes):
        for first,second in pairs:
            source=struct.pack('<IIh',first,second,[-32768,-1,0,1,32767][n%5])
            compare(code,source,sw=[0,0x20,0x200,0x220][n%4])
        print('product form',index,'passed',flush=True)
    for cw in [0x007f,0x017f,0x027f,0x037f,0x067f,0x0a7f,0x0e7f,0x027e]:
        for fpcr in [0,1<<22,2<<22,3<<22,1<<24,1<<25]:
            for e in [old,new]:e.uc.reg_write(UC_ARM64_REG_FPCR,fpcr);e.uc.reg_write(UC_ARM64_REG_FPSR,0x10)
            for code in codes:compare(code,struct.pack('<IIh',0x3f800001,0x7f7fffff,32767),cw=cw)
    for e in [old,new]:e.uc.reg_write(UC_ARM64_REG_FPCR,0);e.uc.reg_write(UC_ARM64_REG_FPSR,0)
    # End the helper batch after FNCLEX. Without this NOP the original batch
    # collector correctly absorbs every following x87 operation, so this test
    # only exercises fallback rather than the partial-register bridge.
    partial=bytes.fromhex('d9e8 ddd8 90 d906 d94604 dbe2 90 d94608 d917 d8c1 dd5f08 ddd8 ddd8 dfe0 c3')
    for source in [struct.pack('<3f',1.25,2.5,3.75),struct.pack('<3f',-4.,.125,-.5)]:
        for sw in [0,0x20,0x200,0x220]:compare(partial,source,sw=sw)
    # Prove the new partial bridge actually executes, rather than just passing
    # through the unchanged fallback on all checked states.
    bridge=[]
    counted=[setup(a.baseline),setup(a.candidate)]
    for e in counted:
        e.uc.hook_del(e.counter_hook)
        e.uc.mem_write(e.symbol('_ZN2tj6timing12mathCountersE'),b'\1')
        at=e.symbol('g_inlineX87BridgesE');before=struct.unpack('<Q',e.uc.mem_read(at,8))[0]
        execute(e,partial,struct.pack('<3f',1.25,2.5,3.75))
        bridge.append(struct.unpack('<Q',e.uc.mem_read(at,8))[0]-before)
        e.uc.mem_write(e.symbol('_ZN2tj6timing12mathCountersE'),b'\0')
    assert bridge[1]>bridge[0],('partial path not exercised',bridge)
    for index,code in enumerate(codes+[partial]):
        source=struct.pack('<IIh',0x3fa00001,0x40200001,123)
        if index==len(codes):source=struct.pack('<3f',1.25,2.5,3.75)
        counts=[];outputs=[]
        for e in [old,new]:
            execute(e,code,source);hook=e.uc.hook_add(UC_HOOK_CODE,e._instruction)
            outputs.append(execute(e,code,source,invalidate=False));counts.append(e.maximum_fp_count);e.uc.hook_del(hook)
        assert outputs[0]==outputs[1]
        rows.append({'form':index,'baseline_warm_arm64_instructions':counts[0],'candidate_warm_arm64_instructions':counts[1]})
    result={'passed':True,'cases':n,'partial_bridge_actual_counts':{'baseline':bridge[0],'candidate':bridge[1]},
            'warm_workloads':rows,'cpu_fpu_ram_fault_retirement_fpcr_fpsr_equal':True,
            'baseline_elf_sha256':hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
            'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
            'state_sha256':digest.hexdigest(),'switch_performance_measured':False,
            'limits':'Exactness/fallback tests and controlled warm instruction counts; no captured match frequencies, execution-time or FPS claim.'}
    a.report.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8');print(json.dumps(result),flush=True)


if __name__=='__main__':main()
