#pragma once
#include "render_geometry.h"
#include <cstring>

namespace tj::platform {
namespace detail {
template<bool Indexed,bool Uv,bool Color,bool Scaled>
inline void DecodeStatic(RenderVertex* out,size_t count,const uint16_t* indices,uint32_t first,
                         const uint8_t* positions,uint32_t stride,const uint8_t* uvs,uint32_t uvStride,
                         const uint8_t* colors,uint32_t colorStride,float us,float vs) {
    for(size_t k=0;k<count;++k){
        const uint32_t index=Indexed?(uint32_t)indices[k]+first:first+(uint32_t)k;
        const float* p=(const float*)(positions+(size_t)index*stride);
        float u=0,v=0;if constexpr(Uv){const float* uv=(const float*)(uvs+(size_t)index*uvStride);u=uv[0];v=uv[1];if constexpr(Scaled){u*=us;v*=vs;}}
        uint32_t color=0xFFFFFFFFu;if constexpr(Color)std::memcpy(&color,colors+(size_t)index*colorStride,4);
        out[k]=MakeRenderVertex(p[0],p[1],p[2],1.0f,u,v,color);
    }
}
template<bool Indexed,bool Scaled>
inline void SelectStatic(RenderVertex* out,size_t count,const uint16_t* indices,uint32_t first,
                         const uint8_t* positions,uint32_t stride,const uint8_t* uvs,uint32_t uvStride,
                         const uint8_t* colors,uint32_t colorStride,float us,float vs) {
    if(uvs){
        if(colors)DecodeStatic<Indexed,true,true,Scaled>(out,count,indices,first,positions,stride,uvs,uvStride,colors,colorStride,us,vs);
        else DecodeStatic<Indexed,true,false,Scaled>(out,count,indices,first,positions,stride,uvs,uvStride,colors,colorStride,us,vs);
    }else{
        if(colors)DecodeStatic<Indexed,false,true,Scaled>(out,count,indices,first,positions,stride,uvs,uvStride,colors,colorStride,us,vs);
        else DecodeStatic<Indexed,false,false,Scaled>(out,count,indices,first,positions,stride,uvs,uvStride,colors,colorStride,us,vs);
    }
}
}
// Only for already-validated, unskinned non-particle vertices. Select invariant
// index/UV/color paths once per draw; results are never cached across draws.
inline void DecodeStaticGeometry(RenderVertex* out,size_t count,const uint16_t* indices,uint32_t first,
                                 const uint8_t* positions,uint32_t stride,const uint8_t* uvs,uint32_t uvStride,
                                 const uint8_t* colors,uint32_t colorStride,float us=1,float vs=1) {
    if(indices)detail::SelectStatic<true,true>(out,count,indices,first,positions,stride,uvs,uvStride,colors,colorStride,us,vs);
    else detail::SelectStatic<false,true>(out,count,indices,first,positions,stride,uvs,uvStride,colors,colorStride,us,vs);
}
// Pushbuffer UVs were copied without arithmetic in r25. Keep that path separate
// so signaling NaN payloads and signed zero remain exact as well.
inline void DecodeStaticGeometryUnscaled(RenderVertex* out,size_t count,const uint16_t* indices,uint32_t first,
                                         const uint8_t* positions,uint32_t stride,const uint8_t* uvs,uint32_t uvStride,
                                         const uint8_t* colors,uint32_t colorStride) {
    if(indices)detail::SelectStatic<true,false>(out,count,indices,first,positions,stride,uvs,uvStride,colors,colorStride,1,1);
    else detail::SelectStatic<false,false>(out,count,indices,first,positions,stride,uvs,uvStride,colors,colorStride,1,1);
}
}
