"""Production ARM64 x87 transactional read-range/register-lifetime differential.

Controlled decoded instruction streams, not a captured match or Switch timing.
The baseline/candidate independently execute their complete JIT and FP helpers.
"""
import argparse,hashlib,json,random,struct
from pathlib import Path
from jit_workload_tests import setup
from maximum_fp_edge_tests import execute
from unicorn.arm64_const import UC_ARM64_REG_FPCR,UC_ARM64_REG_FPSR

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ['baseline','candidate','report']:p.add_argument('--'+name,required=True)
    a=p.parse_args();old=setup(a.baseline);new=setup(a.candidate)
    for e in [old,new]:e.uc.hook_del(e.counter_hook)
    streams={
      'f32_forward':'d906 d84604 d84e08 d8660c d87610 dfe0 dd1f',
      'f32_negative_offsets':'d906 d846fc d84e08 d866f8 dfe0 dd1f',
      'f64_forward':'dd06 dc4608 dc4e10 dc6618 dc7620 dfe0 dd1f',
      'integer_mixed':'db06 da4604 de4e08 da660c dfe0 d91f',
      'scaled_index':'d90486 d8448604 d84c8608 dfe0 dd1f',
      'fs_base':'64d906 64d84604 64d84e08 dfe0 dd1f',
      'mixed_bases':'d906 d807 d84e04 dfe0 dd1f',
      'same_load_twice':'d906 d806 d80e dfe0 dd1f',
      'span_too_large':'d906 d88600100000 d84e04 dfe0 dd1f',
      'store_then_ax':'d906 d84604 d84e08 d91f dfe0',
    }
    r=random.Random(0x465052414e4745)
    sources=[struct.pack('<8f',1.25,.5,2.,-.25,3.,4.,5.,6.),struct.pack('<8d',1.25,.5,2.,-.25,3.,4.,5.,6.),
       bytes(128),b'\xff'*128,struct.pack('<8I',0,0x80000000,1,0x7f800000,0x7fc01234,0x7f801234,0xff800000,0x00800000)]
    sources += [r.randbytes(128) for _ in range(20)]
    digest=hashlib.sha256();n=0;groups={};host_status_differences=0
    def check(group,code,source,**kw):
        nonlocal n,host_status_differences
        results=[];status=[]
        for e in [old,new]:
            e.uc.reg_write(UC_ARM64_REG_FPCR,0);e.uc.reg_write(UC_ARM64_REG_FPSR,0)
            result=execute(e,code,source,**kw)
            result+=bytes(e.uc.mem_read(e.RAM+0x20000,256))
            status.append((e.uc.reg_read(UC_ARM64_REG_FPCR),e.uc.reg_read(UC_ARM64_REG_FPSR)))
            results.append(result)
        assert results[0]==results[1],(group,code.hex(),kw,[(i,x,y) for i,(x,y) in enumerate(zip(*results)) if x!=y][:15])
        assert status[0][0]==status[1][0],('FPCR',group,status)
        if status[0]!=status[1]:host_status_differences+=1
        digest.update(results[1]);n+=1;groups[group]=groups.get(group,0)+1
    for name,body in streams.items():
        for source in sources:
            for sw in [0,0x20,0x2800]:
                for warm in [False,True]:
                    code=(bytes.fromhex('d9e8 ddd8 90') if warm else b'')+bytes.fromhex(body+' c3')
                    check(name,code,source,sw=sw)
        print(name,'passed',flush=True)
    # Intervals underflowing, crossing the allocation end, wrapping, aliased,
    # and stores overlapping their own read sources retain original behavior.
    for name in ['f32_forward','f32_negative_offsets','f64_forward','integer_mixed','scaled_index','same_load_twice']:
        code=bytes.fromhex('d9e8 ddd8 90 '+streams[name]+' c3')
        for ea in [0xfffc,0x10000,0x10003,0x20fff0,0x20fffc,0x20fffd,0x210000,0x80030000,0xa0030000,0xfffffffc]:
            for cw in [0x027f,0x067f]:check('interval_guards',code,sources[0],source_ea=ea,cw=cw)
        for dest in [0x30000,0x30004,0x30010,0x10000,0x20fffc,0xfffffffc]:
            check('overlap_and_store_guards',code,sources[0],dest_ea=dest)
    report={'passed':True,'cases':n,'groups':groups,'guest_state_memory_retire_and_fault_equal':True,
       'fpcr_identical':True,'fpsr_differences':host_status_differences,'result_sha256':digest.hexdigest(),
       'baseline_elf_sha256':hashlib.sha256(Path(a.baseline).read_bytes()).hexdigest(),
       'candidate_elf_sha256':hashlib.sha256(Path(a.candidate).read_bytes()).hexdigest(),
       'switch_performance_measured':False,'description':__doc__}
    Path(a.report).write_text(json.dumps(report,indent=2)+'\n');print(report,flush=True)
if __name__=='__main__':main()
