"""Constant TEST mask flags against the production baseline, including read faults.

Counts are executed ARM64 instructions, not CPU cycles or Switch frame times.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from polish_cpu_tests import Runner

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ['baseline','candidate','report']:p.add_argument('--'+name,type=Path,required=True)
    a=p.parse_args();old,new=Runner(a.baseline),Runner(a.candidate);n=0;digest=hashlib.sha256();rows=[]
    def code(body):
        for e in [old,new]:e.code(body,jump_stop=True)
    def check(full_ram=False,expected_flags=None,**kw):
        nonlocal n
        x=old.execute(**kw);y=new.execute(**kw)
        assert x[0]==y[0],(n,old.body.hex(),kw,'CPU/FPU/flags/fault/retirement/hostFP')
        if expected_flags is not None:assert struct.unpack_from('<I',y[0],36)[0]==expected_flags
        if full_ram:assert old.u.mem_read(old.e.RAM,0x200000)==new.u.mem_read(new.e.RAM,0x200000)
        n+=1;digest.update(y[0]);return x[1],y[1]
    def byte_batch(mask,reg=None):
        # Capture each TEST result using the guest's original PUSHFD/POP path.
        # Batching avoids96000 Python/CPU-entry cycles without dropping any pair.
        gpr=0 if reg is None else reg if reg<4 else reg-4
        body=bytearray()
        for value in range(256):
            bits=(0x89abcd00|value) if reg is None or reg<4 else (0x89ab00ef|(value<<8))
            body+=bytes([0xb8+gpr])+struct.pack('<I',bits)
            body+=bytes([0xa8,mask]) if reg is None else bytes([0xf6,0xc0|reg,mask])
            body+=bytes.fromhex('9c 8f87')+struct.pack('<I',value*4)
        code(bytes(body));check(eflags=0xfffffad7,full_ram=True)
        actual=struct.unpack('<256I',new.u.mem_read(new.e.RAM+0x30000,1024))
        expected=[]
        for value in range(256):
            result=value&mask
            flags=(0xfffffad7&~0x8d5)|(0x40 if not result else 0)|(result&0x80)|(4 if result.bit_count()%2==0 else 0)
            # This port's existing PUSHFD publishes arithmetic/DF plus0x202.
            # Verify that projection for every value, and the unprojected CPU
            # flags (including unrelated bits) at the completed batch boundary.
            expected.append((flags&0xcd5)|0x202)
        assert actual==tuple(expected),(mask,reg,'independent byte flag oracle')
        assert struct.unpack('<I',new.u.mem_read(new.e.CPU+36,4))[0]==flags
    # Exhaust all AL byte/mask pairs; every flag, including unrelated bits, is checked.
    for mask in range(256):
        byte_batch(mask)
        if mask%64==63:print(json.dumps({'stage':'exhaustive_AL','masks':mask+1,'cases':n}),flush=True)
    # Byte ModRM accesses cover high registers and low registers independently.
    for reg in range(8):
        for mask in [0,1,2,4,0x10,0x40,0x41,0x45,0x7f,0x80,0x81,0xc0,0xff]:
            byte_batch(mask,reg)
        print(json.dumps({'stage':'byte_ModRM','register':reg,'cases':n}),flush=True)
    masks=[0,1,2,4,0x40,0x80,0xff,0x100,0xff00,0xffff,0x10000,
           0x40000000,0x80000000,0x7fffffff,0xffffffff,0x55aa00ff]
    values=[0,1,2,0x7f,0x80,0xff,0x80000000,0x7fffffff,0xffffffff,0x98765432]
    for reg in range(8):
        for mask in masks:
            code(bytes([0xf7,0xc0|reg])+struct.pack('<I',mask))
            for value in values:
                for flags in [2,0xfffffad7]:check(gprs={reg:value},eflags=flags)
            for budget in [1,2]:check(gprs={reg:0x80000000},budget=budget)
            # Word TEST remains on its original separate path.
            code(bytes([0x66,0xf7,0xc0|reg])+struct.pack('<H',mask&0xffff))
            for value in values:check(gprs={reg:value})
    # Memory must still be read even for mask zero; a failed read exposes the
    # original flags, instruction address and retirement before any publication.
    for size,op in [(1,b'\xf6\x06'),(4,b'\xf7\x06')]:
        for mask in [0,1,0x41,0x80,0xff]:
            code(b'\x90'+op+mask.to_bytes(size,'little'))
            for address in [0x30000,0x30001,0x20fffc,0x20ffff,0x210000,0xffffffff,0x80030000]:
                for budget in [1,2,3]:check(ea=address,budget=budget,full_ram=True)
    for label,body in [('status_ah_41',bytes.fromhex('f6c441')),
                       ('single_bit_al',bytes.fromhex('a801')),
                       ('high_word_mask',bytes.fromhex('f7c000000100')),
                       ('zero_mask_read',bytes.fromhex('f70600000000'))]:
        code(body*24);check();x,y=check(count=True)
        rows.append({'workload':label,'tests':24,'baseline_arm64_instructions':x,'candidate_arm64_instructions':y})
    r={'passed':True,'cases':n,'all_byte_mask_value_pairs':65536,'additional_modrm_byte_value_pairs':26624,'full_memory_fault_cases':210,
       'state_sha256':digest.hexdigest(),'warm_workloads':rows,'production_engine_constructors_executed':True,
       'baseline_elf_sha256':hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
       'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
       'switch_performance_measured':False}
    a.report.write_text(json.dumps(r,indent=2)+'\n');print(json.dumps(r),flush=True)

if __name__=='__main__':main()
