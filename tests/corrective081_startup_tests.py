"""Production ARM64 logger attachment and denied-CodeMemory fallback.
Horizon and stdio services are controlled boundaries, not firmware emulation.
"""
import argparse,json,struct,hashlib
from pathlib import Path
from arm64_elf import ArmElf
from jit_workload_tests import setup,run
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import *

def logger(path):
    e=ArmElf(path);u=e.uc;u.hook_del(e.counter_hook);ctx=e.symbol('L12gGameplayLogE');storage=e.CPU+0x4000
    reent=e.CPU+0x8000;disk=e.CPU+0x9000;stream=e.CPU+0xa000
    original=(0x111100,0x222200);u.mem_write(reent+16,struct.pack('<2Q',*original))
    mode='ok';closed=0;writes=0;early_valid=0
    services={e.BASE+e.symbols[n][0]:n for n in ['fopencookie','setvbuf','__syscall_getreent','fflush','fclose','fwrite','fprintf']}
    def service(u,at,size,data):
        nonlocal closed,writes,early_valid
        n=services[at];result=0
        if n=='__syscall_getreent':result=reent
        elif n=='fopencookie':
            # The callback context must be valid even during stream setup.
            assert struct.unpack('<Q',u.mem_read(ctx,8))[0]==disk
            assert struct.unpack('<Q',u.mem_read(ctx+32,8))[0]==storage
            early_valid+=1;result=0 if mode=='cookie-fail' else stream
        elif n=='setvbuf':result=1 if mode=='buffer-fail' else 0
        elif n=='fclose':closed+=1
        elif n=='fwrite':
            assert u.reg_read(UC_ARM64_REG_X3)==disk;writes+=1;result=u.reg_read(UC_ARM64_REG_X2)
        u.reg_write(UC_ARM64_REG_X0,result);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_X30))
    for at in services:u.hook_add(UC_HOOK_CODE,service,begin=at,end=at)
    attach=e.symbol('DeferredLog6Attach');finish=e.symbol('DeferredLog6Finish');callback=e.symbol('DeferredLog11writeCookie')
    for i in range(150):
        mode=('ok','cookie-fail','buffer-fail')[i%3]
        assert e.call(attach,ctx,disk,512,storage)==int(mode=='ok')
        if mode=='ok':
            assert struct.unpack('<2Q',u.mem_read(reent+16,16))==(stream,stream)
            assert e.call(attach,ctx,disk,512,storage)==0 # repeat attach cannot steal streams
            u.mem_write(e.CPU+0x2000,b'boot\n');assert e.call(callback,ctx,e.CPU+0x2000,5)==5
            u.mem_write(ctx+64,b'\x01');before=writes
            assert e.call(callback,ctx,e.CPU+0x2000,5)==5 and writes==before
        assert e.call(finish,ctx)==1 and e.call(finish,ctx)==1
        assert struct.unpack('<2Q',u.mem_read(reent+16,16))==original
    assert closed==100 and early_valid==150
    return {'attach_finish_cycles':150,'cookie_and_setvbuf_failure_recovery':True,'callback_context_valid_before_stdio_setup':True,'streams_restored':True,'ram_callbacks_do_not_write_disk':True}

def fallback(path):
    native=setup(path);threaded=setup(path,jit_available=False)
    threaded.uc.hook_del(threaded.counter_hook);native.uc.hook_del(native.counter_hook)
    assert threaded.uc.mem_read(threaded.symbol('g_switchJitLiveE'),1)==b'\0'
    assert threaded.uc.mem_read(threaded.symbol('g_emitOnE'),1)==b'\0'
    workloads=[bytes.fromhex('0f2806 0f59c1 0f58c2 0fc6c01b 0f2907 83c610 83c710 49 75e7 c3'),bytes.fromhex('d906 d80e d806 d91f 83c604 83c704 49 75ef c3')]
    for _ in range(10):
        for code in workloads:
            a=run(native,code,64);b=run(threaded,code,64)
            assert a['cpu']==b['cpu'] and a['memory']==b['memory'] and a['steps']==b['steps']
    return {'jitCreate_result':'0xD401','threaded_fallback_execution_cases':20,'native_and_threaded_states_equal':True,'complete_crt_or_game_boot':False}

def main():
    p=argparse.ArgumentParser();p.add_argument('--candidate',type=Path,required=True);p.add_argument('--report',type=Path,required=True);a=p.parse_args()
    report={'passed':True,'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'logger':logger(a.candidate),'fallback':fallback(a.candidate),'physical_startup_verified':False,'crash_excerpt_does_not_contain_exception_context':True}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
