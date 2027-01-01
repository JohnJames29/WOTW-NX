#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#if defined(__aarch64__)
#include <arm_neon.h>
#endif
namespace tj::platform {
// v0.90: one pass over a 16-bit index list for both bounds (8 lanes at a time).
inline void IndexMinMax(const uint16_t* idx,size_t n,uint32_t* mnOut,uint32_t* mxOut){
    uint32_t mn=0xFFFF,mx=0;size_t k=0;
#if defined(__aarch64__)
    if(n>=16){
        uint16x8_t vmn=vdupq_n_u16(0xFFFF),vmx=vdupq_n_u16(0);
        for(;k+8<=n;k+=8){const uint16x8_t v=vld1q_u16(idx+k);vmn=vminq_u16(vmn,v);vmx=vmaxq_u16(vmx,v);}
        mn=vminvq_u16(vmn);mx=vmaxvq_u16(vmx);
    }
#endif
    for(;k<n;++k){const uint32_t v=idx[k];mn=v<mn?v:mn;mx=v>mx?v:mx;}
    *mnOut=mn;*mxOut=mx;
}
// NV2A packed words and the Switch are little endian. Expand exactly the same
// bounded index sequence as the push_back path, with one capacity check per packet.
inline void AppendPackedIndices(std::vector<uint16_t>& out,const uint32_t* words,size_t count) {
    if(out.size()>=65535)return;
    const size_t n=std::min(count,(65535-out.size())/2),at=out.size();
    out.resize(at+n*2);if(n)std::memcpy(out.data()+at,words,n*4);
}
inline void AppendSingleIndices(std::vector<uint16_t>& out,const uint32_t* words,size_t count) {
    if(out.size()>=65536)return;
    const size_t n=std::min(count,65536-out.size()),at=out.size();out.resize(at+n);
    for(size_t k=0;k<n;++k)out[at+k]=(uint16_t)words[k];
}
inline void AppendRangeIndices(std::vector<uint16_t>& out,const uint32_t* words,size_t count) {
    if(out.size()>=65536)return;
    const size_t left=65536-out.size();size_t n=0;
    for(size_t k=0;k<count&&n<left;++k)n+=std::min(left-n,(size_t)(words[k]>>24)+1);
    size_t at=out.size();out.resize(at+n);const size_t end=out.size();
    for(size_t k=0;k<count&&at<end;++k){
        const uint32_t first=words[k]&0xFFFFFFu;
        const size_t run=std::min(end-at,(size_t)(words[k]>>24)+1);
        for(size_t q=0;q<run;++q)out[at++]=(uint16_t)(first+q);
    }
}
}
