"""Exercise real ARM64 swap activation and logger callbacks, not FPS.

Graphics/audio/stdio OS boundaries are stubbed. Count synchronous file calls;
no SD latency or hardware timing is invented.
"""
import argparse
import hashlib
import json
import struct
from pathlib import Path
from arm64_elf import ArmElf
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *


def retained_activation(path):
    b=Path(path).read_bytes();u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(0,32<<20);u.mem_write(0,b)
    ctx=0x755e50;swaps=0x73c410;printed=[]
    # Reviewed disassembly in the exact retained r20 NRO. Stop before clock/GLES.
    def output(u,addr,size,data):printed.append(True);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_X30))
    u.hook_add(UC_HOOK_CODE,output,begin=0x520b00,end=0x520b00)
    for count,capacity,expected in [(0,512,1),(1,512,0),(0,0,0)]:
        u.mem_write(swaps,struct.pack('<I',count));u.mem_write(ctx,b'\0'*88)
        u.mem_write(ctx+8,struct.pack('<Q',0x1000));u.mem_write(ctx+40,struct.pack('<Q',capacity))
        u.emu_start(0x17e80,0x17e9c,count=1000)
        assert u.mem_read(ctx+64,1)[0]==expected
    assert len(printed)==1
    return {'original_nro_activation_executed':True,'sha256':hashlib.sha256(b).hexdigest(),'activation_entry_rva':'0x17e80','defer_store_rva':'0x195ec'}


def exercise(path,expect_defer):
    e=ArmElf(path);u=e.uc;u.hook_del(e.counter_hook);ctx=e.symbol('L12gGameplayLogE')
    counters={'writes':0,'flushes':0,'bytes':0};disk_data=[]
    services={}
    for name in ['printf','iprintf','puts','fwrite','fflush','fclose','fprintf','_ZdaPv','_ZdlPvm','__syscall_getreent','eglSwapBuffers']:
        if name in e.symbols:services[e.BASE+e.symbols[name][0]]=name
    services[e.symbol('_ZN2tj3snd9AudioPumpEv')]='audio'
    def service(u,addr,size,data):
        name=services[addr];result=0
        if name=='eglSwapBuffers':u.emu_stop();return
        if name=='__syscall_getreent':result=e.CPU+0x7000
        if name=='fwrite':
            n=u.reg_read(UC_ARM64_REG_X1)*u.reg_read(UC_ARM64_REG_X2)
            counters['writes']+=1;counters['bytes']+=n
            disk_data.append(bytes(u.mem_read(u.reg_read(UC_ARM64_REG_X0),n)));result=u.reg_read(UC_ARM64_REG_X2)
        if name=='fflush':counters['flushes']+=1
        u.reg_write(UC_ARM64_REG_X0,result);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_X30))
    for address in services:u.hook_add(UC_HOOK_CODE,service,begin=address,end=address)
    storage=e.CPU+0x4000;capacity=512
    # Exact DeferredLog ABI: pointers at 0..32, capacity/begin/used 40/48/56,
    # deferred byte 64, received/dropped uint64 at 72/80.
    obj=struct.pack('<8QB7x2Q',e.CPU+0x800,e.CPU+0x900,0,0,storage,capacity,0,0,0,0,0)
    u.mem_write(ctx,obj);cpu=bytearray(276);struct.pack_into('<I',cpu,16,0x80000);struct.pack_into('<I',cpu,32,4)
    u.mem_write(e.CPU,bytes(cpu));u.mem_write(e.RAM+0x70000,struct.pack('<I',0x18000))
    u.reg_write(UC_ARM64_REG_SP,e.STACK+0x3ff00);u.reg_write(UC_ARM64_REG_X0,e.CPU);u.reg_write(UC_ARM64_REG_X30,e.STOP)
    u.reg_write(UC_ARM64_REG_CPACR_EL1,3<<20)
    u.emu_start(e.symbol('L14platformEscapeERN2tj6engine8CpuStateE'),e.STOP,count=100000)
    assert u.reg_read(UC_ARM64_REG_PC)==e.symbol('eglSwapBuffers'),'did not reach presentation boundary'
    active=u.mem_read(ctx+64,1)[0];assert active==expect_defer,(path,active,expect_defer)
    callback=e.symbol('DeferredLog11writeCookieEPvPKcm');expected=b''
    for i in range(4096):
        data=('hitch field %04d: %.2f\n'%(i,i/10)).encode();expected+=data
        u.mem_write(e.CPU+0x2000,data);assert e.call(callback,ctx,e.CPU+0x2000,len(data))==len(data)
    if expect_defer:
        assert counters=={'writes':0,'flushes':0,'bytes':0},counters
        begin,used=struct.unpack('<QQ',u.mem_read(ctx+48,16));raw=bytes(u.mem_read(storage,capacity))
        retained=(raw[begin:]+raw[:begin])[:used];assert retained==expected[-capacity:]
        received,dropped=struct.unpack('<QQ',u.mem_read(ctx+72,16));assert received==len(expected) and dropped==len(expected)-capacity
        gameplay=dict(counters)
        finish=[e.BASE+v[0] for n,v in e.symbols.items() if 'DeferredLog6FinishEv' in n]
        if finish:
            assert e.call(finish[0],ctx)==1
        else:
            # GCC inlines Finish into main in v0.81. Execute that reviewed
            # production shutdown block, including stream restoration. Bind
            # offsets to the exact ELF; never guess offsets for another build.
            assert hashlib.sha256(Path(path).read_bytes()).hexdigest()=='15076cf82b98a9cf404ab43b9971de13cf99e9534decc009309e345a2304f88c'
            assert bytes(u.mem_read(e.BASE+0x3ae8,4))==bytes.fromhex('600640f9')
            u.reg_write(UC_ARM64_REG_X19,ctx);u.reg_write(UC_ARM64_REG_X26,ctx-0x510)
            u.reg_write(UC_ARM64_REG_SP,e.STACK+0x3fc00)
            u.emu_start(e.BASE+0x3ae8,e.BASE+0x3c00,count=100000)
            assert u.reg_read(UC_ARM64_REG_PC)==e.BASE+0x3c00
        # Finish drops an initial partial line after overflow and writes the tail.
        wanted=retained.split(b'\n',1)[1];assert b''.join(disk_data)==wanted
        assert u.mem_read(ctx+8,8)==b'\0'*8
    else:
        assert counters['writes']==4096 and counters['flushes']==4096
        assert b''.join(disk_data)==expected;gameplay=dict(counters)
    return {'first_swap_ram_logging_active':bool(active),'logger_chunks_tested':4096,
            'gameplay_file_calls':gameplay,'finish_flush_checked':bool(expect_defer),
            'elf_sha256':hashlib.sha256(Path(path).read_bytes()).hexdigest()}


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--working-nro',required=True);p.add_argument('--failed-elf',required=True);p.add_argument('--corrected-elf',required=True);p.add_argument('--report',required=True)
    p.add_argument('--baseline-elf')
    p.add_argument('--baseline-label',default='r25_baseline')
    a=p.parse_args();original=retained_activation(a.working_nro);failed=exercise(a.failed_elf,0);corrected=exercise(a.corrected_elf,1)
    report={'passed':True,'retained_working':original,'failed_r22':failed,'restored_candidate':corrected,
            'execution':'Actual retained NRO activation, compiled platformEscape and DeferredLog ARM64 in Unicorn; graphics/audio/stdio boundaries stubbed',
            'physical_sd_latency_measured':False,'switch_performance_verified':False}
    if a.baseline_elf:report[a.baseline_label]=exercise(a.baseline_elf,1)
    Path(a.report).write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2))


if __name__=='__main__':main()
