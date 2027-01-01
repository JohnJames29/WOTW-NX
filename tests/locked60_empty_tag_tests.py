"""Production empty-tag fact differential and independent physical-tag oracle.

Complete 2 MiB guest RAM, CPU/FPU/fault/retirement and host FP state compare.
Every dynamically used x29 empty fact is independently checked against the
actual physical guest tag word and current TOP. No Switch timing is measured.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from jit_workload_tests import setup
from unicorn import UC_HOOK_CODE
import unicorn.arm64_const as ar


class Harness:
    def __init__(self,path):
        self.e=setup(path);self.u=self.e.uc
        self.u.hook_del(self.e.counter_hook)
        self.hits=0;self.misses=0;self.helper_entries=0;self.clobbers=0
        self.return_hooks=[];self.returns=set();self.counting=False;self.count=0
        def returned(u,pc,size,data):
            self.clobbers+=1
            for reg in list(range(1,18))+[30]:
                u.reg_write(getattr(ar,'UC_ARM64_REG_X'+str(reg)),0xabc00000+reg)
            for reg in list(range(8))+list(range(16,32)):
                u.reg_write(getattr(ar,'UC_ARM64_REG_Q'+str(reg)),(0xabcd0123456789ef<<64)|reg)
            u.reg_write(ar.UC_ARM64_REG_NZCV,0xf0000000)
        def helper(u,pc,size,data):
            ret=u.reg_read(ar.UC_ARM64_REG_X30)
            if not 0x7200000000<=ret<0x7202000000:return
            self.helper_entries+=1
            assert u.reg_read(ar.UC_ARM64_REG_X29)==0,'A real helper entered with stale context/tag facts'
            if ret not in self.returns:
                self.returns.add(ret);self.return_hooks.append(u.hook_add(UC_HOOK_CODE,returned,begin=ret,end=ret))
        names=['JitLoad32T','JitX87FallbackRunN','X87ExecER','SseExecER']
        for name,v in self.e.symbols.items():
            if any(part in name for part in names):
                address=self.e.BASE+v[0];self.u.hook_add(UC_HOOK_CODE,helper,begin=address,end=address)
        def native(u,pc,size,data):
            if not self.counting:return
            self.count+=1
            word=struct.unpack('<I',u.mem_read(pc,4))[0]
            # The candidate's new TBNZ w29,#8..15. Other bit branches do not
            # carry tag facts and remain outside this independent oracle.
            if (word&0x7e00001f)==0x3600001d and word&(1<<24):
                bit=((word>>19)&31)|((word>>26)&32)
                if 8<=bit<16:
                    proof=u.reg_read(ar.UC_ARM64_REG_X29)
                    if proof&(1<<bit):
                        self.hits+=1
                        assert proof&1
                        sw=struct.unpack('<H',u.mem_read(self.e.CPU+44,2))[0]
                        tw=struct.unpack('<H',u.mem_read(self.e.CPU+48,2))[0]
                        physical=((sw>>11)+(bit-8))&7
                        assert (tw>>(physical*2))&3==3,(hex(proof),hex(sw),hex(tw),bit)
                    else:self.misses+=1
        self.u.hook_add(UC_HOOK_CODE,native,begin=0x7200000000,end=0x7202000000)
    def code(self,code):
        for hook in self.return_hooks:self.u.hook_del(hook)
        self.return_hooks.clear();self.returns.clear()
        self.u.mem_write(self.e.RAM,code)
        self.e.call(self.e.symbol('EngineInvalidateCode'),0x10000,len(code))
    def initialize(self,top=0,cw=0x027f,tw=0xffff,fpcr=0,bits=0x3fa00000,alias=0x80030000):
        e=self.e;u=self.u
        e.call(e.symbol('GuestMemoryClearFault'))
        e.call(e.BASE+e.symbols['_ZN2tj6engine22X87FastInvalidateImageEPKh'][0],e.CPU+40)
        cpu=bytearray(276)
        struct.pack_into('<10I',cpu,0,0,3,alias,0,0x1f0000,0,0x30000,0x40000,0x10000,0xad7)
        struct.pack_into('<HHHHH',cpu,40,cw,0,top<<11,0,tw)
        # Dirty nonempty slots contain explicit finite ext80 payloads. This is
        # a coherent image rather than silently treating zero bytes as normal.
        for slot in range(8):struct.pack_into('<QH',cpu,68+slot*10,0x8000000000000000,0x3fff)
        u.mem_write(e.CPU,bytes(cpu))
        source=bytearray(512)
        for i in range(8):struct.pack_into('<I',source,i*4,bits if i==0 else 0x3f000000+i*0x10000)
        struct.pack_into('<H',source,0x20,0x067f)
        # FLDENV deliberately changes TOP and tags after a committed proof;
        # the helper must invalidate x29 before this new environment is used.
        struct.pack_into('<HHHHH',source,0x40,0x027f,0,((top+3)&7)<<11,0,0x0000)
        u.mem_write(e.RAM+0x20000,bytes(source));u.mem_write(e.RAM+0x30000,b'\xaa'*512)
        u.mem_write(e.RAM+0x1e0000,struct.pack('<I',0x18000))
        if tw==0xffff and cw==0x027f:
            # Establish the original fast-shadow owner using real helpers.
            # Balanced push/pop preserves every starting TOP and empty tag;
            # the stale popped 1.0 bytes remain fully observable and compared.
            helper=e.BASE+e.symbols['_ZN2tj6engine7X87ExecERNS0_8CpuStateEhhj'][0]
            e.call(helper,e.CPU,0xd9,0xe8,0);e.call(helper,e.CPU,0xdd,0xd8,0)
        u.reg_write(ar.UC_ARM64_REG_FPCR,fpcr);u.reg_write(ar.UC_ARM64_REG_FPSR,0)
    def slice(self,budget):
        e=self.e;u=self.u;u.reg_write(ar.UC_ARM64_REG_X8,e.CPU+0x2000)
        self.count=0;self.counting=True
        try:e.call(e.BASE+e.symbols['_ZN2tj6engine3RunERNS0_8CpuStateEjm'][0],e.CPU,0x18000,budget)
        finally:self.counting=False
        count=self.count
        rr=bytes(u.mem_read(e.CPU+0x2000,24));kind=struct.unpack_from('<I',rr)[0]
        fp=struct.pack('<II',u.reg_read(ar.UC_ARM64_REG_FPCR),u.reg_read(ar.UC_ARM64_REG_FPSR))
        e.call(e.BASE+e.symbols['_ZN2tj6engine17X87FastFlushImageEPh'][0],e.CPU+40)
        return bytes(u.mem_read(e.CPU,276))+rr+fp,bytes(u.mem_read(e.RAM,0x200000)),kind,count


def body(depth=1,kind='direct',fxch=False):
    # All relative output heads 0..7 are reached by 1..8 pushes followed by
    # one pop. The target's new push consumes the just-proven empty slot.
    prefix=b''.join(bytes([0xd9,0x46,i*4]) for i in range(depth))
    if fxch and depth>1:prefix+=bytes.fromhex('d9c9')
    prefix+=bytes.fromhex('dd1f')
    middle={'direct':'eb00','same_block':'90','dynamic':'bb00000100 ffe3',
            'alias_helper':'eb00 8b02 eb00','canonical_read':'eb00 8b06 eb00',
            'clear_helper':'eb00 dbe2 eb00','init_helper':'eb00 dbe3 eb00',
            'cw_helper':'eb00 d96e20 eb00','env_helper':'eb00 d96640 eb00',
            'sse_helper':'eb00 f30f1006 eb00','sse_native':'eb00 0f28c1 0f58c2 eb00',
            'status_only':'eb00 dfe0 eb00','two_empty':'eb00'}[kind]
    target=bytes.fromhex('d94604 dd5f08')
    if kind=='two_empty':target=bytes.fromhex('d94604 d94608 dec1 dd5f08')
    raw=prefix+bytes.fromhex(middle)+target+bytes.fromhex('ddd8')*(depth-1)+b'\xc3'
    if kind=='dynamic':
        at=raw.index(b'\xbb')
        raw=raw[:at+1]+struct.pack('<I',0x10000+at+7)+raw[at+5:]
    return raw


def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ['baseline','candidate','report']:p.add_argument('--'+n,type=Path,required=True)
    a=p.parse_args();old,new=Harness(a.baseline),Harness(a.candidate)
    cases=slices=0;digest=hashlib.sha256();bench=[]
    def code(raw):old.code(raw);new.code(raw)
    def compare(label,budget=10000,**kw):
        nonlocal cases,slices
        for h in [old,new]:h.initialize(**kw)
        total_a=total_b=0
        for index in range(1000):
            x=old.slice(budget);y=new.slice(budget)
            assert x[:3]==y[:3],(label,kw,budget,index,'CPU/RAM/FP/fault/retirement mismatch')
            digest.update(y[0]);digest.update(y[1]);slices+=1;total_a+=x[3];total_b+=y[3]
            if x[2]!=3:break
        else:raise AssertionError(('unterminated',label,kw,budget))
        cases+=1
        return total_a,total_b
    for depth in range(1,9):
        for fxch in [False,True]:
            for kind in ['direct','dynamic','same_block','two_empty','status_only']:
                raw=body(depth,kind,fxch);code(raw)
                for top in range(8):
                    for budget in [1,3,7,64,10000]:
                        compare((depth,fxch,kind),top=top,budget=budget)
    for kind in ['direct','alias_helper','canonical_read','clear_helper','init_helper',
                 'cw_helper','env_helper','sse_helper','sse_native']:
        code(body(2,kind,True))
        for top in range(8):
            for cw in [0x017f,0x027f,0x037f,0x067f,0x0a7f,0x0e7f,0x027e]:
                compare(kind,top=top,cw=cw)
            for fpcr in [1<<22,2<<22,3<<22,1<<24,1<<25,(1<<24)|(1<<25)]:
                compare(kind,top=top,fpcr=fpcr)
            for tw in [0,0x5555,0xaaaa,0xfffc,0x3fff,0xaaff]:
                compare(kind,top=top,tw=tw)
            for bits in [0,0x80000000,1,0x007fffff,0x7f800000,0xff800000,0x7fc12345,0x7f812345]:
                compare(kind,top=top,bits=bits)
            compare(kind,top=top,alias=0xfffffffC)
    # Warm original decode/link output, then compare counts without compiler.
    for kind in ['direct','dynamic','canonical_read','alias_helper','sse_native']:
        code(body(2,kind,True));compare(kind)
        x,y=compare(kind)
        bench.append({'kind':kind,'baseline_native_arm64_instructions':x,'candidate_native_arm64_instructions':y})
    assert new.hits>0 and new.misses>0 and old.hits==0
    assert old.helper_entries and new.helper_entries
    report={'passed':True,'cases':cases,'slices_compared':slices,
            'all_eight_starting_top_and_relative_output_head_cases':True,
            'full_guest_ram_cpu_fpu_fault_retirement_host_fp_equal':True,
            'independent_physical_tag_oracle':{'used_fact_hits':new.hits,'cold_unknown_misses':new.misses},
            'real_native_helper_entry_x29_zero':{'baseline':old.helper_entries,'candidate':new.helper_entries},
            'legal_helper_return_gpr_neon_nzcv_clobbers':{'baseline':old.clobbers,'candidate':new.clobbers},
            'warm_controls':bench,'state_sha256':digest.hexdigest(),
            'baseline_elf_sha256':hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
            'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
            'test_sha256':hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
            'switch_performance_measured':False,'scope':__doc__}
    a.report.write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(report),flush=True)


if __name__=='__main__':main()
