#include <switch.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <cctype>
#include <ctime>
#include <cerrno>
#include <malloc.h>
#include <algorithm>
#include <vector>
#include <limits>
#include <string>
#include <unordered_map>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include "engine/engine.h"
#include "engine/frame_ledger.h"
#include "engine/engine_host.h"
#include "engine/x87_exact.h"
#include "engine/guest_memory.h"
#include "runtime/assets/xmf_texture.h"
#include "runtime/assets/texture_fixups.h"
#include "runtime/assets/texture_hash.h"
#include "runtime/platform/config.h"
#include "runtime/platform/controller_mapping.h"
#include "runtime/platform/gameplay_shoulders.h"
#include "runtime/platform/unified_input.h"
#include "runtime/platform/unified_prompts.h"
#include "runtime/platform/startup_sequence.h"
#include "runtime/platform/boot_progress.h"
#include "runtime/platform/title_prompt.h"
#include "runtime/platform/attract_input.h"
#include "runtime/platform/controller_slots.h"
#include "runtime/platform/profile_store.h"
#include "runtime/platform/host_menu.h"
#include "runtime/platform/difficulty_rules.h"
#include "runtime/platform/tournament.h"
#include "runtime/platform/tournament2.h"
#include "runtime/platform/tour_ui.h"
#include "runtime/platform/dxt_recolor.h"
#include "runtime/platform/saltynx_overlay.h"
#include "runtime/platform/clock_boost.h"
#include "runtime/platform/range_allocator.h"
#include "runtime/platform/bridge_memory.h"
#include "runtime/platform/virtual_memory.h"
#include "runtime/platform/asset_read_cache.h"
#include "runtime/platform/vertex_reuse.h"
#include "runtime/platform/render_geometry.h"
#include "runtime/platform/static_geometry.h"
#include "runtime/platform/skin_weights.h"
#include "engine/frame_histogram.h"
#include "runtime/platform/index_packets.h"
#include "runtime/platform/pushbuffer_texture_memo.h"
#include "runtime/platform/deferred_log.h"
#include "runtime/snd/switch_audio.h"
#include "runtime/gfx/dk_backend.h"

using namespace tj::engine;

#if defined(TJ_HARNESS)
extern "C" uint32_t harness_frame;
#endif
namespace {
tj::platform::Config gConfig;
tj::platform::UnifiedInput gUnifiedInput;
tj::platform::ClockBoost gClockBoost;
tj::platform::DeferredLog gGameplayLog;
static uint32_t gSwapCount=0;
// v0.90: guest data mutations that can replace texture bytes without a D3D call
// (file reads into guest memory, kernel allocation changes). Part of the texture
// trust epoch together with D3D Lock/Release.
static uint64_t gGuestDataEpoch=1;
alignas(64) static char gGameplayLogStorage[2u<<20];


constexpr uint32_t kEntryXorRetail = 0xA8FC57ABu;
constexpr uint32_t kThunkXorRetail = 0x5B6D40B6u;
constexpr uint32_t kMaxSections = 32;
constexpr uint32_t kGuestBase = 0x00010000u;
constexpr uint32_t kGuestEnd  = 0x10000000u;
constexpr uint32_t kGuestSize = kGuestEnd - kGuestBase;

constexpr uint32_t kContigBase = 0x08000000u;
constexpr uint32_t kContigEnd  = 0x0C000000u;
constexpr uint32_t kHeapBase   = 0x0C000000u;
constexpr uint32_t kHeapEnd    = 0x0FC00000u;
constexpr uint32_t kKernelVarsBase = 0x0FD00000u;
constexpr uint32_t kFakeFs     = 0x0FE00000u;
constexpr uint32_t kFakeThread = 0x0FE02000u;
constexpr uint32_t kStackTop   = 0x0FF00000u;
constexpr uint32_t kStop       = 0xF00D4000u;

constexpr int32_t STATUS_SUCCESS = 0;
constexpr int32_t STATUS_UNSUCCESSFUL = (int32_t)0xC0000001u;
constexpr int32_t STATUS_NO_MEMORY = (int32_t)0xC0000017u;
constexpr int32_t STATUS_INVALID_HANDLE = (int32_t)0xC0000008u;
constexpr int32_t STATUS_NO_SUCH_FILE = (int32_t)0xC000000Fu;
constexpr int32_t STATUS_OBJECT_NAME_NOT_FOUND = (int32_t)0xC0000034u;
constexpr int32_t STATUS_NO_MORE_FILES = (int32_t)0x80000006u;

struct XbeSection {
    char name[16]{};
    uint32_t flags{}, va{}, vsize{}, rawOff{}, rawSize{};
};
struct XbeInfo {
    uint32_t base{}, sizeOfHeaders{}, sizeOfImage{}, entry{}, kernelThunk{}, tlsDir{}, numSections{};
    XbeSection sections[kMaxSections]{};
};

uint32_t rd32(const uint8_t* d, size_t size, uint32_t off) {
    if (!d || off > size || size - off < 4) return 0;
    uint32_t v = 0; std::memcpy(&v, d + off, 4); return v;
}
bool readWholeFile(const char* path, uint8_t** outData, size_t* outSize) {
    FILE* f = std::fopen(path, "rb"); if (!f) return false;
    std::fseek(f, 0, SEEK_END); long n = std::ftell(f); std::fseek(f, 0, SEEK_SET);
    if (n <= 0) { std::fclose(f); return false; }
    auto* d = static_cast<uint8_t*>(std::malloc((size_t)n));
    if (!d) { std::fclose(f); return false; }
    size_t got = std::fread(d, 1, (size_t)n, f); std::fclose(f);
    if (got != (size_t)n) { std::free(d); return false; }
    *outData = d; *outSize = got; return true;
}
bool parseXbe(const uint8_t* d, size_t sz, XbeInfo* x) {
    if (!d || !x || sz < 0x184 || std::memcmp(d, "XBEH", 4) != 0) return false;
    x->base = rd32(d,sz,0x104); x->sizeOfHeaders = rd32(d,sz,0x108); x->sizeOfImage=rd32(d,sz,0x10C);
    x->numSections=rd32(d,sz,0x11C); uint32_t secHdr=rd32(d,sz,0x120);
    x->entry=rd32(d,sz,0x128)^kEntryXorRetail; x->tlsDir=rd32(d,sz,0x12C); x->kernelThunk=rd32(d,sz,0x158)^kThunkXorRetail;
    if (x->base != kGuestBase || !x->sizeOfImage || x->numSections > kMaxSections || secHdr < x->base) return false;
    uint64_t table=(uint64_t)secHdr-x->base; if (table+(uint64_t)x->numSections*0x38 > sz) return false;
    for (uint32_t i=0;i<x->numSections;++i) {
        uint32_t o=(uint32_t)(table+i*0x38u); auto& s=x->sections[i];
        s.flags=rd32(d,sz,o); s.va=rd32(d,sz,o+4); s.vsize=rd32(d,sz,o+8); s.rawOff=rd32(d,sz,o+0xC); s.rawSize=rd32(d,sz,o+0x10);
        uint32_t nameVa=rd32(d,sz,o+0x14); if (nameVa>=x->base) {
            uint64_t no=(uint64_t)nameVa-x->base; if (no<sz) {
                size_t j=0; while(j+1<sizeof(s.name)&&no+j<sz&&d[no+j]) { s.name[j]=(char)d[no+j]; ++j; } s.name[j]=0;
            }
        }
    }
    return true;
}
bool loadImage(const uint8_t* file, size_t fileSize, const XbeInfo& x, uint8_t* host) {
    if(!tj::platform::BridgeMemory::Fits(uint32_t(std::min<uint64_t>(uint64_t(x.base)+x.sizeOfImage,0xffffffffull)),kGuestBase,kGuestSize))return false;
    uint32_t hdr=std::min(x.sizeOfHeaders,x.sizeOfImage); if (hdr>fileSize) return false;
    std::memcpy(host + (x.base-kGuestBase), file, hdr);
    for (uint32_t i=0;i<x.numSections;++i) {
        const auto& s=x.sections[i]; if (!s.vsize) continue;
        if (s.va<kGuestBase || (uint64_t)s.va+s.vsize>tj::platform::BridgeMemory::Begin) return false;
        uint32_t copy=std::min(s.rawSize,s.vsize); if ((uint64_t)s.rawOff+copy>fileSize) return false;
        uint8_t* dst=host+(s.va-kGuestBase); if(copy) std::memcpy(dst,file+s.rawOff,copy); if(copy<s.vsize) std::memset(dst+copy,0,s.vsize-copy);
    }
    return true;
}

static char gAppDir[768] = "sdmc:/switch/wotw_nx";
static char gAssetRoot[768] = "sdmc:/switch/wotw_nx/game";
static char gSaveRoot[768] = "sdmc:/switch/wotw_nx/_SAVES";
static tj::platform::ProfileStore gProfiles;
static bool gProfilesReady=false,gProfileChosen=false,gPs2Layout=false,gHostMenuOpen=false;
static unsigned gDifficulty=1;

void derivePaths(int argc, char** argv, char* xbe, size_t cap) {
    if (argc > 0 && argv && argv[0] && argv[0][0]) {
        std::snprintf(gAppDir, sizeof(gAppDir), "%s", argv[0]);
        char* slash = std::strrchr(gAppDir, '/');
        if (slash) *slash = 0;
    }
    std::snprintf(gAssetRoot, sizeof(gAssetRoot), "%s/game", gAppDir);
    std::snprintf(gSaveRoot, sizeof(gSaveRoot), "%s/_SAVES", gAppDir);
    mkdir(gSaveRoot, 0777);
    std::snprintf(xbe, cap, "%s/default.xbe", gAppDir);
}

bool fileExists(const char* p) {
    FILE* f = std::fopen(p, "rb"); if (!f) return false; std::fclose(f); return true;
}

// Keep the original log until its previous-launch copy has been written.
// Standard I/O refreshes the one previous log on every boot.
static bool retainPreviousLog(const char* current,const char* previous){
    FILE* in=std::fopen(current,"rb");if(!in)return errno==ENOENT;
    FILE* out=std::fopen(previous,"wb");if(!out){std::fclose(in);return false;}
    char buffer[16384];size_t n=0;bool ok=true;
    while((n=std::fread(buffer,1,sizeof buffer,in))!=0)if(std::fwrite(buffer,1,n,out)!=n){ok=false;break;}
    if(std::ferror(in))ok=false;
    if(std::fclose(out)!=0)ok=false;std::fclose(in);return ok;
}

bool startsI(const char* s, const char* pre) {
    while (*pre) {
        if (!*s) return false;
        if (std::tolower((unsigned char)*s) != std::tolower((unsigned char)*pre)) return false;
        ++s; ++pre;
    }
    return true;
}

bool matchPattern(const char* pattern,const char* name){
    const char* star=nullptr;const char* retry=nullptr;
    while(*name){if(*pattern=='?'||std::tolower((unsigned char)*pattern)==std::tolower((unsigned char)*name)){++pattern;++name;}else if(*pattern=='*'){star=pattern++;retry=name;}else if(star){pattern=star+1;name=++retry;}else return false;}
    while(*pattern=='*')++pattern;return !*pattern;
}

void normalizePath(char* s) {
    for (; *s; ++s) if (*s == '\\') *s = '/';
}

bool mapXboxPath(const char* nt,char* out,size_t cap){
    char name[512];std::snprintf(name,sizeof(name),"%s",nt?nt:"");normalizePath(name);
    const char* p=name;bool save=false;
    const char* saves[]={"/?" "?/T:/","/?" "?/U:/","T:/","U:/","/Device/Harddisk0/partition1/"};
    for(auto prefix:saves)if(startsI(p,prefix)){p+=std::strlen(prefix);save=true;break;}
    if(save&&!gProfileChosen)return false; // No shared/legacy writes before selection.
    if(!save){const char* assets[]={"/Device/CdRom0/","/?" "?/D:/","D:/","Z:/"};for(auto prefix:assets)if(startsI(p,prefix)){p+=std::strlen(prefix);break;}}
    std::vector<std::string> parts;
    while(*p){while(*p=='/')++p;const char* begin=p;while(*p&&*p!='/')++p;if(p==begin)continue;
        std::string part(begin,p);if(part==".")continue;if(part==".."){if(parts.empty())return false;parts.pop_back();}else if(part.find(':')!=std::string::npos)return false;else parts.push_back(part);}
    std::string result=save?gSaveRoot:gAssetRoot;for(auto& part:parts){result+='/';result+=part;}
    if(result.size()>=cap)return false;std::memcpy(out,result.c_str(),result.size()+1);return true;
}

void mkdirParents(const char* path, bool includeLast) {
    char tmp[768]; std::snprintf(tmp,sizeof(tmp),"%s",path);
    if (!includeLast) {
        char* s = std::strrchr(tmp,'/');
        if (s) *s = 0;
    }
    for (char* p = tmp + 6; *p; ++p) {
        if (*p == '/') { char c=*p; *p=0; mkdir(tmp,0777); *p=c; }
    }
    mkdir(tmp,0777);
}

bool guestRead(uint32_t addr, void* out, size_t len) {
    const void* p = GuestPtrRawConst(addr, len);
    if (GuestMemoryFaultPending()) return false;
    std::memcpy(out,p,len); return true;
}
bool guestWrite(uint32_t addr, const void* in, size_t len) {
    void* p = GuestPtrRaw(addr, len);
    if (GuestMemoryFaultPending()) return false;
    std::memcpy(p,in,len);if(len)EngineInvalidateCode(addr,(uint32_t)len); return true;
}
bool guestCString(uint32_t addr, char* out, size_t cap) {
    if (!addr || !cap) return false;
    for (size_t i=0;i+1<cap;++i) {
        const char* p=GuestPtrConst<char>(addr+(uint32_t)i,1);
        if (GuestMemoryFaultPending()) return false;
        out[i]=*p; if(!out[i]) return true;
    }
    out[cap-1]=0; return true;
}
bool guestAnsiString(uint32_t ansiVa, char* out, size_t cap) {
    if (!ansiVa || cap<2) return false;
    uint16_t len=0; uint32_t buf=0;
    if(!guestRead(ansiVa,&len,2)||!guestRead(ansiVa+4,&buf,4)||!buf) return false;
    size_t n=std::min<size_t>(len,cap-1);
    if(!guestRead(buf,out,n)) return false;
    out[n]=0; return true;
}
bool guestObjectName(uint32_t objVa, char* out, size_t cap) {
    if (!objVa) return false;
    uint32_t ansi=0;
    if(!guestRead(objVa+4,&ansi,4)) return false;
    return guestAnsiString(ansi,out,cap);
}
void setIosb(uint32_t iosb, int32_t status, uint32_t info) {
    if(!iosb) return;
    guestWrite(iosb,&status,4); guestWrite(iosb+4,&info,4);
}

// -------------------------- guest allocators ---------------------------------
tj::platform::RangeAllocator gContig(kContigBase,kContigEnd),gHeap(kHeapBase,kHeapEnd);
tj::platform::VirtualMemory gVirtualMemory(gHeap,kHeapBase);
static bool zeroGuestPages(uint32_t base,uint32_t bytes){
    void*p=GuestPtrRaw(base,bytes);if(GuestMemoryFaultPending())return false;
    std::memset(p,0,bytes);EngineInvalidateCode(base,bytes);return true;
}
uint32_t alignUp32(uint32_t v,uint32_t a){
    if(a<4)a=4;if(a&(a-1))a=4096;
    uint64_t n=((uint64_t)v+a-1)&~((uint64_t)a-1);return n<=0xFFFFFFFFu?(uint32_t)n:0;
}
#include "runtime/platform/memory_diagnostics.inc"
__attribute__((noinline)) static bool initializeGuestAllocators(){
    // One startup boundary, also exercised by the production ARM64 fixture.
    if(gContig.count()||gHeap.count())return false;
    gContig.Reset(kContigBase,kContigEnd);gHeap.Reset(kHeapBase,kHeapEnd);
    gVirtualMemory.Reset();gMemoryEpoch=0;gAllocationFailurePending=false;return true;
}

// -------------------------- kernel vars --------------------------------------
struct KernelVarDef { uint32_t ord, addr, size; const char* name; };
static const KernelVarDef kKernelVars[] = {
    {16,kKernelVarsBase+0x0000,4,"ExEventObjectType"},{40,kKernelVarsBase+0x0010,4,"HalDiskCachePartitionCount"},
    {71,kKernelVarsBase+0x0020,4,"IoFileObjectType"},{156,kKernelVarsBase+0x0030,4,"KeTickCount"},
    {164,kKernelVarsBase+0x0040,4,"LaunchDataPage"},{322,kKernelVarsBase+0x0100,16,"XboxHardwareInfo"},
    {323,kKernelVarsBase+0x0120,16,"XboxHDKey"},{324,kKernelVarsBase+0x0140,8,"XboxKrnlVersion"},
    {325,kKernelVarsBase+0x0160,16,"XboxSignatureKey"},{326,kKernelVarsBase+0x0200,256,"XeImageFileName"},
    {354,kKernelVarsBase+0x0400,256,"XboxAlternateSignatureKeys"},{355,kKernelVarsBase+0x0500,284,"XePublicKeyData"},
    {356,kKernelVarsBase+0x0700,4,"HalBootSMCVideoMode"},{357,kKernelVarsBase+0x0710,4,"IdexChannelObject"},
};
const KernelVarDef* kernelVarForOrdinal(uint32_t ord){for(auto&v:kKernelVars)if(v.ord==ord)return &v;return nullptr;}

__attribute__((noinline)) bool initKernelVars(uint32_t thunkVa) {
    auto* block=GuestPtr<uint8_t>(kKernelVarsBase,0x1000); if(GuestMemoryFaultPending())return false; std::memset(block,0,0x1000);
    uint32_t two=2; guestWrite(kKernelVarsBase+0x10,&two,4);
    uint32_t ver[2]={(1u<<16), (5558u<<16)|1u}; guestWrite(kKernelVarsBase+0x140,ver,8);
    uint32_t patched=0;
    for(uint32_t i=0;i<256;++i){uint32_t*slot=GuestPtr<uint32_t>(thunkVa+i*4,4);if(!slot)return false;uint32_t raw=*slot;if(!raw)break;
        uint32_t ord=raw&0x7FFFFFFFu;if(const auto*v=kernelVarForOrdinal(ord)){*slot=v->addr;++patched;}}
    std::printf("[kernel] patched %u data import(s)\n",patched); return patched==14;
}
void updateTickCount(){
    uint64_t ticks=armGetSystemTick(); uint64_t freq=armGetSystemTickFreq();
    uint32_t ms=freq?(uint32_t)((ticks*1000ull)/freq):0;
    // v0.90: the kernel-variable page is host-owned data (never translated code), so
    // this per-escape store skips the generic guestWrite SMC invalidation call.
    static uint32_t* tick=nullptr;
    if(!tick){tick=GuestPtr<uint32_t>(kKernelVarsBase+0x30,4);if(GuestMemoryFaultPending()){tick=nullptr;guestWrite(kKernelVarsBase+0x30,&ms,4);return;}}
    std::memcpy(tick,&ms,4);
}
__attribute__((noinline)) bool initFakeKpcr(){
    auto* kpcr=GuestPtr<uint8_t>(kFakeFs,0x2000); auto*thr=GuestPtr<uint8_t>(kFakeThread,0x2000);
    if(GuestMemoryFaultPending())return false; std::memset(kpcr,0,0x2000);std::memset(thr,0,0x2000);
    guestWrite(kFakeFs+0x20,&kFakeThread,4); guestWrite(kFakeFs+0x28,&kFakeThread,4);
    return true;
}

// ---------------------------- host file handles ------------------------------
tj::platform::AssetReadCache gAssetReads;
uint64_t gFileOpenTicks=0,gFileReadTicks=0,gFileReadPeak=0,gFileOpens=0;

struct FileTimer {
    tj::timing::Scope filePhase{tj::timing::FileIO};
    uint64_t& total;uint64_t* peak;uint64_t start=armGetSystemTick();
    explicit FileTimer(uint64_t& sum,uint64_t* maximum=nullptr):total(sum),peak(maximum){}
    ~FileTimer(){const uint64_t elapsed=armGetSystemTick()-start;total+=elapsed;if(peak)*peak=std::max(*peak,elapsed);}
};
struct FileSlot { bool used=false, dir=false; uint64_t cacheId=0; FILE* fp=nullptr; DIR* dp=nullptr; int64_t pos=0; char path[768]{};char staging[900]{};bool writeFailed=false; tj::platform::AssetReadCache::Cursor readCursor; };
static void reportSlowRead(const FileSlot& file,uint64_t offset,size_t requested,size_t got,uint64_t ticks);
static unsigned startupReadBegin(uint32_t handle,uint32_t buffer,uint64_t offset,size_t length);
static void startupReadEnd(unsigned serial,int32_t status,size_t got);
FileSlot gFiles[128]{};
uint32_t allocFile(FILE*fp,const char*path,bool dir=false,DIR*dp=nullptr){
    for(uint32_t i=1;i<128;++i)if(!gFiles[i].used){gFiles[i].used=true;gFiles[i].dir=dir;gFiles[i].fp=fp;gFiles[i].dp=dp;gFiles[i].pos=0;
        std::snprintf(gFiles[i].path,sizeof(gFiles[i].path),"%s",path?path:""); return 0x50000000u|i;}return 0;
}
FileSlot* fileSlot(uint32_t h){if((h&0xFF000000u)!=0x50000000u)return nullptr;uint32_t i=h&0xFFu;return i<128&&gFiles[i].used?&gFiles[i]:nullptr;}
bool closeFileSlot(uint32_t h){auto*f=fileSlot(h);if(!f)return true;bool ok=!f->writeFailed;
    if(f->fp){if(f->staging[0])ok=std::fflush(f->fp)==0&&fsync(fileno(f->fp))==0&&ok;ok=std::fclose(f->fp)==0&&ok;}
    if(f->dp)ok=closedir(f->dp)==0&&ok;
    if(f->staging[0]){if(ok)ok=tj::platform::CommitStagedFile(f->path,f->staging);if(!ok){std::remove(f->staging);std::printf("[profiles] save transaction failed; previous committed file preserved\n");}}
    *f=FileSlot{};return ok;
}
__attribute__((noinline)) static void closeGuestFilesAtExit(){
    for(uint32_t i=1;i<128;++i)if(gFiles[i].used){
        // Only the game's explicit NtClose commits a save transaction. A halt
        // between separate NtWrite calls must not publish a partial save.
        if(gFiles[i].staging[0]){gFiles[i].writeFailed=true;std::printf("[profiles] abandoned unclosed save transaction; committed progress preserved\n");}
        closeFileSlot(0x50000000u|i);
    }
}

struct EventSlot { bool used=false, signaled=false; };
EventSlot gEvents[64]{};
uint32_t allocEvent(bool sig){for(uint32_t i=1;i<64;++i)if(!gEvents[i].used){gEvents[i]={true,sig};return 0x51000000u|i;}return 0;}
EventSlot* eventSlot(uint32_t h){if((h&0xFF000000u)!=0x51000000u)return nullptr;uint32_t i=h&0xFFu;return i<64&&gEvents[i].used?&gEvents[i]:nullptr;}

// ---------------------------- SHA-1 ------------------------------------------
struct Sha1Ctx { uint32_t state[5]; uint64_t bits; uint8_t buf[64]; uint32_t idx; };
uint32_t rol(uint32_t v,int n){return(v<<n)|(v>>(32-n));}
void shaBlock(uint32_t st[5],const uint8_t*p){
    uint32_t w[80];for(int i=0;i<16;++i)w[i]=((uint32_t)p[i*4]<<24)|((uint32_t)p[i*4+1]<<16)|((uint32_t)p[i*4+2]<<8)|p[i*4+3];
    for(int i=16;i<80;++i)w[i]=rol(w[i-3]^w[i-8]^w[i-14]^w[i-16],1);
    uint32_t a=st[0],b=st[1],c=st[2],d=st[3],e=st[4];
    for(int i=0;i<80;++i){uint32_t f,k;if(i<20){f=(b&c)|(~b&d);k=0x5A827999;}else if(i<40){f=b^c^d;k=0x6ED9EBA1;}
        else if(i<60){f=(b&c)|(b&d)|(c&d);k=0x8F1BBCDC;}else{f=b^c^d;k=0xCA62C1D6;}
        uint32_t t=rol(a,5)+f+e+k+w[i];e=d;d=c;c=rol(b,30);b=a;a=t;}
    st[0]+=a;st[1]+=b;st[2]+=c;st[3]+=d;st[4]+=e;
}
void shaInit(Sha1Ctx*c){c->state[0]=0x67452301;c->state[1]=0xEFCDAB89;c->state[2]=0x98BADCFE;c->state[3]=0x10325476;c->state[4]=0xC3D2E1F0;c->bits=0;c->idx=0;std::memset(c->buf,0,64);}
void shaUpdate(Sha1Ctx*c,const uint8_t*p,uint32_t n){c->bits+=(uint64_t)n*8;while(n){uint32_t take=64-c->idx;if(take>n)take=n;std::memcpy(c->buf+c->idx,p,take);c->idx+=take;p+=take;n-=take;if(c->idx==64){shaBlock(c->state,c->buf);c->idx=0;}}}
void shaFinal(Sha1Ctx*c,uint8_t out[20]){uint64_t bits=c->bits;uint8_t pad=0x80;shaUpdate(c,&pad,1);uint8_t z=0;while(c->idx!=56)shaUpdate(c,&z,1);uint8_t len[8];for(int i=0;i<8;++i)len[i]=(uint8_t)(bits>>(56-i*8));c->bits=bits;shaUpdate(c,len,8);for(int i=0;i<5;++i){out[i*4]=c->state[i]>>24;out[i*4+1]=c->state[i]>>16;out[i*4+2]=c->state[i]>>8;out[i*4+3]=c->state[i];}}

// ---------------------------- import table -----------------------------------
enum class KernelKind { Stub0, Stub1, Special };
struct KernelDef { uint32_t ord; const char* name; int argBytes; KernelKind kind; };
static const KernelDef kDefs[] = {
    {  1, "AvGetSavedDataAddress",   0, KernelKind::Special},
    {  2, "AvSendTVEncoderOption",  16, KernelKind::Special},
    {  3, "AvSetDisplayMode",  24, KernelKind::Special},
    {  4, "AvSetSavedDataAddress",   4, KernelKind::Special},
    {  5, "DbgBreakPoint",   0, KernelKind::Special},
    {  8, "DbgPrint",  -1, KernelKind::Special},
    { 15, "ExAllocatePoolWithTag",   8, KernelKind::Special},
    { 17, "ExFreePool",   4, KernelKind::Special},
    { 23, "ExQueryPoolBlockSize",   4, KernelKind::Special},
    { 24, "ExQueryNonVolatileSetting",  20, KernelKind::Special},
    { 44, "HalGetInterruptVector",   8, KernelKind::Stub0},
    { 46, "HalReadWritePCISpace",  24, KernelKind::Stub0},
    { 47, "HalRegisterShutdownNotification",   8, KernelKind::Stub0},
    { 49, "HalReturnToFirmware",   4, KernelKind::Stub0},
    { 67, "IoCreateSymbolicLink",   8, KernelKind::Stub0},
    { 69, "IoDeleteSymbolicLink",   4, KernelKind::Stub0},
    { 87, "IofCompleteRequest",   0, KernelKind::Stub0},
    { 95, "KeBugCheck",   4, KernelKind::Special},
    { 97, "KeCancelTimer",   4, KernelKind::Stub0},
    { 98, "KeConnectInterrupt",   4, KernelKind::Stub0},
    { 99, "KeDelayExecutionThread",  12, KernelKind::Special},
    {100, "KeDisconnectInterrupt",   4, KernelKind::Stub0},
    {107, "KeInitializeDpc",  12, KernelKind::Stub0},
    {109, "KeInitializeInterrupt",  28, KernelKind::Stub0},
    {113, "KeInitializeTimerEx",   8, KernelKind::Stub0},
    {119, "KeInsertQueueDpc",  12, KernelKind::Stub0},
    {128, "KeQuerySystemTime",   4, KernelKind::Special},
    {129, "KeRaiseIrqlToDpcLevel",   0, KernelKind::Stub0},
    {137, "KeRemoveQueueDpc",   4, KernelKind::Stub0},
    {139, "KeRestoreFloatingPointState",   4, KernelKind::Stub0},
    {142, "KeSaveFloatingPointState",   4, KernelKind::Stub0},
    {145, "KeSetEvent",  12, KernelKind::Stub0},
    {149, "KeSetTimer",  16, KernelKind::Stub0},
    {151, "KeStallExecutionProcessor",   4, KernelKind::Special},
    {153, "KeSynchronizeExecution",  12, KernelKind::Stub0},
    {159, "KeWaitForSingleObject",  20, KernelKind::Stub0},
    {160, "KfRaiseIrql",   0, KernelKind::Stub0},
    {161, "KfLowerIrql",   0, KernelKind::Stub0},
    {165, "MmAllocateContiguousMemory",   4, KernelKind::Special},
    {166, "MmAllocateContiguousMemoryEx",  20, KernelKind::Special},
    {168, "MmClaimGpuInstanceMemory",   8, KernelKind::Special},
    {171, "MmFreeContiguousMemory",   4, KernelKind::Special},
    {173, "MmGetPhysicalAddress",   4, KernelKind::Special},
    {175, "MmLockUnlockBufferPages",  12, KernelKind::Stub0},
    {176, "MmLockUnlockPhysicalPage",   8, KernelKind::Stub0},
    {178, "MmPersistContiguousMemory",  12, KernelKind::Stub0},
    {179, "MmQueryAddressProtect",   4, KernelKind::Special},
    {180, "MmQueryAllocationSize",   4, KernelKind::Special},
    {182, "MmSetAddressProtect",  12, KernelKind::Stub0},
    {184, "NtAllocateVirtualMemory",  20, KernelKind::Special},
    {187, "NtClose",   4, KernelKind::Special},
    {189, "NtCreateEvent",  16, KernelKind::Special},
    {190, "NtCreateFile",  36, KernelKind::Special},
    {196, "NtDeviceIoControlFile",  40, KernelKind::Stub0},
    {198, "NtFlushBuffersFile",   8, KernelKind::Special},
    {199, "NtFreeVirtualMemory",  12, KernelKind::Special},
    {200, "NtFsControlFile",  40, KernelKind::Stub0},
    {202, "NtOpenFile",  24, KernelKind::Special},
    {203, "NtOpenSymbolicLinkObject",   8, KernelKind::Stub0},
    {207, "NtQueryDirectoryFile",  40, KernelKind::Special},
    {211, "NtQueryInformationFile",  20, KernelKind::Special},
    {215, "NtQuerySymbolicLinkObject",  12, KernelKind::Stub0},
    {217, "NtQueryVirtualMemory",   8, KernelKind::Stub0},
    {218, "NtQueryVolumeInformationFile",  20, KernelKind::Special},
    {219, "NtReadFile",  32, KernelKind::Special},
    {225, "NtSetEvent",   8, KernelKind::Special},
    {226, "NtSetInformationFile",  20, KernelKind::Special},
    {233, "NtWaitForSingleObject",  12, KernelKind::Special},
    {234, "NtWaitForSingleObjectEx",  16, KernelKind::Stub0},
    {236, "NtWriteFile",  32, KernelKind::Special},
    {246, "ObReferenceObjectByHandle",  12, KernelKind::Stub0},
    {250, "ObfDereferenceObject",   0, KernelKind::Stub0},
    {255, "PsCreateSystemThreadEx",  40, KernelKind::Stub0},
    {258, "PsTerminateSystemThread",   4, KernelKind::Stub0},
    {269, "RtlCompareMemoryUlong",  12, KernelKind::Special},
    {277, "RtlEnterCriticalSection",   4, KernelKind::Stub0},
    {279, "RtlEqualString",  12, KernelKind::Special},
    {289, "RtlInitAnsiString",   8, KernelKind::Special},
    {291, "RtlInitializeCriticalSection",   4, KernelKind::Stub0},
    {294, "RtlLeaveCriticalSection",   4, KernelKind::Stub0},
    {301, "RtlNtStatusToDosError",   4, KernelKind::Special},
    {302, "RtlRaiseException",   4, KernelKind::Stub0},
    {312, "RtlUnwind",  16, KernelKind::Stub0},
    {327, "XeLoadSection",   4, KernelKind::Stub1},
    {328, "XeUnloadSection",   4, KernelKind::Stub1},
    {335, "XcSHAInit",   4, KernelKind::Special},
    {336, "XcSHAUpdate",  12, KernelKind::Special},
    {337, "XcSHAFinal",   8, KernelKind::Special},
    {340, "XcHMAC",  28, KernelKind::Special},
    {344, "XcVerifyPKCS1Signature",  12, KernelKind::Stub1},
    {360, "HalInitiateShutdown",   0, KernelKind::Stub0},
};
const KernelDef* findDef(uint32_t ord){for(auto&d:kDefs)if(d.ord==ord)return &d;return nullptr;}

// ---------------------------- call helpers -----------------------------------
bool arg(const CpuState&s,uint32_t i,uint32_t*out){const uint32_t*p=GuestPtrConst<uint32_t>(s.r[ESP]+4+i*4,4);if(GuestMemoryFaultPending())return false;*out=*p;return true;}
bool retStd(CpuState&s,uint32_t eax,uint32_t argBytes){const uint32_t*p=GuestPtrConst<uint32_t>(s.r[ESP],4);if(GuestMemoryFaultPending())return false;uint32_t r=*p;s.r[EAX]=eax;s.r[ESP]+=4+argBytes;s.eip=r;return true;}
bool retCdecl(CpuState&s,uint32_t eax){const uint32_t*p=GuestPtrConst<uint32_t>(s.r[ESP],4);if(GuestMemoryFaultPending())return false;s.r[EAX]=eax;s.r[ESP]+=4;s.eip=*p;return true;}

uint32_t gAvSavedData=0;
uint64_t gKernelCalls=0,gStubCalls=0,gFileCalls=0,gSpecialCalls=0;
uint32_t gLastOrd=0;

constexpr uint32_t kHookBase = 0xF1000000u;
bool platformEscape(CpuState& s);

// -------- file service helpers --------
int32_t ntCreateFileCommon(CpuState&s,bool openOnly){
    FileTimer timer(gFileOpenTicks);++gFileOpens;
    uint32_t outH=0,access=0,obj=0,iosb=0,share=0,options=0,disp=1;
    arg(s,0,&outH);arg(s,1,&access);arg(s,2,&obj);arg(s,3,&iosb);
    if(openOnly){arg(s,4,&share);arg(s,5,&options);disp=1;}
    else {arg(s,6,&share);arg(s,7,&disp);arg(s,8,&options);}
    (void)access;(void)share;
    char nt[512],host[768]; if(!guestObjectName(obj,nt,sizeof(nt))){setIosb(iosb,STATUS_OBJECT_NAME_NOT_FOUND,0);uint32_t z=0;guestWrite(outH,&z,4);return STATUS_OBJECT_NAME_NOT_FOUND;}
    if(!mapXboxPath(nt,host,sizeof(host)))return STATUS_OBJECT_NAME_NOT_FOUND;
    const bool wantDir=(options&1)!=0;
    uint32_t h=0;
    if(wantDir){
        if(disp!=1)mkdirParents(host,true);
        DIR*dp=opendir(host); if(dp){h=allocFile(nullptr,host,true,dp);if(!h)closedir(dp);}
    }else{
        const char* mode=(access&0x40000116u)?"r+b":"rb";
        if(disp==2)mode="w+bx";else if(disp==3)mode="r+b";else if(disp==0||disp==5)mode="w+b";
        if(disp==4){if(!fileExists(host)){setIosb(iosb,STATUS_OBJECT_NAME_NOT_FOUND,0);return STATUS_OBJECT_NAME_NOT_FOUND;}mode="w+b";}
        if(disp!=1)mkdirParents(host,false);
        const bool immutable=std::strcmp(mode,"rb")==0&&
            std::strncmp(host,gAssetRoot,std::strlen(gAssetRoot))==0&&host[std::strlen(gAssetRoot)]=='/';
        if(!immutable)gAssetReads.Invalidate(host);
        const bool savePath=std::strncmp(host,gSaveRoot,std::strlen(gSaveRoot))==0&&host[std::strlen(gSaveRoot)]=='/';
        if(savePath&&!fileExists(host))tj::platform::RecoverAtomicFile(host);
        const bool transactional=savePath&&std::strcmp(mode,"rb")!=0;char staged[900]{};const char* opened=host;
        if(transactional){
            for(auto&file:gFiles)if(file.used&&file.staging[0]&&std::strcmp(file.path,host)==0)return STATUS_UNSUCCESSFUL;
            static unsigned serial=0;std::snprintf(staged,sizeof staged,"%s.wotw-write.%u",host,++serial);opened=staged;
            if(disp==2&&fileExists(host))return STATUS_UNSUCCESSFUL;
            if(mode[0]=='r'&&fileExists(host)&&!tj::platform::CopyFileVerified(host,staged))return STATUS_UNSUCCESSFUL;
        }
        FILE*fp=std::fopen(opened,mode);
        if(!fp && disp==3)fp=std::fopen(opened,"w+b");
        if(fp){h=allocFile(fp,host,false,nullptr);if(!h)std::fclose(fp);else if(immutable)fileSlot(h)->cacheId=gAssetReads.Bind(fp,host);
            if(h&&transactional)std::snprintf(fileSlot(h)->staging,sizeof fileSlot(h)->staging,"%s",staged);}
        if(transactional&&!h)std::remove(staged);
    }
    if(!h){setIosb(iosb,STATUS_OBJECT_NAME_NOT_FOUND,0);uint32_t z=0;guestWrite(outH,&z,4);std::printf("[file] MISS %s -> %s\n",nt,host);return STATUS_OBJECT_NAME_NOT_FOUND;}
    guestWrite(outH,&h,4);setIosb(iosb,STATUS_SUCCESS,1);std::printf("[file] OPEN %s -> %08X\n",nt,h);return STATUS_SUCCESS;
}
int32_t ntRead(CpuState&s){
    FileTimer timer(gFileReadTicks,&gFileReadPeak);
    uint32_t h=0,iosb=0,buf=0,len=0,offp=0;arg(s,0,&h);arg(s,4,&iosb);arg(s,5,&buf);arg(s,6,&len);arg(s,7,&offp);
    auto*f=fileSlot(h);if(!f||!f->fp){setIosb(iosb,STATUS_INVALID_HANDLE,0);return STATUS_INVALID_HANDLE;}
    int64_t off=f->pos;if(offp){int64_t q=0;if(guestRead(offp,&q,8)&&q>=0)off=q;}
    const unsigned startupRead=startupReadBegin(h,buf,(uint64_t)off,len);
    void*dst=GuestPtrRaw(buf,len);if(GuestMemoryFaultPending()){startupReadEnd(startupRead,STATUS_UNSUCCESSFUL,0);return STATUS_UNSUCCESSFUL;}
    const uint64_t readStart=armGetSystemTick();
    const auto read=gAssetReads.Read(f->fp,f->cacheId,(uint64_t)off,dst,len,&f->readCursor);
    reportSlowRead(*f,(uint64_t)off,len,read.bytes,armGetSystemTick()-readStart);
    if(read.bytes){EngineInvalidateCode(buf,(uint32_t)read.bytes);++gGuestDataEpoch;}f->pos=off+(int64_t)read.bytes;
    const int32_t status=read.error?STATUS_UNSUCCESSFUL:STATUS_SUCCESS;
    startupReadEnd(startupRead,status,read.bytes);
    setIosb(iosb,status,(uint32_t)read.bytes);return status;
}
int32_t ntWrite(CpuState&s){
    uint32_t h=0,iosb=0,buf=0,len=0,offp=0;arg(s,0,&h);arg(s,4,&iosb);arg(s,5,&buf);arg(s,6,&len);arg(s,7,&offp);
    auto*f=fileSlot(h);if(!f||!f->fp){setIosb(iosb,STATUS_INVALID_HANDLE,0);return STATUS_INVALID_HANDLE;}
    int64_t off=f->pos;if(offp){int64_t q=0;if(guestRead(offp,&q,8)&&q>=0)off=q;}
    f->readCursor.valid=false;if(std::fseek(f->fp,(long)off,SEEK_SET)){f->writeFailed=true;return STATUS_UNSUCCESSFUL;}const void*src=GuestPtrRawConst(buf,len);if(GuestMemoryFaultPending()){f->writeFailed=true;return STATUS_UNSUCCESSFUL;}
    gAssetReads.Invalidate(f->path);f->cacheId=0;
    size_t n=std::fwrite(src,1,len,f->fp);int flushed=std::fflush(f->fp);f->pos=off+(int64_t)n;int32_t st=(n==len&&flushed==0)?STATUS_SUCCESS:STATUS_UNSUCCESSFUL;if(st!=STATUS_SUCCESS)f->writeFailed=true;setIosb(iosb,st,(uint32_t)n);return st;
}

int32_t audioFileRead(uint32_t handle,uint32_t buffer,uint32_t length,uint64_t offset,uint32_t* got){
    FileTimer timer(gFileReadTicks,&gFileReadPeak);
    *got=0;auto*f=fileSlot(handle);if(!f||!f->fp)return STATUS_INVALID_HANDLE;
    if(offset>0x7FFFFFFFull)return STATUS_UNSUCCESSFUL;
    void* p=GuestPtrRaw(buffer,length);if(GuestMemoryFaultPending())return STATUS_UNSUCCESSFUL;
    const uint64_t readStart=armGetSystemTick();
    const auto read=gAssetReads.Read(f->fp,f->cacheId,offset,p,length,&f->readCursor);
    reportSlowRead(*f,offset,length,read.bytes,armGetSystemTick()-readStart);
    *got=(uint32_t)read.bytes;if(*got)EngineInvalidateCode(buffer,*got);f->pos=offset+*got;return read.error?STATUS_UNSUCCESSFUL:STATUS_SUCCESS;
}

bool serviceSpecial(uint32_t ord,const KernelDef&d,CpuState&s){
    uint32_t a[10]{}; for(int i=0;i<(d.argBytes<0?1:d.argBytes/4)&&i<10;++i)if(!arg(s,i,&a[i]))return false;
    ++gSpecialCalls;
    switch(ord){
    case 1: return retStd(s,gAvSavedData,0);
    case 2: if(a[3]){uint32_t z=0;guestWrite(a[3],&z,4);} return retStd(s,0,16);
    case 3: return retStd(s,0,24);
    case 4: gAvSavedData=a[0]; return retStd(s,0,4);
    case 5: std::printf("[kernel] DbgBreakPoint\n");
        if(gAllocationFailurePending&&gLastAllocationFailureSwap==gSwapCount){
            std::printf("[memory-fatal] original assertion after failed %s allocation; stopping before resource copy; committed saves preserved\n",gAllocationFailurePool);
            reportMemory("allocation-assert",true);return false;}
        return retStd(s,0,0);
    case 8: {char fmt[512]="";guestCString(a[0],fmt,sizeof(fmt));std::printf("[DbgPrint] %s",fmt);return retCdecl(s,0);}
    case 15: return retStd(s,allocRange(gHeap,a[0],0x10,"heap",allocationOwner(s)),8);
    case 17: if(a[0]&&!gHeap.owns(GuestCanonicalAddress(a[0]))){std::printf("[memory-invalid-free] ExFreePool owner mismatch\n");return false;}if(!freeAlloc(a[0]))return false;return retStd(s,0,4);
    case 23: return retStd(s,allocSize(a[0]),4);
    case 24: {
        uint32_t v=0;if(a[0]==2)v=1;
        uint32_t type=4;if(a[1])guestWrite(a[1],&type,4);if(a[2]&&a[3]>=4)guestWrite(a[2],&v,4);uint32_t four=4;if(a[4])guestWrite(a[4],&four,4);
        return retStd(s,0,20);}
    case 95: std::printf("[kernel] KeBugCheck(%08X) -- stopping cleanly\n",a[0]); return false;
    case 99: {
        if(a[2]){int64_t iv=0;if(guestRead(a[2],&iv,8)&&iv<0){uint64_t ns=(uint64_t)(-iv)*100ull;if(ns>50000000ull)ns=50000000ull;{tj::timing::Scope waitPhase(tj::timing::Wait);svcSleepThread((int64_t)ns);}}}
        return retStd(s,0,12);}
    case 128: {
        uint64_t now=((uint64_t)std::time(nullptr)+11644473600ull)*10000000ull;if(a[0])guestWrite(a[0],&now,8);return retStd(s,0,4);}
    case 151: {uint64_t ns=(uint64_t)a[0]*1000ull;if(ns>10000000ull)ns=10000000ull;{tj::timing::Scope waitPhase(tj::timing::Wait);svcSleepThread((int64_t)ns);}return retStd(s,0,4);}
    case 165: return retStd(s,allocRange(gContig,a[0],0x1000,"contig",allocationOwner(s)),4);
    case 166: return retStd(s,allocRange(gContig,a[0],a[3]?a[3]:0x1000,"contig",allocationOwner(s)),20);
    case 168: if(a[1])guestWrite(a[1],&a[0],4); return retStd(s,0x10000000u,8);
    case 171: if(a[0]&&!gContig.owns(GuestCanonicalAddress(a[0]))){std::printf("[memory-invalid-free] MmFreeContiguousMemory owner mismatch\n");return false;}if(!freeAlloc(a[0]))return false;return retStd(s,0,4);
    case 173: return retStd(s,a[0],4);
    case 179: return retStd(s,0x04,4);
    case 180: return retStd(s,allocSize(a[0]),4);
    case 184: {
        uint32_t base=0,sz=0;if(!guestRead(a[0],&base,4)||!guestRead(a[2],&sz,4))return false;
        if(a[1])return retStd(s,0xC000000Du,20);
        const auto result=gVirtualMemory.allocate(base,sz,a[3],allocationOwner(s),gMemoryEpoch,zeroGuestPages);
        if(GuestMemoryFaultPending())return false;
        if(result.status==tj::platform::VirtualMemory::NoMemory){gAllocationFailurePending=true;gLastAllocationFailureSwap=gSwapCount;gAllocationFailurePool="virtual";reportMemory("virtual-failure",true);}
        if(!result.status&&(!guestWrite(a[0],&result.base,4)||!guestWrite(a[2],&result.size,4)))return false;
        return retStd(s,result.status,20);}
    case 187: {auto*f=fileSlot(a[0]);bool ok=!f||closeFileSlot(a[0]);if(auto*e=eventSlot(a[0]))*e=EventSlot{};return retStd(s,ok?STATUS_SUCCESS:STATUS_UNSUCCESSFUL,4);}
    case 189: {uint32_t h=allocEvent(a[3]!=0);if(a[0])guestWrite(a[0],&h,4);return retStd(s,STATUS_SUCCESS,16);}
    case 190: {++gFileCalls;int32_t st=ntCreateFileCommon(s,false);return retStd(s,(uint32_t)st,36);}
    case 198:{auto*f=fileSlot(a[0]);if(f)f->readCursor.valid=false;int32_t st=f&&f->fp&&std::fflush(f->fp)==0?STATUS_SUCCESS:STATUS_INVALID_HANDLE;setIosb(a[1],st,0);return retStd(s,(uint32_t)st,8);}
    case 199: {uint32_t base=0,sz=0;
        if(!guestRead(a[0],&base,4)||!guestRead(a[1],&sz,4))return false;
        const auto result=gVirtualMemory.release(base,sz,a[2],zeroGuestPages);if(GuestMemoryFaultPending())return false;
        if(!result.status&&(!guestWrite(a[0],&result.base,4)||!guestWrite(a[1],&result.size,4)))return false;
        return retStd(s,result.status,12);}
    case 202: {++gFileCalls;int32_t st=ntCreateFileCommon(s,true);return retStd(s,(uint32_t)st,24);}
    case 207: {
        ++gFileCalls;uint32_t h=a[0],iosb=a[4],info=a[5],len=a[6];auto*f=fileSlot(h);if(!f||!f->dir||!f->dp){setIosb(iosb,STATUS_INVALID_HANDLE,0);return retStd(s,STATUS_INVALID_HANDLE,40);}
        if(a[9])rewinddir(f->dp);char pattern[128]="*";if(a[8])guestAnsiString(a[8],pattern,sizeof(pattern));struct dirent*de=nullptr;while((de=readdir(f->dp))&&(std::strcmp(de->d_name,".")==0||std::strcmp(de->d_name,"..")==0||std::strstr(de->d_name,".wotw-write.")||std::strstr(de->d_name,".previous")||!matchPattern(pattern,de->d_name))){}
        if(!de){setIosb(iosb,STATUS_NO_MORE_FILES,0);return retStd(s,(uint32_t)STATUS_NO_MORE_FILES,40);}
        uint32_t nl=(uint32_t)std::strlen(de->d_name),need=0x40+nl;if(!info||len<need){setIosb(iosb,STATUS_NO_MORE_FILES,0);return retStd(s,(uint32_t)STATUS_NO_MORE_FILES,40);}
        auto*dst=GuestPtr<uint8_t>(info,need);if(GuestMemoryFaultPending())return false;std::memset(dst,0,0x40);
        char full[900];std::snprintf(full,sizeof(full),"%s/%s",f->path,de->d_name);struct stat st{};stat(full,&st);uint64_t size=(uint64_t)st.st_size;
        std::memcpy(dst+0x28,&size,8);std::memcpy(dst+0x30,&size,8);uint32_t attr=S_ISDIR(st.st_mode)?0x10u:0x80u;std::memcpy(dst+0x38,&attr,4);std::memcpy(dst+0x3C,&nl,4);std::memcpy(dst+0x40,de->d_name,nl);
        setIosb(iosb,STATUS_SUCCESS,need);return retStd(s,STATUS_SUCCESS,40);}
    case 211: {
        ++gFileCalls;auto*f=fileSlot(a[0]);if(!f){setIosb(a[1],STATUS_INVALID_HANDLE,0);return retStd(s,STATUS_INVALID_HANDLE,20);}
        if(a[4]==14&&a[3]>=8){guestWrite(a[2],&f->pos,8);setIosb(a[1],STATUS_SUCCESS,8);}
        else if(a[4]==34&&a[3]>=56){uint8_t z[56]{};long cur=0,end=0;if(f->fp){f->readCursor.valid=false;cur=std::ftell(f->fp);std::fseek(f->fp,0,SEEK_END);end=std::ftell(f->fp);std::fseek(f->fp,cur,SEEK_SET);}uint64_t sz=end;std::memcpy(z+0x20,&sz,8);std::memcpy(z+0x28,&sz,8);uint32_t at=f->dir?0x10:0x80;std::memcpy(z+0x30,&at,4);guestWrite(a[2],z,56);setIosb(a[1],STATUS_SUCCESS,56);}
        else if(a[4]==5&&a[3]>=24){uint8_t z[24]{};struct stat st{};if(f->fp)fstat(fileno(f->fp),&st);uint64_t bytes=st.st_size;std::memcpy(z,&bytes,8);std::memcpy(z+8,&bytes,8);z[21]=f->dir?1:0;guestWrite(a[2],z,24);setIosb(a[1],0,24);}
        else setIosb(a[1],STATUS_SUCCESS,0); return retStd(s,STATUS_SUCCESS,20);}
    case 218: {
        ++gFileCalls; if(a[4]==3&&a[2]&&a[3]>=0x18){uint8_t z[0x18]{};uint64_t total=8ull*1024*1024*1024/(16*1024),avail=4ull*1024*1024*1024/(16*1024);uint32_t spu=32,bps=512;
            std::memcpy(z,&total,8);std::memcpy(z+8,&avail,8);std::memcpy(z+0x10,&spu,4);std::memcpy(z+0x14,&bps,4);guestWrite(a[2],z,sizeof(z));setIosb(a[1],STATUS_SUCCESS,0x18);}else setIosb(a[1],STATUS_SUCCESS,0);
        return retStd(s,STATUS_SUCCESS,20);}
    case 219: {++gFileCalls;int32_t st=ntRead(s);return retStd(s,(uint32_t)st,32);}
    case 225: {if(auto*e=eventSlot(a[0])){uint32_t prev=e->signaled?1:0;e->signaled=true;if(a[1])guestWrite(a[1],&prev,4);}return retStd(s,STATUS_SUCCESS,8);}
    case 226:{++gFileCalls;auto*f=fileSlot(a[0]);int32_t st=f?STATUS_SUCCESS:STATUS_INVALID_HANDLE;
        if(f&&a[3]>=8){int64_t n=0;guestRead(a[2],&n,8);if(n<0)st=STATUS_UNSUCCESSFUL;else if(a[4]==14)f->pos=n;else if(a[4]==20&&f->fp){gAssetReads.Invalidate(f->path);f->cacheId=0;std::fflush(f->fp);if(ftruncate(fileno(f->fp),n))st=STATUS_UNSUCCESSFUL;}}
        if(f&&st!=STATUS_SUCCESS)f->writeFailed=true;setIosb(a[1],st,0);return retStd(s,(uint32_t)st,20);}
    case 233: return retStd(s,STATUS_SUCCESS,12);
    case 236: {++gFileCalls;int32_t st=ntWrite(s);return retStd(s,(uint32_t)st,32);}
    case 269: {
        uint32_t matched=0;for(uint32_t off=0;off+4<=a[1];off+=4){uint32_t v=0;if(!guestRead(a[0]+off,&v,4)||v!=a[2])break;matched+=4;}return retStd(s,matched,12);}
    case 279: {
        char x[512],y[512];bool okx=guestAnsiString(a[0],x,sizeof(x)),oky=guestAnsiString(a[1],y,sizeof(y));bool eq=okx&&oky;
        if(eq){for(size_t i=0;;++i){char cx=x[i],cy=y[i];if(a[2]){cx=(char)std::tolower((unsigned char)cx);cy=(char)std::tolower((unsigned char)cy);}if(cx!=cy){eq=false;break;}if(!cx)break;}}
        return retStd(s,eq?1:0,12);}
    case 289: {
        char str[1024]="";guestCString(a[1],str,sizeof(str));uint16_t l=(uint16_t)std::strlen(str),m=l?l+1:0;guestWrite(a[0],&l,2);guestWrite(a[0]+2,&m,2);guestWrite(a[0]+4,&a[1],4);return retStd(s,0,8);}
    case 301: return retStd(s,a[0],4);
    case 335: {auto*c=GuestPtr<Sha1Ctx>(a[0],sizeof(Sha1Ctx));if(!GuestMemoryFaultPending())shaInit(c);return retStd(s,0,4);}
    case 336: {auto*c=GuestPtr<Sha1Ctx>(a[0],sizeof(Sha1Ctx));auto*p=GuestPtrConst<uint8_t>(a[1],a[2]);if(!GuestMemoryFaultPending())shaUpdate(c,p,a[2]);return retStd(s,0,12);}
    case 337: {auto*c=GuestPtr<Sha1Ctx>(a[0],sizeof(Sha1Ctx));uint8_t dig[20]{};if(!GuestMemoryFaultPending()){shaFinal(c,dig);guestWrite(a[1],dig,20);}return retStd(s,0,8);}
    case 340: {
        uint8_t key[64]{};uint32_t kl=std::min<uint32_t>(a[1],64);if(kl&&!guestRead(a[0],key,kl))return false;if(a[1]>64){Sha1Ctx c;shaInit(&c);auto*p=GuestPtrConst<uint8_t>(a[0],a[1]);if(GuestMemoryFaultPending())return false;shaUpdate(&c,p,a[1]);shaFinal(&c,key);kl=20;}
        uint8_t ipad[64],opad[64];for(int i=0;i<64;++i){ipad[i]=key[i]^0x36;opad[i]=key[i]^0x5C;}Sha1Ctx c;uint8_t inner[20],out[20];shaInit(&c);shaUpdate(&c,ipad,64);
        if(a[2]&&a[3]){auto*p=GuestPtrConst<uint8_t>(a[2],a[3]);if(GuestMemoryFaultPending())return false;shaUpdate(&c,p,a[3]);}if(a[4]&&a[5]){auto*p=GuestPtrConst<uint8_t>(a[4],a[5]);if(GuestMemoryFaultPending())return false;shaUpdate(&c,p,a[5]);}shaFinal(&c,inner);shaInit(&c);shaUpdate(&c,opad,64);shaUpdate(&c,inner,20);shaFinal(&c,out);guestWrite(a[6],out,20);return retStd(s,0,28);}
    default: return false;
    }
}

bool kernelEscape(CpuState&s){
    tj::timing::Scope hostPhase(tj::timing::Host);
    updateTickCount();
    uint32_t eip=s.eip;
    if ((eip & 0xFFFF0000u) == kHookBase) return platformEscape(s);
    if(!(eip&0x80000000u)){std::printf("\n[escape] non-kernel boundary EIP=%08X\n",eip);return false;}
    uint32_t ord=eip&0x7FFFFFFFu;gLastOrd=ord;++gKernelCalls;const KernelDef*d=findDef(ord);
    if(!d){std::printf("\n[kernel] import %u not in upstream table\n",ord);return false;}
    if(d->kind==KernelKind::Stub0){++gStubCalls;return retStd(s,0,(uint32_t)d->argBytes);}
    if(d->kind==KernelKind::Stub1){++gStubCalls;return retStd(s,1,(uint32_t)d->argBytes);}
    bool ok=serviceSpecial(ord,*d,s);
    if(!ok) std::printf("\n[kernel] special handler stopped at ordinal %u %s\n",ord,d->name);
    return ok;
}



// --------------------- Switch EGL/GLES surface ---------------------------------
// Milestone 8A keeps the semantic D3D bridge headless, but makes Clear/Swap real.
// This isolates the Switch display/EGL path before we graft in the full upstream GLES renderer.
static EGLDisplay gEglDisplay = EGL_NO_DISPLAY;
static EGLContext gEglContext = EGL_NO_CONTEXT;
static EGLSurface gEglSurface = EGL_NO_SURFACE;
static bool gEglReady = false;
static constexpr int kWindowWidth=1280,kWindowHeight=720; // r2's Switch window size
static uint32_t gLastClearArgb = 0xFF102040u;
static uint32_t gLastClearFlags = 1u;

bool initSwitchEgl() {
    gEglDisplay = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (gEglDisplay == EGL_NO_DISPLAY) return false;
    if (!eglInitialize(gEglDisplay, nullptr, nullptr)) return false;
    if (eglBindAPI(EGL_OPENGL_ES_API) == EGL_FALSE) return false;
    const EGLint cfgAttrs[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8,
        EGL_NONE
    };
    EGLConfig cfg = nullptr; EGLint ncfg = 0;
    if (!eglChooseConfig(gEglDisplay, cfgAttrs, &cfg, 1, &ncfg) || ncfg < 1) return false;
    gEglSurface = eglCreateWindowSurface(gEglDisplay, cfg, nwindowGetDefault(), nullptr);
    if (gEglSurface == EGL_NO_SURFACE) return false;
    const EGLint ctxAttrs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    gEglContext = eglCreateContext(gEglDisplay, cfg, EGL_NO_CONTEXT, ctxAttrs);
    if (gEglContext == EGL_NO_CONTEXT) return false;
    if (!eglMakeCurrent(gEglDisplay, gEglSurface, gEglSurface, gEglContext)) return false;
    eglSwapInterval(gEglDisplay, 1);
    glViewport(0, 0, kWindowWidth, kWindowHeight);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    gEglReady = true;
    return true;
}

void shutdownSwitchEgl() {
    if (gEglDisplay != EGL_NO_DISPLAY) {
        eglMakeCurrent(gEglDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (gEglContext != EGL_NO_CONTEXT) eglDestroyContext(gEglDisplay, gEglContext);
        if (gEglSurface != EGL_NO_SURFACE) eglDestroySurface(gEglDisplay, gEglSurface);
        eglTerminate(gEglDisplay);
    }
    gEglDisplay = EGL_NO_DISPLAY; gEglContext = EGL_NO_CONTEXT; gEglSurface = EGL_NO_SURFACE;
    gEglReady = false;
}

void presentGuestClear() {
    if (!gEglReady) return;
    uint32_t c = gLastClearArgb;
    float r=((c>>16)&0xFF)/255.0f, g=((c>>8)&0xFF)/255.0f, b=(c&0xFF)/255.0f, a=((c>>24)&0xFF)/255.0f;
    glClearColor(r,g,b,a);
    GLbitfield mask = GL_COLOR_BUFFER_BIT;
    if (gLastClearFlags & 2u) mask |= GL_DEPTH_BUFFER_BIT;
    if (gLastClearFlags & 4u) mask |= GL_STENCIL_BUFFER_BIT;
    glClear(mask);
    eglSwapBuffers(gEglDisplay, gEglSurface);
}


// --------------------- bulk renderer transplant ---------------------------------
// This phase ports the semantic core of the upstream Android renderer in one jump:
// texture decoding/caching, shader-declaration capture, vertex/pixel constants,
// immediate UI, direct mesh draws and the static-world pushbuffer interpreter.
// Audio uses the translated DS/XMO bridge; render-to-texture uses GLES FBOs.

using RVertex=tj::platform::RenderVertex;
// v0.90: deko3d is the default renderer; the v0.81 GLES path is the rollback
// (wotw.ini renderer=gl, or hold ZL while the game starts).
static bool gUseDeko=false;
namespace dkhle{
static RVertex* beginVertices(size_t vertices);
static void drawRv(const RVertex* v,size_t vertices,const std::vector<uint16_t>& idx,uint32_t tex,bool alpha,bool additive,bool depth,bool depthWrite,bool clampU,bool clampV);
static void draw3D(uint32_t prim,uint32_t count,uint32_t startVertex,uint32_t idxVa,uint32_t upVa,uint32_t upStride);
static void pushbufferDraw(uint32_t prim,const std::vector<uint16_t>& idx,const uint8_t* pbase,uint32_t stride,const uint8_t* ubase,uint32_t uStride,const uint8_t* cbase,uint32_t cStride,uint32_t tex,uint32_t zwrite,uint32_t dst,uint32_t minIdx,uint32_t maxIdx);
}
static bool gfxSwap();
static GLuint gRProg=0, gRVbo=0, gRIbo=0, gWhiteTex=0;
static GLint gRPos=-1,gRUv=-1,gRCol=-1,gRSampler=-1,gRFlip=-1,gRRaw3D=-1,gRM0=-1,gRM1=-1,gRM2=-1,gRM3=-1,gROrigin=-1;
static int gSurfaceW=kWindowWidth,gSurfaceH=kWindowHeight;
static GLuint gDefaultFbo=0,gWindowFbo=0;
static GLuint gSceneFbo=0,gSceneColor=0,gSceneDepth=0,gSceneVbo=0,gSceneIbo=0;
static int gSceneW=kWindowWidth,gSceneH=kWindowHeight;
static uint64_t gUpscaleHostTicks=0,gUpscaleDraws=0;
struct RenderTarget{uint32_t resource=0;GLuint texture=0,fbo=0,depth=0;int w=0,h=0;};
static RenderTarget gTargets[16];static unsigned gTargetCount=0;static uint64_t gRenderTargetBytes=0;static RenderTarget* gActiveTarget=nullptr;
struct DrawState{GLuint texture=~0u;int alpha=-1,add=-1,depth=-1,depthWrite=-1,flip=-1,raw3D=-1;};
static DrawState gDrawState;
static std::unordered_map<GLuint,uint8_t> gTextureWrapMode;
static float gLastRawMatrix[19]{};
static bool gLastRawMatrixValid=false;
static uint64_t gStateCallsSaved=0,gGpuClipVertices=0;
static std::vector<uint16_t> gDrawIndices,gPushIndices;
// r5: stage one frame/segment of geometry in CPU memory, then upload the complete
// vertex/index streams once. The upstream GLES port measured per-draw glBufferData as
// the dominant draw-submit cost; our r4 bridge was still doing two reallocating uploads
// for every draw. State/order remain exact because barriers flush the staged segment.
struct QueuedDraw{
    uint32_t vbOfs=0,ibOfs=0,vCount=0,iCount=0;GLuint texture=0;
    uint8_t alpha=0,additive=0,depth=0,depthWrite=0,clampU=0,clampV=0,raw3D=0;
    float raw[19]{};
};
static std::vector<RVertex> gFrameVertices;
static std::vector<uint16_t> gFrameIndices;
static std::vector<QueuedDraw> gFrameDraws;
static uint64_t gFrameUploadBatches=0,gFrameQueuedDraws=0,gMergedDraws=0,gSegmentMerged=0;
static bool gFlushActive=false;
static constexpr size_t kFrameVbCapBytes=4u<<20,kFrameIbCapBytes=2u<<20;
static void flushDrawQueue(bool alreadyInRender=false);
static std::vector<uint32_t> gDecodeArgb;
static std::vector<uint8_t> gDecodeRgba,gRepack;
static bool isRenderTexture(GLuint texture){for(unsigned i=0;i<gTargetCount;++i)if(gTargets[i].texture==texture)return true;return false;}
static bool isNpotTexture(GLuint texture);
static bool bindRenderTarget(uint32_t resource);static void endRenderTarget();
static uint64_t gRealDraws=0, gTexUploads=0, gPbDraws=0, gPresentFailures=0;
static unsigned startupReadBegin(uint32_t handle,uint32_t buffer,uint64_t offset,size_t length){
    // The failed FW23 log stops after opening DSSTDFX. Bound these synchronous
    // breadcrumbs to early startup; gameplay diagnostics remain RAM-deferred.
    static unsigned serial=0;if(gSwapCount||serial>=16)return 0;
    const unsigned id=++serial;
    std::printf("[startup-read] begin=%u handle=%08X buffer=%08X offset=%llu bytes=%zu\n",id,handle,buffer,(unsigned long long)offset,length);
    std::fflush(stdout);return id;
}
static void startupReadEnd(unsigned serial,int32_t status,size_t got){
    if(!serial)return;
    std::printf("[startup-read] end=%u status=%08X got=%zu fault=%u\n",serial,(unsigned)status,got,GuestMemoryFaultPending());
    std::fflush(stdout);
}
static void reportSlowRead(const FileSlot& file,uint64_t offset,size_t requested,size_t got,uint64_t ticks){
    const uint64_t freq=armGetSystemTickFreq();static unsigned reports=0;
    if(!freq||ticks<freq/200||reports>=64)return;
    ++reports;const size_t root=std::strlen(gAssetRoot);
    const char* logical=std::strncmp(file.path,gAssetRoot,root)==0&&file.path[root]=='/'?file.path+root+1:"writable-or-save";
    std::printf("[read-slow] swaps=%u asset=%s offset=%llu requested=%zu got=%zu ms=%.3f\n",gSwapCount,logical,
        (unsigned long long)offset,requested,got,1000.0*ticks/freq);
}
static float g_vsc[304][4]{};
static uint64_t gVscVersion=1;   // v0.90: bumped by every g_vsc writer (palette snapshot reuse)
static uint64_t gDrawHostTicks=0,gPresentHostTicks=0,gRenderHostTicks=0;
static uint64_t gTextureHostTicks=0,gAudioHostTicks=0;
static uint64_t gTextureHashBytes=0,gTextureRequests=0,gTextureCacheHits=0;
static tj::platform::VertexReuse gVertexReuse;
static uint64_t gMeshReferences=0,gMeshDecoded=0,gSkinDecoded=0;
struct HostPhaseTimer{
    uint64_t& total;
    uint64_t start;
    explicit HostPhaseTimer(uint64_t& ticks):total(ticks),start(armGetSystemTick()){}
    ~HostPhaseTimer(){total+=armGetSystemTick()-start;}
};
static void pumpAudioTimed(){tj::timing::Scope audioPhase(tj::timing::Audio);HostPhaseTimer timer(gAudioHostTicks);tj::snd::AudioPump();}
static bool mainThreadTicks(uint64_t& value){
    // Once per reporting window, never in an instruction/helper hot path.
    static uint32_t type=InfoType_ThreadTickCount;
    static bool unavailable=false;
    if(unavailable)return false;
    Result rc=svcGetInfo(&value,type,CUR_THREAD_HANDLE,TickCountInfo_Total);
    if(R_FAILED(rc)&&type==InfoType_ThreadTickCount){
        type=InfoType_ThreadTickCountDeprecated;
        rc=svcGetInfo(&value,type,CUR_THREAD_HANDLE,TickCountInfo_Total);
    }
    if(R_FAILED(rc)){unavailable=true;return false;}
    return true;
}
static void printExclusive(const char* tag,uint32_t swaps,uint32_t frames,
                           const tj::timing::Snapshot& now,const tj::timing::Snapshot& before){
    using namespace tj::timing;
    const double scale=1000.0/(armGetSystemTickFreq()*(double)frames);
    uint64_t sum=0;for(unsigned i=0;i<Count;++i)sum+=now.ticks[i]-before.ticks[i];
    auto ms=[&](Phase phase){return (now.ticks[phase]-before.ticks[phase])*scale;};
    std::printf("[%s] swaps=%u frames=%u wallMs=%.3f jitMs=%.3f dispatchMs=%.3f compileMs=%.3f interpreterMs=%.3f hostMs=%.3f prepMs=%.3f textureMs=%.3f glMs=%.3f presentMs=%.3f audioMs=%.3f ioMs=%.3f waitMs=%.3f pollMs=%.3f diagnosticMs=%.3f runtimeMs=%.3f accountedMs=%.3f clockReadsPerFrame=%.1f\n",
        tag,swaps,frames,(now.wall-before.wall)*scale,ms(NativeJit),ms(Dispatch),ms(Compile),
        ms(Interpreter),ms(Host),ms(RenderPrep),ms(Texture),ms(Graphics),ms(Present),
        ms(Audio),ms(FileIO),ms(Wait),ms(HostPoll),ms(Diagnostics),ms(Runtime),sum*scale,
        (now.clockReads-before.clockReads)/(double)frames);
}
static void recordDetailedTiming(uint32_t swapCount){
    using namespace tj::timing;
    if(!phases.Enabled())return;
    const auto now=phases.Checkpoint();
    static bool ready=false,cpuReady=false;
    static Snapshot previous{},lastFrame{};
    static Samples previousX87{},previousSse{};
    static uint64_t previousCpu=0;
    static uint32_t previousSwap=0;
    if(ready&&now.wall-lastFrame.wall>armGetSystemTickFreq()/20)
        printExclusive("exclusive-hitch",swapCount,1,now,lastFrame);
    lastFrame=now;
    if(ready&&(swapCount%gConfig.logEvery)!=0u)return;
    uint64_t cpu=0;const bool cpuAvailable=mainThreadTicks(cpu);
    if(ready){
        const uint32_t frames=swapCount-previousSwap;
        printExclusive("exclusive",swapCount,frames,now,previous);
        const double scale=1000.0/(armGetSystemTickFreq()*(double)frames);
        const bool validCpu=cpuReady&&cpuAvailable&&cpu>=previousCpu;
        const double cpuMs=validCpu?(cpu-previousCpu)*scale:0;
        uint64_t memory=0;const bool memoryAvailable=R_SUCCEEDED(svcGetInfo(&memory,InfoType_UsedMemorySize,CUR_PROCESS_HANDLE,0));
        std::printf("[thread-time] swaps=%u available=%u mainCpuMs=%.3f offCpuMs=%.3f memoryAvailable=%u processMiB=%.2f nativeCallsPerFrame=%.1f hostCallsPerFrame=%.1f pollCallsPerFrame=%.1f waitCallsPerFrame=%.2f\n",
            swapCount,validCpu,cpuMs,validCpu?std::max(0.0,(now.wall-previous.wall)*scale-cpuMs):0,
            memoryAvailable,memory/1048576.0,(now.calls[NativeJit]-previous.calls[NativeJit])/(double)frames,
            (now.calls[Host]-previous.calls[Host])/(double)frames,
            (now.calls[HostPoll]-previous.calls[HostPoll])/(double)frames,
            (now.calls[Wait]-previous.calls[Wait])/(double)frames);
        auto helpers=[&](const char* name,const Samples& cur,const Samples& prev){
            const uint64_t calls=cur.calls-prev.calls,samples=cur.samples-prev.samples,ticks=cur.ticks-prev.ticks;
            std::printf("[helper-sample] swaps=%u helper=%s callsPerFrame=%.1f samples=%llu sampledMs=%.3f estimatedMsPerFrame=%.3f overlapsJit=1\n",
                swapCount,name,calls/(double)frames,(unsigned long long)samples,
                ticks*1000.0/armGetSystemTickFreq(),samples?ticks*scale*calls/samples:0.0);
        };
        helpers("x87-batch",x87Fallback,previousX87);helpers("sse",sseHelper,previousSse);
    }
    ready=true;previous=now;previousSwap=swapCount;previousCpu=cpu;cpuReady=cpuAvailable;
    previousX87=x87Fallback;previousSse=sseHelper;
}
static void recordFrameTiming(uint32_t swapCount,uint64_t presentTicks){
    tj::timing::Scope diagnosticPhase(tj::timing::Diagnostics);
    recordDetailedTiming(swapCount);
    struct Totals{
        uint64_t tick,draw,present,render,texture,audio,upscale,hashBytes,requests,hits,uploads;
        uint64_t compiled,stale,declines,entries,insns;
        uint64_t fileOpen,fileRead,fileOpens,reads,diskBytes,hitBytes,hitReads,meshReferences,meshDecoded,skinDecoded;
        uint32_t swaps;
    };
    static bool ready=false;
    static Totals previous{};
    gPresentHostTicks+=presentTicks;
    const uint64_t now=armGetSystemTick(),freq=armGetSystemTickFreq();
    static uint64_t lastSwapTick=0,peakFrameTicks=0,framesOver50ms=0;
    static tj::timing::FrameHistogram frameHistogram;
    struct FrameWork {
        uint64_t texture,render,draw,audio,present,upscale,open,read,opens,reads,uploads,compiled;
    };
    static FrameWork lastWork{};
    uint64_t frameCompiled=0;
    EngineJitHealth(&frameCompiled,nullptr,nullptr,nullptr);
    const FrameWork work{gTextureHostTicks,gRenderHostTicks,gDrawHostTicks,gAudioHostTicks,
        gPresentHostTicks,gUpscaleHostTicks,gFileOpenTicks,gFileReadTicks,gFileOpens,
        gAssetReads.stats.reads,gTexUploads,frameCompiled};
    if(lastSwapTick&&now>=lastSwapTick){
        const uint64_t elapsed=now-lastSwapTick;
        frameHistogram.Add(elapsed,freq);
        peakFrameTicks=std::max(peakFrameTicks,elapsed);
        if(freq&&elapsed>freq/20){
            ++framesOver50ms;
            const double ms=1000.0/freq;
            const uint64_t render=work.render-lastWork.render,draw=work.draw-lastWork.draw;
            const uint64_t texture=work.texture-lastWork.texture,audio=work.audio-lastWork.audio;
            const uint64_t present=work.present-lastWork.present,upscale=work.upscale-lastWork.upscale;
            std::printf("[hitch] swap=%u frameMs=%.2f openMs=%.3f readMs=%.3f texMs=%.2f prepMs=%.2f drawMs=%.2f audioMs=%.2f presentMs=%.2f otherMs=%.2f opens=%llu reads=%llu uploads=%llu newBlocks=%llu ramLog=%u\n",
                swapCount,elapsed*ms,(work.open-lastWork.open)*ms,(work.read-lastWork.read)*ms,
                texture*ms,(render>=draw+texture?render-draw-texture:0)*ms,draw*ms,
                audio*ms,present*ms,std::max(0.0,(double)elapsed-(render+audio+present+upscale))*ms,
                (unsigned long long)(work.opens-lastWork.opens),(unsigned long long)(work.reads-lastWork.reads),
                (unsigned long long)(work.uploads-lastWork.uploads),(unsigned long long)(work.compiled-lastWork.compiled),
                gGameplayLog.Active());
        }
    }
    lastSwapTick=now;lastWork=work;
    if(ready&&((swapCount%gConfig.logEvery)!=0u||now==previous.tick||!freq))return;
    uint64_t compiled=0,flushes=0,stale=0,declines=0,native=0,emitFail=0,bytes=0,codeFlushes=0;
    uint64_t entries=0,insns=0,linkRequests=0,links=0;uint32_t sliceCap=0;
    EngineJitHealth(&compiled,&flushes,&stale,&declines);
    EngineJitStats(nullptr,&entries,&insns,nullptr);
    const Totals current{now,gDrawHostTicks,gPresentHostTicks,gRenderHostTicks,gTextureHostTicks,gAudioHostTicks,gUpscaleHostTicks,
        gTextureHashBytes,gTextureRequests,gTextureCacheHits,gTexUploads,compiled,stale,declines,entries,insns,
        gFileOpenTicks,gFileReadTicks,gFileOpens,gAssetReads.stats.reads,gAssetReads.stats.diskBytes,
        gAssetReads.stats.hitBytes,gAssetReads.stats.hitReads,gMeshReferences,gMeshDecoded,gSkinDecoded,swapCount};
    if(!ready){ready=true;previous=current;gFileReadPeak=0;peakFrameTicks=framesOver50ms=0;return;}
    const uint32_t frames=swapCount-previous.swaps;if(!frames)return;
    const double seconds=(double)(now-previous.tick)/(double)freq;
    const double scale=1000.0/((double)freq*frames);
    const uint64_t draw=current.draw-previous.draw,texture=current.texture-previous.texture;
    const uint64_t render=current.render-previous.render,audio=current.audio-previous.audio;
    const uint64_t present=current.present-previous.present;
    const uint64_t prep=render>=draw+texture?render-draw-texture:0;
    EngineJitNativeStats(&native,&emitFail,&bytes,&codeFlushes);
    EngineJitLinkStats(&linkRequests,&links,&sliceCap);
    std::printf("[perf] cpu=%u swaps=%u frames=%u fps=%.2f frameMs=%.2f drawHostMs=%.2f presentHostMs=%.2f nativeBlocks=%llu emitFail=%llu blockFlushes=%llu stale=%llu codeFlushes=%llu links=%llu linkRequests=%llu sliceCap=%u\n",
        gConfig.cpu,swapCount,frames,frames/seconds,seconds*1000.0/frames,
        draw*scale,present*scale,
        (unsigned long long)native,(unsigned long long)emitFail,(unsigned long long)flushes,
        (unsigned long long)stale,(unsigned long long)codeFlushes,
        (unsigned long long)links,(unsigned long long)linkRequests,sliceCap);
    const uint64_t windowEntries=entries-previous.entries;
    std::printf("[phases] swaps=%u texMs=%.2f prepMs=%.2f drawMs=%.2f audioMs=%.2f presentMs=%.2f otherMs=%.2f hashMiBPerFrame=%.2f texRequestsPerFrame=%.1f cacheHitsPerFrame=%.1f uploadsPerFrame=%.2f newBlocksPerFrame=%.2f stalePerFrame=%.2f interpretedPerFrame=%.1f entriesPerFrame=%.1f insnsPerEntry=%.2f\n",
        swapCount,texture*scale,prep*scale,draw*scale,audio*scale,present*scale,
        std::max(0.0,seconds*1000.0/frames-(render+audio+present+current.upscale-previous.upscale)*scale),
        (current.hashBytes-previous.hashBytes)/(1048576.0*frames),
        (current.requests-previous.requests)/(double)frames,(current.hits-previous.hits)/(double)frames,
        (current.uploads-previous.uploads)/(double)frames,(compiled-previous.compiled)/(double)frames,
        (stale-previous.stale)/(double)frames,(declines-previous.declines)/(double)frames,
        windowEntries/(double)frames,windowEntries?(insns-previous.insns)/(double)windowEntries:0.0);
    static uint64_t prevSaved=0,prevClip=0,prevBatches=0,prevQueued=0;
    std::printf("[r6-render] swaps=%u gpuClipVertsPerFrame=%.1f glStateCallsSavedPerFrame=%.1f streamUploadsPerFrame=%.2f queuedDrawsPerFrame=%.1f\n",
        swapCount,(gGpuClipVertices-prevClip)/(double)frames,(gStateCallsSaved-prevSaved)/(double)frames,
        (gFrameUploadBatches-prevBatches)/(double)frames,(gFrameQueuedDraws-prevQueued)/(double)frames);
    prevSaved=gStateCallsSaved;prevClip=gGpuClipVertices;prevBatches=gFrameUploadBatches;prevQueued=gFrameQueuedDraws;
    static uint64_t prevInline=0,prevFallback=0,prevMerged=0,prevGL=0,prevReuse=0,prevPublications=0,prevUpscale=0;
    uint64_t islands=0,mathCalls=0,mathInsns=0,fallbackCalls=0,fallbackInsns=0,reuseEntries=0;
    EngineJitMathStats(&islands,&mathCalls,&mathInsns,&fallbackCalls,&fallbackInsns,&reuseEntries);
    const uint64_t direct=mathInsns-prevInline,fall=fallbackInsns-prevFallback;
    std::printf("[r16-math] counters=%u swaps=%u compiledIslands=%llu inlineOpsPerFrame=%.1f fallbackBatchOpsPerFrame=%.1f directBatchPct=%.1f mergedDrawsPerFrame=%.1f actualGLDrawsPerFrame=%.1f publicationsPerFrame=%.1f registerReuseEntriesPerFrame=%.1f upscaleMs=%.2f renderScale=%u\n",
        (unsigned)tj::timing::mathCounters,swapCount,(unsigned long long)islands,direct/(double)frames,fall/(double)frames,
        direct+fall?100.0*direct/(double)(direct+fall):0.0,
        (gMergedDraws-prevMerged)/(double)frames,(gRealDraws-prevGL)/(double)frames,
        (mathCalls-prevPublications)/(double)frames,(reuseEntries-prevReuse)/(double)frames,(gUpscaleHostTicks-prevUpscale)*scale,gConfig.renderScale);
    prevInline=mathInsns;prevFallback=fallbackInsns;prevMerged=gMergedDraws;prevGL=gRealDraws;prevReuse=reuseEntries;prevPublications=mathCalls;prevUpscale=gUpscaleHostTicks;
    const auto& io=gAssetReads.stats;
    static uint64_t priorSeeks=0,priorAvoided=0,priorPartial=0;
    std::printf("[read-cache] swaps=%u seeksPerFrame=%.3f seeksAvoidedPerFrame=%.3f partialReadsPerFrame=%.3f residentKiB=%.0f budgetKiB=%.0f\n",
        swapCount,(io.seeks-priorSeeks)/(double)frames,(io.seeksAvoided-priorAvoided)/(double)frames,
        (io.partialReads-priorPartial)/(double)frames,gAssetReads.ResidentBytes()/1024.0,gAssetReads.BudgetBytes()/1024.0);
    priorSeeks=io.seeks;priorAvoided=io.seeksAvoided;priorPartial=io.partialReads;
    std::printf("[loading] swaps=%u openMs=%.3f readMs=%.3f peakReadMs=%.3f opensPerFrame=%.3f readsPerFrame=%.3f diskMiBPerFrame=%.4f cacheMiBPerFrame=%.4f cacheHitReads=%llu residentMiB=%.2f evictions=%llu\n",
        swapCount,(current.fileOpen-previous.fileOpen)*scale,(current.fileRead-previous.fileRead)*scale,
        freq?1000.0*gFileReadPeak/freq:0.0,(current.fileOpens-previous.fileOpens)/(double)frames,
        (current.reads-previous.reads)/(double)frames,(current.diskBytes-previous.diskBytes)/(1048576.0*frames),
        (current.hitBytes-previous.hitBytes)/(1048576.0*frames),(unsigned long long)(current.hitReads-previous.hitReads),
        gAssetReads.ResidentBytes()/1048576.0,(unsigned long long)io.evictions);
    std::printf("[latency] swaps=%u peakFrameMs=%.2f framesOver50ms=%llu\n",swapCount,
        freq?1000.0*peakFrameTicks/freq:0.0,(unsigned long long)framesOver50ms);
    std::printf("[frame-distribution] swaps=%u samples=%llu p50UpperMs=%.3f p95UpperMs=%.3f p99UpperMs=%.3f over60Budget=%llu overflow=%llu binMs=%.3f scope=swap-to-swap\n",
        swapCount,(unsigned long long)frameHistogram.Count(),1000.0*frameHistogram.QuantileUpperTicks(50)/freq,
        1000.0*frameHistogram.QuantileUpperTicks(95)/freq,1000.0*frameHistogram.QuantileUpperTicks(99)/freq,
        (unsigned long long)frameHistogram.Over60Budget(),(unsigned long long)frameHistogram.Overflow(),1000.0*frameHistogram.Quantum()/freq);
    frameHistogram.Clear();
    gFileReadPeak=0;peakFrameTicks=framesOver50ms=0;
    const uint64_t refs=current.meshReferences-previous.meshReferences,decoded=current.meshDecoded-previous.meshDecoded;
    std::printf("[mesh] swaps=%u reuse=%u referencesPerFrame=%.1f decodedPerFrame=%.1f skinnedPerFrame=%.1f repeatedWorkSavedPct=%.1f\n",
        swapCount,gConfig.meshReuse,refs/(double)frames,decoded/(double)frames,
        (current.skinDecoded-previous.skinDecoded)/(double)frames,refs?100.0*(refs-decoded)/(double)refs:0.0);
    gClockBoost.Print("timing-window");previous=current;
}

static void applyRenderViewport(){
    if(gActiveTarget)glViewport(0,0,gActiveTarget->w,gActiveTarget->h);
    else glViewport(0,0,gSceneW,gSceneH);
}
static void configureSurfaceViewport(){
    EGLint sw=0,sh=0;
    EGLBoolean widthOk=eglQuerySurface(gEglDisplay,gEglSurface,EGL_WIDTH,&sw);
    EGLBoolean heightOk=eglQuerySurface(gEglDisplay,gEglSurface,EGL_HEIGHT,&sh);
    unsigned queryError=(unsigned)eglGetError();
    // Switch EGL can report a zero-size window before presentation. r3 used
    // those unchecked dimensions, making valid draws rasterize no pixels.
    // Accept only a successful, positive pair; otherwise keep r2's dimensions.
    bool valid=widthOk==EGL_TRUE&&heightOk==EGL_TRUE&&sw>0&&sh>0;
    gSurfaceW=valid?sw:kWindowWidth;gSurfaceH=valid?sh:kWindowHeight;
    if(!gSceneFbo){gSceneW=gSurfaceW;gSceneH=gSurfaceH;}
    applyRenderViewport();
    std::printf("[viewport] query=%u/%u reported=%d/%d selected=%d/%d source=%s eglError=%04X\n",
        (unsigned)widthOk,(unsigned)heightOk,sw,sh,gSurfaceW,gSurfaceH,
        valid?"EGL":"r2-fallback",queryError);
}

static GLuint rCompile(GLenum type,const char*src){
    GLuint sh=glCreateShader(type); glShaderSource(sh,1,&src,nullptr); glCompileShader(sh);
    GLint ok=0; glGetShaderiv(sh,GL_COMPILE_STATUS,&ok);
    if(!ok){char b[1024]{};GLsizei n=0;glGetShaderInfoLog(sh,sizeof(b)-1,&n,b);std::printf("[renderer] shader compile FAIL: %s\n",b);glDeleteShader(sh);return 0;}
    return sh;
}
static bool rendererInit(){
    std::printf("[renderer] init begin\n");
    const char*vs=R"GLSL(
attribute vec4 aPos;
attribute vec2 aUV;
attribute vec4 aCol;
uniform float uFlip;
uniform float uRaw3D;
uniform vec4 uM0;
uniform vec4 uM1;
uniform vec4 uM2;
uniform vec4 uM3;
uniform vec3 uOrigin;
varying vec2 vUV;
varying vec4 vCol;
void main(){
    vec4 clip=aPos;
    if(uRaw3D>0.5){
        vec4 p=vec4(aPos.xyz-uOrigin,1.0);
        clip=vec4(dot(uM0,p),dot(uM1,p),dot(uM2,p),dot(uM3,p));
        clip.z=clip.z*2.0-clip.w;
    }
    gl_Position=clip;
    vUV=vec2(aUV.x,mix(aUV.y,1.0-aUV.y,uFlip));
    vCol=aCol;
}
)GLSL";
    const char*fs=R"GLSL(
precision mediump float;
uniform sampler2D uTex;
varying vec2 vUV;
varying vec4 vCol;
void main(){ gl_FragColor=texture2D(uTex,vUV)*vCol; }
)GLSL";
    GLuint sv=rCompile(GL_VERTEX_SHADER,vs),sf=rCompile(GL_FRAGMENT_SHADER,fs); if(!sv||!sf)return false;
    std::printf("[renderer] shaders compiled vs=%u fs=%u\n",sv,sf);
    gRProg=glCreateProgram(); glAttachShader(gRProg,sv);glAttachShader(gRProg,sf);
    glBindAttribLocation(gRProg,0,"aPos");glBindAttribLocation(gRProg,1,"aUV");glBindAttribLocation(gRProg,2,"aCol");
    glLinkProgram(gRProg);glDeleteShader(sv);glDeleteShader(sf);
    GLint ok=0;glGetProgramiv(gRProg,GL_LINK_STATUS,&ok);if(!ok){char b[1024]{};GLsizei n=0;glGetProgramInfoLog(gRProg,sizeof(b)-1,&n,b);std::printf("[renderer] link FAIL: %s\n",b);return false;}
    std::printf("[renderer] program linked prog=%u\n",gRProg);
    gRPos=0;gRUv=1;gRCol=2;gRSampler=glGetUniformLocation(gRProg,"uTex");gRFlip=glGetUniformLocation(gRProg,"uFlip");gRRaw3D=glGetUniformLocation(gRProg,"uRaw3D");gRM0=glGetUniformLocation(gRProg,"uM0");gRM1=glGetUniformLocation(gRProg,"uM1");gRM2=glGetUniformLocation(gRProg,"uM2");gRM3=glGetUniformLocation(gRProg,"uM3");gROrigin=glGetUniformLocation(gRProg,"uOrigin");
    glGenBuffers(1,&gRVbo);glGenBuffers(1,&gRIbo);
    glGenTextures(1,&gWhiteTex);glBindTexture(GL_TEXTURE_2D,gWhiteTex);
    std::printf("[renderer] objects vbo=%u ibo=%u tex=%u\n",gRVbo,gRIbo,gWhiteTex);
    const uint8_t white[4]={255,255,255,255};glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,white);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
    glUseProgram(gRProg);glActiveTexture(GL_TEXTURE0);glUniform1i(gRSampler,0);glUniform1f(gRFlip,0);glUniform1f(gRRaw3D,0);
    gTextureWrapMode[gWhiteTex]=0;
    glBindBuffer(GL_ARRAY_BUFFER,gRVbo);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,gRIbo);
    glEnableVertexAttribArray(gRPos);glVertexAttribPointer(gRPos,4,GL_FLOAT,GL_FALSE,sizeof(RVertex),(const void*)offsetof(RVertex,x));
    glEnableVertexAttribArray(gRUv);glVertexAttribPointer(gRUv,2,GL_FLOAT,GL_FALSE,sizeof(RVertex),(const void*)offsetof(RVertex,u));
    glEnableVertexAttribArray(gRCol);glVertexAttribPointer(gRCol,4,GL_UNSIGNED_BYTE,GL_TRUE,sizeof(RVertex),(const void*)offsetof(RVertex,rgba));
    GLint fb=0;glGetIntegerv(GL_FRAMEBUFFER_BINDING,&fb);gDefaultFbo=gWindowFbo=(GLuint)fb;
    configureSurfaceViewport();
    gDrawState=DrawState{};
    // r3o: keep startup renderer heap pressure bounded. The previous reserves
    // grabbed ~3.0 MiB immediately (65536 * 40-byte vertices plus two index
    // arenas). With the early 256 MiB guest reservation and the real fast-x87
    // unit linked in, that could exhaust/fragment the remaining Switch heap
    // before the first frame. These vectors still grow automatically if a
    // retail draw genuinely exceeds the warm capacities.
    std::printf("[renderer] reserve warm buffers v=2048 i=6144 p=2048\n");
    gFrameVertices.reserve(2048);
    gDrawIndices.reserve(6144);
    gPushIndices.reserve(2048);
    std::printf("[renderer] warm buffer reserve OK\n");
    glDisable(GL_CULL_FACE);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glDepthMask(GL_TRUE);
    std::printf("[renderer] r2-compatible GLES2 upload/state path ready prog=%u\n",gRProg);
    return glGetError()==GL_NO_ERROR;
}
// The game retains its logical projection/UI coordinates. Only the main scene's
// raster dimensions change; Xbox render-to-texture resources keep their sizes.
static void releaseSceneTarget(){
    glBindFramebuffer(GL_FRAMEBUFFER,gWindowFbo);gDefaultFbo=gWindowFbo;
    if(gSceneFbo)glDeleteFramebuffers(1,&gSceneFbo);
    if(gSceneDepth)glDeleteRenderbuffers(1,&gSceneDepth);
    if(gSceneColor)glDeleteTextures(1,&gSceneColor);
    if(gSceneVbo)glDeleteBuffers(1,&gSceneVbo);
    if(gSceneIbo)glDeleteBuffers(1,&gSceneIbo);
    gSceneFbo=gSceneDepth=gSceneColor=gSceneVbo=gSceneIbo=0;
    gSceneW=gSurfaceW;gSceneH=gSurfaceH;gDrawState=DrawState{};
}
static bool configureRenderScale(){
    if(gUseDeko){int w=0,h=0;tj::gfx::DkSceneSize(&w,&h);gSceneW=w;gSceneH=h;
        std::printf("[render-scale] deko3d requested=%u scene=%d/%d (set at renderer init; output follows the console mode)\n",gConfig.renderScale,w,h);return true;}
    flushDrawQueue(false);if(gActiveTarget)endRenderTarget();releaseSceneTarget();
    const unsigned scale=std::max(20u,std::min(100u,gConfig.renderScale));
    if(scale<100){
        gSceneW=std::max(1,(gSurfaceW*(int)scale+50)/100);
        gSceneH=std::max(1,(gSurfaceH*(int)scale+50)/100);
        glActiveTexture(GL_TEXTURE0);glGenTextures(1,&gSceneColor);glBindTexture(GL_TEXTURE_2D,gSceneColor);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,gSceneW,gSceneH,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glGenFramebuffers(1,&gSceneFbo);glBindFramebuffer(GL_FRAMEBUFFER,gSceneFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,gSceneColor,0);
        glGenRenderbuffers(1,&gSceneDepth);glBindRenderbuffer(GL_RENDERBUFFER,gSceneDepth);
        // Depth24 preserves the main window's depth precision. Switch's GLES
        // implementation supports it; a refused allocation selects full size.
        glRenderbufferStorage(GL_RENDERBUFFER,0x81A6 /* GL_DEPTH_COMPONENT24 */,gSceneW,gSceneH);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,gSceneDepth);
        const GLenum status=glCheckFramebufferStatus(GL_FRAMEBUFFER),error=glGetError();
        if(status!=GL_FRAMEBUFFER_COMPLETE||error!=GL_NO_ERROR){
            std::printf("[render-scale] allocation refused status=%04X glError=%04X; using display resolution\n",status,error);
            releaseSceneTarget();applyRenderViewport();return false;
        }
        const RVertex copy[]={ {-1,-1,0,1,0,0,0xFFFFFFFFu}, {3,-1,0,1,2,0,0xFFFFFFFFu}, {-1,3,0,1,0,2,0xFFFFFFFFu} };
        const uint16_t indices[]={0,1,2};
        glGenBuffers(1,&gSceneVbo);glBindBuffer(GL_ARRAY_BUFFER,gSceneVbo);glBufferData(GL_ARRAY_BUFFER,sizeof(copy),copy,GL_STREAM_DRAW);
        glGenBuffers(1,&gSceneIbo);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,gSceneIbo);glBufferData(GL_ELEMENT_ARRAY_BUFFER,sizeof(indices),indices,GL_STREAM_DRAW);
        if(glGetError()!=GL_NO_ERROR){releaseSceneTarget();applyRenderViewport();return false;}
        gDefaultFbo=gSceneFbo;
        glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glDepthMask(GL_TRUE);glClearColor(0,0,0,1);glClearDepthf(1);
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    }
    glBindFramebuffer(GL_FRAMEBUFFER,gDefaultFbo);applyRenderViewport();gDrawState=DrawState{};
    std::printf("[render-scale] requested=%u scene=%d/%d display=%d/%d upscale=%u\n",scale,gSceneW,gSceneH,gSurfaceW,gSurfaceH,gSceneFbo?1:0);
    return true;
}
static void presentScene(){
    tj::timing::Scope graphicsPhase(tj::timing::Graphics);
    if(gUseDeko||!gSceneFbo)return;
    const uint64_t start=armGetSystemTick();
    glBindFramebuffer(GL_FRAMEBUFFER,gWindowFbo);glViewport(0,0,gSurfaceW,gSurfaceH);
    glUseProgram(gRProg);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,gSceneColor);
    glUniform1i(gRSampler,0);glUniform1f(gRFlip,0);glUniform1f(gRRaw3D,0);
    glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    glBindBuffer(GL_ARRAY_BUFFER,gSceneVbo);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,gSceneIbo);
    glVertexAttribPointer(gRPos,4,GL_FLOAT,GL_FALSE,sizeof(RVertex),(const void*)offsetof(RVertex,x));
    glVertexAttribPointer(gRUv,2,GL_FLOAT,GL_FALSE,sizeof(RVertex),(const void*)offsetof(RVertex,u));
    glVertexAttribPointer(gRCol,4,GL_UNSIGNED_BYTE,GL_TRUE,sizeof(RVertex),(const void*)offsetof(RVertex,rgba));
    glDrawElements(GL_TRIANGLES,3,GL_UNSIGNED_SHORT,nullptr);++gUpscaleDraws;
    // H_Swap restores the scene after presentation. All cached draw state is
    // invalid because the copy changed texture, depth, blending and uniforms.
    gDrawState=DrawState{};gUpscaleHostTicks+=armGetSystemTick()-start;
}
static void resumeScene(){tj::timing::Scope graphicsPhase(tj::timing::Graphics);if(!gUseDeko&&gSceneFbo){glBindFramebuffer(GL_FRAMEBUFFER,gDefaultFbo);applyRenderViewport();}}
static void rendererShutdown(){
    if(gUseDeko){tj::gfx::DkPrintStats("shutdown");tj::gfx::DkShutdown();return;}
    flushDrawQueue(false);releaseSceneTarget();
    if(gWhiteTex)glDeleteTextures(1,&gWhiteTex);if(gRVbo)glDeleteBuffers(1,&gRVbo);if(gRIbo)glDeleteBuffers(1,&gRIbo);if(gRProg)glDeleteProgram(gRProg);
    for(unsigned i=0;i<gTargetCount;++i){auto& t=gTargets[i];glDeleteFramebuffers(1,&t.fbo);glDeleteRenderbuffers(1,&t.depth);gTextureWrapMode.erase(t.texture);glDeleteTextures(1,&t.texture);}gTargetCount=0;gRenderTargetBytes=0;gActiveTarget=nullptr;
    gWhiteTex=gRVbo=gRIbo=gRProg=0;gTextureWrapMode.clear();gLastRawMatrixValid=false;
}
static inline void unpackColor(uint32_t c,float&oR,float&oG,float&oB,float&oA){oA=((c>>24)&255)/255.0f;oR=((c>>16)&255)/255.0f;oG=((c>>8)&255)/255.0f;oB=(c&255)/255.0f;}
static void setTextureWrapCached(GLuint texture,bool clampU,bool clampV){
    const uint8_t want=(clampU?1u:0u)|(clampV?2u:0u);
    auto it=gTextureWrapMode.find(texture);
    if(it!=gTextureWrapMode.end()&&it->second==want){++gStateCallsSaved;return;}
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,clampU?GL_CLAMP_TO_EDGE:GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,clampV?GL_CLAMP_TO_EDGE:GL_REPEAT);
    gTextureWrapMode[texture]=want;
}
static void uploadRawTransformValues(const float cur[19]){
    if(gLastRawMatrixValid&&std::memcmp(cur,gLastRawMatrix,sizeof(gLastRawMatrix))==0){++gStateCallsSaved;return;}
    glUniform4fv(gRM0,1,cur+0);glUniform4fv(gRM1,1,cur+4);
    glUniform4fv(gRM2,1,cur+8);glUniform4fv(gRM3,1,cur+12);
    glUniform3f(gROrigin,cur[16],cur[17],cur[18]);
    std::memcpy(gLastRawMatrix,cur,sizeof(gLastRawMatrix));gLastRawMatrixValid=true;
}
static void fillRawTransform(float cur[19],float ox,float oy,float oz){
    std::memcpy(cur+0,g_vsc[100],16);std::memcpy(cur+4,g_vsc[101],16);
    std::memcpy(cur+8,g_vsc[102],16);std::memcpy(cur+12,g_vsc[103],16);
    cur[16]=ox;cur[17]=oy;cur[18]=oz;
}
static bool sameDrawState(const QueuedDraw& a,const QueuedDraw& b){
    return a.texture==b.texture && a.alpha==b.alpha && a.additive==b.additive &&
        a.depth==b.depth && a.depthWrite==b.depthWrite && a.clampU==b.clampU &&
        a.clampV==b.clampV && a.raw3D==b.raw3D &&
        (!a.raw3D || std::memcmp(a.raw,b.raw,sizeof(a.raw))==0);
}
static void issueQueuedDraw(const QueuedDraw& q){
    GLuint texture=q.texture?q.texture:gWhiteTex;
    if(gDrawState.texture!=texture){glBindTexture(GL_TEXTURE_2D,texture);gDrawState.texture=texture;}else ++gStateCallsSaved;
    setTextureWrapCached(texture,q.clampU!=0,q.clampV!=0);
    const int blend=q.alpha||q.additive;
    if(gDrawState.alpha!=blend){if(blend)glEnable(GL_BLEND);else glDisable(GL_BLEND);gDrawState.alpha=blend;}else ++gStateCallsSaved;
    if(blend&&(gDrawState.add!=(int)q.additive||gDrawState.add<0)){glBlendFunc(GL_SRC_ALPHA,q.additive?GL_ONE:GL_ONE_MINUS_SRC_ALPHA);gDrawState.add=q.additive;}else if(blend)++gStateCallsSaved;
    if(gDrawState.depth!=(int)q.depth){if(q.depth)glEnable(GL_DEPTH_TEST);else glDisable(GL_DEPTH_TEST);gDrawState.depth=q.depth;}else ++gStateCallsSaved;
    if(gDrawState.depthWrite!=(int)q.depthWrite){glDepthMask(q.depthWrite?GL_TRUE:GL_FALSE);gDrawState.depthWrite=q.depthWrite;}else ++gStateCallsSaved;
    const int flip=isRenderTexture(texture);if(gDrawState.flip!=flip){glUniform1f(gRFlip,(float)flip);gDrawState.flip=flip;}else ++gStateCallsSaved;
    if(gDrawState.raw3D!=(int)q.raw3D){glUniform1f(gRRaw3D,q.raw3D?1.0f:0.0f);gDrawState.raw3D=q.raw3D;}else ++gStateCallsSaved;
    if(q.raw3D)uploadRawTransformValues(q.raw);
    glVertexAttribPointer(gRPos,4,GL_FLOAT,GL_FALSE,sizeof(RVertex),(const void*)(uintptr_t)(q.vbOfs+offsetof(RVertex,x)));
    glVertexAttribPointer(gRUv,2,GL_FLOAT,GL_FALSE,sizeof(RVertex),(const void*)(uintptr_t)(q.vbOfs+offsetof(RVertex,u)));
    glVertexAttribPointer(gRCol,4,GL_UNSIGNED_BYTE,GL_TRUE,sizeof(RVertex),(const void*)(uintptr_t)(q.vbOfs+offsetof(RVertex,rgba)));
    glDrawElements(GL_TRIANGLES,(GLsizei)q.iCount,GL_UNSIGNED_SHORT,(const void*)(uintptr_t)q.ibOfs);++gRealDraws;
    if(gConfig.traceInit&&gRealDraws<=8&&q.vCount){
        const auto& p=gFrameVertices[q.vbOfs/sizeof(RVertex)];uint32_t mask=0;guestRead(0xA65CC,&mask,4);
        std::printf("[draw-check] draw=%llu vertices=%u indices=%u tex=%u mask=%08X depth=%u write=%u raw3D=%u pos=%.3f/%.3f/%.3f/%.3f rgba=%.3f/%.3f/%.3f/%.3f uv=%.3f/%.3f\n",
            (unsigned long long)gRealDraws,q.vCount,q.iCount,texture,mask,q.depth,q.depthWrite,q.raw3D,p.x,p.y,p.z,p.w,(p.rgba&255)/255.0f,((p.rgba>>8)&255)/255.0f,((p.rgba>>16)&255)/255.0f,((p.rgba>>24)&255)/255.0f,p.u,p.v);
    }
}
static void flushDrawQueue(bool alreadyInRender){
    if(gUseDeko||gFlushActive||gFrameDraws.empty())return;
    tj::timing::Scope graphicsPhase(tj::timing::Graphics);
    gFlushActive=true;
    // Keep draw time nested inside render time just like r4's per-draw path, so the
    // existing [phases] accounting remains comparable.
    uint64_t renderStart=0;if(!alreadyInRender)renderStart=armGetSystemTick();
    const uint64_t drawStart=armGetSystemTick();
    glBindBuffer(GL_ARRAY_BUFFER,gRVbo);glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,gRIbo);
    glBufferData(GL_ARRAY_BUFFER,(GLsizeiptr)(gFrameVertices.size()*sizeof(RVertex)),gFrameVertices.data(),GL_STREAM_DRAW);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,(GLsizeiptr)(gFrameIndices.size()*sizeof(uint16_t)),gFrameIndices.data(),GL_STREAM_DRAW);
    for(const auto& q:gFrameDraws)issueQueuedDraw(q);
    const uint64_t now=armGetSystemTick();gDrawHostTicks+=now-drawStart;if(!alreadyInRender)gRenderHostTicks+=now-renderStart;
    ++gFrameUploadBatches;gFrameQueuedDraws+=gFrameDraws.size()+gSegmentMerged;gSegmentMerged=0;
    gFrameDraws.clear();gFrameVertices.clear();gFrameIndices.clear();gFlushActive=false;
}
// Allocate the final queued span before decoding. Texture resolution and all
// mutation barriers run before this point, so its pointer stays stable through
// the draw. This removes the scratch-vertex copy formerly paid by every draw.
static RVertex* beginDrawVertices(size_t vertices,size_t indices){
    if(gUseDeko)return dkhle::beginVertices(vertices);
    if(!gRProg)return nullptr;
    const size_t vb=vertices*sizeof(RVertex),ib=indices*sizeof(uint16_t);
    if((!gFrameDraws.empty()&&((gFrameVertices.size()*sizeof(RVertex)+vb>kFrameVbCapBytes)||(gFrameIndices.size()*sizeof(uint16_t)+ib>kFrameIbCapBytes)||gFrameDraws.size()>=1024)))
        flushDrawQueue(true);
    const size_t first=gFrameVertices.size();gFrameVertices.resize(first+vertices);
    return gFrameVertices.data()+first;
}
static void drawBatch(const RVertex*v,size_t vertices,const std::vector<uint16_t>&idx,GLuint tex,bool alpha,bool additive,bool depth,bool depthWrite,bool clampU,bool clampV,bool raw3D=false,float ox=0,float oy=0,float oz=0){
    if(gUseDeko){if(!raw3D)dkhle::drawRv(v,vertices,idx,tex,alpha,additive,depth,depthWrite,clampU,clampV);return;}
    if(!vertices||idx.size()<3||!gRProg)return;
    QueuedDraw q{};q.vbOfs=(uint32_t)((const uint8_t*)v-(const uint8_t*)gFrameVertices.data());q.ibOfs=(uint32_t)(gFrameIndices.size()*sizeof(uint16_t));
    q.vCount=(uint32_t)vertices;q.iCount=(uint32_t)idx.size();
    GLuint texture=tex?tex:gWhiteTex;if(gActiveTarget&&texture==gActiveTarget->texture)texture=gWhiteTex;
    if(isNpotTexture(texture))clampU=clampV=true;
    q.texture=texture;q.alpha=alpha;q.additive=additive;q.depth=depth;q.depthWrite=depthWrite;q.clampU=clampU;q.clampV=clampV;q.raw3D=raw3D;
    if(raw3D)fillRawTransform(q.raw,ox,oy,oz);
    // Adjacent triangle lists with identical state have identical primitive order
    // in one draw. Keep texture/target mutation barriers, and stop before the
    // rebased uint16 vertex index can overflow. No sorting or state approximation.
    if(gConfig.optimize && !gFrameDraws.empty() &&
       sameDrawState(gFrameDraws.back(),q) &&
       (uint64_t)gFrameDraws.back().vCount+q.vCount<=65536u){
        auto& previous=gFrameDraws.back();
        const uint32_t base=previous.vCount;
        tj::platform::AppendRebasedIndices(gFrameIndices,idx,base);
        previous.vCount+=q.vCount;previous.iCount+=q.iCount;++gMergedDraws;++gSegmentMerged;
    }else{
        gFrameIndices.insert(gFrameIndices.end(),idx.begin(),idx.end());
        gFrameDraws.push_back(q);
    }
}

// Three bounded frame checks distinguish valid guest draws from actual GLES
// output. Samples cover five 16x16 tiles; they are not a whole-frame image.
static void rendererFrameProbe(uint32_t frame){
    if(gUseDeko||!gConfig.traceInit||(frame!=2&&frame!=30&&frame!=600))return;
    GLint fb=0,program=0,texture=0,viewport[4]{};
    glGetIntegerv(GL_FRAMEBUFFER_BINDING,&fb);glGetIntegerv(GL_CURRENT_PROGRAM,&program);
    glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);glGetIntegerv(GL_VIEWPORT,viewport);
    GLboolean mask[4]{};glGetBooleanv(GL_COLOR_WRITEMASK,mask);
    int w=std::max(1,gSceneW),h=std::max(1,gSceneH),tw=std::min(16,w),th=std::min(16,h);
    const int xs[]={w/2,w/4,3*w/4,w/2,w/2},ys[]={h/2,h/2,h/2,h/4,3*h/4};
    uint8_t pixels[16*16*4]{};uint64_t hash=1469598103934665603ull;unsigned colored=0,samples=0;
    for(unsigned tile=0;tile<5;++tile){
        int x=std::min(std::max(0,xs[tile]-tw/2),w-tw),y=std::min(std::max(0,ys[tile]-th/2),h-th);
        std::memset(pixels,0,sizeof pixels);glReadPixels(x,y,tw,th,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
        for(int i=0;i<tw*th;++i){const auto* p=pixels+4*i;colored+=(p[0]||p[1]||p[2]);++samples;
            for(unsigned c=0;c<3;++c){hash^=p[c];hash*=1099511628211ull;}}
    }
    std::printf("[gpu-check] swap=%u draws=%llu sampledRGB=%u/%u hash=%llX fbo=%d program=%d tex=%d viewport=%d/%d/%d/%d GLmask=%u/%u/%u/%u glError=%04X\n",
        frame,(unsigned long long)gRealDraws,colored,samples,(unsigned long long)hash,fb,program,texture,
        viewport[0],viewport[1],viewport[2],viewport[3],mask[0],mask[1],mask[2],mask[3],(unsigned)glGetError());
}
static int triangulate(uint32_t prim,uint32_t n,std::vector<uint16_t>&ib,const uint16_t* references=nullptr){return tj::platform::Triangulate(prim,n,ib,references);}

// --------------------- full Xbox texture decoder/cache -----------------------
static int fmtBpp(int fmt){switch(fmt){case 0x0C:return 4;case 0x0E:case 0x0F:return 8;case 0x00:case 0x01:case 0x09:case 0x0B:case 0x13:case 0x27:case 0x28:return 8;case 0x02:case 0x03:case 0x04:case 0x05:case 0x10:case 0x11:case 0x1A:case 0x1C:return 16;default:return 32;}}
static uint32_t srcBytesFor(int fmt,int w,int h){if(fmt==0x0C)return(uint32_t)(((w+3)/4)*((h+3)/4)*8);if(fmt==0x0E||fmt==0x0F)return(uint32_t)(((w+3)/4)*((h+3)/4)*16);return(uint32_t)((uint64_t)w*h*fmtBpp(fmt)/8);}
static uint32_t normGpu(uint32_t a){if(a&0x80000000u)a&=0x0FFFFFFFu;return a;}
static uint64_t hashTextureSource(const uint8_t*p,size_t n){
    // Four word lanes avoid the old serial byte hash. XXH64 mixing also avoids
    // paired high-bit cancellation in the PC's simpler word-FNV variant.
    // Every source byte is checked on every draw, including in-place edits.
    gTextureHashBytes+=n;
    return tj::assets::TextureContentHash(p,n);
}
struct TexEnt{uint64_t key=0,hash=0,lastUse=0;GLuint gl=0;int w=0,h=0;uint64_t bytes=0,epoch=0;uint32_t levels=0;};
static uint64_t gTextureBytes=0,gTextureClock=0,gTextureMutationEpoch=1,gTurboTextureHits=0;constexpr uint64_t kTextureBudget=96ull<<20;
static bool isNpotTexture(GLuint texture);
static TexEnt gTexCache[1024];static int gTexCacheN=0;static bool gLastTexLinear=false;static int gLastTexW=1,gLastTexH=1;
static std::unordered_map<uint64_t,int> gTexIndex;
static std::unordered_map<GLuint,int> gTexObjectIndex;
static bool isNpotTexture(GLuint texture){
    auto found=gTexObjectIndex.find(texture);
    if(found!=gTexObjectIndex.end()){const auto& e=gTexCache[found->second];return (e.w&(e.w-1))||(e.h&(e.h-1));}
    for(unsigned i=0;i<gTargetCount;++i){auto& e=gTargets[i];if(e.texture==texture)return (e.w&(e.w-1))||(e.h&(e.h-1));}
    return false;
}
static uint64_t textureEpoch(){return gTextureMutationEpoch^(gGuestDataEpoch<<32);}
static GLuint trustedResourceTexture(uint64_t key,int w,int h){
    if(!gConfig.turbo)return 0;
    auto found=gTexIndex.find(key);if(found==gTexIndex.end())return 0;
    TexEnt& e=gTexCache[found->second];
    if(!e.gl||e.w!=w||e.h!=h||e.epoch!=textureEpoch())return 0;
    e.lastUse=++gTextureClock;++gTextureCacheHits;++gTurboTextureHits;return e.gl;
}
// v0.91: the D3D format's own mip count (bits 16..19). The game ships its textures
// with few levels (characters often 2); deeper generated levels blurred small
// details away at a distance (Duckling's eyes on the celebration screen).
static uint32_t textureLevels(uint32_t fmtd,int w,int h,bool linear){
    if(linear)return 1;uint32_t n=(fmtd>>16)&15;if(!n)n=1;
    uint32_t full=1;for(int m=std::max(w,h);m>1;m>>=1)++full;return std::min(n,full);}
static uint32_t mipChainBytes(int fmt,int w,int h,uint32_t levels){
    uint64_t total=0;for(uint32_t l=0;l<levels;++l)total+=srcBytesFor(fmt,std::max(1,w>>l),std::max(1,h>>l));
    return total>0x4000000ull?0:(uint32_t)total;}
static std::vector<uint8_t> gDecodeMips;
static GLuint uploadDecoded(uint64_t key,int fmt,int w,int h,const uint8_t*src,size_t avail,const uint32_t*pal,uint64_t hash,uint32_t levels=1){
    if(!src||w<1||h<1||w>2048||h>2048)return 0;
    int slot=-1;auto found=gTexIndex.find(key);if(found!=gTexIndex.end())slot=found->second;
    if(slot>=0){TexEnt& e=gTexCache[slot];e.lastUse=++gTextureClock;if(e.hash==hash&&e.w==w&&e.h==h&&e.levels==levels&&e.gl){e.epoch=textureEpoch();++gTextureCacheHits;return e.gl;}}
    // A queued earlier draw may reference this GL object. Issue it before any texture
    // re-upload/eviction so deferred batching cannot observe future texture contents.
    flushDrawQueue(true);
    auto& argb=gDecodeArgb;argb.resize((size_t)w*h);if(!tj::assets::DecodeXboxTextureInto(fmt,src,avail,pal,w,h,argb.data())){std::printf("[tex] decode FAIL key=%llX fmt=%02X %dx%d\n",(unsigned long long)key,fmt,w,h);return 0;}
    auto& rgba=gDecodeRgba;rgba.resize((size_t)w*h*4);
    // Keep the Xbox decoder's native top-to-bottom row order.  The WOTW UI
    // vertices already carry the D3D texture-coordinate convention we preserve
    // in the GLES bridge; flipping the decoded rows here inverted the loading
    // artwork on Switch.
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){uint32_t c=argb[(size_t)y*w+x];size_t o=((size_t)y*w+x)*4;rgba[o+0]=(uint8_t)(c>>16);rgba[o+1]=(uint8_t)(c>>8);rgba[o+2]=(uint8_t)c;rgba[o+3]=(uint8_t)(c>>24);}
    const bool fixedUp=tj::assets::FixupYellowSlotPanel(w,h,rgba.data()); // v0.91: visible gold frame on Player 3's panel
    if(fixedUp)std::printf("[tex] yellow slot panel frame restored key=%llX\n",(unsigned long long)key);
    tj::timing::Scope graphicsPhase(tj::timing::Graphics);
    if(slot<0){
        for(int i=0;i<gTexCacheN;++i)if(!gTexCache[i].gl){slot=i;break;}
        if(slot<0){
            if(gTexCacheN>=1024){slot=0;for(int i=1;i<1024;++i)if(gTexCache[i].lastUse<gTexCache[slot].lastUse)slot=i;gTexIndex.erase(gTexCache[slot].key);}
            else slot=gTexCacheN++;
        }
        TexEnt& e=gTexCache[slot];e.key=key;e.hash=0;e.w=e.h=0;
        if(!e.gl&&!gUseDeko)glGenTextures(1,&e.gl);
        gTexIndex[key]=slot;if(e.gl)gTexObjectIndex[e.gl]=slot;
    }
    TexEnt&e=gTexCache[slot];e.lastUse=++gTextureClock;
    uint64_t needed=(uint64_t)w*h*4;if(!(w&(w-1))&&!(h&(h-1)))needed=needed*4/3+16;
    auto evictOne=[&]()->bool{int victim=-1;for(int i=0;i<gTexCacheN;++i)if(i!=slot&&gTexCache[i].gl&&(victim<0||gTexCache[i].lastUse<gTexCache[victim].lastUse))victim=i;
        if(victim<0)return false;auto& old=gTexCache[victim];gTexIndex.erase(old.key);gTexObjectIndex.erase(old.gl);gTextureWrapMode.erase(old.gl);
        if(gUseDeko)tj::gfx::DkTextureDestroy(old.gl);else glDeleteTextures(1,&old.gl);gTextureBytes-=old.bytes;old=TexEnt{};gDrawState.texture=~0u;return true;};
    while(gTextureBytes-e.bytes+needed>kTextureBudget){if(!evictOne())return 0;}
    gTextureBytes=gTextureBytes-e.bytes+needed;e.bytes=needed;
    if(gUseDeko){
        // deko3d images have fixed dimensions: a resized texture gets a new image.
        // A full image pool evicts the least recently used cache entries first.
        if(e.gl&&(e.w!=w||e.h!=h||e.levels!=levels)){gTexObjectIndex.erase(e.gl);tj::gfx::DkTextureDestroy(e.gl);e.gl=0;}
        while(!e.gl){e.gl=tj::gfx::DkTextureCreate(w,h,levels);if(!e.gl&&!evictOne())break;}
        if(!e.gl){gTextureBytes-=e.bytes;e.bytes=0;std::printf("[tex] deko3d image allocation FAIL %dx%d\n",w,h);return 0;}
        gTexObjectIndex[e.gl]=slot;
        // The game's own lower levels (decoded like level 0) instead of generated ones.
        const uint8_t* mips=nullptr;
        if(levels>1&&!fixedUp&&!(w&(w-1))&&!(h&(h-1))){
            size_t at=srcBytesFor(fmt,w,h),out=0;bool ok=true;gDecodeMips.clear();
            for(uint32_t l=1;l<levels&&ok;++l){const int lw=std::max(1,w>>l),lh=std::max(1,h>>l);const size_t bytes=srcBytesFor(fmt,lw,lh);
                if(at+bytes>avail){ok=false;break;}
                gDecodeArgb.resize((size_t)lw*lh);ok=tj::assets::DecodeXboxTextureInto(fmt,src+at,avail-at,pal,lw,lh,gDecodeArgb.data());
                gDecodeMips.resize(out+(size_t)lw*lh*4);
                for(size_t i=0;ok&&i<(size_t)lw*lh;++i){const uint32_t c=gDecodeArgb[i];uint8_t*o=&gDecodeMips[out+i*4];o[0]=(uint8_t)(c>>16);o[1]=(uint8_t)(c>>8);o[2]=(uint8_t)c;o[3]=(uint8_t)(c>>24);}
                out+=(size_t)lw*lh*4;at+=bytes;}
            if(ok)mips=gDecodeMips.data();
        }
        if(!tj::gfx::DkTextureUpload(e.gl,rgba.data(),mips))return 0;
        e.hash=hash;e.w=w;e.h=h;e.levels=levels;e.epoch=textureEpoch();++gTexUploads;
        if(gTexUploads<32)std::printf("[tex] upload #%llu fmt=%02X %dx%d key=%llX sourceHash=%llX dk=%u\n",(unsigned long long)gTexUploads,fmt,w,h,(unsigned long long)key,(unsigned long long)hash,e.gl);
        return e.gl;
    }
    const bool glMips=!(w&(w-1))&&!(h&(h-1))&&levels>1; // GLES2 has no MAX_LEVEL: single-level originals stay unmipmapped
    gDrawState.texture=~0u;glBindTexture(GL_TEXTURE_2D,e.gl);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,glMips?GL_LINEAR_MIPMAP_LINEAR:GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);gTextureWrapMode[e.gl]=0;
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());if(glMips)glGenerateMipmap(GL_TEXTURE_2D);
    e.hash=hash;e.w=w;e.h=h;e.levels=levels;e.epoch=textureEpoch();++gTexUploads;if(gTexUploads<32)std::printf("[tex] upload #%llu fmt=%02X %dx%d key=%llX sourceHash=%llX gl=%u err=%04X\n",(unsigned long long)gTexUploads,fmt,w,h,(unsigned long long)key,(unsigned long long)hash,e.gl,(unsigned)glGetError());return e.gl;
}
static int gLastTexPrompt=-1;
static GLuint resolveUnifiedPrompt(const uint8_t* src,size_t bytes,int fmt,int w,int h,uint32_t levels){
    const int original=tj::platform::UnifiedPromptSource(src,bytes,fmt,w,h);
    const int physical=tj::platform::UnifiedPromptPhysical(gUnifiedInput,0,original);
    if(physical<0)return 0;
    gLastTexPrompt=physical;
    const uint8_t* pixels=tj::platform::kUnifiedPromptPixels[physical];
    const uint64_t key=0xCFA1000000000000ull|((uint64_t)levels<<8)|(unsigned)physical;
    if(GLuint cached=trustedResourceTexture(key,32,32))return cached;
    return uploadDecoded(key,15,32,32,pixels,bytes,nullptr,hashTextureSource(pixels,bytes),levels);
}
static GLuint resolveResourceTexture(uint32_t res,uint32_t palRes){
    tj::timing::Scope texturePhase(tj::timing::Texture);
    HostPhaseTimer timer(gTextureHostTicks);++gTextureRequests;
    gLastTexPrompt=-1;gLastTexLinear=false;gLastTexW=gLastTexH=1;if(!res)return 0;
    for(unsigned i=0;i<gTargetCount;++i)if(gTargets[i].resource==res){gLastTexW=gTargets[i].w;gLastTexH=gTargets[i].h;return gTargets[i].texture;}
    uint32_t data=0,fmtd=0,sizef=0;if(!guestRead(res+4,&data,4)||!guestRead(res+0xC,&fmtd,4)||!guestRead(res+0x10,&sizef,4))return 0;data=normGpu(data);
    int fmt=(fmtd>>8)&0xFF,w=0,h=0;if(sizef){w=(int)(sizef&0xFFF)+1;h=(int)((sizef>>12)&0xFFF)+1;gLastTexLinear=true;}else{w=1<<((fmtd>>20)&0xF);h=1<<((fmtd>>24)&0xF);}gLastTexW=w;gLastTexH=h;if(w<1||h<1||w>2048||h>2048)return 0;
    const uint32_t levels=textureLevels(fmtd,w,h,sizef!=0);
    uint32_t need=srcBytesFor(fmt,w,h);
    if(levels>1){const uint32_t all=mipChainBytes(fmt,w,h,levels);if(all>need&&GuestMemoryContains(data,all))need=all;}
    const uint8_t*src=(const uint8_t*)GuestPtrRawConst(data,need);if(GuestMemoryFaultPending()||!src)return 0;
    if(GLuint prompt=resolveUnifiedPrompt(src,need,fmt,w,h,levels))return prompt;
    auto& repack=gRepack;if(sizef&&fmt!=0x0C&&fmt!=0x0E&&fmt!=0x0F){uint32_t pitch=((sizef>>24)+1)<<6,tight=(uint32_t)w*fmtBpp(fmt)/8;if(pitch<tight){std::printf("[texture-invalid] pitch=%u tight=%u refusing truncated rows\n",pitch,tight);return 0;}if(pitch&&pitch!=tight){const uint8_t*raw=(const uint8_t*)GuestPtrRawConst(data,(size_t)pitch*h);if(GuestMemoryFaultPending()||!raw)return 0;repack.resize((size_t)tight*h);for(int y=0;y<h;++y)std::memcpy(repack.data()+(size_t)y*tight,raw+(size_t)y*pitch,tight);src=repack.data();need=tight*h;}}
    const uint32_t*pal=nullptr;uint32_t palData=0;if(fmt==0x0B&&palRes&&guestRead(palRes+4,&palData,4)){palData=normGpu(palData);pal=(const uint32_t*)GuestPtrRawConst(palData,1024);if(GuestMemoryFaultPending())pal=nullptr;}
    // v0.91: the key includes the resource's data address. The game re-points one
    // resource at different pixel data (held-item power bar: empty/fill/glow); without
    // the address a trusted (unchanged-epoch) lookup returned the previous image.
    uint64_t key=((uint64_t)res<<32)^fmtd^((uint64_t)palData<<1)^((uint64_t)data*0x9E3779B97F4A7C15ull);if(GLuint gl=trustedResourceTexture(key,w,h))return gl;
    uint64_t hash=hashTextureSource(src,need);if(pal)hash^=hashTextureSource((const uint8_t*)pal,1024)*3ull;return uploadDecoded(key,fmt,w,h,src,need,pal,hash,levels);
}
static GLuint resolveRawTexture(uint32_t texOff,uint32_t fmtd,uint32_t palOff){
    tj::timing::Scope texturePhase(tj::timing::Texture);
    HostPhaseTimer timer(gTextureHostTicks);++gTextureRequests;
    gLastTexPrompt=-1;texOff=normGpu(texOff);palOff=normGpu(palOff);if(!texOff||!fmtd)return 0;int fmt=(fmtd>>8)&0xFF,w=1<<((fmtd>>20)&0xF),h=1<<((fmtd>>24)&0xF);gLastTexLinear=false;gLastTexW=w;gLastTexH=h;if(w<1||h<1||w>2048||h>2048)return 0;
    const uint32_t levels=textureLevels(fmtd,w,h,false);
    uint32_t need=srcBytesFor(fmt,w,h);
    if(levels>1){const uint32_t all=mipChainBytes(fmt,w,h,levels);if(all>need&&GuestMemoryContains(texOff,all))need=all;}
    const uint8_t*src=(const uint8_t*)GuestPtrRawConst(texOff,need);if(GuestMemoryFaultPending()||!src)return 0;const uint32_t*pal=nullptr;if(fmt==0x0B&&palOff){pal=(const uint32_t*)GuestPtrRawConst(palOff,1024);if(GuestMemoryFaultPending())pal=nullptr;}
    if(GLuint prompt=resolveUnifiedPrompt(src,need,fmt,w,h,levels))return prompt;
    uint64_t key=0xB000000000000000ull^((uint64_t)texOff<<24)^fmtd^palOff;
    // v0.90: the same trust rule as resource textures (turbo): unchanged since the
    // last verification unless a D3D Lock/Release, file read or kernel allocation
    // change happened in between.
    if(GLuint gl=trustedResourceTexture(key,w,h))return gl;
    uint64_t hash=hashTextureSource(src,need);if(pal)hash^=hashTextureSource((const uint8_t*)pal,1024)*3ull;return uploadDecoded(key,fmt,w,h,src,need,pal,hash,levels);
}
static void releaseTextures(){
    flushDrawQueue(false);
    for(int i=0;i<gTexCacheN;++i){auto& e=gTexCache[i];if(e.gl){gTextureWrapMode.erase(e.gl);if(gUseDeko)tj::gfx::DkTextureDestroy(e.gl);else glDeleteTextures(1,&e.gl);}e=TexEnt{};}
    gTexCacheN=0;gTextureBytes=0;gTexIndex.clear();gTexObjectIndex.clear();gDrawState.texture=~0u;
}

static bool bindRenderTarget(uint32_t resource){
    tj::timing::Scope graphicsPhase(tj::timing::Graphics);
    flushDrawQueue(false);
    if(!resource)return false;
    RenderTarget* t=nullptr;for(unsigned i=0;i<gTargetCount;++i)if(gTargets[i].resource==resource)t=&gTargets[i];
    if(!t){
        if(gTargetCount==16)return false;uint32_t fmt=0,size=0;guestRead(resource+12,&fmt,4);guestRead(resource+16,&size,4);if(GuestMemoryFaultPending())return false;
        int w=1<<((fmt>>20)&15),h=1<<((fmt>>24)&15);if(size){w=(size&4095)+1;h=((size>>12)&4095)+1;}
        if(w>2048||h>2048||(uint64_t)w*h*6+gRenderTargetBytes>(64ull<<20))return false;RenderTarget fresh;fresh.resource=resource;fresh.w=w;fresh.h=h;
        if(gUseDeko){
            const uint32_t id=tj::gfx::DkTargetCreate(w,h);if(!id)return false;
            fresh.fbo=id;fresh.texture=tj::gfx::DkTargetTexture(id);
            gRenderTargetBytes+=(uint64_t)w*h*6;gTargets[gTargetCount]=fresh;t=&gTargets[gTargetCount++];std::printf("[rtt] target %08X %dx%d dk=%u\n",resource,w,h,t->fbo);
            gActiveTarget=t;tj::gfx::DkTargetBind(t->fbo);uint32_t one=1;guestWrite(0x1625910,&one,4);return true;
        }
        glGenTextures(1,&fresh.texture);glBindTexture(GL_TEXTURE_2D,fresh.texture);gDrawState.texture=~0u;
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);gTextureWrapMode[fresh.texture]=3;
        glGenFramebuffers(1,&fresh.fbo);glBindFramebuffer(GL_FRAMEBUFFER,fresh.fbo);glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,fresh.texture,0);
        glGenRenderbuffers(1,&fresh.depth);glBindRenderbuffer(GL_RENDERBUFFER,fresh.depth);glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT16,w,h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,fresh.depth);
        if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){gTextureWrapMode.erase(fresh.texture);glDeleteTextures(1,&fresh.texture);glDeleteFramebuffers(1,&fresh.fbo);glDeleteRenderbuffers(1,&fresh.depth);glBindFramebuffer(GL_FRAMEBUFFER,gActiveTarget?gActiveTarget->fbo:gDefaultFbo);return false;}
        gRenderTargetBytes+=(uint64_t)w*h*6;gTargets[gTargetCount]=fresh;t=&gTargets[gTargetCount++];std::printf("[rtt] target %08X %dx%d fbo=%u\n",resource,w,h,t->fbo);
    }
    gActiveTarget=t;if(gUseDeko)tj::gfx::DkTargetBind(t->fbo);else{glBindFramebuffer(GL_FRAMEBUFFER,t->fbo);applyRenderViewport();}uint32_t one=1;guestWrite(0x1625910,&one,4);return true;
}
static void endRenderTarget(){
    tj::timing::Scope graphicsPhase(tj::timing::Graphics);
    // r5 barrier: queued draws must execute while the render target is still bound.
    flushDrawQueue(false);
    if(gUseDeko){if(gActiveTarget){tj::gfx::DkTargetBind(0);gActiveTarget=nullptr;}
        uint32_t mask=0x01010101,zero=0;guestWrite(0xA65CC,&mask,4);guestWrite(0x1625910,&zero,4);return;}
    if(gActiveTarget){glBindFramebuffer(GL_FRAMEBUFFER,gDefaultFbo);gActiveTarget=nullptr;}
    applyRenderViewport();
    uint32_t mask=0x01010101,zero=0;guestWrite(0xA65CC,&mask,4);guestWrite(0x1625910,&zero,4);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
}

// --------------------- shader state / semantic bridge ------------------------
static float g_psc[16][4]={{1,1,1,1},{1,1,1,1}};static uint32_t g_curVS=0,g_curPS=0;
struct ShaderRec{uint32_t handle=0,fn=0;int stride=0,posOff=-1,uvOff=-1,colorOff=-1,uv2Off=-1,normOff=-1,boneRegOff=-1,boneWtOff=-1;};
static ShaderRec gShaders[192];static int gShaderN=0;static uint32_t gNextPs=0x103;
// v0.91: the game's pixel shaders (D3DPIXELSHADERDEF, 0xF0 bytes) are kept so UI and
// mesh draws can reproduce the original register-combiner colour math.
struct PixelShaderRec{uint32_t handle=0;uint32_t def[60]{};};
static PixelShaderRec gPixelShaders[96];static int gPixelShaderN=0;
static void recordPixelShader(uint32_t defVa,uint32_t handle){
    if(!defVa||gPixelShaderN>=96)return;PixelShaderRec r;r.handle=handle;if(!guestRead(defVa,r.def,sizeof r.def))return;gPixelShaders[gPixelShaderN++]=r;
    std::printf("[ps] create %08X def=%08X comb=%08X tex=%08X rgbIn0=%08X rgbOut0=%08X aIn0=%08X aOut0=%08X finalABCD=%08X EFG=%08X c0map=%08X c1map=%08X\n",
        handle,defVa,r.def[0xD4/4],r.def[0xD8/4],r.def[0x88/4],r.def[0xB4/4],r.def[0],r.def[0x68/4],r.def[0x20/4],r.def[0x24/4],r.def[0xE4/4],r.def[0xE8/4]);
#if defined(TJ_HARNESS)
    std::printf("[ps-def] %08X",handle);for(uint32_t v:r.def)std::printf(" %08X",v);std::printf("\n");
#endif
}
static const PixelShaderRec* findPixelShader(uint32_t h){for(int i=0;i<gPixelShaderN;++i)if(gPixelShaders[i].handle==h)return &gPixelShaders[i];return nullptr;}
static int vsdSize(uint32_t t){switch(t){case 0x32:return 12;case 0x22:return 8;case 0x40:return 4;case 0x45:return 8;case 0x35:return 6;case 0x34:return 3;default:return 4;}}
static uint32_t createVS(uint32_t decl,uint32_t fn,uint32_t out){ShaderRec r;r.fn=fn;int off=0,stream=0,prev=0;for(int i=0;i<64;++i){uint32_t d=0;if(!guestRead(decl+i*4,&d,4))break;if(d==0xFFFFFFFF)break;if((d&0xF0000000)==0x20000000){stream=d&0xF;continue;}if(stream!=0)continue;if((d&0xF0000000)==0x50000000){off+=((d>>16)&0xFFF)*4;continue;}if((d&0xF0000000)==0x40000000){uint32_t t=(d>>16)&0xFF;if(t==0x32&&r.posOff<0)r.posOff=off;else if(t==0x32&&r.normOff<0)r.normOff=off;else if(t==0x22&&r.uvOff<0)r.uvOff=off;else if(t==0x22&&r.uv2Off<0)r.uv2Off=off;else if(t==0x45&&r.boneRegOff<0)r.boneRegOff=off;else if(t==0x40&&prev==0x45&&r.boneWtOff<0)r.boneWtOff=off;else if(t==0x40&&r.colorOff<0)r.colorOff=off;off+=vsdSize(t);prev=(int)t;}}
    r.stride=off;r.handle=0x101+(uint32_t)gShaderN*2;if(gShaderN<192)gShaders[gShaderN++]=r;if(out)guestWrite(out,&r.handle,4);return r.handle;}
static const ShaderRec*findShader(uint32_t h){for(int i=0;i<gShaderN;++i)if(gShaders[i].handle==h)return &gShaders[i];return nullptr;}
static uint32_t techFn(uint32_t base){uint32_t v=0;guestRead(base+0x110,&v,4);return v;}
static bool isUi(const ShaderRec*r){return !r||r->fn==techFn(0x17E5F0)||r->fn==techFn(0x17E980);}
static bool isParticle(const ShaderRec*r){return r&&r->fn==techFn(0x17ED10);}
static uint32_t packTint(const float*c){auto q=[](float f){int v=(int)(f*255.0f+0.5f);return(uint32_t)(v<0?0:v>255?255:v);};return(q(c[3])<<24)|(q(c[0])<<16)|(q(c[1])<<8)|q(c[2]);}
static void clipPoint(float x,float y,float z,float out[4]){float p[4]={x,y,z,1};for(int r=0;r<4;++r)out[r]=g_vsc[100+r][0]*p[0]+g_vsc[100+r][1]*p[1]+g_vsc[100+r][2]*p[2]+g_vsc[100+r][3];}
static RVertex makeRV(float x,float y,float z,float w,float u,float v,uint32_t c){return tj::platform::MakeRenderVertex(x,y,z,w,u,v,c);}

static uint32_t gStageTex[4]{},gStagePal[4]{};static uint32_t gCurVB=0,gCurStride=0,gBaseVertex=0;
static bool gRendererReady=false;uint32_t kStopAfterSwaps=0;

#if defined(TJ_HARNESS)
// HARNESS_UILOG=first-last: log every UI draw (and why one is dropped) in that frame range.
static bool uiLogFrame(){static int lo=-2,hi=-1;if(lo==-2){lo=-1;if(const char*e=getenv("HARNESS_UILOG"))std::sscanf(e,"%d-%d",&lo,&hi);}return lo>=0&&(int)harness_frame>=lo&&(int)harness_frame<=hi;}
static void uiLog(const char* what,uint32_t prim,uint32_t count,uint32_t data,uint32_t stride,uint32_t zfunc){
    if(!uiLogFrame())return;const ShaderRec*sr=(g_curVS&1)?findShader(g_curVS):nullptr;
    float x0=1e9f,y0=1e9f,x1=-1e9f,y1=-1e9f;uint32_t c0=0;const uint8_t*base=data&&count<4096?(const uint8_t*)GuestPtrRawConst(normGpu(data),(size_t)count*stride):nullptr;
    char uv[160]="";size_t uvn=0;
    if(base&&!GuestMemoryFaultPending())for(uint32_t i=0;i<count;++i){const float*f=(const float*)(base+(size_t)i*stride);x0=std::min(x0,f[0]);x1=std::max(x1,f[0]);y0=std::min(y0,f[1]);y1=std::max(y1,f[1]);if(!i&&stride>=20)std::memcpy(&c0,base+16,4);
        if(i<4&&stride>=20&&(g_curVS&1)&&uvn<sizeof uv-40)uvn+=std::snprintf(uv+uvn,sizeof uv-uvn," (%.3f,%.3f|%.3f,%.3f)",f[0],f[1],f[3],f[4]);}
    uint32_t fmtd=0,sizef=0;if(gStageTex[0]){guestRead(gStageTex[0]+0xC,&fmtd,4);guestRead(gStageTex[0]+0x10,&sizef,4);}
    uint32_t rs[8]{};guestRead(0xA65A8,rs,32); // ALPHAFUNC, ALPHABLENDENABLE, ALPHATESTENABLE, ALPHAREF, SRCBLEND, DESTBLEND, ZWRITE, DITHER
    std::printf("[uilog] f=%u %s vs=%08X fn=%08X ps=%08X prim=%u n=%u stride=%u zf=%X af=%X ab=%u at=%u aref=%u sb=%X db=%X tex=%08X c1=%.3f,%.3f,%.3f,%.3f c0=%.3f,%.3f,%.3f,%.3f v0col=%08X box=%.3f,%.3f..%.3f,%.3f fmt=%08X size=%08X%s\n",
        harness_frame,what,g_curVS,sr?sr->fn:0,g_curPS,prim,count,stride,zfunc,rs[0],rs[1],rs[2],rs[3],rs[4],rs[5],gStageTex[0],
        g_psc[1][0],g_psc[1][1],g_psc[1][2],g_psc[1][3],g_psc[0][0],g_psc[0][1],g_psc[0][2],g_psc[0][3],c0,x0,y0,x1,y1,fmtd,sizef,uv);
}
#define UILOG(w) uiLog((w),prim,count,data,stride,zfunc)
#else
#define UILOG(w) ((void)0)
#endif
static void drawUI(uint32_t prim,uint32_t count,uint32_t data,uint32_t stride){
    tj::timing::Scope renderPhase(tj::timing::RenderPrep);
    HostPhaseTimer timer(gRenderHostTicks);
    uint32_t zfunc=0;guestRead(0xA65A4,&zfunc,4);if(!(g_curVS&1)&&zfunc==0x207){UILOG("drop-fvf-zalways");return;}
    if(!data||count<3||count>4096||stride<20)return;data=normGpu(data);const uint8_t*base=(const uint8_t*)GuestPtrRawConst(data,(size_t)count*stride);if(GuestMemoryFaultPending()||!base)return;
    bool fvf=(g_curVS&1)==0;const ShaderRec*sr=fvf?nullptr:findShader(g_curVS);if(sr&&!isUi(sr)){UILOG("drop-not-ui");return;}
    UILOG(fvf?"fvf":(sr&&sr->fn==techFn(0x17E980))?"flat":"tex");
    bool flat=sr&&sr->fn==techFn(0x17E980);GLuint tex=(fvf||flat)?0:resolveResourceTexture(gStageTex[0],gStagePal[0]);float us=1,vs=1;if(!fvf&&gLastTexLinear){us=1.0f/gLastTexW;vs=1.0f/gLastTexH;}
    auto& ib=gDrawIndices;if(triangulate(prim,count,ib)<3)return;
    RVertex* v=beginDrawVertices(count,ib.size());if(!v)return;uint32_t tint=packTint(g_psc[1]);
#if defined(TJ_HARNESS)
    {   // HARNESS_UILOG_FRAME=n: every UI draw of swap n (texture header, tint, position)
        static const long logFrame=[]{const char* e=std::getenv("HARNESS_UILOG_FRAME");return e?std::strtol(e,nullptr,0):-1;}();
        if(logFrame>=0&&(long)gSwapCount==logFrame){uint32_t hdr[5]{};if(gStageTex[0])guestRead(gStageTex[0],hdr,sizeof hdr);const float*f=(const float*)base;
            std::printf("[uilog] tex=%08X data=%08X fmt=%08X size=%08X tint=%.3f,%.3f,%.3f,%.3f pos=%.3f,%.3f fvf=%u count=%u\n",gStageTex[0],hdr[1],hdr[3],hdr[4],
                g_psc[1][0],g_psc[1][1],g_psc[1][2],g_psc[1][3],fvf?f[0]:f[0],fvf?f[1]:f[1],fvf,count);}
    }
#endif
    static bool loggedFirstUiQuad=false;
    for(uint32_t i=0;i<count;++i){const uint8_t*p=base+(size_t)i*stride;if(fvf){const float*f=(const float*)p;uint32_t c=0xFFFFFFFF;if(stride>=20)std::memcpy(&c,p+16,4);v[i]=makeRV(f[0]/320.0f-1.0f,1.0f-f[1]/240.0f,f[2],1,0,0,c);}else{const float*f=(const float*)p;v[i]=makeRV(f[0]*2-1,f[1]*2-1,0,1,f[3]*us,f[4]*vs,tint);}}
    if(!fvf&&!gActiveTarget&&gLastTexPrompt>=0){
        const unsigned corrected=tj::platform::NormalizePromptVertices(v,count,prim,tj::platform::UnifiedPromptShape(gLastTexPrompt));
        static unsigned logged=0;const unsigned bit=1u<<gLastTexPrompt;
        if(corrected&&!(logged&bit)){logged|=bit;std::printf("[prompt-geometry] original-art=%d guestQuads=%u visibleHeight720=41 aspect-preserved=1\n",gLastTexPrompt,corrected);}
    }
    if(!loggedFirstUiQuad && count>=4){
        loggedFirstUiQuad=true;
        std::printf("[renderer] first UI quad after bridge:\n");
        for(uint32_t i=0;i<4;++i)std::printf("  v%u pos=(%.3f,%.3f) uv=(%.3f,%.3f)\n",i,v[i].x,v[i].y,v[i].u,v[i].v);
    }
    drawBatch(v,count,ib,tex,true,false,false,false,true,true);
}

static void draw3D(uint32_t prim,uint32_t count,uint32_t startVertex,uint32_t idxVa,uint32_t upVa,uint32_t upStride){
    if(gUseDeko){dkhle::draw3D(prim,count,startVertex,idxVa,upVa,upStride);return;}
    tj::timing::Scope renderPhase(tj::timing::RenderPrep);
    HostPhaseTimer timer(gRenderHostTicks);
    if(count<3||count>65535)return;const ShaderRec*sr=findShader(g_curVS);if(!sr||sr->posOff<0)return;bool particle=isParticle(sr);
    // Shadow/resolve passes are already omitted by this semantic renderer.
    // Reject them before hashing textures or transforming all their vertices.
    uint32_t cm=1;guestRead(0xA65CC,&cm,4);if(cm==0)return;
    uint32_t vdata=0,stride=0;if(upVa){vdata=normGpu(upVa);stride=upStride?upStride:(uint32_t)sr->stride;}else{if(!gCurVB||!guestRead(gCurVB+4,&vdata,4))return;vdata=normGpu(vdata);stride=gCurStride?gCurStride:(uint32_t)sr->stride;}if(!vdata||!stride)return;
    auto fits=[&](int off,unsigned bytes){return off<0||((uint64_t)(unsigned)off+bytes<=stride);};
    if(!fits(sr->posOff,12)||!fits(sr->normOff,12)||!fits(sr->uvOff,8)||!fits(sr->uv2Off,8)||!fits(sr->colorOff,4)||!fits(sr->boneRegOff,8)||!fits(sr->boneWtOff,4))return;
    const uint16_t*indices=nullptr;if(idxVa){idxVa=normGpu(idxVa);indices=(const uint16_t*)GuestPtrRawConst(idxVa,(size_t)count*2);if(GuestMemoryFaultPending()||!indices)return;}
    const bool reuse=gConfig.meshReuse&&indices;
    if(reuse)gVertexReuse.Build(indices,count);
    uint32_t baseV=(indices&&!upVa)?gBaseVertex:0,maxVi=0;if(indices){if(reuse)maxVi=gVertexReuse.maxIndex;else for(uint32_t k=0;k<count;++k)if(indices[k]>maxVi)maxVi=indices[k];if((uint64_t)maxVi+baseV>0xFFFFFFFFull)return;maxVi+=baseV;}else{if((uint64_t)startVertex+count-1>0xFFFFFFFFull)return;maxVi=startVertex+count-1;}
    const uint8_t*vbase=(const uint8_t*)GuestPtrRawConst(vdata,((size_t)maxVi+1)*stride);if(GuestMemoryFaultPending()||!vbase)return;
    GLuint tex=resolveResourceTexture(gStageTex[0],gStagePal[0]);float us=1,vs=1;if(gLastTexLinear&&!particle){us=1.0f/gLastTexW;vs=1.0f/gLastTexH;}
    const size_t vertices=reuse?gVertexReuse.source.size():count;
    gMeshReferences+=count;gMeshDecoded+=vertices;
    auto& ib=gDrawIndices;if(triangulate(prim,count,ib,reuse?gVertexReuse.reference.data():nullptr)<3)return;
    RVertex* v=beginDrawVertices(vertices,ib.size());if(!v)return;bool skinned=sr->boneRegOff>=0&&sr->boneWtOff>=0;
    const float* L1=g_vsc[136],*C1=g_vsc[137],*L2=g_vsc[138],*C2=g_vsc[139],*A=g_vsc[135];
    const bool lightNormals=skinned&&sr->normOff>=0&&(C1[0]||C1[1]||C1[2]||C2[0]||C2[1]||C2[2]||A[0]||A[1]||A[2]);
    tj::platform::SkinWeights weights(skinned);
    if(skinned)gSkinDecoded+=vertices;float ox=particle?0:g_vsc[126][0],oy=particle?0:g_vsc[126][1],oz=particle?0:g_vsc[126][2];
    if(!skinned&&!particle){
        const uint16_t* source=indices?(reuse?gVertexReuse.source.data():indices):nullptr;
        tj::platform::DecodeStaticGeometry(v,vertices,source,indices?baseV:startVertex,vbase+sr->posOff,stride,
            sr->uvOff>=0?vbase+sr->uvOff:nullptr,stride,sr->colorOff>=0?vbase+sr->colorOff:nullptr,stride,us,vs);
        gGpuClipVertices+=vertices;
    }else for(uint32_t k=0;k<vertices;++k){uint32_t vi=indices?(uint32_t)(reuse?gVertexReuse.source[k]:indices[k])+baseV:startVertex+k;const uint8_t*src=vbase+(size_t)vi*stride;const float*p=(const float*)(src+sr->posOff);float px=p[0],py=p[1],pz=p[2],nx=0,ny=0,nz=0;if(lightNormals){const float*n=(const float*)(src+sr->normOff);nx=n[0];ny=n[1];nz=n[2];}
        if(skinned){float sx=0,sy=0,sz=0,tw=0,mx=0,my=0,mz=0;for(int b=0;b<4;++b){uint16_t raw=0;std::memcpy(&raw,src+sr->boneRegOff+2*b,2);uint8_t w8=src[sr->boneWtOff+b];if(raw==0xCDCD||!w8)continue;int hw=(int)(int16_t)raw+96;if(hw<0||hw+2>=304)continue;float w=weights.Get(w8);tw+=w;const float*r0=g_vsc[hw],*r1=g_vsc[hw+1],*r2=g_vsc[hw+2];sx+=w*(r0[0]*px+r0[1]*py+r0[2]*pz+r0[3]);sy+=w*(r1[0]*px+r1[1]*py+r1[2]*pz+r1[3]);sz+=w*(r2[0]*px+r2[1]*py+r2[2]*pz+r2[3]);if(lightNormals){mx+=w*(r0[0]*nx+r0[1]*ny+r0[2]*nz);my+=w*(r1[0]*nx+r1[1]*ny+r1[2]*nz);mz+=w*(r2[0]*nx+r2[1]*ny+r2[2]*nz);}}if(tw>.05f){float inv=1/tw;px=sx*inv;py=sy*inv;pz=sz*inv;if(lightNormals){nx=mx*inv;ny=my*inv;nz=mz*inv;}}}
        float vx=px,vy=py,vz=pz,vw=1.0f;
        if(particle){float clip[4];clipPoint(px,py,pz,clip);if(sr->uv2Off>=0){const float*c=(const float*)(src+sr->uv2Off);clip[0]+=c[0]*g_vsc[116][0];clip[1]+=c[1]*-g_vsc[117][1];}float w=clip[3]!=0?clip[3]:1;vx=clip[0]/w;vy=clip[1]/w;vz=clip[2]/w;vw=1.0f;}
        else ++gGpuClipVertices;
        float u=0,vv=0;if(sr->uvOff>=0){const float*uv=(const float*)(src+sr->uvOff);u=uv[0]*us;vv=uv[1]*vs;}uint32_t col=sr->colorOff>=0?*(const uint32_t*)(src+sr->colorOff):0xFFFFFFFFu;
        if(lightNormals){float d1=std::max(0.0f,nx*L1[0]+ny*L1[1]+nz*L1[2]),d2=std::max(0.0f,nx*L2[0]+ny*L2[1]+nz*L2[2]);auto q=[](float f){int z=(int)(f*255+.5f);return(uint32_t)(z<0?0:z>255?255:z);};col=0xFF000000|(q(d1*C1[0]+d2*C2[0]+A[0])<<16)|(q(d1*C1[1]+d2*C2[1]+A[1])<<8)|q(d1*C1[2]+d2*C2[2]+A[2]);}
        v[k]=makeRV(vx,vy,particle?(vz*2.0f-vw):vz,vw,u,vv,col);
    }
    weights.Commit();
    uint32_t zw=1,dst=0x303,au=1,av=1;guestRead(0xA65C0,&zw,4);guestRead(0xA65BC,&dst,4);guestRead(0xA62C0,&au,4);guestRead(0xA62C4,&av,4);
    drawBatch(v,vertices,ib,tex,true,dst==1,true,zw!=0,au==3,av==3,!particle,ox,oy,oz);
}

// --------------------- static-world NV2A pushbuffer parser -------------------
static void runPushBuffer(uint32_t pbVa,uint32_t fixupVa){
    tj::timing::Scope renderPhase(tj::timing::RenderPrep);
    HostPhaseTimer timer(gRenderHostTicks);
    if(!pbVa)return;uint32_t dataVA=0,size=0;if(!guestRead(pbVa+4,&dataVA,4)||!guestRead(pbVa+0xC,&size,4)||!dataVA||size<8)return;dataVA=normGpu(dataVA);uint8_t*data=(uint8_t*)GuestPtrRaw(dataVA,size);if(GuestMemoryFaultPending()||!data)return;
    if(fixupVa){uint32_t fdata=0,fseg=0;if(guestRead(fixupVa+4,&fdata,4)&&guestRead(fixupVa+0xC,&fseg,4)){uint32_t fva=normGpu(fdata+fseg);for(int guard=0;guard<100000;++guard){uint32_t rsz=0,off=0;if(!guestRead(fva,&rsz,4))break;if(rsz==0xFFFFFFFF)break;if(!guestRead(fva+4,&off,4)||rsz>0x10000||(uint64_t)off+rsz>size)break;const void*src=GuestPtrRawConst(fva+8,rsz);if(GuestMemoryFaultPending()||!src)break;std::memcpy(data+off,src,rsz);fva+=8+rsz;}}}
    static uint32_t streamAddr[16]{},streamFmt[16]{},texOff[4]{},texFmt[4]{},palOff[4]{};uint32_t prim=0,zwrite=1,dst=0x303,constDw=0;auto& idx=gPushIndices;idx.clear();uint32_t base28=dataVA&0x0FFFFFFF,pos=0,end=size-4;float*cbase=&g_vsc[0][0];
    tj::platform::PushBufferTextureMemo textureMemo;
    auto flush=[&](){if(!prim||idx.size()<3){idx.clear();return;}int posA=-1,uvA=-1,colA=-1;for(int i=0;i<16;++i){uint32_t f=streamFmt[i],t=f&0xF,c=(f>>4)&0xF;if(!c&&t!=0)continue;if(t==2&&c==3&&posA<0)posA=i;else if(t==2&&c==2&&uvA<0)uvA=i;else if(t==0&&c==4&&colA<0)colA=i;}if(posA<0||!streamAddr[posA]){idx.clear();return;}uint32_t stride=(streamFmt[posA]>>8)&0xFF,uStride=uvA>=0?(streamFmt[uvA]>>8)&0xFF:0,cStride=colA>=0?(streamFmt[colA]>>8)&0xFF:0;if(!stride){idx.clear();return;}uint32_t pva=normGpu(streamAddr[posA]),uva=uvA>=0?normGpu(streamAddr[uvA]):0,cva=colA>=0?normGpu(streamAddr[colA]):0,maxVi=0;if(stride<12||(uva&&uStride<8)||(cva&&cStride<4)){idx.clear();return;}uint32_t minVi=0;tj::platform::IndexMinMax(idx.data(),idx.size(),&minVi,&maxVi);const uint8_t*pbase=(const uint8_t*)GuestPtrRawConst(pva,((size_t)maxVi+1)*stride);if(GuestMemoryFaultPending()||!pbase){idx.clear();return;}const uint8_t*ubase=uva?(const uint8_t*)GuestPtrRawConst(uva,((size_t)maxVi+1)*uStride):nullptr;const uint8_t*cbasep=cva?(const uint8_t*)GuestPtrRawConst(cva,((size_t)maxVi+1)*cStride):nullptr;if(GuestMemoryFaultPending()){idx.clear();return;}
        uint32_t colorMask=0;guestRead(0xA65CC,&colorMask,4);if(!colorMask){idx.clear();return;}
        bool textureHit=false;
        GLuint tex=textureMemo.Get(texOff[0],texFmt[0],palOff[0],[&](){return resolveRawTexture(texOff[0],texFmt[0],palOff[0]);},&textureHit);
        if(textureHit){++gTextureRequests;++gTextureCacheHits;}
        if(gUseDeko){dkhle::pushbufferDraw(prim,idx,pbase,stride,ubase,uStride,cbasep,cStride,tex,zwrite,dst,minVi,maxVi);idx.clear();return;}
        float ox=g_vsc[126][0],oy=g_vsc[126][1],oz=g_vsc[126][2];
        const bool reuse=gConfig.meshReuse;if(reuse)gVertexReuse.Build(idx.data(),idx.size(),(uint16_t)maxVi);
        const size_t vertices=reuse?gVertexReuse.source.size():idx.size();gMeshReferences+=idx.size();gMeshDecoded+=vertices;
        auto& tri=gDrawIndices;
        if(triangulate(prim,(uint32_t)idx.size(),tri,reuse?gVertexReuse.reference.data():nullptr)>=3){
            RVertex* v=beginDrawVertices(vertices,tri.size());if(!v){idx.clear();return;}
            tj::platform::DecodeStaticGeometryUnscaled(v,vertices,reuse?gVertexReuse.source.data():idx.data(),0,
                pbase,stride,ubase,uStride,cbasep,cStride);
            gGpuClipVertices+=vertices;
            drawBatch(v,vertices,tri,tex,true,dst==1,true,zwrite!=0,false,false,true,ox,oy,oz);++gPbDraws;
        }
        idx.clear();};
    for(int guard=0;guard<4000000&&pos+4<=end;++guard){uint32_t dw=*(uint32_t*)(data+pos);if(dw&1){uint32_t target=dw&0x0FFFFFFE;if(target<base28||target-base28>=end)break;pos=target-base28;continue;}uint32_t count=(dw>>18)&0x7FF,method=dw&0x1FFC;bool noinc=(dw&0x40000000)!=0;if(pos+4+4*count>end||dw==0)break;const uint32_t*pay=(const uint32_t*)(data+pos+4);switch(method){case 0x1EA4:if(count)constDw=pay[0]*4;break;case 0x0B80:for(uint32_t k=0;k<count&&constDw<304*4;++k)cbase[constDw++]=((const float*)pay)[k];++gVscVersion;break;case 0x17FC:if(count){if(pay[0]){flush();prim=pay[0];idx.clear();}else flush();}break;case 0x1800:tj::platform::AppendPackedIndices(idx,pay,count);break;case 0x1808:tj::platform::AppendSingleIndices(idx,pay,count);break;case 0x1810:tj::platform::AppendRangeIndices(idx,pay,count);break;case 0x035C:if(count)zwrite=pay[0];break;case 0x0348:if(count)dst=pay[0];break;default:if(!noinc&&count&&method>=0x1720&&method<0x1760){for(uint32_t k=0;k<count;++k){uint32_t i=(method-0x1720)/4+k;if(i<16)streamAddr[i]=pay[k];}}else if(!noinc&&count&&method>=0x1760&&method<0x17A0){for(uint32_t k=0;k<count;++k){uint32_t i=(method-0x1760)/4+k;if(i<16)streamFmt[i]=pay[k];}}else if(method>=0x1B00&&method<0x1C00){uint32_t st=(method-0x1B00)>>6,sub=(method-0x1B00)&0x3F;if(st<4&&count){if(sub==0){texOff[st]=pay[0];if(count>=2)texFmt[st]=pay[1];}else if(sub==4)texFmt[st]=pay[0];else if(sub==0x20)palOff[st]=pay[0];}}break;}pos+=4+4*count;}flush();
}

#include "runtime/gfx/dk_hle.inc"
static bool gfxSwap(){
    if(gUseDeko){tj::gfx::DkPollOutputMode();tj::gfx::DkPresent();return true;}
    return eglSwapBuffers(gEglDisplay,gEglSurface)==EGL_TRUE;
}

// --------------------- platform hook dispatcher ------------------------------
constexpr uint32_t kFakeDevice=0x000A6760u;
enum PlatformHook:uint32_t{H_Init3D=1,H_CreateDevice,H_Clear,H_Swap,H_ResourceRelease,H_SetTexture,H_SetStreamSource,H_SetIndices,H_SetPalette,H_LockRect,H_SetVS,H_SetPS,H_CreateVS,H_CreatePS,H_SetVSConst4,H_SetVSConst1,H_SetPSConst,H_SetVSConstN,H_LoadVS,H_SelectVS,H_SetVSInput,H_DrawVUP,H_DrawV,H_DrawIV,H_DrawIVUP,H_RunPB,H_RttBegin,H_RttContinue,H_RttEnd,H_XInit,H_XChanges,H_XOpen,H_XClose,H_XGetState,H_XSetState,H_XCaps};
uint64_t gPlatformCalls=0;uint32_t gLastPlatformHook=0;uint64_t gHookCounts[64]{};
constexpr uint32_t kScratchPushSize = tj::platform::BridgeMemory::PushBytes;
uint32_t gHeadlessPush=0,gHeadlessPushLimit=0,gHeadlessLockScratch=0;
static const char* platformHookName(uint32_t id){
    static const char* n[]={"?","Init3D","CreateDevice","Clear","Swap","ResourceRelease","SetTexture","SetStreamSource","SetIndices","SetPalette","LockRect","SetVS","SetPS","CreateVS","CreatePS","SetVSConst4","SetVSConst1","SetPSConst","SetVSConstN","LoadVS","SelectVS","SetVSInput","DrawVUP","DrawV","DrawIV","DrawIVUP","RunPB","RttBegin","RttContinue","RttEnd","XInit","XChanges","XOpen","XClose","XGetState","XSetState","XCaps"};
    return id<sizeof(n)/sizeof(n[0])?n[id]:"?";
}
static PadState gGamePad,gPlayers[4],gHandheldPad;
static uint32_t gControllerEpoch=0,gReassignOld=0;
static bool gPendingReassign=false;
static uint32_t gConnected=0,gReportedConnected=0;static bool gPadReady=false;
static unsigned gPlayableControllerSlots=4;
static tj::platform::ControllerSlots gControllerSlots;
static uint32_t gControllerStyles[4]{};
static bool gControllerDocked=false,gPairingSingleMode=false;
static bool gUserAbort=false;
static uint64_t gHostPollLastTick=0;
static int featureTitleConfirm(unsigned port,uint64_t buttons);
static const PadState* playerPad(unsigned slot);
static tj::platform::ControllerSample playerSample(unsigned slot);
static uint32_t connectedControllers();
static int featureScreen();
static bool showControllerPairing(unsigned maxPlayers=4,unsigned humans=0);
static void drawProfileOverlayFrame();
static void tourLoadProfile();
static void closeProfileKeyboard(const char* reason="shutdown");
static bool profileKeyboardAlive();
static bool gAfterPairingNeutral[4]{};

static bool gameHostPoll(uint64_t guestSteps, uint32_t eip){
    tj::timing::Scope pollPhase(tj::timing::HostPoll);
    if(gUserAbort)return true;
    pumpAudioTimed();
    if(!appletMainLoop()){gUserAbort=true;return true;}
    if(!gPadReady) return false;
    padUpdate(&gGamePad);
    const u64 held = padGetButtons(&gGamePad);
    const u64 down = padGetButtonsDown(&gGamePad);
    // Preserve PLUS as the game/Xbox START button.  The host emergency exit is
    // ZL+ZR+PLUS so debugging can always escape even if the guest stops swapping.
    if((down & HidNpadButton_Plus) && (held & HidNpadButton_ZL) && (held & HidNpadButton_ZR)){
        gUserAbort=true;
        std::printf("[host] emergency exit requested at eip=%08X guestSteps=%llu swaps=%u\n",
            eip,(unsigned long long)guestSteps,gSwapCount);
        std::fflush(stdout);
        return true;
    }
    // v0.94: the hidden host OPTIONS menu (L+R+Minus / SL+SR) is gone; ACHIEVEMENTS is a
    // row of the game's own OPTIONS screen and difficulty lives in FIGHT SETTINGS.
    connectedControllers();
    if(gUserAbort)return true;
    const uint64_t now=armGetSystemTick(), freq=armGetSystemTickFreq();
    if(!gHostPollLastTick) gHostPollLastTick=now;
    if(freq && now-gHostPollLastTick>=freq){
        gHostPollLastTick=now;
        uint64_t jb=0,je=0,ji=0,js=0; EngineJitStats(&jb,&je,&ji,&js); uint64_t ne=0,nf=0,nb=0,nfl=0; EngineJitNativeStats(&ne,&nf,&nb,&nfl);
        std::printf("[heartbeat] swaps=%u eip=%08X guestSteps=%llu draws=%llu jitEntries=%llu jitInsns=%llu side=%llu native=%llu emitFail=%llu codeKB=%llu\n",
            gSwapCount,eip,(unsigned long long)guestSteps,(unsigned long long)gRealDraws,
            (unsigned long long)je,(unsigned long long)ji,(unsigned long long)js,
            (unsigned long long)ne,(unsigned long long)nf,(unsigned long long)(nb>>10));
        std::fflush(stdout);
    }
    return false;
}
static bool write32(uint32_t va,uint32_t v){return guestWrite(va,&v,4);}static bool stubReturn0Guest(uint32_t va,uint16_t retN,const char*){uint8_t code[5]={0x31,0xC0,0xC3,0,0};uint32_t n=3;if(retN){code[2]=0xC2;code[3]=(uint8_t)retN;code[4]=(uint8_t)(retN>>8);n=5;}if(!guestWrite(va,code,n))return false;EngineInvalidateCode(va,n);return true;}
static bool patchMakeSpaceGuest(uint32_t va){
    // D3D state helpers call MakeSpace only when PUT >= LIMIT and expect EAX to be a
    // writable pushbuffer pointer on return.  A plain xor-eax/ret stub returns NULL and
    // makes the next helper write to guest VA 0.  Reset the scratch ring instead.
    uint8_t code[11] = {0xB8,0,0,0,0, 0xA3,0x60,0x67,0x0A,0x00, 0xC3};
    std::memcpy(&code[1], &gHeadlessPush, 4);
    if(!guestWrite(va,code,sizeof(code))) return false;
    EngineInvalidateCode(va,sizeof(code));
    return true;
}
static bool patchPlatformHook(uint32_t va,uint32_t id,const char*name){
    // Several Xbox DSOUND exports are adjacent 5-byte tail jumps. PUSH imm32;
    // RET is 6 bytes and overwrites the next export (ABCF0 -> ABCF5), or its own
    // RET is overwritten by the following hook (AAE8C -> AAE91 -> AAE96).
    // JMP rel32 fits the original export and leaves the caller's stack intact.
    uint8_t code[5]={0xE9,0,0,0,0};
    const uint32_t dest=kHookBase|id,relative=dest-(va+sizeof code);
    std::memcpy(code+1,&relative,4);
    if(!guestWrite(va,code,sizeof code))return false;
    EngineInvalidateCode(va,sizeof code);
    std::printf("[plat] hook %-28s %08X -> %08X (5-byte JMP)\n",name,va,dest);
    return true;
}
static void seedPresentGlobals(int w=640,int h=480){
    if(gHeadlessPush){
        write32(kFakeDevice+0x00,gHeadlessPush);
        write32(kFakeDevice+0x04,gHeadlessPushLimit);
    }
    write32(kFakeDevice+0x20,(uint32_t)w);
    write32(kFakeDevice+0x24,(uint32_t)h);
}
__attribute__((noinline)) static bool setupDeviceGuest(){
    // This is emulation scratch, not an Xbox allocation. Charging 32 MiB to
    // gContig consumed half the game's physical pool before its first stage.
    gHeadlessPush = tj::platform::BridgeMemory::Begin;
    gHeadlessLockScratch = tj::platform::BridgeMemory::Lock;
    GuestPtrRaw(gHeadlessPush,kScratchPushSize);
    GuestPtrRaw(gHeadlessLockScratch,tj::platform::BridgeMemory::LockBytes);
    if(GuestMemoryFaultPending())return false;

    auto* dev = GuestPtr<uint8_t>(kFakeDevice, 0x2490);
    if (GuestMemoryFaultPending() || !dev) return false;
    std::memset(dev, 0, 0x2490);

    // Mirror the upstream Android/PC bridge's fixed Xbox CDevice setup.  A number of
    // unhooked D3D helper functions read the singleton through [0x000A6758] and then
    // touch fields inside the fixed CDevice at 0x000A6760.  Leaving g_pDevice==0 makes
    // those helpers dereference tiny addresses such as 0x000019F4.
    gHeadlessPushLimit = gHeadlessPush + kScratchPushSize - 0x10000u;
    write32(kFakeDevice + 0x0000, gHeadlessPush);          // pushbuffer PUT
    write32(kFakeDevice + 0x0004, gHeadlessPushLimit);     // pushbuffer LIMIT
    write32(kFakeDevice + 0x0790, kFakeDevice + 0x2000);  // shader-state pointer
    write32(kFakeDevice + 0x195C, 0x00000007u);            // backbuffer format
    write32(kFakeDevice + 0x1A04, kFakeDevice + 0x1A14);  // RT surface pointer
    write32(kFakeDevice + 0x1A18, 0xFFFFFFFFu);            // RT surface Data marker

    write32(0x000A6758u, kFakeDevice);  // D3D8 internal g_pDevice
    write32(0x015CA804u, kFakeDevice);  // game device gate
    write32(0x015CA800u, kFakeDevice);  // IDirect3D8 object / non-null gate

    seedPresentGlobals();
    write32(0xA65CC,0x01010101);write32(0xA65C0,1);write32(0xA65B8,0x302);write32(0xA65BC,0x303);
    std::printf("[plat] fixed CDevice=%08X g_pDevice=%08X push=%08X..%08X\n",
                kFakeDevice, kFakeDevice, gHeadlessPush, gHeadlessPushLimit);
    return !GuestMemoryFaultPending();
}
static int fmtPitch(int fmt,int width){if(fmt==0x0C)return 2*std::max(4,width);if(fmt==0x0E||fmt==0x0F)return 4*std::max(4,width);return width*fmtBpp(fmt)/8;}
static uint32_t connectedControllers(){
    std::array<tj::platform::ControllerSource,5> sources{};
    for(unsigned i=0;i<4;++i){padUpdate(&gPlayers[i]);sources[i]={padIsConnected(&gPlayers[i]),padIsHandheld(&gPlayers[i]),padGetStyleSet(&gPlayers[i])};}
    padUpdate(&gHandheldPad);sources[4]={padIsConnected(&gHandheldPad),padIsHandheld(&gHandheldPad)&&(padGetStyleSet(&gHandheldPad)&HidNpadStyleTag_NpadHandheld)!=0,padGetStyleSet(&gHandheldPad)};
    const bool docked=appletGetOperationMode()==AppletOperationMode_Console;
    const auto next=tj::platform::AssignControllerSlots(sources,docked,gPlayableControllerSlots);
    bool changed=next.source!=gControllerSlots.source||docked!=gControllerDocked;
    for(unsigned i=0;i<4;++i){const auto style=next.source[i]<0?0:sources[next.source[i]].style;changed|=style!=gControllerStyles[i];gControllerStyles[i]=style;}
    if(changed){
        gReassignOld|=gConnected;gPendingReassign=true;++gControllerEpoch;
        for(auto& neutral:gAfterPairingNeutral)neutral=true;
        std::printf("[controllers] epoch=%u removed=%X inserted=%X docked=%u attached=%u sources=%d/%d/%d/%d\n",gControllerEpoch,gConnected,next.mask,docked,next.attached,next.source[0],next.source[1],next.source[2],next.source[3]);
    }
    gControllerSlots=next;gControllerDocked=docked;gConnected=next.mask;return gConnected;
}
static const PadState* playerPad(unsigned slot){
    static const PadState disconnected{};if(slot>=4)return &disconnected;
    const auto source=gControllerSlots.source[slot];return source==4?&gHandheldPad:source>=0?&gPlayers[source]:&disconnected;
}
static tj::platform::ControllerSample playerSample(unsigned slot){
    const auto* p=playerPad(slot);auto l=padGetStickPos(p,0),r=padGetStickPos(p,1);
    return {padGetButtons(p),l.x,l.y,r.x,r.y,padGetStyleSet(p),padIsConnected(p)};
}
static void resetControllerSlots(){
    gReassignOld|=gConnected;gPendingReassign=true;gReportedConnected=0;++gControllerEpoch;
    for(unsigned i=0;i<4;++i)padInitializeWithMask(&gPlayers[i],1ull<<i);
    padInitialize(&gHandheldPad,HidNpadIdType_Handheld);padInitializeDefault(&gGamePad);
    connectedControllers();
    std::printf("[controllers] reassigned epoch=%u old=%X connected=%X\n",gControllerEpoch,gReassignOld,gConnected);
    for(unsigned i=0;i<4;++i)if(gConnected&(1u<<i))std::printf("[controllers] slot=%u style=%X\n",i+1,(unsigned)padGetStyleSet(playerPad(i)));
}
static bool gControllerAppletBusy=false;static unsigned gControllerAppletSeq=0;
static bool showControllerPairing(unsigned maxPlayers,unsigned humans){
    const unsigned seq=++gControllerAppletSeq;
    if(gControllerAppletBusy){std::printf("[controllers-applet] seq=%u duplicate request ignored (applet already running)\n",seq);return false;}
    gControllerAppletBusy=true;
    // Only one library applet may run at a time: end the inline name keyboard first.
    const bool keyboardWasAlive=profileKeyboardAlive();
    if(keyboardWasAlive)closeProfileKeyboard("before-controller-applet");
    const unsigned slots=maxPlayers>=1&&maxPlayers<=4?maxPlayers:4;
    connectedControllers();const auto plan=tj::platform::PlanControllerSupport(gControllerSlots.attached,slots,humans);
    HidLaControllerSupportArg arg;hidLaCreateControllerSupportArg(&arg);
    arg.hdr.player_count_min=plan.minimum;arg.hdr.player_count_max=plan.maximum;arg.hdr.enable_take_over_connection=1;
    arg.hdr.enable_left_justify=1;arg.hdr.enable_permit_joy_dual=1;
    arg.hdr.enable_single_mode=plan.single;
    HidLaControllerSupportResultInfo result{};
    const u32 hos=hosversionGet();
    std::printf("[controllers-applet] seq=%u begin swap=%u route=system focus=%u keyboardWasAlive=%u keyboardAlive=%u hos=%u.%u.%u "
        "attached=%X connected=%X gameSlots=%u requestedHumans=%u min=%d max=%d single=%u takeOver=%u leftJustify=%u joyDual=%u\n",
        seq,gSwapCount,(unsigned)appletGetFocusState(),keyboardWasAlive,profileKeyboardAlive(),hos>>16,(hos>>8)&255,hos&255,
        gControllerSlots.attached,gConnected,slots,humans,arg.hdr.player_count_min,arg.hdr.player_count_max,arg.hdr.enable_single_mode,
        arg.hdr.enable_take_over_connection,arg.hdr.enable_left_justify,arg.hdr.enable_permit_joy_dual);
    gGameplayLog.Durable("controller-applet-begin");   // on the card before the system applet starts
    const uint64_t start=armGetSystemTick();
    // System route forces ControllerSupport even with connected pads; false
    // avoids the qlaunch Controllers landing menu. Do not fall back to settings.
    Result rc=hidLaShowControllerSupportForSystem(&result,&arg,false);
    const double ms=(armGetSystemTick()-start)*1000.0/armGetSystemTickFreq();
    if(R_SUCCEEDED(rc)){gPlayableControllerSlots=slots;gPairingSingleMode=plan.single;}
    std::printf("[controllers-applet] seq=%u end rc=%08X (%04u-%04u) ms=%.0f players=%d selectedId=%u focus=%u\n",seq,rc,2000+R_MODULE(rc),R_DESCRIPTION(rc),ms,
        result.player_count,result.selected_id,(unsigned)appletGetFocusState());
    resetControllerSlots();
    for(auto& neutral:gAfterPairingNeutral)neutral=true;
    std::printf("[controllers-applet] route=system supportMode=0 qlaunchMenu=0 rc=%08X gameSlots=%u min=%u max=%u single=%u requestedHumans=%u players=%d selectedId=%u visualHardwareVerified=0\n",rc,slots,plan.minimum,plan.maximum,plan.single,humans,result.player_count,result.selected_id);
    gGameplayLog.Durable("controller-applet-end");
    gControllerAppletBusy=false;
    return R_SUCCEEDED(rc);
}
static bool probeGuest(uint32_t va,void* out,size_t n){
    const auto base=GuestBase();const uint64_t size=GuestSize();
    if(va<base||n>size||(uint64_t)va-base>size-n||GuestMemoryFaultPending())return false;
    std::memcpy(out,(const uint8_t*)GuestHostBase()+va-base,n);return true;
}
static int featureScreen(){
    uint8_t mode=0;uint32_t master=0,fe=0;uint8_t screen=0;
    if(!probeGuest(0x184661,&mode,1)||mode!=3||!probeGuest(0x15C470C,&master,4)||!master||
        !probeGuest(master+0x4D4,&fe,4)||!fe||!probeGuest(fe,&screen,1))return -1;
    return screen;
}
static GLuint gMenuTextures[6]{};
// Slots: 1 original backdrop (BG1, blue), 2 original font, 3 v0.91 tournament UI atlas (with
// mips), 4 the red backdrop (BG2) used when the game's menu theme is red, 5 the startup
// final CRT intro frame until the game draws its own loading screen.
static bool uploadMenuTexture(unsigned slot,const tj::assets::DecodedTexture& image){
    if(slot<1||slot>5||!image.ok||image.rgba.size()!=(size_t)image.width*image.height)return false;
    const bool mips=slot==3;
    std::vector<uint8_t> rgba(image.rgba.size()*4);
    for(size_t i=0;i<image.rgba.size();++i){const uint32_t c=image.rgba[i];rgba[i*4]=c>>16;rgba[i*4+1]=c>>8;rgba[i*4+2]=c;rgba[i*4+3]=c>>24;}
    if(gUseDeko){
        if(gMenuTextures[slot])tj::gfx::DkTextureDestroy(gMenuTextures[slot]);
        gMenuTextures[slot]=tj::gfx::DkTextureCreate(image.width,image.height,mips?0:1);
        return gMenuTextures[slot]&&tj::gfx::DkTextureUpload(gMenuTextures[slot],rgba.data());
    }
    flushDrawQueue(false);if(gMenuTextures[slot])glDeleteTextures(1,&gMenuTextures[slot]);
    glGenTextures(1,&gMenuTextures[slot]);glBindTexture(GL_TEXTURE_2D,gMenuTextures[slot]);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,mips?GL_LINEAR_MIPMAP_LINEAR:GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,image.width,image.height,0,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());if(mips)glGenerateMipmap(GL_TEXTURE_2D);gDrawState=DrawState{};
    return glGetError()==GL_NO_ERROR;
}
// Consecutive quads on the same texture go out as one indexed draw (a tournament
// bracket is a few thousand quads: one draw per texture run, not one per quad).
static void drawMenuQuads(const std::vector<tj::platform::MenuQuad>& quads){
    GLint program=0;GLboolean mask[4]{GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE};
    if(!gUseDeko){glGetIntegerv(GL_CURRENT_PROGRAM,&program);glGetBooleanv(GL_COLOR_WRITEMASK,mask);
    glUseProgram(gRProg);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);gDrawState=DrawState{};}
    static std::vector<uint16_t> indices;
    for(size_t i=0;i<quads.size();){
        const unsigned tex=quads[i].texture;if(tex>5||(tex&&!gMenuTextures[tex])){++i;continue;}
        size_t j=i;while(j<quads.size()&&quads[j].texture==tex&&j-i<8192)++j;
        const size_t n=j-i;RVertex* v=beginDrawVertices(n*4,n*6);
        if(!v){static unsigned fails=0;if(++fails<=8)std::printf("[menu-draw] WARNING vertex allocation failed quads=%zu texture=%u\n",n,tex);break;}
        indices.resize(n*6);
        for(size_t k=0;k<n;++k){const auto&q=quads[i+k];
            const float x=q.x/640.f-1.f,y=1.f-q.y/360.f,w=q.w/640.f,h=q.h/360.f;
            v[k*4]=makeRV(x,y,0,1,q.u0,q.v0,q.color);v[k*4+1]=makeRV(x+w,y,0,1,q.u1,q.v0,q.color);
            v[k*4+2]=makeRV(x+w,y-h,0,1,q.u1,q.v1,q.color);v[k*4+3]=makeRV(x,y-h,0,1,q.u0,q.v1,q.color);
            const uint16_t b=(uint16_t)(k*4);uint16_t* ix=&indices[k*6];ix[0]=b;ix[1]=b+1;ix[2]=b+2;ix[3]=b;ix[4]=b+2;ix[5]=b+3;}
        drawBatch(v,n*4,indices,tex?gMenuTextures[tex]:0,true,false,false,false,true,true);
        i=j;
    }
    flushDrawQueue(false);if(!gUseDeko){glColorMask(mask[0],mask[1],mask[2],mask[3]);glUseProgram(program);gDrawState=DrawState{};}
}
// v1.0: the owner's eight-second HTML CRT intro, rendered offline into lossless
// delta frames. No browser, audio engine or input/pairing changes in the player.
extern "C" { extern const uint8_t tj_startup_crt_begin[],tj_startup_crt_end[]; }
static tj::platform::IntroHandoff gIntroHandoff;
static uint64_t gLoadingFrameTick=0;
static unsigned gBootSplashFrames=0;
static bool gStartupCancelled=false;
static tj::platform::BootProgress gBootProgress;
static uint64_t guestDrawCalls(){return gHookCounts[H_DrawVUP]+gHookCounts[H_DrawV]+gHookCounts[H_DrawIV]+gHookCounts[H_DrawIVUP]+gHookCounts[H_RunPB];}
static uint64_t tickMs(uint64_t since){return (armGetSystemTick()-since)*1000/armGetSystemTickFreq();}
static void drawStartupScreen(){
    std::vector<tj::platform::MenuQuad> q={{0,0,1280,720,0,0,1,1,0xFFFFFFFF,5}};
    drawMenuQuads(q);
}
static bool presentStartupScreen(){
    if(gUseDeko){tj::gfx::DkClearScene(0,0,0,1);tj::gfx::DkTargetBind(0);drawStartupScreen();}
    else{glBindFramebuffer(GL_FRAMEBUFFER,gDefaultFbo);glViewport(0,0,gSceneW,gSceneH);glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT);drawStartupScreen();presentScene();}
    const bool ok=gfxSwap();resumeScene();return ok;
}
static void bootStep(tj::platform::BootStep step,const char* name){
    if(!gBootProgress.Complete(step))return;
    std::printf("[loading-progress] completed=%u total=9 stage=%s\n",gBootProgress.completed,name);
}
// Keep one image alive for the whole sequence. Existing backend upload barriers
// protect the previous frame; no texture creation/destruction on each frame.
static bool updateStartupTexture(const tj::assets::DecodedTexture& image,std::vector<uint8_t>& rgba){
    if(!image.ok)return false;
    if(!gMenuTextures[5])return uploadMenuTexture(5,image);
    rgba.resize(image.rgba.size()*4);
    for(size_t i=0;i<image.rgba.size();++i){const uint32_t c=image.rgba[i];rgba[i*4]=c>>16;rgba[i*4+1]=c>>8;rgba[i*4+2]=c;rgba[i*4+3]=c>>24;}
    if(gUseDeko)return tj::gfx::DkTextureUpload(gMenuTextures[5],rgba.data());
    flushDrawQueue(false);glBindTexture(GL_TEXTURE_2D,gMenuTextures[5]);
    glTexSubImage2D(GL_TEXTURE_2D,0,0,0,image.width,image.height,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
    gDrawState=DrawState{};return glGetError()==GL_NO_ERROR;
}
static bool showStartupWarning(){
    tj::platform::StartupSequence sequence;
    const size_t bytes=(uintptr_t)tj_startup_crt_end-(uintptr_t)tj_startup_crt_begin;
    if(!sequence.Open(tj_startup_crt_begin,bytes)){std::printf("[startup-crt] invalid compiled sequence: %s\n",sequence.Error());return false;}
    // Decode the user's first in-game loading image before starting the intro
    // clock. It becomes an unmodified static cover, not a second animated loader.
    auto loading=tj::platform::LoadNamedMenuTexture(std::string(gAssetRoot)+"/GFX/FE/LOAD_ENB.xmf","LENB");
    std::vector<uint8_t> rgba;
    const uint64_t start=armGetSystemTick();unsigned presented=0,skipped=0;
    bool ok=true;
    while(tickMs(start)<sequence.DurationMs()){
        if(!appletMainLoop()){gStartupCancelled=true;return false;}
        const uint32_t elapsed=(uint32_t)tickMs(start),before=sequence.FramesDecoded();bool changed=false;
        if(!sequence.Advance(elapsed,&changed)){std::printf("[startup-crt] decode failed: %s\n",sequence.Error());ok=false;break;}
        if(changed){
            const unsigned advanced=sequence.FramesDecoded()-before;if(advanced>1)skipped+=advanced-1;
            if(!updateStartupTexture(sequence.Image(),rgba)||!presentStartupScreen()){std::printf("[startup-crt] upload/present failed frame=%u\n",sequence.FramesDecoded());ok=false;break;}
            ++presented;
        }
        const uint64_t now=tickMs(start),next=std::min<uint64_t>(sequence.DurationMs(),(uint64_t)sequence.FramesDecoded()*1000/30);
        if(next>now)svcSleepThread((int64_t)std::min<uint64_t>(next-now,16)*1000000ll);
    }
    std::printf("[startup-crt] durationMs=%llu targetMs=%u decoded=%u presented=%u skipped=%u bytes=%zu ok=%u audio=off\n",
        (unsigned long long)tickMs(start),sequence.DurationMs(),sequence.FramesDecoded(),presented,skipped,bytes,ok);
    if(presented){
        const bool staticCover=loading.ok&&uploadMenuTexture(5,loading)&&presentStartupScreen();
        gIntroHandoff.Begin(guestDrawCalls());gLoadingFrameTick=armGetSystemTick();
        std::printf("[startup-handoff] cover=%s static=1 portBarAnimation=0; native loader takes over once\n",staticCover?"original LOAD_ENB":"last CRT frame (loading image unavailable)");
    }
    return presented!=0;
}
static void showGameLoadingScreen(){
    bootStep(tj::platform::BootStep::GuestRuntime,"guest startup");
    gIntroHandoff.Rebase(guestDrawCalls());
}
static void endBootSplash(const char* why){
    gIntroHandoff.End();
    if(gUseDeko){if(gMenuTextures[5])tj::gfx::DkTextureDestroy(gMenuTextures[5]);}
    else if(gMenuTextures[5]){flushDrawQueue(false);glDeleteTextures(1,&gMenuTextures[5]);}
    gMenuTextures[5]=0;
    std::printf("[loading-screen] %s at swap %u: port covered %u blank frames for %llu ms\n",why,gSwapCount+1,gBootSplashFrames,
        (unsigned long long)(gLoadingFrameTick?tickMs(gLoadingFrameTick):0));
}
static void bootSplashFrame(){
    if(!gIntroHandoff.active)return;
    if(!gIntroHandoff.Cover(guestDrawCalls())){gBootProgress.Complete(tj::platform::BootStep::GuestFrame);std::printf("[loading-progress] completed=9 total=9 stage=game-renderer-handoff\n");endBootSplash("first original game frame; native loader retained");return;}
    ++gBootSplashFrames;
    if(gUseDeko){tj::gfx::DkTargetBind(0);drawStartupScreen();if(gActiveTarget)tj::gfx::DkTargetBind(gActiveTarget->fbo);}
    else{GLint framebuffer=0,viewport[4];glGetIntegerv(GL_FRAMEBUFFER_BINDING,&framebuffer);glGetIntegerv(GL_VIEWPORT,viewport);
        glBindFramebuffer(GL_FRAMEBUFFER,gDefaultFbo);glViewport(0,0,gSceneW,gSceneH);drawStartupScreen();
        glBindFramebuffer(GL_FRAMEBUFFER,framebuffer);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);gDrawState=DrawState{};}
}
// v0.93: the original menus use BG2 (red) instead of BG1 (blue) when the progression
// theme byte 0x16A256 is set (background choice at 0x1F9C0, loading screen LOAD_??R at
// 0x1FCED). Host menus (SAVE PROFILES, OPTIONS, tournaments) follow the same byte.
static bool menuThemeRed(){uint8_t red=0;return probeGuest(0x16A256,&red,1)&&red;}
static void syncMenuTheme(){
    static int last=-1;const bool red=tj::platform::SetHostMenuTheme(menuThemeRed());
    if((int)red!=last){last=red;std::printf("[menu-theme] f=%u %s backdrop (theme byte 0x16A256=%u)\n",gSwapCount,red?"red BG2":"blue BG1",menuThemeRed());}
}
// v0.93: per present, the SaltyNX block (frame time, resolution); once a second, the
// FPS (whole presents in the last second) and the average over the last 10 s.
static void saltyNxFrame(){
    tj::platform::SaltyNxFrame((uint32_t)gSceneW,(uint32_t)gSceneH);
    static uint64_t secondStart=0;static unsigned frames=0;static double history[10]{};static unsigned filled=0,at=0;
    const uint64_t now=armGetSystemTick(),freq=armGetSystemTickFreq();
    if(!secondStart){secondStart=now;return;}
    ++frames;
    if(now-secondStart>=freq){const double fps=frames*(double)freq/(double)(now-secondStart);
        history[at++%10]=fps;filled=std::min(filled+1,10u);double sum=0;for(unsigned i=0;i<filled;++i)sum+=history[i];
        tj::platform::SaltyNxSecond(fps,sum/filled);frames=0;secondStart=now;}
}
static bool configureNativeMenu(){
    uint8_t metrics[0x26C];if(!probeGuest(0xF6400,metrics,sizeof metrics))return false;
    if(!tj::platform::ConfigureHostMenu(gAssetRoot,metrics,sizeof metrics,uploadMenuTexture,drawMenuQuads))return false;
    syncMenuTheme();return true;
}
#include "runtime/platform/feature_guest.inc"
static void memoryLifecycleCheckpoint(){
    static uint64_t audioMatch=~0ull,audioReset=~0ull;
    if(audioMatch!=gMatchEpoch||audioReset!=gRoundResets||(gSwapCount%150u)==0){
        audioMatch=gMatchEpoch;audioReset=gRoundResets;tj::snd::AudioCheckpoint(gMatchEpoch,gRoundResets,featureScreen());
    }
    static int lastScreen=-999;
    // v0.90: GPU image pool, texture and upload-ring use are reported with the guest pools.
    auto gpu=[](const char* phase){if(gUseDeko)tj::gfx::DkPrintStats(phase);};
    if(gMemoryEpoch!=uint32_t(gMatchEpoch)){gMemoryEpoch=uint32_t(gMatchEpoch);reportMemory("match-start");gpu("match-start");}
    if((gSwapCount%150u)==0){const int screen=featureScreen();
        if(screen!=lastScreen){if(screen==4||lastScreen==4){reportMemory(screen==4?"main-menu":"leave-main",screen==4);gpu(screen==4?"main-menu":"leave-main");}lastScreen=screen;}}
    if((gSwapCount%6000u)==0){reportMemory("interval");gpu("interval");}
}
static bool lockRectGuest(CpuState&s,const uint32_t*a){
    ++gTextureMutationEpoch;
    if(!a[0]||a[1]>15||!a[2])return retStd(s,0x80070057u,20);
    uint32_t data=0,fmtWord=0,sizeWord=0;
    if(!guestRead(a[0]+4,&data,4)||!guestRead(a[0]+12,&fmtWord,4)||!guestRead(a[0]+16,&sizeWord,4))return false;
    const int fmt=(fmtWord>>8)&255;
    const unsigned level=a[1],lw=(fmtWord>>20)&15,lh=(fmtWord>>24)&15;
    const unsigned width=sizeWord?(sizeWord&4095)+1:1u<<(lw>level?lw-level:0);
    const unsigned height=sizeWord?((sizeWord>>12)&4095)+1:1u<<(lh>level?lh-level:0);
    const unsigned pitch=sizeWord?((sizeWord>>24)+1)<<6:fmtPitch(fmt,width);
    const unsigned rows=(fmt==0x0C||fmt==0x0E||fmt==0x0F)?(height+3)/4:height;
    const uint64_t needed=uint64_t(pitch)*rows;uint32_t bits=normGpu(data);
    if(!needed)return retStd(s,0x80070057u,20);
    if(data==0||data==0xffffffffu){if(needed>tj::platform::BridgeMemory::LockBytes)return retStd(s,0x80070057u,20);bits=gHeadlessLockScratch;}
    if(!bits||!GuestMemoryContains(bits,size_t(needed))){GuestPtrRaw(bits,size_t(needed));return false;}
    const uint32_t result[2]={pitch,bits};
    if(!guestWrite(a[2],result,sizeof result))return false;
    return retStd(s,0,20);
}
static uint64_t menuButtons(){
    connectedControllers();uint64_t b=0;
    for(unsigned i=0;i<4;++i)if(gConnected&(1u<<i)){
        auto sample=tj::platform::OrientController(playerSample(i));b|=sample.buttons;
        if(sample.lx< -16000)b|=HidNpadButton_Left;if(sample.lx>16000)b|=HidNpadButton_Right;
        if(sample.ly< -16000)b|=HidNpadButton_Down;if(sample.ly>16000)b|=HidNpadButton_Up;
    }
    return b;
}
static bool activateProfile(unsigned slot){
    // Selection happens at the title, before its START is delivered. Guest save
    // loading therefore opens this slot's original-format files naturally.
    for(unsigned i=1;i<128;++i)if(gFiles[i].used&&std::strncmp(gFiles[i].path,gSaveRoot,std::strlen(gSaveRoot))==0)
        if(!closeFileSlot(0x50000000u|i))return false;
    if(!saveAdaptiveModel())return false;
    if(!gProfiles.Select(slot))return false;
    auto root=gProfiles.SaveDirectory(slot);std::snprintf(gSaveRoot,sizeof gSaveRoot,"%s",root.c_str());gProfileChosen=true;
    loadProfileDifficulty();loadAdaptiveModel();tourLoadProfile();achievementsLoadProfile();
    // Reset the exact original 0x74-byte settings/progression blob before the
    // original title transition reloads the selected slot. Force that load even
    // when returning to the title after a different profile was already loaded.
    uint8_t defaults[0x74];if(!probeGuest(0x16A0D0,defaults,sizeof defaults)||
        !guestWrite(0x16A1F8,defaults,sizeof defaults)||!guestWrite(0x15C4698,defaults,sizeof defaults))return false;
    const uint8_t reload=0;const auto master=featureMaster();if(!master||!guestWrite(master+0x1C91D,&reload,1))return false;
    std::printf("[profiles] selected slot=%u independentSaveRoot=slot%u difficulty=%s\n",slot+1,slot+1,tj::platform::DifficultyName(gDifficulty));return true;
}
#include "runtime/platform/profile_overlay.inc"
#include "runtime/platform/player_colors.inc"
#include "runtime/platform/tournament_guest.inc"
#include "runtime/platform/achievements.inc"
#include "runtime/platform/perf_session.inc"
static int featureTitleConfirm(unsigned port,uint64_t buttons){
    static bool held=false;
    if(featureScreen()!=20){held=false;gProfileContinue=false;return 0;}
    if(!gUnifiedInput.MenuApplied(port)){held=true;return 1;}
    if(gProfileOverlay.active)return 1;
    auto ready=[](){const auto master=featureMaster(),fe=featureRead<uint32_t>(master+0x4D4),title=featureRead<uint32_t>(fe+0x54);
        return title&&featureRead<uint32_t>(title+0xE8)>30&&featureRead<uint8_t>(title+0xF9)!=0;};
    if(gProfileContinue){if(port==gProfileContinuePort&&!menuButtons()&&ready()){gProfileContinue=false;return 2;}return 1;}
    const auto confirm=HidNpadButton_Plus|HidNpadButton_A;
    if(!(buttons&confirm)){held=false;return 1;}
    if(held)return 1;held=true;openProfileOverlay(port);return 1;
}

static bool fillXInput(uint32_t handle,uint32_t stateVa){
    if(!stateVa||handle<0x1000||handle>=0x1004)return false;
    unsigned port=handle-0x1000;connectedControllers();if(!(gConnected&(1u<<port)))return false;
    static tj::platform::GameplayShoulders shoulders[4];
    auto raw=playerSample(port);auto sample=tj::platform::OrientController(raw);
    if(gAfterPairingNeutral[port]){
        if(!sample.buttons&&std::abs(sample.lx)<16000&&std::abs(sample.ly)<16000&&std::abs(sample.rx)<16000&&std::abs(sample.ry)<16000)gAfterPairingNeutral[port]=false;
        raw.buttons=sample.buttons=0;sample.lx=sample.ly=sample.rx=sample.ry=0;shoulders[port].Reset();
    }
    sample.buttons=shoulders[port].Apply(sample.buttons,raw.buttons,raw.style,gControllerEpoch,gSwapCount);
    u64 buttons=sample.buttons;uint8_t st[24]{};
    uint16_t dig=0;
    if(buttons&HidNpadButton_Up)dig|=1;if(buttons&HidNpadButton_Down)dig|=2;
    if(buttons&HidNpadButton_Left)dig|=4;if(buttons&HidNpadButton_Right)dig|=8;
    if(buttons&HidNpadButton_Plus)dig|=16;if(buttons&HidNpadButton_Minus)dig|=32;
    if(buttons&HidNpadButton_StickL)dig|=64;if(buttons&HidNpadButton_StickR)dig|=128;
    std::memcpy(st+4,&dig,2);
    const auto master=featureMaster();
    const uint8_t mode=featureRead<uint8_t>(0x184661,0xFF);
    const bool paused=!master||featureRead<uint8_t>(master+0x1C910,1)!=0;
    const auto mapped=gUnifiedInput.MapGuest(port,buttons,mode,paused,gHostMenuOpen,master!=0);
    if(port==0){static unsigned previous=~0u;const unsigned context=mode|((unsigned)paused<<8)|((unsigned)gHostMenuOpen<<9);
        if(context!=previous){previous=context;std::printf("[input-context] mode=%u paused=%u host=%u applied=%s gameplayXboxABXY=SwitchBAYX menus=A-confirm/B-back\n",mode,paused,gHostMenuOpen,gUnifiedInput.MenuApplied(port)?"menu":"gameplay");}}
    tj::platform::WriteXboxAnalog(mapped,buttons,st+6);
    {static tj::platform::AttractInput attract;const uint32_t fe=master?featureRead<uint32_t>(master+0x4D4):0;
        const uint8_t family=fe?featureRead<uint8_t>(fe+0x502,255):255;
        attract.Apply(port,buttons,mode,family,gHostMenuOpen,gControllerEpoch,st);}
    const int titleResult=gProfilesReady?featureTitleConfirm(port,buttons):0;
    if(titleResult){dig=titleResult==2?16:0;std::memcpy(st+4,&dig,2);std::memset(st+6,0,8);}
    int16_t axes[]={(int16_t)tj::platform::ClampStick(sample.lx),(int16_t)tj::platform::ClampStick(sample.ly),(int16_t)tj::platform::ClampStick(sample.rx),(int16_t)tj::platform::ClampStick(sample.ry)};std::memcpy(st+14,axes,8);
    tourFilterInput(port,st);
    if(gHostMenuOpen)std::memset(st+4,0,20);
    // XINPUT_GAMEPAD contains eight analog bytes: sticks begin at +14, not +12.
    static uint8_t previous[4][20]{};static uint32_t packets[4]{},epochs[4]{};
    if(epochs[port]!=gControllerEpoch){epochs[port]=gControllerEpoch;std::memset(previous[port],0xA5,20);}
    if(!packets[port]||std::memcmp(previous[port],st+4,20)){++packets[port];std::memcpy(previous[port],st+4,20);}
    std::memcpy(st,&packets[port],4);return guestWrite(stateVa,st,sizeof(st));
}

static uint32_t platformArgReadCount(uint32_t id){
    if(id>=128)return 6; // audio COM/vtable bridge: bounded six-argument ABI
    switch(id){
    case H_CreateDevice:return 6; case H_Clear:return 5;
    case H_SetTexture:return 2; case H_SetStreamSource:return 3; case H_SetIndices:return 2;
    case H_SetPalette:return 2; case H_LockRect:return 3; case H_SetVS:return 1; case H_SetPS:return 1;
    case H_CreateVS:return 3; case H_CreatePS:return 2; case H_SetPSConst:return 3; case H_SetVSConstN:return 1;
    case H_DrawVUP:return 4; case H_DrawV:return 3; case H_DrawIV:return 3; case H_DrawIVUP:return 5;
    case H_RunPB:return 2; case H_RttBegin:return 1; case H_RttContinue:return 1;
    case H_XChanges:return 3; case H_XOpen:return 2; case H_XGetState:return 2; case H_XCaps:return 2;
    default:return 0;
    }
}
static bool platformArgsFast(const CpuState&s,uint32_t id,uint32_t a[6]){
    const uint32_t n=platformArgReadCount(id);if(!n)return true;
    // r5: one translated stack lookup + one tiny memcpy instead of six GuestPtrConst
    // calls on every hook. Heavy arenas invoke close to a thousand hooks per frame.
    const uint32_t* p=GuestPtrConst<uint32_t>(s.r[ESP]+4,n*4);
    if(GuestMemoryFaultPending()||!p)return false;
    std::memcpy(a,p,n*4);return true;
}

bool platformEscape(CpuState&s){uint32_t id=s.eip&0xFFFFu;++gPlatformCalls;gLastPlatformHook=id;if(id<64)++gHookCounts[id];uint32_t a[6]{};if(!platformArgsFast(s,id,a))return false;if(id>=80&&id<128)return featureEscape(s,id);if(id>=128){tj::timing::Scope audioPhase(tj::timing::Audio);HostPhaseTimer timer(gAudioHostTicks);uint32_t eax=0,bytes=0;if(tj::snd::AudioDispatch(id,a,&eax,&bytes))return retStd(s,eax,bytes);return false;}switch(id){
case H_Init3D:seedPresentGlobals();return retCdecl(s,1);
case H_CreateDevice:if(a[5])write32(a[5],kFakeDevice);return retStd(s,0,24);
case H_Clear:{tj::timing::Scope graphicsPhase(tj::timing::Graphics);
    if(gUseDeko){gLastClearFlags=a[2];gLastClearArgb=a[3];float z=1;std::memcpy(&z,&a[4],4);tj::gfx::DkClear(a[2],a[3],z);return retStd(s,0,24);}
    flushDrawQueue(false);applyRenderViewport();glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glDepthMask(GL_TRUE);gDrawState.depthWrite=-1;gLastClearFlags=a[2];gLastClearArgb=a[3];uint32_t c=a[3];glClearColor(((c>>16)&255)/255.0f,((c>>8)&255)/255.0f,(c&255)/255.0f,((c>>24)&255)/255.0f);GLbitfield m=0;if(a[2]&1)m|=GL_COLOR_BUFFER_BIT;if(a[2]&2){float z=1;std::memcpy(&z,&a[4],4);glClearDepthf(z);m|=GL_DEPTH_BUFFER_BIT;}if(a[2]&4)m|=GL_STENCIL_BUFFER_BIT;if(m)glClear(m);return retStd(s,0,24);}
case H_Swap:{if(gSwapCount==0&&gGameplayLog.Capacity()){std::printf("[log] gameplay diagnostics now retained in RAM; clean exit saves them\n");gGameplayLog.Defer();}gClockBoost.Poll();flushDrawQueue(false);if(gActiveTarget)endRenderTarget();bootSplashFrame();drawProfileOverlayFrame();tournamentFrame();achievementsFrame();pumpAudioTimed();++gSwapCount;memoryLifecycleCheckpoint();rendererFrameProbe(gSwapCount);presentScene();uint64_t presentStart=armGetSystemTick();EGLBoolean present;{tj::timing::Scope presentPhase(tj::timing::Present);present=gfxSwap();}resumeScene();recordFrameTiming(gSwapCount,armGetSystemTick()-presentStart);perfSessionFrame();saltyNxFrame();if(!present){++gPresentFailures;if(gPresentFailures<=4||(gPresentFailures%30)==0)std::printf("[present] FAIL swap=%u count=%llu eglError=%04X\n",gSwapCount,(unsigned long long)gPresentFailures,(unsigned)eglGetError());}else if(gSwapCount==2||gSwapCount==30||gSwapCount==600)std::printf("[present] OK swap=%u failures=%llu\n",gSwapCount,(unsigned long long)gPresentFailures);if((gSwapCount%600u)==0u)EngineNativeSnap(gSwapCount);if(gConfig.profile&&(gSwapCount%600u)==0u)EngineProfileSnap(gSwapCount);if((gSwapCount%gConfig.logEvery)==0u){uint64_t jb=0,je=0,ji=0,js=0,ne=0,nf=0,nb=0,nfl=0;EngineJitStats(&jb,&je,&ji,&js);EngineJitNativeStats(&ne,&nf,&nb,&nfl);std::printf("[progress] swaps=%u draws=%llu tex=%llu jitBlocks=%llu jitEntries=%llu jitInsns=%llu side=%llu native=%llu emitFail=%llu codeKB=%llu\n",gSwapCount,(unsigned long long)gRealDraws,(unsigned long long)gTexUploads,(unsigned long long)jb,(unsigned long long)je,(unsigned long long)ji,(unsigned long long)js,(unsigned long long)ne,(unsigned long long)nf,(unsigned long long)(nb>>10));std::fflush(stdout);}if(kStopAfterSwaps && gSwapCount>=kStopAfterSwaps){std::printf("[frame] reached %u swaps: draws=%llu pb=%llu tex=%llu\n",gSwapCount,(unsigned long long)gRealDraws,(unsigned long long)gPbDraws,(unsigned long long)gTexUploads);s.r[EAX]=0;s.eip=kStop;return true;}if(tourSwapReturn(s))return true;return retStd(s,0,4);}
case H_ResourceRelease:++gTextureMutationEpoch;return retStd(s,0,4);
case H_SetTexture:if(a[0]<4)gStageTex[a[0]]=a[1];return retStd(s,0,8);
case H_SetPalette:if(a[0]<4)gStagePal[a[0]]=a[1];return retStd(s,0,8);
case H_SetStreamSource:if(a[0]==0){gCurVB=a[1];gCurStride=a[2];}return retStd(s,0,12);
case H_SetIndices:{gBaseVertex=a[1];if(a[0]){uint32_t d=0;guestRead(a[0]+4,&d,4);write32(0xA62B4,d);}write32(kFakeDevice+0x1C,a[1]);return retStd(s,0,8);}
case H_LockRect:return lockRectGuest(s,a);
case H_SetVS:g_curVS=a[0];return retStd(s,0,4);case H_SetPS:g_curPS=a[0];return retStd(s,0,4);
case H_CreateVS:createVS(a[0],a[1],a[2]);return retStd(s,0,16);case H_CreatePS:recordPixelShader(a[0],gNextPs);if(a[1])write32(a[1],gNextPs);gNextPs+=2;return retStd(s,0,8);
case H_SetVSConst4:{uint32_t reg=s.r[ECX],data=s.r[EDX];if(reg+4<=304&&data){guestRead(data,g_vsc[reg],64);++gVscVersion;}return retCdecl(s,0);}case H_SetVSConst1:{uint32_t reg=s.r[ECX],data=s.r[EDX];if(reg<304&&data){guestRead(data,g_vsc[reg],16);++gVscVersion;}return retCdecl(s,0);}case H_SetVSConstN:{uint32_t reg=s.r[ECX],data=s.r[EDX],cnt=a[0];if(reg<304&&data){uint32_t max=(304-reg)*4;if(cnt>max)cnt=max;guestRead(data,g_vsc[reg],cnt*4);++gVscVersion;}return retStd(s,0,4);}case H_SetPSConst:if(a[1])for(uint32_t i=0;i<a[2]&&a[0]+i<16;++i)guestRead(a[1]+i*16,g_psc[a[0]+i],16);return retStd(s,0,12);
case H_LoadVS:return retStd(s,0,8);case H_SelectVS:return retStd(s,0,8);case H_SetVSInput:return retStd(s,0,12);
case H_DrawVUP:{const ShaderRec*sr=(g_curVS&1)?findShader(g_curVS):nullptr;if(sr&&!isUi(sr))draw3D(a[0],a[1],0,0,a[2],a[3]);else drawUI(a[0],a[1],a[2],a[3]);return retStd(s,0,16);}case H_DrawV:draw3D(a[0],a[2],a[1],0,0,0);return retStd(s,0,12);case H_DrawIV:draw3D(a[0],a[1],0,a[2],0,0);return retStd(s,0,12);case H_DrawIVUP:draw3D(a[0],a[1],0,a[2],a[3],a[4]);return retStd(s,0,20);case H_RunPB:runPushBuffer(a[0],a[1]);return retStd(s,0,8);
case H_RttBegin:{uint32_t res=0;if(a[0])guestRead(a[0]+4,&res,4);if(bindRenderTarget(res)){uint32_t zero=0;guestWrite(0xA65CC,&zero,4);}return retCdecl(s,0);}
case H_RttContinue:bindRenderTarget(a[0]);return retCdecl(s,0);
case H_RttEnd:if(gActiveTarget)endRenderTarget();return retCdecl(s,0);
case H_XInit:return retStd(s,0,8);
case H_XChanges:{uint32_t current=connectedControllers();if(gPendingReassign){gPendingReassign=false;const uint32_t removed=gReassignOld;gReassignOld=0;if(a[1])write32(a[1],0);if(a[2])write32(a[2],removed);gReportedConnected=0;return retStd(s,removed?1:0,12);}uint32_t changed=current^gReportedConnected;if(a[1])write32(a[1],changed&current);if(a[2])write32(a[2],changed&gReportedConnected);gReportedConnected=current;return retStd(s,changed?1:0,12);}
case H_XOpen:{uint32_t mask=connectedControllers();return retStd(s,a[1]<4&&(mask&(1u<<a[1]))?0x1000+a[1]:0,16);}
case H_XClose:return retStd(s,0,4);
case H_XGetState:return retStd(s,fillXInput(a[0],a[1])?0:1167,8);
case H_XSetState:return retStd(s,0,8);case H_XCaps:if(a[1]){uint8_t c[0x19]{};c[0]=1;std::memset(c+4,0xFF,0x11);guestWrite(a[1],c,sizeof(c));}return retStd(s,0,8);default:return false;}}

bool installHeadlessPlatformBridge(){std::printf("\n[plat] installing BULK renderer/input bridge...\n");if(!setupDeviceGuest())return false;seedPresentGlobals();struct H{uint32_t va,id;const char*name;};static const H hs[]={{0x7C6F0,H_Init3D,"SYS_Init3DEnvironment"},{0x95F70,H_CreateDevice,"Direct3D_CreateDevice"},{0x98910,H_Clear,"D3DDevice_Clear"},{0x9B1D0,H_Swap,"D3DDevice_Swap"},{0x95AA0,H_ResourceRelease,"D3DResource_Release"},{0x97F90,H_SetTexture,"D3DDevice_SetTexture"},{0x99570,H_SetStreamSource,"D3DDevice_SetStreamSource"},{0x981D0,H_SetIndices,"D3DDevice_SetIndices"},{0x98140,H_SetPalette,"D3DDevice_SetPalette"},{0x958C0,H_LockRect,"D3DTexture_LockRect"},{0x99950,H_SetVS,"SetVertexShader"},{0x99CC0,H_SetPS,"SetPixelShader"},{0x99200,H_CreateVS,"CreateVertexShader"},{0x99C70,H_CreatePS,"CreatePixelShader"},{0x993A0,H_SetVSConst4,"SetVSConst4"},{0x99340,H_SetVSConst1,"SetVSConst1"},{0x99EC0,H_SetPSConst,"SetPSConst"},{0x99530,H_SetVSConstN,"SetVSConstN"},{0x99450,H_SetVSConstN,"SetVSConstNFast"},{0x99600,H_LoadVS,"LoadVertexShader"},{0x99660,H_SelectVS,"SelectVertexShader"},{0x99AC0,H_SetVSInput,"SetVertexShaderInput"},{0x9B410,H_DrawVUP,"DrawVerticesUP"},{0x9B6C0,H_DrawV,"DrawVertices"},{0x9B760,H_DrawIV,"DrawIndexedVertices"},{0x9B580,H_DrawIVUP,"DrawIndexedVerticesUP"},{0x9A280,H_RunPB,"RunPushBuffer"},{0x82660,H_RttBegin,"RttBegin"},{0x826E0,H_RttContinue,"RttContinue"},{0x82620,H_RttEnd,"RttEnd"},{0xE7E38,H_XInit,"XInitDevices"},{0xE8B09,H_XChanges,"XGetDeviceChanges"},{0xE8BD8,H_XOpen,"XInputOpen"},{0xE8C2E,H_XClose,"XInputClose"},{0xE8E12,H_XGetState,"XInputGetState"},{0xE8E85,H_XSetState,"XInputSetState"},{0xE8C3A,H_XCaps,"XInputGetCapabilities"}};uint32_t n=0;for(auto&h:hs)if(patchPlatformHook(h.va,h.id,h.name))++n;
    struct S{uint32_t va;uint16_t ret;};static const S sync[]={{0x9CA30,8},{0x9CD60,4},{0x97850,0},{0x9CBA0,8},{0x97D60,4}};for(auto&x:sync)stubReturn0Guest(x.va,x.ret,"gpu-sync");patchMakeSpaceGuest(0x9CCE0);static const S ds[]={{0x0a9e41,4},{0x0a9e57,4},{0x0a9e6d,0},{0x0aad45,20},{0x0aad6c,4},{0x0aad84,8},{0x0aada0,8},{0x0aadbc,16},{0x0aade0,4},{0x0aadf8,8},{0x0aae14,12},{0x0aae34,8},{0x0aae50,12},{0x0aae70,8},{0x0aae8c,8},{0x0aae91,8},{0x0aae96,8},{0x0aae9b,16},{0x0aaeb3,0},{0x0aaedc,12},{0x0abb82,8},{0x0abb9e,8},{0x0abbba,12},{0x0abbde,12},{0x0abc02,12},{0x0abc22,20},{0x0abc57,20},{0x0abc8c,12},{0x0abcb0,12},{0x0abcd0,12},{0x0abcf0,8},{0x0abcf5,8},{0x0abcfa,12},{0x0abd12,12},{0x0abd2a,12},{0x0abd2f,20},{0x0abd58,20},{0x0abd81,12},{0x0abd99,12},{0x0ac3bd,8},{0x0ac3d9,12},{0x0ac3f9,8},{0x0ac8d5,4},{0x0acc9c,16},{0x0accc0,12},{0x0acce4,32},{0x0acd2e,20},{0x0acd63,12},{0x0acf29,12},{0x0acf70,8},{0x0acfc7,8}};for(auto&x:ds)stubReturn0Guest(x.va,x.ret,"dsound");if(!tj::snd::AudioInstall({guestRead,guestWrite,allocHeap,audioFileRead},gConfig.audio))return false;
    size_t audioN=0;const auto* audioHooks=tj::snd::AudioHooks(&audioN);for(size_t i=0;i<audioN;++i)if(!patchPlatformHook(audioHooks[i].va,audioHooks[i].id,audioHooks[i].name))return false;
    if(!installFeatureGuestBridge())return false;std::printf("[snd] %zu audio hooks installed; original music/pump entrypoints retained\n",audioN);std::printf("[plat] bulk bridge installed: %u hooks, texture decoder, dynamic meshes, pushbuffers, Switch input\n",n);return !GuestMemoryFaultPending();}


// --------------------- upstream-style direct startup -------------------------
// Android does NOT run the retail Xbox/XAPI entry forever. After mapping the XBE and
// kernel table it builds the game heap, runs the CRT init tables, then jumps straight
// to the game's one-time init/main. Do the same here, but through translated memory.
constexpr uint32_t VA_RtlCreateHeap = 0x00077879u;
constexpr uint32_t VA_rtinit        = 0x000761FBu;
constexpr uint32_t VA_gameInit      = 0x000191F0u;
constexpr uint32_t VA_gameMain      = 0x00019490u;
constexpr uint32_t VA_heapGlobal    = 0x0164CED4u;
constexpr uint32_t VA_preInitHook   = 0x0018270Cu;
constexpr uint32_t VA_xpLo          = 0x000F574Cu;
constexpr uint32_t VA_xpHi          = 0x000F5760u;
constexpr uint32_t VA_xcLo          = 0x000F5710u;
constexpr uint32_t VA_xcHi          = 0x000F5748u;
constexpr uint32_t VA_startScratch  = 0x0FC10000u;

// CRT glue mirrored from upstream port/src/hybrid/crt_glue.cpp. The original
// Xbox LIBCMT keeps per-thread CRT state in Xbox TLS. On a translated ARM host
// that path is not valid, so the upstream Android port replaces __getptd and
// the __xi CRT init with host-side shims. We do the same using guest-visible
// storage and tiny x86 stubs.
constexpr uint32_t VA_getptd       = 0x0008F928u;
constexpr uint32_t VA_xiInit       = 0x0008FAC5u;
constexpr uint32_t VA_mtinitlocks  = 0x0008FBADu;
constexpr uint32_t VA_GetLastError = 0x00074543u;
constexpr uint32_t VA_SetLastError = 0x0007456Bu;
constexpr uint32_t VA_crtPtd       = 0x0FC12000u;
constexpr uint32_t VA_crtLastError = 0x0FC12FF0u;

void initGuestCpu(CpuState& s) {
    std::memset(&s, 0, sizeof(s));
    s.fpu.image[0] = 0x7F; s.fpu.image[1] = 0x02; // CW 0x027F
    s.fpu.image[8] = 0xFF; s.fpu.image[9] = 0xFF; // TW all-empty
}

bool runGuestCall(const char* label, uint32_t va, const uint32_t* args, uint32_t argc,
                  uint64_t maxSteps, uint32_t* outEax = nullptr) {
    GuestMemoryClearFault();
    CpuState s{}; initGuestCpu(s);
    uint32_t sp = kStackTop - 0x8000u;
    s.r[ESP] = sp;
    if (!guestWrite(sp, &kStop, 4)) return false;
    for (uint32_t i = 0; i < argc; ++i)
        if (!guestWrite(sp + 4 + i * 4, &args[i], 4)) return false;
    s.eip = va;
    // Print BEFORE entering the guest.  If generated ARM64 takes down the host process,
    // the log still identifies the exact startup routine we were entering and how much
    // native code had been emitted up to that point.
    uint64_t preNative=0, preEmitFail=0, preCodeBytes=0, preCodeFlushes=0;
    EngineJitNativeStats(&preNative, &preEmitFail, &preCodeBytes, &preCodeFlushes);
    std::printf("[startup] -> %-19s va=%08X native=%llu emitFail=%llu codeKB=%llu\n",
                label, va, (unsigned long long)preNative,
                (unsigned long long)preEmitFail,
                (unsigned long long)(preCodeBytes >> 10));
    std::fflush(stdout);
    const bool traceNative = gConfig.traceInit && (va == 0x0008E1AEu); // __xp[2], the current M2a crash site
    if (traceNative) EngineJitNativeTrace(true, 20000);
    RunResult rr = Run(s, kStop, maxSteps);
    if (traceNative) EngineJitNativeTrace(false, 0);
    if (outEax) *outEax = s.r[EAX];
    std::printf("[startup] %-22s va=%08X kind=%d steps=%llu eip=%08X eax=%08X\n",
                label, va, (int)rr.kind, (unsigned long long)rr.steps, s.eip, s.r[EAX]);
    if (GuestMemoryFaultPending()) {
        std::printf("[startup]   guestmem %s VA=%08X len=%u\n",
                    GuestMemoryFaultWasWrite()?"WRITE":"READ",
                    GuestMemoryFaultAddress(), GuestMemoryFaultLength());
    }
    if (rr.kind != RunResult::Stopped || s.eip != kStop || GuestMemoryFaultPending()) {
        uint32_t ring[24]{}; uint32_t n = EngineEipRing(ring, 24);
        std::printf("[startup]   last %u EIPs:\n ", n);
        for (uint32_t i=0;i<n;++i) std::printf("%08X%s", ring[i], ((i+1)%4)==0?"\n ":" ");
        std::printf("\n");
        return false;
    }
    return true;
}

bool patchGuestCode(uint32_t va, const uint8_t* code, uint32_t len, const char* name) {
    if (!guestWrite(va, code, len)) return false;
    EngineInvalidateCode(va, len);
    std::printf("[crt] patch %-16s @ %08X (%u byte%s)\n", name, va, len, len==1?"":"s");
    return true;
}

bool installCrtGlueTranslated() {
    // A single synthetic _tiddata is sufficient while startup is single-threaded.
    auto* ptd = GuestPtr<uint8_t>(VA_crtPtd, 0x100);
    if (GuestMemoryFaultPending() || !ptd) return false;
    std::memset(ptd, 0, 0x100);
    uint32_t tid = 1, minus1 = 0xFFFFFFFFu, one = 1, mbc = 0x00182EC8u, zero = 0;
    guestWrite(VA_crtPtd + 0x00, &tid, 4);
    guestWrite(VA_crtPtd + 0x04, &minus1, 4);
    guestWrite(VA_crtPtd + 0x14, &one, 4);
    guestWrite(VA_crtPtd + 0x54, &mbc, 4);
    guestWrite(VA_crtLastError, &zero, 4);

    // __getptd(): mov eax, VA_crtPtd ; ret
    uint8_t getptd[6] = {0xB8,0,0,0,0,0xC3};
    std::memcpy(&getptd[1], &VA_crtPtd, 4);
    if (!patchGuestCode(VA_getptd, getptd, sizeof(getptd), "__getptd")) return false;

    // __xi_init(): upstream's native shim does exactly mtinitlocks + getptd.
    // We run those explicitly below, so the table entry itself becomes a no-op.
    const uint8_t retOnly[1] = {0xC3};
    if (!patchGuestCode(VA_xiInit, retOnly, sizeof(retOnly), "__xi_init")) return false;

    // Xbox Get/SetLastError also use TLS. Startup only needs a coherent benign value;
    // keep them FS-free for now. We can upgrade this to a true per-thread slot later.
    const uint8_t getLastError[3] = {0x31,0xC0,0xC3};                 // xor eax,eax ; ret
    const uint8_t setLastError[3] = {0xC2,0x04,0x00};               // ret 4
    if (!patchGuestCode(VA_GetLastError, getLastError, sizeof(getLastError), "GetLastError")) return false;
    if (!patchGuestCode(VA_SetLastError, setLastError, sizeof(setLastError), "SetLastError")) return false;

    std::printf("[crt] synthetic _tiddata @ %08X (ptmbcinfo=%08X)\n", VA_crtPtd, mbc);
    std::printf("[crt] running __mtinitlocks before __rtinit...\n");
    if (!runGuestCall("__mtinitlocks", VA_mtinitlocks, nullptr, 0, 5000000ull)) {
        std::printf("[crt] __mtinitlocks FAILED\n");
        return false;
    }
    std::printf("[crt] translated CRT glue installed.\n");
    return true;
}

bool createGameHeapDirect() {
    uint32_t reserve=0, commit=0;
    if (!guestRead(0x00010134u, &reserve, 4) || !guestRead(0x00010138u, &commit, 4)) return false;
    auto* scratch = GuestPtr<uint8_t>(VA_startScratch, 0x1000);
    if (GuestMemoryFaultPending()) return false;
    std::memset(scratch, 0, 0x1000);
    uint32_t plen=0x30; guestWrite(VA_startScratch, &plen, 4);
    uint32_t a[6] = {2u, 0u, reserve, commit, 0u, VA_startScratch};
    uint32_t heap=0;
    if (!runGuestCall("RtlCreateHeap", VA_RtlCreateHeap, a, 6, 3000000ull, &heap)) return false;
    std::printf("[startup] heap reserve=%08X commit=%08X -> %08X\n", reserve, commit, heap);
    if (!heap) return false;
    return guestWrite(VA_heapGlobal, &heap, 4);
}

bool runInitTable(const char* label, uint32_t lo, uint32_t hi) {
    for (uint32_t p=lo; p<hi; p+=4) {
        uint32_t fn=0; if (!guestRead(p,&fn,4)) return false;
        if (!fn || fn==0xFFFFFFFFu) continue;
        char name[64]; std::snprintf(name,sizeof(name),"%s[%u]",label,(p-lo)/4);
        if (!runGuestCall(name, fn, nullptr, 0, 3000000ull)) return false;
    }
    return true;
}

bool runUpstreamStyleStartup() {
    std::printf("\n=== WOTW r16 optimized ARM64 JIT ===\n");
    std::printf("Skipping retail XAPI bootstrap; matching Android's startup strategy.\n");
    if (!createGameHeapDirect()) { std::printf("[startup] FAIL creating game heap\n"); return false; }
    if (!installCrtGlueTranslated()) { std::printf("[startup] FAIL installing CRT glue\n"); return false; }
    if (!runGuestCall("__rtinit (__xi)", VA_rtinit, nullptr, 0, 5000000ull)) return false;

    uint32_t pre=0; if (!guestRead(VA_preInitHook,&pre,4)) return false;
    if (pre && pre!=0xFFFFFFFFu) {
        if (!runGuestCall("cinit pre-hook", pre, nullptr, 0, 3000000ull)) return false;
    }
    if (!runInitTable("__xp", VA_xpLo, VA_xpHi)) return false;
    if (!runInitTable("__xc", VA_xcLo, VA_xcHi)) return false;
    std::printf("[startup] CRT initializer tables completed.\n");

    if (!installHeadlessPlatformBridge()) {
        std::printf("[startup] FAIL installing bulk platform bridge.\n");
        return false;
    }

    EngineNativeConfigure(gConfig.nativeRegions);

    // Upstream ARM path runs game main directly after startup. game main performs the
    // one-time init itself and then enters the update/render frame loop.
    gSwapCount = 0; kStopAfterSwaps=gConfig.stopAfterSwaps;
    gUserAbort = false; gHostPollLastTick = 0;
    EngineSetHostPoll(gameHostPoll);
    const bool gameRunOk = runGuestCall("game main + frame loop", VA_gameMain, nullptr, 0, gConfig.maxSteps?gConfig.maxSteps:std::numeric_limits<uint64_t>::max());
    EngineSetHostPoll(nullptr);
    if (gUserAbort) {
        std::printf("[startup] host emergency exit completed cleanly at swap=%u.\n", gSwapCount);
        return true;
    }
    if (!gameRunOk) {
        std::printf("[startup] game main hit the next concrete blocker before %u Swap calls.\n", kStopAfterSwaps);
        return false;
    }
    if (kStopAfterSwaps && gSwapCount >= kStopAfterSwaps) {
        std::printf("[startup] REAL GAME LOOP reached %u D3DDevice_Swap calls.\n", gSwapCount);
        return true;
    }
    std::printf("[startup] game main stopped without enough Swap calls (got %u).\n", gSwapCount);
    return false;
}

void waitForExit(){
    PadState pad;padConfigureInput(1,HidNpadStyleSet_NpadStandard);padInitializeDefault(&pad);
    std::printf("\nPress + to exit.\n");
    while(appletMainLoop()){padUpdate(&pad);if(padGetButtonsDown(&pad)&HidNpadButton_Plus)break;consoleUpdate(nullptr);}
}

} // namespace

int main(int argc,char**argv){
    // Bulk renderer build deliberately NEVER initializes the framebuffer console.
    // The standalone EGL probe proved Mesa/EGL is healthy by itself; the prior
    // integrated build still mixed console ownership, EGL ownership and a 256 MiB
    // guest allocation.  Here EGL gets the default NWindow first, and stdout/stderr
    // are redirected to an SD log from the very first useful step.
    char xbePath[1024]{};
    derivePaths(argc,argv,xbePath,sizeof(xbePath));


    char resultPath[1024]{};
    std::snprintf(resultPath, sizeof(resultPath), "%s/bulk_renderer.log", gAppDir);
    char previousPath[1024]{};
    std::snprintf(previousPath, sizeof(previousPath), "%s/bulk_renderer.previous.log", gAppDir);
    int rotateError=0;
    if(!retainPreviousLog(resultPath,previousPath))rotateError=errno?errno:EIO;
    FILE* logf = std::fopen(resultPath, "wb");
    if (logf) {
        std::fflush(stdout);
        dup2(fileno(logf), fileno(stdout));
        dup2(fileno(logf), fileno(stderr));
        setvbuf(stdout, nullptr, _IONBF, 0);
        setvbuf(stderr, nullptr, _IONBF, 0);
    }

    std::printf("00 process started [WOTW-NX 1.0.0; publisher=JohnJames29]\n");
    const Thread* launchThread=threadGetSelf();
    std::printf("[boot-environment] hos=%u.%u.%u appletType=%u codeMemoryHints=%u/%u processPermissionHint=%u stackBytes=%zu\n",
        hosversionGet()>>16,(hosversionGet()>>8)&255,hosversionGet()&255,(unsigned)appletGetAppletType(),
        envIsSyscallHinted(0x4B),envIsSyscallHinted(0x4C),envIsSyscallHinted(0x73),launchThread?launchThread->stack_sz:0);

    if(rotateError)std::printf("[log] previous launch log could not be retained errno=%d\n",rotateError);
    std::printf("01 app=%s\n", gAppDir);
    std::printf("02 assets=%s\n", gAssetRoot);
    std::printf("03 xbe=%s\n", xbePath);

    // r3m: reserve the one allocation that absolutely must remain contiguous BEFORE
    // EGL/Mesa/newlib can fragment the heap. r3k proved the total memory budget fits;
    // r3j/r3l died inside this same memalign only after small binary/layout changes.
    // Reserving now changes no guest mapping semantics: EngineSetGuestWindow is still
    // performed after the XBE is parsed and the backing is cleared at the old point.
    std::printf("03a before early guest reserve bytes=%u\n", (unsigned)kGuestSize);
    // v0.90: one contiguous 256 MiB block covers guest VA 0..0x0FFFFFFF. The 64 KiB
    // below kGuestBase is an inert pad so translated code can address any canonical
    // (28-bit masked) guest address without a bounds check.
    uint8_t* hostAlloc=(uint8_t*)memalign(0x1000,kGuestSize+kGuestBase+0x1000);
    uint8_t* host=hostAlloc?hostAlloc+kGuestBase:nullptr;
    std::printf("03b early guest backing=%p\n", host);
    if(!host){
        std::printf("03c FAIL early guest reserve\n");
        if(logf){std::fflush(logf);std::fclose(logf);}
        return 9;
    }

    // EGL still owns the default NWindow first; only anonymous guest backing has been
    // reserved. No framebuffer console is initialized anywhere in this build.
    // arena has not been allocated yet.
    // v0.90 renderer selection: deko3d by default. wotw.ini renderer=gl, or holding
    // ZL while the game starts, selects the v0.81 GLES renderer (rollback path).
    {
        char earlyCfg[1024];std::snprintf(earlyCfg,sizeof earlyCfg,"%s/wotw.ini",gAppDir);
        const auto early=tj::platform::LoadConfig(earlyCfg);
        gConfig.renderer=early.renderer;gConfig.renderScale=early.renderScale;
        PadState bootPad;padConfigureInput(1,HidNpadStyleSet_NpadStandard);padInitializeDefault(&bootPad);padUpdate(&bootPad);
        const bool holdZl=(padGetButtons(&bootPad)&HidNpadButton_ZL)!=0;
        gUseDeko=gConfig.renderer==1&&!holdZl;
        std::printf("04 renderer=%s ini=%u holdZL=%u renderScale=%u\n",gUseDeko?"deko3d":"gles",gConfig.renderer,holdZl?1u:0u,gConfig.renderScale);
    }
    if(gUseDeko){
        if(!tj::gfx::DkInit(gConfig.renderScale)){
            std::printf("05 deko3d init FAIL (%s); falling back to the GLES renderer\n",tj::gfx::DkLastError());
            tj::gfx::DkShutdown();gUseDeko=false;
        }else{std::printf("05 deko3d init OK\n");
#if defined(TJ_HARNESS)
            if(const char* st=getenv("TJ_DK_SELFTEST"))std::printf("[dk-selftest] result=%u\n",tj::gfx::DkSelfTest((unsigned)std::max(1L,std::strtol(st,nullptr,10)))?1u:0u);
#endif
        }
    }
    if(!gUseDeko){
    std::printf("04 before EGL init\n");
    bool eglOk = initSwitchEgl();
    std::printf("05 EGL init=%s eglError=0x%04X glError=0x%04X\n",
        eglOk ? "OK" : "FAIL", (unsigned)eglGetError(), (unsigned)glGetError());
    if (!eglOk) {
        std::free(hostAlloc);
        if (logf) { std::fflush(logf); std::fclose(logf); }
        return 10;
    }
    if(!rendererInit()){std::printf("05a bulk renderer init FAIL gl=%04X\n",(unsigned)glGetError());std::free(hostAlloc);shutdownSwitchEgl();if(logf){std::fflush(logf);std::fclose(logf);}return 10;}
    std::printf("05a bulk renderer init OK\n");
    }
    // v0.93: the startup warning as soon as a renderer exists (before profile
    // migration, the XBE load and the JIT start).
    const bool bootSplash=showStartupWarning();
    if(gStartupCancelled){std::free(hostAlloc);rendererShutdown();shutdownSwitchEgl();if(logf){std::fflush(logf);std::fclose(logf);}return 0;}
    {   // v0.93: SaltyNX overlays (Status Monitor): FPS / resolution block. Early, while
        // only this thread uses sm. wotw.ini is read again later for everything else.
        char iniPath[1024];std::snprintf(iniPath,sizeof iniPath,"%s/wotw.ini",gAppDir);
        tj::platform::SaltyNxInit(tj::platform::LoadConfig(iniPath).saltynx,gUseDeko);
    }
    padConfigureInput(4,HidNpadStyleSet_NpadStandard);hidSetNpadJoyHoldType(HidNpadJoyHoldType_Horizontal);
    resetControllerSlots();gPadReady=true;
    gProfilesReady=gProfiles.Open(gAppDir)&&gProfiles.MigrateLegacy(std::string(gAppDir)+"/_SAVES");
    gPs2Layout=false; // Unified menu convention; retain legacy settings file without interpreting it.
    std::printf("[profiles] ready=%u migration=copy-verified originals-preserved error=%s\n",gProfilesReady,gProfiles.Error().c_str());
    if(!gProfilesReady){tj::platform::DrawHostMenu("PROFILE STORAGE ERROR",{"ORIGINAL SAVES WERE PRESERVED","SEE wotw-log.txt FOR DETAILS"},-1,gProfiles.Error());presentScene();gfxSwap();svcSleepThread(3000000000LL);std::free(hostAlloc);shutdownSwitchEgl();if(logf){std::fflush(logf);std::fclose(logf);}return 18;}
    bootStep(tj::platform::BootStep::Profiles,"profiles verified");

    // Prove the context is alive before touching WOTW. v0.93: with the game's own
    // loading screen (no blank screen while the port initializes).
    EGLBoolean firstSwap=EGL_TRUE;
    if(!bootSplash){
        if(gUseDeko)tj::gfx::DkClearScene(0,0,0,1.0f);
        else{glClearColor(0,0,0,1.0f);glClear(GL_COLOR_BUFFER_BIT);}
        firstSwap = gfxSwap();
    }
    std::printf("06 pre-game swap=%u eglError=0x%04X glError=0x%04X\n",
        (unsigned)firstSwap,(unsigned)eglGetError(),(unsigned)glGetError());

    if(!fileExists(xbePath)){
        std::printf("07 FAIL missing default.xbe\n");
        if(gUseDeko)tj::gfx::DkClearScene(0.55f,0.05f,0.05f,1.0f);else{glClearColor(0.55f,0.05f,0.05f,1.0f); glClear(GL_COLOR_BUFFER_BIT);} gfxSwap();
        svcSleepThread(2000000000LL);
        std::free(hostAlloc); shutdownSwitchEgl(); if(logf){std::fflush(logf);std::fclose(logf);} return 11;
    }
    char gfxProbe[900];std::snprintf(gfxProbe,sizeof(gfxProbe),"%s/GFX",gAssetRoot);DIR*gd=opendir(gfxProbe);
    if(gd){closedir(gd);std::printf("08 assets FOUND\n");}
    else std::printf("08 assets MISSING\n");

    uint8_t*file=nullptr;size_t fileSize=0;
    if(!readWholeFile(xbePath,&file,&fileSize)){
        std::printf("09 FAIL cannot read XBE\n"); std::free(hostAlloc); shutdownSwitchEgl(); if(logf){std::fflush(logf);std::fclose(logf);} return 12;
    }
    std::printf("09 XBE read %zu bytes\n", fileSize);
    bootStep(tj::platform::BootStep::Executable,"executable read");
    XbeInfo x{};
    if(!parseXbe(file,fileSize,&x)){
        std::printf("10 FAIL unsupported XBE\n"); std::free(file); std::free(hostAlloc); shutdownSwitchEgl(); if(logf){std::fflush(logf);std::fclose(logf);} return 13;
    }
    std::printf("10 XBE parsed entry=%08X thunk=%08X imageEnd=%08X sections=%u\n",x.entry,x.kernelThunk,x.base+x.sizeOfImage,x.numSections);
    bootStep(tj::platform::BootStep::Validated,"executable validated");

    std::printf("11 early guest backing still reserved=%p; clearing\n",host);
    std::memset(hostAlloc,0,kGuestSize+kGuestBase+0x1000);
    std::printf("12 guest backing=%p ready\n",host);
    bootStep(tj::platform::BootStep::Memory,"guest memory cleared");
    EngineSetGuestWindow(kGuestBase,host,kGuestSize);
    EngineSetGuestLowPad(kGuestBase);
    EngineSetCodeRange(0x00011000u,0x000EE000u); // .text, D3D, D3DX, DSOUND, XMV, XPP
    if(!loadImage(file,fileSize,x,host)){
        std::printf("13 FAIL image load\n");std::free(hostAlloc);std::free(file);shutdownSwitchEgl();if(logf){std::fflush(logf);std::fclose(logf);}return 15;
    }
    std::free(file);
    {unsigned patched=0;for(unsigned language=0;language<6;++language)for(unsigned row:{0u,110u}){
        const uint32_t va=0x1179F2u+(language*227+row)*255;char text[255];
        if(probeGuest(va,text,sizeof text)&&tj::platform::SetTitlePrompt(text,sizeof text,language,row==110)&&guestWrite(va,text,sizeof text))++patched;
    }std::printf("[title-prompt] matched=%u/12 text=PRESS + / A accepted=Plus|A; runtime override shares the same text\n",patched);}
    std::printf("13 image loaded\n");
    bootStep(tj::platform::BootStep::Image,"game image loaded");
    if(!initializeGuestAllocators()||!initKernelVars(x.kernelThunk)||!initFakeKpcr()){
        std::printf("14 FAIL kernel state init\n");std::free(hostAlloc);shutdownSwitchEgl();if(logf){std::fflush(logf);std::fclose(logf);}return 16;
    }
    std::printf("14 kernel state ready\n");
    bootStep(tj::platform::BootStep::Kernel,"kernel initialized");

    char cfgPath[1024];std::snprintf(cfgPath,sizeof(cfgPath),"%s/wotw.ini",gAppDir);gConfig=tj::platform::LoadConfig(cfgPath);
    tj::timing::mathCounters=gConfig.mathCounters;tj::timing::phases.Begin(gConfig.phaseTiming);
    std::printf("[timing] exclusiveWall=%u mathCounters=%u helperSamplePeriod=64 oldPhasesOverlap=1 gpuBusyMeasured=0\n",gConfig.phaseTiming,gConfig.mathCounters);
    gAssetReads.Configure((size_t)gConfig.assetCacheMiB<<20);
    std::printf("[loading-config] assetCacheMiB=%u meshReuse=%u\n",gConfig.assetCacheMiB,gConfig.meshReuse);
    configureRenderScale();gClockBoost.Start(gConfig.clockBoost);
    char sliceValue[16];std::snprintf(sliceValue,sizeof(sliceValue),"%u",gConfig.jitSlice);
    setenv("TJ_SWITCH_SLICE",sliceValue,1);
    // Match r2: reset the guest execution window with the tier disabled, then
    // arm it through EngineSetJit after the reset. r3 enabled JitInit from inside
    // EngineSetExecRange; that is the new startup path preceding the reported crash.
    // Keep the environment only for choosing the programmatically armed tier.
    if(setenv("TJ_ENG_JIT","0",1)!=0 ||
       setenv("TJ_ENG_JIT_NOEMIT",gConfig.cpu==1?"1":"0",1)!=0 ||
       setenv("TJ_SWITCH_FASTMEM",gConfig.cpu==3?"1":"0",1)!=0 ||
       setenv("TJ_SWITCH_CHAIN",gConfig.chain?"1":"0",1)!=0 ||
       setenv("TJ_ENG_R10",gConfig.optimize?"1":"0",1)!=0 ||
       setenv("TJ_ENG_FAST",gConfig.fastX87?"1":"0",1)!=0){
        std::printf("[config] FAIL setting CPU environment errno=%d\n",errno);
        gClockBoost.Stop();std::free(hostAlloc);rendererShutdown();shutdownSwitchEgl();
        if(logf){std::fflush(logf);std::fclose(logf);}return 17;
    }
    std::printf("[config] cpu=%u chain=%u audio=%u trace=%u fastX87=%u profile=%u turbo=%u stopSwaps=%u maxSteps=%llu\n",gConfig.cpu,gConfig.chain,gConfig.audio,gConfig.traceInit,gConfig.fastX87,gConfig.profile,gConfig.turbo,gConfig.stopAfterSwaps,(unsigned long long)gConfig.maxSteps);
    std::printf("[clock] hostHz=%llu guestTscHz=%llu\n",(unsigned long long)armGetSystemTickFreq(),(unsigned long long)kXboxTscFrequency);
    std::printf("[boot] -> engine flags\n");
    EngineSetFpuMode(FpuMode::Exact);EngineSetDecodeCache(true);EngineSetRing0(true);EngineProfileSet(gConfig.profile);
    std::printf("[boot] -> execution-window reset (JIT disabled)\n");
    EngineSetExecRange(kGuestBase,kGuestEnd);
    std::printf("[boot] execution-window reset OK\n");
    std::printf("[boot] -> CPU tier arm cpu=%u\n",gConfig.cpu);
    EngineSetJit(gConfig.cpu!=0); // CPU tiers retain fallback; unsupported sites fall back to interpreter
    std::printf("14j JIT tier armed=%d\n", EngineJitArmed()?1:0);
    bootStep(tj::platform::BootStep::Execution,"execution tier initialized");
    {   // v0.90: kernels only with the JIT (env TJ_ENG_KERNELS=0 disables for A/B legs)
        const char* ke=std::getenv("TJ_ENG_KERNELS");const bool on=gConfig.kernels&&EngineJitArmed()&&!(ke&&*ke=='0');
        std::printf("[kernels] installed=%d\n",EngineInstallCallKernels(on));
    }
    EngineSetHostEscape(&kernelEscape);EngineSetFsBase(kFakeFs);
    std::printf("15 before WOTW startup\n");

    // The contiguous guest reservation and engine initialization are complete.
    // Allocation refusal retains the existing direct-to-SD logging path.
    if(gConfig.ramLog&&logf){
        std::fprintf(logf,"[boot] logger attach begin staticBufferBytes=%zu\n",sizeof gGameplayLogStorage);std::fflush(logf);
        const bool attached=gGameplayLog.Attach(logf,sizeof gGameplayLogStorage,gGameplayLogStorage);
        std::fprintf(logf,"[boot] logger attach returned attached=%u\n",attached);std::fflush(logf);
        std::printf("[log] mode=%s capacityBytes=%zu; gameplay starts buffering at the first game swap\n",
            attached?"RAM-deferred":"direct-fallback",gGameplayLog.Capacity());
        if(attached)perfSessionInstall();
    }else std::printf("[log] mode=direct ram_log=%u\n",gConfig.ramLog);

#if defined(TJ_HARNESS)
    if(const char* st=std::getenv("TJ_KERNEL_SELFTEST")){ // differential kernel proof on scratch guest RAM (restored)
        const int fails=EngineCallKernelSelfTest((unsigned)std::strtoul(st,nullptr,10),0x01800000u,0x4000u);
        std::printf("[kernel-selftest] result=%d\n",fails);std::fflush(stdout);
    }
#endif
    showGameLoadingScreen();   // Static first-loading image bridges to the original game.
    std::printf("[boot] entering guest CRT/startup\n");std::fflush(stdout);
    bool ok = runUpstreamStyleStartup();
    std::printf("16 WOTW startup returned ok=%d swaps=%u\n", ok?1:0, gSwapCount);
    const KernelDef* last = findDef(gLastOrd);
    std::printf("17 kernel_calls=%llu special=%llu stubs=%llu file=%llu last=%u %s\n",
        (unsigned long long)gKernelCalls,(unsigned long long)gSpecialCalls,
        (unsigned long long)gStubCalls,(unsigned long long)gFileCalls,
        gLastOrd,last?last->name:"?");
    std::printf("18 platform_calls=%llu last_hook=%u\n",
        (unsigned long long)gPlatformCalls,gLastPlatformHook);
    uint64_t jb=0,je=0,ji=0,js=0,jc=0,jf=0,jst=0,jd=0;
    EngineJitStats(&jb,&je,&ji,&js);
    EngineJitHealth(&jc,&jf,&jst,&jd);
    std::printf("18j accel=jit-r16 blocks=%llu entries=%llu insns=%llu side=%llu compiled=%llu flush=%llu stale=%llu declines=%llu\n",
        (unsigned long long)jb,(unsigned long long)je,(unsigned long long)ji,(unsigned long long)js,
        (unsigned long long)jc,(unsigned long long)jf,(unsigned long long)jst,(unsigned long long)jd);
    uint64_t jne=0,jnf=0,jnb=0,jnfl=0; EngineJitNativeStats(&jne,&jnf,&jnb,&jnfl);
    std::printf("18k native emitted=%llu emitFail=%llu codeBytes=%llu codeFlushes=%llu\n",
        (unsigned long long)jne,(unsigned long long)jnf,(unsigned long long)jnb,(unsigned long long)jnfl);
    EngineNativeSnap(gSwapCount);
    if(gConfig.profile)EngineProfileSnap(gSwapCount);
    EngineJitDumpStats("final");
    std::printf("18a ---- render hook census ----\n");
    for(uint32_t id=1; id<64; ++id) if(gHookCounts[id])
        std::printf("[census-total] %-16s id=%u calls=%llu\n", platformHookName(id), id, (unsigned long long)gHookCounts[id]);
    std::printf("18b ---- end census ----\n");
    std::printf("18c r16 stream uploadBatches=%llu queuedDraws=%llu avgDrawsPerBatch=%.2f turboTextureHits=%llu mergedDraws=%llu\n",
        (unsigned long long)gFrameUploadBatches,(unsigned long long)gFrameQueuedDraws,
        gFrameUploadBatches ? (double)gFrameQueuedDraws/(double)gFrameUploadBatches : 0.0,
        (unsigned long long)gTurboTextureHits,(unsigned long long)gMergedDraws);

    // Preserve the last real game frame on success so it can be inspected.
    // Only paint red when the translated game failed before our target swap count.
    EGLBoolean finalSwap=EGL_TRUE;
    if(!ok){if(gUseDeko)tj::gfx::DkClearScene(0.55f,0.05f,0.05f,1.0f);else{glClearColor(0.55f,0.05f,0.05f,1.0f);glClear(GL_COLOR_BUFFER_BIT);}presentScene();finalSwap=gfxSwap();resumeScene();}
    std::printf("19 final frame preserved ok=%d swap=%u eglError=0x%04X glError=0x%04X draws=%llu pbDraws=%llu texUploads=%llu\n",ok?1:0,(unsigned)finalSwap,(unsigned)eglGetError(),(unsigned)glGetError(),(unsigned long long)gRealDraws,(unsigned long long)gPbDraws,(unsigned long long)gTexUploads);
    if(!gUserAbort){
        std::printf("20 run finished; press PLUS to exit (during gameplay use ZL+ZR+PLUS for emergency exit)\n");
        PadState pad; padConfigureInput(1,HidNpadStyleSet_NpadStandard); padInitializeDefault(&pad);
        while(appletMainLoop()){
            padUpdate(&pad);
            if(padGetButtonsDown(&pad)&HidNpadButton_Plus) break;
            svcSleepThread(16000000LL);
        }
    } else {
        std::printf("20 host emergency exit already requested; skipping final wait\n");
    }

    std::printf("21 exit requested; begin EGL shutdown\n");
    std::printf("[features081] profile=%d difficulty=%s healthResets=%llu scaledHits=%llu defense=%llu dodge=%llu release=%llu counter=%llu flank=%llu hardwareVerified=0\n",gProfiles.Active()+1,tj::platform::DifficultyName(gDifficulty),(unsigned long long)gRoundResets,(unsigned long long)gScaledHits,(unsigned long long)gTacticDecisions[1],(unsigned long long)gTacticDecisions[2],(unsigned long long)gTacticDecisions[3],(unsigned long long)gTacticDecisions[4],(unsigned long long)gTacticDecisions[5]);
    saveAdaptiveModel();
    std::printf("[adaptive-actions] pressure=%llu space=%llu bait=%llu alternative=%llu\n",(unsigned long long)gTacticDecisions[tj::platform::Pressure],(unsigned long long)gTacticDecisions[tj::platform::Space],(unsigned long long)gTacticDecisions[tj::platform::Bait],(unsigned long long)gTacticDecisions[tj::platform::Alternative]);
    for(unsigned i=0;i<tj::platform::ExpertCombat::MoveCount;++i){const auto&v=gTactics.Expert().EvidenceByMove()[i];
        std::printf("[expert-final] move=%u observed=%u executed=%u acceptedHits=%u receivedHits=%u refused=%u\n",i,v.observed,v.executed,v.landed,v.received,v.refused);}
    reportMemory("shutdown",true);tj::snd::AudioPrintStats();tj::snd::AudioShutdown();closeProfileKeyboard();
    closeGuestFilesAtExit();
    releaseTextures();
    tj::platform::DestroyHostMenu();if(gUseDeko){for(unsigned i=1;i<6;++i)if(gMenuTextures[i])tj::gfx::DkTextureDestroy(gMenuTextures[i]);}else glDeleteTextures(5,gMenuTextures+1);rendererShutdown();
    shutdownSwitchEgl();
    gClockBoost.Print("before-restore");gClockBoost.Stop();
    std::printf("22 EGL shutdown complete\n");
    const bool jitClosed=EngineShutdownJit();
    std::printf("[jit-lifecycle] shutdown complete=%u; native entries invalidated\n",jitClosed);
    if(!jitClosed)ok=false;
    std::free(hostAlloc);
    std::printf("23 PASS=%d\n", ok?1:0);
    perfSegmentPrint("exit");
    if(!gGameplayLog.Finish())std::fprintf(stderr,"[log] ERROR saving deferred gameplay log\n");
    if(logf){std::fflush(logf);std::fclose(logf);}
    perfUnlockExit();
    return ok?0:2;
}
