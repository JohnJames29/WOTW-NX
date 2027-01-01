#include "runtime/platform/pushbuffer_texture_memo.h"
#include "runtime/assets/texture_hash.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
static uint64_t calls=0,bytes=0;
__attribute__((noinline)) static uint32_t resolve(const std::vector<uint8_t>& data){
    ++calls;bytes+=data.size();return (uint32_t)(tj::assets::TextureContentHash(data.data(),data.size())|1u);
}
int main(){
    std::mt19937 rng(0x57504f4c);size_t checks=0;std::vector<uint8_t> data(65536);
    for(auto& b:data)b=(uint8_t)rng();
    // Each callback owns a fresh memo. Writes between callbacks and key changes
    // must be visible; no test assumes that a global frame epoch is sufficient.
    for(unsigned callback=0;callback<2000;++callback){
        data[callback%data.size()]^=(uint8_t)(1+callback%255);
        tj::platform::PushBufferTextureMemo memo;uint32_t previous[3]{},value=0;bool valid=false;
        for(unsigned draw=0;draw<32;++draw){
            uint32_t key[3]={0x10000u+(rng()%3)*64,0x1000u+(rng()%2)*256,rng()%2?0u:0x20000u};
            if(draw%3&&valid)for(unsigned j=0;j<3;++j)key[j]=previous[j];
            unsigned miss=0;bool hit=false;uint32_t got=memo.Get(key[0],key[1],key[2],[&](){++miss;return resolve(data);},&hit);
            bool expected=valid&&key[0]==previous[0]&&key[1]==previous[1]&&key[2]==previous[2];
            uint32_t want=expected?value:(uint32_t)(tj::assets::TextureContentHash(data.data(),data.size())|1u);
            assert(got==want&&hit==expected&&miss==!expected);
            for(unsigned j=0;j<3;++j)previous[j]=key[j];value=got;valid=true;++checks;
        }
    }
    {tj::platform::PushBufferTextureMemo memo;unsigned attempts=0;
     assert(memo.Get(1,2,3,[&](){++attempts;return 0u;})==0);
     assert(memo.Get(1,2,3,[&](){++attempts;return 17u;})==17&&attempts==2);checks+=2;}
    double times[2]{};uint64_t reads[2]{},hashed[2]{};volatile uint32_t sink=0;
    for(unsigned version=0;version<2;++version){calls=bytes=0;auto start=std::chrono::steady_clock::now();
        for(unsigned callback=0;callback<3000;++callback){tj::platform::PushBufferTextureMemo memo;
            data[callback%data.size()]^=1;
            for(unsigned draw=0;draw<16;++draw)sink^=version?memo.Get(1,2,3,[&](){return resolve(data);}):resolve(data);
        }
        times[version]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();reads[version]=calls;hashed[version]=bytes;
    }
    assert(reads[0]==48000&&reads[1]==3000);
    std::printf("{\"passed\":true,\"checks\":%zu,\"baseline_resolves\":%llu,\"candidate_resolves\":%llu,\"baseline_hash_bytes\":%llu,\"candidate_hash_bytes\":%llu,\"baseline_host_ms\":%.6f,\"candidate_host_ms\":%.6f,\"switch_performance_measured\":false}\n",checks,(unsigned long long)reads[0],(unsigned long long)reads[1],(unsigned long long)hashed[0],(unsigned long long)hashed[1],times[0],times[1]);
}
