#pragma once
#include "unified_input.h"
#include "prompt_geometry.h"
#include "../assets/xmf_texture.h"
#include <array>
#include <cstring>
namespace tj::platform {
#include "unified_prompt_pixels.inc"
// Only exact public button payloads installed by v1.0 are recognized. No guest
// memory is changed; unknown art and every other texture retain the normal path.
inline int UnifiedPromptSource(const uint8_t* pixels,size_t bytes,int fmt,int w,int h){
    if(!pixels||fmt!=15||w!=32||h!=32||bytes<1024||bytes>1344)return -1;
    for(int i=0;i<5;++i)if(!std::memcmp(pixels,kUnifiedPromptPixels[i],bytes))return i;
    return -1;
}
inline int UnifiedPromptPhysical(const UnifiedInput& input,unsigned port,int original){
    if(original==4)return 4;
    if(original<0||original>3)return -1;
    const uint64_t b=input.Physical(port,static_cast<nxci::OrigButton>(original));
    return b==nxci::kSwA?0:b==nxci::kSwB?1:b==nxci::kSwX?2:b==nxci::kSwY?3:-1;
}
inline PromptShape UnifiedPromptShape(int physical){
    static const auto shapes=[](){std::array<PromptShape,5> a{};for(int i=0;i<5;++i){const auto t=tj::assets::DecodeDxtPixels(kUnifiedPromptPixels[i],1344,15,32,32);if(t.ok)a[i]=MeasurePrompt(t.rgba.data(),32,32);}return a;}();
    return physical>=0&&physical<5?shapes[physical]:PromptShape{};
}
}
