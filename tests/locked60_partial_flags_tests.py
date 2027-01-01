"""Production differential for carry-only producers before nonfaulting INC/DEC."""
import argparse,hashlib,json,struct
from pathlib import Path
from polish_cpu_tests import Runner

def linked_loop_benchmarks(old,new):
    """Exercise the adjacent pair repeatedly through real production block links."""
    rows=[]
    for name,pair in [('add_dec',bytes.fromhex('83c208 4d')),
                      ('logical_dec',bytes.fromhex('83e103 4d'))]:
        body=pair+b'\x75'+bytes([(-len(pair)-2)&255])
        for engine in [old,new]:engine.code(body,jump_stop=True)
        for iterations in [1,32,1024]:
            kw={'gprs':{5:iterations},'budget':10000}
            assert old.execute(**kw)[0]==new.execute(**kw)[0]
            x,a=old.execute(count=True,**kw);y,b=new.execute(count=True,**kw)
            assert x==y,(name,iterations,'linked loop state mismatch')
            rows.append({'workload':name,'iterations':iterations,
                'baseline_arm64_instructions':a,'candidate_arm64_instructions':b})
    return rows

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ['baseline','candidate','report']:p.add_argument('--'+n,type=Path,required=True)
    a=p.parse_args();old,new=Runner(a.baseline),Runner(a.candidate);n=0;digest=hashlib.sha256();rows=[]
    values=[0,1,2,0x7fffffff,0x80000000,0xfffffffe,0xffffffff,0x12345678]
    def code(body):
        for e in [old,new]:e.code(body,jump_stop=True)
    def check(**kw):
        nonlocal n
        x=old.execute(**kw);y=new.execute(**kw)
        assert x[0]==y[0],(n,old.body.hex(),kw,'CPU/FPU/RAM/fault/retirement/hostFP')
        n+=1;digest.update(y[0]);return x[1],y[1]
    for op in range(8):
        for dst in range(8):
            for src in [dst,(dst+1)&7]:
                for inc in [dst,(dst+3)&7]:
                    for dec in [False,True]:
                        body=bytes([1+op*8,0xc0|(src<<3)|dst,(0x48 if dec else 0x40)+inc])
                        code(body)
                        for i,value in enumerate(values):
                            for flags in [2,0xfffffad7]:check(gprs={dst:value,src:values[-1-i]},eflags=flags)
                        for budget in [1,2,3]:check(gprs={dst:0x80000000,src:0xffffffff},budget=budget)
        # Implicit EAX and explicit sign-extended/full immediate forms.
        for immediate in [0,1,0x7f,0x80,0xff,0x7fffffff,0x80000000,0xffffffff]:
            for encoding in [bytes([5+op*8])+struct.pack('<I',immediate),
                             bytes([0x81,0xc0|(op<<3)])+struct.pack('<I',immediate),
                             bytes([0x83,0xc0|(op<<3),immediate&255])]:
                for tail in [b'\x41',b'\x48',bytes.fromhex('6641')]:
                    code(encoding+tail)
                    for value in values:check(gprs={0:value},eflags=0xad7)
    # An observer/fault between producer and INC must retain complete flags.
    for op in range(8):
        for observer in [bytes.fromhex('8b0e'),bytes.fromhex('8906'),bytes.fromhex('0f92c2'),bytes.fromhex('dfe0')]:
            code(bytes([5+op*8])+struct.pack('<I',0xffffffff)+observer+b'\x43')
            for ea in [0x30000,0xffffffff]:check(ea=ea,gprs={0:0x80000000},eflags=0xad7)
    for label,body in [('add_dec',(bytes.fromhex('83c208 4d'))*24),
                       ('logical_inc',(bytes.fromhex('83e103 47'))*24)]:
        code(body);check();x,y=check(count=True)
        rows.append({'workload':label,'pairs':24,'baseline_arm64_instructions':x,'candidate_arm64_instructions':y})
    linked=linked_loop_benchmarks(old,new)
    r={'passed':True,'cases':n,'state_sha256':digest.hexdigest(),'warm_workloads':rows,'linked_loop_workloads':linked,
        'baseline_elf_sha256':hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
        'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
        'full_checked_cpu_memory_fpu_eflags_fault_budget_fpcr_fpsr_equal':True,'switch_performance_measured':False}
    a.report.write_text(json.dumps(r,indent=2)+'\n',encoding='utf-8');print(json.dumps(r),flush=True)

if __name__=='__main__':main()
