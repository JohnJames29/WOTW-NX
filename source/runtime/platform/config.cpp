#include "runtime/platform/config.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cctype>
namespace tj::platform {
Config LoadConfig(const char* path) {
    Config c;
    FILE* f = std::fopen(path,"r");
    if (!f) return c;
    char line[256];
    while (std::fgets(line,sizeof(line),f)) {
        char* comment=std::strpbrk(line,"#;"); if(comment)*comment=0;
        char* eq=std::strchr(line,'='); if(!eq)continue; *eq++=0;
        auto trim=[](char* s){while(std::isspace((unsigned char)*s))++s;size_t n=std::strlen(s);while(n&&std::isspace((unsigned char)s[n-1]))s[--n]=0;return s;};
        char* key=trim(line);char* val=trim(eq);char* end=nullptr;
        if(!std::strcmp(key,"renderer")){
            if(!std::strcmp(val,"deko3d")||!std::strcmp(val,"dk")||!std::strcmp(val,"1"))c.renderer=1;
            else if(!std::strcmp(val,"gl")||!std::strcmp(val,"gles")||!std::strcmp(val,"0"))c.renderer=0;
            continue;
        }
        unsigned long long n=std::strtoull(val,&end,10);
        if(!*val||*val=='-'||!end||*end)continue;
        if(!std::strcmp(key,"cpu")&&n<=3)c.cpu=(unsigned)n;
        else if(!std::strcmp(key,"chain")&&n<=1)c.chain=n;
        else if(!std::strcmp(key,"audio")&&n<=1)c.audio=n;
        else if(!std::strcmp(key,"trace_init")&&n<=1)c.traceInit=n;
        else if(!std::strcmp(key,"fast_x87")&&n<=1)c.fastX87=n;
        else if(!std::strcmp(key,"profile")&&n<=1)c.profile=n;
        else if(!std::strcmp(key,"phase_timing")&&n<=1)c.phaseTiming=n;
        else if(!std::strcmp(key,"math_counters")&&n<=1)c.mathCounters=n;
        else if(!std::strcmp(key,"optimize")&&n<=1)c.optimize=n;
        else if(!std::strcmp(key,"native")&&n<=1)c.nativeRegions=n;
        else if(!std::strcmp(key,"turbo")&&n<=1)c.turbo=n;
        else if(!std::strcmp(key,"mesh_reuse")&&n<=1)c.meshReuse=n;
        else if(!std::strcmp(key,"ram_log")&&n<=1)c.ramLog=n;
        else if(!std::strcmp(key,"asset_cache_mib")&&n<=256)c.assetCacheMiB=(unsigned)n;
        else if(!std::strcmp(key,"clock_boost")&&n<=1)c.clockBoost=n;
        else if(!std::strcmp(key,"saltynx")&&n<=1)c.saltynx=n;
        else if(!std::strcmp(key,"kernels")&&n<=1)c.kernels=n;
        else if(!std::strcmp(key,"jit_slice")&&n>=4096&&n<=1048576)c.jitSlice=(unsigned)n;
        else if(!std::strcmp(key,"log_every")&&n>=1&&n<=600)c.logEvery=(unsigned)n;
        else if(!std::strcmp(key,"render_scale")&&n>=20&&n<=100)c.renderScale=(unsigned)n;
        else if(!std::strcmp(key,"stop_after_swaps")&&n<=0xFFFFFFFFull)c.stopAfterSwaps=(unsigned)n;
        else if(!std::strcmp(key,"max_steps"))c.maxSteps=n;
    }
    std::fclose(f);return c;
}
}
