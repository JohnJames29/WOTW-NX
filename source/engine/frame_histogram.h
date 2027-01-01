#pragma once
#include <cstdint>

namespace tj::timing {
// Swap-to-swap durations supplied by the existing timer. No new clock reads,
// allocations, formatting or IO per frame. Quantiles are conservative bin bounds.
class FrameHistogram {
    static constexpr unsigned Bins=512;
    uint32_t bins_[Bins+1]{};
    uint64_t hz_=0,quantum_=1,deadline_=0,count_=0,missed_=0,peak_=0;
public:
    void Clear(){for(auto&n:bins_)n=0;count_=missed_=peak_=0;}
    void Add(uint64_t ticks,uint64_t hz){
        if(!hz)return;
        if(hz!=hz_){Clear();hz_=hz;quantum_=hz/4000;if(!quantum_)quantum_=1;deadline_=hz/60;}
        uint64_t index=ticks/quantum_;if(index>Bins)index=Bins;
        ++bins_[index];++count_;if(ticks>deadline_)++missed_;if(ticks>peak_)peak_=ticks;
    }
    uint64_t Count()const{return count_;}
    uint64_t Over60Budget()const{return missed_;}
    uint64_t Overflow()const{return bins_[Bins];}
    uint64_t Quantum()const{return quantum_;}
    uint64_t QuantileUpperTicks(unsigned numerator,unsigned denominator=100)const{
        if(!count_||!numerator||!denominator||numerator>denominator)return 0;
        const uint64_t rank=(count_*numerator+denominator-1)/denominator;
        uint64_t seen=0;
        for(unsigned i=0;i<=Bins;++i){seen+=bins_[i];if(seen>=rank)return i==Bins?peak_:(i+1)*quantum_;}
        return peak_;
    }
};
}
