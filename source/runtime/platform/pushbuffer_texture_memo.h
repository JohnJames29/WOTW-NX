#pragma once
#include <cstdint>
namespace tj::platform {
// Stack-local to ONE synchronous pushbuffer callback, after its fixups. Guest
// execution cannot interleave and the parser/renderer only read texture bytes.
// Reuse consecutive identical requests only; never survives a callback, caches
// failure, or assumes that guest RAM stays unchanged between callbacks.
class PushBufferTextureMemo {
    uint32_t offset_=0,format_=0,palette_=0,texture_=0;
public:
    template<class Resolve>
    uint32_t Get(uint32_t offset,uint32_t format,uint32_t palette,Resolve resolve,bool* hit=nullptr){
        const bool found=texture_&&offset_==offset&&format_==format&&palette_==palette;
        if(hit)*hit=found;
        if(found)return texture_;
        offset_=offset;format_=format;palette_=palette;texture_=resolve();return texture_;
    }
};
}
