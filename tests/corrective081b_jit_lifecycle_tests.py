"""Actual production JIT create/run/shutdown with a strict CodeMemory model.
The service model is not Horizon firmware or proof of the physical exception.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from jit_workload_tests import setup,run
from unicorn import UC_PROT_ALL,UC_PROT_READ,UC_PROT_WRITE
from unicorn.arm64_const import *

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--candidate',type=Path,required=True);p.add_argument('--report',type=Path,required=True);a=p.parse_args()
    live=False;create_calls=0;close_calls=0;fail_create=False;fail_close=False;alias=0x7200000000;handle=0
    def create(e,u):
        nonlocal live,create_calls,handle
        assert not live,'previous successful allocation was not closed'
        create_calls+=1
        if fail_create:return 0xd401
        live=True;handle+=1;u.mem_protect(alias,32<<20,UC_PROT_ALL)
        at=u.reg_read(UC_ARM64_REG_X0);size=u.reg_read(UC_ARM64_REG_X1);assert size==32<<20
        u.mem_write(at,struct.pack('<I4xQ3QB7xQ',1,size,0x7401000000,alias,alias,0,handle));return 0
    def close(e,u):
        nonlocal live,close_calls
        assert live,'double-close or closing a failed allocation';close_calls+=1
        at=u.reg_read(UC_ARM64_REG_X0);assert struct.unpack('<Q',u.mem_read(at+48,8))[0]==handle
        if fail_close:return 0xd401
        live=False;u.mem_protect(alias,32<<20,UC_PROT_READ|UC_PROT_WRITE);return 0
    e=setup(a.candidate,jit_available=False,jit_factory=create,jit_closer=close)
    e.uc.hook_del(e.counter_hook)
    code=bytes.fromhex('b801000000 01c8 49 75fb c3');states=[];m1=0;m2=0
    for cycle in range(24):
        # setup already armed the first successful allocation.
        if cycle:
            fail_create=cycle%4==3;e.call(e.symbol('EngineSetJit'),1)
        row=run(e,code,64)
        states.append(hashlib.sha256(row['cpu']+row['memory']).hexdigest())
        if fail_create:m1+=1;assert not live
        else:m2+=1;assert live
        assert e.call(e.symbol('EngineShutdownJit'))==1
        assert not live
        prior=close_calls;assert e.call(e.symbol('EngineShutdownJit'))==1 and close_calls==prior
        assert bytes(e.uc.mem_read(e.symbol('g_emitOnE'),1))==b'\0'
        assert struct.unpack('<Q',e.uc.mem_read(e.symbol('g_codeE'),8))[0]==0
    assert len(set(states))==1,(m1,m2)
    fail_create=False;e.call(e.symbol('EngineSetJit'),1);fail_close=True
    assert e.call(e.symbol('EngineShutdownJit'))==0
    prior=create_calls;assert e.call(e.symbol('EngineShutdownJit'))==0
    e.call(e.symbol('EngineSetJit'),1);assert create_calls==prior
    assert bytes(e.uc.mem_read(e.symbol('g_emitOnE'),1))==b'\0'
    report={'passed':True,'candidate_elf_sha256':hashlib.sha256(a.candidate.read_bytes()).hexdigest(),'repeated_create_run_close_cycles':24,'m2_success_cycles':m2,'deliberate_d401_m1_cycles':m1,'states_equal':True,'success_allocations_closed_once':True,'no_stale_executable_entry_after_shutdown':True,'close_failure_prevents_native_reuse':True,'physical_exception_cause_proven':False,'physical_switch_verified':False,'scope':__doc__}
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
