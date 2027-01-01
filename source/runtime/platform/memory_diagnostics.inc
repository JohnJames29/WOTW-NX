// Included at the guest allocator boundary. No per-frame allocation or SD I/O.
static uint32_t gMemoryEpoch=0,gLastAllocationFailureSwap=~0u;
static bool gAllocationFailurePending=false;
static const char* gAllocationFailurePool="none";
static uint64_t gBadFreeLogs=0;
static uint32_t allocationOwner(const CpuState& s){
    uint32_t owner=0,frame=s.r[EBP];guestRead(s.r[ESP],&owner,4);
    // Frame links are optional. Never fault while collecting diagnostic context.
    for(unsigned i=0;i<8;++i){
        if(frame<s.r[ESP]||uint64_t(frame)-s.r[ESP]>65536||frame<GuestBase()||
           uint64_t(frame)-GuestBase()+8>GuestSize())break;
        uint32_t link=0,ret=0;const auto*p=static_cast<const uint8_t*>(GuestHostBase())+frame-GuestBase();
        std::memcpy(&link,p,4);std::memcpy(&ret,p+4,4);
        if(ret>=0x10000&&ret<0xEE000){owner=ret;if(ret<0x70000)break;}
        if(link<=frame)break;frame=link;
    }
    return owner;
}
static void reportMemoryPool(const tj::platform::RangeAllocator& pool,const char* tag,const char* phase,bool owners=false){
    const auto m=pool.StatsNow();const uint64_t fragmentation=m.totalFree?1000-m.largestFree*1000ull/m.totalFree:0;
    static std::array<uint64_t,2> priorBytes{},priorLive{},priorAlloc{},priorFree{};const unsigned i=&pool==&gContig?0:1;
    std::printf("[memory] phase=%s epoch=%u pool=%s capacity=%llu allocatedPages=%llu requested=%llu peak=%llu live=%u totalFree=%llu largestFree=%u freeRegions=%u fragmentationPermille=%llu allocs=%llu frees=%llu failures=%llu badFrees=%llu deltaBytes=%lld deltaLive=%lld intervalAllocs=%llu intervalFrees=%llu\n",
        phase,gMemoryEpoch,tag,(unsigned long long)m.capacity,(unsigned long long)m.allocated,(unsigned long long)m.requested,(unsigned long long)m.peak,m.live,(unsigned long long)m.totalFree,m.largestFree,m.freeRegions,
        (unsigned long long)fragmentation,(unsigned long long)m.allocations,(unsigned long long)m.frees,(unsigned long long)m.failures,(unsigned long long)m.invalidFrees,
        (long long)m.allocated-(long long)priorBytes[i],(long long)m.live-(long long)priorLive[i],(unsigned long long)(m.allocations-priorAlloc[i]),(unsigned long long)(m.frees-priorFree[i]));
    priorBytes[i]=m.allocated;priorLive[i]=m.live;priorAlloc[i]=m.allocations;priorFree[i]=m.frees;
    if(!owners)return;
    struct Owner{uint32_t va=0,count=0,oldest=~0u;uint64_t bytes=0;};std::array<Owner,64> rows{};unsigned used=0;uint64_t otherBytes=0;
    for(size_t n=0;n<pool.count();++n){const auto&a=pool.allocation(n);unsigned at=0;while(at<used&&rows[at].va!=a.owner)++at;
        if(at==used){if(used==rows.size()){otherBytes+=a.size;continue;}rows[used++].va=a.owner;}
        auto&r=rows[at];++r.count;r.bytes+=a.size;r.oldest=std::min(r.oldest,a.epoch);
    }
    std::sort(rows.begin(),rows.begin()+used,[](const Owner&a,const Owner&b){return a.bytes>b.bytes;});
    for(unsigned n=0;n<std::min(used,8u);++n){const auto&r=rows[n];std::printf("[memory-owner] pool=%s caller=%08X bytes=%llu live=%u oldestEpoch=%u\n",tag,r.va,(unsigned long long)r.bytes,r.count,r.oldest);}
    if(otherBytes)std::printf("[memory-owner] pool=%s otherBytes=%llu boundedOwnerRows=64\n",tag,(unsigned long long)otherBytes);
}
static void reportMemory(const char* phase,bool owners=false){
    const struct mallinfo host=mallinfo(); // v0.90: host heap (renderer, JIT tables, caches)
    std::printf("[memory-backing] phase=%s reserved=%u mapped=%u portPush=%u portLock=%u scratchChargedToGamePool=0 hostHeapInUseKiB=%u hostHeapArenaKiB=%u\n",phase,kGuestSize,GuestSize(),tj::platform::BridgeMemory::PushBytes,tj::platform::BridgeMemory::LockBytes,(unsigned)(host.uordblks>>10),(unsigned)(host.arena>>10));
    reportMemoryPool(gContig,"contig",phase,owners);reportMemoryPool(gHeap,"heap",phase,owners);
    std::printf("[memory-virtual] phase=%s reserved=%llu committed=%llu hostBackingUnchanged=1\n",phase,(unsigned long long)gVirtualMemory.reservedBytes(),(unsigned long long)gVirtualMemory.committedBytes());
}
uint32_t allocRange(tj::platform::RangeAllocator& pool,uint32_t bytes,uint32_t align,const char* tag,uint32_t owner=0xF1000000u){
    const uint32_t addr=pool.allocate(bytes,align,owner,gMemoryEpoch);
    if(!addr){
        gAllocationFailurePending=true;gLastAllocationFailureSwap=gSwapCount;gAllocationFailurePool=tag;
        std::printf("[alloc:%s] failed bytes=%u align=%u caller=%08X reason=%s epoch=%u swaps=%u\n",tag,bytes,align,owner,tj::platform::RangeAllocator::FailureName(pool.StatsNow().failure),gMemoryEpoch,gSwapCount);
        reportMemory("allocation-failure",true);return 0;
    }
    ++gGuestDataEpoch;
    const uint32_t size=pool.size(addr);void*p=GuestPtrRaw(addr,size);
    if(GuestMemoryFaultPending()){pool.release(addr);return 0;}
    std::memset(p,0,size);EngineInvalidateCode(addr,size);
    if(gAllocationFailurePending&&std::strcmp(tag,gAllocationFailurePool)==0)gAllocationFailurePending=false;
    return addr;
}
uint32_t allocContig(uint32_t b,uint32_t a=4096){return allocRange(gContig,b,a,"contig");}
uint32_t allocHeap(uint32_t b,uint32_t a=16){return allocRange(gHeap,b,a,"heap");}
uint32_t allocSize(uint32_t a){a=GuestCanonicalAddress(a);uint32_t n=gContig.size(a);return n?n:gHeap.size(a);}
bool freeAlloc(uint32_t a){
    if(!a)return true;a=GuestCanonicalAddress(a);
    auto*pool=gContig.owns(a)?&gContig:gHeap.owns(a)?&gHeap:nullptr;
    const uint32_t bytes=pool?pool->size(a):0;++gGuestDataEpoch;
    if(!pool||!pool->release(a)){if(gBadFreeLogs++<8)std::printf("[memory-invalid-free] address=%08X ownedPool=%u exactBaseRequired=1\n",a,pool!=nullptr);reportMemory("invalid-free",true);return false;}
    EngineInvalidateCode(a,bytes);return true;
}
