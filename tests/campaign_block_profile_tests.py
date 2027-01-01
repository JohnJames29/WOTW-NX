"""Exercise the optional in-chain sampler in the actual compiled ARM64 engine.

Profiler timestamps use a deterministic instruction-counter clock here. The
result measures metadata correctness and instrumentation instruction overhead,
not Switch clocks, cycles, CPU time, frame time or achieved FPS.
"""
import argparse
import hashlib
import json
import struct
import random
from pathlib import Path
import capstone
from polish_cpu_tests import Runner
from jit_workload_tests import run
from unicorn import UC_HOOK_CODE
from unicorn.arm64_const import (UC_ARM64_REG_PC, UC_ARM64_REG_X0, UC_ARM64_REG_Q0,
    UC_ARM64_REG_FPCR, UC_ARM64_REG_FPSR, UC_ARM64_REG_SP, UC_ARM64_REG_X29)


def totals(runner):
    address=runner.e.symbol('g_blockSamplesE')
    values=struct.unpack('<7Q',runner.u.mem_read(address,56))
    return dict(zip(['starts','completed','cancelled','drops','clockReads','invalidLedger','crossedWindows'],values))


def enable(runner):
    e,u=runner.e,runner.u
    md=capstone.Cs(capstone.CS_ARCH_ARM64,capstone.CS_MODE_ARM)
    proof=[]
    for name,(value,size) in e.symbols.items():
        if not any(key in name for key in ['JitProfileBoundary','CalibrateBlockProfileClock','JitProfileCancelChain']):
            continue
        instructions=list(md.disasm(bytes(u.mem_read(e.BASE+value,size)),e.BASE+value))
        assert not any(ins.mnemonic in ['bl','blr'] for ins in instructions), (name,'helper is not leaf')
        for ins in instructions:
            # The helper must not use any floating point / vector register.
            assert not any(part.strip().startswith(tuple('vqsdb')) and part.strip()[1:2].isdigit() for part in ins.op_str.split(',')), (name,ins.mnemonic,ins.op_str)
            if ins.mnemonic=='mrs' and 'cntpct_el0' in ins.op_str:
                register=int(ins.op_str.split(',')[0].strip()[1:])
                def tick(uc,address,size,unused,register=register):
                    uc.reg_write(UC_ARM64_REG_X0+register,e.count)
                    uc.reg_write(UC_ARM64_REG_PC,address+4)
                u.hook_add(UC_HOOK_CODE,tick,begin=ins.address,end=ins.address)
        proof.append({'symbol':name,'arm64_instructions':len(instructions),'calls':0,'simd_or_fp_instructions':0,
                      'code_sha256':hashlib.sha256(bytes(u.mem_read(e.BASE+value,size))).hexdigest()})
    assert len(proof)==3
    e.call(e.symbol('EngineProfileSet'),1)
    return proof


def force_next(runner):
    # Totals are seven uint64_t fields, followed by the emitted int32 countdown;
    # this exact offset is also verified by the production gate disassembly.
    runner.u.mem_write(runner.e.symbol('g_blockSamplesE')+56,struct.pack('<i',1))


def code_bytes(runner):
    e=runner.e
    used=struct.unpack('<Q',e.uc.mem_read(e.symbol('g_codeUsedE'),8))[0]
    return bytes(e.uc.mem_read(0x7200000000,used))


def check_helper_abi(runner):
    e,u=runner.e,runner.u;randomizer=random.Random(0x4e454f4e)
    helpers=[(e.symbol('JitProfileBoundary'),(0x11000,7)),(e.symbol('JitProfileCancelChain'),())]
    gprs=[UC_ARM64_REG_X0+i for i in range(19,29)]+[UC_ARM64_REG_X29]
    for helper,args in helpers:
        for case in range(32):
            pinned=[randomizer.getrandbits(64) for _ in range(11)]
            vectors=[randomizer.getrandbits(128) for _ in range(32)]
            for reg,value in zip(gprs,pinned):u.reg_write(reg,value)
            for i,value in enumerate(vectors):u.reg_write(UC_ARM64_REG_Q0+i,value)
            fpcr=[0,1<<22,1<<24,1<<25][case%4];fpsr=case&0x1f
            u.reg_write(UC_ARM64_REG_FPCR,fpcr);u.reg_write(UC_ARM64_REG_FPSR,fpsr)
            e.call(helper,*args)
            assert [u.reg_read(reg) for reg in gprs]==pinned
            assert [u.reg_read(UC_ARM64_REG_Q0+i) for i in range(32)]==vectors
            assert u.reg_read(UC_ARM64_REG_FPCR)==fpcr and u.reg_read(UC_ARM64_REG_FPSR)==fpsr
            assert u.reg_read(UC_ARM64_REG_SP)==e.STACK+0x3ff00
    e.call(e.symbol('EngineProfileSet'),1)
    return 64


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--candidate',type=Path,required=True)
    p.add_argument('--report',type=Path,required=True)
    args=p.parse_args()
    off=Runner(args.candidate);also_off=Runner(args.candidate);on=Runner(args.candidate)
    proof=enable(on)
    abi_cases=check_helper_abi(on)
    also_off.e.call(also_off.e.symbol('EngineProfileSet'),0)
    cases=0;digest=hashlib.sha256();bench=[];off_hashes=[]
    # Exact- and over-budget paths, short chain exits, first-load faults,
    # direct/indirect load guards and mixed x87/SSE/ALU resident state.
    bodies=[b'\x90'*31,bytes.fromhex('8b06'),bytes.fromhex('8b06 034604 894708'),
            bytes.fromhex('d906 d80e d806 d91f 0f28c1 0f59c2 0fc6c01b 0f29c7'),
            bytes.fromhex('0f28c1 0f58c2 d906 d80e d91f 0f59c3 0fc6c01b'),
            bytes.fromhex('31c0 40 83f804 75fa')]
    for body in bodies:
        for r in [off,also_off,on]:r.code(body)
        for budget in [1,2,4,16,32,128]:
            for ea in [0x30000,0xffffffff]:
                for fpcr in [0,1<<22,1<<24,1<<25]:
                    kw={'budget':budget,'ea':ea,'fpcr':fpcr,'seed':cases+1,'count':True}
                    force_next(on)
                    a=off.execute(**kw);b=also_off.execute(**kw);c=on.execute(**kw)
                    assert a[0]==b[0]==c[0],(cases,body.hex(),kw,'guest state/retirement/fault mismatch')
                    assert code_bytes(off)==code_bytes(also_off),'OFF generated code differs after explicit profile disable'
                    cases+=1;digest.update(c[0])
        off_hashes.append(hashlib.sha256(code_bytes(off)).hexdigest())
    # Use the normal jitter interval, not force_next, for long linked workloads.
    on.e.call(on.e.symbol('EngineProfileSet'),1)
    for r in [off,on]:r.u.hook_add(UC_HOOK_CODE,r.e._instruction)
    packed=bytes.fromhex('0f2806 0f59c1 0f58c2 0fc6c01b 0f2907 83c610 83c710 49 75e7 c3')
    scalar=bytes.fromhex('d906 d80e d806 d91f 83c604 83c704 49 75ef c3')
    for name,body in [('packed_linked',packed),('x87_linked',scalar)]:
        for loops in [64,1024,4096]:
            a=run(off.e,body,loops);b=run(on.e,body,loops)
            assert a['cpu']==b['cpu'] and a['memory']==b['memory'] and a['steps']==b['steps'],name
            cases+=1
            bench.append({'workload':name,'loops':loops,'guest_steps':a['steps'],
                          'profile_off_arm64_instructions':a['instructions'],
                          'profile_on_arm64_instructions':b['instructions']})
    stats=totals(on)
    assert stats['completed']>0 and stats['clockReads']==stats['starts']+stats['completed']
    assert stats['starts']==stats['completed']+stats['cancelled']
    assert stats['drops']==0 and stats['invalidLedger']==0
    report={'passed':True,'cases':cases,'candidate_elf_sha256':hashlib.sha256(args.candidate.read_bytes()).hexdigest(),
            'helper_machine_code':proof,'production_interval_totals':stats,'workloads':bench,
            'off_generated_code_equal':True,'off_generated_code_sha256':off_hashes,
            'helper_full_neon_pinned_gpr_fpcr_fpsr_abi_cases':abi_cases,
            'state_sha256':digest.hexdigest(),'timestamp_clock':'deterministic emulated instruction counter',
            'switch_performance_measured':False,'scope':__doc__}
    args.report.write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))


if __name__=='__main__':main()
