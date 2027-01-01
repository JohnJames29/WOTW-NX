"""Production ARM64 kernel allocator/VM boundary and owned x86 RtlHeap replay.
Horizon, stdio and host C allocation are test boundaries, not Switch emulation.
"""
import argparse,struct,json,hashlib
from pathlib import Path
from jit_workload_tests import setup
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import *
class Rig:
    sp=0x0FEF0000;vars=0x03000000;stop=0xF00D4000
    def __init__(self,path,image,native=True):
        self.e=e=setup(path,jit_available=native);self.u=u=e.uc;u.hook_del(e.counter_hook)
        u.mem_map(e.RAM+0x200000,0xFFF0000-0x200000)
        e.call(e.symbol('EngineSetGuestWindow'),0x10000,e.RAM,0xFFF0000)
        self.write(0x10000,image[0x10000:])
        e.call(e.symbol('EngineSetExecRange'),0x10000,0x10000000)
        e.call(e.symbol('EngineSetFsBase'),0xFE00000);e.call(e.symbol('EngineSetRing0'),1)
        e.call(e.symbol('EngineSetHostEscape'),e.symbol('kernelEscape'))
        # ArmElf intentionally omits main.cpp's all-subsystem C++ constructor.
        # Reproduce only VirtualMemory's reference/base constructor binding;
        # the real production initializer below resets its actual page records.
        vm=e.symbol('gVirtualMemoryE');entry=next(v for n,v in e.symbols.items() if n.endswith('gVirtualMemoryE'))
        assert entry[1]==10264
        u.mem_write(vm+10240,struct.pack('<QI',e.symbol('L5gHeapE'),0xC000000))
        assert e.call(e.symbol('initializeGuestAllocators'))
        assert e.call(e.symbol('initKernelVars'),0xEE000)
        assert e.call(e.symbol('initFakeKpcr'))
    def write(self,at,b):self.u.mem_write(self.e.RAM+at-0x10000,b)
    def p(self,at,*values):self.write(at,struct.pack('<'+'I'*len(values),*values))
    def g(self,at):return struct.unpack('<I',self.u.mem_read(self.e.RAM+at-0x10000,4))[0]
    def state(self,pc,args):
        state=bytearray(276);struct.pack_into('<8I',state,0,0,0,0,0,self.sp,0,0,0)
        struct.pack_into('<II',state,32,pc,2);struct.pack_into('<H',state,40,0x27F);struct.pack_into('<H',state,48,0xFFFF)
        self.p(self.sp,self.stop,*args);self.u.mem_write(self.e.CPU,bytes(state))
    def kernel(self,ordinal,*args):
        self.state(0x80000000|ordinal,args)
        ok=self.e.call(self.e.symbol('kernelEscape'),self.e.CPU)
        return ok,struct.unpack('<I',self.u.mem_read(self.e.CPU,4))[0]
    def original(self,va,*args,budget=3000000):
        self.state(va,args);self.u.reg_write(UC_ARM64_REG_X8,self.e.CPU+0x2000)
        self.e.call(self.e.symbol('_ZN2tj6engine3RunERNS0_8CpuStateEjm'),self.e.CPU,self.stop,budget)
        result=struct.unpack('<III4xQ',self.u.mem_read(self.e.CPU+0x2000,24))
        assert result[0]==0,(hex(va),result,hex(struct.unpack('<I',self.u.mem_read(self.e.CPU+32,4))[0]))
        return struct.unpack('<I',self.u.mem_read(self.e.CPU,4))[0]
    def vmalloc(self,base,size,flags):
        self.p(self.vars,base,size);ok,status=self.kernel(184,self.vars,0,self.vars+4,flags,4)
        assert ok;return status,self.g(self.vars),self.g(self.vars+4)
    def vmfree(self,base,size,flags):
        self.p(self.vars,base,size);ok,status=self.kernel(199,self.vars,self.vars+4,flags)
        assert ok;return status,self.g(self.vars),self.g(self.vars+4)
    def heap_pages(self):
        # Checked production std::array layout; actual counters, not a shadow
        # allocator or inferred count of calls.
        entry=next(v for n,v in self.e.symbols.items() if n.endswith('L5gHeapE'))
        assert entry[1]==524416
        at=self.e.BASE+entry[0]
        return struct.unpack('<Q',self.u.mem_read(at+524320,8))[0]
def save_transactions(r):
    e,u=r.e,r.u;entry=next(v for n,v in e.symbols.items() if n.endswith('L6gFilesE'))
    assert entry[1]//128==1728
    slot=e.BASE+entry[0]+1728;primary='saved/progress';pending='saved/pending'
    files={primary:b'COMMITTED'};commits=0;removed=0
    def cstr(at):return bytes(u.mem_read(at,2048)).split(b'\0',1)[0].decode()
    def string(at):
        p,n=struct.unpack('<QQ',u.mem_read(at,16));return bytes(u.mem_read(p,n)).decode()
    def service(u,at,size,name):
        nonlocal commits,removed
        x=u.reg_read(UC_ARM64_REG_X0);y=u.reg_read(UC_ARM64_REG_X1);value=0
        if name=='commit':
            a,b=string(x),string(y);assert a==primary and b==pending
            files[a]=files.pop(b);commits+=1;value=1
        elif name=='remove':assert cstr(x)==pending;files.pop(pending,None);removed+=1
        u.reg_write(UC_ARM64_REG_X0,value);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_X30))
    hooks=[]
    for name in ('fileno','fsync','fclose','remove'):
        address=e.BASE+e.symbols[name][0];hooks.append(u.hook_add(UC_HOOK_CODE,service,user_data=name,begin=address,end=address))
    address=e.symbol('CommitStagedFile');hooks.append(u.hook_add(UC_HOOK_CODE,service,user_data='commit',begin=address,end=address))
    def stage(data,failed=False):
        raw=bytearray(1728);raw[0]=1;struct.pack_into('<Q',raw,16,e.CPU+0x18000)
        raw[40:40+len(primary)]=primary.encode();raw[808:808+len(pending)]=pending.encode();raw[1708]=int(failed)
        u.mem_write(slot,bytes(raw));files[pending]=data
    for i in range(24):
        before=files[primary];stage(b'PARTIAL')
        e.call(e.symbol('closeGuestFilesAtExit'))
        assert files[primary]==before and pending not in files and u.mem_read(slot,1)==b'\0'
        stage(bytes([i])*64);assert r.kernel(187,0x50000001)==(1,0)
        assert files[primary]==bytes([i])*64
        stage(b'BROKEN',True);assert r.kernel(187,0x50000001)[1]==0xC0000001
        assert files[primary]==bytes([i])*64 and pending not in files
    assert commits==24 and removed==48
    for hook in hooks:u.hook_del(hook)
    return {'interrupted_transactions_abandoned':24,'explicit_NtClose_commits':24,'failed_writes_preserve_primary':24,'filesystem_boundary_controlled':True}
def range_guards(r):
    e=r.e;res=0x3100000;out=res+128
    def lock(data,level=0,lw=2,lh=2,size=0):
        r.p(res,0x40001,data,0,(lw<<20)|(lh<<24)|(7<<8),size)
        r.p(out,0xAABBCCDD,0xEEFF0011);r.state(0xF100000A,(res,level,out,0,0))
        ok=e.call(e.symbol('platformEscape'),e.CPU)
        return ok,struct.unpack('<I',r.u.mem_read(e.CPU,4))[0]
    assert lock(0xFFFFFFFF)==(1,0) and r.g(out)==16 and r.g(out+4)==0x6000000
    assert lock(0,31)==(1,0x80070057) and r.g(out)==0xAABBCCDD
    ok,large=r.kernel(165,16<<20);assert ok and large
    assert lock(large,lw=11,lh=11)==(1,0) and r.g(out+4)==large
    assert r.kernel(171,large)[0]
    assert lock(0xFFFFFFC)[0]==0 and e.call(e.symbol('GuestMemoryFaultPending'))
    e.call(e.symbol('GuestMemoryClearFault'))
    # Full guest range checked before hashing more than the 4 KiB fault sink.
    r.p(out,0x11223344);assert not r.kernel(340,0,9000,0,0,0,0,out)[0]
    assert e.call(e.symbol('GuestMemoryFaultPending')) and r.g(out)==0x11223344
    e.call(e.symbol('GuestMemoryClearFault'))
    # Invalid linear pitch is rejected before row copying or GL state changes.
    r.p(res,0x40001,0x6800000,0,7<<8,511|(3<<12))
    assert e.call(e.symbol('resolveResourceTexture'),res,0)==0
    assert not e.call(e.symbol('GuestMemoryFaultPending'))
    return {'lock_full_span_and_mip_bounds':True,'large_valid_lock_preserved':True,'invalid_hmac_bulk_stops_before_hash':True,'truncated_texture_pitch_rejected':True}
def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ('candidate','image','report'):p.add_argument('--'+n,type=Path,required=True)
    a=p.parse_args();rows=[]
    for native in (True,False):
        r=Rig(a.candidate,a.image.read_bytes(),native);e=r.e
        # The actual device setup must leave every contiguous game page free.
        assert e.call(e.symbol('setupDeviceGuest'))
        ok,all_pages=r.kernel(165,64<<20);assert ok and all_pages==0x8000000
        ok,failed=r.kernel(166,9613056,0,0xFFFFFFFF,4096,4);assert ok and failed==0
        assert not r.kernel(5)[0] # original allocation assertion stops before copy
        assert not e.call(e.symbol('GuestMemoryFaultPending'))
        assert r.kernel(171,all_pages)[0]
        assert e.call(e.symbol('initializeGuestAllocators'))
        cases=0
        for i in range(24):
            status,base,size=r.vmalloc(0,1<<20,0x2000);assert status==0 and size==1<<20
            assert r.vmalloc(base,16384,0x1000)[0]==0
            r.p(base,0xA5A55A5A);assert r.vmalloc(base,4096,0x1000)[0]==0 and r.g(base)==0xA5A55A5A
            assert r.vmfree(base+4096,4096,0x4000)[0]==0
            ok,other=r.kernel(15,1<<20,0);assert ok and other>=base+(1<<20)
            assert r.vmfree(base,0,0x8000)[0]==0 and r.kernel(17,other)[0];cases+=1
        # Replay the original CRT heap, including allocations large enough to
        # require virtual commit/growth, against these actual kernel services.
        scratch=0xFC10000;r.p(scratch,0x30)
        heap=r.original(0x77879,2,0,1<<20,4096,0,scratch);assert heap
        r.p(0x164CED4,heap);after=[];pairs=0
        for round in range(24):
            allocs=[]
            for size in (32,4096,131072,2097152,17,65536):
                va=r.original(0x77C9D,heap,8,size);assert va
                r.p(va,0x12345678);allocs.append(va)
            for va in reversed(allocs):assert r.original(0x78418,heap,0,va)&255;pairs+=1
            after.append(r.heap_pages())
        assert len(set(after))==1,after
        transactions=save_transactions(r);guards=range_guards(r)
        # A previously translated allocation reused for new code must not retain
        # a stale native block. Reuse goes through the real kernel free/allocate.
        for value in (1,2,3,4):
            ok,va=r.kernel(15,4096,0);assert ok and va
            r.write(va,b'\xB8'+struct.pack('<I',value)+b'\xC3')
            assert r.original(va)==value;assert r.kernel(17,va)[0]
        assert not e.call(e.symbol('GuestMemoryFaultPending'))
        rows.append({'mode':'M2' if native else 'M1','port_setup_preserves_all_64MiB_game_pages':True,
            'failure_returns_null_and_original_assertion_stops_cleanly':True,'virtual_lifecycle_cycles':cases,
            'original_heap_created':True,'original_heap_allocate_free_pairs':pairs,'heap_reserved_bytes_after_each_cycle':after,
            'save_transactions':transactions,'range_guards':guards,'allocation_reuse_executes_new_code':4,'guest_memory_faults':0})
    report={'passed':True,'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'runs':rows,
        'physical_switch_verified':False,'full_game_endurance_proven':False,'scope':__doc__}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
