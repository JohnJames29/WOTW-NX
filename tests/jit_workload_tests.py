"""Run identical guest workloads through both compiled ARM64 execution engines.

Reports dynamic ARM64 instruction counts, never Switch FPS or cycle estimates.
JIT/cache OS APIs, single-thread static initialization and logging are stubbed.
"""
import argparse
import hashlib
import json
import struct
from pathlib import Path
from arm64_elf import ArmElf
from unicorn import UC_HOOK_CODE,UC_HOOK_MEM_INVALID
from unicorn.arm64_const import *


def setup(path,jit_available=True,jit_factory=None,jit_closer=None):
    e=ArmElf(path);u=e.uc;jit=0x7200000000;u.mem_map(jit,32<<20)
    u.hook_del(e.counter_hook)
    if jit_available:
        for s in ['g_codeE','g_codeRwE']:u.mem_write(e.symbol(s),struct.pack('<Q',jit))
        u.mem_write(e.symbol('g_switchJitLiveE'),b'\x01')
    env={'TJ_ENG_JIT':'1','TJ_SWITCH_CHAIN':'1','TJ_SWITCH_FASTMEM':'1','TJ_ENG_FAST':'1','TJ_ENG_R10':'1'}
    if not jit_available:env['TJ_ENG_JIT']='0'
    values={}
    heap=0x7400000000;u.mem_map(heap,64<<20);allocations={}
    for i,(key,v) in enumerate(env.items()):
        addr=e.CPU+0x4000+i*32;u.mem_write(addr,v.encode()+b'\0');values[key]=addr
    names=['getenv','jitTransitionToWritable','jitTransitionToExecutable','printf','iprintf','fflush','puts',
           '__cxa_guard_acquire','__cxa_guard_release','armDCacheFlush','armICacheInvalidate','__syscall_getreent',
           'malloc','calloc','realloc','free','rmutexLock','rmutexUnlock','_malloc_r','_calloc_r','_realloc_r','_free_r',
           'putchar','_putc_r','fputc','jitCreate','jitClose']
    services={e.BASE+e.symbols[n][0]:n for n in names if n in e.symbols}
    def hook(u,addr,size,data):
        nonlocal heap
        name=services[addr];result=0
        if name in ('malloc','calloc','realloc','_malloc_r','_calloc_r','_realloc_r'):
            shift=int(name.startswith('_'));op=name.strip('_').split('_')[0]
            x0=u.reg_read(UC_ARM64_REG_X0+shift);x1=u.reg_read(UC_ARM64_REG_X1+shift)
            n=x1 if op=='realloc' else x0*x1 if op=='calloc' else x0
            result=heap;heap+=(n+15)&~15;assert heap<0x7404000000
            if op=='realloc' and x0:u.mem_write(result,bytes(u.mem_read(x0,min(n,allocations[x0]))))
            allocations[result]=n
        if name=='getenv':
            key=bytes(u.mem_read(u.reg_read(UC_ARM64_REG_X0),128)).split(b'\0')[0].decode();result=values.get(key,0)
        elif name=='__syscall_getreent':result=e.CPU+0x1000
        elif name=='__cxa_guard_acquire':result=int(not u.mem_read(u.reg_read(UC_ARM64_REG_X0),1)[0])
        elif name=='__cxa_guard_release':u.mem_write(u.reg_read(UC_ARM64_REG_X0),b'\x01')
        elif name=='jitCreate':result=jit_factory(e,u) if jit_factory else 0xD401
        elif name=='jitClose':result=jit_closer(e,u) if jit_closer else 0
        u.reg_write(UC_ARM64_REG_X0,result);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_X30))
    for addr in services:u.hook_add(UC_HOOK_CODE,hook,begin=addr,end=addr)
    def invalid(u,access,addr,size,value,data):
        print('Unmapped',hex(addr),'PC',hex(u.reg_read(UC_ARM64_REG_PC)),'LR',hex(u.reg_read(UC_ARM64_REG_X30)),flush=True);return False
    u.hook_add(UC_HOOK_MEM_INVALID,invalid)
    e.call(e.symbol('EngineSetExecRange'),0x10000,0x20000)
    e.call(e.symbol('EngineSetJit'),1)
    e.counter_hook=u.hook_add(UC_HOOK_CODE,e._instruction)
    return e


def run(e,code,loops):
    u=e.uc;u.mem_write(e.RAM,code)
    e.call(e.symbol('EngineInvalidateCode'),0x10000,len(code))
    original=bytearray(276)
    regs=[0,loops,0,0,0x1f0000,0,0x30000,0x40000]
    struct.pack_into('<10I',original,0,*regs,0x10000,2)
    struct.pack_into('<H',original,40,0x027f);struct.pack_into('<H',original,48,0xffff)
    for i in range(8):struct.pack_into('<4f',original,148+i*16,1.25,0.5,2.0,-0.125)
    source=b''.join(struct.pack('<f',(i%128-64)*0.03125) for i in range(16384))
    def invoke():
        u.mem_write(e.CPU,bytes(original));u.mem_write(e.RAM+0x20000,source);u.mem_write(e.RAM+0x30000,b'\0'*65536)
        u.mem_write(e.RAM+(0x1f0000-0x10000),struct.pack('<I',0x18000))
        u.reg_write(UC_ARM64_REG_X8,e.CPU+0x2000)
        e.call(e.symbol('_ZN2tj6engine3RunERNS0_8CpuStateEjm'),e.CPU,0x18000,100000)
        result=bytes(u.mem_read(e.CPU+0x2000,24))
        kind,addr,detail=struct.unpack_from('<III',result);steps=struct.unpack_from('<Q',result,16)[0]
        assert kind==0,(kind,hex(addr),hex(detail),steps)
        return {'cpu':bytes(u.mem_read(e.CPU,276)),'memory':bytes(u.mem_read(e.RAM+0x30000,65536)),
                'steps':steps,'instructions':e.count}
    invoke() # cold compile and cache population excluded from count
    return invoke()


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--baseline',required=True);p.add_argument('--candidate',required=True);p.add_argument('--report',required=True)
    args=p.parse_args();old=setup(args.baseline);new=setup(args.candidate);results=[]
    # movaps xmm0,[esi]; mulps xmm0,xmm1; addps xmm0,xmm2;
    # shufps xmm0,xmm0,0x1b; movaps [edi],xmm0; add pointers; dec ecx; jnz loop; ret.
    packed=bytes.fromhex('0f2806 0f59c1 0f58c2 0fc6c01b 0f2907 83c610 83c710 49 75e7 c3')
    # Scalar x87 arithmetic with the same original exact rounding policy.
    scalar=bytes.fromhex('d906 d80e d806 d91f 83c604 83c704 49 75ef c3')
    for name,code in [('packed_vectors',packed),('x87_scalar',scalar)]:
        for players in [1,2,3,4]:
            a=run(old,code,players*64);b=run(new,code,players*64)
            assert a['cpu']==b['cpu'] and a['memory']==b['memory'] and a['steps']==b['steps'],(name,players)
            results.append({'workload':name,'player_pressure':players,'guest_steps':a['steps'],
                            'baseline_arm64_instructions':a['instructions'],'candidate_arm64_instructions':b['instructions'],
                            'state_sha256':hashlib.sha256(b['cpu']+b['memory']).hexdigest()})
            print(results[-1],flush=True)
    report={'passed':True,'workloads':results,'execution':'Actual baseline/candidate ARM64 ELF, x86 decode, emitted ARM64 and dispatch in Unicorn; synthetic math loops, no match or GPU simulation',
            'switch_performance_measured':False,'guest_states_and_retired_steps_equal':True}
    Path(args.report).write_text(json.dumps(report,indent=2)+'\n')


if __name__=='__main__':main()


