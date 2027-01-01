#pragma once
#include <cstdint>

// Optional diagnostic only. The production emitter omits the entire gate when
// disabled. No guest bytes or native pointers are recorded; fixed bounded RAM.
namespace tj::profiling {
#if defined(__aarch64__)
#define TJ_BLOCK_GPR_ONLY __attribute__((target("general-regs-only")))
#else
#define TJ_BLOCK_GPR_ONLY
#endif
template<class Clock, unsigned Slots=4096> class BasicBlockSampler {
public:
    struct Bucket {
        uint32_t eip=0, lastOps=0;
        uint64_t samples=0, guestOps=0, wallTicks=0, nestedTicks=0;
        uint64_t minTicks=0, maxTicks=0;
    };
    struct Totals {
        uint64_t starts=0, completed=0, cancelled=0, drops=0, clockReads=0;
        uint64_t invalidLedger=0, crossedWindows=0;
    } totals;
    // The emitted gate decrements this signed value at an actual block body.
    // Positive => skip; zero => start; negative => close at next actual body.
    int32_t countdown=0;
    bool enabled=false;
    uint32_t window=0;
    Bucket buckets[Slots]{};
private:
    uint32_t seed_=0, pendingEip_=0, pendingOps_=0, pendingWindow_=0;
    uint64_t start_=0, nested_=0;
    bool pending_=false;
    TJ_BLOCK_GPR_ONLY int32_t NextInterval() {
        seed_=seed_*1664525u+1013904223u;
        return int32_t(1024u+((seed_>>8)&2047u));
    }
    TJ_BLOCK_GPR_ONLY void Record(uint64_t elapsed,uint64_t nested) {
        const uint32_t slot=((pendingEip_>>4)*2654435761u)&(Slots-1);
        for(unsigned probe=0;probe<32;++probe){
            auto& b=buckets[(slot+probe)&(Slots-1)];
            if(!b.eip||b.eip==pendingEip_){
                b.eip=pendingEip_;b.lastOps=pendingOps_;++b.samples;
                b.guestOps+=pendingOps_;b.wallTicks+=elapsed;b.nestedTicks+=nested;
                if(b.samples==1||elapsed<b.minTicks)b.minTicks=elapsed;
                if(elapsed>b.maxTicks)b.maxTicks=elapsed;
                return;
            }
        }
        ++totals.drops;
    }
public:
    static_assert(Slots && !(Slots&(Slots-1)),"sampler slots must be a power of two");
    void Configure(bool on,uint32_t seed=0x574f5457u) {
        enabled=on;seed_=seed;totals={};window=0;pending_=false;
        for(auto& b:buckets)b={};
        countdown=NextInterval();
    }
    bool Pending()const{return pending_;}
    // Must be called only at a generated native body seam after its budget
    // check. Clock reads happen only on selected adjacent boundaries.
    TJ_BLOCK_GPR_ONLY void Boundary(uint32_t eip,uint32_t ops,uint64_t nonNativeTicks) {
        if(!enabled)return;
        if(pending_){
            const uint64_t now=Clock::Read();++totals.clockReads;
            const uint64_t elapsed=now-start_;
            const uint64_t nested=nonNativeTicks-nested_;
            if(nonNativeTicks<nested_||nested>elapsed)++totals.invalidLedger;
            else Record(elapsed,nested);
            ++totals.completed;
            if(window!=pendingWindow_)++totals.crossedWindows;
            pending_=false;countdown=NextInterval();
        }else{
            pendingEip_=eip;pendingOps_=ops;pendingWindow_=window;
            nested_=nonNativeTicks;pending_=true;countdown=-1;
            ++totals.starts;++totals.clockReads;
            start_=Clock::Read(); // Keep the start read after metadata setup.
        }
    }
    TJ_BLOCK_GPR_ONLY void CancelChain() {
        if(pending_){pending_=false;++totals.cancelled;countdown=NextInterval();}
    }
    void NextWindow(){++window;}
};
#undef TJ_BLOCK_GPR_ONLY
}
