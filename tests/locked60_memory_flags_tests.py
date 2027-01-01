"""Check pinned flags and integer range predicates against actual r27 ARM64.

Real load/store helpers execute. Test-only return probes legally clobber caller
scratch x7 and x30 AFTER RET, including repeated canonical SMC-guard callbacks.
This is ABI/fault/alias correctness, not a captured match or Switch timing.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from polish_cpu_tests import Runner
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import UC_ARM64_REG_X7,UC_ARM64_REG_X30


class Probe:
    def __init__(self,path):
        self.r=Runner(path);e=self.r.e;u=self.r.u
        self.events=[];self.clobbers=0;self.returns=set();self.return_hooks=[]
        def returned(u,pc,size,data):
            self.clobbers+=1;u.reg_write(UC_ARM64_REG_X7,0xffffffff);u.reg_write(UC_ARM64_REG_X30,0xdeadbeef)
        def entry(u,pc,size,data):
            name=helpers[pc];self.events.append((name,struct.unpack('<I',u.mem_read(e.CPU+36,4))[0]))
            ret=u.reg_read(UC_ARM64_REG_X30)
            if ret not in self.returns:
                self.returns.add(ret);self.return_hooks.append(u.hook_add(UC_HOOK_CODE,returned,begin=ret,end=ret))
        helpers={e.BASE+v[0]:name for name,v in e.symbols.items()
                 if any(part in name for part in ['JitLoad32T','JitStoreSlow','JitAlu16','JitLogic16','JitShift32'])}
        assert helpers
        for address in helpers:u.hook_add(UC_HOOK_CODE,entry,begin=address,end=address)
    def code(self,body):
        for hook in self.return_hooks:self.r.u.hook_del(hook)
        self.returns.clear();self.return_hooks.clear();self.r.code(body,jump_stop=True)
    def execute(self,ea,budget,seed,forced=False):
        self.events=[];r=self.r;e=r.e;u=r.u
        # A conservative guard superset forces actual store helpers without
        # changing guest bytes or generation counters. Restore each prior byte.
        guard=e.symbol('g_jitGuardE');changed=[]
        if forced:
            for index in {(ea&0x0fffffff)>>6,((ea+64)&0x0fffffff)>>6}:
                if index<4194304:
                    at=guard+index;old=bytes(u.mem_read(at,1));changed.append((at,old));u.mem_write(at,b'\1')
        try:
            state,count=r.execute(ea=ea,budget=budget,seed=seed,eflags=(seed*0x9e3779b9)&0xffffffff,count=True)
            ram=bytes(u.mem_read(e.RAM,0x200000))
            return state,ram,list(self.events),count
        finally:
            for at,old in changed:u.mem_write(at,old)


def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ['baseline','candidate','report']:p.add_argument('--'+name,type=Path,required=True)
    a=p.parse_args();old,new=Probe(a.baseline),Probe(a.candidate)
    bodies=[
        '8b06 034604 894608 8b560c 034610 895614',
        '8b06 83460401 03460c 894610',
        '8b06 134604 894608 1b460c 234610 894614',
        '8b06 b903000000 034604 83c002 894608 0b460c 894610',
        '8b06 0346fc 894604 034608 89460c',
        '8b06 8bf0 034604 894608 03460c', # address-register write ends reuse
        '8b06 8b068b00 034604',          # repeated destination/dependency boundary
        '8b06 034604 894608 0f94c1 03460c 894610',
    ]
    addresses=[0x30000,0x30001,0x3003f,0x10000,0x10004,0x20fff0,0x20fff8,0x20fffc,
               0xffff,0xffffffff,0x80030000,0xa0030000]
    checks=0;digest=hashlib.sha256();bench=[]
    for index,text in enumerate(bodies):
        body=bytes.fromhex(text)
        for r in [old,new]:r.code(body)
        for ea in addresses:
            for budget in [1,3,7,128]:
                for forced in [False,True]:
                    seed=checks+1;x=old.execute(ea,budget,seed,forced);y=new.execute(ea,budget,seed,forced)
                    assert x[:3]==y[:3],(index,hex(ea),budget,forced,'state/RAM/helper-visible flags mismatch')
                    checks+=1;digest.update(y[0]);digest.update(y[1]);
                    if ea==0x30000 and budget==128 and not forced:
                        bench.append({'body':index,'baseline_arm64_instructions':x[3],'candidate_arm64_instructions':y[3]})
    assert old.clobbers and new.clobbers
    linked=[]
    for index in [0,1,2]:
        body=bytes.fromhex(bodies[index])
        for loops in [64,1024]:
            stream=b'\xb9'+struct.pack('<I',loops)+body+b'\x49\x75'+struct.pack('<b',-(len(body)+3))
            for probe in [old,new]:
                probe.code(stream);probe.execute(0x30000,1000000,31)
            x=old.execute(0x30000,1000000,31);y=new.execute(0x30000,1000000,31)
            assert x[:3]==y[:3],('linked workload',index,loops)
            linked.append({'body':index,'loops':loops,'guest_steps':struct.unpack_from('<Q',x[0],292)[0],
                           'baseline_arm64_instructions':x[3],'candidate_arm64_instructions':y[3]})
    result={'passed':True,'cases':checks,'full_guest_ram_and_checked_cpu_fault_retirement_fp_state_equal':True,
            'real_helper_entry_eflags_equal':True,'legal_helper_return_x7_x30_clobbers':{'baseline':old.clobbers,'candidate':new.clobbers},
            'workloads':bench,'linked_warm_workloads':linked,'state_sha256':digest.hexdigest(),
            'baseline_elf_sha256':hashlib.sha256(a.baseline.read_bytes()).hexdigest(),
            'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),
            'test_sha256':hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
            'switch_performance_measured':False,'scope':__doc__}
    a.report.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8');print(json.dumps(result),flush=True)


if __name__=='__main__':main()
