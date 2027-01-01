// r9 native region substrate. Included in x86_interp.cpp so flag/memory/x87
// semantics are shared with the oracle, while game control flow is compiled C++.
namespace {
struct NativeMemory { uint32_t base,size,fs; uint8_t* host; const bool* fault; };
inline const void* NativeRead(NativeMemory& m,uint32_t a,uint32_t size){
    Audit(a);
    const uint32_t off=a-m.base;
    if(a>=m.base && size<=m.size && off<=m.size-size) return m.host+off;
    return GuestPtrRawConst(a,size); // RAM aliases and the diagnostic fault latch
}
inline void* NativeWrite(NativeMemory& m,uint32_t a,uint32_t size){
    Audit(a); SmcBar(a); if(size>1)SmcBar(a+size-1);
    const uint32_t off=a-m.base;
    if(a>=m.base && size<=m.size && off<=m.size-size) return m.host+off;
    return GuestPtrRaw(a,size);
}
inline uint32_t NativeLd8(NativeMemory&m,uint32_t a){return *(const uint8_t*)NativeRead(m,a,1);}
inline uint32_t NativeLd16(NativeMemory&m,uint32_t a){uint16_t v;memcpy(&v,NativeRead(m,a,2),2);return v;}
inline uint32_t NativeLd32(NativeMemory&m,uint32_t a){uint32_t v;memcpy(&v,NativeRead(m,a,4),4);return v;}
inline void NativeSt8(NativeMemory&m,uint32_t a,uint32_t v){*(uint8_t*)NativeWrite(m,a,1)=(uint8_t)v;}
inline void NativeSt16(NativeMemory&m,uint32_t a,uint32_t v){uint16_t w=(uint16_t)v;memcpy(NativeWrite(m,a,2),&w,2);}
inline void NativeSt32(NativeMemory&m,uint32_t a,uint32_t v){memcpy(NativeWrite(m,a,4),&v,4);}
using NativeFn=uint32_t(*)(CpuState&,NativeMemory&,uint32_t);
struct NativeEntry {
    uint32_t va,end; uint64_t hash; NativeFn fn; const char* name;
    bool enabled; uint32_t gen1,gen2; uint64_t calls,instructions;
};
static uint32_t NativeInvoke(CpuState&s,uint32_t va,uint32_t budget);
#include "engine/native/generated_regions.inc"
constexpr size_t kNativeCount=sizeof(g_nativeEntries)/sizeof(g_nativeEntries[0]);
static NativeEntry* g_nativeLookup[1024]{};
static bool g_nativeOn=false;
static unsigned g_nativeDepth=0;
static uint64_t g_nativeCalls=0,g_nativeInstructions=0,g_nativeShort=0;
static uint32_t NativeHashSlot(uint32_t va){return ((va>>4)^(va>>13))&1023u;}
static NativeEntry* NativeLookup(uint32_t va){
    if(!g_nativeOn)return nullptr;
    uint32_t h=NativeHashSlot(va);
    for(unsigned i=0;i<1024;++i,h=(h+1)&1023u){
        NativeEntry*e=g_nativeLookup[h]; if(!e)return nullptr;
        if(e->va==va)return e;
    }
    return nullptr;
}
static bool NativeSignature(NativeEntry&e){
    if(e.va<g_smcLo || e.end>g_execHi || e.end<=e.va)return false;
    const uint8_t*p=GuestPtrConst<uint8_t>(e.va,e.end-e.va);
    if(GuestMemoryFaultPending())return false;
    uint64_t h=14695981039346656037ull;
    for(uint32_t i=0;i<e.end-e.va;++i)h=(h^p[i])*1099511628211ull;
    return h==e.hash;
}
static bool NativeFresh(NativeEntry&e){
    if(!e.enabled)return false;
    const uint32_t p=(e.va-g_smcLo)>>12,q=(e.end-1-g_smcLo)>>12;
    if(e.gen1==g_pageGen[p] && e.gen2==g_pageGen[q])return true;
    if(!NativeSignature(e)){
        e.enabled=false;
        printf("[native] disabled changed code %s VA=%08X\n",e.name,e.va);
        return false;
    }
    e.gen1=g_pageGen[p];e.gen2=g_pageGen[q];return true;
}
static uint32_t NativeInvoke(CpuState&s,uint32_t va,uint32_t budget){
    NativeEntry*e=NativeLookup(va);
    if(!e || !budget || g_nativeDepth>=32 || !NativeFresh(*e))return 0;
    NativeMemory m{GuestBase(),GuestSize(),g_fsBaseOverride?g_fsBaseOverride:HostFsFallback(),
                   (uint8_t*)GuestHostBase(),GuestMemoryFaultFlag()};
    ++g_nativeDepth; ++e->calls; ++g_nativeCalls;
    const uint32_t n=e->fn(s,m,budget);
    --g_nativeDepth;
    // Per-function inclusive count; global count is charged once at the outer seam.
    e->instructions+=n;
    return n;
}
} // namespace

void EngineNativeReset(){
    g_nativeOn=false;g_nativeActive=false;g_nativeDirty=false;g_nativeDepth=0;
    memset(g_nativeLookup,0,sizeof g_nativeLookup);
    g_nativeCalls=g_nativeInstructions=g_nativeShort=0;
    for(auto&e:g_nativeEntries){e.enabled=false;e.calls=e.instructions=0;}
}
void EngineNativeConfigure(bool on){
    // Can toggle at a dispatch boundary; no patched Xbox bytes need restoration.
    EngineNativeReset();
    if(!on){printf("[native] OFF; r8 compatibility execution retained\n");return;}
    unsigned bound=0;
    for(auto&e:g_nativeEntries){
        if(!NativeSignature(e))continue;
        e.enabled=true;
        const uint32_t p=(e.va-g_smcLo)>>12,q=(e.end-1-g_smcLo)>>12;
        TrackCodeRange(e.va,e.end-e.va);
        e.gen1=g_pageGen[p];e.gen2=g_pageGen[q];
        uint32_t h=NativeHashSlot(e.va);while(g_nativeLookup[h])h=(h+1)&1023u;
        g_nativeLookup[h]=&e;++bound;
    }
    g_nativeOn=bound!=0;
    printf("[native] verified %u/%zu retail regions; full-state bridge; slice=4096\n",bound,kNativeCount);
}
bool EngineNativeHasEntry(uint32_t va){NativeEntry*e=NativeLookup(va);return e&&NativeFresh(*e);}
uint32_t EngineNativeRun(CpuState&s,uint32_t budget){
    if(!g_nativeOn || !budget || GuestMemoryFaultPending())return 0;
    const bool oldActive=g_nativeActive;
    g_nativeActive=true;g_nativeDirty=false;
    const uint32_t n=NativeInvoke(s,s.eip,budget);
    g_nativeActive=oldActive;
    g_nativeInstructions+=n;
    if(n==budget && n)++g_nativeShort;
    return n;
}
void EngineNativeSnap(uint32_t frame){
    printf("[native] frame=%u calls=%llu retired=%llu slices=%llu enabled=%u\n",frame,
           (unsigned long long)g_nativeCalls,(unsigned long long)g_nativeInstructions,
           (unsigned long long)g_nativeShort,g_nativeOn);
    // Allocation-free top ten; inclusive counts rank useful caller regions.
    bool used[kNativeCount]{};
    for(unsigned n=0;n<10;++n){
        size_t best=kNativeCount;
        for(size_t i=0;i<kNativeCount;++i)if(!used[i]&&g_nativeEntries[i].calls &&
            (best==kNativeCount || g_nativeEntries[i].instructions>g_nativeEntries[best].instructions))best=i;
        if(best==kNativeCount)break;
        used[best]=true;const auto&e=g_nativeEntries[best];
        printf("[native-hot] %08X calls=%llu inclusive=%llu active=%u %s\n",e.va,
            (unsigned long long)e.calls,(unsigned long long)e.instructions,e.enabled,e.name);
    }
}
