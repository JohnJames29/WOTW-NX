#include "runtime/platform/asset_read_cache.h"
#define AssetReadCache R24ReadCache
#include "r24_asset_reference.h"
#undef AssetReadCache
#include <chrono>
#include <vector>
#include <cstdlib>
#include <limits>
#include <string>
using namespace tj::platform;
static void checkAt(bool ok,int line){if(!ok){std::fprintf(stderr,"asset differential failed at line %d\n",line);std::exit(1);}}
#define check(ok) checkAt((ok),__LINE__)
int main(int argc,char** argv){
    check(argc==2);const char* path=argv[1];FILE* input=std::fopen(path,"rb");check(input);
    std::fseek(input,0,SEEK_END);size_t size=std::ftell(input);std::rewind(input);
    std::vector<unsigned char> ref(size),oldOut(262160),newOut(262160);
    check(std::fread(ref.data(),1,size,input)==size);std::fclose(input);
    unsigned cases=0;
    for(size_t budget:{size_t(0),size_t(65536),size_t(262144),size_t(4u<<20)}){
        R24ReadCache old;AssetReadCache now;AssetReadCache::Cursor cursor;
        old.Configure(budget);now.Configure(budget);
        FILE* a=std::fopen(path,"rb"),*b=std::fopen(path,"rb");check(a&&b);
        auto ai=old.Bind(a,path),bi=now.Bind(b,path);uint32_t rng=0x13579bdf;
        for(unsigned n=0;n<30000;++n){
            rng=rng*1664525u+1013904223u;size_t at=rng%(size+70000);
            size_t bytes=(rng>>7)%oldOut.size();
            if(n%17==0)at=n%4*65536+size_t(n%65536);
            if(n%29==0)bytes=0;
            auto x=old.Read(a,ai,at,oldOut.data(),bytes);auto y=now.Read(b,bi,at,newOut.data(),bytes,&cursor);
            size_t wanted=at>=size?0:std::min(bytes,size-at);
            check(x.bytes==wanted&&y.bytes==wanted&&x.error==y.error&&!x.error);
            check(!std::memcmp(oldOut.data(),newOut.data(),wanted));
            check(!std::memcmp(newOut.data(),ref.data()+std::min(at,size),wanted));
            check(now.ResidentBytes()<=now.BudgetBytes());++cases;
            if(n%101==0){ // External file-position query invalidates the cursor.
                long cur=std::ftell(b);std::fseek(b,0,SEEK_END);std::fseek(b,cur,SEEK_SET);cursor.valid=false;
            }
        }
        old.Invalidate(path);now.Invalidate(path);
        // Active stale IDs must stop serving retained data after writable access.
        auto x=old.Read(a,ai,129,oldOut.data(),1024);auto y=now.Read(b,bi,129,newOut.data(),1024,&cursor);
        check(x.bytes==y.bytes&&!x.error&&!y.error&&!cursor.valid&&!std::memcmp(oldOut.data(),newOut.data(),x.bytes));++cases;
        std::fclose(a);std::fclose(b);
    }
    // Byte-level gaps must remain misses; repeated cached prefixes must not be reread.
    R24ReadCache old;AssetReadCache now;AssetReadCache::Cursor cursor;
    old.Configure(4u<<20);now.Configure(4u<<20);
    FILE* a=std::fopen(path,"rb"),*b=std::fopen(path,"rb");auto ai=old.Bind(a,path),bi=now.Bind(b,path);
    for(size_t at:{size_t(0),size_t(32768)}){
        old.Read(a,ai,at,oldOut.data(),16384);now.Read(b,bi,at,newOut.data(),16384,&cursor);
    }
    auto oldBytes=old.stats.diskBytes,newBytes=now.stats.diskBytes;
    auto x=old.Read(a,ai,0,oldOut.data(),65536);auto y=now.Read(b,bi,0,newOut.data(),65536,&cursor);
    check(x.bytes==65536&&y.bytes==65536&&!std::memcmp(oldOut.data(),newOut.data(),65536));
    check(old.stats.diskBytes-oldBytes==65536&&now.stats.diskBytes-newBytes==32768);++cases;
    std::fclose(a);std::fclose(b);
    // A deliberately tiny cache represents streamed audio reads and forces eviction.
    uint64_t oldSeeks=0,newSeeks=0,avoided=0;double elapsed[2]{};
    for(unsigned version=0;version<2;++version){
        auto start=std::chrono::steady_clock::now();
        for(unsigned pass=0;pass<30;++pass){
            old.Configure(65536);now.Configure(65536);cursor={};
            FILE* f=std::fopen(path,"rb");check(f);auto id=version?now.Bind(f,path):old.Bind(f,path);
            for(size_t at=0;at<size;at+=256){
                size_t bytes=std::min(size-at,size_t(256));
                auto result=version?now.Read(f,id,at,newOut.data(),bytes,&cursor):AssetReadCache::Result{};
                if(!version){auto r=old.Read(f,id,at,newOut.data(),bytes);result={r.bytes,r.error};}
                check(result.bytes==bytes&&!result.error&&!std::memcmp(newOut.data(),ref.data()+at,bytes));++cases;
            }
            if(version){newSeeks+=now.stats.seeks;avoided+=now.stats.seeksAvoided;}
            else oldSeeks+=old.stats.diskReads;
            std::fclose(f);
        }
        elapsed[version]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    }
    check(newSeeks==30&&oldSeeks>newSeeks&&avoided==oldSeeks-newSeeks);
    // Writable/unbound stream seeks on each request, even with a stale cursor.
    now.Configure(65536);cursor={123,true};b=std::fopen(path,"rb");
    for(size_t at:{size_t(0),size_t(512),size_t(0),size_t(1024)}){
        y=now.Read(b,0,at,newOut.data(),512,&cursor);check(y.bytes==512&&!y.error&&!cursor.valid);
        check(!std::memcmp(newOut.data(),ref.data()+at,512));++cases;
    }
    check(now.stats.seeks==4&&now.stats.seeksAvoided==0&&now.ResidentBytes()==0);std::fclose(b);
    std::printf("{\"passed\":true,\"cases\":%u,\"baseline_host_ms\":%.6f,\"candidate_host_ms\":%.6f,\"baseline_seeks\":%llu,\"candidate_seeks\":%llu,\"seeks_avoided\":%llu,\"partial_request_baseline_disk_bytes\":65536,\"partial_request_candidate_disk_bytes\":32768,\"switch_performance_measured\":false}\n",cases,elapsed[0],elapsed[1],(unsigned long long)oldSeeks,(unsigned long long)newSeeks,(unsigned long long)avoided);
}
