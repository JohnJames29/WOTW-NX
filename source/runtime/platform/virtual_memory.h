#pragma once
#include "range_allocator.h"
namespace tj::platform {
// Nt decommit changes page state, not reservation ownership. Releasing the
// whole range on MEM_DECOMMIT let a later heap overlap still-live guest memory.
class VirtualMemory {
public:
    static constexpr uint32_t Success=0,Invalid=0xC000000D,NoMemory=0xC0000017,Conflict=0xC0000018;
    struct Result {uint32_t status,base,size;};
    using Zero=bool(*)(uint32_t,uint32_t);
private:
    struct Region {uint32_t base=0,size=0;};
    std::array<Region,RangeAllocator::MaxPages/16> regions_{};
    std::array<uint8_t,RangeAllocator::MaxPages/8> committed_{};
    RangeAllocator& pool_;uint32_t poolBase_;uint64_t committedBytes_=0;
    Region* find(uint32_t base,uint64_t end){for(auto&r:regions_)if(r.base&&base>=r.base&&end<=uint64_t(r.base)+r.size)return &r;return nullptr;}
    bool page(uint32_t va)const{const auto p=(va-poolBase_)/4096;return (committed_[p/8]>>(p%8))&1;}
    void page(uint32_t va,bool value){const auto p=(va-poolBase_)/4096;auto&b=committed_[p/8];
        if(value)b|=uint8_t(1u<<(p%8));else b&=uint8_t(~(1u<<(p%8)));}
public:
    VirtualMemory(RangeAllocator&pool,uint32_t base):pool_(pool),poolBase_(base){}
    void Reset(){regions_={};committed_={};committedBytes_=0;}
    uint64_t committedBytes()const{return committedBytes_;}
    uint64_t reservedBytes()const{uint64_t n=0;for(auto&r:regions_)n+=r.size;return n;}
    bool owns(uint32_t base)const{for(auto&r:regions_)if(r.base&&base>=r.base&&uint64_t(base)<uint64_t(r.base)+r.size)return true;return false;}
    Result allocate(uint32_t base,uint32_t bytes,uint32_t flags,uint32_t owner,uint32_t epoch,Zero zero){
        if(!bytes||!(flags&0x3000)||(flags&~0x00803000u))return {Invalid,base,bytes};
        const uint32_t offset=base&4095;const uint64_t rounded=(uint64_t(bytes)+offset+4095)&~4095ull;
        const uint32_t at=base&~4095u;
        if(rounded>0xffffffffull||uint64_t(at)+rounded>0x100000000ull)return {Invalid,base,bytes};
        const bool reserve=(flags&0x2000)||!base;Region* r=nullptr;
        if(reserve){
            if(base&&(base&65535))return {Conflict,base,bytes};
            for(auto&v:regions_)if(!v.base){r=&v;break;}
            if(!r)return {NoMemory,base,bytes};
            const uint32_t p=pool_.allocate(uint32_t(rounded),65536,owner,epoch,at,base?uint64_t(at)+rounded:0x100000000ull);
            if(!p)return {NoMemory,base,bytes};
            *r={p,uint32_t(rounded)};
        }else r=find(at,uint64_t(at)+rounded);
        if(!r)return {Conflict,base,bytes};
        const uint32_t start=reserve?r->base:at;
        if(flags&0x1000){
            for(uint64_t p=start;p<uint64_t(start)+rounded;p+=4096)if(!page(uint32_t(p))){
                if(!zero(uint32_t(p),4096)){
                    if(reserve){pool_.release(r->base);*r={};}return {Invalid,base,bytes};
                }
            }
            for(uint64_t p=start;p<uint64_t(start)+rounded;p+=4096)if(!page(uint32_t(p))){page(uint32_t(p),true);committedBytes_+=4096;}
        }
        return {Success,start,uint32_t(rounded)};
    }
    Result release(uint32_t base,uint32_t bytes,uint32_t flags,Zero zero){
        if(flags!=0x4000&&flags!=0x8000)return {Invalid,base,bytes};
        Region*r=find(base,uint64_t(base)+1);if(!r)return {Invalid,base,bytes};
        if(flags==0x8000&&(base!=r->base||bytes))return {Invalid,base,bytes};
        const uint32_t start=flags==0x8000?r->base:base&~4095u;
        const uint64_t size=flags==0x8000||(!bytes&&base==r->base)?r->size:(uint64_t(bytes)+(base&4095)+4095)&~4095ull;
        if(!size||uint64_t(start)+size>uint64_t(r->base)+r->size)return {Invalid,base,bytes};
        for(uint64_t p=start;p<uint64_t(start)+size;p+=4096)if(page(uint32_t(p))){
            if(!zero(uint32_t(p),4096))return {Invalid,base,bytes};
        }
        for(uint64_t p=start;p<uint64_t(start)+size;p+=4096)if(page(uint32_t(p))){page(uint32_t(p),false);committedBytes_-=4096;}
        if(flags==0x8000){pool_.release(r->base);*r={};return {Success,0,0};}
        return {Success,start,uint32_t(size)};
    }
};
}
