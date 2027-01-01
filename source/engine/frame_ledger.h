#pragma once
#include <cstdint>
#if defined(__SWITCH__)
#include <switch.h>
#endif

// Main emulation thread only. Wall-clock ownership, not a CPU/GPU cycle profiler.
// A checkpoint charges the currently active segment without unwinding scopes:
// Swap can occur inside a host callback inside a still-running linked JIT chain.
namespace tj::timing {
enum Phase : unsigned { Runtime, Dispatch, NativeJit, Compile, Interpreter, Host,
    RenderPrep, Texture, Graphics, Present, Audio, FileIO, Wait, HostPoll,
    Diagnostics, Count };
struct SystemClock {
    static uint64_t Read() {
#if defined(__SWITCH__)
        return armGetSystemTick();
#else
        return 0; // Host tests inject a deterministic clock via BasicLedger.
#endif
    }
};
struct Snapshot {
    uint64_t wall=0, ticks[Count]{}, calls[Count]{}, clockReads=0;
};
template<class Clock> class BasicLedger {
    bool enabled_=false;
    Phase phase_=Runtime;
    uint64_t origin_=0,last_=0;
    Snapshot totals_{};
    void Charge(uint64_t now) { totals_.ticks[phase_]+=now-last_;last_=now; }
public:
    void Begin(bool enabled) {
        enabled_=enabled;phase_=Runtime;totals_={};
        if(enabled_)origin_=last_=Clock::Read();
    }
    bool Enabled() const { return enabled_; }
    // At a NativeJit boundary all nested scopes have completed. No timer read
    // or Snapshot copy is needed to obtain their accumulated exclusive time.
#if defined(__aarch64__)
    __attribute__((always_inline,target("general-regs-only")))
#endif
    uint64_t CompletedNonNativeTicks() const {
        return enabled_ ? last_-origin_-totals_.ticks[NativeJit] : 0;
    }
    Phase Enter(Phase next) {
        if(!enabled_)return Count;
        const auto parent=phase_;Charge(Clock::Read());++totals_.clockReads;
        ++totals_.calls[next];phase_=next;return parent;
    }
    void Leave(Phase parent) {
        if(parent==Count)return;
        Charge(Clock::Read());++totals_.clockReads;phase_=parent;
    }
    Snapshot Checkpoint() {
        if(enabled_) { Charge(Clock::Read());++totals_.clockReads;totals_.wall=last_-origin_; }
        return totals_;
    }
};
using Ledger=BasicLedger<SystemClock>;
inline Ledger phases;
// Chosen before any JIT compilation. Changing this requires restarting the app.
inline bool mathCounters=false;
class Scope {
    Phase parent_;
public:
    explicit Scope(Phase next):parent_(phases.Enter(next)){}
    ~Scope(){phases.Leave(parent_);}
    Scope(const Scope&)=delete;
    Scope& operator=(const Scope&)=delete;
};
// Detailed helper timing is sampled so 50k+ guest FP ops/frame do not require
// per-instruction timer reads. These estimates overlap NativeJit, not its sum.
struct Samples { uint64_t calls=0,samples=0,ticks=0; };
inline Samples x87Fallback,sseHelper;
class SampleScope {
    Samples& data_;uint64_t start_=0;bool sampled_;
public:
    explicit SampleScope(Samples& data):data_(data),sampled_(phases.Enabled()&&((++data.calls&63u)==1u)) {
        if(sampled_){++data_.samples;start_=SystemClock::Read();}
    }
    ~SampleScope(){if(sampled_)data_.ticks+=SystemClock::Read()-start_;}
};
}
