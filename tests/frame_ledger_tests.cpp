#include "engine/frame_ledger.h"
#include "runtime/platform/config.h"
#include <cassert>
#include <cstdio>
#include <fstream>
using namespace tj::timing;
struct FakeClock { static inline uint64_t now=0,reads=0;static uint64_t Read(){++reads;return now;} };
int main(){
    BasicLedger<FakeClock> l;l.Begin(true);
    FakeClock::now=10;auto root=l.Enter(Dispatch);
    FakeClock::now=12;auto dispatch=l.Enter(NativeJit);
    FakeClock::now=20;auto jit=l.Enter(Host);
    FakeClock::now=23;auto host=l.Enter(Graphics);
    FakeClock::now=27;auto graphics=l.Enter(Wait);
    FakeClock::now=37;l.Leave(graphics);
    // Frame ends in a nested callback; its outer JIT has not returned.
    FakeClock::now=40;auto a=l.Checkpoint();
    assert(a.wall==40&&a.ticks[NativeJit]==8&&a.ticks[Wait]==10&&a.ticks[Graphics]==7);
    FakeClock::now=42;l.Leave(host);
    FakeClock::now=45;l.Leave(jit);
    FakeClock::now=55;auto b=l.Checkpoint();
    assert(b.wall==55&&b.ticks[NativeJit]-a.ticks[NativeJit]==10&&b.ticks[Host]-a.ticks[Host]==3);
    FakeClock::now=57;l.Leave(dispatch);FakeClock::now=60;l.Leave(root);
    uint64_t iterations=1000000;
    for(uint64_t i=0;i<iterations;++i){auto p=l.Enter(NativeJit);++FakeClock::now;auto q=l.Enter(FileIO);++FakeClock::now;l.Leave(q);++FakeClock::now;l.Leave(p);}
    auto end=l.Checkpoint();uint64_t sum=0;for(auto ticks:end.ticks)sum+=ticks;
    assert(sum==end.wall&&end.calls[NativeJit]==iterations+1&&end.ticks[FileIO]==iterations);
    assert(end.ticks[NativeJit]==20+2*iterations);
    auto reads=FakeClock::reads;l.Begin(false);auto inactive=l.Enter(Host);++FakeClock::now;l.Leave(inactive);
    assert(l.Checkpoint().wall==0&&FakeClock::reads==reads);
    {std::ofstream out("ledger-test.ini");out<<"phase_timing=0\nmath_counters=1\nprofile=0\nram_log=1\nrender_scale=50\n";}
    auto cfg=tj::platform::LoadConfig("ledger-test.ini");assert(!cfg.phaseTiming&&cfg.mathCounters&&!cfg.profile&&cfg.ramLog&&cfg.renderScale==50);
    {std::ofstream out("ledger-test.ini");out<<"phase_timing=2\nmath_counters=-1\n";}
    cfg=tj::platform::LoadConfig("ledger-test.ini");assert(cfg.phaseTiming&&!cfg.mathCounters&&cfg.ramLog);
    std::remove("ledger-test.ini");
    std::puts("{\"passed\":true,\"nested_frame_boundary_accounting\":true,\"extended_iterations\":1000000,\"disabled_has_no_clock_reads\":true,\"config_parsing\":true}");
}
