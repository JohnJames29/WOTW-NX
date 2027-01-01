#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace tj::platform {
// Xbox colors are already four UNORM8 channels. Keep them packed through CPU
// staging/upload; GLES converts them to the same [0,1] color inputs. No mesh,
// animation, transform or guest memory is retained between draws.
struct RenderVertex { float x,y,z,w,u,v;uint32_t rgba; };
static_assert(sizeof(RenderVertex)==28 && offsetof(RenderVertex,rgba)==24);
inline uint32_t ArgbToRgba(uint32_t c) {
    return (c&0xFF00FF00u)|((c>>16)&0xFFu)|((c&0xFFu)<<16);
}
inline RenderVertex MakeRenderVertex(float x,float y,float z,float w,float u,float v,uint32_t c) {
    return {x,y,z,w,u,v,ArgbToRgba(c)};
}

// Form triangles directly in unique-vertex space when a per-draw index map is
// present. This preserves winding, degenerates and primitive order, and removes
// the former second read/write pass over every generated triangle index.
inline int Triangulate(uint32_t prim,uint32_t n,std::vector<uint16_t>& out,const uint16_t* references=nullptr) {
    size_t size=0;
    switch(prim){
    case 5:size=(n/3)*3;break;
    case 6:case 9:size=n>=3?(size_t)(n-2)*3:0;break;
    case 8:size=(n/4)*6;break;
    default:size=n>=3?(size_t)(n-2)*3:0;break;
    }
    out.resize(size);size_t at=0;
    auto emit=[&](uint32_t a,uint32_t b,uint32_t c){
        if(references){out[at++]=references[a];out[at++]=references[b];out[at++]=references[c];}
        else{out[at++]=(uint16_t)a;out[at++]=(uint16_t)b;out[at++]=(uint16_t)c;}
    };
    switch(prim){
    case 5:for(uint32_t i=0;i+2<n;i+=3)emit(i,i+1,i+2);break;
    case 6:case 9:for(uint32_t i=0;i+2<n;++i){if(i&1)emit(i+1,i,i+2);else emit(i,i+1,i+2);}break;
    case 8:for(uint32_t q=0;q+3<n;q+=4){emit(q,q+1,q+2);emit(q,q+2,q+3);}break;
    default:for(uint32_t i=1;i+1<n;++i)emit(0,i,i+1);break;
    }
    return (int)out.size();
}
// The input is a separate, stable draw-index array. Grow once, then fill the
// final queued span. uint16 conversion preserves the previous per-index wrap.
inline void AppendRebasedIndices(std::vector<uint16_t>& out,const std::vector<uint16_t>& input,uint32_t base) {
    const size_t count=input.size();if(!count)return;
    const size_t first=out.size();out.resize(first+count);
    uint16_t* dst=out.data()+first;const uint16_t* src=input.data();
    for(size_t i=0;i<count;++i)dst[i]=(uint16_t)(base+src[i]);
}

}
