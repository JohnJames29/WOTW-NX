#include "runtime/platform/render_geometry.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <random>
#include <vector>
static void oldAppend(std::vector<uint16_t>&out,const std::vector<uint16_t>&idx,uint32_t base){for(uint16_t index:idx)out.push_back((uint16_t)(base+index));}
int main(){std::mt19937 rng(0x574f5457);std::vector<uint16_t>in,a,b;size_t checks=0;
 for(size_t count:{0u,1u,2u,3u,4u,7u,8u,15u,16u,17u,31u,32u,33u,63u,64u,65u,255u,256u,257u,1023u,1024u,65535u,65536u})for(size_t prefix:{0u,1u,7u,16u,1023u})for(uint32_t base:{0u,1u,255u,32767u,65535u,65536u,0xffff0000u,0xffffffffu}){
 in.resize(count);for(auto&i:in)i=(uint16_t)rng();a.assign(prefix,0xa55a);b=a;oldAppend(a,in,base);tj::platform::AppendRebasedIndices(b,in,base);assert(a==b);++checks;}
 for(int pass=0;pass<10000;pass++){in.resize(rng()%8193);for(auto&i:in)i=(uint16_t)rng();uint32_t base=rng();a.clear();b.clear();oldAppend(a,in,base);tj::platform::AppendRebasedIndices(b,in,base);assert(a==b);++checks;}
 auto bench=[&](bool candidate){double best=1e99;uint64_t sink=0;in.resize(18000);for(auto&i:in)i=(uint16_t)rng();for(int round=0;round<5;round++){auto start=std::chrono::steady_clock::now();for(int i=0;i<3000;i++){a.clear();if(candidate)tj::platform::AppendRebasedIndices(a,in,147);else oldAppend(a,in,147);sink+=a[300];}best=std::min(best,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());}assert(sink);return best;};double o=bench(false),n=bench(true);
 std::cout<<"{\"passed\":true,\"differential_cases\":"<<checks<<",\"host_stress_baseline_ms\":"<<o<<",\"host_stress_candidate_ms\":"<<n<<",\"reference_count_per_round\":54000000,\"switch_fps_measured\":false}"<<std::endl;}
