"""Differential replay of the exact old/new mixer functions, without audio I/O."""
import argparse,json,os,subprocess,tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def block(text,start):
    at=text.index(start);open_=text.index('{',at);depth=1;end=open_+1
    while depth:
        depth+=(text[end]=='{')-(text[end]=='}');end+=1
    return text[at:end]
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--baseline',type=Path,required=True);p.add_argument('--compiler',type=Path,required=True);p.add_argument('--out',type=Path,required=True);a=p.parse_args()
    old=(a.baseline/'source/runtime/snd/switch_audio.cpp').read_text();new=(ROOT/'source/runtime/snd/switch_audio.cpp').read_text()
    types=old[old.index('#pragma pack(push,1)'):old.index('GuestServices svc')]
    assert types==new[new.index('#pragma pack(push,1)'):new.index('GuestServices svc')]
    source='#include <algorithm>\n#include <cmath>\n#include <cstdint>\n#include <cstdio>\n#include <cstdlib>\n#include <cstring>\n#include <deque>\n#include <vector>\n#include <chrono>\nstruct AudioOutBuffer{void* buffer=nullptr;};\n'
    for name,text in [('baseline',old),('candidate',new)]:source+=f'namespace {name} {{\n'+types+'std::deque<Object> objects;uint64_t mixed=0;\n'+block(text,'void mix(Output& b)')+'\n}\n'
    source+=r'''
static void check(bool ok){if(!ok){std::fprintf(stderr,"mixer differential mismatch\n");std::exit(1);}}
static uint32_t rng;
static uint32_t next(){rng=rng*1664525u+1013904223u;return rng;}
template<class D>void fill(D& objects,unsigned seed,bool benchmark=false){
 rng=seed;objects.clear();unsigned voices=benchmark?12:next()%17;
 for(unsigned i=0;i<voices;++i){objects.emplace_back();auto& o=objects.back();o.va=i+1;o.generation=next();
  o.kind=benchmark?1:1+next()%3;o.live=benchmark||next()%9;o.active=benchmark||next()%7;o.paused=!benchmark&&next()%13==0;
  o.loop=benchmark||next()%2;o.fmt.ch=1+next()%2;o.hz=benchmark?22050:(next()%192001);
  o.gain=(next()%20001)/10000.0f;o.loopStart=next()%140000;o.loopLen=next()%140000;
  auto pcm=[&](auto& p){size_t frames=benchmark?4096:next()%5000;p.resize(frames*o.fmt.ch);for(auto& v:p)v=(int16_t)next();};
  pcm(o.pcm);o.pos=next()%8192/2.0;if(benchmark)o.pos=0;
  if(o.kind==2){for(unsigned j=0,n=next()%5;j<n;++j){o.queue.emplace_back();auto& q=o.queue.back();pcm(q.pcm);q.pos=next()%8192/2.0;
   q.packet={next(),next(),next(),next(),next(),next()};q.fileOffset=next();}}
 }
}
int main(){
 int16_t a[2048],b[2048];baseline::Output x;candidate::Output y;x.desc.buffer=a;y.desc.buffer=b;unsigned checks=0;
 for(unsigned scenario=0;scenario<1500;++scenario){
  fill(baseline::objects,scenario+1);fill(candidate::objects,scenario+1);
  for(unsigned pass=0;pass<4;++pass){baseline::mix(x);candidate::mix(y);check(!std::memcmp(a,b,sizeof a));check(x.done.size()==y.done.size());
   for(size_t i=0;i<x.done.size();++i){const auto& p=x.done[i];const auto& q=y.done[i];check(p.va==q.va&&p.gen==q.gen&&p.bufferEnd==q.bufferEnd&&!std::memcmp(&p.packet,&q.packet,sizeof p.packet));}
   for(size_t i=0;i<baseline::objects.size();++i){const auto& p=baseline::objects[i];const auto& q=candidate::objects[i];
    check(p.active==q.active&&p.inflight==q.inflight&&p.queue.size()==q.queue.size()&&!std::memcmp(&p.pos,&q.pos,sizeof p.pos));
    for(size_t j=0;j<p.queue.size();++j)check(!std::memcmp(&p.queue[j].pos,&q.queue[j].pos,sizeof p.pos));}
   ++checks;
  }
 }
 double times[2]{};volatile int checksum=0;
 for(unsigned version=0;version<2;++version){fill(baseline::objects,42,true);fill(candidate::objects,42,true);
  auto start=std::chrono::steady_clock::now();
  for(unsigned block=0;block<2000;++block){if(version)candidate::mix(y);else baseline::mix(x);checksum^=version?b[block%2048]:a[block%2048];}
  times[version]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
 }
 std::printf("{\"passed\":true,\"differential_blocks\":%u,\"pcm_samples_compared\":%u,\"baseline_host_ms\":%.6f,\"candidate_host_ms\":%.6f,\"switch_audio_or_performance_tested\":false}\n",checks,checks*2048,times[0],times[1]);
}
'''
    a.out.mkdir(parents=True,exist_ok=True);cpp=a.out/'mixer_replay.cpp';cpp.write_text(source,encoding='utf-8');exe=a.out/'mixer_replay.exe'
    subprocess.run([str(a.compiler),'-std=c++17','-O3',str(cpp),'-o',str(exe)],check=True)
    env=dict(os.environ);env['PATH']=str(a.compiler.parent)+os.pathsep+env.get('PATH','')
    r=json.loads(subprocess.check_output([str(exe.resolve())],env=env,text=True));assert r['passed'];r['description']='Exact source-extracted old/new mixer with synthesized PCM, streaming queues, loops, channels, rates, completion order and positions; no OS/backend'
    (ROOT/'validation/maximum_audio_tests.json').write_text(json.dumps(r,indent=2)+'\n');print(json.dumps(r))
if __name__=='__main__':main()
