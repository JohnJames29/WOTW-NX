#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace tj::platform {
// This scratch map lives only for one draw. It never reuses animation, skinning,
// color or UV results from another draw/frame or relies on unchanged RAM.
class VertexReuse {
    uint16_t slots_[65536]{};
    bool full_=false;
    uint16_t last_=0;
public:
    uint16_t maxIndex=0;
    std::vector<uint16_t> source,reference;
    void Build(const uint16_t* indices,size_t count) {
        for(uint16_t index:source)slots_[index]=0;
        source.clear();reference.resize(count);maxIndex=0;full_=false;
        for(size_t k=0;k<count;++k) {
            const uint16_t index=indices[k];
            if(index>maxIndex)maxIndex=index;
            const uint16_t encoded=slots_[index];
            uint16_t slot=(uint16_t)(encoded-1);
            if(!encoded && (!full_||index!=last_)) {
                slot=(uint16_t)source.size();slots_[index]=(uint16_t)(slot+1);
                source.push_back(index);
                if(slot==0xFFFF){full_=true;last_=index;}
            }
            reference[k]=slot;
        }
    }
    // The caller already scanned this exact synchronous index span to validate
    // all vertex buffers. Reuse that maximum without changing the original Build.
    void Build(const uint16_t* indices,size_t count,uint16_t validatedMaxIndex) {
        for(uint16_t index:source)slots_[index]=0;
        source.clear();reference.resize(count);maxIndex=validatedMaxIndex;full_=false;
        for(size_t k=0;k<count;++k) {
            const uint16_t index=indices[k];
            const uint16_t encoded=slots_[index];
            uint16_t slot=(uint16_t)(encoded-1);
            if(!encoded && (!full_||index!=last_)) {
                slot=(uint16_t)source.size();slots_[index]=(uint16_t)(slot+1);
                source.push_back(index);
                if(slot==0xFFFF){full_=true;last_=index;}
            }
            reference[k]=slot;
        }
    }
    void Remap(std::vector<uint16_t>& triangles) const {
        for(auto& index:triangles) index=reference[index];
    }
};
}
