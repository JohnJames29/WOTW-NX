"""Replay multiple draws/texture changes through actual old/new pushbuffer code."""
import argparse,hashlib,json,os,subprocess
from pathlib import Path

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ['replay-source','fixture','compiler','out','report']:p.add_argument('--'+name,type=Path,required=True)
    a=p.parse_args();s=a.replay_source.read_text();s=s[:s.index('int main(int argc,char**argv)')]
    needle='static GLuint resolveRawTexture(uint32_t,uint32_t,uint32_t){return 21;}'
    replacement='static uint64_t rawResolves=0;\nstatic GLuint resolveRawTexture(uint32_t a,uint32_t b,uint32_t c){++rawResolves;return a?21+((a^b^c)%13):0;}'
    assert s.count(needle)==2;s=s.replace(needle,replacement)
    s+=r'''
int main(int argc,char**argv){assert(argc==2);std::ifstream f(argv[1],std::ios::binary);
 auto rd=[&](){uint32_t x;f.read((char*)&x,4);assert(f);return x;};assert(rd());
 Fixture x;x.stride=rd();for(auto&o:x.off)o=(int32_t)rd();x.indexOffset=rd();x.count=rd();x.data.resize(rd());f.read((char*)x.data.data(),x.data.size());assert(f&&x.count>=6);
 std::vector<uint32_t>pb;auto packet=[&](uint32_t m,const std::vector<uint32_t>&v){pb.push_back((uint32_t)(v.size()<<18)|m);pb.insert(pb.end(),v.begin(),v.end());};
 std::vector<uint32_t>addr(16),fmt(16);addr[0]=0x10000+x.off[0];fmt[0]=(x.stride<<8)|0x32;
 if(x.off[2]>=0){addr[1]=0x10000+x.off[2];fmt[1]=(x.stride<<8)|0x22;}
 if(x.off[4]>=0){addr[2]=0x10000+x.off[4];fmt[2]=(x.stride<<8)|0x40;}
 packet(0x1720,addr);packet(0x1760,fmt);
 const uint32_t keys[]={1,1,1,2,2,1,1,3,0,0};
 for(auto key:keys){packet(0x1b00,{key,0x1234});packet(0x1b20,{0});packet(0x17fc,{6});
  std::vector<uint32_t>ix;for(unsigned i=0;i<6;i+=2){uint32_t v;memcpy(&v,x.data.data()+x.indexOffset+i*2,4);ix.push_back(v);}packet(0x1800,ix);packet(0x17fc,{0});}
 pb.push_back(0);uint32_t desc=((uint32_t)x.data.size()+3)&~3u,data=desc+16,size=(uint32_t)pb.size()*4;
 x.data.resize(data+size);uint32_t descriptor[]={0,data+0x10000,0,size};memcpy(x.data.data()+desc,descriptor,16);memcpy(x.data.data()+data,pb.data(),size);
 for(unsigned callback=0;callback<3;++callback){
  // A new callback can observe changed guest bytes at the same addresses.
  x.data[0]^=1;old::init(x,0);now::init(x,0);old::rawResolves=now::rawResolves=0;
  old::runPushBuffer(desc+0x10000,0);now::runPushBuffer(desc+0x10000,0);old::flushDrawQueue();now::flushDrawQueue();
  assert(old::captured==now::captured&&!old::fault&&!now::fault);
  assert(old::rawResolves==10&&now::rawResolves==6);
 }
 std::puts("{\"passed\":true,\"callbacks\":3,\"draws_per_callback\":10,\"baseline_resolves_per_callback\":10,\"candidate_resolves_per_callback\":6,\"failed_resolves_not_cached\":true,\"callback_boundary_rechecks\":true,\"draws_vertices_state_and_texture_choices_identical\":true,\"switch_gpu_tested\":false}");
}
'''
    a.out.mkdir(parents=True,exist_ok=True);cpp=a.out/'pb_callbacks.cpp';cpp.write_text(s);exe=a.out/'pb_callbacks.exe'
    root=Path(__file__).resolve().parents[1];env=dict(os.environ);env['PATH']=str(a.compiler.parent)+os.pathsep+env.get('PATH','')
    subprocess.run([str(a.compiler),'-O3','-std=c++17','-I'+str(root/'source'),str(cpp),'-o',str(exe)],check=True,env=env)
    r=json.loads(subprocess.check_output([str(exe.resolve()),str(a.fixture)],env=env,text=True).splitlines()[-1])
    r['generated_source_sha256']=hashlib.sha256(cpp.read_bytes()).hexdigest()
    a.report.write_text(json.dumps(r,indent=2)+'\n');print(json.dumps(r))

if __name__=='__main__':main()
