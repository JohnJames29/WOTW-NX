#include "runtime/platform/render_geometry.h"
#include "runtime/platform/vertex_reuse.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <random>

static void original(uint32_t prim,uint32_t n,std::vector<uint16_t>&ib){
    ib.clear();
    switch(prim){
    case 5:for(uint32_t i=0;i+2<n;i+=3){ib.push_back(i);ib.push_back(i+1);ib.push_back(i+2);}break;
    case 6:case 9:for(uint32_t i=0;i+2<n;++i){if(i&1){ib.push_back(i+1);ib.push_back(i);ib.push_back(i+2);}else{ib.push_back(i);ib.push_back(i+1);ib.push_back(i+2);}}break;
    case 8:for(uint32_t q=0;q+3<n;q+=4){ib.push_back(q);ib.push_back(q+1);ib.push_back(q+2);ib.push_back(q);ib.push_back(q+2);ib.push_back(q+3);}break;
    default:for(uint32_t i=1;i+1<n;++i){ib.push_back(0);ib.push_back(i);ib.push_back(i+1);}break;
    }
}
int main(){
    std::mt19937 rng(0x574f5457);tj::platform::VertexReuse map;std::vector<uint16_t>source,a,b,refs;
    size_t checks=0;
    for(unsigned n=0;n<=65536;n=n<128?n+1:n<1024?n+61:n<64000?n+997:65536){
        refs.resize(n);for(auto&x:refs)x=(uint16_t)rng();map.Build(refs.data(),refs.size());
        assert(map.maxIndex==(refs.empty()?0:*std::max_element(refs.begin(),refs.end())));
        for(size_t j=0;j<n;j++)assert(map.source[map.reference[j]]==refs[j]);
        for(unsigned prim=0;prim<16;prim++){
            original(prim,n,a);tj::platform::Triangulate(prim,n,b);assert(a==b);checks++;
            for(auto&i:a)i=map.reference[i];tj::platform::Triangulate(prim,n,b,map.reference.data());assert(a==b);checks++;
        }
        if(n==65536)break;
    }
    // All possible distinct 16-bit source indices, in both orders, then repeated.
    refs.resize(65536);for(unsigned i=0;i<65536;i++)refs[i]=(uint16_t)i;
    for(int pass=0;pass<4;pass++){if(pass&1)std::reverse(refs.begin(),refs.end());map.Build(refs.data(),refs.size());assert(map.source==refs);for(unsigned i=0;i<65536;i++)assert(map.reference[i]==i);checks++;}
    for(unsigned i=0;i<1000000;i++){
        uint32_t c=rng(),rgba=tj::platform::ArgbToRgba(c);
        assert((rgba&255)==((c>>16)&255));assert(((rgba>>8)&255)==((c>>8)&255));
        assert(((rgba>>16)&255)==(c&255));assert((rgba>>24)==(c>>24));checks++;
    }
    // Every channel endpoint and intermediate value normalizes to the same CPU float.
    for(unsigned i=0;i<256;i++)for(unsigned channel=0;channel<4;channel++){
        uint32_t c=i<<(channel*8),rgba=tj::platform::ArgbToRgba(c);
        const unsigned oldShift[4]={16,8,0,24};
        for(unsigned out=0;out<4;out++){
            float old=((c>>oldShift[out])&255)/255.0f,now=((rgba>>(out*8))&255)/255.0f;
            assert(memcmp(&old,&now,4)==0);
        }checks++;
    }
    std::printf("{\"passed\":true,\"checks\":%zu,\"max_references\":65536,\"vertex_bytes\":%zu}\n",checks,sizeof(tj::platform::RenderVertex));
}
