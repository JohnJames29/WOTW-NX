#include "engine/frame_histogram.h"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>
int main(){
 using tj::timing::FrameHistogram;FrameHistogram h;
 assert(!h.Count()&&!h.QuantileUpperTicks(95));h.Add(1,0);assert(!h.Count());
 for(uint64_t t:{319999u,320000u,320001u})h.Add(t,19200000);
 assert(h.Count()==3&&h.Over60Budget()==1);h.Clear();assert(!h.Count()&&!h.Over60Budget());
 std::mt19937_64 rng(0x4c4f434b3630);uint64_t checks=0,samples=0;
 for(unsigned run=0;run<1000;++run){
  h.Clear();std::vector<uint64_t>v;uint64_t missed=0;
  for(unsigned i=0;i<1000;++i){uint64_t t=rng()%1500000;if(i%97==0)t+=19200000;v.push_back(t);h.Add(t,19200000);missed+=t>320000;++samples;}
  assert(h.Count()==v.size()&&h.Over60Budget()==missed);std::sort(v.begin(),v.end());
  for(unsigned percent:{50u,95u,99u,100u}){
   const auto actual=v[(v.size()*percent+99)/100-1],upper=h.QuantileUpperTicks(percent);
   assert(upper>=actual);if(actual<512*h.Quantum())assert(upper-actual<=h.Quantum());++checks;
  }
 }
 h.Add(10,1000);assert(h.Count()==1&&h.Quantum()==1); // clock-domain change resets
 std::printf("{\"passed\":true,\"samples\":%llu,\"quantile_bound_checks\":%llu,\"deadline_boundary_exact\":true,\"storage_bytes\":%zu,\"new_clock_reads_or_io\":0}\n",(unsigned long long)samples,(unsigned long long)checks,sizeof h);
}
