#include "runtime/platform/index_packets.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>

static void baseline(unsigned kind,std::vector<uint16_t>&out,const uint32_t*pay,size_t count){
    if(kind==0){for(size_t k=0;k<count&&out.size()+2<65536;++k){out.push_back((uint16_t)(pay[k]&0xFFFF));out.push_back((uint16_t)(pay[k]>>16));}}
    else if(kind==1){for(size_t k=0;k<count&&out.size()<65536;++k)out.push_back((uint16_t)pay[k]);}
    else{for(size_t k=0;k<count;++k){uint32_t first=pay[k]&0xFFFFFF,n=(pay[k]>>24)+1;for(uint32_t q=0;q<n&&out.size()<65536;++q)out.push_back((uint16_t)(first+q));}}
}
static void candidate(unsigned kind,std::vector<uint16_t>&out,const uint32_t*pay,size_t count){
    if(kind==0)tj::platform::AppendPackedIndices(out,pay,count);
    else if(kind==1)tj::platform::AppendSingleIndices(out,pay,count);
    else tj::platform::AppendRangeIndices(out,pay,count);
}
int main(){
    std::mt19937 rng(0x57544f57);std::vector<uint16_t>old,now;std::vector<uint32_t>pay(2047);size_t checks=0;
    for(unsigned trial=0;trial<12000;++trial){
        for(auto&v:pay)v=rng();
        const size_t boundary[]={0,1,2,65532,65533,65534,65535,65536,65537};
        size_t initial=trial<9?boundary[trial]:rng()%65538,count=trial%11==0?0:rng()%2048;
        for(unsigned kind=0;kind<3;++kind){old.resize(initial);for(auto&v:old)v=(uint16_t)rng();now=old;
            baseline(kind,old,pay.data(),count);candidate(kind,now,pay.data(),count);assert(old==now);++checks;
        }
    }
    double times[2]{};volatile uint64_t checksum=0;
    for(unsigned version=0;version<2;++version){auto start=std::chrono::steady_clock::now();
        for(unsigned frame=0;frame<20000;++frame){auto&out=version?now:old;out.clear();if(version)candidate(0,out,pay.data(),2047);else baseline(0,out,pay.data(),2047);checksum+=out[frame%out.size()];}
        times[version]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    }
    assert(checksum);
    std::printf("{\"passed\":true,\"checks\":%zu,\"baseline_host_ms\":%.6f,\"candidate_host_ms\":%.6f,\"switch_performance_measured\":false}\n",checks,times[0],times[1]);
}
