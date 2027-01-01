"""Evaluate the existing optional pretranslated regions without enabling them in the game."""
import argparse,hashlib,json,struct
from pathlib import Path
from jit_workload_tests import setup
from campaign_retail_kernel_tests import load,execute,KERNELS

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for n in ['elf','xbe','report']:p.add_argument('--'+n,type=Path,required=True)
    a=p.parse_args();jit,native=setup(a.elf),setup(a.elf);raw=a.xbe.read_bytes()
    for e in [jit,native]:load(e,raw)
    native.call(native.symbol('EngineNativeConfigure'),1)
    address,size=next(v for n,v in native.symbols.items() if n.endswith('g_nativeEntriesE'))
    assert size%64==0
    entries=bytes(native.uc.mem_read(native.BASE+address,size))
    bound={struct.unpack_from('<I',entries,i)[0] for i in range(0,size,64) if entries[i+32]}
    rows=[]
    for entry,name,family in KERNELS:
        if entry not in bound:
            rows.append({'entry':hex(entry),'kernel':name,'native_entry_bound':False});continue
        for size in ([4] if family=='math' else [1,64,256]):
            args=(entry,[1.25,-2.5,.125,3.75],0x027f,size,0)
            execute(jit,*args);execute(native,*args)
            old=execute(jit,*args);new=execute(native,*args)
            equal=old[:3]==new[:3] and old[4]==new[4]
            row={'entry':hex(entry),'kernel':name,'size':size,'native_entry_bound':True,
                 'cpu_memory_fp_and_retirement_equal':equal,'jit_arm64_instructions':old[3],
                 'pretranslated_arm64_instructions':new[3],'guest_steps_jit':old[4],'guest_steps_native':new[4]}
            rows.append(row);print(json.dumps(row),flush=True)
    result={'completed':True,'rows':rows,'runtime_configuration_changed':False,
            'elf_sha256':hashlib.sha256(a.elf.read_bytes()).hexdigest(),
            'switch_performance_measured':False,
            'scope':'Existing optional C++ regions in this production ELF, controlled original-kernel inputs; no full match, Horizon or physical timing.'}
    a.report.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8')

if __name__=='__main__':main()
