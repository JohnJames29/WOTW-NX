"""Exact production CL-shift differential and owned executable opcode replay."""
import argparse
import hashlib
import json
import struct
from pathlib import Path
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
from polish_cpu_tests import Runner


def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ['baseline','candidate','xbe','report']:
        p.add_argument('--'+name,type=Path,required=True)
    a=p.parse_args();old,new=Runner(a.baseline),Runner(a.candidate)
    cases=0;digest=hashlib.sha256();rows=[]
    values=[0,1,2,7,8,15,16,0x7f,0x80,0xff,0x100,0x7ffffffe,
            0x7fffffff,0x80000000,0x80000001,0xfffffffe,0xffffffff,0xa5a55a5a]
    def code(body):
        old.code(body,jump_stop=True);new.code(body,jump_stop=True)
    def compare(**kw):
        nonlocal cases
        x,y=old.execute(**kw),new.execute(**kw)
        assert x[0]==y[0],(cases,kw,x[0].hex(),y[0].hex())
        cases+=1;digest.update(y[0]);return x[1],y[1]
    for op in [0,1,4,5,6,7]:
        code(bytes([0xd3,0xc0|(op<<3)]))
        for count in range(256):
            for value in values:
                for cf in [0,1]:
                    compare(gprs={0:value,1:0xabcd0000|count},eflags=0xfedc0ffe|cf)
        for dst in range(8):
            code(bytes([0xd3,0xc0|(op<<3)|dst]))
            for count in [0,1,2,31,32,33,63,255]:
                for value in values:
                    regs={dst:value,1:(value&0xffffff00)|count if dst==1 else 0xabcd0000|count}
                    compare(gprs=regs)
            for budget in [1,2,3]:compare(gprs={dst:0x80000001,1:7},budget=budget)
        # Observe every iteration's flags through a conditional write and keep
        # the runtime count in the original guest ECX register.
        body=(bytes([0xd3,0xc0|(op<<3)])+bytes.fromhex('0f92c2'))*32
        code(body);compare(gprs={0:0xfedcba98,1:7})
        x,y=compare(gprs={0:0xfedcba98,1:7},count=True)
        rows.append({'workload':'variable_shift_32','op':op,
                     'baseline_arm64_instructions':x,'candidate_arm64_instructions':y})
        print('CL operation passed',op,flush=True)
    # Existing helper paths: narrow operands, memory and carry rotates.
    for op in range(8):
        for prefix,opcode,modrm in [(b'\x66',0xd3,0xc0),(b'',0xd2,0xc0),
                                    (b'',0xd3,0x06),(b'',0xd3,0xc0)]:
            code(b'\x90'+prefix+bytes([opcode,modrm|(op<<3)]))
            for count in [0,1,2,7,15,16,17,31,32,33,255]:
                for cf in [0,1]:compare(gprs={0:0x80018001,1:count},eflags=0xabcd0ffe|cf)
    # Live x87 values and data/state publication across the no-helper integer op.
    for op in [0,1,4,5,7]:
        code(bytes.fromhex('d906 d80e')+bytes([0xd3,0xc0|(op<<3)])+bytes.fromhex('d806 d91f'))
        for count in [0,1,7,31,32,255]:compare(gprs={1:count})
    # Harvest the actual instruction sites and preserve provenance only.
    raw=a.xbe.read_bytes();u=lambda at:struct.unpack_from('<I',raw,at)[0];base=u(0x104)
    md=Cs(CS_ARCH_X86,CS_MODE_32);md.skipdata=True;retail=[]
    for j in range(u(0x11c)):
        at=u(0x120)-base+56*j;_,va,_,offset,size=struct.unpack_from('<5I',raw,at)
        if raw[u(at+20)-base:].split(b'\0')[0]!=b'.text':continue
        for ins in md.disasm(raw[offset:offset+size],va):
            if len(ins.bytes)!=2 or ins.bytes[0]!=0xd3 or ins.bytes[1]<0xc0:continue
            code(bytes(ins.bytes));dst=ins.bytes[1]&7;x=y=0
            for count in [0,1,7,31,32,255]:
                regs={dst:0xfedcba98,1:count}
                compare(gprs=regs);v,w=compare(gprs=regs,count=True);x+=v;y+=w
            retail.append({'entry':hex(ins.address),'code_sha256':hashlib.sha256(ins.bytes).hexdigest(),
                           'baseline_arm64_instructions':x,'candidate_arm64_instructions':y})
    report={'passed':True,'cases':cases,'workloads':rows,'original_executable_sites':retail,
            'full_checked_cpu_fpu_memory_fault_retirement_fpcr_fpsr_equal':True,
            'result_sha256':digest.hexdigest(),
            'baseline_elf_sha256':hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
            'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
            'switch_performance_measured':False,
            'limits':'Controlled production ARM64 instruction execution, not game frame simulation or measured opcode frequency.'}
    a.report.write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({k:v for k,v in report.items() if k!='original_executable_sites'}),flush=True)


if __name__=='__main__':main()
