"""Differential native-chain x87 context proofs, cold reentry and invalidations.

All measured counts are production ARM64 instructions, not Switch cycles/FPS.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from jit_workload_tests import setup
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_X8,UC_ARM64_REG_FPCR,UC_ARM64_REG_FPSR

def program(kind):
    # Direct jumps split native blocks. Dynamic jump/call targets remain real
    # guest code and are linked by the production dispatcher.
    if kind=='dynamic':
        body=bytes.fromhex('d906 bb')+struct.pack('<I',0x10009)+bytes.fromhex('ffe3 d84604 eb00 d84e08 dd1f')
    elif kind=='call_return':
        body=bytes.fromhex('d906 e8')+b'\x00'*4+bytes.fromhex('dd1f')
    else:
        insert={'direct':'','cw_helper':'d96e20','clear_helper':'dbe2','init_helper':'dbe3 d906',
          'alias_integer_helper':'8b02','sse_helper':'f30f1006','fault_helper':'8b02'}.get(kind,'')
        body=bytes.fromhex('d906 eb00 '+insert+' eb00 d84604 eb00 d84e08 dd1f')
    raw=body+bytes([0x49,0x75,(-len(body)-3)&255,0xc3])
    if kind=='call_return':
        tail=bytes.fromhex('d84604 eb00 d84e08 c3')
        raw=raw[:3]+struct.pack('<i',len(raw)-7)+raw[7:]+tail
    return raw

def initialize(e,code,top=0,cw=0x027f,fpcr=0,alias=0x80030000,recode=True):
    u=e.uc;e.call(e.symbol('GuestMemoryClearFault'))
    e.call(e.BASE+e.symbols['_ZN2tj6engine22X87FastInvalidateImageEPKh'][0],e.CPU+40)
    if recode:
        u.mem_write(e.RAM,code);e.call(e.symbol('EngineInvalidateCode'),0x10000,len(code))
    state=bytearray(276);struct.pack_into('<10I',state,0,0,8,alias,0,0x1f0000,0,0x30000,0x40000,0x10000,0x202)
    struct.pack_into('<H',state,40,cw);struct.pack_into('<H',state,44,top<<11);struct.pack_into('<H',state,48,0xffff)
    u.mem_write(e.CPU,bytes(state));source=bytearray(struct.pack('<8f',1.25,.5,2.,3.,4.,5.,6.,7.)+bytes(224))
    struct.pack_into('<HH',source,32,0x067f,0x027f)
    u.mem_write(e.RAM+0x20000,bytes(source));u.mem_write(e.RAM+0x30000,bytes(256))
    u.mem_write(e.RAM+0x1e0000,struct.pack('<I',0x18000))
    u.reg_write(UC_ARM64_REG_FPCR,fpcr);u.reg_write(UC_ARM64_REG_FPSR,0)

def slice_run(e,budget):
    e.uc.reg_write(UC_ARM64_REG_X8,e.CPU+0x2000)
    e.call(e.BASE+e.symbols['_ZN2tj6engine3RunERNS0_8CpuStateEjm'][0],e.CPU,0x18000,budget)
    count=e.count;result=bytes(e.uc.mem_read(e.CPU+0x2000,24));kind=struct.unpack_from('<I',result)[0]
    status=struct.pack('<II',e.uc.reg_read(UC_ARM64_REG_FPCR),e.uc.reg_read(UC_ARM64_REG_FPSR))
    e.call(e.BASE+e.symbols['_ZN2tj6engine17X87FastFlushImageEPh'][0],e.CPU+40)
    state=bytes(e.uc.mem_read(e.CPU,276))+bytes(e.uc.mem_read(e.RAM+0x20000,256))+bytes(e.uc.mem_read(e.RAM+0x30000,256))+result+status
    return state,count,kind

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ['baseline','candidate','report']:p.add_argument('--'+name,required=True)
    a=p.parse_args();old=setup(a.baseline);new=setup(a.candidate);digest=hashlib.sha256();n=0;slices=0;rows=[]
    for e in [old,new]:
        e.uc.hook_del(e.counter_hook);e.counter_hook=e.uc.hook_add(UC_HOOK_CODE,e._instruction)
    for kind in ['direct','dynamic','call_return','cw_helper','clear_helper','init_helper','alias_integer_helper','sse_helper','fault_helper']:
        before=after=0
        for top in [0,1,3,7]:
            for budget in [1,3,7,64,10000]:
                for fpcr in [0,1<<22,1<<24]:
                    code=program(kind)
                    for e in [old,new]:initialize(e,code,top=top,fpcr=fpcr,alias=0xfffffffc if kind=='fault_helper' else 0x80030000)
                    # Warm compilation, then reset data and FPU without invalidating
                    # code so matched normal-budget totals exclude compilation.
                    for e in [old,new]:
                        slice_run(e,10000)
                        initialize(e,code,top=top,fpcr=fpcr,alias=0xfffffffc if kind=='fault_helper' else 0x80030000,recode=False)
                    totalOld=totalNew=0;step=0
                    while True:
                        x,xc,xk=slice_run(old,budget);y,yc,yk=slice_run(new,budget)
                        assert x==y,(kind,top,budget,fpcr,step,[(i,a,b) for i,(a,b) in enumerate(zip(x,y)) if a!=b][:20])
                        digest.update(y);slices+=1;totalOld+=xc;totalNew+=yc;step+=1
                        if xk!=3:break
                        assert step<1000,(kind,budget)
                    if budget==10000 and fpcr==0:before+=totalOld;after+=totalNew
                    n+=1
        rows.append({'workload':kind,'cases':60,'matched_arm64_baseline':before,'matched_arm64_candidate':after,'counts_include_compilation':False})
        print(kind,'passed',flush=True)
    report={'passed':True,'cases':n,'slices_compared':slices,'workloads':rows,
      'cpu_fpu_memory_retire_fault_fpcr_fpsr_identical':True,'switch_performance_measured':False,
      'baseline_elf_sha256':hashlib.sha256(Path(a.baseline).read_bytes()).hexdigest(),
      'candidate_elf_sha256':hashlib.sha256(Path(a.candidate).read_bytes()).hexdigest(),'description':__doc__}
    Path(a.report).write_text(json.dumps(report,indent=2)+'\n');print(report,flush=True)
if __name__=='__main__':main()
