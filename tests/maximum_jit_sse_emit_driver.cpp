#include "engine/jit/jit_sse.h"
#include <cstring>
extern "C" __declspec(dllexport) unsigned emit_sse(unsigned op,unsigned mod,unsigned imm,
    uint64_t host,uint64_t guard,uint32_t size,uint32_t* out,unsigned cap){
    using namespace tj::engine::jit;using namespace a64;
    Asm a;a.Reset();auto slow=a.NewLabel(),done=a.NewLabel();
    PackedSseMemory memory{0x10000,size,6,host,guard};
    if(!EmitPackedSse(a,op,mod,imm,27,19,memory,slow))return 0;
    a.Put(MOVZ(0,0));a.Br(done);a.Bind(slow);a.Put(MOVZ(0,1));a.Bind(done);a.Put(RET());
    if(!a.Finish()||a.n>cap)return 0;
    std::memcpy(out,a.w,a.n*4);return a.n;
}
