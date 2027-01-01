"""Execute baseline/candidate x87 exceptional and integer-source cases in ARM64.

Both sides execute their own real x86 decoder, JIT, fast and exact helpers.
The test compares complete CPU/FNSAVE bytes, output RAM and retire/fault results.
"""
import argparse,hashlib,json,random,struct
from pathlib import Path
from jit_workload_tests import setup
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_X8

def exact_symbol(e,name):return e.BASE+e.symbols[name][0]

def execute(e,code,source,cw=0x027f,sw=0,tw=0xffff,source_ea=0x30000,dest_ea=0x40000,entry=0x10000,invalidate=True):
    u=e.uc;e.call(e.symbol('GuestMemoryClearFault'))
    e.call(exact_symbol(e,'_ZN2tj6engine22X87FastInvalidateImageEPKh'),e.CPU+40)
    if invalidate:
        u.mem_write(e.RAM+entry-0x10000,code);e.call(e.symbol('EngineInvalidateCode'),entry,len(code))
    cpu=bytearray(276);struct.pack_into('<10I',cpu,0,0,0,0,0,0x1f0000,0,source_ea,dest_ea,entry,2)
    struct.pack_into('<HHHHH',cpu,40,cw,0,sw,0,tw)
    u.mem_write(e.CPU,bytes(cpu));u.mem_write(e.RAM+0x20000,source.ljust(256,b'\0'))
    u.mem_write(e.RAM+0x30000,b'\xaa'*256)
    u.mem_write(e.RAM+(0x1f0000-0x10000),struct.pack('<I',0x18000))
    u.reg_write(UC_ARM64_REG_X8,e.CPU+0x2000)
    generation=e.symbol('g_pageGenE');gen_before=struct.unpack('<I',u.mem_read(generation,4))[0]
    e.call(exact_symbol(e,'_ZN2tj6engine3RunERNS0_8CpuStateEjm'),e.CPU,0x18000,10000)
    e.maximum_fp_count=e.count
    rr=bytes(u.mem_read(e.CPU+0x2000,24))
    e.call(exact_symbol(e,'_ZN2tj6engine17X87FastFlushImageEPh'),e.CPU+40)
    gen_after=struct.unpack('<I',u.mem_read(generation,4))[0]
    return bytes(u.mem_read(e.CPU,276))+bytes(u.mem_read(e.RAM+0x30000,256))+rr+bytes(u.mem_read(e.RAM,128))+struct.pack('<I',(gen_after-gen_before)&0xffffffff)

def cases():
    r=random.Random(0x574f5457)
    f32=[0,0x80000000,1,0x007fffff,0x00800000,0x3f000000,0x3f800000,0xbf800000,0x7f7fffff,
         0x7f800000,0xff800000,0x7fc01234,0x7f801234]+[r.getrandbits(32) for _ in range(80)]
    bodies=['d906 90 d80e 90 d806 90 d91f c3','d906 90 d836 90 d91f c3',
            'd906 90 d9fa 90 d91f c3','d906 90 d9fc 90 d91f c3',
            'd906 90 d9e0 90 d9e1 90 d91f c3','d906 90 d81e dfe0 c3',
            'd906 90 d9c0 90 d8c1 90 d91f ddd8 c3']
    for bits in f32:
        for body in bodies:yield 'short_float',bytes.fromhex(body),struct.pack('<I',bits),{}
    ints=[-(1<<63),-(1<<53)-1,-(1<<53),-(1<<53)+1,-(1<<31),-32768,-1,0,1,32767,(1<<31)-1,
          (1<<53)-1,1<<53,(1<<53)+1,(1<<63)-1]+[r.randrange(-(1<<53),1<<53) for _ in range(50)]
    for v in ints:
        for load in ['db06','df06','df2e']:
            for body in [load+' 90 d91f c3',load+' d9e8 dec1 d91f c3',load+' d9fa d91f c3']:
                # First iteration establishes the shadow; the next two exercise
                # actual emitted integer loads with the normal fast gate live.
                raw=bytes.fromhex(body)
                yield 'integer_load',raw[:-1]*3+b'\xc3',struct.pack('<q',v),{}
    for size,op in [(4,0xda),(2,0xde)]:
        for v in [-32768,-31,-1,0,1,7,32767]:
            src=struct.pack('<f',1.75)+struct.pack('<i',v)
            for kind in range(8):
                mem=bytes([op,0x40|(kind<<3)|6,4])
                tail=bytes.fromhex('dfe0 c3') if kind in [2,3] else bytes.fromhex('d91f c3')
                yield 'integer_arithmetic',bytes.fromhex('d906')+mem+tail,src,{}
    for cw in [0x017f,0x027f,0x037f,0x067f,0x0a7f,0x0e7f,0x027e]:
        for sw in [0,1,0x20,0x200,0x3800,0x7f00]:
            for body in [bodies[0],'db06 90 d91f c3','df2e 90 d91f c3']:
                yield 'environment',bytes.fromhex(body),struct.pack('<Q',0x3fc00000),{'cw':cw,'sw':sw}
    for ea in [0xfffc,0x20fffd,0xfffffffc,0x80030000,0xa0030000]:
        for body in ['d906 90 d91f c3','db06 90 d91f c3','df06 90 d91f c3','df2e 90 d91f c3']:
            yield 'memory_guard',bytes.fromhex('d9e8 ddd8')+bytes.fromhex(body),struct.pack('<Q',7),{'source_ea':ea}
    for tw in [0,0x5555,0xaaaa,0xfffc,0x3fff]:
        yield 'stack_tags',bytes.fromhex('d906 90 d906 90 d906 90 d91f d91f d91f c3'),struct.pack('<f',1.5),{'tw':tw}
    for ea in [0x10000,0x10001,0x20ffff,0xfffffffc]:
        yield 'store_guard',bytes.fromhex(bodies[0]),struct.pack('<f',1.25),{'dest_ea':ea}
    # The first halfword is in an untracked 64-byte line, while the second
    # halfword touches the line being executed. Also cover watched-first /
    # unwatched-last. Both sides must take the original fallback; baseline x87
    # helpers explicitly do not invalidate SMC generations (L_X87 documents it).
    for entry,ea in [(0x10040,0x1003e),(0x10040,0x1003f),(0x10000,0x1003e),(0x10000,0x1003f)]:
        yield 'cross_line_store_guard',bytes.fromhex('d9e8 ddd8 90 d906 90 d91f c3'),struct.pack('<f',1.25),{'dest_ea':ea,'entry':entry}
    yield 'modify_next_instructions',bytes.fromhex('d906 90 d91f 90 90 90 90 c3'),struct.pack('<I',0x90909090),{'dest_ea':0x10005}

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--baseline',required=True);p.add_argument('--candidate',required=True);p.add_argument('--report',required=True)
    a=p.parse_args();old=setup(a.baseline);new=setup(a.candidate)
    old.uc.hook_del(old.counter_hook);new.uc.hook_del(new.counter_hook)
    for e in [old,new]:
        e.maximum_fp_fallback=0
        def fallback(u,addr,size,data):data.maximum_fp_fallback+=1
        e.uc.hook_add(UC_HOOK_CODE,fallback,e,begin=e.symbol('JitX87FallbackRunN'),end=e.symbol('JitX87FallbackRunN'))
    n=0;groups={};digest=hashlib.sha256()
    for group,code,source,options in cases():
        old_fallback=new.maximum_fp_fallback
        x=execute(old,code,source,**options);y=execute(new,code,source,**options)
        if x!=y:
            raise AssertionError({'case':n,'group':group,'code':code.hex(),'source':source.hex(),'options':options,
                'different_bytes':[(i,a,b) for i,(a,b) in enumerate(zip(x,y)) if a!=b][:30]})
        if group=='cross_line_store_guard':
            assert new.maximum_fp_fallback-old_fallback>=2,('watched store bypassed original fallback',group,options)
        digest.update(y);n+=1;groups[group]=groups.get(group,0)+1
        if n%250==0:print(n,'cases passed',flush=True)
    report={'passed':True,'cases':n,'groups':groups,'result_sha256':digest.hexdigest(),
        'baseline_elf_sha256':hashlib.sha256(Path(a.baseline).read_bytes()).hexdigest(),
        'candidate_elf_sha256':hashlib.sha256(Path(a.candidate).read_bytes()).hexdigest(),
        'switch_performance_measured':False,'description':__doc__,
        'known_baseline_limitation':'x87 stores into code take the existing guarded fallback, which does not invalidate SMC generations. This test preserves that behavior and verifies fallback selection, not correct general x87 self-modifying-code support.'}
    Path(a.report).write_text(json.dumps(report,indent=2)+'\n');print(report,flush=True)
if __name__=='__main__':main()
