"""Execute the shipped JIT's own ARM64 differential battery under Unicorn."""
import argparse
import json
import struct
import time
from arm64_elf import ArmElf
from unicorn import UC_HOOK_CODE,UC_HOOK_MEM_INVALID
from unicorn.arm64_const import *


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--elf',required=True)
    p.add_argument('--report',required=True)
    args=p.parse_args()
    elf=ArmElf(args.elf);uc=elf.uc
    jit=0x7200000000
    uc.mem_map(jit,32<<20)
    def put(s,value,n):
        uc.mem_write(elf.symbol(s),int(value).to_bytes(n,'little'))
    for s in ['g_codeE','g_codeRwE']:put(s,jit,8)
    put('g_emitOnE',1,1);put('g_switchJitLiveE',1,1);put('g_fastMemOnE',1,1)
    messages=[]
    returns={elf.BASE+elf.symbols[s][0]:s for s in
             ['jitTransitionToWritable','jitTransitionToExecutable','printf','iprintf','fflush','puts',
              '__cxa_guard_acquire','__cxa_guard_release','armDCacheFlush','armICacheInvalidate','__syscall_getreent']
             if s in elf.symbols}
    def hook(uc,address,size,data):
        name=returns.get(address)
        if name is None:return
        result=0
        if name=='__syscall_getreent':
            result=elf.CPU+0x1000
        if name=='__cxa_guard_acquire':
            result=int(not uc.mem_read(uc.reg_read(UC_ARM64_REG_X0),1)[0])
        if name=='__cxa_guard_release':
            uc.mem_write(uc.reg_read(UC_ARM64_REG_X0),b'\x01')
        if name in ('printf','iprintf','puts'):
            ptr=uc.reg_read(UC_ARM64_REG_X0)
            raw=bytes(uc.mem_read(ptr,1024)).split(b'\0',1)[0].decode(errors='replace')
            values=[uc.reg_read(UC_ARM64_REG_X0+i) for i in range(1,8)]
            messages.append({'format':raw,'arguments':values})
            print(raw.strip(),values[:3],flush=True)
        uc.reg_write(UC_ARM64_REG_X0,result);uc.reg_write(UC_ARM64_REG_PC,uc.reg_read(UC_ARM64_REG_X30))
    # Disable per-instruction counting for the large battery; only intercept APIs.
    # The loader stores the accounting handle for callers that need low-overhead execution.
    uc.hook_del(elf.counter_hook)
    for address in returns:uc.hook_add(UC_HOOK_CODE,hook,begin=address,end=address)
    uc.reg_write(UC_ARM64_REG_SP,elf.STACK+0x3ff00)
    uc.reg_write(UC_ARM64_REG_X30,elf.STOP)
    uc.reg_write(UC_ARM64_REG_CPACR_EL1,3<<20)
    start=time.perf_counter()
    def invalid(uc,access,address,size,value,data):
        pc=uc.reg_read(UC_ARM64_REG_PC)
        closest=max(((v[0],n) for n,v in elf.symbols.items() if 0<v[0]<=pc-elf.BASE),default=(0,'generated code'))
        lr=uc.reg_read(UC_ARM64_REG_X30)
        caller=max(((v[0],n) for n,v in elf.symbols.items() if 0<v[0]<=lr-elf.BASE),default=(0,'generated code'))
        print('Unmapped access',hex(address),'PC',hex(pc),'nearest',closest,'LR',hex(lr),caller,flush=True)
        return False
    uc.hook_add(UC_HOOK_MEM_INVALID,invalid)
    address=elf.symbol('L11JitSelfTestEv')
    slices=0
    while address!=elf.STOP:
        uc.emu_start(address,elf.STOP,count=2000000)
        address=uc.reg_read(UC_ARM64_REG_PC);slices+=1
        if slices%20==0:print('ARM64 self-test still running; slices',slices,flush=True)
        assert slices<2000,'self-test did not terminate'
    result=uc.reg_read(UC_ARM64_REG_X0)
    last=next(x for x in reversed(messages) if 'SELFTEST:' in x['format'])
    report={'passed':result==1,'cases':last['arguments'][0],'mismatches':last['arguments'][1],
            'execution':'Actual ARM64 ELF and emitted ARM64 code in Unicorn; JIT memory/cache maintenance, single-thread C++ initialization and console I/O stubbed. No Horizon, GPU or game emulation.',
            'host_seconds':time.perf_counter()-start,'switch_performance_measured':False}
    assert report['passed'] and report['mismatches']==0,report
    from pathlib import Path
    Path(args.report).write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report),flush=True)


if __name__=='__main__':
    main()
