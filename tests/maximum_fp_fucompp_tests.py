"""FUCOMPP normal/exception differential and actual fallback-selection checks."""
import argparse,hashlib,json,struct
from pathlib import Path
from jit_workload_tests import setup
from maximum_fp_edge_tests import execute
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_X1

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--baseline',required=True);p.add_argument('--candidate',required=True);p.add_argument('--report',required=True)
    a=p.parse_args();old=setup(a.baseline);new=setup(a.candidate)
    for e in [old,new]:
        e.uc.hook_del(e.counter_hook);e.unordered_fallbacks=0
        def fallback(u,addr,size,data):
            d=u.reg_read(UC_ARM64_REG_X1)
            if bytes(u.mem_read(d+4,2))==b'\xda\xe9':data.unordered_fallbacks+=1
        e.uc.hook_add(UC_HOOK_CODE,fallback,e,begin=e.symbol('JitX87FallbackRunN'),end=e.symbol('JitX87FallbackRunN'))
    f32=[0,0x80000000,0x3f800000,0xbf800000,0x3fc00000,0x7f7fffff,0x00800000,
         1,0x7fffff,0x7f800000,0xff800000,0x7fc01234,0x7f801234,0xffc01234]
    code=bytes.fromhex('d9e8 ddd8 90 d906 90 d94604 90 dae9 dfe0 c3')
    cases=normal=refused=0;digest=hashlib.sha256()
    for cw in [0x027f,0x017f,0x037f,0x067f,0x0a7f,0x0e7f,0x027e]:
        for left in f32:
            for right in [0,0x3f800000,0x7fc01234]:
                before=new.unordered_fallbacks
                src=struct.pack('<II',left,right)
                x=execute(old,code,src,cw=cw);y=execute(new,code,src,cw=cw);assert x==y,(cw,hex(left),hex(right))
                fallback=new.unordered_fallbacks-before
                def is_normal_or_zero(bits):return 0<((bits>>23)&255)<255 or (bits<<1)&0xffffffff==0
                if cw==0x027f:
                    if is_normal_or_zero(left) and is_normal_or_zero(right):assert fallback==0;normal+=1
                    else:assert fallback>0;refused+=1
                cases+=1;digest.update(y)
    ext=[(0,0),(1<<63,0x3fff),(1<<63,0x5000),(1<<63,0x7fff),
         ((1<<63)|(1<<62)|1,0x7fff),((1<<63)|1,0x7fff),(1,0)]
    rawcode=bytes.fromhex('d9e8 ddd8 90 db2e 90 db6e0a 90 dae9 dfe0 c3')
    for left in ext:
        for right in ext:
            src=struct.pack('<QH',*left)+struct.pack('<QH',*right)
            x=execute(old,rawcode,src);y=execute(new,rawcode,src);assert x==y,(left,right)
            cases+=1;digest.update(y)
    report={'passed':True,'cases':cases,'normal_masked_cases_confirmed_direct':normal,
        'exceptional_masked_cases_confirmed_fallback':refused,'result_sha256':digest.hexdigest(),
        'baseline_elf_sha256':hashlib.sha256(Path(a.baseline).read_bytes()).hexdigest(),
        'candidate_elf_sha256':hashlib.sha256(Path(a.candidate).read_bytes()).hexdigest(),
        'switch_performance_measured':False}
    Path(a.report).write_text(json.dumps(report,indent=2)+'\n');print(report,flush=True)
if __name__=='__main__':main()
