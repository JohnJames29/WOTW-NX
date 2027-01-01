"""Compare emitted packed SSE against the actual baseline ARM64 SseExec helper."""
import argparse
import ctypes
import json
import hashlib
import random
import struct
from pathlib import Path
from arm64_elf import ArmElf
from unicorn.arm64_const import *


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--baseline-elf',required=True);p.add_argument('--emitter',required=True);p.add_argument('--report',required=True)
    args=p.parse_args()
    elf=ArmElf(args.baseline_elf);uc=elf.uc
    dll=ctypes.CDLL(str(Path(args.emitter).resolve()))
    emit=dll.emit_sse
    emit.argtypes=[ctypes.c_uint]*3+[ctypes.c_uint64]*2+[ctypes.c_uint32,ctypes.POINTER(ctypes.c_uint32),ctypes.c_uint]
    emit.restype=ctypes.c_uint
    code=0x7300000000;guard=code+0x10000
    uc.mem_map(code,4096);uc.mem_map(guard,65536)
    output=(ctypes.c_uint32*256)()
    rng=random.Random(0x220071)
    reference=elf.symbol('SseExec')
    cases=0;counts={}
    def trial(op,mod,imm=0,ea=0x11000,payload=None,slow=False,fpcr=0):
        nonlocal cases
        state=bytearray(rng.randbytes(276))
        if payload is not None:state[148:276]=payload
        memory=rng.randbytes(32)
        valid=0x10000<=ea<=0x20fff0
        if valid:uc.mem_write(elf.RAM+ea-0x10000,memory[:16])
        uc.mem_write(elf.CPU,bytes(state))
        uc.reg_write(UC_ARM64_REG_FPCR,fpcr);uc.reg_write(UC_ARM64_REG_FPSR,0)
        if not slow:
            assert elf.call(reference,elf.CPU,op,mod,ea,imm)==0
            want=bytes(uc.mem_read(elf.CPU,276));wantmem=bytes(uc.mem_read(elf.RAM+ea-0x10000,16))
            baseline_count=elf.count
            wantfpsr=uc.reg_read(UC_ARM64_REG_FPSR)
        n=emit(op,mod,imm,elf.RAM,guard,0x200000,output,256)
        assert n
        uc.mem_write(code,bytes(output)[:n*4]);uc.ctl_remove_cache(code,code+n*4)
        uc.mem_write(elf.CPU,bytes(state))
        if valid:uc.mem_write(elf.RAM+ea-0x10000,memory[:16])
        uc.reg_write(UC_ARM64_REG_X27,elf.CPU);uc.reg_write(UC_ARM64_REG_X19,ea)
        sentinels={UC_ARM64_REG_Q0+i:rng.getrandbits(128) for i in range(24)}
        for reg,value in sentinels.items():uc.reg_write(reg,value)
        uc.reg_write(UC_ARM64_REG_FPCR,fpcr);uc.reg_write(UC_ARM64_REG_FPSR,0)
        assert elf.call(code)==int(slow),(hex(op),hex(mod),hex(ea),'path')
        assert uc.reg_read(UC_ARM64_REG_FPCR)==fpcr,'FPCR changed'
        assert all(uc.reg_read(reg)==value for reg,value in sentinels.items()),'x87 SIMD register clobber'
        got=bytes(uc.mem_read(elf.CPU,276))
        if slow:
            assert got==state,'slow branch changed state before fallback'
            if valid:assert bytes(uc.mem_read(elf.RAM+ea-0x10000,16))==memory[:16]
        else:
            assert uc.reg_read(UC_ARM64_REG_FPSR)==wantfpsr,'FP exception status mismatch'
            assert got==want,(hex(op),hex(mod),imm,'CPU mismatch')
            assert bytes(uc.mem_read(elf.RAM+ea-0x10000,16))==wantmem
            counts.setdefault('%02x-%s'%(op,'reg' if mod>=192 else 'mem'),[]).append((baseline_count,elf.count))
        cases+=1
    # All aliases/register pairs, every shuffle selector, all destination fields.
    for op in (0x28,0x29,0x58,0x59):
        for reg in range(8):
            for rm in range(8):
                for _ in range(8):trial(op,0xc0|(reg<<3)|rm)
    for imm in range(256):
        for reg in range(8):
            for rm in (reg,(reg+1)&7):trial(0xc6,0xc0|(reg<<3)|rm,imm)
    # Include NaN payloads, infinities, signed zeros, subnormals and extremes.
    floats=[0,0x80000000,1,0x80000001,0x7f800000,0xff800000,0x7f800001,0x7fc12345,
            0x3f800000,0xbf800000,0x7f7fffff,0x00800000]
    for fpcr in [0,1<<22,2<<22,3<<22,1<<24,1<<25,(1<<24)|(1<<25)]:
        for op in (0x58,0x59):
            for a in floats:
                for b in floats:
                    trial(op,0xc1,payload=struct.pack('<32I',*([a]*4+[b]*4+[0]*24)),fpcr=fpcr)
    for op in (0x28,0x29,0x58,0x59,0xc6):
        for reg in range(8):
            for _ in range(32):trial(op,reg<<3,rng.randrange(256))
        trial(op,0,ea=0x20fff0)
        for ea in (0xffff,0x11001,0x210000,0x80011000,0xffffffff):trial(op,0,ea=ea,slow=True)
    uc.mem_write(guard+(0x11000>>6),b'\x01')
    for offset in (0,16,32,48):trial(0x29,0,ea=0x11000+offset,slow=True)
    trial(0x29,0,ea=0x11040) # adjacent unmarked 64-byte line stays eligible
    summary={k:{'baseline_arm64_instructions':sum(x[0] for x in v)/len(v),
                'native_arm64_instructions':sum(x[1] for x in v)/len(v)} for k,v in counts.items()}
    report={'passed':True,'cases':cases,'mismatches':0,'actual_baseline_arm64_helper_used':True,
            'baseline_elf_sha256':hashlib.sha256(Path(args.baseline_elf).read_bytes()).hexdigest(),
            'emitter_dll_sha256':hashlib.sha256(Path(args.emitter).read_bytes()).hexdigest(),
            'nan_and_subnormal_cases':True,'x87_registers_preserved':True,'guarded_fallback_checked':True,
            'host_rounding_flush_to_zero_default_nan_and_exception_flags_compared':True,
            'instruction_counts':summary,'switch_fps_measured':False}
    Path(args.report).write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report),flush=True)


if __name__=='__main__':main()
