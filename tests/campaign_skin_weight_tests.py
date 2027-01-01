"""ARM64 division/guarded lookup equivalence across FPCR and FPSR states."""
import argparse,hashlib,json,os,subprocess
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--candidate-root',type=Path,required=True);p.add_argument('--out',type=Path,required=True);p.add_argument('--devkitpro',type=Path,default=Path('C:/devkitPro'));a=p.parse_args();a.out.mkdir(parents=True,exist_ok=True)
 cpp=a.out/'skin_weights.cpp';cpp.write_text(r'''
#include "runtime/platform/skin_weights.h"
#include <cstring>
extern "C" void WeightAnchor(){}
extern "C" void EngineSetGuestWindow(uint32_t,void*,size_t){}
extern "C" uint64_t WeightRun(uint32_t candidate,uint32_t w,uint32_t fpcr,uint32_t fpsr){
 uint64_t original;asm volatile("mrs %0,fpcr":"=r"(original));asm volatile("msr fpcr,%0"::"r"((uint64_t)fpcr):"memory");asm volatile("msr fpsr,%0"::"r"((uint64_t)fpsr):"memory");
 float result;
 if(candidate){tj::platform::SkinWeights weights(true);result=weights.Get((uint8_t)w);weights.Commit();}
 else result=(uint8_t)w/255.0f;
 uint64_t final;asm volatile("mrs %0,fpsr":"=r"(final));asm volatile("msr fpcr,%0"::"r"(original):"memory");uint32_t bits;memcpy(&bits,&result,4);return (final<<32)|bits;
}
int main(){return 0;}
''')
 elf=a.out/'skin_weights.elf';cc=a.devkitpro/'devkitA64/bin/aarch64-none-elf-g++.exe';cmd=[str(cc),'-g','-O3','-std=gnu++17','-fno-exceptions','-fno-rtti','-ffunction-sections','-fdata-sections','-march=armv8-a+crc+crypto','-mtune=cortex-a57','-mtp=soft','-fPIE','-D__SWITCH__','-I'+str(a.candidate_root/'source'),'-I'+str(a.devkitpro/'libnx/include'),'-specs='+str(a.devkitpro/'libnx/switch.specs'),str(cpp),'-Wl,--gc-sections,--undefined=EngineSetGuestWindow,--undefined=WeightRun','-L'+str(a.devkitpro/'libnx/lib'),'-lnx','-lm','-o',str(elf)]
 build=subprocess.run(cmd,env=dict(os.environ,DEVKITPRO=a.devkitpro.as_posix()),text=True,capture_output=True);assert build.returncode==0,build.stderr
 from arm64_elf import ArmElf
 e=ArmElf(elf);cases=0;counts=[]
 for control in [0,1<<22,2<<22,3<<22,1<<24,1<<25,(1<<24)|(1<<25),1<<8,1<<9,1<<10,1<<11,1<<12,1<<15]:
  for status in [0,0x9f]:
   for w in range(256):
    states=[];instructions=[]
    for candidate in [0,1]:states.append(e.call(e.symbol('WeightRun'),candidate,w,control,status));instructions.append(e.count)
    assert states[0]==states[1],(w,hex(control),hex(status),hex(states[0]),hex(states[1]),instructions)
    cases+=1
    if control==0 and status==0 and w in [0,1,127,254,255]:counts.append({'weight':w,'baseline_instructions':instructions[0],'candidate_instructions':instructions[1]})
 report={'passed':True,'arm64_cases':cases,'guarded_rounding_and_exception_trap_controls':True,'fpsr_sticky_flags_equal':True,'cases':counts,'switch_fps_measured':False,'elf_sha256':hashlib.sha256(elf.read_bytes()).hexdigest(),'header_sha256':hashlib.sha256((a.candidate_root/'source/runtime/platform/skin_weights.h').read_bytes()).hexdigest()}
 (a.out/'skin-weights.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
if __name__=='__main__':main()
