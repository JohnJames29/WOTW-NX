"""Differential execution of the production ARM64 JIT, including retail code.

Unicorn instruction counts measure work, not cycles or Switch frame rates.
The user's original XBE is read locally and is never included in the report.
"""
import argparse, hashlib, json, random, struct
from pathlib import Path
from jit_workload_tests import setup
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_X8
from capstone import Cs, CS_ARCH_X86, CS_MODE_32, CS_OP_REG, CS_OP_MEM


class Runner:
    def __init__(self,path):
        self.e=setup(path);self.u=self.e.uc;self.u.hook_del(self.e.counter_hook)
        self.run_symbol=self.e.symbol('_ZN2tj6engine3RunERNS0_8CpuStateEjm')
        self.cases=0;self.digest=hashlib.sha256()

    def code(self,body):
        # Bound Unicorn's host translation cache during the large differential
        # matrix; this does not flush or alter the guest JIT's own code cache.
        self.u.ctl_flush_tb()
        self.u.mem_write(self.e.RAM,body+b'\xc3')
        self.e.call(self.e.symbol('EngineInvalidateCode'),0x10000,len(body)+1)

    def invoke(self,value,flags=0x202,reg=0,count=False,kind=0,budget=1000):
        e=self.e;u=self.u;cpu=bytearray(276)
        regs=[value,0xa5a55a5a,0x33333333,0x88888888,0x1f0000,0x50000,0x30000,0x40000]
        if reg!=4:regs[reg]=value
        struct.pack_into('<10I',cpu,0,*regs,0x10000,flags)
        struct.pack_into('<H',cpu,40,0x027f);struct.pack_into('<H',cpu,48,0xffff)
        e.call(e.symbol('GuestMemoryClearFault'))
        u.mem_write(e.CPU,bytes(cpu));u.mem_write(e.RAM+0x1e0000,struct.pack('<I',0x18000))
        u.reg_write(UC_ARM64_REG_X8,e.CPU+0x2000)
        hook=u.hook_add(UC_HOOK_CODE,e._instruction) if count else None
        e.call(self.run_symbol,e.CPU,0x18000,budget)
        if hook is not None:u.hook_del(hook)
        result=bytes(u.mem_read(e.CPU+0x2000,24));gotkind,addr,detail=struct.unpack_from('<III',result)
        steps=struct.unpack_from('<Q',result,16)[0]
        if kind is not None:assert gotkind==kind,(gotkind,hex(addr),hex(detail),steps)
        state=bytes(u.mem_read(e.CPU,276));self.digest.update(state);self.cases+=1
        return state,steps,e.count,(gotkind,addr,detail)


def equal(old,new,*args,**kw):
    a=old.invoke(*args,**kw);b=new.invoke(*args,**kw)
    assert a[:2]==b[:2] and a[3]==b[3],(args,kw,a[0].hex(),b[0].hex(),a[1:],b[1:])
    return a,b


def retail_snippets(path):
    b=Path(path).read_bytes();U=lambda at:struct.unpack_from('<I',b,at)[0]
    assert b[:4]==b'XBEH';base=U(0x104);m=Cs(CS_ARCH_X86,CS_MODE_32);m.detail=True;m.skipdata=True
    snippets=[];pre=[];census={};seen=set()
    allowed={'mov','lea','xor','and','or','add','sub','inc','dec','test','cmp','shl','shr','sar','sal','rol','ror','cdq'}
    targets={'shl','shr','sar','sal','rol','ror','cdq'}
    gpr={'eax','ecx','edx','ebx','esp','ebp','esi','edi','ax','cx','dx','bx','sp','bp','si','di','al','cl','dl','bl','ah','ch','dh','bh'}
    for i in range(U(0x11c)):
        at=U(0x120)-base+i*56;flags,va,vs,off,n=struct.unpack_from('<5I',b,at)
        name=b[U(at+20)-base:].split(b'\0',1)[0]
        if name!=b'.text':continue # exclude data and bundled-library linear disassembly
        pre=[]
        for ins in m.disasm(b[off:off+n],va):
            if ins.mnemonic in targets:census[ins.mnemonic]=census.get(ins.mnemonic,0)+1
            valid=ins.mnemonic in allowed
            if valid:
                ops=ins.operands
                if ins.mnemonic!='lea' and any(o.type==CS_OP_MEM for o in ops):valid=False
                if any(o.type==CS_OP_REG and ins.reg_name(o.reg) not in gpr for o in ops):valid=False
                if 0x67 in ins.prefix:valid=False # address-size forms not used by this decoder
                if ops and ops[0].type==CS_OP_REG and ins.reg_name(ops[0].reg) in {'esp','sp'}:valid=False
            if not valid:pre=[];continue
            pre=(pre+[ins])[-4:]
            if ins.mnemonic in targets and bytes(ins.bytes) not in seen:
                seen.add(bytes(ins.bytes));body=b''.join(bytes(x.bytes) for x in pre)
                snippets.append((ins.address,body))
    return snippets,{'xbe_sha256':hashlib.sha256(b).hexdigest(),'section':'.text','linear_disassembly_census_not_dynamic_hotness':census}


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--baseline',required=True);p.add_argument('--candidate',required=True)
    p.add_argument('--xbe',required=True);p.add_argument('--report',required=True);a=p.parse_args()
    old=Runner(a.baseline);new=Runner(a.candidate);rows=[]
    rng=random.Random(0x57303235)
    values=[0,1,0x7fffffff,0x80000000,0xffffffff,0xaaaaaaaa,0x55555555]+[rng.getrandbits(32) for _ in range(5)]
    counts=list(range(32))+[32,33,63,64,127,128,255]
    total=0
    for op in [0,1,4,5,6,7]:
        before=old.cases;ib=ic=0
        for reg in range(8):
            for n in counts:
                body=bytes([0xc1,0xc0|(op<<3)|reg,n])
                if reg==4:body=b'\x89\xe2'+body+b'\x89\xe0\x89\xd4'
                old.code(body);new.code(body)
                equal(old,new,0,0x202,reg) # exclude cold compilation from counts
                for j,v in enumerate(values):
                    flags=0x202|((j*0x113)&0x8d5)
                    x,y=equal(old,new,v,flags,reg,count=(j==0))
                    if j==0:ib+=x[2];ic+=y[2]
        rows.append({'operation':['rol','ror','rcl','rcr','shl','shr','sal','sar'][op],
                     'cases':old.cases-before,'warm_arm64_baseline':ib,'warm_arm64_candidate':ic})
        print(rows[-1],flush=True)
    # CWD preserves the high half of EDX; CDQ replaces the complete register.
    for body in [b'\x99',b'\x66\x99']:
        old.code(body);new.code(body)
        for v in values:
            for f in [2,0x8d7,0x202,0xffffffff]:equal(old,new,v,f)
    # The later producer may kill shift flags only across non-faulting register
    # operations. ADC, PUSHFD, memory faults, and block exits remain observers.
    for op in [0,1,4,5,6,7]:
        for n in [0,1,7,31,32,33]:
            for suffix in [bytes.fromhex(x) for x in ['01d8','40 01d8','89c2 85db','11d8','9c 5a','8b16 01d8']]:
                body=bytes([0xc1,0xc0|(op<<3),n])+suffix
                old.code(body);new.code(body)
                for v in values:equal(old,new,v,0xad7)
    # Absolute stores: canonical aliases, unaligned/cross-line endpoints, all
    # scalar widths, and subsequent reloads. Bounds/SMC cases are separate below.
    for addr in [0x30000,0x3003d,0x3003e,0x3003f,0x80030000,0x8003003f]:
        for prefix,store,load,size in [(b'',b'\xa3',b'\xa1',4),(b'\x66',b'\xa3',b'\xa1',2),(b'',b'\xa2',b'\xa0',1)]:
            body=prefix+store+struct.pack('<I',addr)+prefix+load+struct.pack('<I',addr)
            old.code(body);new.code(body)
            for v in values:
                equal(old,new,v,0xad7)
                off=(addr&0x7fffffff)-0x10000
                assert old.u.mem_read(old.e.RAM+off,size)==new.u.mem_read(new.e.RAM+off,size)
    # Real self-modification changes the following MOV immediate. The live guard
    # must force the shared invalidator and a fresh decode before executing it.
    for v in values:
        body=bytes.fromhex('a3 06000100 b8 78563412')
        old.code(body);new.code(body);equal(old,new,v,0xad7)
        assert old.u.mem_read(old.e.RAM,11)==new.u.mem_read(new.e.RAM,11)
    # Test FIRST and LAST watched bytes independently, including stores that
    # straddle a guard line. Watching is conservative; the slow helper must run.
    for addr in [0x30000,0x3003f,0x8003003f]:
        for last_only in [False,True]:
            body=b'\xa3'+struct.pack('<I',addr)
            counts_slow=[]
            for runner in [old,new]:
                runner.code(body);u=runner.u;e=runner.e
                guard=struct.unpack('<Q',u.mem_read(e.symbol('g_jitGuardE'),8))[0]
                low=addr&0x0fffffff;first=low>>6;last=(low+3)>>6
                u.mem_write(guard+first,b'\0');u.mem_write(guard+last,b'\0')
                u.mem_write(guard+(last if last_only else first),b'\1')
                hits=[0]
                def hit(u,pc,size,data):hits[0]+=1
                fn=e.symbol('JitStoreSlow');h=u.hook_add(UC_HOOK_CODE,hit,begin=fn,end=fn)
                runner.invoke(0xf00d1234,0xad7);u.hook_del(h)
                counts_slow.append(hits[0]);u.mem_write(guard+first,b'\0');u.mem_write(guard+last,b'\0')
            assert counts_slow[0]>0 and counts_slow[1]>0,(addr,last_only,counts_slow)
    for addr in [0xffff,0x20fffd,0x210000,0x8020fffd,0xffffffff]:
        body=b'\xa3'+struct.pack('<I',addr)
        old.code(body);new.code(body);equal(old,new,0xf00d1234,0xad7,kind=2)
    for op in [0,1,4,5,6,7]:
        body=bytes([0xc1,0xc0|(op<<3),1])+bytes.fromhex('be 00002100 8b16 01d8')
        old.code(body);new.code(body);equal(old,new,0xf00d1234,0xad7,kind=2)
        body=bytes([0xc1,0xc0|(op<<3),1])+bytes.fromhex('01d8 85c0')
        old.code(body);new.code(body)
        for budget in range(1,8):equal(old,new,0xf00d1234,0xad7,kind=None,budget=budget)
    snippets,retail=retail_snippets(a.xbe);rb=rc=0;sample=[]
    for address,body in snippets:
        old.code(body);new.code(body)
        equal(old,new,0,0xad7)
        for j,v in enumerate(values[:4]):
            x,y=equal(old,new,v,0xad7,count=(j==0))
            if j==0:rb+=x[2];rc+=y[2]
        sample.append({'source_address':hex(address),'bytes_sha256':hashlib.sha256(body).hexdigest(),'bytes':len(body)})
    retail.update({'snippets':len(snippets),'cases':len(snippets)*4,'baseline_arm64_instructions':rb,'candidate_arm64_instructions':rc,'snippet_hashes':sample})
    report={'passed':True,'total_cases':old.cases,'guest_state_memory_retirement_equal':True,
            'baseline_elf_sha256':hashlib.sha256(Path(a.baseline).read_bytes()).hexdigest(),
            'candidate_elf_sha256':hashlib.sha256(Path(a.candidate).read_bytes()).hexdigest(),
            'state_stream_sha256':new.digest.hexdigest(),'instruction_matrix':rows,'retail':retail,
            'switch_performance_measured':False,
            'limitations':'Real executable instruction snippets in seeded states; no gameplay frequency weighting, GPU, Horizon scheduling or cycle model. Counts are ARM64 instructions, never FPS.'}
    Path(a.report).write_text(json.dumps(report,indent=2)+'\n');print('PASS',old.cases,'cases; retail ARM64',rb,rc,flush=True)


if __name__=='__main__':main()
