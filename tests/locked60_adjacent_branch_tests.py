"""Direct native condition branches preserve materialized x86 flags and budgets.

Actual production ARM64 comparisons; no Switch execution-time claims.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from polish_cpu_tests import Runner

def condition(cc,f):
    c,p,z,s,o=bool(f&1),bool(f&4),bool(f&64),bool(f&128),bool(f&2048)
    v=[o,c,z,c or z,s,p,s!=o,z or (s!=o)][cc>>1]
    return not v if cc&1 else v

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for k in ['baseline','candidate','report']:p.add_argument('--'+k,type=Path,required=True)
    a=p.parse_args();old,new=Runner(a.baseline),Runner(a.candidate);n=0;digest=hashlib.sha256();rows=[]
    def branch(producer,cc):
        # Taken/fallthrough markers are guest MOVs and preserve every flag.
        code=producer+bytes([0x70+cc,7])+bytes.fromhex('bb44332211 eb05 bbddccbbaa')
        for r in [old,new]:r.code(code,jump_stop=True)
    def check(cc,oracle=True,**kw):
        nonlocal n
        x=old.execute(**kw);y=new.execute(**kw)
        assert x[0]==y[0],(n,old.body.hex(),kw,'CPU/FPU/RAM/flags/fault/retirement')
        if oracle:
            flags=struct.unpack_from('<I',y[0],36)[0];marker=struct.unpack_from('<I',y[0],12)[0]
            assert marker==(0xaabbccdd if condition(cc,flags) else 0x11223344),(old.body.hex(),hex(flags),hex(marker))
        n+=1;digest.update(y[0]);return x[1],y[1]
    values=[0,1,0x7f,0x80,0xff,0x7fffffff,0x80000000,0xffffffff]
    for op in range(8):
        for cc in range(16):
            for form in [bytes([1+8*op,0xc8]),bytes([5+8*op])+struct.pack('<I',0x80000000)]:
                branch(form,cc)
                for i,v in enumerate(values):
                    for flags in [2,0xfffffad7]:check(cc,gprs={0:v,1:values[-1-i]},eflags=flags)
    for op in [0x40,0x48]:
        for reg in range(8):
            for cc in range(16):
                branch(bytes([op+reg]),cc)
                for v in values:
                    for flags in [2,0xfffffad7]:check(cc,gprs={reg:v},eflags=flags)
    for cc in range(16):
        for mask in [0,1,0x41,0x80,0xff]:
            for reg in [None,4]:
                branch(bytes([0xa8,mask]) if reg is None else bytes([0xf6,0xc0|reg,mask]),cc)
                for v in values:check(cc,gprs={0:v if reg is None else (v&255)<<8},eflags=0xfffffad7)
        for body in [bytes.fromhex('84c8')]+[bytes.fromhex('f7c0')+struct.pack('<I',m) for m in [0,1,0x80,0x80000000,0xffffffff]]:
            branch(body,cc)
            for i,v in enumerate(values):check(cc,gprs={0:v,1:values[-1-i]},eflags=0xfffffad7)
        # First-block branches must never consume the budget prologue's NZCV.
        branch(b'',cc)
        for flags in [2,3,6,0x42,0x82,0x802,0xad7,0xfffffad7]:check(cc,eflags=flags)
        # Word/helper/memory operations and intervening observers are excluded.
        for body in [bytes.fromhex('6683e801'),bytes.fromhex('830601'),bytes.fromhex('f60641'),
                     bytes.fromhex('3dffffffff 8b16'),bytes.fromhex('3dffffffff 8916'),
                     bytes.fromhex('3dffffffff 90'),bytes.fromhex('3dffffffff 89c2')]:
            branch(body,cc)
            for v in values:check(cc,gprs={0:v})
        branch(bytes.fromhex('3dffffffff'),cc)
        for budget in [1,2,3,4,5,6]:check(cc,oracle=False,gprs={0:0x80000000},budget=budget)
    for name,body in [('dec_loop',bytes.fromhex('83c001 49 75fa')),
                      ('status_test_loop',bytes.fromhex('f6c441 49 75fa'))]:
        # The second loop's TEST is an observer of the complete guest flags;
        # DEC supplies its own Z to the following branch.
        for r in [old,new]:r.code(body,jump_stop=True)
        kw={'gprs':{1:1024}}
        assert old.execute(**kw)[0]==new.execute(**kw)[0] # prime real blocks and links
        x=old.execute(count=True,**kw);y=new.execute(count=True,**kw);assert x[0]==y[0]
        rows.append({'workload':name,'iterations':1024,'baseline_arm64_instructions':x[1],'candidate_arm64_instructions':y[1]})
    result={'passed':True,'cases':n,'state_sha256':digest.hexdigest(),'warm_workloads':rows,
        'baseline_elf_sha256':hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
        'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
        'engine_static_startup':'production engine data constructors and checked parity table',
        'switch_performance_measured':False}
    a.report.write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result),flush=True)

if __name__=='__main__':main()
