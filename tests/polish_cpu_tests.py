"""Production ARM64 differential tests for r25 final-polish CPU changes.

Original executable runs are read from the user's own XBE, never redistributed.
Instruction counts include warm execution/dispatch, not cold compilation.
"""
import argparse,hashlib,json,random,struct
from pathlib import Path
from jit_workload_tests import setup,run
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_X8,UC_ARM64_REG_FPCR,UC_ARM64_REG_FPSR
from capstone import Cs,CS_ARCH_X86,CS_MODE_32,CS_OP_MEM

class Runner:
    def __init__(self,path):
        self.e=setup(path);self.u=self.e.uc;self.u.hook_del(self.e.counter_hook)
    def code(self,body,jump_stop=False):
        self.body=body
        e=self.e;u=self.u;u.ctl_flush_tb();tail=b'\xe9'+struct.pack('<i',0x8000-len(body)-5) if jump_stop else b'\xc3'
        u.mem_write(e.RAM,body+tail)
        e.call(e.symbol('EngineInvalidateCode'),0x10000,len(body)+len(tail))
    def execute(self,xmm=None,fpcr=0,ea=0x30000,seed=1,budget=10000,count=False,gprs=None,eflags=0xad7):
        e=self.e;u=self.u;e.call(e.symbol('GuestMemoryClearFault'))
        e.call(e.BASE+e.symbols['_ZN2tj6engine22X87FastInvalidateImageEPKh'][0],e.CPU+40)
        state=bytearray(276);r=random.Random(seed)
        regs=[r.getrandbits(32),7,0xa5a5a5a5,0xf00d1234,0x1f0000,0x30000,ea,0x40000]
        if gprs:
            for reg,value in gprs.items():regs[reg]=value
        struct.pack_into('<10I',state,0,*regs,0x10000,eflags)
        struct.pack_into('<H',state,40,0x027f);struct.pack_into('<H',state,48,0xffff)
        state[148:276]=xmm if xmm is not None else r.randbytes(128)
        u.mem_write(e.CPU,bytes(state));u.mem_write(e.RAM+0x20000,r.randbytes(512))
        u.mem_write(e.RAM+0x30000,b'\xa5'*512);u.mem_write(e.RAM+0x1ffe00,b'\x5a'*512)
        u.mem_write(e.RAM+0x1e0000,struct.pack('<I',0x18000));u.reg_write(UC_ARM64_REG_X8,e.CPU+0x2000)
        u.reg_write(UC_ARM64_REG_FPCR,fpcr);u.reg_write(UC_ARM64_REG_FPSR,0)
        hook=u.hook_add(UC_HOOK_CODE,e._instruction) if count else None
        try:e.call(e.symbol('_ZN2tj6engine3RunERNS0_8CpuStateEjm'),e.CPU,0x18000,budget)
        except Exception:
            print('runner failure body',self.body.hex(),'ea',hex(ea),'seed',seed,flush=True);raise
        instructions=e.count
        if hook is not None:u.hook_del(hook)
        fpsr=u.reg_read(UC_ARM64_REG_FPSR);actual_fpcr=u.reg_read(UC_ARM64_REG_FPCR)
        result=bytes(u.mem_read(e.CPU+0x2000,24))
        e.call(e.BASE+e.symbols['_ZN2tj6engine17X87FastFlushImageEPh'][0],e.CPU+40)
        out=bytes(u.mem_read(e.CPU,276))+result+bytes(u.mem_read(e.RAM+0x20000,512))+bytes(u.mem_read(e.RAM+0x30000,512))+bytes(u.mem_read(e.RAM+0x1ffe00,512))+struct.pack('<II',fpsr,actual_fpcr)
        return out,instructions

def retail_runs(path):
    b=Path(path).read_bytes();u=lambda at:struct.unpack_from('<I',b,at)[0];base=u(0x104)
    md=Cs(CS_ARCH_X86,CS_MODE_32);md.detail=True;md.skipdata=True;runs=[];pending=[]
    def flush():
        if len(pending)>1:runs.append((pending[0].address,b''.join(bytes(x.bytes) for x in pending)))
        pending.clear()
    for i in range(u(0x11c)):
        at=u(0x120)-base+i*56;flags,va,vs,off,size=struct.unpack_from('<5I',b,at)
        if b[u(at+20)-base:].split(b'\0')[0]!=b'.text':continue
        for ins in md.disasm(b[off:off+size],va):
            if ins.mnemonic in {'movaps','addps','mulps','shufps'} and ins.bytes[:1]==b'\x0f' and not any(x.type==CS_OP_MEM for x in ins.operands):pending.append(ins)
            else:flush()
        flush()
    return runs

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ['baseline','candidate','xbe','report']:p.add_argument('--'+name,required=True)
    p.add_argument('--suite',choices=['sse','memory'],required=True);a=p.parse_args()
    old=Runner(a.baseline);new=Runner(a.candidate);cases=0;digest=hashlib.sha256();bench=[]
    def compare(**kw):
        nonlocal cases
        x=old.execute(**kw);y=new.execute(**kw);assert x[0]==y[0],(cases,kw,x[0].hex(),y[0].hex())
        cases+=1;digest.update(y[0]);return x[1],y[1]
    def code(b):old.code(b);new.code(b)
    fpcrs=[0,1<<22,2<<22,3<<22,1<<24,1<<25,(1<<24)|(1<<25)]
    if a.suite=='sse':
        # Aliases, direction reversal, all shuffle controls and dependence on old
        # destination values. No value remains cached beyond the register run.
        for op in [0x28,0x29,0x58,0x59,0xc6]:
            for d in range(8):
                for s in range(8):
                    for imm in ([0,0x1b,0x55,0xff] if op==0xc6 else [0]):
                        b=bytes([0x0f,op,0xc0|(d<<3)|s])+(bytes([imm]) if op==0xc6 else b'')
                        b+=bytes([0x0f,0x58,0xc0|(s<<3)|d,0x0f,0x29,0xc0|(d<<3)|((d+1)&7)])
                        code(b);compare(seed=op*64+d*8+s)
        for imm in range(256):
            code(bytes([0x0f,0xc6,0xc1,imm,0x0f,0xc6,0xc8,255-imm]));compare(seed=imm)
        floats=[0,0x80000000,1,0x80000001,0x7f800000,0xff800000,0x7f800001,0x7fc12345,0x3f800000,0xbf800000,0x7f7fffff,0x00800000]
        code(bytes.fromhex('0f58c1 0f59c2 0fc6c01b 0f28d0 0f58d3'))
        for fpcr in fpcrs:
            for x in floats:
                for y in floats:
                    compare(xmm=struct.pack('<32I',*([x]*4+[y]*4+[0x3fc00000]*4+[0]*20)),fpcr=fpcr)
        for n in [2,3,5,12,63,64,65,127]:
            # All eight XMM operands force conservative per-op fallback; seven
            # fit the local allocator. Test both near decoder/block boundaries.
            for regs in [1,2,4,7,8]:
                b=b''.join(bytes([0x0f,0x58,0xc0|((i%regs)<<3)|((i+1)%regs)]) for i in range(n))
                code(b);compare(seed=n+regs)
                for budget in [1,n//2,n,n+1]:compare(seed=n+regs,budget=budget)
        retail=[]
        for addr,b in retail_runs(a.xbe):
            code(b);compare()
            x=y=0
            for seed in range(4):
                for fpcr in fpcrs:
                    v,w=compare(seed=seed,fpcr=fpcr,count=fpcr==0);x+=v if fpcr==0 else 0;y+=w if fpcr==0 else 0
            retail.append({'entry':hex(addr),'bytes_sha256':hashlib.sha256(b).hexdigest(),'baseline_arm64_instructions':x,'candidate_arm64_instructions':y})
        bench=retail
    else:
        ops=[b'\x8b\x06',b'\x66\x8b\x06',b'\x8a\x06',b'\x0f\xb6\x06',b'\x0f\xb7\x06',b'\x0f\xbe\x06',b'\x0f\xbf\x06',
             b'\x89\x06',b'\x66\x89\x06',b'\x88\x06',b'\x01\x06',b'\x66\x01\x06',b'\x00\x06']
        addresses=[0xfffd,0xfffe,0xffff,0x10000,0x10001,0x30000,0x30001,0x3003c,0x3003d,0x3003e,0x3003f,0x30040,0x20fffc,0x20fffd,0x20fffe,0x20ffff,0x210000,0xffffffff]
        # Avoid modifying the code image in the general load/store grid; live
        # SMC and next-instruction mutation have their own regression suite.
        addresses=[x for x in addresses if x not in [0x10000,0x10001]]
        for op in ops:
            code(b'\x90'+op) # retain a retired NOP before r25's first-load fault bug
            for ea in addresses+[x|0x80000000 for x in addresses if x<0x10000000]:
                for seed in range(4):compare(ea=ea,seed=seed)
        # ModRM/SIB/displacement paths, signed/unsigned narrow loads and stores.
        for op in [b'\x8b',b'\x89',b'\x0f\xbe',b'\x0f\xbf']:
            for d in [1,2,3,6,7]:
                code(op+bytes([0x40|(d<<3)|6,0x3f]));compare(ea=0x30000)
        for prefix in [b'',b'\x66']:
            code(prefix+b'\x8b\x06'+prefix+b'\x89\x07');compare(count=True)
    r={'passed':True,'suite':a.suite,'cases':cases,'state_fpu_memory_faults_retirement_fpcr_fpsr_identical':True,
        'baseline_elf_sha256':hashlib.sha256(Path(a.baseline).read_bytes()).hexdigest(),
        'candidate_elf_sha256':hashlib.sha256(Path(a.candidate).read_bytes()).hexdigest(),
        'result_sha256':digest.hexdigest(),'real_xbe_runs':bench,'switch_performance_measured':False,
        'limits':'Production ARM64 in Unicorn; seeded states, no dynamic gameplay frequency weighting, GPU, Horizon or cycle model.'}
    Path(a.report).write_text(json.dumps(r,indent=2)+'\n');print(json.dumps(r,indent=2),flush=True)

if __name__=='__main__':main()
