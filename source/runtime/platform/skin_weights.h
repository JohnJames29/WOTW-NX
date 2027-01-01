#pragma once
#include <array>
#include <cstdint>
namespace tj::platform {
class SkinWeights {
    bool cached_=false;
    uint32_t flags_=0;
    static constexpr std::array<float,256> MakeTable(){std::array<float,256> result{};for(unsigned i=0;i<256;++i)result[i]=(float)i/255.0f;return result;}
public:
    explicit SkinWeights(bool enabled){
#if defined(__aarch64__)
        if(enabled){uint64_t fpcr;asm volatile("mrs %0,fpcr":"=r"(fpcr));cached_=(fpcr&((3ull<<22)|0x9F00ull))==0;}
#endif
    }
    inline float Get(uint8_t w) {
        if(cached_){static constexpr auto table=MakeTable();flags_|=(w&&w!=255)?16u:0u;return table[w];}
        return w/255.0f;
    }
    void Commit(){
#if defined(__aarch64__)
        if(flags_){uint64_t fpsr;asm volatile("mrs %0,fpsr":"=r"(fpsr));fpsr|=flags_;asm volatile("msr fpsr,%0"::"r"(fpsr):"memory");}
#endif
    }
};
}
