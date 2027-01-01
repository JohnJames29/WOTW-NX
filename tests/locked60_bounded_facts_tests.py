"""Production JIT differential for dyadic range facts and status preservation.

Uses active test imports; generated arithmetic kernels are not captured matches.
No timing claim. Every baseline/candidate executes its original JIT/helpers.
"""
import argparse,hashlib,json,random,struct,sys
from pathlib import Path
from jit_workload_tests import setup
from maximum_fp_edge_tests import execute
from unicorn.arm64_const import UC_ARM64_REG_FPCR,UC_ARM64_REG_FPSR

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for k in ['baseline','candidate','report']:p.add_argument('--'+k,type=Path,required=True)
    a=p.parse_args();old,new=setup(a.baseline),setup(a.candidate)
    for e in [old,new]:e.uc.hook_del(e.counter_hook)
    bodies={
      'f32_add':'d906 d84604 dd1f dfe0 c3',
      'f32_subtract':'d906 d86604 dd1f dfe0 c3',
      'f32_reverse_subtract':'d906 d86e04 dd1f dfe0 c3',
      'dot3_products':'d906 d84e0c d94604 d84e10 dec1 d94608 d84e14 dec1 dd1f dfe0 c3',
      'product_difference':'d906 d84e08 d94604 d84e0c dee9 dd1f dfe0 c3',
      'integer32_add':'db06 d84604 dd1f dfe0 c3',
      'integer32_product':'db06 d84e04 dd1f dfe0 c3',
      'f32_store_does_round':'d906 d84604 d91f dfe0 c3',
      'carry_after_zero_product':'f9 d906 d84e04 dd1f 11d8 19ca 0f92c3 dfe0 c3',
    }
    bits=[0,0x80000000,1,0x7fffff,0x800000,0x800001,0x0d800000,0x71800000,
      0x3f800001,0x3f800000,0xbf800000,0x7f7fffff,0xff7fffff,0x7f800000,0xff800000,0x7fc01234,0x7f801234]
    rng=random.Random(0x424f554e4453);pairs=[(x,y) for x in bits for y in bits]
    pairs += [(rng.getrandbits(32),rng.getrandbits(32)) for _ in range(128)]
    n=0;digest=hashlib.sha256();groups={}
    def check(group,body,source,**kw):
        nonlocal n
        # The cold prefix initializes the same live, empty x87 shadow, leaving
        # the following single island to exercise native facts where admitted.
        code=bytes.fromhex('d9e8 ddd8 90 '+body)
        for e in [old,new]:e.uc.reg_write(UC_ARM64_REG_FPSR,0)
        x=execute(old,code,source,**kw);y=execute(new,code,source,**kw)
        assert x==y,(n,group,kw,source.hex(),[(i,a,b) for i,(a,b) in enumerate(zip(x,y)) if a!=b][:20])
        fp=[(e.uc.reg_read(UC_ARM64_REG_FPCR),e.uc.reg_read(UC_ARM64_REG_FPSR)) for e in [old,new]]
        assert fp[0]==fp[1],(n,group,'FPCR/FPSR',fp)
        n+=1;groups[group]=groups.get(group,0)+1;digest.update(y)
    for name,body in bodies.items():
        for x,y in pairs:
            source=struct.pack('<8I',x,y,x^0x80000000,y^0x80000000,0x3f800000,0x00800000,0x7f7fffff,0)
            check(name,body,source,sw=[0,0x20,0x200,0x220][n%4])
        print(name,'passed',flush=True)
    for cw in [0x017f,0x027f,0x037f,0x067f,0x0a7f,0x0e7f,0x027e]:
        for sw in [0,0x20,0x200,0x220,0x2800]:
            for name,body in bodies.items():check('control_status',body,struct.pack('<8I',0x71800000,0x0d800000,0xbf800001,0x3f800001,0x3f800000,0x00800000,0x7f7fffff,0),cw=cw,sw=sw)
    # Unknown m64 inputs cannot inherit bounded facts from a preceding f32 island.
    unknown='dd06 dc4608 dd1f dfe0 c3'
    doubles=[0.,-0.,2.**-1022,2.**-963,2.**-960,2.**1022,float.fromhex('0x1.fffffffffffffp+1023'),float('inf'),float('nan')]
    for x in doubles:
        for y in doubles:check('unknown_m64',unknown,struct.pack('<2d',x,y))
    result={'passed':True,'cases':n,'groups':groups,'result_sha256':digest.hexdigest(),
      'cpu_fpu_memory_retirement_fault_fpcr_fpsr_equal':True,'switch_performance_measured':False,
      'baseline_elf_sha256':hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
      'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'description':__doc__}
    a.report.write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result),flush=True)
if __name__=='__main__':main()
