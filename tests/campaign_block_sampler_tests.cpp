#include <cassert>
#include <cstdint>
#include <cstdio>
#include "engine/block_sampler.h"
#include "engine/frame_ledger.h"
struct Clock {static inline uint64_t tick=0,reads=0;static uint64_t Read(){++reads;return tick;}};
using Sampler=tj::profiling::BasicBlockSampler<Clock>;
int main(){
 Sampler s;s.Configure(false);auto reads=Clock::reads;
 for(unsigned i=0;i<1000;++i)s.Boundary(0x11000,7,0);
 assert(Clock::reads==reads&&s.totals.starts==0&&!s.Pending());
 s.Configure(true);Clock::tick=100;s.Boundary(0x11000,7,10);
 assert(s.Pending()&&s.countdown==-1&&s.totals.clockReads==1);
 Clock::tick=300;s.Boundary(0x12000,99,60);
 assert(!s.Pending()&&s.totals.completed==1&&s.totals.clockReads==2);
 bool found=false;for(auto&b:s.buckets)if(b.eip){assert(b.eip==0x11000&&b.samples==1&&b.guestOps==7&&b.wallTicks==200&&b.nestedTicks==50);found=true;}assert(found);
 for(unsigned i=0;i<64;++i){s.Boundary(0x13000,3,0);s.CancelChain();}
 assert(s.totals.cancelled==64&&!s.Pending());
 // A ledger reset during an outstanding sample must be counted and omitted.
 s.Boundary(0x14000,3,100);Clock::tick+=20;s.Boundary(0x15000,4,0);
 assert(s.totals.invalidLedger==1);
 // Mid-chain snapshots retain the pending sample and identify cross-window cost.
 s.Boundary(0x16000,3,0);s.NextWindow();Clock::tick+=200;s.Boundary(0x17000,3,0);
 assert(s.totals.crossedWindows==1);
 // Deterministic jitter and ring safety under long operation.
 Sampler a,b;a.Configure(true,123);b.Configure(true,123);
 unsigned min=4096,max=0,changes=0,previous=a.countdown;uint64_t boundaries=0;
 for(unsigned i=0;i<1000000;++i){
  ++boundaries;++Clock::tick;
  if(--a.countdown<=0)a.Boundary(0x10000+((i%8192)*16),i%64+1,0);
  if(--b.countdown<=0)b.Boundary(0x10000+((i%8192)*16),i%64+1,0);
  assert(a.countdown==b.countdown);
  if(a.countdown>0){unsigned n=(unsigned)a.countdown;if(n>max)max=n;if(n<min)min=n;if(n!=previous)++changes;previous=n;}
 }
 assert(max<=3071&&max>=3000&&changes>10000&&a.totals.clockReads<boundaries/100);
 assert(a.totals.starts==b.totals.starts&&a.totals.completed==b.totals.completed&&a.totals.drops==b.totals.drops);
 a.CancelChain();assert(!a.Pending()&&a.totals.starts==a.totals.completed+a.totals.cancelled);
 // Fixed storage overflow never changes guest-facing state or allocates.
 tj::profiling::BasicBlockSampler<Clock,2> tiny;tiny.Configure(true);
 for(unsigned i=0;i<1000;++i){tiny.Boundary(0x20000+i*16,4,0);++Clock::tick;tiny.Boundary(0x20004,4,0);}
 assert(tiny.totals.completed==1000&&tiny.totals.drops==998);
 // Scalar ledger view equals completed non-native exclusive tick sums at seams.
 using namespace tj::timing;BasicLedger<Clock> l;Clock::tick=0;l.Begin(true);
 Clock::tick=2;auto parent=l.Enter(NativeJit);assert(l.CompletedNonNativeTicks()==2);
 Clock::tick=12;auto native=l.Enter(Host);Clock::tick=42;l.Leave(native);
 assert(l.CompletedNonNativeTicks()==32);
 Clock::tick=52;auto current=l.Checkpoint();assert(current.ticks[NativeJit]==20&&l.CompletedNonNativeTicks()==32);
 Clock::tick=62;l.Leave(parent);
 std::printf("{\"passed\":true,\"gate_boundaries\":%llu,\"timed_samples\":%llu,\"sample_clock_reads\":%llu,\"sampler_bytes\":%zu,\"calibration_scope\":\"deterministic clock only; physical timer and gate overhead unmeasured\"}\n",(unsigned long long)boundaries,(unsigned long long)a.totals.completed,(unsigned long long)a.totals.clockReads,sizeof a);
}
