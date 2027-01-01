"""Differential IMUL and SETcc against the hardware-tested r25 ARM64 engine."""
import argparse,hashlib,json,random,struct
from pathlib import Path
from polish_cpu_tests import Runner

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ['baseline','candidate','report']:p.add_argument('--'+name,required=True)
    a=p.parse_args();old=Runner(a.baseline);new=Runner(a.candidate);n=0;digest=hashlib.sha256();rows=[]
    def code(b):old.code(b,jump_stop=True);new.code(b,jump_stop=True)
    def compare(**kw):
        nonlocal n
        x=old.execute(**kw);y=new.execute(**kw);assert x[0]==y[0],(n,kw,x[0].hex(),y[0].hex())
        n+=1;digest.update(y[0]);return x[1],y[1]
    values=[0,1,2,0x7fff,0x8000,0xffff,0x7fffffff,0x80000000,0x80000001,0xffffffff,0xfffffffe,0x12345678]
    for d in range(8):
        for s in range(8):
            code(bytes([0x0f,0xaf,0xc0|(d<<3)|s]))
            for x in values:
                for y in values:
                    for flags in [2,0xad7]:compare(gprs={d:x,s:y},eflags=flags)
    for immediate in values:
        for d in range(8):
            for s in [d,(d+1)&7]:
                code(bytes([0x69,0xc0|(d<<3)|s])+struct.pack('<I',immediate))
                for x in values:compare(gprs={s:x})
    for immediate in [0,1,0x7f,0x80,0xff]:
        code(bytes([0x6b,0xc1,immediate]))
        for x in values:compare(gprs={1:x})
    # Both memory forms, all destinations, narrow invalid-page edges (preceded
    # by NOP to avoid the separate r25 first-fault/no-retirement defect).
    for d in range(8):
        for op in [bytes([0x0f,0xaf,(d<<3)|6]),bytes([0x69,(d<<3)|6])+struct.pack('<I',0x80000000)]:
            code(b'\x90'+op)
            for ea in [0x30000,0x3003f,0x80030000,0x20fffd,0xffffffff]:compare(ea=ea)
    flags_bits=[0,2,4,6,7,11]
    for cc in range(16):
        for dst in range(8):
            code(bytes([0x0f,0x90|cc,0xc0|dst]))
            for bits in range(64):
                flags=sum(((bits>>i)&1)<<b for i,b in enumerate(flags_bits))
                for background in [2,0xfffff72a]:compare(eflags=flags|background)
        code(bytes([0x0f,0x90|cc,6]))
        for ea in [0x30000,0x3003f,0x80030000,0x20ffff,0x210000]:
            for flags in [2,0xad7]:compare(ea=ea,eflags=flags)
    # Warm instruction counts include dispatcher/guard costs, not compilation.
    for label,b in [('imul',bytes.fromhex('0fafc1')*32),('setcc',bytes.fromhex('0f9fc2 0f95c3')*16)]:
        code(b);compare()
        x,y=compare(count=True);rows.append({'workload':label,'operations':32,'baseline_arm64_instructions':x,'candidate_arm64_instructions':y})
    report={'passed':True,'cases':n,'full_cpu_memory_fpu_fault_retirement_equal':True,
        'baseline_elf_sha256':hashlib.sha256(Path(a.baseline).read_bytes()).hexdigest(),
        'candidate_elf_sha256':hashlib.sha256(Path(a.candidate).read_bytes()).hexdigest(),
        'result_sha256':digest.hexdigest(),'warm_instruction_counts':rows,'switch_performance_measured':False,
        'limits':'Deterministic production ARM64 execution; no gameplay frequency trace or Switch cycle measurement.'}
    Path(a.report).write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2),flush=True)

if __name__=='__main__':main()
