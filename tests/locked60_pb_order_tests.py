"""Instrumented source-extracted callback access order, not a timing benchmark."""
import argparse,hashlib,json,os,subprocess
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
for n in ['replay-source','fixture','compiler','out']:p.add_argument('--'+n,type=Path,required=True)
a=p.parse_args();a.out.mkdir(parents=True,exist_ok=True)
s=a.replay_source.read_text();s=s[:s.index('int main(int argc,char**argv)')]
s=s.replace('using GLuint=uint32_t;', 'using GLuint=uint32_t;\nstatic std::vector<uint64_t>accesses;')
s=s.replace('static const void*GuestPtrRawConst(uint32_t x,size_t n){', 'static const void*GuestPtrRawConst(uint32_t x,size_t n){accesses.push_back(0x1000000000000000ull|x);accesses.push_back(n);')
s=s.replace('static bool guestRead(uint32_t x,void*out,size_t n){uint32_t v=0;', 'static bool guestRead(uint32_t x,void*out,size_t n){accesses.push_back(0x2000000000000000ull|x);accesses.push_back(n);uint32_t v=0;')
s=s.replace('static GLuint resolveRawTexture(uint32_t,uint32_t,uint32_t){return 21;}', 'static GLuint resolveRawTexture(uint32_t x,uint32_t y,uint32_t z){accesses.push_back(0x3000000000000000ull|x);accesses.push_back(y);accesses.push_back(z);return 21;}')
s+=r"""
static uint32_t appendPB(Fixture&x,int mode){
 std::vector<uint32_t>pb;auto packet=[&](uint32_t m,const std::vector<uint32_t>&v){pb.push_back((uint32_t)(v.size()<<18)|m);pb.insert(pb.end(),v.begin(),v.end());};
 std::vector<uint32_t>addr(16),fmt(16);addr[0]=0x10000+x.off[0];fmt[0]=(x.stride<<8)|0x32;
 if(x.off[2]>=0){addr[1]=0x10000+x.off[2];fmt[1]=(x.stride<<8)|0x22;}
 if(x.off[4]>=0){addr[2]=0x10000+x.off[4];fmt[2]=(x.stride<<8)|0x40;}
 if(mode&2)addr[0]=0x0ffff000;if(mode&4)addr[1]=0x0ffff000;if(mode&8){addr[2]=0x0ffff000;fmt[2]=(x.stride<<8)|0x40;}
 packet(0x1720,addr);packet(0x1760,fmt);packet(0x17fc,{6});std::vector<uint32_t>indices;
 for(uint32_t i=0;i<x.count;i+=2){uint32_t v=0;memcpy(&v,x.data.data()+x.indexOffset+i*2,std::min<uint32_t>(4,(x.count-i)*2));indices.push_back(v);if(indices.size()==2047){packet(0x1800,indices);indices.clear();}}
 if(!indices.empty())packet(0x1800,indices);packet(0x17fc,{0});pb.push_back(0);
 uint32_t desc=((uint32_t)x.data.size()+3)&~3u,data=desc+16,size=(uint32_t)pb.size()*4;x.data.resize(data+size);uint32_t descriptor[]={0,data+0x10000,0,size};memcpy(x.data.data()+desc,descriptor,16);memcpy(x.data.data()+data,pb.data(),size);return desc+0x10000;
}
int main(int argc,char**argv){assert(argc==2);std::ifstream f(argv[1],std::ios::binary);auto rd=[&](){uint32_t n;f.read((char*)&n,4);assert(f);return n;};
 std::vector<Fixture>all;uint32_t n=rd();for(uint32_t i=0;i<n;i++){Fixture x;x.stride=rd();for(auto&o:x.off)o=(int32_t)rd();x.indexOffset=rd();x.count=rd();x.data.resize(rd());f.read((char*)x.data.data(),x.data.size());assert(f);all.push_back(std::move(x));}
 size_t cases=0,events=0,masked=0,faults=0;
 for(size_t fixture=0;fixture<all.size();fixture+=std::max<size_t>(1,all.size()/200))for(int mode=0;mode<16;++mode){
  Fixture x=all[fixture];uint32_t pb=appendPB(x,mode);old::init(x,0);now::init(x,0);
  old::capture=now::capture=false;old::draw3D(6,x.count,0,0x10000+x.indexOffset,0,0);now::draw3D(6,x.count,0,0x10000+x.indexOffset,0,0);old::flushDrawQueue();now::flushDrawQueue();
  const auto beforeOld=old::gVertexReuse.source,beforeNew=now::gVertexReuse.source,refsOld=old::gVertexReuse.reference,refsNew=now::gVertexReuse.reference;
  // Mutate first reference after the warm draw. A masked callback must not build
  // a scratch map even when its input ordering has changed.
  if(x.count>=2){uint16_t first,other;memcpy(&first,x.data.data()+x.indexOffset,2);for(uint32_t k=1;k<x.count;k++){memcpy(&other,x.data.data()+x.indexOffset+k*2,2);if(first!=other){memcpy(x.data.data()+x.indexOffset,&other,2);break;}}}pb=appendPB(x,mode);
  old::colorMask=now::colorMask=(mode&1)?0:1;old::accesses.clear();now::accesses.clear();old::fault=now::fault=false;
  old::runPushBuffer(pb,0);now::runPushBuffer(pb,0);assert(old::fault==now::fault&&old::accesses==now::accesses);
  if(mode&1){assert(old::gVertexReuse.source==beforeOld&&now::gVertexReuse.source==beforeNew&&old::gVertexReuse.reference==refsOld&&now::gVertexReuse.reference==refsNew);++masked;}
  faults+=old::fault;events+=old::accesses.size();++cases;old::flushDrawQueue();now::flushDrawQueue();
 }
 std::cout<<"{\"passed\":true,\"cases\":"<<cases<<",\"guest_access_event_words\":"<<events<<",\"masked_callbacks_without_rebuild\":"<<masked<<",\"fault_cases\":"<<faults<<",\"guest_span_color_texture_order_equal\":true,\"timing_benchmark\":false}"<<std::endl;
}
"""
cpp=a.out/'pb_order.cpp';cpp.write_text(s);exe=a.out/'pb_order.exe';env=dict(os.environ);env['PATH']=str(a.compiler.parent)+';'+env.get('PATH','')
subprocess.run([str(a.compiler),'-O3','-std=c++17','-I'+str(Path(__file__).resolve().parents[1]/'source'),str(cpp),'-o',str(exe)],check=True,env=env)
r=json.loads(subprocess.check_output([str(exe.resolve()),str(a.fixture)],text=True,env=env).splitlines()[-1])
bad='const bool reuse=gConfig.meshReuse;if(reuse)gVertexReuse.Build(idx.data(),idx.size(),(uint16_t)maxVi);'
assert s.count(bad)==1
cut=s.index('namespace now {');mutant=s[:cut]+s[cut:].replace(bad,'').replace('uint32_t colorMask=0;',bad+'uint32_t colorMask=0;')
mutant_cpp=a.out/'pb_bad_order.cpp';mutant_cpp.write_text(mutant);mutant_exe=a.out/'pb_bad_order.exe'
subprocess.run([str(a.compiler),'-O3','-std=c++17','-I'+str(Path(__file__).resolve().parents[1]/'source'),str(mutant_cpp),'-o',str(mutant_exe)],check=True,env=env)
bad_run=subprocess.run([str(mutant_exe.resolve()),str(a.fixture)],text=True,capture_output=True,env=env)
assert bad_run.returncode!=0,'The early-Build mutation must be rejected by the order test'
r['early_build_mutant_rejected']=True
r['generated_source_sha256']=hashlib.sha256(cpp.read_bytes()).hexdigest();(a.out/'pb-order.json').write_text(json.dumps(r,indent=2)+'\n');print(json.dumps(r))
