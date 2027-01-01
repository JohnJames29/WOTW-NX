#include <cassert>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include "../source/engine/jit/jit_arm64.h"
using namespace tj::engine::jit::a64;
int main(int argc,char**argv){
    assert(argc==2);FILE*out=std::fopen(argv[1],"wb");assert(out);
    const int32_t offsets[]={-8192,-17,-1,0,1,17,8191};unsigned n=0;
    for(unsigned bit=0;bit<64;++bit)for(unsigned rt=0;rt<32;++rt)
        for(int32_t off:offsets)for(bool nz:{false,true}){
            const uint32_t word=TBZ(rt,bit,off,nz);
            assert(std::fwrite(&word,4,1,out)==1);++n;
        }
    assert(std::fclose(out)==0);
    unsigned fixups=0;
    for(unsigned bit=0;bit<64;++bit)for(bool nz:{false,true}){
        for(int32_t off:offsets){
            // -8192 cannot occur inside an8192-word image: branch at8191
            // reaches at most slot0. Its raw encoding is checked against as.
            if(off==-8192)continue;
            Asm a;a.Reset();const auto label=a.NewLabel();
            const uint32_t at=off<0?-off:0;
            for(uint32_t i=0;i<at;++i)a.Put(NOP());
            a.Tb(30,bit,label,nz);a.lblPos[label]=at+off;assert(a.Finish());
            assert(a.w[at]==TBZ(30,bit,off,nz));++fixups;
        }
        for(int32_t off:{8192}){
            Asm a;a.Reset();const auto label=a.NewLabel();a.Tb(30,bit,label,nz);
            a.lblPos[label]=off;assert(!a.Finish());assert(a.badMask&Asm::BAD_BRANCH_RANGE);++fixups;
        }
    }
    Asm bad;bad.Reset();bad.Tb(0,64,bad.NewLabel());assert(bad.bad);
    Asm missing;missing.Reset();missing.Tb(0,0,missing.NewLabel());assert(!missing.Finish());
    std::printf("{\"encoder_words\":%u,\"relocation_cases\":%u,\"invalid_bit_and_unbound_rejected\":true}\n",n,fixups);
}
