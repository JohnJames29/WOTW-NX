"""Compare actual generated ARM64 FP code with r24 and counter modes.

This is an ISA/state equivalence test, not a gameplay benchmark or FPS estimate.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from jit_workload_tests import setup,run
from unicorn import UC_HOOK_CODE,UC_HOOK_MEM_WRITE

def exercise(path,counters=None,timing=False):
    e=setup(path);u=e.uc;u.hook_del(e.counter_hook)
    if counters is not None:
        u.mem_write(e.symbol('_ZN2tj6timing12mathCountersE'),bytes([int(counters)]))
        if timing:u.mem_write(e.symbol('_ZN2tj6timing6phasesE'),b'\1')
    e.count=0;u.hook_add(UC_HOOK_CODE,e._instruction,begin=0x7200000000,end=0x7201ffffff)
    # Count only actual generated-code counter stores, excluding their C++ reset.
    stores=[0,0];bridge=e.symbol('g_inlineX87BridgesE');addrs={e.symbol(s) for s in ['g_inlineX87CallsE','g_inlineX87InsnsE','g_inlineX87BridgesE']}
    def write(u,access,address,size,value,data):
        if address in addrs:stores[0]+=1
        if address==bridge:stores[1]+=1
    u.hook_add(UC_HOOK_MEM_WRITE,write,begin=min(addrs),end=max(addrs)+7)
    results=[]
    codes=[('scalar',bytes.fromhex('d906 d80e d806 d91f 83c604 83c704 49 75ef c3')),
           ('cross_block',bytes.fromhex('d906 eb00 d80e d806 d91f 83c604 83c704 49 75ed c3')),
           ('sse_unchanged',bytes.fromhex('0f2806 0f59c1 0f58c2 0fc6c01b 0f2907 83c610 83c710 49 75e7 c3'))]
    for name,body in [('bridge',bytes.fromhex('d906 d80e d806 d917 d906 d8c1 d91f ddd8 83c604 83c704')),
                      ('masked_divide_zero',bytes.fromhex('d9e8 d9ee def9 d91f 83c704'))]:
        codes.append((name,body+bytes([0x49,0x75,(-len(body)-3)&255,0xc3])))
    for name,code in codes:
        for pressure in [1,2,3,4]:
            oldStores=stores[0];oldBridges=stores[1];r=run(e,code,pressure*64)
            # Flush cached extended FP values before comparing the visible image.
            e.call(e.BASE+e.symbols['_ZN2tj6engine17X87FastFlushImageEPh'][0],e.CPU+40)
            r['cpu']=bytes(u.mem_read(e.CPU,276))
            results.append({'workload':name,'pressure':pressure,'guest_steps':r['steps'],
                'state_sha256':hashlib.sha256(r['cpu']+r['memory']).hexdigest(),
                'generated_arm64_instructions':r['instructions'],'counter_stores':stores[0]-oldStores,'bridge_stores':stores[1]-oldBridges})
    return results
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--baseline',required=True);p.add_argument('--candidate',required=True);p.add_argument('--report',required=True)
    a=p.parse_args();base=exercise(a.baseline,False);modes={}
    for name,counters,timing in [('optimized',False,False),('legacy_counters',True,False),('timed',False,True)]:
        rows=exercise(a.candidate,counters,timing)
        for old,new in zip(base,rows):
            assert old['state_sha256']==new['state_sha256'] and old['guest_steps']==new['guest_steps'],(name,old,new)
            if not counters:assert new['counter_stores']==0,(name,new)
        modes[name]=rows;print(name,len(rows),'workloads passed',flush=True)
    assert sum(x['counter_stores'] for x in base)==0,'Baseline counters were requested off'
    # New native coverage intentionally changes the number of publications versus
    # r24. Compare counter modes of this SAME optimized compiler, not obsolete
    # code-size/count identity with the old compiler.
    assert sum(x['counter_stores'] for x in modes['legacy_counters'])>0
    assert sum(x['bridge_stores'] for x in modes['legacy_counters'])>0
    for off,on in zip(modes['optimized'],modes['legacy_counters']):
        if on['counter_stores']:assert on['generated_arm64_instructions']>off['generated_arm64_instructions']
    r={'passed':True,'candidate_elf_sha256':hashlib.sha256(Path(a.candidate).read_bytes()).hexdigest(),
       'baseline_elf_sha256':hashlib.sha256(Path(a.baseline).read_bytes()).hexdigest(),
       'baseline':base,'candidate_modes':modes,'guest_states_memory_retired_steps_equal':True,
       'switch_performance_measured':False,'description':'Actual compiled JIT and emitted ARM64. Synthetic ISA/state tests only; pressure labels are loop lengths, not multiplayer simulation.'}
    Path(a.report).write_text(json.dumps(r,indent=2)+'\n')
if __name__=='__main__':main()
