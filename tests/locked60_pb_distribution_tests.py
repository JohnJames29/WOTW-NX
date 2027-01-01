"""Matched full-parser CPU distributions on actual world index/vertex arrays.
Constructed callback boundaries/state cadence, inert GLES/OS; not a match or FPS.
"""
import argparse,hashlib,json,os,subprocess,statistics
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
for n in ['replay-source','replay-report','fixture','compiler','out']:p.add_argument('--'+n,type=Path,required=True)
a=p.parse_args();a.out.mkdir(parents=True,exist_ok=True)
s=a.replay_source.read_text();s=s[:s.index('int main(int argc,char**argv)')]
s=s.replace('static GLuint resolveRawTexture(uint32_t,uint32_t,uint32_t){return 21;}', 'static GLuint resolveRawTexture(uint32_t,uint32_t,uint32_t){return replayTexture;}')
report=json.loads(a.replay_report.read_text());manifest=report['real_asset_parts']
groups={k:[i for i,m in enumerate(manifest) if m['asset'].replace('\\','/').upper()==asset] for k,asset in [('snow','GFX/CABIN/CABIN.XMF'),('west','GFX/WILDWEST/WEST.XMF'),('ship','GFX/SHIP/SHIP.XMF'),('kitchen','GFX/KITCHEN/KITCHEN.XMF')]}
assert all(groups.values())
order=(a.replay_source.parent.parent/'order/pb_order.cpp').read_text()
start=order.index('static uint32_t appendPB(');end=order.index('int main(int argc,char**argv)',start);s+=order[start:end]
s+=r"""
struct Input{Fixture x;uint32_t pb;};
int main(int argc,char**argv){assert(argc==2);std::ifstream f(argv[1],std::ios::binary);auto rd=[&](){uint32_t n;f.read((char*)&n,4);assert(f);return n;};
 std::vector<Input>all;uint32_t n=rd();for(uint32_t i=0;i<n;i++){Input a;auto&x=a.x;x.stride=rd();for(auto&o:x.off)o=(int32_t)rd();x.indexOffset=rd();x.count=rd();x.data.resize(rd());f.read((char*)x.data.data(),x.data.size());assert(f);a.pb=appendPB(x,0);all.push_back(std::move(a));}
 volatile uint64_t sink=0;
 auto bench=[&](bool candidate,const std::vector<size_t>&indices,int flags,int period){
  auto start=std::chrono::steady_clock::now();for(int repeat=0;repeat<80;++repeat){uint32_t texture=21;
   if(candidate){now::init(all[indices[0]].x,flags);now::capture=false;}else{old::init(all[indices[0]].x,flags);old::capture=false;}
   for(size_t j=0;j<indices.size();++j){auto&input=all[indices[j]];if(j%period!=period-1)++texture;
    if(candidate){now::memory=&input.x.data;now::replayTexture=texture;now::runPushBuffer(input.pb,0);}
    else{old::memory=&input.x.data;old::replayTexture=texture;old::runPushBuffer(input.pb,0);}}
   if(candidate){sink+=now::gFrameVertices.size();now::flushDrawQueue();}else{sink+=old::gFrameVertices.size();old::flushDrawQueue();}}
  return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/80;
 };
 const std::vector<size_t>snow={SNOW},west={WEST},ship={SHIP},kitchen={KITCHEN};
 std::cout<<"{\"passed\":true,\"groups\":[";bool first=true;
 auto test=[&](const char*name,const std::vector<size_t>&indices,int flags,int period){for(int warm=0;warm<2;++warm){bench(false,indices,flags,period);bench(true,indices,flags,period);}
 if(!first)std::cout<<",";first=false;std::cout<<"{\"name\":\""<<name<<"\",\"flags\":"<<flags<<",\"mesh_parts\":"<<indices.size()<<",\"paired_samples_ms\":[";
 for(int sample=0;sample<31;++sample){double oldMs,newMs;if(sample&1){newMs=bench(true,indices,flags,period);oldMs=bench(false,indices,flags,period);}else{oldMs=bench(false,indices,flags,period);newMs=bench(true,indices,flags,period);}if(sample)std::cout<<",";std::cout<<"["<<oldMs<<","<<newMs<<"]";}std::cout<<"]}";
 };
 test("snow",snow,0,4);test("west",west,0,17);test("ship",ship,0,4);test("kitchen",kitchen,0,4);
 test("snow_reuse_off_control",snow,1,4);test("snow_masked_control",snow,256,4);
 std::cout<<"],\"sink\":"<<sink<<"}"<<std::endl;
}
"""
for name,indices in groups.items():s=s.replace('{'+name.upper()+'}', '{'+','.join(map(str,indices))+'}')
cpp=a.out/'pb_distribution.cpp';cpp.write_text(s);exe=a.out/'pb_distribution.exe';env=dict(os.environ);env['PATH']=str(a.compiler.parent)+';'+env.get('PATH','')
subprocess.run([str(a.compiler),'-O3','-std=c++17','-I'+str(Path(__file__).resolve().parents[1]/'source'),str(cpp),'-o',str(exe)],check=True,env=env)
r=json.loads(subprocess.check_output([str(exe.resolve()),str(a.fixture)],text=True,env=env).splitlines()[-1])
for g in r['groups']:
 before=[x[0] for x in g['paired_samples_ms']];after=[x[1] for x in g['paired_samples_ms']];delta=[x[0]-x[1] for x in g['paired_samples_ms']]
 g['baseline_median_host_ms']=statistics.median(before);g['candidate_median_host_ms']=statistics.median(after);g['median_paired_saved_host_ms']=statistics.median(delta);g['candidate_faster_samples']=sum(x>0 for x in delta);g['baseline_host_p90_ms']=sorted(before)[27];g['candidate_host_p90_ms']=sorted(after)[27]
r.update({'generated_source_sha256':hashlib.sha256(cpp.read_bytes()).hexdigest(),'switch_performance_measured':False,'workload':'Full owned world meshes in constructed PB callbacks, one mesh/callback, common matrix state, 25%/5.88% constructed merge cadence (Snow/West), no game simulation, GLES or GPU. Each sample averages80 loops;31 matched alternating order pairs.'})
(a.out/'pb-distributions.json').write_text(json.dumps(r,indent=2)+'\n');print(json.dumps(r))
