"""Compare index-only scratch mappings. Actual asset indices; no retained guest vertices."""
import argparse,hashlib,json,os,struct,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
HEADER=r"""
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <new>
#include <random>
#include <vector>
"""
DRIVER=r"""
extern "C" void ReuseAnchor(){}
static old::VertexReuse oldMap;static now::VertexReuse newMap;static uint16_t knownMax=0;
extern "C" void SetKnownMax(uint32_t value){knownMax=(uint16_t)value;}
extern "C" void EngineSetGuestWindow(uint32_t,void*,size_t){}
extern "C" void ReuseInit(){new(&oldMap)old::VertexReuse;new(&newMap)now::VertexReuse;}
extern "C" __attribute__((noinline)) void OldBuild(const uint16_t*p,size_t n){oldMap.Build(p,n);}
extern "C" __attribute__((noinline)) void NewBuild(const uint16_t*p,size_t n){newMap.Build(p,n,knownMax);}
extern "C" uint64_t ReuseResult(unsigned now,unsigned field){
 if(now){switch(field){case 0:return (uint64_t)newMap.source.data();case 1:return newMap.source.size();case 2:return (uint64_t)newMap.reference.data();case 3:return newMap.reference.size();default:return newMap.maxIndex;}}
 switch(field){case 0:return (uint64_t)oldMap.source.data();case 1:return oldMap.source.size();case 2:return (uint64_t)oldMap.reference.data();case 3:return oldMap.reference.size();default:return oldMap.maxIndex;}
}
#ifndef ARM_REPLAY
int main(int argc,char**argv){assert(argc==2);std::ifstream f(argv[1],std::ios::binary);auto rd=[&](){uint32_t n;f.read((char*)&n,4);assert(f);return n;};
 std::vector<std::vector<uint16_t>>cases;uint32_t n=rd();for(uint32_t i=0;i<n;i++){rd();for(int o=0;o<7;o++)rd();uint32_t index=rd(),count=rd(),size=rd();std::vector<uint8_t>b(size);f.read((char*)b.data(),size);assert(f);std::vector<uint16_t>x(count);memcpy(x.data(),b.data()+index,count*2);cases.push_back(std::move(x));}
 std::vector<uint16_t>range(65536);for(size_t i=0;i<range.size();i++)range[i]=(uint16_t)i;cases.push_back(range);std::reverse(range.begin(),range.end());cases.push_back(range);{auto copy=range;range.insert(range.end(),copy.begin(),copy.end());}cases.push_back(range);cases.push_back({});cases.push_back({65535,65535,0,65535,0});
 std::mt19937 rng(0x574F5457);for(int t=0;t<400;t++){std::vector<uint16_t>x((t*313u)%65537);for(auto&i:x)i=(uint16_t)(rng()%((t%7)?65536:17));cases.push_back(std::move(x));}
 std::vector<uint16_t>maxs;for(const auto&x:cases)maxs.push_back(x.empty()?0:*std::max_element(x.begin(),x.end()));
 for(size_t at=0;at<cases.size();++at){const auto&x=cases[at];knownMax=maxs[at];OldBuild(x.data(),x.size());NewBuild(x.data(),x.size());assert(oldMap.maxIndex==newMap.maxIndex&&oldMap.source==newMap.source&&oldMap.reference==newMap.reference);}
 auto bench=[&](bool candidate){double best=1e99;uint64_t sum=0;for(int pass=0;pass<5;pass++){auto start=std::chrono::steady_clock::now();for(int repeat=0;repeat<25;repeat++)for(size_t j=0;j<n;j++){const auto&x=cases[j];knownMax=maxs[j];if(candidate){NewBuild(x.data(),x.size());sum+=newMap.source.size();}else{OldBuild(x.data(),x.size());sum+=oldMap.source.size();}}best=std::min(best,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/25);}assert(sum);return best;};
 double oldA=bench(false),newA=bench(true),newB=bench(true),oldB=bench(false);
 std::cout<<"{\"passed\":true,\"checks\":"<<cases.size()<<",\"real_asset_parts\":"<<n<<",\"baseline_index_ms_all_meshes\":"<<(oldA+oldB)/2<<",\"candidate_index_ms_all_meshes\":"<<(newA+newB)/2<<",\"baseline_scratch_bytes\":"<<sizeof(oldMap)<<",\"candidate_scratch_bytes\":"<<sizeof(newMap)<<"}"<<std::endl;
}
#else
int main(){return 0;}
#endif
"""
def main():
 p=argparse.ArgumentParser(description=__doc__)
 for n in ['baseline','candidate','fixture','compiler','out']:p.add_argument('--'+n,type=Path,required=True)
 p.add_argument('--devkitpro',type=Path);a=p.parse_args();a.out.mkdir(parents=True,exist_ok=True)
 def header(path,ns):return path.read_text().replace('#pragma once','').replace('namespace tj::platform {','namespace '+ns+' {')
 cpp=a.out/'reuse.cpp';cpp.write_text(HEADER+header(a.baseline,'old')+header(a.candidate,'now')+DRIVER)
 env=dict(os.environ);env['PATH']=str(a.compiler.parent)+';'+env.get('PATH','');exe=a.out/'reuse.exe'
 subprocess.run([str(a.compiler),'-O3','-std=c++17',str(cpp),'-o',str(exe)],check=True,env=env)
 r=json.loads(subprocess.check_output([str(exe.resolve()),str(a.fixture)],env=env,text=True).splitlines()[-1]);print(r,flush=True)
 if a.devkitpro:
  elf=a.out/'reuse.elf';cc=a.devkitpro/'devkitA64/bin/aarch64-none-elf-g++.exe'
  cmd=[str(cc),'-g','-O3','-std=gnu++17','-fno-exceptions','-fno-rtti','-ffunction-sections','-fdata-sections','-march=armv8-a+crc+crypto','-mtune=cortex-a57','-mtp=soft','-fPIE','-D__SWITCH__','-DARM_REPLAY','-I'+str(a.devkitpro/'libnx/include'),'-specs='+str(a.devkitpro/'libnx/switch.specs'),str(cpp),'-Wl,--gc-sections,--undefined=EngineSetGuestWindow,--undefined=ReuseInit,--undefined=OldBuild,--undefined=NewBuild,--undefined=ReuseResult,--undefined=SetKnownMax','-L'+str(a.devkitpro/'libnx/lib'),'-lnx','-lm','-o',str(elf)]
  subprocess.run(cmd,env=dict(env,DEVKITPRO=a.devkitpro.as_posix()),check=True,capture_output=True)
  from arm64_elf import ArmElf
  from unicorn import UC_HOOK_CODE
  from unicorn.arm64_const import UC_ARM64_REG_X0,UC_ARM64_REG_X30,UC_ARM64_REG_PC
  e=ArmElf(elf);u=e.uc;heap=0x7400000000;u.mem_map(heap,128<<20);allocations={}
  services={e.BASE+e.symbols[n][0]:n for n in ['malloc','calloc','realloc','free','_malloc_r','_calloc_r','_realloc_r','_free_r','rmutexLock','rmutexUnlock','__cxa_guard_acquire','__cxa_guard_release','printf','iprintf','fflush','puts','__syscall_getreent'] if n in e.symbols}
  def hook(u,addr,size,data):
   nonlocal heap
   name=services[addr];result=0
   if name in ('malloc','calloc','realloc','_malloc_r','_calloc_r','_realloc_r'):
    shift=int(name.startswith('_'));op=name.strip('_').split('_')[0];x0=u.reg_read(UC_ARM64_REG_X0+shift);x1=u.reg_read(UC_ARM64_REG_X0+shift+1)
    n=x1 if op=='realloc' else x0*x1 if op=='calloc' else x0;result=heap;heap+=(n+15)&~15;assert heap<0x7408000000
    if op=='realloc' and x0:u.mem_write(result,bytes(u.mem_read(x0,min(n,allocations[x0]))))
    allocations[result]=n
   elif name=='__syscall_getreent':result=e.CPU+0x1000
   elif name=='__cxa_guard_acquire':result=1
   elif name=='__cxa_guard_release':u.mem_write(u.reg_read(UC_ARM64_REG_X0),b'\1')
   u.reg_write(UC_ARM64_REG_X0,result);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_X30))
  for addr in services:u.hook_add(UC_HOOK_CODE,hook,begin=addr,end=addr)
  e.call(e.symbol('ReuseInit'))
  data=a.fixture.read_bytes();count=struct.unpack_from('<I',data)[0];at=4;records=[]
  for _ in range(count):
   stride,*fields=struct.unpack_from('<I7iIII',data,at);index,n,size=fields[7:];b=data[at+44:at+44+size];records.append(b[index:index+n*2]);at+=44+size
  indices=[0,1,7,8,max(range(len(records)),key=lambda i:len(records[i]))]
  for n in [0,1,2,65535,65536]:
   records.append(struct.pack('<'+'H'*n,*range(n)));indices.append(len(records)-1)
  records.append(struct.pack('<'+'H'*131072,*(list(range(65536))+list(reversed(range(65536))))));indices.append(len(records)-1)
  results=[]
  for index in indices:
   b=records[index];u.mem_write(e.RAM,b);e.call(e.symbol('SetKnownMax'),max(struct.unpack('<'+'H'*(len(b)//2),b)) if b else 0);states=[];counts=[]
   for now in [0,1]:
    symbol=e.symbol('NewBuild' if now else 'OldBuild');e.call(symbol,e.RAM,len(b)//2);e.call(symbol,e.RAM,len(b)//2);counts.append(e.count)
    fields=[e.call(e.symbol('ReuseResult'),now,f) for f in range(5)]
    states.append(bytes(u.mem_read(fields[0],fields[1]*2))+bytes(u.mem_read(fields[2],fields[3]*2))+struct.pack('<I',fields[4]))
   assert states[0]==states[1],index
   results.append({'fixture':index,'references':len(b)//2,'baseline_arm64_instructions':counts[0],'candidate_arm64_instructions':counts[1]})
  r['arm64']={'passed':True,'cases':results,'elf_sha256':hashlib.sha256(elf.read_bytes()).hexdigest(),'includes_previous_draw_scratch_reset':True,'switch_fps_measured':False}
 r['source_sha256']=hashlib.sha256(cpp.read_bytes()).hexdigest();r['baseline_header_sha256']=hashlib.sha256(a.baseline.read_bytes()).hexdigest();r['candidate_header_sha256']=hashlib.sha256(a.candidate.read_bytes()).hexdigest()
 (a.out/'reuse.json').write_text(json.dumps(r,indent=2)+'\n');print(json.dumps(r))
if __name__=='__main__':main()
