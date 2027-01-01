"""Compile potential retail .text block entries without running guest code.

This static resource census is deliberately unweighted. It is neither a trace of
reachable gameplay nor a measurement of dynamic cache churn or Switch FPS.
"""
import argparse, collections, hashlib, json, struct, time
from pathlib import Path
from capstone import Cs, CS_ARCH_X86, CS_MODE_32, CS_OP_IMM
from jit_workload_tests import setup


def corpus(path):
    b=Path(path).read_bytes();U=lambda at:struct.unpack_from('<I',b,at)[0]
    assert b[:4]==b'XBEH';base=U(0x104)
    for i in range(U(0x11c)):
        at=U(0x120)-base+i*56
        if b[U(at+20)-base:].split(b'\0',1)[0]==b'.text':
            _,va,size,off,n=struct.unpack_from('<5I',b,at);data=b[off:off+n];break
    else:raise ValueError('No .text section')
    m=Cs(CS_ARCH_X86,CS_MODE_32);m.detail=True;m.skipdata=True
    instructions=list(m.disasm(data,va));valid={ins.address for ins in instructions}
    entries={va};reasons=collections.Counter()
    for ins in instructions:
        control=ins.mnemonic=='call' or ins.mnemonic.startswith('j') or ins.mnemonic.startswith('loop')
        end=ins.mnemonic.startswith('ret') or ins.mnemonic=='int3'
        if control:
            for op in ins.operands:
                if op.type==CS_OP_IMM and op.imm in valid:entries.add(op.imm);reasons['direct_target']+=1
        if control or end:
            after=ins.address+ins.size
            if after in valid:entries.add(after);reasons['control_fallthrough_or_post_return']+=1
    return va,size,data,sorted(entries),{
        'xbe_sha256':hashlib.sha256(b).hexdigest(),'section':'.text','section_bytes':len(data),
        'linear_disassembly_instructions':len(instructions),'potential_entries':len(entries),
        'entry_sources_before_dedup':dict(reasons),
        'includes_unreachable_padding_or_inline_data':True,
        'indirect_targets_without_static_direct_references_may_be_absent':True}


def exercise(path,va,span,data,entries,label,profile=False):
    e=setup(path);u=e.uc;u.hook_del(e.counter_hook)
    if profile:e.call(e.symbol('EngineProfileSet'),1)
    u.mem_write(e.RAM+va-0x10000,data)
    e.call(e.symbol('EngineSetExecRange'),va,va+span)
    # After a different exec window, JitReset re-arms the existing arenas.
    e.call(e.symbol('EngineSetJit'),1)
    names=['g_nCompiledE','g_nEmittedE','g_nEmitFailE','g_codeBytesE','g_codeUsedE','g_codeCapE','g_codeFlushesE','g_nFlushesE']
    addresses={n:e.symbol(n) for n in names}
    def stats():return {n:struct.unpack('<Q',u.mem_read(p,8))[0] for n,p in addresses.items()}
    before=stats();peak=before['g_codeUsedE'];no_code=0;failures=[];masks=collections.Counter();max_words=0
    emitter=e.symbol('g_beE');step=e.BASE+e.symbols['_ZN2tj6engine3jit7JitStepERNS0_8CpuStateEjmmPjS4_'][0]
    # Asm begins BlockEmit; its first fields are uint32_t w[8192], uint32_t n,
    # bool bad + alignment padding, uint32_t badMask (same baseline/candidate ABI).
    asm_n=emitter+8192*4;asm_bad=asm_n+8
    start=time.perf_counter()
    for i,entry in enumerate(entries):
        if i%256==0:u.ctl_flush_tb()
        u.mem_write(e.CPU+32,struct.pack('<I',entry))
        old=stats()
        result=e.call(step,e.CPU,0,0,0,e.CPU+0x3000,e.CPU+0x3004)
        assert result==0 and u.mem_read(e.CPU+0x3000,4)==b'\0'*4,'Guest instruction executed during compilation census'
        assert struct.unpack('<I',u.mem_read(e.CPU+32,4))[0]==entry,'Guest PC changed'
        now=stats();peak=max(peak,now['g_codeUsedE'])
        if now['g_nCompiledE']==old['g_nCompiledE']:no_code+=1
        else:max_words=max(max_words,struct.unpack('<I',u.mem_read(asm_n,4))[0])
        if now['g_nEmitFailE']>old['g_nEmitFailE']:
            mask=struct.unpack('<I',u.mem_read(asm_bad,4))[0];masks[hex(mask)]+=1
            failures.append({'entry':hex(entry),'bad_mask':hex(mask)})
        if (i+1)%2000==0:print(label,i+1,'/',len(entries),'resident KiB',now['g_codeUsedE']//1024,'emission failures',now['g_nEmitFailE']-before['g_nEmitFailE'],flush=True)
    after=stats();delta={n:after[n]-before[n] for n in names if n not in ['g_codeUsedE','g_codeCapE']}
    return {'elf_sha256':hashlib.sha256(Path(path).read_bytes()).hexdigest(),'profile_enabled':profile,
        'requested_potential_entries':len(entries),'entry_classifier_declines':no_code,
        'compiled_blocks':delta['g_nCompiledE'],'emitted_native_blocks':delta['g_nEmittedE'],
        'emission_failures':delta['g_nEmitFailE'],'emission_failure_masks':dict(masks),'failed_entries':failures,
        'total_native_bytes_emitted_including_duplicate_overlapping_blocks':delta['g_codeBytesE'],
        'peak_resident_native_bytes':peak,'ending_resident_native_bytes':after['g_codeUsedE'],
        'code_cache_cap_bytes':after['g_codeCapE'],'code_cache_resets_during_census':delta['g_codeFlushesE'],
        'block_cache_flushes_during_census':delta['g_nFlushesE'],
        'largest_block_image_words':max_words,'guest_instructions_executed':0,
        'host_census_seconds_not_a_switch_timing':time.perf_counter()-start}


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--baseline',required=True);p.add_argument('--candidate',required=True)
    p.add_argument('--xbe',required=True);p.add_argument('--report',required=True)
    p.add_argument('--candidate-profile',action='store_true',help='Include optional diagnostic code in candidate census')
    a=p.parse_args()
    va,span,data,entries,metadata=corpus(a.xbe);print('Census entries',len(entries),flush=True)
    baseline=exercise(a.baseline,va,span,data,entries,'baseline')
    candidate=exercise(a.candidate,va,span,data,entries,'candidate',a.candidate_profile)
    report={'completed':True,'corpus':metadata,'baseline':baseline,'candidate':candidate,
        'switch_performance_measured':False,
        'limits':'Unweighted potential .text control-flow entries only, including unreachable padding/data. Bundled Xbox libraries, actual match reachability, indirect-only entries, dynamic execution order and real cache churn are not modeled.'}
    Path(a.report).write_text(json.dumps(report,indent=2)+'\n');print(json.dumps({k:v for k,v in report.items() if k!='corpus'}),flush=True)


if __name__=='__main__':main()
