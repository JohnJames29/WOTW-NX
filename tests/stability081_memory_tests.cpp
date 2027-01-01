#include "../source/runtime/platform/range_allocator.h"
#include "../source/runtime/platform/bridge_memory.h"
#include "../source/runtime/platform/virtual_memory.h"
#include "../source/engine/guest_memory.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include <random>
using tj::platform::RangeAllocator;
using tj::platform::BridgeMemory;
using tj::platform::VirtualMemory;
static RangeAllocator pool(0x8000000,0xC000000),heap(0xC000000,0xFC00000);
static std::vector<uint8_t> heapBytes(60u<<20);
static unsigned zeroCalls=0,failZero=0;
static bool zero(uint32_t a,uint32_t bytes){
    if(failZero&&++zeroCalls==failZero)return false;
    assert(a>=0xC000000&&uint64_t(a-0xC000000)+bytes<=heapBytes.size());
    std::memset(heapBytes.data()+a-0xC000000,0,bytes);return true;
}
static void verify(){
    auto s=pool.StatsNow();assert(s.allocated+s.totalFree==s.capacity&&s.live==pool.count());
    std::vector<RangeAllocator::Allocation> live;
    for(size_t i=0;i<pool.count();++i)live.push_back(pool.allocation(i));
    std::sort(live.begin(),live.end(),[](auto&a,auto&b){return a.addr<b.addr;});
    uint64_t bytes=0;for(size_t i=0;i<live.size();++i){auto&a=live[i];bytes+=a.size;
        assert(a.addr%a.alignment==0&&pool.size(a.addr)==a.size&&pool.containing(a.addr,a.size));
        if(i)assert(uint64_t(live[i-1].addr)+live[i-1].size<=a.addr);
    }assert(bytes==s.allocated);
}
int main(){
    assert(BridgeMemory::Fits(0x165D0C0,0x10000,0xFFF0000));
    assert(!BridgeMemory::Fits(BridgeMemory::Begin+1,0x10000,0xFFF0000));
    assert(!BridgeMemory::Fits(0x165D0C0,0x10000,0x200000));
    assert(BridgeMemory::End<=0x8000000&&BridgeMemory::Lock==BridgeMemory::Begin+BridgeMemory::PushBytes);
    assert(!pool.allocate(0xffffffffu)&&pool.StatsNow().failure==RangeAllocator::Failure::Overflow);
    assert(!pool.allocate(4096,3)&&pool.StatsNow().failure==RangeAllocator::Failure::Alignment);
    const auto exact=pool.allocate(4096,4096,0x12345,2,0x9000000,0x9001000);assert(exact==0x9000000);
    assert(!pool.release(exact+1)&&pool.size(exact)==4096);assert(pool.release(exact)&&!pool.release(exact));verify();
    // Fill every page, free a checkerboard, then coalesce to a single full span.
    std::vector<uint32_t> pages;for(unsigned i=0;i<16384;++i){auto p=pool.allocate(1);assert(p);pages.push_back(p);}
    assert(!pool.allocate(1));for(unsigned i=0;i<pages.size();i+=2)assert(pool.release(pages[i]));
    assert(!pool.allocate(8192)&&pool.StatsNow().failure==RangeAllocator::Failure::Fragmentation);
    for(unsigned i=1;i<pages.size();i+=2)assert(pool.release(pages[i]));verify();assert(pool.StatsNow().largestFree==(64u<<20));
    // Mixed bounded lifetimes and alignments, not an implementation-mirroring
    // expected-address test: verify conservation, disjointness and reclamation.
    std::mt19937 rng(81);std::vector<uint32_t> live;
    for(unsigned n=0;n<100000;++n){
        if(live.size()>512||(!live.empty()&&rng()%2)){size_t at=rng()%live.size();assert(pool.release(live[at]));live[at]=live.back();live.pop_back();}
        else if(auto a=pool.allocate(1+rng()%262144,1u<<(rng()%17),0x80000+n%17,n/1000))live.push_back(a);
        if(n%1000==0)verify();
    }for(auto a:live)assert(pool.release(a));verify();
    // Capacity isolation proof. This is a deliberate allocation workload, not
    // a claimed reconstruction of all allocations in the physical session.
    auto bridge=pool.allocate(32u<<20);auto stage=pool.allocate(24u<<20);
    assert(bridge&&stage&&!pool.allocate(9613056));assert(pool.release(bridge));
    auto front=pool.allocate(9613056);assert(front);assert(pool.release(front)&&pool.release(stage));
    for(unsigned round=0;round<100;++round){
        std::vector<uint32_t> allocations;for(unsigned i=0;i<40;++i){auto a=pool.allocate(4096+(rng()%(512u<<10)),4096,0x79FF7,round);assert(a);allocations.push_back(a);}
        const auto a=pool.allocate(9613056,4096,0x79FF7,round);assert(a);allocations.push_back(a);
        std::shuffle(allocations.begin(),allocations.end(),rng);for(auto p:allocations)assert(pool.release(p));
        assert(pool.StatsNow().allocated==0&&pool.StatsNow().largestFree==(64u<<20));
    }
    VirtualMemory vm(heap,0xC000000);
    auto reserve=vm.allocate(0,1u<<20,0x2000,0x77879,0,zero);assert(!reserve.status&&vm.committedBytes()==0);
    auto commit=vm.allocate(reserve.base,16384,0x1000,0,0,zero);assert(!commit.status&&vm.committedBytes()==16384);
    heapBytes[reserve.base-0xC000000]=0xA5;
    assert(!vm.allocate(reserve.base,4096,0x1000,0,0,zero).status&&heapBytes[reserve.base-0xC000000]==0xA5);
    assert(!vm.release(reserve.base+4096,4096,0x4000,zero).status);
    assert(heap.size(reserve.base)==(1u<<20)&&vm.committedBytes()==12288);
    auto other=heap.allocate(1u<<20,65536);assert(other&&other>=reserve.base+(1u<<20));
    assert(vm.release(reserve.base+4096,0,0x8000,zero).status);
    assert(vm.release(reserve.base,4096,0x8000,zero).status);
    assert(!vm.release(reserve.base,0,0x8000,zero).status&&vm.committedBytes()==0);
    assert(heap.release(other));
    zeroCalls=0;failZero=2;auto failed=vm.allocate(0,16384,0x3000,0,0,zero);assert(failed.status&&heap.count()==0&&vm.reservedBytes()==0&&vm.committedBytes()==0);failZero=0;
    for(unsigned i=0;i<100;++i){auto r=vm.allocate(0,1u<<20,0x803000,0,i,zero);assert(!r.status);
        assert(!vm.release(r.base,0,0x4000,zero).status&&vm.reservedBytes()==(1u<<20)&&vm.committedBytes()==0);
        assert(!vm.release(r.base,0,0x8000,zero).status&&heap.count()==0);}
    std::vector<uint8_t> backing(0x10000);using namespace tj::engine;EngineSetGuestWindow(0x10000,backing.data(),backing.size());
    assert(GuestMemoryContains(0x10000,backing.size())&&GuestMemoryContains(0x80010000,4));
    assert(!GuestMemoryContains(0,4)&&!GuestMemoryContains(0x1FFFF,2)&&!GuestMemoryContains(0x10000,size_t(-1)));
    assert(GuestAddr(backing.data()+15)==0x1000F);int unrelated=0;GuestAddr(&unrelated);assert(GuestMemoryFaultPending());
    GuestMemoryClearFault();GuestPtrRaw(0,9613056);assert(GuestMemoryFaultPending()&&GuestMemoryFaultLength()==9613056);
    std::printf("{\"passed\":true,\"random_operations\":100000,\"allocator_endurance_cycles\":100,\"virtual_endurance_cycles\":100,\"full_page_census\":16384,\"virtual_decommit_preserves_reservation\":true,\"partial_commit_failure_rolled_back\":true,\"port_scratch_charged_to_game_pool\":false,\"physical_switch_tested\":false}\n");
}
