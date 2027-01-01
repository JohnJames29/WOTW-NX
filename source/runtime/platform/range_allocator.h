#pragma once
#include <cstdint>
#include <cstddef>
#include <array>
#include <algorithm>
namespace tj::platform {
// Game-thread-owned page allocator. Metadata is bounded by the maximum number
// of pages, so neither allocating nor freeing can fail in the host allocator.
class RangeAllocator {
public:
    static constexpr size_t MaxPages=16384;
    enum class Failure:uint32_t {None,Alignment,Overflow,Capacity,Fragmentation,Metadata};
    struct Allocation {uint32_t addr=0,size=0,requested=0,alignment=0,owner=0,epoch=0;};
    struct Stats {uint64_t capacity=0,allocated=0,requested=0,peak=0,allocations=0,frees=0,failures=0,invalidFrees=0;
        uint32_t live=0,freeRegions=0,largestFree=0;uint64_t totalFree=0;Failure failure=Failure::None;};
private:
    struct Span {uint32_t addr=0,size=0;};
    std::array<Span,MaxPages+1> free_{};
    std::array<Allocation,MaxPages> live_{};
    size_t freeCount_=0,liveCount_=0;
    Stats stats_{};
    uint32_t begin_=0,end_=0;
    uint32_t fail(Failure reason){stats_.failure=reason;++stats_.failures;return 0;}
public:
    RangeAllocator(uint32_t begin,uint32_t end){Reset(begin,end);}
    void Reset(uint32_t begin,uint32_t end){
        begin_=begin;end_=end;freeCount_=liveCount_=0;stats_={};
        if(begin&&!(begin&4095)&&!(end&4095)&&end>begin&&uint64_t(end)-begin<=MaxPages*4096ull){stats_.capacity=uint64_t(end)-begin;free_[freeCount_++]={begin,end-begin};}
    }
    uint32_t allocate(uint32_t bytes,uint32_t align=4096,uint32_t owner=0,uint32_t epoch=0,uint32_t minimum=0,uint64_t maximum=0x100000000ull){
        if(!align||(align&(align-1)))return fail(Failure::Alignment);
        const uint64_t rounded=(uint64_t(bytes?bytes:1)+4095)&~4095ull;
        if(rounded>0xffffffffull)return fail(Failure::Overflow);
        if(liveCount_==MaxPages)return fail(StatsNow().totalFree>=rounded?Failure::Metadata:Failure::Capacity);
        // Best fit preserves large regions for stage/front-end payloads. Free
        // spans remain sorted and coalesced; both alignment fragments are kept.
        size_t best=freeCount_;uint64_t waste=~0ull,start=0;
        for(size_t i=0;i<freeCount_;++i){const auto s=free_[i];
            const uint64_t a=(std::max(uint64_t(s.addr),uint64_t(minimum))+align-1)&~(uint64_t(align)-1);
            if(a+rounded>std::min(uint64_t(s.addr)+s.size,maximum))continue;
            if(s.size-rounded<waste){best=i;waste=s.size-rounded;start=a;}
        }
        if(best==freeCount_){auto s=StatsNow();return fail(s.totalFree>=rounded?Failure::Fragmentation:Failure::Capacity);}
        const Span old=free_[best];const uint64_t finish=start+rounded,limit=uint64_t(old.addr)+old.size;
        const bool before=start>old.addr,after=finish<limit;
        if(before&&after){
            if(freeCount_==free_.size())return fail(Failure::Metadata);
            std::move_backward(free_.begin()+best+1,free_.begin()+freeCount_,free_.begin()+freeCount_+1);
            free_[best]={old.addr,uint32_t(start-old.addr)};free_[best+1]={uint32_t(finish),uint32_t(limit-finish)};++freeCount_;
        }else if(before)free_[best]={old.addr,uint32_t(start-old.addr)};
        else if(after)free_[best]={uint32_t(finish),uint32_t(limit-finish)};
        else {std::move(free_.begin()+best+1,free_.begin()+freeCount_,free_.begin()+best);--freeCount_;}
        live_[liveCount_++]={uint32_t(start),uint32_t(rounded),bytes,align,owner,epoch};
        stats_.allocated+=rounded;stats_.requested+=bytes;stats_.peak=std::max(stats_.peak,stats_.allocated);
        ++stats_.allocations;stats_.failure=Failure::None;return uint32_t(start);
    }
    bool release(uint32_t addr){
        size_t i=0;for(;i<liveCount_;++i)if(live_[i].addr==addr)break;
        if(i==liveCount_){if(addr)++stats_.invalidFrees;return false;}
        const auto old=live_[i];live_[i]=live_[--liveCount_];
        stats_.allocated-=old.size;stats_.requested-=old.requested;++stats_.frees;
        size_t at=0;while(at<freeCount_&&free_[at].addr<addr)++at;
        std::move_backward(free_.begin()+at,free_.begin()+freeCount_,free_.begin()+freeCount_+1);
        free_[at]={addr,old.size};++freeCount_;
        if(at&&uint64_t(free_[at-1].addr)+free_[at-1].size==free_[at].addr){
            free_[at-1].size+=free_[at].size;std::move(free_.begin()+at+1,free_.begin()+freeCount_,free_.begin()+at);--freeCount_;--at;
        }
        if(at+1<freeCount_&&uint64_t(free_[at].addr)+free_[at].size==free_[at+1].addr){
            free_[at].size+=free_[at+1].size;std::move(free_.begin()+at+2,free_.begin()+freeCount_,free_.begin()+at+1);--freeCount_;
        }
        return true;
    }
    uint32_t size(uint32_t addr)const{for(size_t i=0;i<liveCount_;++i)if(live_[i].addr==addr)return live_[i].size;return 0;}
    const Allocation* containing(uint32_t addr,size_t bytes=1)const{
        for(size_t i=0;i<liveCount_;++i){const auto&s=live_[i];if(addr>=s.addr&&bytes<=s.size&&uint64_t(addr-s.addr)<=s.size-bytes)return &s;}return nullptr;
    }
    bool owns(uint32_t addr)const{return addr>=begin_&&addr<end_;}
    size_t count()const{return liveCount_;}
    const Allocation& allocation(size_t i)const{return live_[i];}
    Stats StatsNow()const{auto s=stats_;s.live=uint32_t(liveCount_);s.freeRegions=uint32_t(freeCount_);
        for(size_t i=0;i<freeCount_;++i){s.totalFree+=free_[i].size;s.largestFree=std::max(s.largestFree,free_[i].size);}return s;}
    static const char* FailureName(Failure f){switch(f){case Failure::None:return "none";case Failure::Alignment:return "invalid-alignment";
        case Failure::Overflow:return "size-overflow";case Failure::Capacity:return "capacity";case Failure::Fragmentation:return "fragmentation";default:return "metadata-capacity";}}
};
}
