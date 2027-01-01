#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

// Seed-zero integration implementation of Yann Collet's XXH64 algorithm:
// https://github.com/Cyan4973/xxHash/blob/dev/doc/xxhash_spec.md
// No reference implementation or external library is required at runtime.
namespace tj::assets {
namespace texture_hash_detail {
constexpr uint64_t p1=0x9E3779B185EBCA87ull,p2=0xC2B2AE3D27D4EB4Full;
constexpr uint64_t p3=0x165667B19E3779F9ull,p4=0x85EBCA77C2B2AE63ull,p5=0x27D4EB2F165667C5ull;
inline uint64_t rotate(uint64_t x,unsigned n){return (x<<n)|(x>>(64-n));}
inline uint64_t read64(const uint8_t* p){
    uint64_t word;std::memcpy(&word,p,8);
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    word=__builtin_bswap64(word);
#endif
    return word;
}
inline uint32_t read32(const uint8_t* p){
    uint32_t word;std::memcpy(&word,p,4);
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    word=__builtin_bswap32(word);
#endif
    return word;
}
inline uint64_t round(uint64_t acc,uint64_t word){return rotate(acc+word*p2,31)*p1;}
inline uint64_t merge(uint64_t hash,uint64_t lane){return (hash^round(0,lane))*p1+p4;}
}
inline uint64_t TextureContentHash(const uint8_t* p,size_t length){
    using namespace texture_hash_detail;
    size_t remaining=length;
    uint64_t hash=p5;
    if(remaining>=32){
        uint64_t a=p1+p2,b=p2,c=0,d=0-p1;
        do{
            a=round(a,read64(p));b=round(b,read64(p+8));
            c=round(c,read64(p+16));d=round(d,read64(p+24));
            p+=32;remaining-=32;
        }while(remaining>=32);
        hash=rotate(a,1)+rotate(b,7)+rotate(c,12)+rotate(d,18);
        hash=merge(merge(merge(merge(hash,a),b),c),d);
    }
    hash+=(uint64_t)length;
    while(remaining>=8){hash=rotate(hash^round(0,read64(p)),27)*p1+p4;p+=8;remaining-=8;}
    if(remaining>=4){hash=rotate(hash^((uint64_t)read32(p)*p1),23)*p2+p3;p+=4;remaining-=4;}
    while(remaining){hash=rotate(hash^((uint64_t)*p++*p5),11)*p1;--remaining;}
    hash^=hash>>33;hash*=p2;hash^=hash>>29;hash*=p3;return hash^(hash>>32);
}
}
